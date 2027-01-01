// M_BigHoleRiver custom node. XY = world-space slope, Z = foam, W = roughness.
// Positions and depth buffers are in cm. Mesh UV1 and wind are in metres per second.
float2 p = RiverPos.xy * 0.01;
float2 flow = CurrentXY.xy;
float speed = length(flow);
float2 along = flow / max(speed, 0.01);
float depth = Aux.r * 4.2;
float riffle = Aux.g;
float wake = Aux.b;
float camDist = length(RiverPos.xyz - CamPos.xyz) * 0.01;
float nearDetail = 1.0 - smoothstep(10.0, 55.0, camDist);
float wind = saturate(length(Wind.xy) / 10.0);
float waterPath = max(SceneZ - WaterZ, 0.0) * 0.01;
float contact = (1.0 - smoothstep(0.025, 0.32, waterPath)) * smoothstep(0.0, 0.025, waterPath);
float moving = smoothstep(0.14, 1.65, speed);
float shallow = 1.0 - smoothstep(0.12, 1.25, depth);
float fast = smoothstep(0.42, 1.03, speed * rsqrt(9.81 * max(0.075, depth)));
float broken = saturate(riffle * 0.82 + wake * 0.74 + fast * 0.44);

// Displace a pair of staggered phases by velocity times elapsed seconds. A phase has
// zero weight when it wraps. Foam and the wave slopes share the same moving crests.
float2 warp = Texture2DSample(Ripples, RipplesSampler, p / 37.9).rg * 2.0 - 1.0;
float2 bend = Texture2DSample(Ripples, RipplesSampler, p.yx / 11.2).rg * 2.0 - 1.0;
float2 stream = p + 0.64 * warp + bend * (0.13 + 0.15 * broken);
// Vary the handoff along the river and compensate for lost variance at mid-blend.
float2 phase = frac(RiverTime * 0.34 + 0.32 * warp.x + float2(0.0, 0.5));
float blend = smoothstep(0.0, 1.0, abs(phase.x * 2.0 - 1.0));
float contrast = rsqrt(1.0 - 1.8 * smoothstep(0.02, 0.55, speed) * blend * (1.0 - blend));
float2 travel = (phase - 0.5) / 0.34;
float2 a = stream - flow * travel.x;
float2 b = stream - flow * travel.y;
float2x2 rot = float2x2(0.8387, 0.5446, -0.5446, 0.8387);
float2 swell = lerp(Texture2DSample(Ripples, RipplesSampler, a / 13.1).rg,
                    Texture2DSample(Ripples, RipplesSampler, b / 13.1).rg, blend) * 2.0 - 1.0;
float2 wave = lerp(Texture2DSample(Ripples, RipplesSampler, mul(rot, a) / 4.45).rg,
                   Texture2DSample(Ripples, RipplesSampler, mul(rot, b) / 4.45).rg, blend) * 2.0 - 1.0;
wave = mul(wave, rot) * contrast;

// Short ripples respond to wind, even in backwaters. Bounded phase times avoid
// a position jump when the weather changes after a long session.
float2 drift = Wind.xy * 0.043;
float2 fine = lerp(Texture2DSample(Ripples, RipplesSampler, (a - drift * travel.x).yx / 1.27).rg,
                   Texture2DSample(Ripples, RipplesSampler, (b - drift * travel.y).yx / 1.27).rg, blend) * 2.0 - 1.0;
fine = fine.yx * contrast;
float2 fleck = lerp(Texture2DSample(Ripples, RipplesSampler, a / 0.48).rg,
                    Texture2DSample(Ripples, RipplesSampler, b / 0.48).rg, blend) * 2.0 - 1.0;
fleck *= contrast;
float2 folds = swell * 0.50 + wave * 0.84 + fine * 0.40;
folds += along * dot(folds, along) * (0.18 + 0.38 * broken);
float energy = 0.028 + 0.091 * moving + 0.174 * broken + 0.060 * wind;
float2 slope = folds * energy + fine * (0.018 + 0.068 * wind + 0.048 * Rain);
slope += fleck * nearDetail * (0.020 + 0.055 * broken + 0.025 * wind + 0.06 * Rain);
slope *= (1.0 - 0.32 * shallow) * lerp(1.0, 0.46, smoothstep(100.0, 740.0, camDist));

