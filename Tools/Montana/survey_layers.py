"""Prepare optional, non-destructive hydrology guides and biome suitability data."""
import hashlib
import json
from pathlib import Path

import geopandas as gpd
import numpy as np
from PIL import Image
import rasterio as rio
from scipy.ndimage import distance_transform_edt, map_coordinates
from scipy.optimize import isotonic_regression
from shapely import box, get_parts, segmentize, get_coordinates

from terrain import DEFAULT, HERE, verify, encode
from sources import sha


def profile(z):
    """Constrained fit. Keep junctions at the same surveyed elevation for all incident edges."""
    if z[0] < z[-1]:
        raise ValueError("Upstream endpoint below downstream endpoint. Inspect source direction.")
    return np.clip(isotonic_regression(z, increasing=False).x, z[-1], z[0])


def guides(out, cfg, dem, tf):
    x0, y0, z0 = cfg["world_origin_m"]
    west, north = cfg["northwest_m"]
    length = cfg["size_m"]
    # Do not close an artificial shoreline along the pilot crop.
    edge = box(west, north-length, west+length, north).boundary.buffer(0.01)
    features = []

    def sample(points):
        col, row = (~tf) @ (points[:, 0], points[:, 1])
        return map_coordinates(dem, (row-0.5, col-0.5), order=1, mode="nearest").astype(float)

    def add(kind, line, record, level=None):
        line = segmentize(line.simplify(0.65), 8)
        xy = get_coordinates(line)
        if line.is_ring:
            xy = xy[:-1]
        z = sample(xy)
        heights = profile(z) if level is None else np.full_like(z, level)
        unreal = np.column_stack((xy[:, 0]-x0, y0-xy[:, 1], heights-z0))*100
        features.append(dict(kind=kind, name=record.gnis_name if isinstance(record.gnis_name, str) else "",
                             source=str(record.permanent_identifier), fcode=int(record.fcode),
                             loop=bool(line.is_ring), points_cm=unreal.round(2).tolist(),
                             max_adjustment_m=round(float(np.abs(z-heights).max()), 3)))

    for record in gpd.read_file(out/"nhd_6.geojson").itertuples():
        if record.flowdir != 1:
            raise ValueError("NHD flow direction missing, review before using")
        for line in get_parts(record.geometry):
            add("Creek", line, record)
    for record in gpd.read_file(out/"nhd_12.geojson").itertuples():
        if record.ftype != 390:
            continue
        for lake in get_parts(record.geometry):
            level = sample(get_coordinates(lake.representative_point()))[0]
            for ring in [lake.exterior, *lake.interiors]:
                for line in get_parts(ring.difference(edge)):
                    if line.length > 1:
                        add("Shore", line, record, level)
    return features


def bed_delta(classes, step, quantum):
    # Provisional cut depths, not measured bathymetry. No wetland excavation.
    bed = np.zeros(classes.shape, np.float32)
    for code, depth, width in [(1, 2.5, 20), (2, 0.45, 4), (3, 0.18, 2.5)]:
        if not np.any(classes == code):
            continue
        if code == 1:
            # Keep open water deep at the edge of the test block.
            t = distance_transform_edt(classes == code, sampling=step)/width
        else:
            t = 1-distance_transform_edt(classes != code, sampling=step)/width
        np.clip(t, 0, 1, out=t)
        np.maximum(bed, depth*t*t*(3-2*t), out=bed)
    return (32768-np.rint(bed/quantum)).astype("<u2")


def biome_ids(z, slope, aspect, moisture, distance, classes, rules):
    # Conditional potential habitat, not remotely sensed land cover.
    northness = np.cos(np.radians(aspect))
    moist = moisture + rules["north_bonus"]*northness
    result = np.full(z.shape, 1, np.uint8)
    result[(z < rules["mixed_max_m"]) & (moist > 0.32)] = 2
    result[(slope < 12) & (moist < 0.37) & (z < 1550)] = 4
    result[z >= rules["alpine_min_m"]] = 3
    result[(distance < rules["riparian_m"]) & (slope < 25)] = 5
    result[(classes == 4) | ((slope < 4) & (moist > 0.76))] = 6
    result[slope >= rules["rock_min_deg"]] = 7
    result[(classes > 0) & (classes < 4)] = 0
    return result


def prepare(out):
    manifest = json.loads((out/"manifest.json").read_text())
    cfg = manifest["config"]
    code = verify(out, cfg)
    with rio.open(out/"dem.tif") as src:
        dem = src.read(1)
        if not np.array_equal(encode(dem, cfg["height_range_m"]), code):
            raise ValueError("DEM mismatch")
        features = guides(out, cfg, dem, src.transform)
    classes = np.array(Image.open(out/"hydro_classes.png"))
    delta = bed_delta(classes, manifest["vertex_spacing_m"], manifest["unreal"]["z_step_m"])
    delta.tofile(out/"beds.r16")
    data = dict(guides=features, height_sha256=hashlib.sha256(code.tobytes()).hexdigest(),
                delta_sha256=sha(out/"beds.r16"))
    (out/"guides.json").write_text(json.dumps(data, separators=(",", ":")))
    rules = json.loads((HERE/"biomes.json").read_text())
    def layer(name, scale):
        return np.asarray(Image.open(out/(name+".png")), dtype="float32")*(scale/255)
    ids = biome_ids(dem, layer("slope", 90), layer("aspect", 360), layer("moisture", 1),
                    layer("distance", 160), classes, rules)
    Image.fromarray(ids).save(out/"biome_id.png")
    print(len(features), "guides. Biome counts", np.bincount(ids.ravel()).tolist())
    print("Largest correction (creeks, m):", max(f["max_adjustment_m"] for f in features if f["kind"] == "Creek"))


if __name__ == "__main__":
    prepare(DEFAULT/"BullLake")
