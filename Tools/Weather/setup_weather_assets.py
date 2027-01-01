"""Create or update Hunt weather content assets in Unreal Engine 5.9.

Run via headless UE Editor Python:
  UnrealEditor-Cmd.exe hunt.uproject /Engine/Maps/Entry -nullrhi -NoSaveConfig -NoSound
      -NoLiveCoding -NoSplash -unattended -NoSourceControl
      -ExecutePythonScript="Tools/Weather/setup_weather_assets.py"

Creates:
  - /Game/Environment/Weather/MPC_HuntWeather
  - /Game/Environment/Weather/M_HuntRainDrop
  - /Game/Environment/Weather/M_HuntSnowFlake
  - /Game/Environment/Weather/M_HuntSkyDome
  - /Game/Environment/Weather/NS_HuntRain
  - /Game/Environment/Weather/NS_HuntSnow
  - /Game/Audio/Weather/SFX_HuntRainLight
  - /Game/Audio/Weather/SFX_HuntRainHeavy
  - /Game/Audio/Weather/SFX_HuntThunder_01
  - /Game/Audio/Weather/SFX_HuntThunder_02
  - /Game/Environment/Weather/DA_HuntWeatherProfile_Montana
"""

import math
import os
from pathlib import Path
import random
import struct
import sys
import tempfile
import wave

import unreal as ue

WEATHER_DIR = "/Game/Environment/Weather"
AUDIO_DIR = "/Game/Audio/Weather"


def require(cond, msg):
    if not cond:
        raise RuntimeError(msg)


def ensure_dir(content_path):
    if not ue.EditorAssetLibrary.does_directory_exist(content_path):
        ue.EditorAssetLibrary.make_directory(content_path)


def create_or_load(asset_path, asset_class, factory):
    if ue.EditorAssetLibrary.does_asset_exist(asset_path):
        return ue.load_asset(asset_path)
    folder, name = asset_path.rsplit("/", 1)
    ensure_dir(folder)
    asset = ue.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, asset_class, factory)
    require(asset is not None, f"Failed to create asset {asset_path}")
    return asset


def setup_mpc_weather():
    path = f"{WEATHER_DIR}/MPC_HuntWeather"
    mpc = create_or_load(path, ue.MaterialParameterCollection, ue.MaterialParameterCollectionFactoryNew())

    scalars = [
        ("WindStrength", 0.5),
        ("RainIntensity", 0.0),
        ("SnowIntensity", 0.0),
        ("SurfaceWetness", 0.0),
        ("SnowAccumulation", 0.0),
        ("CloudCoverage", 0.35),
        ("FogDensity", 0.004),
        ("LightningFlash", 0.0),
        ("TemperatureC", 11.0),
        ("TimeOfDay", 9.5),
    ]
    vectors = [
        ("WindDirection", ue.LinearColor(0.86, 0.51, 0.0, 1.0)),
        ("WindVelocity", ue.LinearColor(0.0, 0.0, 0.0, 0.0)),
        ("PrecipitationTint", ue.LinearColor(0.35, 0.38, 0.42, 1.0)),
    ]

    scalar_objs = []
    for name, val in scalars:
        p = ue.CollectionScalarParameter()
        p.set_editor_property("parameter_name", name)
        p.set_editor_property("default_value", float(val))
        scalar_objs.append(p)

    vector_objs = []
    for name, col in vectors:
        p = ue.CollectionVectorParameter()
        p.set_editor_property("parameter_name", name)
        p.set_editor_property("default_value", col)
        vector_objs.append(p)

    mpc.modify()
    mpc.set_editor_property("scalar_parameters", scalar_objs)
    mpc.set_editor_property("vector_parameters", vector_objs)
    require(ue.EditorAssetLibrary.save_loaded_asset(mpc), f"Failed to save {path}")
    ue.log(f"[HuntWeatherAssets] Saved {path} ({len(scalars)} scalars, {len(vectors)} vectors)")
    return mpc


