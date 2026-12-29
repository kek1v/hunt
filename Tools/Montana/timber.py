"""Derive the final summer stands from the Forest + Vistas PCG candidates."""
import hashlib
import json
from pathlib import Path

import numpy as np
from scipy.ndimage import map_coordinates

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]/"Saved/Montana/Valley"


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def fields(seed):
    # Independent, non-repeating fields shared by every cell of the 32 km map.
    rng = np.random.default_rng(seed)
    return [(meters*100, rng.standard_normal((int(46000/meters)+6,)*2))
            for meters in (251, 43, 137)]


def mix(source, key, config, grids):
    # Keep world positions, radii and order bit-identical for PCG self-pruning.
    out = source.copy()
    x,y,_,_,scale,_,kind = out.T
    original = source[:,6]
    conifer = original < 3
    size = scale / np.choose(original.astype(int), [1.43,1.,.92,.96])
    rng = np.random.default_rng([config["seed"], *map(int,key.split("_"))])
    roll, form, age, jitter = rng.random((4,len(out)))
    ids = {k:i for i,k in enumerate(config["trees"],4)}

    def sample(step, grid):
        uv = np.array([.8*x-.6*y, .6*x+.8*y])/step + len(grid)/2
        return map_coordinates(grid,uv,order=1,mode="nearest")

    stand, pocket, variety = (sample(*g) for g in grids)
    pressure = np.clip(.028*np.exp(.96*stand + .97*pocket), .002, .24)
    dry = conifer & (roll < pressure)
    crowns = conifer & ~dry & (roll < pressure + config["crown_fraction"]*(1-pressure))
    tall = form < np.clip(.43+.35*variety,.08,.89)
    kind[crowns & tall] = ids["tall_crown"]
    kind[crowns & ~tall] = ids["open_crown"]
    scale[crowns] = np.clip(size[crowns]*.88,.54,1.12)
    kind[dry & (form < .52)] = ids["snag"]
    kind[dry & (form >= .52)] = ids["decayed"]
    scale[dry] = size[dry]*(.82+.29*jitter[dry])
    # Deeply planted root flares are unsuitable for the short stump scans.
    broken = dry & (original != 2) & (age < .24)
    short = broken & (age < .091)
    kind[broken] = ids["broken"]
    kind[short & (form < .5)] = ids["splinter"]
    kind[short & (form >= .5)] = ids["hollow"]
    scale[broken] = .78+.46*jitter[broken]
    return out


def main():
    cfg = HERE/"timber.json"
    config = json.loads(cfg.read_text())
    forest = json.loads((ROOT/"Forest/forest.json").read_text())
    vistas = json.loads((ROOT/"Vistas/vistas.json").read_text())["trees"]
    if forest["config"] != digest(HERE/"forest.json"):
        raise ValueError("Forest configuration changed")
    grids = fields(config["seed"])
    dest = ROOT/"Timber"
    dest.mkdir(exist_ok=True)
    tiles = {}
    for key,(_,stamp) in forest["tiles"].items():
        src = ROOT/"Forest"/(key+".bin")
        if key in vistas:
            before,after = vistas[key]
            if before != stamp:
                raise ValueError("Vistas source changed "+key)
            src,stamp = ROOT/"Vistas"/src.name,after
        if digest(src) != stamp:
            raise ValueError("Invalid source "+key)
        rows = mix(np.fromfile(src,"<f4").reshape(-1,7),key,config,grids)
        path = dest/src.name
        rows.tofile(path)
        tiles[key] = [stamp,digest(path)]
    (dest/cfg.name).write_text(json.dumps(dict(config=digest(cfg),tiles=tiles),indent=2))
    print("Derived",len(tiles),"forest cells")


if __name__ == "__main__":
    main()
