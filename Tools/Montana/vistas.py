"""Local landform, headwater and planting pass over the Big Hole forest bake."""
import json
import numpy as np
from PIL import Image
from scipy import ndimage as ndi
from scipy.interpolate import PchipInterpolator

from forest import HALF, N, STEP, ROOT, surface, clip
from highlands import DZ, DEST
from river_field import RECORD, WATER
from terrain import sha
from valley import ramp

OUT = ROOT/"Vistas"
# One 2 km Landscape proxy, NW corner at (2000,-2000) metres.
S = np.s_[HALF-254:HALF+1, HALF+254:HALF+509]
Y, X = np.mgrid[-254:1,254:509]*STEP
VIEWS = [(3505,-1095,-28), (3500,-840,36)]


def blend(a, b, t):
    return a+(b-a)*t


def hill(base, protected):
    # Long southwest approach, broken north rim and two separate grassy noses.
    u, v = X-3350, Y+985
    rng = np.random.default_rng(18547)
    def noise(k):
        return ndi.zoom(rng.normal(size=(k,k)),255/k,order=3)
    broad, fine = noise(15), noise(49)
    a = u+.3*v+19*broad+5*fine
    b = v+.08*u+13*broad
    d = np.hypot(a/np.where(a<0,550,535), b/np.where(b<0,680,815))
    mass = ramp((1-d)/.8)
    h = blend(base,1002+9*broad+2.4*fine+noise(107)*.65,mass)
    h += 20*ramp((.82-d)/.41)*ramp((-u-35)/141)
    for x,y,yaw in VIEWS:
        theta = np.deg2rad(yaw)
        r = (X-x)*np.cos(theta)+(Y-y)*np.sin(theta)
        s = (Y-y)*np.cos(theta)-(X-x)*np.sin(theta)
        radius = np.hypot((r+84)/195,s/100)
        ledge = 1007-.05*r-.0007*s*s-27*ramp((r-6+.08*s+fine*3)/39)
        ledge += 2*fine*ramp((np.abs(s)-15)/40)
        h = blend(h,ledge,ramp((1-radius)/.51))
    return blend(base,h,ramp((ndi.distance_transform_edt(~protected)*STEP-20)/105))


def headwater(h):
    # Shape the waterline and the thalweg together. Each X column drops downstream.
    def curve(points):
        a,b = np.array(points).T
        return PchipInterpolator(a,b)(np.clip(X,a[0],a[-1]))
    axis = curve([(3252,-998),(3300,-982),(3365,-986),(3410,-976),(3450,-989),
                  (3500,-961),(3560,-975),(3600,-965),(3640,-978),(3710,-934),
                  (3770,-953),(3840,-913),(3890,-948),(3920,-941),(3945,-937)])
    level = curve([(3252,1006),(3279,1001),(3295,999),(3405,999),(3440,998.5),
                   (3490,996),(3520,991),(3535,970),(3550,969),(3585,953),
                   (3600,931),(3620,930),(3670,903),(3730,867),(3790,846),
                   (3860,838),(3910,836.2),(3945,835.29)])
    offset = np.abs(Y-axis)
    width = 8.6+.7*np.sin(X/13)+5*np.exp(-((X-3550)/13)**2)+7*np.exp(-((X-3616)/12)**2)
    width = blend(width,8.8,ramp((X-3900)/30))
    cut = np.minimum(width-offset,np.minimum(X-3255,501*STEP-X+3))
    # A sheltered cove below the spring and a shallower southern shelf.
    u = X-3347
    v = Y+985-6*np.sin(u/15)
    shore = 37-np.hypot(.62*u,v)+2*np.sin(Y/7)+2.5*np.cos(X/9)
    bank = np.maximum(cut,shore)
    channel = .085*cut + .45*ramp((width-8)/6)
    pond = 2.85*np.tanh(shore/22)
    depth = np.maximum(channel,pond)
    target = level-np.where(bank>=0,depth,.18*bank)
    h = blend(h,target,ramp((bank+46)/34)*ramp((502*STEP-X)/STEP))
    # Keep the final seam on the west edge of the existing wet cells.
    depth = np.where((bank>-1)&(X<=501*STEP),level-np.rint(h/DZ)*DZ,-1)
    dy = np.gradient(axis,STEP,axis=1)
    speed = .55+2.4*clip(-np.gradient(level,STEP,axis=1))
    speed = blend(speed,.045,ramp((shore+3)/12))
    vx = speed/np.hypot(1,dy)
    return h,level,depth,np.stack((vx,dy*vx),axis=-1)


