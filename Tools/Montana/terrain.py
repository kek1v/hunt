"""Build one north-up 3DEP block and verify the exact files consumed by UE 5.9."""
import argparse
import json
import math
from pathlib import Path
import time

import geopandas as gpd
import numpy as np
from PIL import Image
import rasterio as rio
from rasterio.features import rasterize
from rasterio.warp import reproject, Resampling
from scipy import ndimage
from shapely import box
from pyproj import CRS, Transformer

from sources import acquire, discover, sha

HERE = Path(__file__).resolve().parent
DEFAULT = HERE.parents[1] / "Saved" / "Montana"
HALO_M = 192


def layout(cfg):
    c, s, q = (cfg[k] for k in ("components", "sections", "quads"))
    n = c * s * q + 1
    if not (1 <= c <= 16 and s in (1, 2) and q in (7, 15, 31, 63, 127, 255)
            and 1 <= cfg["proxy_components"] <= 16 and c % cfg["proxy_components"] == 0
            and n <= 8192 and cfg["size_m"] > 0 and cfg["ue_tiles"] > 0
            and cfg["shared_tiles"] > 0 and n % cfg["ue_tiles"] == 0
            and (n - 1) % cfg["shared_tiles"] == 0):
        raise ValueError("Invalid landscape or tile layout")
    crs = CRS.from_epsg(cfg["epsg"])
    if not crs.is_projected or crs.axis_info[0].unit_name != "metre":
        raise ValueError("Projected metre coordinates required")
    step = cfg["size_m"] / (n - 1)
    x, y = cfg["northwest_m"]
    # GDAL's origin is a pixel corner. UE vertex 0,0 samples the pixel centre.
    tf = rio.Affine(step, 0, x - step/2, 0, -step, y + step/2)
    return n, step, tf


def mosaic(paths, epsg, shape, transform):
    out = np.full(shape, np.nan, np.float32)
    for path in paths:
        with rio.open(path) as src:
            if not src.crs or src.count != 1 or src.units[0] not in (None, "m", "metre", "meter"):
                raise ValueError(f"Unsupported elevation product: {path}")
            # GDAL warps the requested window, not the entire source tile.
            layer = np.empty_like(out)
            reproject(rio.band(src, 1), layer, dst_transform=transform, dst_crs=f"EPSG:{epsg}",
                      dst_nodata=np.nan, resampling=Resampling.bilinear,
                      warp_mem_limit=128, num_threads=2)
            np.copyto(out, layer, where=~np.isfinite(out))
    missing = int(np.count_nonzero(~np.isfinite(out)))
    if missing:
        raise ValueError(f"DEM has {missing} missing samples including halo, add coverage")
    return out


def encode(z, bounds):
    lo, hi = bounds
    if not hi > lo or not np.isfinite(z).all():
        raise ValueError("Invalid range or missing elevation")
    code = np.rint((z.astype('float64') - lo) * (65536.0 / (hi - lo)))
    if code.min() < 0 or code.max() > 65535:
        raise ValueError("Height overflow, revise the global range for all sectors")
    return code.astype("<u2")


def ue_transform(cfg, step):
    lo, hi = cfg["height_range_m"]
    x, y = cfg["northwest_m"]
    ox, oy, oz = cfg["world_origin_m"]
    half = cfg["size_m"] / 2
    return dict(scale_cm=[step*100, step*100, (hi-lo)*100/512],
                center_cm=[(x+half-ox)*100, (oy-y+half)*100, ((hi+lo)/2-oz)*100],
                z_step_m=(hi-lo)/65536, axes="+X east, +Y south, +Z up")


def write_tiles(folder, array, count, shared):
    folder.mkdir(exist_ok=True)
    stride, rem = divmod(len(array) - int(shared), count)
    if rem or stride < 1:
        raise ValueError("Nonintegral tile stride")
    size = stride + int(shared)
    for y in range(count):
        for x in range(count):
            tile = array[y*stride:y*stride+size, x*stride:x*stride+size]
            tile.astype("<u2", copy=False).tofile(folder / f"dem_x{x}_y{y}.r16")


