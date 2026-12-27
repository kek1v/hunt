"""Bake one continuous terrain-aligned river surface for the Big Hole level."""
import argparse
import json
import numpy as np
import geopandas as gpd
import shapely
from scipy import ndimage as ndi
from rasterio.features import rasterize
from sources import NHD, fetch, session, sha
from terrain import layout, read_tiles
from valley import OUT, CFG, acquire, beds, rim

WATER = OUT / "Water"
AXES = "8c3210312697a2f3c9295ba6de016cd8ee017e7e30dd669b5606d4a39572022b"
RECORD = np.dtype([("key","<u4"), ("z","<f4"), ("depth","<f4"), ("flow","<i2",2)])


def axes(offline):
    params = dict(geometry="286000,5034000,318000,5066000", inSR=26912,
                  geometryType="esriGeometryEnvelope", spatialRel="esriSpatialRelIntersects",
                  outSR=4326, where="ftype=558", outFields="objectid,gnis_name,flowdir", f="geojson")
    with session() as s:
        path = fetch(s, f"{NHD}/6/query", OUT/"axes.geojson", AXES, offline, params)
    df = gpd.read_file(path).to_crs(CFG["epsg"])
    if not (df.flowdir == 1).all():
        raise ValueError("Expected downstream NHD paths")
    return df


def currents(n, step, tf, surface, depth, paths, streams):
    # Integrate signed line segments onto the same grid. Wider rivers dominate at joins.
    field = np.zeros((2,n,n), np.float32)
    for df, weight in [(streams[streams.fcode!=46006], .45), (streams[streams.fcode==46006], 1), (paths, 2.3)]:
        xy, ids = shapely.get_coordinates(df.geometry.segmentize(step*.45), return_index=True)
        u, v = (~tf)*(xy[:,0],xy[:,1])
        dx, dy = np.diff(u), np.diff(v)
        i = np.floor((u[1:]+u[:-1])*.5).astype(int)
        j = np.floor((v[1:]+v[:-1])*.5).astype(int)
        keep = (np.diff(ids)==0)&(i>=0)&(j>=0)&(i<n)&(j<n)
        for target, delta in zip(field, (dx,dy)):
            np.add.at(target, (j[keep],i[keep]), delta[keep]*weight)
    for a in field:
        ndi.gaussian_filter(a,1.55,output=a)
    x, y = field
    # Follow the local downhill direction where the modified terrain reverses a reach.
    gy,gx = np.gradient(ndi.gaussian_filter(surface,1.65),step)
    slope = np.hypot(gx,gy)
    mag = np.hypot(x,y)
    x /= np.maximum(.0001,mag)
    y /= np.maximum(.0001,mag)
    correction = np.clip((x*gx+y*gy+.001)*70,0,1)
    correction[mag < .002] = 1
    for a,g in [(x,gx),(y,gy)]:
        a *= 1-correction
        a -= correction*g/np.maximum(slope,.0001)
        ndi.gaussian_filter(a,.8,output=a)
    grade = np.maximum(0,-x*gx-y*gy)
    speed = np.clip(.32+4.5*np.sqrt(grade)+.20*depth,.25,2.55)
    speed *= .28+.72*np.clip(depth/.55,0,1)
    field *= speed / np.maximum(.65,np.hypot(x,y))
    return field


def write_surface(surface, depth, flow, step, folder):
    n = len(surface)
    wet = depth > 0
    cells = wet[:-1,:-1] | wet[1:,:-1] | wet[:-1,1:] | wet[1:,1:]
    used = np.zeros_like(wet)
    for y in range(2):
        for x in range(2):
            used[y:y+n-1,x:x+n-1] |= cells
    j,i = np.nonzero(used)
    data = np.empty(len(j), RECORD)
    data["key"] = j*n+i
    data["z"] = surface[j,i]*100
    data["depth"] = depth[j,i]*100
    data["flow"] = np.rint(flow[:,j,i].T*100)
    data.tofile(folder/"field.bin")
    lookup = np.full(used.shape,-1,np.int32)
    lookup[j,i] = np.arange(len(j))
    # All four corners exist even at the waterline. Landscape uses the NW-SE diagonal.
    tiles = []
    total = 0
    for row in range(8):
        for col in range(8):
            start = (n-1)//8
            y,x = row*start,col*start
            b,a = np.nonzero(cells[y:y+start,x:x+start])
            if not len(a):
                continue
            idx = lookup[b[:,None]+y+[0,0,1,1],a[:,None]+x+[0,1,0,1]]
            ids, local = np.unique(idx.ravel(), return_inverse=True)
            if ids[0]<0:
                raise ValueError("Unbound vertex")
            tri = local.reshape(-1,4)[:,[0,3,1,0,2,3]].astype("<i4")
            name = f"BigHole_{row}_{col}"
            with (folder/(name+".bin")).open("wb") as dst:
                data[ids].tofile(dst)
                tri.tofile(dst)
            tiles.append(dict(name=name, vertices=len(ids), faces=2*len(a),
                              origin=[(col-3.5)*start*step*100,(row-3.5)*start*step*100,0]))
            total += len(a)
    if total != cells.sum():
        raise ValueError("Tile coverage")
    return dict(tiles=tiles, vertices=len(data), triangles=total*2,
                wet=int(wet.sum()), n=n, step_cm=step*100, field_hash=sha(folder/"field.bin"))


def bake(offline):
    WATER.mkdir(exist_ok=True)
    n, step, tf = layout(CFG)
    acquire(offline)
    paths = axes(offline)
    lines = gpd.read_file(OUT/"flow.geojson").to_crs(CFG["epsg"])
    raw = read_tiles(OUT/"ue",n,3,False)
    if not np.array_equal(raw,np.fromfile(OUT/"reload.r16","<u2").reshape(n,n)):
        raise ValueError("Editor terrain is not the expected bake")
    bed = raw.astype(np.float32)*.046875
    source = np.fromfile(OUT/"source.r16","<u2").reshape(n,n).astype(np.float32)*.046875+1024
    _, fade = rim(source)
    cut, _ = beds(bed.shape, tf, step, fade)
    # Use uncarved banks for the free surface. Smooth noise within the channel,
    # retaining a signed depth on dry vertices for exact shoreline intersection.
    base = bed+cut
    reach = rasterize(lines.geometry,out_shape=bed.shape,transform=tf,all_touched=True)
    margin = .172+.18*np.minimum(cut,1)
    target = ndi.gaussian_filter(base,.95)-margin
    depth = np.clip(target-bed,.60*cut-.135,cut-.13)
    core = (reach>0)&(fade>.45)
    depth[core] = np.maximum(depth[core],.105*fade[core])
    depth[fade<.15] = -.14
    surface = bed+depth
    flow = currents(n,step,tf,surface,depth,paths,lines)
    report = write_surface(surface,depth,flow,step,WATER)
    report.update(stream_records=len(lines),river_paths=len(paths),terrain_hash=sha(OUT/"reload.r16"),
                  velocity_m_s=np.percentile(np.hypot(*flow)[depth>0],[5,50,95]).tolist())
    print({k:v for k,v in report.items() if k!='tiles'})
    (WATER/"water.json").write_text(json.dumps(report,indent=2))


if __name__=="__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--offline", action="store_true")
    bake(parser.parse_args().offline)