def build_precipitation_material(asset_path, mpc, mpc_scalar_name, tint_rgb, is_rain):
    mat = create_or_load(asset_path, ue.Material, ue.MaterialFactoryNew())
    lib = ue.MaterialEditingLibrary
    lib.delete_all_material_expressions(mat)

    mat.modify()
    mat.set_editor_property("blend_mode", ue.BlendMode.BLEND_TRANSLUCENT)
    mat.set_editor_property("shading_model", ue.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("used_with_niagara_sprites", True)

    def node(cls, x, y, **kwargs):
        expr = lib.create_material_expression(mat, cls, x, y)
        for k, v in kwargs.items():
            expr.set_editor_property(k, v)
        return expr

    def wire(src, src_pin, dst, dst_pin=""):
        require(lib.connect_material_expressions(src, src_pin, dst, dst_pin), f"Wire failed {src_pin}->{dst_pin}")

    # UV radial / streak mask centered at (0.5, 0.5)
    uv = node(ue.MaterialExpressionTextureCoordinate, -1100, 0)
    sub_center = node(ue.MaterialExpressionSubtract, -900, 0)
    half2 = node(ue.MaterialExpressionConstant2Vector, -1100, 140, r=0.5, g=0.5)
    wire(uv, "", sub_center, "A")
    wire(half2, "", sub_center, "B")

    # Crisp 1:26 vertical rain streak mask vs soft circular snowflake mask
    scale_vec = node(
        ue.MaterialExpressionConstant2Vector,
        -900,
        180,
        r=34.0 if is_rain else 2.2,
        g=2.05 if is_rain else 2.2,
    )
    scaled_uv = node(ue.MaterialExpressionMultiply, -700, 40)
    wire(sub_center, "", scaled_uv, "A")
    wire(scale_vec, "", scaled_uv, "B")

    # Length^2 via DotProduct(v, v)
    dot_sq = node(ue.MaterialExpressionDotProduct, -520, 40)
    wire(scaled_uv, "", dot_sq, "A")
    wire(scaled_uv, "", dot_sq, "B")

    one_minus = node(ue.MaterialExpressionOneMinus, -360, 40)
    wire(dot_sq, "", one_minus, "")
    sat_mask = node(ue.MaterialExpressionSaturate, -200, 40)
    wire(one_minus, "", sat_mask, "")

    power_mask = node(ue.MaterialExpressionPower, -40, 40, const_exponent=1.5 if is_rain else 1.8)
    wire(sat_mask, "", power_mask, "Base")

    # Near-camera fade so particles within ~1.4 m of the eye/scope fade cleanly instead of smearing across the lens
    pixel_depth = node(ue.MaterialExpressionPixelDepth, -520, 430)
    depth_sub = node(ue.MaterialExpressionSubtract, -340, 430, const_b=150.0 if is_rain else 90.0)
    wire(pixel_depth, "", depth_sub, "A")
    depth_div = node(ue.MaterialExpressionDivide, -180, 430, const_b=200.0 if is_rain else 120.0)
    wire(depth_sub, "", depth_div, "A")
    near_fade = node(ue.MaterialExpressionSaturate, -20, 430)
    wire(depth_div, "", near_fade, "")

    # Particle Color (RGB & Alpha)
    pcolor = node(ue.MaterialExpressionParticleColor, -520, -240)

    # Global MPC intensity multiplier
    mpc_param = node(ue.MaterialExpressionCollectionParameter, -520, 260)
    mpc_param.set_editor_property("collection", mpc)
    mpc_param.set_editor_property("parameter_name", mpc_scalar_name)

    base_alpha = node(ue.MaterialExpressionConstant, -320, 320, r=0.26 if is_rain else 0.58)
    mpc_scaled = node(ue.MaterialExpressionMultiply, -180, 260)
    wire(mpc_param, "", mpc_scaled, "A")
    wire(base_alpha, "", mpc_scaled, "B")

    alpha_a = node(ue.MaterialExpressionMultiply, 140, 40)
    wire(power_mask, "", alpha_a, "A")
    wire(pcolor, "A", alpha_a, "B")

    alpha_b = node(ue.MaterialExpressionMultiply, 280, 120)
    wire(alpha_a, "", alpha_b, "A")
    wire(mpc_scaled, "", alpha_b, "B")

    final_alpha = node(ue.MaterialExpressionMultiply, 420, 180)
    wire(alpha_b, "", final_alpha, "A")
    wire(near_fade, "", final_alpha, "B")

    # Emissive tint modulated by MPC_HuntWeather.PrecipitationTint (matches daylight, dusk, night, and lightning)
    tint = node(
        ue.MaterialExpressionConstant3Vector,
        -420,
        -340,
        constant=ue.LinearColor(tint_rgb[0], tint_rgb[1], tint_rgb[2], 1.0),
    )
    precip_tint_mpc = node(ue.MaterialExpressionCollectionParameter, -420, -480)
    precip_tint_mpc.set_editor_property("collection", mpc)
    precip_tint_mpc.set_editor_property("parameter_name", "PrecipitationTint")
    precip_tint_rgb = node(ue.MaterialExpressionComponentMask, -220, -480, r=True, g=True, b=True, a=False)
    wire(precip_tint_mpc, "", precip_tint_rgb, "")

    lit_tint = node(ue.MaterialExpressionMultiply, -40, -380)
    wire(tint, "", lit_tint, "A")
    wire(precip_tint_rgb, "", lit_tint, "B")

    emissive = node(ue.MaterialExpressionMultiply, 160, -260)
    wire(pcolor, "RGB", emissive, "A")
    wire(lit_tint, "", emissive, "B")

    require(lib.connect_material_property(emissive, "", ue.MaterialProperty.MP_EMISSIVE_COLOR), "Emissive connect")
    require(lib.connect_material_property(final_alpha, "", ue.MaterialProperty.MP_OPACITY), "Opacity connect")

    lib.recompile_material(mat)
    require(ue.EditorAssetLibrary.save_loaded_asset(mat), f"Failed to save {asset_path}")
    ue.log(f"[HuntWeatherAssets] Saved material {asset_path}")
    return mat


def build_sky_dome_material(asset_path):
    """Create /Game/Environment/Weather/M_HuntSkyDome (IsSky Unlit Opaque) combining UE 5.9
    SkyAtmosphereViewLuminance + Sun Disk with physical twilight glow, triplanar stars, Milky Way, and Moon disc+halo."""
    mat = create_or_load(asset_path, ue.Material, ue.MaterialFactoryNew())
    lib = ue.MaterialEditingLibrary
    lib.delete_all_material_expressions(mat)

    mat.modify()
    mat.set_editor_property("blend_mode", ue.BlendMode.BLEND_OPAQUE)
    mat.set_editor_property("shading_model", ue.MaterialShadingModel.MSM_UNLIT)
    mat.set_editor_property("two_sided", True)
    mat.set_editor_property("is_sky", True)

    def node(cls, x, y, **kwargs):
        expr = lib.create_material_expression(mat, cls, x, y)
        for k, v in kwargs.items():
            expr.set_editor_property(k, v)
        return expr

    def wire(src, src_pin, dst, dst_pin=""):
        require(lib.connect_material_expressions(src, src_pin, dst, dst_pin), f"Wire failed {src_pin}->{dst_pin}")

    stars_tex = ue.load_asset("/Engine/EngineSky/T_Sky_Stars")
    require(stars_tex is not None, "Missing /Engine/EngineSky/T_Sky_Stars")

    atmo_view = node(ue.MaterialExpressionSkyAtmosphereViewLuminance, -900, -420)
    sun_disk = node(ue.MaterialExpressionSkyAtmosphereLightDiskLuminance, -900, -280, light_index=0)
    cam_vec = node(ue.MaterialExpressionCameraVectorWS, -900, -140)
    stars_obj = node(
        ue.MaterialExpressionTextureObject,
        -900,
        0,
        texture=stars_tex,
        sampler_type=ue.MaterialSamplerType.SAMPLERTYPE_COLOR,
    )

    p_sun_dir = node(ue.MaterialExpressionVectorParameter, -900, 140, parameter_name="SunDirection",
                     default_value=ue.LinearColor(0.8, 0.2, 0.1, 0.0))
    p_moon_dir = node(ue.MaterialExpressionVectorParameter, -900, 300, parameter_name="MoonDirection",
                      default_value=ue.LinearColor(-0.5, 0.4, 0.65, 0.0))
    p_twilight = node(ue.MaterialExpressionScalarParameter, -900, 460, parameter_name="TwilightFactor", default_value=0.0)
    p_night = node(ue.MaterialExpressionScalarParameter, -900, 560, parameter_name="NightFactor", default_value=0.0)
    p_cloud_dim = node(ue.MaterialExpressionScalarParameter, -900, 660, parameter_name="CloudDimFactor", default_value=1.0)
    p_hor_warm = node(ue.MaterialExpressionVectorParameter, -900, 760, parameter_name="HorizonWarmColor",
                      default_value=ue.LinearColor(0.95, 0.42, 0.18, 1.0))
    p_zen_twi = node(ue.MaterialExpressionVectorParameter, -900, 920, parameter_name="ZenithTwilightColor",
                     default_value=ue.LinearColor(0.065, 0.105, 0.24, 1.0))
    p_night_zen = node(ue.MaterialExpressionVectorParameter, -900, 1080, parameter_name="NightZenithColor",
                       default_value=ue.LinearColor(0.010, 0.016, 0.032, 1.0))
    p_night_hor = node(ue.MaterialExpressionVectorParameter, -900, 1240, parameter_name="NightHorizonColor",
                       default_value=ue.LinearColor(0.042, 0.062, 0.098, 1.0))

    hlsl = """
float3 V = normalize(-CamVec.xyz);
float elev = saturate(V.z);
float aboveHorizon = smoothstep(-0.04, 0.03, V.z);
float3 baseSky = AtmoView.rgb + SunDisk.rgb;

// 1. Civil & Nautical Twilight ("Blue Hour" zenith + directional amber-rose horizon afterglow + Belt of Venus).
float3 vFlat = normalize(float3(V.x, V.y, 0.0001));
float3 sFlat = normalize(float3(SunDir.x, SunDir.y, 0.0001));
float sunAz = saturate(dot(vFlat, sFlat));
float antiSunAz = saturate(-dot(vFlat, sFlat));
float horBand = pow(1.0 - elev, 4.2);
float wideHor = pow(1.0 - elev, 1.75);

float3 twiHorizon = HorizonWarm.rgb * (0.20 * pow(sunAz, 2.0) * horBand + 0.045 * wideHor * pow(sunAz, 0.8));
float3 beltOfVenus = float3(0.24, 0.14, 0.28) * 0.085 * pow(antiSunAz, 1.5) * pow(1.0 - elev, 3.0);
float3 twiZenith = ZenithTwilight.rgb * lerp(0.85, 1.15, elev);
float3 twilightAdd = (twiZenith + twiHorizon + beltOfVenus) * TwilightFactor * aboveHorizon;

// 2. Velvety Montana night dome gradient (keeps distant ridges subtly separated without daylight wash).
float3 nightDome = lerp(NightHorizon.rgb, NightZenith.rgb, pow(elev, 0.55)) * NightFactor * aboveHorizon;

// 3. Crisp triplanar starfield + subtle Montana Milky Way band (zero atan2 seam, fine pinpoint stars).
float3 w = pow(abs(V), 6.0);
w /= max(0.0001, w.x + w.y + w.z);
float3 s1 =
    w.x * Texture2DSampleLevel(StarsTex, StarsTexSampler, V.yz * 4.5, 0).rgb +
    w.y * Texture2DSampleLevel(StarsTex, StarsTexSampler, V.xz * 4.5, 0).rgb +
    w.z * Texture2DSampleLevel(StarsTex, StarsTexSampler, V.xy * 4.5, 0).rgb;
float3 s2 =
    w.x * Texture2DSampleLevel(StarsTex, StarsTexSampler, V.yz * 10.2 + float2(0.37, 0.61), 0).rgb +
    w.y * Texture2DSampleLevel(StarsTex, StarsTexSampler, V.xz * 10.2 + float2(0.37, 0.61), 0).rgb +
    w.z * Texture2DSampleLevel(StarsTex, StarsTexSampler, V.xy * 10.2 + float2(0.37, 0.61), 0).rgb;

float starSharp = pow(saturate(max(s1.r, s1.g)), 4.6) * 1.45 + pow(saturate(s2.b), 5.2) * 0.70;
float3 starTint = lerp(float3(0.80, 0.90, 1.0), float3(1.0, 0.91, 0.78), saturate(s1.r * 2.0));
// Stars appear only after sunset (never during golden hour daylight).
float starFade = smoothstep(0.05, 0.36, V.z) * CloudDim * smoothstep(0.08, 0.75, NightFactor);

// Subtle inclined Milky Way band across the high Rockies night sky.
float galDist = abs(dot(V, normalize(float3(0.54, -0.38, 0.75))));
float milkyMask = exp(-galDist * galDist * 16.0) * smoothstep(0.10, 0.44, V.z);
float milkyDust = saturate(0.40 + 0.60 * (s1.g + s2.r));
float3 milkyWay = float3(0.0055, 0.0075, 0.0135) * milkyMask * milkyDust * smoothstep(0.25, 0.85, NightFactor) * CloudDim;

// 4. Physical Moon disc with subtle lunar maria shading and multi-lobe atmospheric silver halo.
float3 M = normalize(MoonDir.xyz);
float moonVis = smoothstep(-0.02, 0.07, M.z) * aboveHorizon * saturate(NightFactor + TwilightFactor * 0.75);
float mCos = dot(V, M);
float moonDisc = smoothstep(0.99974, 0.99985, mCos);
float3 mRight = normalize(cross(float3(0.0, 0.0, 1.0), M) + float3(0.0001, 0.0, 0.0));
float3 mUp = cross(M, mRight);
float2 mUV = float2(dot(V - M, mRight), dot(V - M, mUp)) * 46.0 + 0.5;
float maria = 0.76 + 0.24 * sin(mUV.x * 5.2 + cos(mUV.y * 4.3)) * cos(mUV.y * 6.1 - mUV.x * 2.7);
float3 moonBody = float3(0.93, 0.95, 1.0) * (0.92 * maria * moonDisc) * lerp(0.22, 1.0, CloudDim);
float moonHaloTight = pow(saturate(mCos), 240.0) * 0.085;
float moonHaloWide = pow(saturate(mCos), 24.0) * 0.012;
float3 moonHalo = float3(0.62, 0.75, 0.96) * (moonHaloTight + moonHaloWide) * lerp(0.30, 1.0, CloudDim);

float3 starsAndMoon = (starTint * starSharp * 1.10 * starFade) + milkyWay + (moonBody + moonHalo) * moonVis;
return max(float3(0.0, 0.0, 0.0), baseSky + twilightAdd + nightDome + starsAndMoon);
"""

    inputs_map = [
        ("AtmoView", atmo_view),
        ("SunDisk", sun_disk),
        ("CamVec", cam_vec),
        ("StarsTex", stars_obj),
        ("SunDir", p_sun_dir),
        ("MoonDir", p_moon_dir),
        ("TwilightFactor", p_twilight),
        ("NightFactor", p_night),
        ("CloudDim", p_cloud_dim),
        ("HorizonWarm", p_hor_warm),
        ("ZenithTwilight", p_zen_twi),
        ("NightZenith", p_night_zen),
        ("NightHorizon", p_night_hor),
    ]
    custom_inputs = []
    for name, _ in inputs_map:
        ci = ue.CustomInput()
        ci.set_editor_property("input_name", name)
        custom_inputs.append(ci)

    custom_expr = node(
        ue.MaterialExpressionCustom,
        -200,
        120,
        description="HuntSkyDome",
        code=hlsl,
        inputs=custom_inputs,
        output_type=ue.CustomMaterialOutputType.CMOT_FLOAT3,
    )
    for name, src in inputs_map:
        wire(src, "", custom_expr, name)

    require(lib.connect_material_property(custom_expr, "", ue.MaterialProperty.MP_EMISSIVE_COLOR), "SkyDome Emissive connect")

    lib.recompile_material(mat)
    require(ue.EditorAssetLibrary.save_loaded_asset(mat), f"Failed to save {asset_path}")
    ue.log(f"[HuntWeatherAssets] Saved sky dome material {asset_path}")
    return mat


def write_mono_wav(filepath, samples, sample_rate=48000):
    with wave.open(str(filepath), "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(sample_rate)
        packed = bytearray()
        for s in samples:
            v = max(-1.0, min(1.0, s))
            packed.extend(struct.pack("<h", int(v * 32767.0)))
        wf.writeframes(bytes(packed))


def synthesize_rain_loop(duration_sec, sample_rate, seed, heavy=False):
    """Synthesize seamless looping rain noise with pink-filtered bed and droplet ticks."""
    rng = random.Random(seed)
    n = int(duration_sec * sample_rate)
    xfade = int(0.8 * sample_rate)
    total = n + xfade
    raw = [0.0] * total

    # Paul Kellet pink-noise filter state + gentle low-pass smoothing
    b0 = b1 = b2 = b3 = b4 = b5 = b6 = 0.0
    lp = 0.0
    hp_prev = 0.0
    lp_alpha = 0.24 if heavy else 0.34
    droplet_prob = 0.0085 if heavy else 0.0032
    droplet_decay = 0.0

    for i in range(total):
        w = rng.uniform(-1.0, 1.0)
        b0 = 0.99886 * b0 + w * 0.0555179
        b1 = 0.99332 * b1 + w * 0.0750759
        b2 = 0.96900 * b2 + w * 0.1538520
        b3 = 0.86650 * b3 + w * 0.3104856
        b4 = 0.55000 * b4 + w * 0.5329522
        b5 = -0.7616 * b5 - w * 0.0168980
        pink = (b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362) * 0.075
        b6 = w * 0.115926

        # Shape rain spectrum (remove sub-bass mud, retain crisp foliage patter)
        lp += lp_alpha * (pink - lp)
        hp = pink - lp * (0.45 if heavy else 0.72)

        if rng.random() < droplet_prob:
            droplet_decay += rng.uniform(0.18, 0.55)
        droplet_decay *= 0.965
        tick = droplet_decay * rng.uniform(-1.0, 1.0) * (0.35 if heavy else 0.28)

        # Subtle slow atmospheric swell (exact integer cycle over duration_sec for seamless looping)
        t = (i % n) / float(n)
        swell = 0.90 + 0.10 * math.sin(2.0 * math.pi * t) + 0.05 * math.sin(4.0 * math.pi * t + 1.1)
        val = (hp * (0.85 if heavy else 0.60) + lp * (0.55 if heavy else 0.20) + tick) * swell
        raw[i] = val - 0.985 * (val - hp_prev) * 0.02
        hp_prev = val

    # Equal-power crossfade tail into head for click-free loop
    out = raw[:n]
    for i in range(xfade):
        u = i / float(xfade)
        a = math.sin(0.5 * math.pi * u)
        b = math.cos(0.5 * math.pi * u)
        out[i] = raw[i] * a + raw[n + i] * b

    peak = max(abs(x) for x in out) or 1.0
    gain = (0.72 if heavy else 0.52) / peak
    return [x * gain for x in out]


def synthesize_thunder(duration_sec, sample_rate, seed, distant=False):
    """Synthesize procedural thunderclap + rolling valley low-frequency rumble."""
    rng = random.Random(seed)
    n = int(duration_sec * sample_rate)
    out = [0.0] * n
    lp1 = 0.0
    lp2 = 0.0
    lp3 = 0.0
    alpha_low = 0.014 if distant else 0.024
    alpha_crack = 0.22

    # Multi-echo canyon peaks (time_sec, width_sec, amp)
    if distant:
        peaks = [(0.35, 0.25, 0.65), (1.15, 0.55, 0.95), (2.40, 0.80, 0.72), (4.10, 1.10, 0.45)]
    else:
        peaks = [(0.05, 0.06, 1.00), (0.38, 0.22, 0.82), (1.10, 0.48, 0.68), (2.35, 0.75, 0.42)]

    for i in range(n):
        t = i / float(sample_rate)
        w = rng.uniform(-1.0, 1.0)
        lp1 += alpha_low * (w - lp1)
        lp2 += alpha_low * 1.4 * (lp1 - lp2)
        lp3 += alpha_crack * (w - lp3)

        env = 0.0
        for pt, pw, pa in peaks:
            d = (t - pt) / pw
            env += pa * math.exp(-0.5 * d * d)
        tail = math.exp(-t / (2.6 if distant else 1.8)) * min(1.0, t / (0.25 if distant else 0.02))
        crack_env = (0.0 if distant else math.exp(-t / 0.14) * min(1.0, t / 0.008))

        rumble = lp2 * 18.0 * (0.55 * env + 0.45 * tail)
        crack = lp3 * 1.4 * crack_env
        fade_out = 1.0 if t < duration_sec - 1.2 else max(0.0, (duration_sec - t) / 1.2)
        out[i] = (rumble + crack) * fade_out

    peak = max(abs(x) for x in out) or 1.0
    gain = (0.85 if not distant else 0.76) / peak
    return [x * gain for x in out]


def setup_weather_audio():
    ensure_dir(AUDIO_DIR)
    specs = [
        ("SFX_HuntRainLight", True, lambda: synthesize_rain_loop(8.0, 48000, 1101, heavy=False)),
        ("SFX_HuntRainHeavy", True, lambda: synthesize_rain_loop(8.0, 48000, 2202, heavy=True)),
        ("SFX_HuntThunder_01", False, lambda: synthesize_thunder(6.5, 48000, 3303, distant=False)),
        ("SFX_HuntThunder_02", False, lambda: synthesize_thunder(7.5, 48000, 4404, distant=True)),
    ]

    assets = {}
    with tempfile.TemporaryDirectory(prefix="hunt_weather_sfx_") as tmpdir:
        for name, looping, synth_fn in specs:
            asset_path = f"{AUDIO_DIR}/{name}"
            wav_path = Path(tmpdir) / f"{name}.wav"
            samples = synth_fn()
            write_mono_wav(wav_path, samples, 48000)

            task = ue.AssetImportTask()
            task.filename = str(wav_path)
            task.destination_path = AUDIO_DIR
            task.destination_name = name
            task.replace_existing = True
            task.automated = True
            task.save = True
            ue.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])

            wave_asset = ue.load_asset(asset_path)
            require(wave_asset is not None, f"Failed to import audio asset {asset_path}")
            wave_asset.modify()
            wave_asset.set_editor_property("looping", looping)
            require(ue.EditorAssetLibrary.save_loaded_asset(wave_asset), f"Failed to save {asset_path}")
            assets[name] = wave_asset
            ue.log(f"[HuntWeatherAssets] Saved SoundWave {asset_path} (looping={looping})")
    return assets