def read_tiles(folder, n, count, shared):
    """Check both axes on disk. Native UE tiles concatenate, GIS check tiles share a vertex."""
    stride = (n - int(shared)) // count
    size = stride + int(shared)
    result = np.empty((n, n), '<u2')
    if len(list(folder.glob("*.r16"))) != count**2 or stride*count + int(shared) != n:
        raise ValueError("Unexpected tile count or resolution")
    for y in range(count):
        for x in range(count):
            path = folder / f"dem_x{x}_y{y}.r16"
            if path.stat().st_size != size*size*2:
                raise ValueError(f"Wrong file length: {path}")
            t = np.fromfile(path, '<u2').reshape(size, size)
            dst = result[y*stride:y*stride+size, x*stride:x*stride+size]
            if shared and ((x and not np.array_equal(dst[:, 0], t[:, 0]))
                           or (y and not np.array_equal(dst[0, :], t[0, :]))):
                raise ValueError(f"Broken shared edge: {path}")
            dst[:] = t
    return result


def verify(out, cfg, expected=None):
    n = layout(cfg)[0]
    shared = read_tiles(out/"shared", n, cfg["shared_tiles"], True)
    native = read_tiles(out/"ue", n, cfg["ue_tiles"], False)
    if not np.array_equal(shared, native) or (expected is not None and not np.array_equal(native, expected)):
        raise ValueError("Tiled heightmaps differ from the quantized DEM")
    return native


def hydro(paths, cfg, shape, tf, out):
    bounds = box(*rio.transform.array_bounds(*shape, tf))
    if not box(*cfg["nhd_extent_m"]).covers(bounds):
        raise ValueError("Query does not cover DEM plus halo")
    x, y = cfg["northwest_m"]
    size = cfg["size_m"]
    block = box(x, y-size, x+size, y)
    grid = np.zeros(shape, np.uint8)
    counts = {}
    # Hydro classes are separate so an intermittent stream does not become a permanent lake.
    for layer in ("12", "9", "6"):
        (out/f"nhd_{layer}.geojson").unlink(missing_ok=True)
        if layer not in paths:
            continue
        g = gpd.read_file(paths[layer], engine="pyogrio")
        g.columns = g.columns.str.lower()
        g = g.to_crs(cfg["epsg"])
        g.geometry = g.geometry.make_valid()
        g = g.clip(bounds, keep_geom_type=True)
        if g.empty:
            continue
        if layer == "6":
            g = g.loc[g.ftype == 460].copy()
            g["class_id"] = np.where(g.fcode == 46006, 2, 3)
        else:
            g = g.loc[g.ftype.isin([390, 436, 460, 466])].copy()
            g["class_id"] = np.where(g.ftype == 466, 4, 1)
        if g.empty:
            continue
        clipped = g.clip(block, keep_geom_type=True).sort_values("permanent_identifier")
        counts[layer] = len(clipped)
        if len(clipped):
            clipped.to_file(out/f"nhd_{layer}.geojson", driver="GeoJSON", engine="pyogrio")
        for kind in (4, 3, 2, 1):
            features = g.loc[g.class_id == kind].geometry
            if features.empty:
                continue
            if layer == "6":
                features = features.buffer(1.5 if kind == 2 else 0.75)
            hit = rasterize(features, out_shape=shape, transform=tf, all_touched=True, dtype="uint8")
            grid[(hit != 0) & (grid != 1)] = kind
    return grid, counts


