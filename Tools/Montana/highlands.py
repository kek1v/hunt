"""Non-destructive relief and outcrop bake on the existing Big Hole terrain."""
import json
import numpy as np
from scipy import ndimage as ndi

from river_field import WATER, RECORD
from terrain import sha, layout
from valley import CFG, OUT, ramp, preview, reachable

DEST = OUT/"Highlands"
DZ = .046875


def relief(z, distance, step):
    n = len(z)
    rng = np.random.default_rng(43371)

    def noise(wavelength):
        k = round(32000/wavelength)+1
        return ndi.zoom(rng.standard_normal((k,k),dtype=np.float32), n/k, order=3)

    # Modulate ridge orientation and spacing across the basin. Preserve pockets of meadow.
    axis = np.linspace(-16000,16000,n,dtype=np.float32)
    x,y = axis[None,:],axis[:,None]
    edge = 16000-np.maximum(np.abs(x),np.abs(y))
    strength = (.13+.80*ramp(.59+.46*noise(1130)))*ramp((edge-2100)/2450)
    strength *= 1-.66*ramp((ndi.gaussian_filter(np.hypot(*np.gradient(z,step)),9)-.2)/.38)
    strength *= ramp((np.hypot(x-3763.78,y-566.93)-48)/110)
    strength *= ramp((distance-20)/87)

    warp = 240*noise(840)+54*noise(310)+15*noise(95)
    phase = (x*.83+y*.48+warp)*.0056
    ridge = .5+.5*np.cos(phase)
    long = ramp(.42+.38*noise(715)+.27*ridge)
    fold = noise(264)*.59+noise(134)*.24+noise(49)*.075
    crest = ramp(.42+fold*.42+.34*ridge)
    # Scale by distance to *all* surface triangles, with distinct widths for different features.
    low = ramp((distance-13)/138)
    hills = (70+82*long)*long*ramp((distance-5)/515)
    hills += (30+37*ridge)*crest*ramp(distance/232)
    hills += (13+10*ridge)*low*ramp(.4+.4*noise(101))
    scarp = ramp((fold+.48*ridge-.32)*3.1)
    hills += (10+29*long)*scarp*low
    hills += low*(2.4*noise(54)+.73*noise(25))
    return np.maximum(0,ndi.gaussian_filter(hills,1.45)*strength*.89)


def clusters(z,delta,dist,step):
    rng = np.random.default_rng(4521)
    gy,gx = np.gradient(z,step)
    slope = np.hypot(gx,gy)
    score = np.minimum(slope,.85)*ramp((delta-4)/28)*ramp((dist-72)/120)
    # Local maxima space the ledges out, avoiding a uniform scatter over meadows.
    score *= .58+.42*rng.random(score.shape,dtype=np.float32)
    j,i = np.nonzero((score>.285)&(score==ndi.maximum_filter(score,47)))
    blocks = {}
    n = len(z)
    half = n//2

    def ground(x,y):
        u,v = x/step+half,y/step+half
        a,b = int(u),int(v)
        u,v = u-a,v-b
        return float((1-max(u,v))*z[b,a]+abs(u-v)*z[b+(v>u),a+(u>=v)]+min(u,v)*z[b+1,a+1])

    def place(kind,x,y,height,angle,scale,pitch,roll):
        key = f"{int((y+16000)//4000)}_{int((x+16000)//4000)}"
        blocks.setdefault(key,{}).setdefault(kind,[]).append(
            [round(float(q),3) for q in [x*100,y*100,height*100,angle,pitch,roll,*scale]])

    # Bounds in metres for the three closed Nanite meshes.
    shapes = {"Rock_B":(1.0,.83,.88), "Rock_D":(.89,.81,.63), "Rock_E":(1.77,1.23,.87)}
    for b,a in zip(j,i):
        x,y = (a-half)*step,(b-half)*step
        fall = np.arctan2(-gy[b,a],-gx[b,a])
        size = rng.uniform(.85,1.48)*min(1.9,.78+slope[b,a])
        count = rng.integers(2,5)
        for k in range(count):
            angle = fall + np.pi/2 + rng.uniform(-.27,.27)
            tx,ty = np.cos(angle),np.sin(angle)
            start = (k-.5*(count-1))*8.7*size
            cx,cy = x+start*tx,y+start*ty
            kind = rng.choice(list(shapes))
            sx,sy,sz = size*rng.uniform([.86,1.12,1.10],[1.26,1.76,1.97])
            width,length,height = shapes[kind]
            # Embed each volume in the actual Landscape triangle at its centre.
            base = ground(cx,cy)+sz*(.20 if kind=="Rock_D" else .85)
            place("Ledge_"+kind,cx,cy,base,np.degrees(angle),
                  (13*sx/width,6.7*sy/length,6.9*sz/height),rng.uniform(-21,21),rng.uniform(-19,19))
        for k in range(rng.integers(5,13)):
            u,v = size*rng.uniform(4,17),size*rng.normal(0,9)
            px = x+np.cos(fall)*u-np.sin(fall)*v
            py = y+np.sin(fall)*u+np.cos(fall)*v
            if dist[round(py/step)+half,round(px/step)+half] < 42:
                continue
            r = size*rng.uniform(.65,2.85)
            place(rng.choice(["Rock_D","Rock_E"]),px,py,ground(px,py)-.07*r,
                  rng.uniform(-180,180),r*rng.uniform(.81,1.24,3),rng.uniform(-22,22),rng.uniform(-14,14))
    return blocks,len(i)


