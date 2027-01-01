"""Create or update Hunt weather content assets in Unreal Engine 5.9.

Run via headless UE Editor Python:
  UnrealEditor-Cmd.exe hunt.uproject /Engine/Maps/Entry -nullrhi -NoSaveConfig -NoSound
      -NoLiveCoding -NoSplash -unattended -NoSourceControl
      -ExecutePythonScript="Tools/Weather/setup_weather_assets.py"

Creates:
  - /Game/Environment/Weather/MPC_HuntWeather
  - /Game/Environment/Weather/M_HuntRainDrop
  - /Game/Environment/Weather/M_HuntSnowFlake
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


def setup_weather_profile(mpc, rain_ns, snow_ns, audio_map):
    path = f"{WEATHER_DIR}/DA_HuntWeatherProfile_Montana"
    profile = create_or_load(path, ue.HuntWeatherProfile, ue.DataAssetFactory())
    profile.modify()
    profile.populate_default_montana_presets()
    profile.set_editor_property("weather_mpc", mpc)

    cloud_mi = ue.load_asset("/Game/Environment/Atmosphere/MI_MontanaOvercastCloud")
    if cloud_mi:
        profile.set_editor_property("cloud_material", cloud_mi)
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
        setup_weather_profile(mpc, rain_ns, snow_ns, audio_map)
        ue.log("[HuntWeatherAssets] PROFILE UPDATED SUCCESSFULLY (--profile-only)")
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
    audio_map = setup_weather_audio()

    rain_ns = configure_niagara_precipitation(f"{WEATHER_DIR}/NS_HuntRain", rain_mat, True)
    snow_ns = configure_niagara_precipitation(f"{WEATHER_DIR}/NS_HuntSnow", snow_mat, False)

    setup_weather_profile(mpc, rain_ns, snow_ns, audio_map)
    ue.log("[HuntWeatherAssets] ALL ASSETS CREATED SUCCESSFULLY")


if __name__ == "__main__":
    main()