def terrain_masks(dem, water, step, core, bounds, out):
    # Compute derivatives in metres on padded cells, then crop to shared vertices.
    smooth = ndimage.gaussian_filter(dem, 2.5/step)
    south, east = np.gradient(smooth, step)
    slope = np.degrees(np.arctan(np.hypot(east, south)))
    northness = south / np.maximum(np.hypot(east, south), 0.001)
    aspect = (np.degrees(np.arctan2(-east, south)) + 360) % 360
    aspect[slope < 0.05] = 0
    wet = (water > 0) & (water < 4)
    if wet.any():
        distance = ndimage.distance_transform_edt(~wet, sampling=step).astype('float32')
        np.minimum(distance, 160, out=distance)
    else:
        distance = np.full_like(dem, 160)
    lo, hi = bounds
    rel = (smooth-lo)/(hi-lo)
    low = np.clip((ndimage.gaussian_filter(smooth, 14/step)-smooth)/4, -1, 1)
    moisture = np.clip(0.28 + 0.55*np.exp(-distance/52) + 0.14*northness
                       + 0.22*low - 0.25*np.clip(slope/50, 0, 1) - 0.08*rel, 0, 1)
    moisture[water == 4] = 0.95
    moisture[wet] = 1
    vegetation = (0.32+0.68*moisture)*np.clip((55-slope)/30, 0, 1)*np.clip((2450-smooth)/580, 0, 1)
    vegetation[wet] = 0
    layers = {"slope": slope/90, "aspect": aspect/360, "elevation": (dem-lo)/(hi-lo),
              "moisture": moisture, "vegetation": vegetation, "water": wet,
              "wetland": water == 4, "distance": distance/160}
    for name, v in layers.items():
        Image.fromarray(np.rint(np.clip(v[core], 0, 1)*255).astype('uint8')).save(out/f"{name}.png")
    Image.fromarray(water[core]).save(out/"hydro_classes.png")
    return slope[core].copy(), distance[core].copy()


def preview(out, z, hydro, step):
    # Hypsometric survey plate, not an in-game render.
    stride = 4
    z = z[::stride, ::stride]
    dy, dx = np.gradient(z, step*stride)
    shade = (dx*0.5+dy*0.5+0.707)/np.sqrt(1+dx**2+dy**2)
    stops = [680, 800, 1000, 1350, 1700, 2200]
    colors = [(94,139,106), (125,158,112), (189,184,130), (193,159,122), (194,184,171), (252,249,238)]
    rgb = np.stack([np.interp(z, stops, c) for c in zip(*colors)], axis=2)
    rgb *= (0.48+0.76*np.maximum(shade, 0))[:, :, None]
    w = hydro[::stride, ::stride]
    rgb[w == 4] = (75, 135, 129)
    rgb[(w == 1) | (w == 2)] = (56, 123, 166)
    rgb[w == 3] = (109, 168, 190)
    Image.fromarray(np.clip(rgb, 0, 255).astype('uint8')).save(out/"relief.png")


def choose_start(z, slope, distance, cfg, step):
    candidates = (slope < 6) & (distance > 25) & (distance < 155)
    y, x = np.nonzero(candidates)
    if not len(x):
        raise ValueError("No gentle dry spawn site in the riparian band")
    i = np.argmin((x-len(z)*0.48)**2 + (y-len(z)*0.5)**2)
    ox, oy, oz = cfg["world_origin_m"]
    west, north = cfg["northwest_m"]
    return [float((west + x[i]*step-ox)*100), float((oy-north+y[i]*step)*100),
            float((z[y[i], x[i]]-oz)*100+155)]