// Narrow streaks collect in the lee of obstacles and break at fast shallow crests.
float crest = abs(dot(wave + 0.48 * swell, along)) + 0.56 * length(fine);
float lace = smoothstep(0.25, 0.74, length(fleck) + 0.35 * length(fine));
float white = smoothstep(0.35, 0.94, crest + 0.19 * lace);
float froth = saturate(0.65 * smoothstep(0.29, 0.91, broken) + 0.48 * wake + 0.57 * contact * moving);
float foam = froth * white * (0.20 + 0.80 * lace);
float close = 1.0 - smoothstep(15.0, 32.0, camDist);

[branch] if (close > 0.0)
{
    // The water moves relative to both a stationary wader and a swimming hunter.
    float2 q = (RiverPos.xy - HunterPos.xy) * 0.01;
    [branch] if (HunterPos.w > 0.0 && dot(q, q) < 25.0)
    {
        float2 relative = flow - HunterVel.xy * 0.01;
        float relSpeed = length(relative);
        float2 axis = relative / max(0.03, relSpeed);
        float2 side = float2(-axis.y, axis.x);
        float x = dot(q, axis);
        float y = dot(q, side);
        float wakeStrength = close * HunterPos.w * smoothstep(0.12, 1.95, relSpeed);
        float tail = smoothstep(-0.18, 0.38, x) * (1.0 - smoothstep(0.42, 3.7, x));
        float edge = abs(y) - (0.19 + max(x, 0.0) * 0.36) + 0.028 * bend.x;
        float ridge = exp2(-27.0 * edge * edge) * tail;
        float bow = length(q) - 0.32;
        float arc = exp2(-66.0 * bow * bow) * (1.0 - smoothstep(-0.15, 0.24, x));
        slope += wakeStrength * (ridge * (sign(y) * side - 0.36 * axis) * (0.20 * sin(edge * 23.0))
                  + arc * q * (0.64 * sin(bow * 22.0)) + fleck * (ridge + arc) * 0.17);
        foam += wakeStrength * (ridge + arc) * lace * 0.42;
    }

    // Each contact stays in world space after the actor leaves. Advect its wave
    // packet downstream and let it spread more slowly in very shallow water.
    float4 impacts[4] = { Impact0, Impact1, Impact2, Impact3 };
    [unroll] for (int i = 0; i < 4; ++i)
    {
        float age = RiverTime - impacts[i].z;
        [branch] if (impacts[i].w > 0.0 && age >= 0.0 && age < 1.65)
        {
            float2 d = (RiverPos.xy - impacts[i].xy) * 0.01 - flow * age;
            float r = length(d);
            float front = r - (0.12 + age * min(1.56, sqrt(9.81 * max(depth, 0.025))));
            float envelope = exp2(-14.0 * front * front - age * 1.8);
            float weight = impacts[i].w * close * (1.0 - smoothstep(1.02, 1.65, age));
            slope += (d / max(r, 0.01)) * (0.34 * weight * envelope * sin(front * 29.0));
            foam += weight * envelope * lace * 0.37 * (1.0 - smoothstep(0.04, 0.52, age));
        }
    }

    // One jittered drop per cell. Keep the entire ring inside its cell and
    // remove subpixel rings in the distance before they shimmer.
    [branch] if (Rain > 0.001 && camDist < 12.0)
    {
        float2 grid = mul(rot, p) * 2.7;
        float3 hash = frac(floor(grid).xyx * float3(0.1031, 0.1030, 0.0973));
        hash += dot(hash, hash.yzx + 33.33);
        hash = frac((hash.xxy + hash.yzz) * hash.zyx);
        float2 d = frac(grid) - 0.5 - (hash.xy - 0.5) * 0.40;
        float r = length(d);
        float age = frac(RiverTime * (1.8 + 0.8 * hash.y) + hash.z);
        float edge = r - 0.25 * age;
        float ring = sin(edge * 76.0) * exp2(-370.0 * edge * edge) * (1.0 - age);
        float strength = Rain * (1.0 - smoothstep(4.5, 12.0, camDist));
        slope += mul(d, rot) / max(0.02, r) * (0.105 * strength * ring * smoothstep(0.0, 0.13, age));
    }
}

foam = saturate(foam) * (1.0 - 0.75 * smoothstep(65.0, 360.0, camDist));
float rough = 0.032 + 0.035 * moving + 0.062 * broken + 0.039 * wind + 0.073 * Rain;
return float4(slope, foam, lerp(rough, 0.46, foam));
