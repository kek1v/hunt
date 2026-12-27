"""Build Big Hole Valley from USGS and test the exported collision surface."""
import argparse
import json
from pathlib import Path

import geopandas as gpd
import numpy as np
from PIL import Image
from rasterio.features import rasterize
from scipy import ndimage as ndi

from sources import NHD, fetch, session, sha
from terrain import DEFAULT, layout, mosaic, encode, ue_transform, write_tiles, read_tiles

OUT = DEFAULT / "Valley"
CFG = dict(id="Valley", epsg=26912, northwest_m=[286000, 5066000], size_m=32000,
           world_origin_m=[302000, 5050000, 1024], height_range_m=[1024, 4096],
           components=16, sections=2, quads=127, proxy_components=1, ue_tiles=3, shared_tiles=4)
URL = "https://prd-tnm.s3.amazonaws.com/StagedProducts/Elevation/13/TIFF/current/n46w114/USGS_13_n46w114.tif"
DEM = "c8194b2015d8b7f2803d3178883f72343ddeb009191c4ad0614953d3e1a49600"
HYDRO = [(6, "flow", "ef8700cd2f97aaaed86e1fa8b6d0a51d9383dc9e498006319fcd8dd6b0a25a31"),
         (9, "river", "bc0ecb214cddbbb978d96d64c7baa84fe9c569cb09e0899bb9f9da981335f14f")]


def acquire(offline):
    params = dict(geometry="286000,5034000,318000,5066000", inSR=26912,
                  geometryType="esriGeometryEnvelope", spatialRel="esriSpatialRelIntersects",
                  outSR=4326, where="ftype=460", outFields="objectid,gnis_name,fcode,ftype", f="geojson")
    with session() as s:
        dem = fetch(s, URL, OUT/"n46w114.tif", DEM, offline)
        for layer, name, digest in HYDRO:
            path = fetch(s, f"{NHD}/{layer}/query", OUT/f"{name}.geojson", digest, offline, params)
            data = json.loads(path.read_bytes())
            if not 0 < len(data["features"]) < 2000 or data.get("exceededTransferLimit"):
                raise ValueError("NHD missing or truncated")
    return dem


def ramp(t):
    t = np.clip(t, 0, 1)
    return t*t*(3-2*t)


def rim(base):
    """Warp a rounded watershed divide and erode its shoulders at several scales."""
    n = len(base)
    rng = np.random.default_rng(5050000)

    def noise(m):
        k = round(32000/m)+1
        field = rng.standard_normal((k, k), dtype=np.float32)
        return ndi.zoom(field, n/k, order=3)

    axis = np.linspace(-16000, 16000, n, dtype=np.float32)
    x, y = np.abs(axis), np.abs(axis[:, None])
    # Rounded corners avoid diagonal shortcuts between adjacent ranges.
    edge = 13000 - np.maximum(x, y)
    dist = 3000 + np.maximum(edge, 0) - np.hypot(np.maximum(x-13000, 0), np.maximum(y-13000, 0))
    # Bound the lateral displacement so every crest stays inside the DEM.
    # Sample along rays. An unconstrained 2D warp can flatten a saddle into a pass.
    radius = np.maximum(np.hypot(x, y), 1)
    def radial(field):
        coord = axis * (n-1)/32000
        return ndi.map_coordinates(field, [(n-1)/2 + coord[:, None]*(14600/radius),
                                           (n-1)/2 + coord*(14600/radius)], order=1)
    offset = radial(520*np.tanh(noise(2520)) + 185*np.tanh(noise(870)) + 84*np.tanh(noise(350))
                    + 34*np.tanh(noise(152)))
    d = dist - (1180 + offset)
    rough = noise(1280)*0.42 + noise(470)*0.25 + noise(165)*0.11 + noise(58)*0.045
    # Vary the height of the divide less on already high natural peaks.
    rise = np.clip(0.76*(2540-base) + 196*noise(3420) + 175*rough, 125, 920)
    shoulder = np.clip(3020 + 797*noise(2400) + 500*rough, 1400, 4420)
    foothill = ramp(1 - np.maximum(dist-1150, 0)/shoulder)
    back = 1 - .56*ramp(-d/1020)
    # Continuous rock faces. Variable height and width, with an uninterrupted steep core.
    face = 221 + 138*ramp(.5 + .45*radial(rough))
    cliff = ramp(.5 - d/(face*.36))
    # Keep fine gullies on the shoulders but avoid cuts across the escarpment.
    soften = ramp((630-np.abs(d))/490)
    rise += (ndi.gaussian_filter(rise, 18)-rise)*soften
    spurs = np.maximum(0, 1-np.abs(noise(1060) + .34*noise(355) + .12*noise(125)))
    spurs *= (315 + 125*np.tanh(rough))*ramp((d-110)/570)
    uplift = ((rise+spurs)*foothill + face*cliff)*back
    return uplift, ramp((d-230)/920)