def build(cfg, root, offline):
    started = time.perf_counter()
    n, step, tf = layout(cfg)
    pad = math.ceil(HALO_M/step)
    padded = tf @ rio.Affine.translation(-pad, -pad)
    shape = (n+2*pad,)*2
    core = np.s_[pad:-pad, pad:-pad]
    out = root / cfg["id"]
    if out.resolve().parent != root.resolve() or out.name == "raw":
        raise ValueError("Expected a single block name")
    out.mkdir(parents=True, exist_ok=True)
    (out/"manifest.json").unlink(missing_ok=True)
    dems, nhd = acquire(cfg, root/"raw", offline)
    print("Inputs verified", flush=True)
    dem = mosaic(dems, cfg["epsg"], shape, padded)
    z = dem[core]
    code = encode(z, cfg["height_range_m"])
    meta = ue_transform(cfg, step)
    with rio.open(out/"dem.tif", "w", driver="GTiff", width=n, height=n, count=1,
                  dtype="float32", tiled=True, compress="deflate", predictor=3,
                  transform=tf, crs=f"EPSG:{cfg['epsg']}") as dst:
        dst.write(z, 1)
        dst.update_tags(AREA_OR_POINT="Point", vertical_datum=cfg["vertical_datum"])
    write_tiles(out/"ue", code, cfg["ue_tiles"], False)
    write_tiles(out/"shared", code, cfg["shared_tiles"], True)
    verify(out, cfg, code)
    print("Heights verified", z.min(), z.max(), flush=True)
    water, features = hydro(nhd, cfg, shape, padded, out)
    slope, distance = terrain_masks(dem, water, step, core, cfg["height_range_m"], out)
    preview(out, z, water[core], step)
    error = np.abs(code.astype(float)*meta["z_step_m"] + cfg["height_range_m"][0] - z)
    x, y = cfg["northwest_m"]
    transform = Transformer.from_crs(cfg["epsg"], 4326, always_xy=True)
    result = dict(config=cfg, resolution=n, vertex_spacing_m=step, unreal=meta,
                  ue_import="ue/dem_x<x>_y<y>.r16", flip_y=False, resample=False,
                  center_lon_lat=transform.transform(x+cfg["size_m"]/2, y-cfg["size_m"]/2),
                  spawn_cm=choose_start(z, slope, distance, cfg, step),
                  height_m=[float(z.min()), float(z.max())],
                  slope_degrees_p50_p95_max=np.percentile(slope, [50,95,100]).tolist(),
                  quantization_max_m=float(error.max()), shared_edges=2*cfg["shared_tiles"]*(cfg["shared_tiles"]-1),
                  hydro_counts=features, water_fraction=float(np.mean((water[core]>0)&(water[core]<4))),
                  gdal=rio.__gdal_version__, rasterio=rio.__version__,
                  tile_sha256={p.name:sha(p) for p in sorted((out/"ue").glob("*.r16"))})
    (out/"manifest.json").write_text(json.dumps(result, indent=2)+"\n", encoding="utf-8")
    print(out, f"{time.perf_counter()-started:.2f} s", flush=True)


def check(out, cfg, roundtrip):
    manifest = json.loads((out/"manifest.json").read_text())
    if manifest["config"] != cfg:
        raise ValueError("Manifest configuration mismatch")
    with rio.open(out/"dem.tif") as src:
        code = verify(out, cfg, encode(src.read(1), cfg["height_range_m"]))
    for name, digest in manifest["tile_sha256"].items():
        if sha(out/"ue"/name) != digest:
            raise ValueError(f"Edited tile {name}")
    for mask in ("water", "wetland", "vegetation", "elevation", "moisture", "hydro_classes",
                 "distance", "aspect", "slope"):
        with Image.open(out/f"{mask}.png") as img:
            if img.size != code.shape or img.mode != "L":
                raise ValueError(f"Invalid mask grid: {mask}")
            img.verify()
    if roundtrip:
        raw = np.fromfile(roundtrip, "<u2")
        if raw.size != code.size or roundtrip.stat().st_size != code.nbytes:
            raise ValueError("Invalid UE export size")
        mismatch = np.count_nonzero(raw != code.ravel())
        if mismatch:
            raise ValueError(f"UE changed {mismatch} vertices")
    print(f"{code.size} vertices OK, {manifest['shared_edges']} shared edges OK")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("action", choices=["discover", "build", "check"])
    parser.add_argument("--config", type=Path, default=HERE/"bull_lake.json")
    parser.add_argument("--root", type=Path, default=DEFAULT)
    parser.add_argument("--offline", action="store_true")
    parser.add_argument("--roundtrip", type=Path)
    args = parser.parse_args()
    cfg = json.loads(args.config.read_text(encoding="utf-8"))
    if args.action == "discover":
        discover(cfg)
    elif args.action == "build":
        build(cfg, args.root, args.offline)
    else:
        check(args.root/cfg["id"], cfg, args.roundtrip)
