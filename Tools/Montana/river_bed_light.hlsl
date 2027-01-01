// Approximate refracted sunlight on the bed. Reproject the opaque depth along the
// eye ray to keep the pattern on submerged rocks as the camera moves.
float3 tint = float3(0.96, 0.98, 0.97);
float3 ray = (RiverPos.xyz - CamPos.xyz) * 0.01;
float thickness = max(0.0, SceneZ - WaterZ) / max(1.0, WaterZ);
float waterPath = thickness * length(ray);
float daylight = smoothstep(6.0, 9.0, Hour) * (1.0 - smoothstep(16.0, 19.0, Hour));
float sun = daylight * (1.0 - smoothstep(0.15, 0.82, Clouds)) * (1.0 - saturate(Aux.a * 1.65));
float light = sun * (1.0 - smoothstep(0.6, 2.4, waterPath)) * (1.0 - smoothstep(7.0, 20.0, length(ray)));
float2 bed = RiverPos.xy * 0.01 + ray.xy * min(thickness, 8.0);
float2 dx = ddx(bed);
float2 dy = ddy(bed);
[branch] if (light > 0.001)
{
    float2 phase = frac(RiverTime * 0.34 + float2(0.0, 0.5));
    float blend = smoothstep(0.0, 1.0, abs(phase.x * 2.0 - 1.0));
    float2 travel = (phase - 0.5) / 0.34;
    float2 a = (bed - CurrentXY.xy * travel.x) / 3.15;
    float2 b = (bed - CurrentXY.xy * travel.y) / 3.15;
    float2 slope = lerp(Texture2DSampleGrad(Ripples, RipplesSampler, a, dx / 3.15, dy / 3.15).rg,
                        Texture2DSampleGrad(Ripples, RipplesSampler, b, dx / 3.15, dy / 3.15).rg, blend) * 2.0 - 1.0;
    float focus = 1.0 - smoothstep(0.012, 0.105, min(abs(slope.x), abs(slope.y)));
    tint *= 1.0 + light * 0.30 * (focus - 0.36);
}
return tint;