def configure_niagara_precipitation(asset_path, sprite_material, is_rain):
    """Create or update a precipitation Niagara system using UHuntWeatherEditorLibrary."""
    ns = create_or_load(asset_path, ue.NiagaraSystem, ue.NiagaraSystemFactoryNew())
    ok = ue.HuntWeatherEditorLibrary.configure_precipitation_system(ns, sprite_material, is_rain)
    require(ok, f"ConfigurePrecipitationSystem failed for {asset_path}")

    effect_type = ue.load_asset("/Game/Environment/Atmosphere/Fog/ET_MontanaFogScalability")
    if effect_type:
        try:
            ns.modify()
            ns.set_editor_property("effect_type", effect_type)
        except Exception as exc:
            ue.log_warning(f"[HuntWeatherAssets] Could not assign effect_type on {asset_path}: {exc}")

    require(ue.EditorAssetLibrary.save_loaded_asset(ns), f"Failed to save {asset_path}")
    ue.log(f"[HuntWeatherAssets] Saved Niagara system {asset_path} (is_rain={is_rain})")
    return ns


def setup_weather_profile(mpc, rain_ns, snow_ns, audio_map, sky_dome_mat=None):
    path = f"{WEATHER_DIR}/DA_HuntWeatherProfile_Montana"
    profile = create_or_load(path, ue.HuntWeatherProfile, ue.DataAssetFactory())
    profile.modify()
    profile.populate_default_montana_presets()
    profile.set_editor_property("weather_mpc", mpc)

    cloud_mi = ue.load_asset("/Game/Environment/Atmosphere/MI_MontanaOvercastCloud")
    if cloud_mi:
        profile.set_editor_property("cloud_material", cloud_mi)
    if sky_dome_mat:
        profile.set_editor_property("sky_dome_material", sky_dome_mat)
    if rain_ns:
        profile.set_editor_property("rain_niagara_system", rain_ns)
    if snow_ns:
        profile.set_editor_property("snow_niagara_system", snow_ns)

    wind_calm = ue.load_asset("/Game/Audio/Ambient/Starter_Wind05")
    wind_strong = ue.load_asset("/Game/Audio/Ambient/Starter_Wind06")
    if wind_calm:
        profile.set_editor_property("wind_calm_loop_sound", wind_calm)
    if wind_strong:
        profile.set_editor_property("wind_strong_loop_sound", wind_strong)

    profile.set_editor_property("rain_light_loop_sound", audio_map["SFX_HuntRainLight"])
    profile.set_editor_property("rain_heavy_loop_sound", audio_map["SFX_HuntRainHeavy"])
    profile.set_editor_property("thunder_sounds", [audio_map["SFX_HuntThunder_01"], audio_map["SFX_HuntThunder_02"]])

    require(ue.EditorAssetLibrary.save_loaded_asset(profile), f"Failed to save {path}")
    ue.log(f"[HuntWeatherAssets] Saved profile {path} with {len(profile.get_editor_property('presets'))} presets")
    return profile