def beds(shape, tf, step, fade):
    lines, areas = [gpd.read_file(OUT/f"{name}.geojson").to_crs(CFG["epsg"])
                    for _, name, _ in HYDRO]
    def channel(geometry, sigma):
        a = rasterize(geometry, out_shape=shape, transform=tf, all_touched=True, dtype="uint8")
        return ndi.gaussian_filter(a.astype(np.float32), sigma/step)
    permanent = lines.fcode == 46006
    river = channel(areas.geometry, 7.5)
    streams = channel(lines.geometry[permanent], 6)
    seasonal = channel(lines.geometry[~permanent], 5)
    depth = np.maximum(2.65*river, np.maximum(1.55*streams, .66*seasonal))*fade
    return depth, [len(lines), len(areas)]


def reachable(z, step):
    """Optimistic traversal: any of the four triangles, 55 degrees and corner hops."""
    limit = (np.tan(np.deg2rad(55))*step)**2
    dx = np.square(np.diff(z, axis=1))
    dy = np.square(np.diff(z, axis=0))
    # Minimum slope over both triangulations, even where UE only uses one.
    free = np.minimum(dx[1:], dx[:-1]) + np.minimum(dy[:, 1:], dy[:, :-1]) < limit
    # Bridge isolated steep cells for a conservative safety margin.
    free = ndi.binary_closing(free, np.ones((3, 3), bool), border_value=1)
    start = np.zeros_like(free)
    start[len(free)//2, len(free)//2] = True
    inside = ndi.binary_propagation(start, structure=np.ones((3, 3), bool), mask=free)
    if not inside[start].all() or inside.mean() < .60:
        raise ValueError("Interior inaccessible")
    if any(side.any() for side in (inside[0], inside[-1], inside[:, 0], inside[:, -1])):
        raise ValueError("Pass through perimeter")
    return inside


def preview(z, depth, step, folder=OUT):
    gy, gx = np.gradient(z, step)
    light = np.clip((.72 + .42*gx + .53*gy)/np.sqrt(1 + gx*gx + gy*gy), .06, 1)
    color = np.clip((z-1820)/850, 0, 1)
    rgb = np.stack([light*(145+115*color), light*(189+40*color), light*(144+54*color)], axis=2)
    rgb[depth > .18] = [46, 106, 158]
    Image.fromarray(rgb.astype("uint8")).resize((1600, 1600), Image.Resampling.LANCZOS).save(folder/"relief.png")


def build(offline):
    OUT.mkdir(parents=True, exist_ok=True)
    n, step, tf = layout(CFG)
    z = mosaic([acquire(offline)], CFG["epsg"], (n,n), tf)
    print("DEM", z.min(), z.max(), flush=True)
    encode(z, CFG["height_range_m"]).tofile(OUT/"source.r16")
    uplift, fade = rim(z)
    print("Rim", uplift.max(), flush=True)
    depth, features = beds(z.shape, tf, step, fade)
    print("Beds", features, depth.max(), flush=True)
    z += uplift
    z -= depth
    raw = encode(z, CFG["height_range_m"])
    write_tiles(OUT/"ue", raw, 3, False)
    write_tiles(OUT/"shared", raw, 4, True)
    for name, count, shared in [("ue",3,False), ("shared",4,True)]:
        if not np.array_equal(raw, read_tiles(OUT/name,n,count,shared)):
            raise ValueError("Tile mismatch")
    dims = ue_transform(CFG, step)
    exact = raw.astype(np.float32)*dims["z_step_m"] + CFG["height_range_m"][0]
    inside = reachable(exact, step)
    print("Inside", inside.mean(), flush=True)
    slope = np.hypot(*np.gradient(exact, step))
    spawnable = (ndi.maximum_filter(slope, size=5) < .08) & (ndi.maximum_filter(depth, size=9) < .01)
    row, col = np.nonzero(spawnable[:-1,:-1] & inside & (ndi.maximum_filter(depth, size=29)[:-1,:-1] > 1.5))
    i = np.argmin((row-n//2)**2+(col-n//2)**2)
    y, x = int(row[i]), int(col[i])
    spawn = [(x-n//2)*step*100, (y-n//2)*step*100, (float(exact[y,x])-1024)*100+155]
    preview(exact, depth, step)
    report = dict(config=CFG, unreal=dims, resolution=n, spawn_cm=spawn, ue_import="ue/dem_x<x>_y<y>.r16",
                  min_m=float(exact.min()), max_m=float(exact.max()), features=features,
                  interior_km2=float(inside.mean()*1024), inner_gentle=float((slope[508:-508,508:-508]<.15).mean()),
                  tile_sha256={p.name:sha(p) for p in sorted((OUT/"ue").glob("*.r16"))})
    (OUT/"manifest.json").write_text(json.dumps(report, indent=2))
    print(report)


def check(path):
    n, step, _ = layout(CFG)
    raw = read_tiles(OUT/"ue", n, 3, False)
    if not np.array_equal(raw, np.fromfile(path, "<u2").reshape(n,n)):
        raise ValueError("Height mismatch after import")
    inside = reachable(raw.astype(np.float32)*ue_transform(CFG,step)["z_step_m"], step)
    print(f"Exact {raw.size} samples; closed boundary, {inside.mean()*1024:.1f} km2 inside")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--offline", action="store_true")
    parser.add_argument("--check", type=Path)
    args = parser.parse_args()
    if args.check:
        check(args.check)
    else:
        build(args.offline)
