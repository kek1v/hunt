"""Bake Big Hole habitat weights and deterministic PCG input tiles in metres."""
import hashlib
import json
from pathlib import Path

import numpy as np
from PIL import Image
from scipy import ndimage as ndi

from river_field import RECORD, WATER

ROOT = WATER.parent
OUT = ROOT/"Forest"
CONFIG = Path(__file__).with_suffix(".json")
N, HALF, STEP = 4065, 2032, 32000/4064


def clip(v):
    return np.clip(v, 0, 1)


def surface(z, u, v):
    # Interpolate on the same two triangles as the Landscape and the river mesh.
    x, y = u.astype(int), v.astype(int)
    a, b = u-x, v-y
    return ((1-np.maximum(a,b))*z[y,x] + np.abs(a-b)*z[y+(b>a),x+(a>=b)]
            + np.minimum(a,b)*z[y+1,x+1])


def habitat(z, rng, relief):
    def noise(metres):
        k = round(32000/metres)
        return ndi.zoom(rng.standard_normal((k,k),dtype=np.float32), N/k, order=3)

    water = np.fromfile(WATER/"field.bin", RECORD)
    wet = np.zeros(z.shape,bool)
    wet.flat[water["key"]] = water["depth"] >= 0
    distance = ndi.distance_transform_edt(~wet).astype(np.float32)*STEP
    dry = ~ndi.maximum_filter(wet,3)
    gy,gx = np.gradient(z,STEP)
    grade = np.hypot(gy,gx)
    north = gy/(grade+.08)
    bank = np.exp(-distance/64)
    low = clip((ndi.gaussian_filter(z,6)-z)/6)
    moisture = clip(.28 + .56*bank + .21*north + .20*low + .09*noise(240))
    alpine = clip((1500-z)/280)
    soil = alpine*clip((.75-grade)/.32)*dry
    stands = noise(620)*.58 + noise(166)*.38 + noise(42)*.23
    patch = noise(27)
    quality = stands + .68*moisture + .52*clip(grade/.22) + .46*bank
    canopy = clip((quality-.78)*1.65)*soil
    # Keep meadows open but give the banks a mixture of shrubs and hardwoods.
    mixed = clip((1180-z)/270)*clip(1-grade*2)*clip(moisture+.36*bank+.23*noise(108))
    shrubs = clip(.17+.39*bank+.48*canopy+.36*patch+.25*moisture-.28)*soil
    turf = clip(.79+.17*patch+.17*moisture-.65*canopy)*clip((.63-grade)/.33)*dry*clip((1590-z)/360)
    # Protect the start, the walking route and outcrops before pruning.
    y,x = np.ogrid[:N,:N]
    along = (x-HALF)*STEP-3763.78
    across = (y-HALF)*STEP-566.93
    corridor = (along>-14)&(along<59)&(np.abs(across-.213*along)<10)
    shrubs[corridor] = canopy[corridor] = 0
    for groups in relief["blocks"].values():
        for kind,rows in groups.items():
            for px,py,_,_,_,_,sx,sy,_ in rows:
                i,j = round(px/100/STEP)+HALF,round(py/100/STEP)+HALF
                r = max(1,round(max(sx,sy)*.85/STEP)) if kind.startswith("Ledge") else 1
                canopy[max(0,j-r):j+r+1,max(0,i-r):i+r+1] = 0
    rgb = np.zeros((4096,4096,3),np.uint8)
    for i,m in enumerate((turf,shrubs,canopy)):
        rgb[:N,:N,i] = np.rint(m*255)
    assert not rgb[:N,:N][wet].any()
    Image.fromarray(rgb).save(OUT/"T_BigHoleBiomes.png")
    return canopy, mixed


def tile(z, canopy, mixed, tx, ty, rng):
    # Shared lattice across tiles. Reserve at least 2 m on either side of a PCG partition.
    n = 120
    a,b = np.meshgrid(np.arange(n), np.arange(n))
    def jitter(axis, origin):
        return origin + np.clip((axis.ravel()+rng.uniform(.035,.965,n*n))*1000/n,2,998)
    x,y = jitter(a,tx),jitter(b,ty)
    u,v = x/STEP+HALF,y/STEP+HALF
    ix,iy = np.rint(u).astype(int),np.rint(v).astype(int)
    keep = rng.random(x.size)<canopy[iy,ix]*.93
    count = int(keep.sum())
    h = surface(z,u[keep],v[keep])
    kind = rng.choice(3,count,p=[.49,.36,.15])
    kind[rng.random(count)<.72*mixed[iy[keep],ix[keep]]] = 3
    scale = rng.triangular(.53,1.02,1.34,count)*np.choose(kind,[1.43,1.,.92,.96])
    radius = np.clip(scale*np.choose(kind,[112,150,186,204]),83,198)
    points = np.column_stack((x[keep]*100,y[keep]*100,h*100-np.choose(kind,[6,9,23,10])*scale,
                              rng.uniform(-180,180,count),scale,radius,kind)).astype("<f4")
    rng.shuffle(points)
    return points


def main():
    OUT.mkdir(exist_ok=True)
    cfg = json.loads(CONFIG.read_text())
    assert list(cfg["trees"]) == ["spruce","fir","hemlock","broadleaf"]
    heights = ROOT/"Highlands/merged.r16"
    rocks = ROOT/"Highlands/relief.json"
    def digest(path):
        return hashlib.sha256(path.read_bytes()).hexdigest()
    z = np.fromfile(heights,"<u2").reshape(N,N).astype(np.float32)*.046875
    relief = json.loads(rocks.read_text())
    assert digest(WATER/"field.bin")==relief["results"]["water_hash"]
    canopy,mixed = habitat(z,np.random.default_rng(cfg["seed"]),relief)
    tiles = {}
    counts = np.zeros(4,np.int64)
    for j in range(32):
        for i in range(32):
            points = tile(z,canopy,mixed,(i-16)*1000,(j-16)*1000,np.random.default_rng([cfg["seed"],i,j]))
            if not len(points):
                continue
            counts += np.bincount(points[:,6].astype(int),minlength=4)
            key = f"{j:02}_{i:02}"
            path = OUT/(key+".bin")
            points.tofile(path)
            tiles[key] = [len(points),digest(path)]
    meta = dict(tiles=tiles, counts=counts.tolist(), config=digest(CONFIG),height=digest(heights),
                rocks=digest(rocks),mask=digest(OUT/"T_BigHoleBiomes.png"))
    (OUT/"forest.json").write_text(json.dumps(meta,indent=2))
    print(len(tiles),"tiles",counts,counts.sum(),"candidates. Open ground",round((canopy==0).mean(),3))


if __name__ == "__main__":
    main()