def main():
    ensure_dir(WEATHER_DIR)
    ensure_dir(AUDIO_DIR)

    profile_only = ("--profile-only" in sys.argv) or (os.environ.get("HUNT_WEATHER_PROFILE_ONLY") == "1")
    if profile_only:
        mpc = ue.load_asset(f"{WEATHER_DIR}/MPC_HuntWeather")
        rain_ns = ue.load_asset(f"{WEATHER_DIR}/NS_HuntRain")
        snow_ns = ue.load_asset(f"{WEATHER_DIR}/NS_HuntSnow")
        audio_map = {
            name: ue.load_asset(f"{AUDIO_DIR}/{name}")
            for name in ("SFX_HuntRainLight", "SFX_HuntRainHeavy", "SFX_HuntThunder_01", "SFX_HuntThunder_02")
        }
        require(mpc and rain_ns and snow_ns and all(audio_map.values()), "Missing existing weather assets for --profile-only")
        sky_dome_mat = build_sky_dome_material(f"{WEATHER_DIR}/M_HuntSkyDome")
        setup_weather_profile(mpc, rain_ns, snow_ns, audio_map, sky_dome_mat)
        ue.log("[HuntWeatherAssets] PROFILE + SKYDOME UPDATED SUCCESSFULLY (--profile-only)")
        return

    mpc = setup_mpc_weather()
    rain_mat = build_precipitation_material(
        f"{WEATHER_DIR}/M_HuntRainDrop",
        mpc,
        "RainIntensity",
        (0.76, 0.84, 0.94),
        is_rain=True,
    )
    snow_mat = build_precipitation_material(
        f"{WEATHER_DIR}/M_HuntSnowFlake",
        mpc,
        "SnowIntensity",
        (0.94, 0.97, 1.0),
        is_rain=False,
    )
    sky_dome_mat = build_sky_dome_material(f"{WEATHER_DIR}/M_HuntSkyDome")
    audio_map = setup_weather_audio()

    rain_ns = configure_niagara_precipitation(f"{WEATHER_DIR}/NS_HuntRain", rain_mat, True)
    snow_ns = configure_niagara_precipitation(f"{WEATHER_DIR}/NS_HuntSnow", snow_mat, False)

    setup_weather_profile(mpc, rain_ns, snow_ns, audio_map, sky_dome_mat)
    ue.log("[HuntWeatherAssets] ALL ASSETS CREATED SUCCESSFULLY")


if __name__ == "__main__":
    main()
