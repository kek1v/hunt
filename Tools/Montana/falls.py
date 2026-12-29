"""Big Hole waterfall layout. World metres, converted to centimetres on import."""
import math
import struct

# Each shelf catches part of the falling sheet. X is downstream.
BOULDERS = ((3525,-970,4.5),(3531,-963,3.8),(3539,-973,5.0),
            (3574,-970,3.2),(3588,-966,5.1),(3594,-969,4.3),(3603,-961,5.3))
POOLS = ((3537,-969),(3601,-965))
# Deliberately leave the open water of the pond quiet.
REACHES = (
    ((3261,-994),(3293,-985)),
    ((3406,-977),(3451,-988),(3491,-963),(3514,-965)),
    ((3551,-974),(3580,-970)),
    ((3619,-970),(3655,-973),(3701,-937),(3746,-951),
     (3771,-953),(3803,-934),(3842,-915),(3892,-948),(3942,-938)),
)


def surface_sampler(path, report):
    # Reuse the exact mesh vertices including the NW-SE diagonal on the banks.
    count = report["tile"]["vertices"]
    n = report["n"]
    step = report["step_cm"]/100
    with path.open("rb") as stream:
        grid = {key:(z/100,d/100) for key,z,d,_,_ in struct.iter_unpack("<Iffhh",stream.read(count*16))}

    def sample(x,y):
        u,v = x/step+n//2,y/step+n//2
        a,b = u%1,v%1
        key = int(v)*n+int(u)
        indices = (key,key+(1 if a>=b else n),key+n+1)
        weights = (1-max(a,b),abs(a-b),min(a,b))
        z,depth = (sum(grid[i][c]*w for i,w in zip(indices,weights)) for c in range(2))
        if depth<=0:
            raise ValueError(f"Dry impact at {x}, {y}")
        return z
    return sample


def spray_points(sample):
    for (x,y),offsets in zip(POOLS,(((1,-1),(0,3.5),(3,6)),((0,-6),(1,-2),(4,1)))):
        for dx,dy in offsets:
            yield x+dx,y+dy,sample(x+dx,y+dy)+.32
    for x,y,size in BOULDERS:
        hit = x-size*.18
        yield hit,y,sample(hit,y)+.34


def sounds(sample):
    for (x,y),name,pitch in zip(POOLS,("FallsUpper","FallsLower"),(1.04,.94)):
        p = x,y,sample(x,y)+1.5
        yield name,p,p,15,210,.82,pitch
    i = 0
    for reach in REACHES:
        for a,b in zip(reach,reach[1:]):
            start,end = ((*p,sample(*p)+.3) for p in (a,b))
            if math.dist(start,end)>70:
                raise ValueError("Split long reach to keep the emitter near the listener")
            gain = .32 if 3500 < end[0] and start[0] < 3650 else .68
            yield "Brook"+"ABC"[i%3],start,end,7,39,gain,(1.02,.96,1.09,.99)[i%4]
            i += 1


def foam_shader():
    # Divert the texture on either side of each rock. Leave a darker core between
    # two downstream ribbons and let their separation decay after the impact.
    wakes = []
    for x,y,size in BOULDERS:
        wakes.append(f"""
    d = (p.xy-float2({x},{y}))/{size};
    w = saturate(1-abs(d.x-.46)*.83);
    r = abs(d.y)-.38*w;
    bend += w*clamp(d.y*5,-1,1)*saturate(1-abs(d.y)) * {size*.44};
    crest = max(crest,w*saturate(1-abs(r)*5));
    shadow = max(shadow,w*saturate(-r*4)*smoothstep(-.2,.32,d.x));
""")
    return """
float3 p = P.xyz * .01;
float speed = smoothstep(.85,2.85,length(Velocity.xy));
float bend=0, crest=0, shadow=0;
if (p.x>3517 && p.x<3615) {
    float2 d;
    float r,w;
""" + "\n".join(wakes) + """
}
float2 q = float2(p.x-p.z,p.y-bend);
float2 eddy = Texture2DSample(Waves,WavesSampler,(q-float2(2.2*Clock,0))/float2(45,17)).rg-.5;
q += eddy*2.7;
float2 coarse = Texture2DSample(Waves,WavesSampler,(q-float2(7.9*Clock,0))/float2(32,3.75)).rg-.5;
float2 fine = Texture2DSample(Waves,WavesSampler,(q+coarse*.74-float2(11.1*Clock,0))/float2(6.4,1.85)).rg-.5;
float breakup = dot(coarse,float2(3.2,2.9))+dot(fine,float2(2.3,-1.8))+eddy.y*2.8;
float sheet = speed*(.055+.81*smoothstep(-.38,.83,breakup))*(1-.91*shadow);
float2 centre = p.x<3560 ? float2(%s,%s) : float2(%s,%s);
float2 delta = p.xy-centre;
float radius = length((delta+eddy*4)*float2(.73,1));
float band = sin(3.2*radius-Clock*4.7+breakup*3);
float churn = (1-smoothstep(2,14,radius+breakup*2))*smoothstep(-3,1,delta.x);
float patches = smoothstep(-.65,.82,breakup+band*.25+churn*.6);
float foam = max(crest*(.76+.24*patches),churn*(.13+.84*patches));
return saturate(sheet+(1-sheet)*foam);
""" % (*POOLS[0],*POOLS[1])


def sheet_normal(code):
    # The parent river material assumes horizontal water. Rotate the ripples
    # onto the downward-facing runs without changing the shared river asset.
    marker = "return normalize(float3((big+"
    if "float3 sheetNormal" in code:
        return code
    if marker not in code:
        raise ValueError("Unexpected Big Hole river normal")
    return code.split(marker)[0]+"""
float3 sheetNormal = normalize(Parameters.TangentToWorld[2]);
sheetNormal *= sheetNormal.z<0 ? -1 : 1;
float3 tangent = normalize(float3(sheetNormal.z,0,-sheetNormal.x));
float2 ripple = (big+mul(small,rot)*.68+warp*.32)*strength;
return normalize(sheetNormal+tangent*ripple.x+cross(sheetNormal,tangent)*ripple.y);
"""