def low_outcrops(blocks,z,dist,step):
    """Small, partly buried rock clusters on open benches below the main ridges."""
    rng = np.random.default_rng(885)
    slope = np.hypot(*np.gradient(z,step))
    half = len(z)//2
    score = rng.random(z.shape,dtype=np.float32)*ramp((slope-.045)/.14)*ramp((.36-slope)/.15)
    score *= ramp((dist-26)/49)*ramp((230-dist)/107)
    j,i = np.nonzero((score>.53)&(score==ndi.maximum_filter(score,63)))
    sites = [(int(a),int(b)) for a,b in zip(i,j)]
    # Finer spacing around the player's first river crossing.
    for dx,dy in [(18,4),(25,-8),(-16,5),(-20,16),(31,15)]:
        sites.append((half+478+dx,half+72+dy))
    count = 0
    for a,b in sites:
        amount = 0
        for k in range(rng.integers(4,9)):
            u,v = a+rng.normal(0,.75),b+rng.normal(0,.51)
            px,py = (u-half)*step,(v-half)*step
            key = f"{int((py+16000)//4000)}_{int((px+16000)//4000)}"
            if key not in blocks or dist[round(v),round(u)]<28 or slope[round(v),round(u)]>.4:
                continue
            if np.hypot(px-3763.78,py-566.93)<62:
                continue
            kind = "Rock_E" if k<2 else "Rock_D"
            size = rng.uniform(1.9,3.85) if k<2 else rng.uniform(.56,1.85)
            x,y = int(u),int(v)
            f,g = u-x,v-y
            h = (1-max(f,g))*z[y,x]+abs(f-g)*z[y+int(g>f),x+int(f>=g)]+min(f,g)*z[y+1,x+1]
            row = [px*100,py*100,(h-.09*size)*100,rng.uniform(-180,180),
                   rng.uniform(-23,23),rng.uniform(-21,21),size,size*.91,size*rng.uniform(.8,1.4)]
            blocks[key].setdefault(kind,[]).append([round(float(t),3) for t in row])
            amount += 1
        count += int(amount>0)
    return count


def build():
    DEST.mkdir(exist_ok=True)
    meta = json.loads((WATER/"water.json").read_text())
    source = OUT/"reload.r16"
    if sha(source)!=meta["terrain_hash"] or sha(WATER/"field.bin")!=meta["field_hash"]:
        raise ValueError("Terrain/water mismatch")
    n,step,_ = layout(CFG)
    grid = np.fromfile(WATER/"field.bin",RECORD)
    mask = np.ones((n,n),bool)
    mask.flat[grid["key"]] = False
    dist = ndi.distance_transform_edt(mask).astype(np.float32)*step
    raw = np.fromfile(source,"<u2").reshape(n,n)
    z = raw.astype(np.float32)*DZ
    dz = np.rint(relief(z,dist,step)/DZ).astype(np.int32)
    merged = raw.astype(np.int32)+dz
    if merged.max()>65535 or dz.max()>32767 or dz[dist<=20].any():
        raise ValueError("Channel displacement or height overflow")
    (dz+32768).astype("<u2").tofile(DEST/"uplift.r16")
    merged.astype("<u2").tofile(DEST/"merged.r16")
    final = merged.astype(np.float32)*DZ
    inside = reachable(final,step)
    def stats(data):
        inner = np.hypot(*np.gradient(data,step))[508:-508,508:-508]
        return [float((inner<t).mean()) for t in (.15,.35,.7)]
    results = dict(before=stats(z),after=stats(final),inside_km2=float(inside.mean()*1024),
                   uplift_m=np.percentile(dz[508:-508,508:-508]*DZ,[50,75,90,99,100]).tolist(),
                   base_hash=meta["terrain_hash"],water_hash=meta["field_hash"])
    print(results,flush=True)
    depths = np.zeros_like(z)
    depths.flat[grid["key"]] = grid["depth"]*.01
    preview(final+1024,depths,step,DEST)
    blocks,count = clusters(final,final-z,dist,step)
    results.update(clusters=count,low_clusters=low_outcrops(blocks,final,dist,step),
                   instances=sum(len(a) for b in blocks.values() for a in b.values()))
    print(count,results["instances"],len(blocks),flush=True)
    (DEST/"relief.json").write_text(json.dumps(dict(results=results,blocks=blocks)))


if __name__=="__main__":
    build()