def water(records, level, bed, depth, flow):
    wet = depth>0
    cells = wet[1:,1:] | wet[:-1,1:] | wet[1:,:-1] | wet[:-1,:-1]
    # East of the seam the original mesh already covers the channel.
    cells[:,501-254:] = False
    j,i = np.nonzero(cells)
    corners = (j[:,None]+HALF-254+[0,0,1,1])*N+i[:,None]+HALF+254+[0,1,0,1]
    ids,indices = np.unique(corners,return_inverse=True)
    tri = indices.reshape(-1,4)[:,[0,3,1,0,2,3]].astype('<i4')
    row,col = ids//N-HALF+254,ids%N-HALF-254
    tile = np.empty(len(ids),RECORD)
    tile["key"] = ids
    tile["z"] = level[row,col]*100
    tile["flow"] = np.rint(flow[row,col]*100)
    shared = np.isin(ids,records["key"])
    assert np.array_equal(shared,col==501-254)
    old = np.searchsorted(records["key"],ids[shared])
    tile[shared] = records[old]
    tile["depth"] = tile["z"]-bed[row,col]*100
    records[old] = tile[shared]
    assert np.all((tile["depth"]>0)==wet[row,col])
    merged = np.concatenate((records,tile[~shared]))
    merged.sort(order="key")
    merged.tofile(OUT/"field.bin")
    with (OUT/"BigHole_Spring.bin").open("wb") as dst:
        tile.tofile(dst)
        tri.tofile(dst)
    return dict(name="BigHole_Spring",origin=[350000,-100000,0],vertices=len(ids),faces=len(tri)*2)


def plant(base, bed, wet):
    forest = ROOT/"Forest"
    atlas = np.array(Image.open(forest/"T_BigHoleBiomes.png"))
    local = atlas[S]
    slope = np.hypot(*np.gradient(bed,STEP))
    water = ndi.maximum_filter(wet,3)
    opening = np.hypot((X-3355)/118,(Y+985)/76)<1
    for x,y,yaw in VIEWS:
        theta = np.deg2rad(yaw)
        r = (X-x)*np.cos(theta)+(Y-y)*np.sin(theta)
        s = (Y-y)*np.cos(theta)-(X-x)*np.sin(theta)
        opening |= (r>-52)&(r<225)&(np.abs(s)<30+.71*np.maximum(0,r))
    changed = ndi.maximum_filter(base!=bed,3)
    local[changed] = np.rint(local[changed]*clip((.81-slope[changed])/.34)[:,None])
    local[opening,0] = np.maximum(local[opening,0],np.rint(175*clip((.53-slope[opening])/.31)))
    local[opening,1:] = 0
    local[water] = 0
    Image.fromarray(atlas).save(OUT/"T_BigHoleBiomes.png")
    exclude = opening | water | (changed & (slope>.61))
    tiles = {}
    for key in ("14_18","14_19","15_18","15_19"):
        path = forest/(key+".bin")
        points = np.fromfile(path,"<f4").reshape(-1,7)
        u,v = points[:,:2].T.astype(float)/(100*STEP)
        u -= 254
        v += 254
        points[:,2] += 100*surface(bed-base,u,v)
        keep = ~exclude[np.rint(v).astype(int),np.rint(u).astype(int)]
        result = OUT/path.name
        points[keep].tofile(result)
        tiles[key] = [sha(path),sha(result)]
    return tiles


def rocks(bed):
    rng = np.random.default_rng(3109)
    groups = {}
    def place(x,y,size):
        kind = "Rock_E" if size>2 else "Rock_D"
        h = surface(bed,np.float64(x/STEP-254),np.float64(y/STEP+254))
        row = [x*100,y*100,(h-.14*size)*100,rng.uniform(-180,180),
               rng.uniform(-13,13),rng.uniform(-17,17),size,size*.86,size*rng.uniform(.78,1.28)]
        groups.setdefault(kind,[]).append([round(float(c),3) for c in row])

    # Exposed spring, pocket beaches, plunge pools and the shoulders of each overlook.
    for x,y,size in [(3254,-997,6),(3260,-1004,4),(3267,-988,3.5),(3290,-1003,2.6),
                     (3320,-1023,3.6),(3365,-942,2.1),(3398,-1001,3),(3420,-968,2.5),
                     (3522,-981,6),(3534,-952,7),(3543,-990,5),(3586,-951,6),
                     (3595,-982,6),(3610,-944,4),(3515,-1077,4),(3493,-1112,3),
                     (3485,-824,3.5),(3514,-853,4)]:
        place(x,y,size)
        for _ in range(7):
            dx,dy = rng.normal(0,size*.85,2)
            place(x+dx,y+dy,size*rng.uniform(.14,.59))
    # Fractured shelves cut into the edges of both chutes. Keep the centre open.
    for x,y,side,size in [(3518,-974,-1,6),(3523,-955,1,7),(3529,-982,-1,10),
                          (3532,-958,1,6),(3539,-983,-1,5),(3559,-964,1,4),
                          (3569,-981,-1,7),(3573,-963,1,5),(3580,-979,-1,9),
                          (3587,-958,1,8),(3591,-973,-1,6),(3596,-956,1,9),
                          (3600,-980,-1,10),(3605,-954,1,4)]:
        for i in range(4):
            px = x+rng.normal(0,2.8)
            py = y+side*rng.uniform(-1,8)
            h = surface(bed,np.float64(px/STEP-254),np.float64(py/STEP+254))
            s = size*rng.uniform(.65,1.38)
            row = [px*100,py*100,(h+.05*s)*100,rng.uniform(-30,30),rng.uniform(-34,-8),
                   rng.uniform(-22,22),s*1.38,s,s*rng.uniform(.86,1.62)]
            groups.setdefault("Ledge_Rock_B",[]).append([round(float(c),3) for c in row])
    return groups


def banks(bed, wet):
    rng = np.random.default_rng(415)
    groups = {}
    def place(kind,x,y,scale):
        h = surface(bed,np.float64(x/STEP-254),np.float64(y/STEP+254))
        row = [x*100,y*100,h*100-8*scale,rng.uniform(-180,180),scale]
        groups.setdefault(kind,[]).append([round(float(c),3) for c in row])

    # Leave a central viewing angle clear from standing height on both ledges.
    for x,y,yaw in VIEWS:
        t = np.deg2rad(yaw)
        for forward,side,kind,size in [(8,-8,"spruce",1.12),(12,-13,"fir",.81),
                                       (7,8,"broadleaf",.82),(13,13,"spruce",1.14)]:
            px = x+forward*np.cos(t)-side*np.sin(t)
            py = y+forward*np.sin(t)+side*np.cos(t)
            place(kind,px,py,size)
            for _ in range(6):
                dx,dy = rng.normal(0,1.4,2)
                place("Bush_A",px+dx,py+dy,rng.uniform(.56,1.2))

    distance = ndi.distance_transform_edt(~wet)*STEP
    slope = np.hypot(*np.gradient(bed,STEP))
    for j,i in zip(*np.where((distance>0)&(distance<18)&(X<3660)&(slope<.46))):
        x,y = X[j,i],Y[j,i]
        if rng.random()<.48 or np.hypot(x-3299,y+1016)<9:
            continue
        if distance[j,i]>11 and X[j,i]<3430 and rng.random()<.56:
            place(rng.choice(["broadleaf","fir","spruce"]),x,y,rng.uniform(.66,1.12))
        for _ in range(5):
            dx,dy = rng.normal(0,1.6,2)
            place(rng.choice(["Bush_A","Bush_D"]),x+dx,y+dy,rng.uniform(.7,1.43))
    return groups


def check_approach(bed,wet):
    # Require both Landscape triangles to be gentle, with one dry cell of clearance.
    a,b,c,d = bed[:-1,:-1],bed[:-1,1:],bed[1:,:-1],bed[1:,1:]
    grade = np.maximum(np.hypot(b-a,d-b),np.hypot(c-a,d-c))/STEP
    dry = ~ndi.maximum_filter(wet,3)[:-1,:-1]
    groups,_ = ndi.label(dry & (grade<np.tan(np.deg2rad(25))))
    def region(x,y):
        return groups[int(y/STEP+254),int(x/STEP-254)]
    start = region(3200,-160)
    assert start and region(3310,-1030)==start and all(region(x,y)==start for x,y,_ in VIEWS)


def build():
    OUT.mkdir(exist_ok=True)
    orig = np.fromfile(DEST/"merged.r16","<u2").reshape(N,N)
    layer = np.fromfile(DEST/"uplift.r16","<u2").reshape(N,N)
    records = np.fromfile(WATER/"field.bin",RECORD)
    info = json.loads((DEST/"relief.json").read_text())
    assert sha(WATER/"field.bin")==info["results"]["water_hash"]
    protection = np.zeros((N,N),bool)
    protection.flat[records["key"]] = True
    for rows in info["blocks"]["3_4"].values():
        for x,y,*_ in rows:
            protection[HALF+round(y/100/STEP),HALF+round(x/100/STEP)] = True
    base = orig[S]*DZ
    h,level,depth,flow = headwater(hill(base,protection[S]))
    bed = np.rint(h/DZ)*DZ
    delta = np.rint((bed-base)/DZ).astype(int)
    assert not delta[protection[S] & (X<501*STEP)].any()
    assert not delta[(X>501*STEP)].any()
    assert not delta[[0,-1],:].any() and not delta[:,[0,-1]].any()
    assert ((layer[S]+delta>=0)&(layer[S]+delta<65536)).all()
    layer[S] = layer[S]+delta
    layer.tofile(OUT/"uplift.r16")
    orig[S] = orig[S]+delta
    orig.tofile(OUT/"merged.r16")
    tile = water(records,level,bed,depth,flow)
    wet = depth>0
    assert ndi.label(wet)[1]==1 and wet[:,501-254].any()
    check_approach(bed,wet | protection[S])
    report = dict(tile=tile,n=N,step_cm=STEP*100,trees=plant(base,bed,wet),rocks=rocks(bed),banks=banks(bed,wet),
                  field=sha(OUT/"field.bin"),mesh=sha(OUT/"BigHole_Spring.bin"))
    (OUT/"vistas.json").write_text(json.dumps(report,indent=2))
    print(tile,"Peak",bed.max(),"Wet vertices",wet.sum())


if __name__=="__main__":
    build()
