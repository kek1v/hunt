"""Idempotent Unreal Engine 5.9 importer & verifier for the 15%-area Montana Burnt Forest biome.

Creates & applies:
1. Slender burnt conifer spire StaticMeshes (`SM_Montana_BurntSpire_A/B`) in `/Game/Environment/Montana/Trees/`.
2. Photorealistic burnt bark master materials (`M_Montana_BurntBark_VT` for Virtual Texture DeadPine assets,
   `M_Montana_BurntBark` for standard bark/log/stump/spire textures) + curated Material Instances:
   peeling charred black-over-ochre bark, heavy carbonized char, weathered silver-grey with charred root collar,
   charred flaking bark plates, charred fallen logs, bleached creekbank logs, and charred stumps/branches.
3. Dedicated Fireweed material (`M_Montana_Fireweed` + Bright/Deep instances) with vivid pink-magenta
   blooms, fresh green stalks/leaves, subsurface translucency, and dynamic weather wind sway.
4. Two new LandscapeGrassTypes (`LG_BigHoleBurnFireweed`, `LG_BigHoleBurnFloor`) for dense carpets of
   tall pink-magenta fireweed, white & yellow companion wildflowers, pioneer green grass, and charred twigs.
5. `T_BigHoleBurnMask` (4096x4096 linear mask) integrated seamlessly into `M_BigHoleForest` (bit-for-bit
   identical outside the burn scar, smooth reddish-brown gravelly ash ground + distant fireweed hillside
   color bridge + 6 LandscapeGrassOutput channels inside the burn scar and its ~900 m ecotone).
6. Rebuilt saved Landscape grass maps on all 256 `LandscapeStreamingProxy` actors.
7. Surgical batched updates ONLY to `Woodland_*` (~210 tiles) and `ForestDetail_*` (~65 tiles) overlapping
   the burn scar + transition belt, preserving every unrelated tile, river, canyon, Vista, and Fall.
"""
from __future__ import annotations

import json
import os
import re
import sys
from pathlib import Path
from typing import Dict, List, Tuple

import unreal as ue

HERE = Path(__file__).resolve().parent
if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))

from forest_material import ASSETS, FOLDER, LIB, grass_type, meadow_material, props, summer_materials
from import_highlands import HISM, MAP, ROOT, component, digest, require
from import_montana_forest import (
    DETAIL_MESHES as BASE_DETAIL_MESHES,
    HIDE_SNOW_MAT,
    LUSH_BUSH_LEAVES,
    MOSS_DECAL_MAT,
    MOSS_MOUND_MAT,
    PREFIX_DETAIL,
    PREFIX_WOOD,
    build_material_overrides,
)
from import_rivers import BIOMES_TEX, FOREST_MAT, RIVERBED_TEX, WATER_Z_TEX, import_mask_texture

OUT = ROOT / "BurnScar"
WOOD_OUT = OUT / "woodland"
BURN_FOLDER = FOLDER + "/BurnScar"
TREES_FOLDER = FOLDER + "/Trees"
BURN_MASK_TEX = FOLDER + "/T_BigHoleBurnMask"

WP = ue.WorldPartitionBlueprintLibrary
TOOLS = ue.HuntForestEditorLibrary

# Extended detail meshes (base green buckets + burnt timber/stump/branch buckets)
BURN_DETAIL_MESHES: Dict[str, str] = {
    **BASE_DETAIL_MESHES,
    **{f"BurnStump_{i}": f"/Game/Stump_Scanned/Meshes/Stump_{i}_mesh" for i in range(1, 11)},
    "BurnLogChar_01": "/Game/BlackCherryBrokenTrunks01/2_Low/Static_Meshes/SM_BlackCherryBrokenTrunk01_LOW",
    "BurnLogChar_02": "/Game/BlackCherryBrokenTrunks01/2_Low/Static_Meshes/SM_BlackCherryBrokenTrunk02_LOW",
    "BurnLogBleached_01": "/Game/BlackCherryBrokenTrunks01/2_Low/Static_Meshes/SM_BlackCherryBrokenTrunk01_LOW",
    "BurnLogBleached_02": "/Game/BlackCherryBrokenTrunks01/2_Low/Static_Meshes/SM_BlackCherryBrokenTrunk02_LOW",
    **{f"BurnBranch_{c}": f"/Game/Frostscape/Meshes/SM_Branch_{c}" for c in "ABCDE"},
}


def load_manifest() -> dict:
    path = OUT / "burn_scar.json"
    require(path.exists(), f"Missing {path} — run burn_scar.py first")
    return json.loads(path.read_text())


def _get_or_create_material(name: str, folder: str = BURN_FOLDER) -> ue.Material:
    full = f"{folder}/{name}"
    if ASSETS.does_asset_exist(full):
        m = ue.load_asset(full)
        require(m is not None, f"Failed loading {full}")
        m.modify()
        LIB.delete_all_material_expressions(m)
        return m
    m = ue.AssetToolsHelpers.get_asset_tools().create_asset(name, folder, ue.Material, ue.MaterialFactoryNew())
    require(m is not None, f"Failed creating {full}")
    return m


def _get_or_create_mi(name: str, parent: ue.MaterialInterface, folder: str = BURN_FOLDER) -> ue.MaterialInstanceConstant:
    full = f"{folder}/{name}"
    if ASSETS.does_asset_exist(full):
        mi = ue.load_asset(full)
        require(mi is not None, f"Failed loading {full}")
        mi.modify()
    else:
        mi = ue.AssetToolsHelpers.get_asset_tools().create_asset(
            name, folder, ue.MaterialInstanceConstant, ue.MaterialInstanceConstantFactoryNew()
        )
        require(mi is not None, f"Failed creating {full}")
    LIB.set_material_instance_parent(mi, parent)
    return mi


def _set_mi_params(
    mi: ue.MaterialInstanceConstant,
    scalars: Dict[str, float] | None = None,
    vectors: Dict[str, Tuple[float, float, float, float]] | None = None,
    textures: Dict[str, str] | None = None,
) -> ue.MaterialInstanceConstant:
    for k, v in (scalars or {}).items():
        LIB.set_material_instance_scalar_parameter_value(mi, k, float(v))
    for k, rgba in (vectors or {}).items():
        LIB.set_material_instance_vector_parameter_value(mi, k, ue.LinearColor(*rgba))
    for k, tpath in (textures or {}).items():
        tex = ue.load_asset(tpath)
        require(tex is not None, f"Missing texture {tpath}")
        LIB.set_material_instance_texture_parameter_value(mi, k, tex)
    LIB.update_material_instance(mi)
    require(ASSETS.save_loaded_asset(mi), f"Failed saving MI {mi.get_path_name()}")
    return mi


def ensure_burnt_spire_meshes() -> Dict[str, str]:
    """Create SM_Montana_BurntSpire_A/B in /Game/Environment/Montana/Trees/ preserving SM_Montana_* naming."""
    pairs = [
        ("SM_Montana_BurntSpire_A", "/Game/Environment/Montana/Timber/SM_BigHoleSnag_F"),
        ("SM_Montana_BurntSpire_B", "/Game/Environment/Montana/Timber/SM_BigHoleSnag_C"),
    ]
    sm_sub = ue.get_editor_subsystem(ue.StaticMeshEditorSubsystem)
    created = {}
    for name, src_path in pairs:
        dst_path = f"{TREES_FOLDER}/{name}"
        if not ASSETS.does_asset_exist(dst_path):
            require(ASSETS.does_asset_exist(src_path), f"Missing source snag {src_path}")
            dup = ASSETS.duplicate_asset(src_path, dst_path)
            require(dup is not None, f"Failed duplicating {src_path} -> {dst_path}")
        sm = ue.load_asset(dst_path)
        require(sm is not None, f"Missing {dst_path}")
        coll = sm_sub.get_simple_collision_count(sm) + sm_sub.get_convex_collision_count(sm)
        require(coll > 0, f"Spire mesh has zero collision: {dst_path}")
        require(ASSETS.save_loaded_asset(sm), f"Failed saving {dst_path}")
        created[name] = dst_path
    return created


def _build_burnt_bark_master(name: str, use_virtual_textures: bool) -> ue.Material:
    """Build procedural wildfire-charring & peeling-bark master material (VT or Regular texture mode)."""
    m = _get_or_create_material(name)
    props(
        m,
        blend_mode=ue.BlendMode.BLEND_OPAQUE,
        used_with_instanced_static_meshes=True,
        used_with_nanite=True,
        used_with_voxels=True,
        used_with_nanite_assemblies=True,
        used_with_static_mesh=True,
        tangent_space_normal=True,
    )

    def node(cls, x, y, **kw):
        return props(LIB.create_material_expression(m, cls, x, y), **kw)

    def connect(src, dst, pin, src_out=""):
        require(LIB.connect_material_expressions(src, src_out, dst, pin), f"Connect {pin} failed")

    def custom(label, code, sources, x, y, out_type):
        args = [props(ue.CustomInput(), input_name=k) for k in sources]
        expr = node(ue.MaterialExpressionCustom, x, y, description=label, inputs=args, code=code, output_type=out_type)
        for key, (src, out_pin) in sources.items():
            connect(src, expr, key, out_pin)
        return expr

    ST = ue.MaterialSamplerType
    CT = ue.CustomMaterialOutputType
    MP = ue.MaterialProperty

    uv = node(ue.MaterialExpressionTextureCoordinate, -1800, -350)
    tile_u = node(ue.MaterialExpressionScalarParameter, -1800, -210, parameter_name="BarkTileU", default_value=1.5)
    tile_v = node(ue.MaterialExpressionScalarParameter, -1800, -110, parameter_name="BarkTileV", default_value=0.9)
    uv_scaled = custom(
        "BarkUV", "return UV * float2(TileU, TileV);",
        dict(UV=(uv, ""), TileU=(tile_u, ""), TileV=(tile_v, "")), -1540, -260, CT.CMOT_FLOAT2,
    )

    if use_virtual_textures:
        def_col = ue.load_asset("/Game/Megaplant_Library/Tree_Dead_Pine/Textures/T_Tree_Dead_Pine_tiling_C")
        def_nrm = ue.load_asset("/Game/Megaplant_Library/Tree_Dead_Pine/Textures/T_Tree_Dead_Pine_tiling_NAH")
        col_mode, nrm_mode = ST.SAMPLERTYPE_VIRTUAL_COLOR, ST.SAMPLERTYPE_VIRTUAL_MASKS
    else:
        def_col = ue.load_asset("/Game/Frostscape/Textures/T_HemlockBark_Basecolor")
        def_nrm = ue.load_asset("/Game/Frostscape/Textures/T_HemlockBark_Normal")
        col_mode, nrm_mode = ST.SAMPLERTYPE_COLOR, ST.SAMPLERTYPE_NORMAL
    require(def_col is not None and def_nrm is not None, f"Missing default bark textures for {name}")

    bark_c = node(ue.MaterialExpressionTextureSampleParameter2D, -1240, -480,
                  parameter_name="BarkBaseColor", texture=def_col, sampler_type=col_mode)
    bark_n = node(ue.MaterialExpressionTextureSampleParameter2D, -1240, -200,
                  parameter_name="BarkNormalMap", texture=def_nrm, sampler_type=nrm_mode)
    connect(uv_scaled, bark_c, "Coordinates")
    connect(uv_scaled, bark_n, "Coordinates")

    pos_ws = node(ue.MaterialExpressionWorldPosition, -1540, 260)
    local_p = node(ue.MaterialExpressionLocalPosition, -1540, 420)
    rand = node(ue.MaterialExpressionPerInstanceRandom, -1540, 580)
    vnorm = node(ue.MaterialExpressionVertexNormalWS, -1540, 740)

    # Curated artistic parameters for wildfire charring, flame-streak height, bark peeling & weathered silver wood
    char_h = node(ue.MaterialExpressionScalarParameter, -1240, 120, parameter_name="CharHeightCm", default_value=520.0)
    char_str = node(ue.MaterialExpressionScalarParameter, -1240, 220, parameter_name="CharStrength", default_value=0.92)
    peel_amt = node(ue.MaterialExpressionScalarParameter, -1240, 320, parameter_name="PeelAmount", default_value=0.45)
    desat = node(ue.MaterialExpressionScalarParameter, -1240, 420, parameter_name="UpperDesat", default_value=0.55)
    bright = node(ue.MaterialExpressionScalarParameter, -1240, 520, parameter_name="UpperBrightness", default_value=0.88)
    is_fallen = node(ue.MaterialExpressionScalarParameter, -1240, 620, parameter_name="FallenMode", default_value=0.0)
    upper_tint = node(ue.MaterialExpressionVectorParameter, -1240, 740, parameter_name="UpperWoodTint",
                      default_value=ue.LinearColor(0.68, 0.66, 0.63, 1.0))
    inner_tint = node(ue.MaterialExpressionVectorParameter, -1240, 920, parameter_name="InnerWoodTint",
                      default_value=ue.LinearColor(0.62, 0.40, 0.21, 1.0))
    char_col = node(ue.MaterialExpressionVectorParameter, -1240, 1100, parameter_name="CharColor",
                    default_value=ue.LinearColor(0.017, 0.016, 0.015, 1.0))

    # Procedural multi-scale vertical flame scorch + crisp jagged peeling bark strips (returns float3(charMask, peelMask, fbm))
    masks_code = """
float3 p = PosWS * 0.01;
// Vertically stretched 3D noise along trunk for flame-lick streaks and jagged peeling bark strips!
float n1 = sin(dot(p.xy, float2(2.73, 2.19)) + p.z * 0.52 + 1.15 * sin(p.z * 0.37 + p.x * 1.67));
float n2 = sin(dot(p.xy, float2(-5.47, 6.13)) + p.z * 1.45 + cos(p.y * 3.83 - p.z * 1.11));
float n3 = sin(p.x * 14.31 + p.y * 12.17 + p.z * 4.19);
float fbm = saturate(0.50 + 0.28 * n1 + 0.14 * n2 + 0.08 * n3);

// Jagged vertical bark-peel noise driven by high-frequency bark grain so peeled strips look authentically torn (Image 2!)
float grain = dot(BarkC, float3(0.30, 0.59, 0.11));
float pn1 = sin(dot(p.xy, float2(5.81, -4.93)) + p.z * 0.48 + 1.6 * sin(p.z * 0.67 + p.y * 3.13));
float pn2 = sin(dot(p.xy, float2(13.13, 11.89)) + p.z * 1.85);
float peelNoise = saturate(0.46 + 0.30 * pn1 + 0.16 * pn2 + (grain - 0.35) * 0.45);

// Standing trunk: flame scorch climbs from ground up to CharHeightCm (varied strongly per-instance & by wind side!)
float windSide = 0.65 + 0.35 * saturate(VNorm.x * 0.6 + VNorm.y * 0.4 + 0.5);
float hVar = max(60.0, CharHeightCm * lerp(0.55, 1.48, Rand) * (0.72 + 0.56 * fbm) * windSide);
float standChar = 1.0 - smoothstep(hVar * 0.14, hVar, LocalPos.z);
float upperStreak = smoothstep(0.64, 0.86, fbm) * smoothstep(0.62, 1.0, CharStrength) * 0.68;
float fallenChar = smoothstep(0.24, 0.78, fbm + (Rand - 0.5) * 0.36);

float rawChar = lerp(max(standChar, upperStreak), fallenChar, saturate(FallenMode));
float charMask = saturate(rawChar * CharStrength);

// Torn vertical bark-peel patches exposing fibrous golden-ochre pine heartwood underneath!
float peelThresh = lerp(0.86, 0.52, saturate(PeelAmount * lerp(0.72, 1.28, Rand)));
float peelBand = lerp(smoothstep(24.0, 105.0, LocalPos.z) * (1.0 - smoothstep(hVar * 0.80, hVar * 1.55, LocalPos.z)), 1.0, saturate(FallenMode));
float peelMask = smoothstep(peelThresh - 0.025, peelThresh + 0.030, peelNoise) * peelBand * step(0.02, PeelAmount);

// Peel removes outer charred layer cleanly to reveal grainy inner pine wood!
charMask *= (1.0 - peelMask * 0.94);
return float3(charMask, peelMask, fbm);
"""
    masks_node = custom(
        "BurntMasks", masks_code,
        dict(
            PosWS=(pos_ws, ""), LocalPos=(local_p, ""), VNorm=(vnorm, ""), Rand=(rand, ""),
            BarkC=(bark_c, ""),
            CharHeightCm=(char_h, ""), CharStrength=(char_str, ""), PeelAmount=(peel_amt, ""),
            FallenMode=(is_fallen, ""),
        ),
        -760, 220, CT.CMOT_FLOAT3,
    )

    ao_pin = "B" if use_virtual_textures else "R"
    color_code = """
float lum = dot(BarkC, float3(0.299, 0.587, 0.114));
float3 weathered = lerp(BarkC, float3(lum, lum, lum), saturate(UpperDesat));
float3 treeVar = lerp(float3(0.84, 0.83, 0.82), float3(1.16, 1.13, 1.09), Rand);
weathered = weathered * UpperTint * UpperBright * treeVar;
weathered *= lerp(0.60, 1.05, saturate(BarkAO));

// Textured weathered golden-ochre exposed pine sapwood under peeling charred bark (matches Image 2 grain & tone!)
float woodGrain = saturate(0.45 + lum * 1.55);
float3 bareWood = InnerTint * woodGrain * lerp(0.70, 1.12, saturate(BarkAO)) * lerp(0.85, 1.14, Rand);

// Deep matte carbonized charcoal with warm dark-umber scorched rim!
float charM = Masks.x;
float peelM = Masks.y;
float fbm = Masks.z;
float scorchRim = saturate(charM * (1.0 - charM) * 4.0);
float3 soot = CharCol * lerp(0.62, 1.55, saturate(BarkAO * 0.65 + lum * 0.35));
// Subtle weathered grey ash in upward-facing crevices
float ashDust = smoothstep(0.48, 0.88, VNorm.z) * charM * 0.028;
soot += float3(ashDust, ashDust * 0.98, ashDust * 0.95);

float3 col = lerp(weathered, weathered * float3(0.36, 0.22, 0.13), scorchRim * 0.60);
col = lerp(col, soot, charM);
col = lerp(col, bareWood, peelM);
return col;
"""
    bc_node = custom(
        "BurntBarkColor", color_code,
        dict(
            BarkC=(bark_c, ""), BarkAO=(bark_n if use_virtual_textures else bark_c, ao_pin),
            UpperDesat=(desat, ""), UpperBright=(bright, ""), UpperTint=(upper_tint, ""),
            InnerTint=(inner_tint, ""), CharCol=(char_col, ""),
            Rand=(rand, ""), VNorm=(vnorm, ""), Masks=(masks_node, ""),
        ),
        -340, -240, CT.CMOT_FLOAT3,
    )
    require(LIB.connect_material_property(bc_node, "", MP.MP_BASE_COLOR), "BaseColor")

    if use_virtual_textures:
        nrm_code = """
float2 bxy = (BarkN.rg * 2.0 - 1.0) * lerp(1.18, 1.38, Masks.x);
float bz = sqrt(saturate(1.0 - dot(bxy, bxy)));
return normalize(float3(bxy, max(0.05, bz)));
"""
    else:
        nrm_code = """
float2 bxy = BarkN.rg * lerp(1.12, 1.32, Masks.x);
return normalize(float3(bxy, max(0.05, BarkN.b)));
"""
    nrm_node = custom(
        "BurntBarkNormal", nrm_code,
        dict(BarkN=(bark_n, ""), Masks=(masks_node, "")),
        -340, 140, CT.CMOT_FLOAT3,
    )
    require(LIB.connect_material_property(nrm_node, "", MP.MP_NORMAL), "Normal")

    rough_code = """
float baseR = lerp(0.84, 0.76, Masks.y);
return lerp(baseR, 0.94, Masks.x);
"""
    rough_node = custom("BurntBarkRoughness", rough_code, dict(Masks=(masks_node, "")), -340, 360, CT.CMOT_FLOAT1)
    require(LIB.connect_material_property(rough_node, "", MP.MP_ROUGHNESS), "Roughness")

    spec_code = "return lerp(0.24, 0.10, Masks.x);"
    spec_node = custom("BurntBarkSpec", spec_code, dict(Masks=(masks_node, "")), -340, 520, CT.CMOT_FLOAT1)
    require(LIB.connect_material_property(spec_node, "", MP.MP_SPECULAR), "Specular")

    require(not LIB.recompile_material(m), f"{name} compile failed")
    require(ASSETS.save_loaded_asset(m), f"{name} save failed")
    return m


def build_fireweed_materials() -> Dict[str, str]:
    """Build dedicated Fireweed (Chamaenerion angustifolium) master & instances on Combined_Flowers."""
    m = _get_or_create_material("M_Montana_Fireweed")
    props(
        m,
        blend_mode=ue.BlendMode.BLEND_MASKED,
        shading_model=ue.MaterialShadingModel.MSM_TWO_SIDED_FOLIAGE,
        two_sided=True,
        opacity_mask_clip_value=0.22,
        used_with_instanced_static_meshes=True,
        tangent_space_normal=True,
    )

    def node(cls, x, y, **kw):
        return props(LIB.create_material_expression(m, cls, x, y), **kw)

    def connect(src, dst, pin, src_out=""):
        require(LIB.connect_material_expressions(src, src_out, dst, pin), f"Connect {pin} failed")

    def custom(label, code, sources, x, y, out_type):
        args = [props(ue.CustomInput(), input_name=k) for k in sources]
        expr = node(ue.MaterialExpressionCustom, x, y, description=label, inputs=args, code=code, output_type=out_type)
        for key, (src, out_pin) in sources.items():
            connect(src, expr, key, out_pin)
        return expr

    ST = ue.MaterialSamplerType
    CT = ue.CustomMaterialOutputType
    MP = ue.MaterialProperty

    tex_a = ue.load_asset("/Game/PN_FoliageCollection/Textures/FlowerTextures/MasterTextures/Combined_Flowers_A")
    tex_n = ue.load_asset("/Game/PN_FoliageCollection/Textures/FlowerTextures/MasterTextures/Combined_Flowers_N")
    tex_o = ue.load_asset("/Game/PN_FoliageCollection/Textures/FlowerTextures/MasterTextures/Combined_Flowers_O")
    weather_mpc = ue.load_asset("/Game/Environment/Weather/MPC_HuntWeather")
    require(all((tex_a, tex_n, tex_o, weather_mpc)), "Missing Combined_Flowers textures or MPC_HuntWeather")

    samp_a = node(ue.MaterialExpressionTextureSample, -1350, -420, texture=tex_a, sampler_type=ST.SAMPLERTYPE_COLOR)
    samp_n = node(ue.MaterialExpressionTextureSample, -1350, -140, texture=tex_n, sampler_type=ST.SAMPLERTYPE_NORMAL)
    samp_o = node(ue.MaterialExpressionTextureSample, -1350, 140, texture=tex_o, sampler_type=ST.SAMPLERTYPE_COLOR)
    rand = node(ue.MaterialExpressionPerInstanceRandom, -1350, 420)
    local_p = node(ue.MaterialExpressionLocalPosition, -1350, 580, local_origin=ue.LocalPositionOrigin.INSTANCE)
    pos_ws = node(ue.MaterialExpressionWorldPosition, -1350, 740)
    clock = node(ue.MaterialExpressionTime, -1350, 900)
    wind = node(ue.MaterialExpressionCollectionParameter, -1350, 1060, collection=weather_mpc, parameter_name="WindVelocity")
    two_sign = node(ue.MaterialExpressionTwoSidedSign, -1020, -140)

    petal_a = node(ue.MaterialExpressionVectorParameter, -1020, -680, parameter_name="PetalColorA",
                   default_value=ue.LinearColor(0.84, 0.16, 0.56, 1.0))
    petal_b = node(ue.MaterialExpressionVectorParameter, -1020, -500, parameter_name="PetalColorB",
                   default_value=ue.LinearColor(0.95, 0.30, 0.66, 1.0))
    leaf_col = node(ue.MaterialExpressionVectorParameter, -1020, -320, parameter_name="LeafColor",
                    default_value=ue.LinearColor(0.18, 0.36, 0.10, 1.0))

    # Separate petals from stems/leaves cleanly so Fireweed blooms glow vivid rose-magenta while stalks stay lush green!
    bc_code = """
float lum = dot(TexA, float3(0.299, 0.587, 0.114));
// Magenta/pink/purple blossoms have strong R+B relative to G; stems & leaves have strong G (or yellowish-green)
float petalScore = smoothstep(0.015, 0.11, max(TexA.r, TexA.b) - TexA.g * 0.96);
// Guard against dry yellow/brownish leaf spots on lower leaves of flower_10_03/04 (high R & G, very low B)
float isYellowLeaf = smoothstep(0.10, 0.24, TexA.g - TexA.b) * smoothstep(0.12, 0.28, TexA.r - TexA.b);
float isPetal = saturate(petalScore * (1.0 - isYellowLeaf));

float3 petalTint = lerp(PetalA, PetalB, Rand);
float3 petal = petalTint * lerp(0.52, 1.32, saturate(lum * 1.45));

// Lush fresh regenerating Montana green on stems & lance leaves (cleans yellow leaf blemishes too!)
float3 leafVar = lerp(float3(0.84, 0.92, 0.80), float3(1.16, 1.08, 0.96), Rand);
float3 leaf = LeafC * leafVar * lerp(0.45, 1.38, saturate(lum * 1.65));
// Gentle height brightening toward upper sun-caught crown
leaf *= lerp(0.74, 1.12, smoothstep(0.0, 68.0, LocalPos.z));

return lerp(leaf, petal, isPetal);
"""
    bc_node = custom(
        "FireweedBaseColor", bc_code,
        dict(TexA=(samp_a, ""), PetalA=(petal_a, ""), PetalB=(petal_b, ""),
             LeafC=(leaf_col, ""), Rand=(rand, ""), LocalPos=(local_p, "")),
        -520, -420, CT.CMOT_FLOAT3,
    )
    require(LIB.connect_material_property(bc_node, "", MP.MP_BASE_COLOR), "BaseColor")

    sss_code = """
float petalScore = smoothstep(0.015, 0.11, max(TexA.r, TexA.b) - TexA.g * 0.96);
float isYellowLeaf = smoothstep(0.10, 0.24, TexA.g - TexA.b) * smoothstep(0.12, 0.28, TexA.r - TexA.b);
float isPetal = saturate(petalScore * (1.0 - isYellowLeaf));
return BaseC * lerp(float3(0.78, 0.96, 0.42), float3(1.08, 0.56, 0.92), isPetal) * 0.62;
"""
    sss_node = custom(
        "FireweedSSS", sss_code,
        dict(TexA=(samp_a, ""), BaseC=(bc_node, "")),
        -240, -180, CT.CMOT_FLOAT3,
    )
    require(LIB.connect_material_property(sss_node, "", MP.MP_SUBSURFACE_COLOR), "SSS")

    nrm_node = custom(
        "FireweedNormal", "return normalize(float3(Nrm.xy * Sign * 0.65, max(0.25, Nrm.z)));",
        dict(Nrm=(samp_n, ""), Sign=(two_sign, "")),
        -520, 40, CT.CMOT_FLOAT3,
    )
    require(LIB.connect_material_property(nrm_node, "", MP.MP_NORMAL), "Normal")

    require(LIB.connect_material_property(samp_o, "R", MP.MP_OPACITY_MASK), "OpacityMask")
    require(LIB.connect_material_property(node(ue.MaterialExpressionConstant, -260, 220, r=0.72), "", MP.MP_ROUGHNESS), "Roughness")
    require(LIB.connect_material_property(node(ue.MaterialExpressionConstant, -260, 340, r=0.14), "", MP.MP_SPECULAR), "Specular")

    # Lightweight natural Montana breeze sway driven by MPC_HuntWeather.WindVelocity (auto-disabled past 24 m)
    wpo_code = """
float h = saturate(LocalPos.z / 80.0);
float h2 = h * h;
float2 wxy = Wind.xy;
float wspd = length(wxy);
float2 wdir = wspd > 0.01 ? (wxy / wspd) : float2(0.82, 0.57);
float amp = clamp(0.85 + wspd * 0.0045, 0.85, 5.2);
float phase = Time * (1.75 + min(2.0, wspd * 0.002)) + dot(PosWS.xy * 0.01, float2(0.41, 0.29)) + Rand * 6.2831;
float sway = sin(phase) + 0.35 * sin(phase * 2.3 + 1.1);
float2 bend = wdir * (sway * amp * h2);
float2 crossDir = float2(-wdir.y, wdir.x);
bend += crossDir * (cos(phase * 1.37 + Rand * 3.1) * amp * 0.35 * h2);
return float3(bend, -length(bend) * 0.14);
"""
    wpo_node = custom(
        "FireweedWind", wpo_code,
        dict(LocalPos=(local_p, ""), PosWS=(pos_ws, ""), Time=(clock, ""), Wind=(wind, ""), Rand=(rand, "")),
        -520, 560, CT.CMOT_FLOAT3,
    )
    require(LIB.connect_material_property(wpo_node, "", MP.MP_WORLD_POSITION_OFFSET), "WPO")

    require(not LIB.recompile_material(m), "M_Montana_Fireweed compile failed")
    require(ASSETS.save_loaded_asset(m), "M_Montana_Fireweed save failed")

    # Two subtly varied instances for rich multi-tone Fireweed fields (vivid rose-magenta petals + deep natural Montana forest-green stalks!)
    mi_bright = _set_mi_params(
        _get_or_create_mi("MI_Montana_Fireweed_Bright", m),
        vectors={
            "PetalColorA": (0.58, 0.055, 0.34, 1.0),
            "PetalColorB": (0.82, 0.14, 0.50, 1.0),
            "LeafColor": (0.064, 0.152, 0.026, 1.0),
        },
    )
    mi_deep = _set_mi_params(
        _get_or_create_mi("MI_Montana_Fireweed_Deep", m),
        vectors={
            "PetalColorA": (0.44, 0.032, 0.28, 1.0),
            "PetalColorB": (0.68, 0.090, 0.42, 1.0),
            "LeafColor": (0.048, 0.124, 0.020, 1.0),
        },
    )
    return {
        "master": m.get_path_name().split(".")[0],
        "bright": mi_bright.get_path_name().split(".")[0],
        "deep": mi_deep.get_path_name().split(".")[0],
    }


def build_all_burn_materials() -> Dict[str, str]:
    """Create all burnt bark, spire, fallen log, stump, branch, and fireweed materials."""
    m_vt = _build_burnt_bark_master("M_Montana_BurntBark_VT", use_virtual_textures=True)
    m_reg = _build_burnt_bark_master("M_Montana_BurntBark", use_virtual_textures=False)

    # Check whether DeadPine barkplates/branches use virtual texture streaming (they are all Quixel Megaplant VT!)
    def pick_parent(tex_path: str) -> ue.Material:
        t = ue.load_asset(tex_path)
        require(t is not None, f"Missing texture {tex_path}")
        return m_vt if t.get_editor_property("virtual_texture_streaming") else m_reg

    dp_c = "/Game/Megaplant_Library/Tree_Dead_Pine/Textures/T_Tree_Dead_Pine_tiling_C"
    dp_n = "/Game/Megaplant_Library/Tree_Dead_Pine/Textures/T_Tree_Dead_Pine_tiling_NAH"
    bp_c = "/Game/Megaplant_Library/Tree_Dead_Pine/Textures/T_Dead_Pine_Barkplates_C"
    bp_n = "/Game/Megaplant_Library/Tree_Dead_Pine/Textures/T_Dead_Pine_Barkplates_NAH"
    br_c = "/Game/Megaplant_Library/Tree_Dead_Pine/Textures/T_Dead_Pine_Broken_Branches_C"
    br_n = "/Game/Megaplant_Library/Tree_Dead_Pine/Textures/T_Dead_Pine_Broken_Branches_NAH"
    hem_c = "/Game/Frostscape/Textures/T_HemlockBark_Basecolor"
    hem_n = "/Game/Frostscape/Textures/T_HemlockBark_Normal"
    log_c = "/Game/BlackCherryBrokenTrunks01/2_Low/Textures/T_BlackCherryBrokenTrunks01_LOW_D"
    log_n = "/Game/BlackCherryBrokenTrunks01/2_Low/Textures/T_BlackCherryBrokenTrunks01_LOW_N"

    # 1. Straight DeadPine Trunks (Peeling Black+Ochre Hero, Heavy Char Black, Weathered Silver+Charred Base)
    _set_mi_params(
        _get_or_create_mi("MI_Montana_BurntSnag_PeelingChar", pick_parent(dp_c)),
        scalars={"BarkTileU": 1.6, "BarkTileV": 0.9, "CharHeightCm": 660.0, "CharStrength": 0.96, "PeelAmount": 0.66,
                 "UpperDesat": 0.65, "UpperBrightness": 0.60, "FallenMode": 0.0},
        vectors={"UpperWoodTint": (0.44, 0.42, 0.40, 1.0), "InnerWoodTint": (0.34, 0.19, 0.088, 1.0),
                 "CharColor": (0.011, 0.010, 0.010, 1.0)},
        textures={"BarkBaseColor": dp_c, "BarkNormalMap": dp_n},
    )
    _set_mi_params(
        _get_or_create_mi("MI_Montana_BurntSnag_HeavyChar", pick_parent(dp_c)),
        scalars={"BarkTileU": 1.6, "BarkTileV": 0.9, "CharHeightCm": 1250.0, "CharStrength": 0.98, "PeelAmount": 0.14,
                 "UpperDesat": 0.78, "UpperBrightness": 0.38, "FallenMode": 0.0},
        vectors={"UpperWoodTint": (0.26, 0.25, 0.24, 1.0), "InnerWoodTint": (0.22, 0.125, 0.058, 1.0),
                 "CharColor": (0.010, 0.010, 0.010, 1.0)},
        textures={"BarkBaseColor": dp_c, "BarkNormalMap": dp_n},
    )
    _set_mi_params(
        _get_or_create_mi("MI_Montana_BurntSnag_SilverChar", pick_parent(dp_c)),
        scalars={"BarkTileU": 1.6, "BarkTileV": 0.9, "CharHeightCm": 240.0, "CharStrength": 0.90, "PeelAmount": 0.10,
                 "UpperDesat": 0.84, "UpperBrightness": 0.88, "FallenMode": 0.0},
        vectors={"UpperWoodTint": (0.52, 0.50, 0.48, 1.0), "InnerWoodTint": (0.34, 0.26, 0.18, 1.0),
                 "CharColor": (0.013, 0.012, 0.012, 1.0)},
        textures={"BarkBaseColor": dp_c, "BarkNormalMap": dp_n},
    )

    # 2. DeadPine Barkplates (Slot 1) & Broken Branches (Slot 2)
    _set_mi_params(
        _get_or_create_mi("MI_Montana_BurntBarkPlates_Char", pick_parent(bp_c)),
        scalars={"BarkTileU": 1.0, "BarkTileV": 1.0, "CharHeightCm": 950.0, "CharStrength": 0.96, "PeelAmount": 0.0,
                 "UpperDesat": 0.72, "UpperBrightness": 0.28, "FallenMode": 0.0},
        vectors={"UpperWoodTint": (0.22, 0.20, 0.19, 1.0), "CharColor": (0.011, 0.010, 0.010, 1.0)},
        textures={"BarkBaseColor": bp_c, "BarkNormalMap": bp_n},
    )
    _set_mi_params(
        _get_or_create_mi("MI_Montana_BurntBarkPlates_Weathered", pick_parent(bp_c)),
        scalars={"BarkTileU": 1.0, "BarkTileV": 1.0, "CharHeightCm": 260.0, "CharStrength": 0.86, "PeelAmount": 0.0,
                 "UpperDesat": 0.82, "UpperBrightness": 0.62, "FallenMode": 0.0},
        vectors={"UpperWoodTint": (0.48, 0.46, 0.44, 1.0), "CharColor": (0.014, 0.013, 0.013, 1.0)},
        textures={"BarkBaseColor": bp_c, "BarkNormalMap": bp_n},
    )
    _set_mi_params(
        _get_or_create_mi("MI_Montana_BurntBranch_Char", pick_parent(br_c)),
        scalars={"BarkTileU": 1.0, "BarkTileV": 1.0, "CharHeightCm": 900.0, "CharStrength": 0.88, "PeelAmount": 0.0,
                 "UpperDesat": 0.75, "UpperBrightness": 0.40, "FallenMode": 0.0},
        vectors={"UpperWoodTint": (0.32, 0.30, 0.28, 1.0), "CharColor": (0.013, 0.012, 0.012, 1.0)},
        textures={"BarkBaseColor": br_c, "BarkNormalMap": br_n},
    )
    _set_mi_params(
        _get_or_create_mi("MI_Montana_BurntBranch_Silver", pick_parent(br_c)),
        scalars={"BarkTileU": 1.0, "BarkTileV": 1.0, "CharHeightCm": 240.0, "CharStrength": 0.78, "PeelAmount": 0.0,
                 "UpperDesat": 0.84, "UpperBrightness": 0.76, "FallenMode": 0.0},
        vectors={"UpperWoodTint": (0.50, 0.48, 0.46, 1.0), "CharColor": (0.015, 0.014, 0.014, 1.0)},
        textures={"BarkBaseColor": br_c, "BarkNormalMap": br_n},
    )

    # 3. Ultra-slender Conifer Spires (SM_Montana_BurntSpire_A/B — Image 1 skyline!)
    _set_mi_params(
        _get_or_create_mi("MI_Montana_BurntSpire_HeavyChar", m_reg),
        scalars={"BarkTileU": 1.0, "BarkTileV": 1.0, "CharHeightCm": 1050.0, "CharStrength": 0.96, "PeelAmount": 0.16,
                 "UpperDesat": 0.76, "UpperBrightness": 0.42, "FallenMode": 0.0},
        vectors={"UpperWoodTint": (0.30, 0.29, 0.28, 1.0), "InnerWoodTint": (0.24, 0.135, 0.064, 1.0),
                 "CharColor": (0.011, 0.011, 0.011, 1.0)},
        textures={"BarkBaseColor": hem_c, "BarkNormalMap": hem_n},
    )
    _set_mi_params(
        _get_or_create_mi("MI_Montana_BurntSpire_SilverChar", m_reg),
        scalars={"BarkTileU": 1.0, "BarkTileV": 1.0, "CharHeightCm": 250.0, "CharStrength": 0.90, "PeelAmount": 0.06,
                 "UpperDesat": 0.86, "UpperBrightness": 0.96, "FallenMode": 0.0},
        vectors={"UpperWoodTint": (0.56, 0.54, 0.51, 1.0), "InnerWoodTint": (0.34, 0.25, 0.16, 1.0),
                 "CharColor": (0.013, 0.012, 0.012, 1.0)},
        textures={"BarkBaseColor": hem_c, "BarkNormalMap": hem_n},
    )

    # 4. Fallen Logs (Charred forest floor logs + Sun-bleached pale creekbank logs like Image 1!)
    _set_mi_params(
        _get_or_create_mi("MI_Montana_BurntLog_Char", m_reg),
        scalars={"BarkTileU": 1.0, "BarkTileV": 1.0, "CharHeightCm": 500.0, "CharStrength": 0.95, "PeelAmount": 0.20,
                 "UpperDesat": 0.70, "UpperBrightness": 0.36, "FallenMode": 1.0},
        vectors={"UpperWoodTint": (0.24, 0.21, 0.19, 1.0), "InnerWoodTint": (0.25, 0.14, 0.068, 1.0),
                 "CharColor": (0.012, 0.011, 0.011, 1.0)},
        textures={"BarkBaseColor": log_c, "BarkNormalMap": log_n},
    )
    _set_mi_params(
        _get_or_create_mi("MI_Montana_BurntLog_Bleached", m_reg),
        scalars={"BarkTileU": 1.0, "BarkTileV": 1.0, "CharHeightCm": 200.0, "CharStrength": 0.20, "PeelAmount": 0.0,
                 "UpperDesat": 0.84, "UpperBrightness": 1.22, "FallenMode": 1.0},
        vectors={"UpperWoodTint": (0.62, 0.59, 0.54, 1.0), "CharColor": (0.024, 0.022, 0.021, 1.0)},
        textures={"BarkBaseColor": log_c, "BarkNormalMap": log_n},
    )

    # 5. Charred Broken Snag Stubs / Stumps & Ground Branches
    _set_mi_params(
        _get_or_create_mi("MI_Montana_BurntStump_Char", m_reg),
        scalars={"BarkTileU": 1.6, "BarkTileV": 1.6, "CharHeightCm": 550.0, "CharStrength": 0.96, "PeelAmount": 0.18,
                 "UpperDesat": 0.76, "UpperBrightness": 0.34, "FallenMode": 0.0},
        vectors={"UpperWoodTint": (0.24, 0.22, 0.20, 1.0), "InnerWoodTint": (0.24, 0.14, 0.068, 1.0),
                 "CharColor": (0.011, 0.010, 0.010, 1.0)},
        textures={"BarkBaseColor": hem_c, "BarkNormalMap": hem_n},
    )
    _set_mi_params(
        _get_or_create_mi("MI_Montana_BurntBranchProp_Char", m_reg),
        scalars={"BarkTileU": 1.0, "BarkTileV": 1.0, "CharHeightCm": 400.0, "CharStrength": 0.92, "PeelAmount": 0.12,
                 "UpperDesat": 0.76, "UpperBrightness": 0.40, "FallenMode": 1.0},
        vectors={"UpperWoodTint": (0.30, 0.27, 0.24, 1.0), "InnerWoodTint": (0.24, 0.14, 0.068, 1.0),
                 "CharColor": (0.013, 0.012, 0.012, 1.0)},
        textures={"BarkBaseColor": hem_c, "BarkNormalMap": hem_n},
    )

    fw = build_fireweed_materials()
    return {"burnt_bark_vt": m_vt.get_path_name().split(".")[0], "burnt_bark": m_reg.get_path_name().split(".")[0], **fw}


def build_burn_grass_types(fireweed_mats: Dict[str, str]) -> Tuple[ue.LandscapeGrassType, ue.LandscapeGrassType]:
    """Create LG_BigHoleBurnFireweed & LG_BigHoleBurnFloor LandscapeGrassType assets."""
    fw_bright = ue.load_asset(fireweed_mats["bright"])
    fw_deep = ue.load_asset(fireweed_mats["deep"])
    char_br = ue.load_asset(BURN_FOLDER + "/MI_Montana_BurntBranchProp_Char")
    require(all((fw_bright, fw_deep, char_br)), "Missing fireweed/charred branch materials")

    def make_gt(name: str, entries: List[Tuple[str, List[ue.MaterialInterface] | None, float, int, int, float, float, bool]]) -> ue.LandscapeGrassType:
        path = f"{FOLDER}/LG_BigHole{name}"
        gt = (
            ue.load_asset(path)
            if ASSETS.does_asset_exist(path)
            else ue.AssetToolsHelpers.get_asset_tools().create_asset(
                f"LG_BigHole{name}", FOLDER, ue.LandscapeGrassType, ue.LandscapeGrassTypeFactory()
            )
        )
        gt.modify()
        varieties = []
        for mpath, ov, dens, c0, c1, slo, shi, contact_sh in entries:
            mesh = ue.load_asset(mpath)
            require(mesh is not None, f"Missing grass mesh {mpath}")
            v = props(
                ue.GrassVariety(),
                grass_mesh=mesh,
                override_materials=(ov if ov is not None else summer_materials(mesh)),
                grass_density=ue.PerPlatformFloat(dens),
                start_cull_distance=ue.PerPlatformInt(c0),
                end_cull_distance=ue.PerPlatformInt(c1),
                cast_dynamic_shadow=False,
                cast_contact_shadow=contact_sh,
                align_to_surface=True,
                scale_x=ue.FloatInterval(slo, shi),
                receives_decals=False,
                instance_world_position_offset_disable_distance=2400,
            )
            varieties.append(v)
        props(gt, grass_varieties=varieties)
        require(ASSETS.save_loaded_asset(gt), f"Failed saving {path}")
        return gt

    # 1. Lush Montana Burn-Scar Fireweed (tall pink-magenta spires + dense mid pink clusters + white yarrow + yellow arnica!)
    # With grass.CullDistanceScale=2.5 in DefaultEngine.ini, end_cull 2100..3000 cm renders out to 52..75 m
    # (matching LG_BigHoleMeadow/Wildflowers budget while keeping foreground dense and lush!).
    gt_fireweed = make_gt("BurnFireweed", [
        # Tall iconic Fireweed spires (55..135 cm tall)
        ("/Game/PN_FoliageCollection/Meshes/flowerMesh/flower_10_04", [fw_bright], 120.0, 1650, 3000, 0.76, 1.24, False),
        ("/Game/PN_FoliageCollection/Meshes/flowerMesh/flower_10_03", [fw_deep],   115.0, 1600, 2900, 0.76, 1.22, False),
        ("/Game/PN_FoliageCollection/Meshes/flowerMesh/flower_10_02", [fw_bright], 105.0, 1350, 2500, 0.86, 1.44, False),
        ("/Game/PN_FoliageCollection/Meshes/flowerMesh/flower_10_01", [fw_deep],    95.0, 1300, 2400, 0.86, 1.40, False),
        # Mid-height bushy magenta-pink blossom drifts filling the carpet lushly (Image 2!)
        ("/Game/PN_FoliageCollection/Meshes/flowerMesh/flower_08_04", [fw_bright], 135.0, 1300, 2400, 1.04, 1.72, False),
        ("/Game/PN_FoliageCollection/Meshes/flowerMesh/flower_08_03", [fw_deep],   125.0, 1250, 2300, 1.02, 1.66, False),
        ("/Game/PN_FoliageCollection/Meshes/flowerMesh/flower_02_02", [fw_bright],  80.0, 1350, 2500, 0.90, 1.46, False),
        # Companion white wildflowers (yarrow / pearly everlasting — exact white blooms in Image 2!)
        ("/Game/PN_FoliageCollection/Meshes/flowerMesh/flower_04_02", None,         48.0, 1200, 2200, 0.72, 1.18, False),
        ("/Game/PN_FoliageCollection/Meshes/flowerMesh/flower_05_04", None,         52.0, 1100, 2000, 0.80, 1.32, False),
        # Occasional bright yellow wildflowers (arnica / dandelion — exact yellow accents in Image 2!)
        ("/Game/PN_FoliageCollection/Meshes/flowerMesh/flower_07_02", None,         22.0, 1000, 1850, 0.88, 1.42, False),
    ])

    # 2. Burn-Scar Forest Floor (regenerating lush green grass tufts + charred twigs + mineral gravel pebbles)
    gt_floor = make_gt("BurnFloor", [
        ("/Game/PN_GrassLibrary/Meshes/grassMesh/lowGrass_02_01_SM", None,      125.0, 1200, 2350, 0.76, 1.38, False),
        ("/Game/PN_GrassLibrary/Meshes/grassMesh/lowGrass_04_01_SM", None,      100.0, 1350, 2600, 0.72, 1.34, False),
        ("/Game/Frostscape/Meshes/SM_Grass_A",                       [meadow_material()], 105.0, 1550, 2950, 0.86, 1.42, False),
        ("/Game/Frostscape/Meshes/SM_Branch_A",                      [char_br],  14.0,  900, 1800, 0.36, 0.78, True),
        ("/Game/Frostscape/Meshes/SM_Branch_B",                      [char_br],  14.0,  900, 1800, 0.34, 0.74, True),
        ("/Game/MWLandscapeAutoMaterial/Meshes/Cover/SM_MWAM_StoneA", None,      24.0,  650, 1350, 0.22, 0.58, False),
        ("/Game/MWLandscapeAutoMaterial/Meshes/Cover/SM_MWAM_StoneC", None,      22.0,  650, 1350, 0.24, 0.66, False),
    ])
    return gt_fireweed, gt_floor


def update_forest_material_with_burn(
    biomes_tex: ue.Texture2D,
    riverbed_tex: ue.Texture2D,
    water_z_tex: ue.Texture2D,
    burn_mask_tex: ue.Texture2D,
    gt_fireweed: ue.LandscapeGrassType,
    gt_floor: ue.LandscapeGrassType,
) -> ue.Material:
    """Rebuild M_BigHoleForest IN-PLACE adding seamless burn-scar soil, ash, fireweed & creek-pebble blending.

    Where BurnMask.r == 0 (85% of the playable valley), outputs are identical to the baseline Big Hole material.
    """
    m = ue.load_asset(FOREST_MAT)
    require(m is not None, f"Missing {FOREST_MAT}")
    cfg = json.loads((HERE / "forest.json").read_text())
    grass_inputs = [
        props(ue.GrassInput(), name=name, grass_type=grass_type(name, cfg[name.lower()]))
        for name in ("Meadow", "Understory", "ForestFloor", "Wildflowers")
    ] + [
        props(ue.GrassInput(), name="BurnFireweed", grass_type=gt_fireweed),
        props(ue.GrassInput(), name="BurnFloor", grass_type=gt_floor),
    ]

    m.modify()
    LIB.delete_all_material_expressions(m)
    m.set_editor_property("tangent_space_normal", True)

    def node(cls, x, y, **kw):
        return props(LIB.create_material_expression(m, cls, x, y), **kw)

    def tex_obj(path, x, y, mode):
        asset = ue.load_asset(path)
        require(asset is not None, f"Missing texture {path}")
        return node(ue.MaterialExpressionTextureObject, x, y, texture=asset, sampler_type=mode)

    def tex_obj_loaded(asset, x, y, mode):
        require(asset is not None, "Missing loaded texture")
        return node(ue.MaterialExpressionTextureObject, x, y, texture=asset, sampler_type=mode)

    def connect(src, dst, pin, src_out=""):
        require(LIB.connect_material_expressions(src, src_out, dst, pin), f"Connect failed {pin}")

    def custom(label, code, sources, x, y, out_type):
        args = [props(ue.CustomInput(), input_name=k) for k in sources]
        expr = node(ue.MaterialExpressionCustom, x, y, description=label, inputs=args, code=code, output_type=out_type)
        for key, src in sources.items():
            connect(src, expr, key)
        return expr

    ST = ue.MaterialSamplerType
    CT = ue.CustomMaterialOutputType
    MP = ue.MaterialProperty

    pos = node(ue.MaterialExpressionWorldPosition, -2200, -900)
    camera = node(ue.MaterialExpressionCameraPositionWS, -2200, -700)

    # 15 TextureObjects total (cleanly within 16-sampler limit!)
    biomes = tex_obj_loaded(biomes_tex, -2200, -1850, ST.SAMPLERTYPE_MASKS)
    riverbed = tex_obj_loaded(riverbed_tex, -2200, -1620, ST.SAMPLERTYPE_MASKS)
    water_z = tex_obj_loaded(water_z_tex, -2200, -1390, ST.SAMPLERTYPE_LINEAR_GRAYSCALE)
    burn_tex = tex_obj_loaded(burn_mask_tex, -2200, -1160, ST.SAMPLERTYPE_MASKS)
    meadow = tex_obj("/Game/Frostscape/Textures/T_GroundGrass_Basecolor", -2200, -450, ST.SAMPLERTYPE_COLOR)
    earth = tex_obj("/Game/Frostscape/Textures/T_Ground_Basecolor", -2200, -250, ST.SAMPLERTYPE_COLOR)
    stone = tex_obj("/Game/Environment/Textures/T_HuntRockGround_D", -2200, -50, ST.SAMPLERTYPE_COLOR)
    detail_n = tex_obj("/Game/Frostscape/Textures/T_GroundGrass_Normal", -2200, 150, ST.SAMPLERTYPE_NORMAL)
    gravel_col = tex_obj("/Game/GravelGround1_01/Texture/GravelGround1_01/T_GravelGround1_01_BaseColor", -2200, 350, ST.SAMPLERTYPE_COLOR)
    gravel_nrm = tex_obj("/Game/GravelGround1_01/Texture/GravelGround1_01/T_GravelGround1_01_Normal", -2200, 550, ST.SAMPLERTYPE_NORMAL)
    sand_col = tex_obj("/Game/MWLandscapeAutoMaterial/Textures/Ground/TEX_MWAM_SandA_col", -2200, 750, ST.SAMPLERTYPE_COLOR)
    cobble_col = tex_obj("/Game/MWLandscapeAutoMaterial/Textures/Ground/TEX_MWAM_Stones_col", -2200, 950, ST.SAMPLERTYPE_COLOR)
    cobble_nrm = tex_obj("/Game/MWLandscapeAutoMaterial/Textures/Ground/TEX_MWAM_Stones_nrm", -2200, 1150, ST.SAMPLERTYPE_NORMAL)
    moss = tex_obj("/Game/RockSample/Textures/T_Moss_C", -2200, 1350, ST.SAMPLERTYPE_COLOR)
    earth_n = tex_obj("/Game/Frostscape/Textures/T_Ground_Normal", -2200, 1550, ST.SAMPLERTYPE_NORMAL)

    hab = custom(
        "Habitat",
        "return Texture2DSampleLevel(Biomes,BiomesSampler,(PosWS.xy*(4064./3200000.)+2032.5)/4096.,0).rgb;",
        dict(PosWS=pos, Biomes=biomes), -1560, -1720, CT.CMOT_FLOAT3,
    )
    rb = custom(
        "RiverbedAtlas",
        "return Texture2DSampleLevel(Riverbed,RiverbedSampler,(PosWS.xy*(4064./3200000.)+2032.5)/4096.,0);",
        dict(PosWS=pos, Riverbed=riverbed), -1560, -1460, CT.CMOT_FLOAT4,
    )
    haw_node = custom(
        "PixelHeightAboveWater",
        """
float2 uv = (PosWS.xy * (4064.0 / 3200000.0) + 2032.5) / 4096.0;
float wz = 780.0 + Texture2DSampleLevel(WaterZ, WaterZSampler, uv, 0).r * 1280.0;
return PosWS.z * 0.01 - wz;
""",
        dict(PosWS=pos, WaterZ=water_z), -1560, -1200, CT.CMOT_FLOAT1,
    )
    # BurnMask: R=BurnIntensity (0..1), G=AshCharSeverity (0..1), B=FireweedBloom (0..1)
    burn_node = custom(
        "BurnScarAtlas",
        "return Texture2DSampleLevel(BurnMask,BurnMaskSampler,(PosWS.xy*(4064./3200000.)+2032.5)/4096.,0).rgb;",
        dict(PosWS=pos, BurnMask=burn_tex), -1560, -960, CT.CMOT_FLOAT3,
    )

    # 4 baseline grass weights + 2 burn-scar weights (smoothly cross-faded across the ~900 m ecotone!)
    cover_base = custom("GroundCoverBase", """
float2 q = PosWS.xy * 0.01;
float bank = smoothstep(0.08, 0.45, RB.r) * (1.0 - smoothstep(0.09, 0.53 + RB.g, HAW));
float burn = Burn.r;
float ash = Burn.g;
float stand = Habitat.b * (1.0 - bank);
// Outside burn: identical to baseline. Inside burn: meadow grass stays alive in sunlit openings while BurnFloor adds pioneer grass!
float meadowW = saturate(Habitat.r * 1.26 + stand * 0.64) * lerp(1.0, saturate(0.55 - 0.30 * ash), burn);
float underW = Habitat.g * lerp(1.0, 0.72, burn);
float floorW = stand * (1.0 - 0.88 * burn);
float patch = sin(dot(q,float2(.143,.091)) + 1.3 * sin(q.y*.053))
            + sin(dot(q,float2(-.059,.165)) + sin(q.x*.097));
float bloomW = smoothstep(-.35, .92, patch) * Habitat.r * (1.0 - stand) * (1.0 - 0.92 * burn);
return float4(meadowW, underW, floorW, bloomW);
""", dict(PosWS=pos, Habitat=hab, RB=rb, HAW=haw_node, Burn=burn_node), -1180, -1950, CT.CMOT_FLOAT4)

    cover_burn = custom("GroundCoverBurn", """
float2 q = PosWS.xy * 0.01;
float bank = smoothstep(0.08, 0.45, RB.r) * (1.0 - smoothstep(0.08, 0.48 + RB.g * 0.9, HAW));
float burn = Burn.r;
float ash = Burn.g;
float fwBase = Burn.b;
// Multi-scale organic drift waves so Fireweed forms natural sweeping magenta meadows with subtle reddish-dirt trails!
float w1 = sin(dot(q, float2(0.073, 0.119)) + 1.2 * sin(q.x * 0.041 - q.y * 0.037));
float w2 = sin(dot(q, float2(-0.161, 0.087)) + sin(q.y * 0.089));
float drift = saturate(0.64 + 0.24 * w1 + 0.16 * w2);
float fireweedW = fwBase * (1.0 - bank) * smoothstep(0.02, 0.22, burn) * drift;
float burnFloorW = burn * (1.0 - bank) * saturate(0.55 + 0.45 * ash + 0.20 * w2);
return float2(fireweedW, burnFloorW);
""", dict(PosWS=pos, RB=rb, HAW=haw_node, Burn=burn_node), -1180, -1620, CT.CMOT_FLOAT2)

    grass_out = node(ue.MaterialExpressionLandscapeGrassOutput, -420, -1820, grass_types=grass_inputs)
    pins = LIB.get_material_expression_input_names(grass_out)
    require(len(pins) == 6, f"Expected 6 grass pins, got {pins}")
    for i in range(4):
        ch = node(ue.MaterialExpressionComponentMask, -820, -2100 + i * 115,
                  r=i == 0, g=i == 1, b=i == 2, a=i == 3)
        connect(cover_base, ch, "")
        connect(ch, grass_out, str(pins[i]))
    for i in range(2):
        ch = node(ue.MaterialExpressionComponentMask, -820, -1600 + i * 115,
                  r=i == 0, g=i == 1, b=False, a=False)
        connect(cover_burn, ch, "")
        connect(ch, grass_out, str(pins[4 + i]))

    slope = node(ue.MaterialExpressionVertexNormalWS, -2200, -2050)
    patches = custom("Soil, gravel and moss", """
float2 q = PosWS.xy * .01;
float2 rot1 = float2(.8387*q.x + .5446*q.y, .8387*q.y - .5446*q.x);
float2 rot2 = float2(.3746*q.x - .9272*q.y, .9272*q.x + .3746*q.y);
float2 wq = q + (Texture2DSample(Earth, EarthSampler, rot2 / 53.1).rg - .5) * 4.2;
float m1 = Texture2DSample(Earth, EarthSampler, (rot1 + wq * .25) / 37.3).g;
float m2 = Texture2DSample(Earth, EarthSampler, (rot2 - wq * .18) / 79.7).g;
float mFine = Texture2DSample(Earth, EarthSampler, wq / 9.3).r;
float mottling = (m1 * .52 + m2 * .48) + .36 * mFine;
float drift = sin(dot(q,float2(.19,.083)) + sin(q.y*.29)) * .12
            + sin(dot(q,float2(.041,-.13)) + sin(q.x*.15)) * .15;
float dry = saturate(.44 + drift + (mottling-.22)*1.02 + .18*(1.-Habitat.r) - .26*Habitat.b);
float soil = saturate(.32 + .50*dry + .42*Habitat.b);
float gravel = .78*smoothstep(.60,.88,dry + .12*RB.r + .000004*max(PosWS.z-99000.,0.));
float moss = smoothstep(.23,.78,Habitat.b*.85 + .21*RB.r - drift - .42*mottling);
return float3(soil,gravel,moss);
""", dict(PosWS=pos, Earth=earth, Habitat=hab, RB=rb), -1220, 860, CT.CMOT_FLOAT3)

    base_code = """
float3 p = PosWS.xyz * 0.01;
float2 q = p.xy;
float2 uneven = Texture2DSample(Earth, EarthSampler, q / 117.0).rg;
float2 bent = q + 1.1 * uneven + 0.52 * sin(q.yx * 0.37 + q.xy * 0.16);
float cloud = 0.5 + 0.20 * sin(dot(q, float2(0.009, 0.012)) + sin(q.x * 0.023))
                  + 0.16 * sin(dot(q, float2(0.021, -0.008)) + sin(q.y * 0.037))
                  + 0.09 * sin(dot(q, float2(0.061, 0.052)));
float2 oblique = float2(bent.x * 0.8 + bent.y * 0.6, bent.y * 0.8 - bent.x * 0.6);
float3 grass = lerp(Texture2DSample(Meadow, MeadowSampler, bent / 4.3).rgb,
                    Texture2DSample(Meadow, MeadowSampler, oblique / 13.7).rgb, 0.42);
float3 soil = Texture2DSample(Earth, EarthSampler, q / 2.65).rgb;
float3 weathering = Texture2DSample(Earth, EarthSampler, bent.yx / 52.1).rgb;
float3 w = pow(abs(Surf.xyz), 4);
w /= max(0.001, w.x + w.y + w.z);
float3 stone = w.x * Texture2DSample(Stone, StoneSampler, (p.yz + uneven) / 6.4).rgb
             + w.y * Texture2DSample(Stone, StoneSampler, (p.xz + uneven) / 6.4).rgb
             + w.z * Texture2DSample(Stone, StoneSampler, bent / 6.4).rgb;
stone = lerp(stone, weathering * 1.24, 0.34);
float rock = smoothstep(0.036, 0.135, 1.0 - abs(Surf.z) + (cloud - 0.5) * 0.065 + 0.00014 * max(p.z - 1070.0, 0.0));

float gate = smoothstep(0.08, 0.45, RB.r);
float pointBar = RB.g;
float coarse = RB.b;
float erosion = RB.a;

float2 rotA = float2(q.x * 0.8387 - q.y * 0.5446, q.x * 0.5446 + q.y * 0.8387);
float2 rotB = float2(q.x * 0.3746 + q.y * 0.9272, -q.x * 0.9272 + q.y * 0.3746);
float nSuper = Texture2DSample(Earth, EarthSampler, rotB / 163.0).g;
float nMacro = Texture2DSample(Earth, EarthSampler, rotA / 47.3).g;
float nMid   = Texture2DSample(Earth, EarthSampler, rotB / 13.1).r;
float nFine  = Texture2DSample(GravelCol, GravelColSampler, rotA / 3.7).g;
float orgNoise = (nMacro * 0.44 + nMid * 0.36 + nFine * 0.20) - 0.5;
float reachNoise = (nSuper * 0.56 + nMacro * 0.32 + nMid * 0.12) - 0.5;

float2 rbWarp = q + (Texture2DSample(Earth, EarthSampler, rotB / 19.7).rg - 0.5) * 1.85;
float2 rbRot = float2(rbWarp.x * 0.8387 - rbWarp.y * 0.5446, rbWarp.x * 0.5446 + rbWarp.y * 0.8387);

float3 siltBase = lerp(soil * float3(0.36, 0.36, 0.28), weathering * float3(0.28, 0.31, 0.23), 0.54);
float3 siltDetail = Texture2DSample(Earth, EarthSampler, rbWarp / 2.65).rgb * float3(0.40, 0.39, 0.31);
float3 siltStreak = Texture2DSample(SandCol, SandColSampler, rbRot / 6.9).rgb * float3(0.32, 0.33, 0.26);
float3 silt = lerp(lerp(siltBase, siltDetail, 0.52), siltStreak, 0.26) * (0.76 + 0.44 * nMid);

float3 sandRaw = lerp(Texture2DSample(SandCol, SandColSampler, rbWarp / 2.9).rgb,
                      Texture2DSample(SandCol, SandColSampler, rbRot / 11.3).rgb, 0.45);
float sandLum = dot(sandRaw, float3(0.30, 0.59, 0.11));
float3 sand = lerp(float3(sandLum, sandLum, sandLum), sandRaw, 0.22) * float3(0.74, 0.73, 0.68);

float3 gravelRaw = lerp(Texture2DSample(GravelCol, GravelColSampler, rbWarp / 1.15).rgb,
                        Texture2DSample(GravelCol, GravelColSampler, rbRot / 3.95).rgb, 0.34);
float gravelLum = dot(gravelRaw, float3(0.30, 0.59, 0.11));
float3 gravel = lerp(float3(gravelLum, gravelLum, gravelLum), gravelRaw, 0.62) * float3(0.84, 0.83, 0.80);

float3 moss = Texture2DSample(Moss,MossSampler,oblique/1.85).rgb;
float3 turf = lerp(grass * float3(.62,.84,.61), soil * float3(.80,.72,.58), Patches.r);
turf = lerp(turf, moss * float3(.76,.83,.58), Patches.b * .86);
float3 grit = lerp(gravel, sand, .16 + .38 * gate);
turf = lerp(turf, grit * .73, Patches.g);

float camDistM = length(ViewPos.xyz - PosWS.xyz) * 0.01;
float distanceFade = smoothstep(12., 41., camDistM);
float turfCover = saturate(Habitat.r * 1.36 + Habitat.b * .62) * (1. - .56 * Patches.g);
float3 farGrass = grass * lerp(float3(.50,.84,.40),float3(.86,1.04,.57),cloud);
turf = lerp(turf, farGrass, .94 * distanceFade * turfCover);
float3 upland = lerp(turf, stone * .58, rock) * (.76 + .32 * cloud) * clamp(.80 + 1.5 * weathering.g, .87, 1.36);
upland *= lerp(float3(1,1,1), float3(.57,.65,.54), Habitat.b);

// --- Seamless Post-Wildfire Burn Scar Ground (Gritty Reddish-Brown Gravelly Earth + Dark Charcoal Ash + Pioneer Green + Natural Olive-Umber Distant Hillsides!) ---
float burnRaw = Burn.r;
if (burnRaw > 0.002)
{
    // Warp transition softly with multi-scale organic noise so ground edges dissolve patch-by-patch!
    float burnMask = saturate(smoothstep(0.02, 0.96, burnRaw + orgNoise * 0.24 * (1.0 - abs(burnRaw * 2.0 - 1.0))));
    float ashMask = saturate(Burn.g * 0.92 + (0.5 - nMid) * 0.34 * burnMask);
    float fwMask = Burn.b;

    // 1. Gritty Montana reddish-brown gravelly mineral forest soil (exact trail/floor texture of Image 2!)
    float3 redEarth = lerp(soil * float3(0.42, 0.29, 0.19), gravel * float3(0.48, 0.35, 0.25), 0.48 + 0.34 * nFine);
    // 2. Deep matte charcoal-soot & charred humus pockets around standing snags
    float3 ashEarth = lerp(soil * float3(0.068, 0.062, 0.056), gravel * float3(0.092, 0.086, 0.078), 0.46 + 0.30 * nMid);
    // 3. Rich dark regenerating forest olive-green grass & moss floor
    float3 regenGrass = lerp(grass * float3(0.32, 0.48, 0.18), moss * float3(0.28, 0.40, 0.16), 0.32);

    float ashMix = smoothstep(0.24, 0.76, ashMask + orgNoise * 0.28);
    float3 burnSoil = lerp(redEarth, ashEarth, ashMix * 0.76);
    float greenCover = saturate(0.24 + 0.46 * fwMask - 0.36 * ashMix + 0.22 * (nMacro - 0.5));
    float3 burnGround = lerp(burnSoil, regenGrass, greenCover * 0.68);

    // Distant hillside bridging (24..120 m): natural muted Montana olive-brown & dark ash slopes (matching Image 1!)
    // with ONLY a whisper-subtle organic dusty mauve-rose undertone in dense sunlit fireweed pockets (NEVER bright pink!)
    float farBurnFade = smoothstep(24.0, 120.0, camDistM);
    float3 oliveHill = lerp(burnSoil * 0.92, farGrass * float3(0.48, 0.56, 0.36), 0.48 + 0.22 * fwMask);
    float floralHint = saturate(fwMask * smoothstep(0.38, 0.82, nMid) * (1.0 - rock));
    float3 fireweedHill = lerp(oliveHill, float3(0.145, 0.082, 0.105), floralHint * 0.24);
    burnGround = lerp(burnGround, fireweedHill, farBurnFade * 0.85);

    // Keep steep rocky outcrops & cliffs authentic weathered Montana stone
    float3 burnUpland = lerp(burnGround, stone * float3(0.44, 0.42, 0.39), rock) * (0.82 + 0.26 * cloud);
    upland = lerp(upland, burnUpland, burnMask);
}

// 4. Washed 8-25 cm river cobbles (gently warmed toward Montana Belt reddish-brown argillite inside burn basin — Image 1!)
float3 cobbleRaw = lerp(Texture2DSample(CobbleCol, CobbleColSampler, rbWarp / 1.85).rgb,
                        Texture2DSample(CobbleCol, CobbleColSampler, rbRot / 5.7).rgb, 0.35);
float3 cobble = cobbleRaw * lerp(float3(0.78, 0.78, 0.77), float3(0.88, 0.69, 0.58), burnRaw * 0.65);
float3 gravelRiver = gravel * lerp(float3(1.0, 1.0, 1.0), float3(1.08, 0.88, 0.76), burnRaw * 0.55);

float siltPocket = smoothstep(-0.14, 0.28, -orgNoise + 0.18 * (0.5 - nMacro));
float depthSiltBias = smoothstep(0.35, 1.9, -HAW) * 0.34 + siltPocket * 0.22;
float localCoarse = saturate(coarse - depthSiltBias + orgNoise * 0.46);
float3 bedCol = lerp(silt, sand, smoothstep(0.22, 0.46, localCoarse));
bedCol = lerp(bedCol, gravelRiver, smoothstep(0.36, 0.68, localCoarse));
bedCol = lerp(bedCol, cobble, smoothstep(0.62, 0.92, localCoarse));

float3 cutbank = lerp(soil * float3(0.50, 0.46, 0.40), stone * 0.74, smoothstep(0.14, 0.40, 1.0 - abs(Surf.z)));
bedCol = lerp(bedCol, cutbank, saturate(erosion * 0.82));

float barPresence = saturate(pointBar * 1.15 + smoothstep(0.08, 0.46, reachNoise) * 0.36 - smoothstep(-0.38, -0.02, reachNoise) * 0.28);
float bankDistNoise = orgNoise * 0.22 + (nFine - 0.5) * 0.08;
float bankEnv = smoothstep(0.73 - 0.26 * barPresence + bankDistNoise, 0.90 - 0.14 * barPresence + bankDistNoise, RB.r);
float skirtEnv = smoothstep(0.54 - 0.20 * barPresence + bankDistNoise, 0.86 - 0.10 * barPresence + bankDistNoise, RB.r);

float hawWarp = HAW + orgNoise * 0.42 + (nFine - 0.5) * 0.14;
float bedTopM = 0.04 + 0.55 * barPresence;
float subBed = gate * (1.0 - smoothstep(-0.18, 0.04, hawWarp));
float dryBed = bankEnv * (1.0 - smoothstep(bedTopM - 0.14, bedTopM + 0.24, hawWarp));
float bedBlend = saturate(max(subBed, dryBed));

float skirtBlend = skirtEnv * (1.0 - smoothstep(bedTopM - 0.08, bedTopM + 0.48 + 0.28 * barPresence, hawWarp));
float3 bankLoam = lerp(
    lerp(upland * float3(0.84, 0.88, 0.74), gravelRiver * float3(0.76, 0.75, 0.70), 0.42 + 0.26 * nMid),
    moss * float3(0.54, 0.68, 0.38),
    (0.24 + 0.22 * saturate(0.5 - reachNoise)) * (1.0 - 0.45 * burnRaw)
);
float3 col = lerp(upland, bankLoam, skirtBlend * (0.58 + 0.26 * saturate(nMid + 0.20)));

float dryCoarse = saturate(max(localCoarse, 0.48 + 0.32 * nMid + 0.24 * (nFine - 0.5)));
float3 dryBankCol = lerp(
    lerp(sand * float3(0.74, 0.73, 0.67), gravelRiver * float3(0.82, 0.81, 0.77), smoothstep(0.16, 0.50, dryCoarse)),
    cobble * float3(0.76, 0.76, 0.74),
    smoothstep(0.54, 0.86, dryCoarse)
);
float subMask = 1.0 - smoothstep(-0.26, -0.01, HAW + orgNoise * 0.10);
float3 finalBed = lerp(dryBankCol, bedCol, saturate(subMask + erosion * 0.38));
col = lerp(col, finalBed, bedBlend);

float wetAmt = gate * (1.0 - smoothstep(-0.14, 0.12 + 0.05 * barPresence, HAW + orgNoise * 0.14));
float darkMul = lerp(0.62, 0.52, dryCoarse);
col *= lerp(1.0, darkMul, wetAmt * saturate(bedBlend * 0.95 + 0.20));
return col;
"""
    base_node = custom(
        "RiverbedBaseColor",
        base_code,
        dict(
            PosWS=pos, ViewPos=camera, Surf=slope, Habitat=hab, RB=rb, HAW=haw_node, Patches=patches,
            Burn=burn_node, Moss=moss, Meadow=meadow, Earth=earth, Stone=stone,
            GravelCol=gravel_col, SandCol=sand_col, CobbleCol=cobble_col,
        ),
        -750, -350, CT.CMOT_FLOAT3,
    )
    require(LIB.connect_material_property(base_node, "", MP.MP_BASE_COLOR), "BaseColor pin")

    nrm_code = """
float2 p = PosWS.xy * 0.01;
float2 nUpland = Texture2DSample(DetailN, DetailNSampler, (p + 0.55 * sin(p.yx * 0.35)) / 4.3).rg * 2.0 - 1.0;
float2 nEarth = Texture2DSample(EarthN, EarthNSampler, p / 2.65).rg * 2.0 - 1.0;
float2 rotB = float2(p.x * .3746 + p.y * .9272, -p.x * .9272 + p.y * .3746);
float2 rbWarp = p + (Texture2DSample(Earth, EarthSampler, rotB / 19.7).rg - .5) * 1.85;
float2 rbRot = float2(rbWarp.x * 0.8387 - rbWarp.y * 0.5446, rbWarp.x * 0.5446 + rbWarp.y * 0.8387);
float2 nGravel = lerp(
    Texture2DSample(GravelNrm, GravelNrmSampler, rbWarp / 1.15).rg,
    Texture2DSample(GravelNrm, GravelNrmSampler, rbRot / 3.95).rg,
    0.34
) * 2.0 - 1.0;
float2 nCobble = Texture2DSample(CobbleNrm, CobbleNrmSampler, rbWarp / 1.85).rg * 2.0 - 1.0;
float gate = smoothstep(0.08, 0.45, RB.r);
float bankEnv = smoothstep(0.68 - 0.24 * RB.g, 0.88 - 0.12 * RB.g, RB.r);
float bedTopM = 0.06 + 0.50 * RB.g;
float subBed = gate * (1.0 - smoothstep(-0.16, 0.04, HAW));
float dryBed = bankEnv * (1.0 - smoothstep(bedTopM - 0.14, bedTopM + 0.24, HAW));
float bedBlend = saturate(max(subBed, dryBed));
float coarse = max(RB.b, smoothstep(-0.06, 0.12, HAW) * 0.64);
float2 nBed = lerp(nGravel * 0.22, nGravel * 0.96, smoothstep(0.24, 0.58, coarse));
nBed = lerp(nBed, nCobble * 1.00, smoothstep(0.56, 0.86, coarse));
float2 nLand = lerp(nUpland * .45, nEarth * .69, Patches.r);
nLand = lerp(nLand, nGravel * .83, Patches.g);
// Inside burn scar, emphasize crisp gravelly mineral soil & ash micro-relief!
float2 nBurn = lerp(nEarth * 0.90, nGravel * 1.15, 0.50 + 0.30 * Burn.g);
nLand = lerp(nLand, nBurn, Burn.r * 0.85);
float2 nFinal = lerp(nLand, nBed * 0.82, bedBlend);
return normalize(float3(nFinal, 1.0));
"""
    nrm_node = custom(
        "RiverbedNormal",
        nrm_code,
        dict(PosWS=pos, RB=rb, HAW=haw_node, DetailN=detail_n, GravelNrm=gravel_nrm, CobbleNrm=cobble_nrm,
             Patches=patches, EarthN=earth_n, Earth=earth, Burn=burn_node),
        -750, 320, CT.CMOT_FLOAT3,
    )
    require(LIB.connect_material_property(nrm_node, "", MP.MP_NORMAL), "Normal pin")

    rough_code = """
float2 q = PosWS.xy * 0.01;
float2 rotA = float2(q.x * 0.8387 - q.y * 0.5446, q.x * 0.5446 + q.y * 0.8387);
float orgN = (Texture2DSample(Earth, EarthSampler, rotA / 17.3).r - 0.5) * 0.18;
float gate = smoothstep(0.08, 0.45, RB.r);
float bankEnv = smoothstep(0.68 - 0.24 * RB.g, 0.88 - 0.12 * RB.g, RB.r);
float bedTopM = 0.06 + 0.50 * RB.g + orgN;
float wetTopM = 0.08 + 0.05 * RB.g + orgN * 0.55;
float subBed = gate * (1.0 - smoothstep(-0.16, 0.04, HAW));
float dryBed = bankEnv * (1.0 - smoothstep(bedTopM - 0.14, bedTopM + 0.24, HAW));
float bedBlend = saturate(max(subBed, dryBed));
float wetAmt = gate * (1.0 - smoothstep(wetTopM - 0.10, wetTopM + 0.10, HAW)) * smoothstep(0.20, 0.78, bedBlend);
float dryRough = lerp(lerp(0.88, 0.94, Burn.r * (0.5 + 0.5 * Burn.g)), 0.82, bedBlend);
float wetRough = lerp(0.42, 0.24, RB.b);
return saturate(lerp(dryRough, wetRough, wetAmt));
"""
    rough_node = custom(
        "RiverbedRoughness",
        rough_code,
        dict(PosWS=pos, RB=rb, HAW=haw_node, Earth=earth, Burn=burn_node),
        -750, 680, CT.CMOT_FLOAT1,
    )
    require(LIB.connect_material_property(rough_node, "", MP.MP_ROUGHNESS), "Roughness pin")

    spec_code = """
float gate = smoothstep(0.08, 0.45, RB.r);
float bedTopM = 0.07 + 0.82 * RB.g;
float bedBlend = gate * (1.0 - smoothstep(bedTopM - 0.12, bedTopM + 0.15, HAW));
float wetTopM = 0.08 + 0.07 * RB.g;
float wetAmt = gate * (1.0 - smoothstep(wetTopM - 0.09, wetTopM + 0.09, HAW)) * smoothstep(0.20, 0.78, bedBlend);
float drySpec = lerp(0.18, 0.11, Burn.r * (0.4 + 0.6 * Burn.g));
return lerp(drySpec, lerp(0.24, 0.36, RB.b), wetAmt);
"""
    spec_node = custom("RiverbedSpecular", spec_code, dict(RB=rb, HAW=haw_node, Burn=burn_node), -750, 880, CT.CMOT_FLOAT1)
    require(LIB.connect_material_property(spec_node, "", MP.MP_SPECULAR), "Specular pin")

    require(not LIB.recompile_material(m), "M_BigHoleForest compile failed")
    require(ASSETS.save_loaded_asset(m), "M_BigHoleForest save failed")
    return m


def _load_all_species(manifest: dict) -> List[Tuple[str, ue.StaticMesh, List[ue.MaterialInterface], int]]:
    sm_sub = ue.get_editor_subsystem(ue.StaticMeshEditorSubsystem)
    loaded = []
    for sp in manifest["species"]:
        mesh = ue.load_asset(sp["mesh"])
        require(mesh is not None, f"Missing tree mesh {sp['mesh']}")
        coll = sm_sub.get_simple_collision_count(mesh) + sm_sub.get_convex_collision_count(mesh)
        require(coll > 0, f"Tree mesh has zero collision: {sp['mesh']}")
        ov_dict = {int(k): v for k, v in sp["materials"].items()}
        mats = build_material_overrides(mesh, ov_dict)
        loaded.append((sp["name"], mesh, mats, int(sp["cull_end_cm"])))
    return loaded


def _configure_tree_hism(actor: ue.Actor, name: str, mesh: ue.StaticMesh, mats: List[ue.MaterialInterface], far: int) -> ue.HierarchicalInstancedStaticMeshComponent:
    c = component(actor, HISM)
    c.set_mobility(ue.ComponentMobility.STATIC)
    c.set_static_mesh(mesh)
    wpo_dist = 0 if name.startswith("Burnt") else 4200
    props(
        c,
        override_materials=mats,
        component_tags=[name],
        generate_overlap_events=False,
        visible_in_ray_tracing=False,
        affect_distance_field_lighting=False,
        receives_decals=True,
        shadow_cache_invalidation_behavior=ue.ShadowCacheInvalidationBehavior.STATIC,
        world_position_offset_disable_distance=wpo_dist,
    )
    c.set_collision_profile_name("BlockAll")
    c.set_cull_distances(int(0.83 * far), far)
    return c


def _burn_detail_materials(bucket: str, mesh: ue.StaticMesh) -> List[ue.MaterialInterface]:
    if bucket.startswith("BurnLogChar_"):
        mat = ue.load_asset(BURN_FOLDER + "/MI_Montana_BurntLog_Char")
        require(mat is not None, "Missing MI_Montana_BurntLog_Char")
        return [mat for _ in mesh.get_editor_property("static_materials")]
    if bucket.startswith("BurnLogBleached_"):
        mat = ue.load_asset(BURN_FOLDER + "/MI_Montana_BurntLog_Bleached")
        require(mat is not None, "Missing MI_Montana_BurntLog_Bleached")
        return [mat for _ in mesh.get_editor_property("static_materials")]
    if bucket.startswith("BurnStump_"):
        mat = ue.load_asset(BURN_FOLDER + "/MI_Montana_BurntStump_Char")
        require(mat is not None, "Missing MI_Montana_BurntStump_Char")
        return [mat for _ in mesh.get_editor_property("static_materials")]
    if bucket.startswith("BurnBranch_"):
        mat = ue.load_asset(BURN_FOLDER + "/MI_Montana_BurntBranchProp_Char")
        require(mat is not None, "Missing MI_Montana_BurntBranchProp_Char")
        return [mat for _ in mesh.get_editor_property("static_materials")]
    if bucket.startswith("MossMound_"):
        mat = ue.load_asset(MOSS_MOUND_MAT)
        require(mat is not None, f"Missing {MOSS_MOUND_MAT}")
        return [mat for _ in mesh.get_editor_property("static_materials")]
    if bucket.startswith("LushBush_"):
        mats = [slot.material_interface for slot in mesh.get_editor_property("static_materials")]
        leaf_mat = ue.load_asset(LUSH_BUSH_LEAVES[bucket])
        hide_mat = ue.load_asset(HIDE_SNOW_MAT)
        require(leaf_mat is not None and hide_mat is not None, f"Missing bush mats for {bucket}")
        for i, m in enumerate(mats):
            if not m:
                continue
            nm = m.get_name()
            if "Leaves" in nm:
                mats[i] = leaf_mat
            elif "HiddenSnowMask" in nm:
                mats[i] = hide_mat
        return mats
    return summer_materials(mesh)


def _configure_burn_detail_hism(comp: ue.HierarchicalInstancedStaticMeshComponent, bucket: str, rows: List[List[float]]) -> None:
    mesh_path = BURN_DETAIL_MESHES[bucket]
    mesh = ue.load_asset(mesh_path)
    require(mesh is not None, f"Missing detail mesh {mesh_path}")
    comp.set_mobility(ue.ComponentMobility.STATIC)
    comp.set_static_mesh(mesh)
    mats = _burn_detail_materials(bucket, mesh)
    if mats:
        props(comp, override_materials=mats)
    props(
        comp,
        component_tags=[bucket],
        generate_overlap_events=False,
        affect_distance_field_lighting=False,
        shadow_cache_invalidation_behavior=ue.ShadowCacheInvalidationBehavior.STATIC,
    )

    cat = bucket.split("_")[0]
    if cat in ("Stump", "BurnStump"):
        comp.set_collision_profile_name("BlockAll")
        props(comp, cast_shadow=True, receives_decals=True, visible_in_ray_tracing=False)
        comp.set_cull_distances(18000, 24000)
    elif cat in ("FallenLog", "BurnLogChar", "BurnLogBleached"):
        comp.set_collision_profile_name("BlockAll")
        props(comp, cast_shadow=True, receives_decals=True, visible_in_ray_tracing=False)
        comp.set_cull_distances(17000, 22000)
    elif cat in ("Branch", "BurnBranch"):
        comp.set_collision_profile_name("NoCollision")
        comp.set_collision_enabled(ue.CollisionEnabled.NO_COLLISION)
        props(comp, cast_shadow=False, receives_decals=False, visible_in_ray_tracing=False)
        comp.set_cull_distances(5200, 7400)
    elif cat == "MossMound":
        comp.set_collision_profile_name("NoCollision")
        comp.set_collision_enabled(ue.CollisionEnabled.NO_COLLISION)
        props(comp, cast_shadow=False, receives_decals=True, visible_in_ray_tracing=False)
        comp.set_cull_distances(4000, 5800)
    elif cat == "Fern":
        comp.set_collision_profile_name("NoCollision")
        comp.set_collision_enabled(ue.CollisionEnabled.NO_COLLISION)
        props(comp, cast_shadow=False, receives_decals=False, visible_in_ray_tracing=False,
              world_position_offset_disable_distance=2600)
        comp.set_cull_distances(5000, 7200)
    elif cat == "LushBush":
        comp.set_collision_profile_name("NoCollision")
        comp.set_collision_enabled(ue.CollisionEnabled.NO_COLLISION)
        props(comp, cast_shadow=False, receives_decals=False, visible_in_ray_tracing=False,
              world_position_offset_disable_distance=4200)
        comp.set_cull_distances(11500, 15200)
    else:
        raise RuntimeError(f"Unknown burn detail bucket: {bucket}")

    transforms = [
        ue.Transform(
            location=ue.Vector(r[0], r[1], r[2]),
            rotation=ue.Rotator(pitch=r[4], yaw=r[3], roll=r[5]),
            scale=ue.Vector(r[6], r[7], r[8]),
        )
        for r in rows
    ]
    comp.add_instances(transforms, False, True, False)


def apply_materials_and_grass_maps_gen(world: ue.World):
    """Generator: create burnt meshes/materials, update M_BigHoleForest, rebuild & save all 256 grass maps."""
    manifest = load_manifest()
    burn_png = OUT / "T_BigHoleBurnMask.png"
    require(digest(burn_png) == manifest["burn_mask_hash"], "Stale T_BigHoleBurnMask.png")

    spires = ensure_burnt_spire_meshes()
    mats = build_all_burn_materials()
    gt_fireweed, gt_floor = build_burn_grass_types(mats)
    burn_tex = import_mask_texture(burn_png, FOLDER, "T_BigHoleBurnMask", no_mips=True)

    biomes_tex = ue.load_asset(BIOMES_TEX)
    riverbed_tex = ue.load_asset(RIVERBED_TEX)
    water_z_tex = ue.load_asset(WATER_Z_TEX)
    require(all((biomes_tex, riverbed_tex, water_z_tex)), "Missing baseline Big Hole atlas textures")
    update_forest_material_with_burn(biomes_tex, riverbed_tex, water_z_tex, burn_tex, gt_fireweed, gt_floor)

    # Load ALL 256 LandscapeStreamingProxy actors (and ONLY Landscape proxies -> low RAM!) to bake grass maps!
    descs = WP.get_actor_descs()
    ls_guids = [
        d.guid for d in descs
        if str(d.label) == "Landscape" or str(d.label).startswith("LandscapeStreamingProxy_")
    ]
    require(len(ls_guids) >= 256, f"Expected >=256 landscape actors, found {len(ls_guids)}")
    WP.load_actors(ls_guids)

    # Let render proxies & newly recompiled M_BigHoleForest settle before flushing & building grass maps
    for _ in range(8):
        yield
    ue.SystemLibrary.execute_console_command(world, "grass.FlushCache")
    built = -1
    for _ in range(6):
        for _ in range(10):
            yield
        built = TOOLS.check_grass_maps(world, True)
        if built >= 256:
            break
    require(built >= 256, f"Incomplete grass maps rebuild: {built}")

    actors_sub = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    ls_count = 0
    for a in actors_sub.get_all_level_actors():
        if isinstance(a, ue.LandscapeStreamingProxy):
            a.modify()
            ls_count += 1

    io = ue.EditorLoadingAndSavingUtils
    dirty = list(io.get_dirty_content_packages()) + list(io.get_dirty_map_packages())
    if dirty:
        require(io.save_packages(dirty, True), "Failed saving burn materials & Landscape grass maps")

    WP.unload_actors(ls_guids)
    ue.SystemLibrary.collect_garbage()
    ue.log(f"[BurnScar] Materials & GrassMaps saved: spires={list(spires.keys())} grass_proxies={built} dirty_saved={len(dirty)}")


def apply_burn_woodland_range(start_idx: int, end_idx: int, chunk_size: int = 16, skip_matching: bool = True) -> dict:
    """Replace ONLY the Woodland_* actors overlapping the burn scar for sorted keys[start_idx:end_idx]."""
    manifest = load_manifest()
    species = _load_all_species(manifest)
    all_keys = sorted(manifest["tiles"].keys())
    target_keys = all_keys[start_idx:end_idx]

    actors_sub = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    io = ue.EditorLoadingAndSavingUtils
    ext_prefix = MAP.replace("/Game/", "/Game/__ExternalActors__/") + "/"

    descs = WP.get_actor_descs()
    existing_by_key = {
        str(d.label)[len(PREFIX_WOOD):]: d
        for d in descs
        if str(d.label).startswith(PREFIX_WOOD)
    }

    updated = 0
    skipped = 0
    total_trees = 0

    for offset in range(0, len(target_keys), chunk_size):
        chunk = target_keys[offset : offset + chunk_size]
        load_guids = [existing_by_key[k].guid for k in chunk if k in existing_by_key]
        if load_guids:
            WP.load_actors(load_guids)

        loaded_map = {
            a.get_actor_label(): a
            for a in actors_sub.get_all_level_actors()
            if a.get_actor_label().startswith(PREFIX_WOOD)
        }

        for key in chunk:
            _, stamp = manifest["tiles"][key]
            bin_path = WOOD_OUT / f"{key}.bin"
            require(digest(bin_path) == stamp, f"Corrupt/stale {bin_path}")
            label = PREFIX_WOOD + key
            old_actor = loaded_map.get(label)

            if old_actor is not None and skip_matching:
                tags = list(map(str, old_actor.get_editor_property("tags")))
                if len(tags) >= 3 and tags[0] == "MontanaBurnV1" and tags[1] == stamp:
                    skipped += 1
                    total_trees += int(tags[2])
                    continue

            if old_actor is not None:
                actors_sub.destroy_actor(old_actor)

            ry, rx = map(int, key.split("_"))
            center = ue.Vector((rx - 15.5) * 100000.0, (ry - 15.5) * 100000.0, 100000.0)
            actor = actors_sub.spawn_actor_from_class(ue.Actor, center)
            actor.set_actor_label(label)
            if not actor.root_component:
                component(actor, ue.SceneComponent)
            actor.set_actor_location(center, False, True)
            actor.root_component.set_mobility(ue.ComponentMobility.STATIC)
            props(actor, runtime_grid="Forest", enable_auto_lod_generation=False)

            parts = [_configure_tree_hism(actor, nm, sm, mats, far) for nm, sm, mats, far in species]
            kept = TOOLS.bake_forest_cell(bin_path.as_posix(), parts)
            require(kept > 0 and kept == sum(c.get_instance_count() for c in parts), f"{key} bake failed ({kept})")
            props(actor, tags=["MontanaBurnV1", stamp, str(kept)])
            updated += 1
            total_trees += kept

        dirty_pkgs = [
            p for p in list(io.get_dirty_content_packages()) + list(io.get_dirty_map_packages())
            if p.get_name().startswith(ext_prefix)
        ]
        if dirty_pkgs:
            require(io.save_packages(dirty_pkgs, True), f"Save failed on burn woodland chunk {offset}")

        fresh_descs = {
            str(d.label): d.guid
            for d in WP.get_actor_descs()
            if str(d.label).startswith(PREFIX_WOOD)
        }
        unload_guids = [fresh_descs[PREFIX_WOOD + k] for k in chunk if (PREFIX_WOOD + k) in fresh_descs]
        if unload_guids:
            WP.unload_actors(unload_guids)
        ue.SystemLibrary.collect_garbage()

    return {
        "range": [start_idx, min(end_idx, len(all_keys))],
        "total_keys": len(all_keys),
        "updated": updated,
        "skipped": skipped,
        "trees_in_range": total_trees,
    }


def apply_burn_detail_range(start_idx: int, end_idx: int, chunk_size: int = 16) -> dict:
    """Replace ONLY the 2x2 km ForestDetail_* actors overlapping the burn scar."""
    manifest = load_manifest()
    details_path = OUT / "burn_details.json"
    require(digest(details_path) == manifest["details_hash"], "Stale burn_details.json")
    detail_tiles: Dict[str, dict] = json.loads(details_path.read_text())

    decal_mat = ue.load_asset(MOSS_DECAL_MAT)
    require(decal_mat is not None, f"Missing {MOSS_DECAL_MAT}")

    all_keys = sorted(detail_tiles.keys())
    target_keys = all_keys[start_idx:end_idx]

    actors_sub = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    io = ue.EditorLoadingAndSavingUtils
    ext_prefix = MAP.replace("/Game/", "/Game/__ExternalActors__/") + "/"

    descs = WP.get_actor_descs()
    existing_by_key = {
        str(d.label)[len(PREFIX_DETAIL):]: d
        for d in descs
        if str(d.label).startswith(PREFIX_DETAIL)
    }

    spawned = 0
    total_inst = 0
    total_dec = 0

    for offset in range(0, len(target_keys), chunk_size):
        chunk = target_keys[offset : offset + chunk_size]
        load_guids = [existing_by_key[k].guid for k in chunk if k in existing_by_key]
        if load_guids:
            WP.load_actors(load_guids)

        for a in list(actors_sub.get_all_level_actors()):
            lbl = a.get_actor_label()
            if lbl.startswith(PREFIX_DETAIL) and lbl[len(PREFIX_DETAIL):] in chunk:
                actors_sub.destroy_actor(a)

        for key in chunk:
            td = detail_tiles[key]
            tj, ti = map(int, key.split("_"))
            center = ue.Vector((ti - 7.5) * 200000.0, (tj - 7.5) * 200000.0, 95000.0)
            actor = actors_sub.spawn_actor_from_class(ue.Actor, center)
            actor.set_actor_label(PREFIX_DETAIL + key)
            if not actor.root_component:
                component(actor, ue.SceneComponent)
            actor.set_actor_location(center, False, True)
            actor.root_component.set_mobility(ue.ComponentMobility.STATIC)
            props(actor, runtime_grid="Forest", enable_auto_lod_generation=False)

            for bucket, rows in sorted(td["instances"].items()):
                if not rows:
                    continue
                comp = component(actor, HISM)
                _configure_burn_detail_hism(comp, bucket, rows)
                total_inst += len(rows)

            for drow in td["decals"]:
                dc = component(actor, ue.DecalComponent)
                dc.set_decal_material(decal_mat)
                dc.set_editor_property("decal_size", ue.Vector(drow[6], drow[7], drow[8]))
                dc.set_editor_property("fade_screen_size", 0.014)
                dc.set_world_location_and_rotation(
                    ue.Vector(drow[0], drow[1], drow[2]),
                    ue.Rotator(pitch=drow[3], yaw=drow[4], roll=drow[5]),
                    False,
                    True,
                )
                total_dec += 1

            props(actor, tags=["MontanaBurnDetailV1", str(len(td["decals"]))])
            spawned += 1

        dirty_pkgs = [
            p for p in list(io.get_dirty_content_packages()) + list(io.get_dirty_map_packages())
            if p.get_name().startswith(ext_prefix)
        ]
        if dirty_pkgs:
            require(io.save_packages(dirty_pkgs, True), f"Save failed on burn detail chunk {offset}")

        fresh_descs = {
            str(d.label): d.guid
            for d in WP.get_actor_descs()
            if str(d.label).startswith(PREFIX_DETAIL)
        }
        unload_guids = [fresh_descs[PREFIX_DETAIL + k] for k in chunk if (PREFIX_DETAIL + k) in fresh_descs]
        if unload_guids:
            WP.unload_actors(unload_guids)
        ue.SystemLibrary.collect_garbage()

    return {
        "range": [start_idx, min(end_idx, len(all_keys))],
        "total_keys": len(all_keys),
        "spawned": spawned,
        "instances": total_inst,
        "decals": total_dec,
    }


def verify_all(world: ue.World) -> dict:
    """Verify burnt-forest assets, saved Landscape grass maps, burnt Woodland/Detail cells & untouched landmarks."""
    manifest = load_manifest()
    detail_tiles = json.loads((OUT / "burn_details.json").read_text())

    for asset_path in (
        BURN_MASK_TEX,
        FOREST_MAT,
        FOLDER + "/LG_BigHoleBurnFireweed",
        FOLDER + "/LG_BigHoleBurnFloor",
        TREES_FOLDER + "/SM_Montana_BurntSpire_A",
        TREES_FOLDER + "/SM_Montana_BurntSpire_B",
        BURN_FOLDER + "/M_Montana_BurntBark_VT",
        BURN_FOLDER + "/M_Montana_BurntBark",
        BURN_FOLDER + "/M_Montana_Fireweed",
        BURN_FOLDER + "/MI_Montana_Fireweed_Bright",
        BURN_FOLDER + "/MI_Montana_Fireweed_Deep",
        BURN_FOLDER + "/MI_Montana_BurntSnag_PeelingChar",
        BURN_FOLDER + "/MI_Montana_BurntSnag_HeavyChar",
        BURN_FOLDER + "/MI_Montana_BurntSnag_SilverChar",
        BURN_FOLDER + "/MI_Montana_BurntSpire_HeavyChar",
        BURN_FOLDER + "/MI_Montana_BurntSpire_SilverChar",
        BURN_FOLDER + "/MI_Montana_BurntLog_Char",
        BURN_FOLDER + "/MI_Montana_BurntLog_Bleached",
        BURN_FOLDER + "/MI_Montana_BurntStump_Char",
    ):
        require(ASSETS.does_asset_exist(asset_path), f"Missing burn asset {asset_path}")

    descs = {str(d.label): d for d in WP.get_actor_descs()}
    for landmark in ("BigHole_Spring", "BigHole_Falls", "Outcrop_Spring", "BigHole_Current"):
        require(landmark in descs, f"Missing preserved landmark {landmark}")

    # Verify saved grass maps on LandscapeStreamingProxies
    ls_guids = [d.guid for lbl, d in descs.items() if lbl.startswith("LandscapeStreamingProxy_")]
    WP.load_actors(ls_guids)
    grass_ok = TOOLS.check_grass_maps(world, False)
    require(grass_ok >= 256, f"Saved grass maps incomplete after reload: {grass_ok}")
    WP.unload_actors(ls_guids)

    # Verify sampled burnt Woodland_* cells (core + edge) AND verify an untouched east-valley cell stayed MontanaForestV2!
    burn_wood_keys = sorted(manifest["tiles"].keys())
    step_w = max(1, len(burn_wood_keys) // 10)
    pick_wood = [PREFIX_WOOD + k for k in burn_wood_keys[::step_w][:10]]
    untouched = "Woodland_16_19"
    require(untouched in descs and untouched[len(PREFIX_WOOD):] not in manifest["tiles"], "Expected untouched east tile")

    WP.load_actors([descs[lbl].guid for lbl in pick_wood + [untouched]])
    actors_sub = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    by_lbl = {a.get_actor_label(): a for a in actors_sub.get_all_level_actors()}

    # Confirm untouched east-valley cell was NOT overwritten
    un_tags = list(map(str, by_lbl[untouched].get_editor_property("tags")))
    require(un_tags and un_tags[0] == "MontanaForestV2", f"Untouched tile modified: {un_tags}")

    sampled_trees = 0
    sampled_burnt = 0
    for lbl in pick_wood:
        a = by_lbl[lbl]
        key = lbl[len(PREFIX_WOOD):]
        tags = list(map(str, a.get_editor_property("tags")))
        require(tags[:2] == ["MontanaBurnV1", manifest["tiles"][key][1]], f"Stale burn tag on {lbl}")
        parts = a.get_components_by_class(HISM)
        require(len(parts) == len(manifest["species"]), f"Species count mismatch on {lbl}: {len(parts)}")
        tot = 0
        for c in parts:
            sm = c.get_editor_property("static_mesh")
            require(sm is not None and sm.get_name().startswith("SM_Montana_"), f"Unexpected mesh {sm} on {lbl}")
            require(c.get_collision_enabled() != ue.CollisionEnabled.NO_COLLISION, f"Missing trunk collision on {lbl}")
            cnt = c.get_instance_count()
            tot += cnt
            tag0 = str(c.get_editor_property("component_tags")[0])
            if tag0.startswith("Burnt"):
                sampled_burnt += cnt
        require(tot == int(tags[2]) and tot > 0, f"Tree count mismatch on {lbl}")
        sampled_trees += tot
    WP.unload_actors([descs[lbl].guid for lbl in pick_wood + [untouched]])
    require(sampled_burnt > 0, "Zero burnt snag instances found in sampled tiles!")

    # Verify sampled burnt ForestDetail_* cells
    det_keys = sorted(detail_tiles.keys())
    step_d = max(1, len(det_keys) // 6)
    pick_det = [PREFIX_DETAIL + k for k in det_keys[::step_d][:6]]
    WP.load_actors([descs[lbl].guid for lbl in pick_det])
    by_lbl = {a.get_actor_label(): a for a in actors_sub.get_all_level_actors()}
    sampled_details = 0
    for lbl in pick_det:
        a = by_lbl[lbl]
        key = lbl[len(PREFIX_DETAIL):]
        td = detail_tiles[key]
        exp_inst = {bk: len(rows) for bk, rows in td["instances"].items() if rows}
        act_inst = {}
        for c in a.get_components_by_class(HISM):
            bk = str(c.get_editor_property("component_tags")[0])
            act_inst[bk] = c.get_instance_count()
            cat = bk.split("_")[0]
            if cat in ("Stump", "BurnStump", "FallenLog", "BurnLogChar", "BurnLogBleached"):
                require(c.get_collision_enabled() != ue.CollisionEnabled.NO_COLLISION, f"{lbl}/{bk} missing collision")
            else:
                require(c.get_collision_enabled() == ue.CollisionEnabled.NO_COLLISION, f"{lbl}/{bk} must be NoCollision")
        require(act_inst == exp_inst, f"Burn detail mismatch on {lbl}")
        sampled_details += sum(act_inst.values())
    WP.unload_actors([descs[lbl].guid for lbl in pick_det])
    ue.SystemLibrary.collect_garbage()

    summary = dict(
        playable_interior_km2=manifest["playable_interior_km2"],
        burn_ge50_km2=manifest["burn_ge50_km2"],
        burn_ge50_frac=manifest["burn_ge50_frac"],
        grass_proxies_verified=grass_ok,
        woodland_burn_tiles=len(burn_wood_keys),
        detail_burn_tiles=len(det_keys),
        sampled_trees=sampled_trees,
        sampled_burnt_snags=sampled_burnt,
        sampled_details=sampled_details,
        untouched_east_cell=untouched,
    )
    ue.log(f"[BurnScar] VERIFY SUCCESS {json.dumps(summary)}")
    return summary


def run():
    world = ue.get_editor_subsystem(ue.UnrealEditorSubsystem).get_editor_world()
    require(world is not None and world.get_path_name().split(".")[0] == MAP, "Open L_BigHole_32km outside PIE")

    if os.getenv("HUNT_BURN_SCAR_VERIFY") == "1":
        verify_all(world)
        return

    if os.getenv("HUNT_BURN_SCAR_MATERIALS_ONLY") == "1":
        yield from apply_materials_and_grass_maps_gen(world)
        ue.log("[BurnScar] APPLY SUCCESS")
        return

    cmd = ue.SystemLibrary.get_command_line()
    m = re.search(r"-BurnScarBatch=(\d+)", cmd)
    batch = int(m[1]) if m else 1
    manifest = load_manifest()
    n_wood = len(manifest["tiles"])
    n_det = manifest["detail_tile_count"]

    # Batch 1: Materials + Meshes + BurnMask + M_BigHoleForest + 256 Grass Maps
    # Batch 2..: Burn Woodland tiles (120/batch -> 2 batches) + Burn ForestDetail tiles (all ~65 in final batch)
    wood_per_batch = 120
    wood_batches = (n_wood + wood_per_batch - 1) // wood_per_batch

    if batch == 1:
        yield from apply_materials_and_grass_maps_gen(world)
        ue.log("[BurnScar] MORE")
    elif batch <= 1 + wood_batches:
        w_idx = batch - 1
        s0 = (w_idx - 1) * wood_per_batch
        s1 = min(n_wood, w_idx * wood_per_batch)
        res = apply_burn_woodland_range(s0, s1, chunk_size=16, skip_matching=True)
        ue.log(f"[BurnScar] Woodland batch {w_idx}/{wood_batches}: {json.dumps(res)}")
        ue.log("[BurnScar] MORE")
    else:
        d_idx = batch - 1 - wood_batches
        det_per_batch = 80
        det_batches = (n_det + det_per_batch - 1) // det_per_batch
        s0 = (d_idx - 1) * det_per_batch
        s1 = min(n_det, d_idx * det_per_batch)
        res = apply_burn_detail_range(s0, s1, chunk_size=16)
        ue.log(f"[BurnScar] Detail batch {d_idx}/{det_batches}: {json.dumps(res)}")
        if d_idx < det_batches:
            ue.log("[BurnScar] MORE")

    ue.log("[BurnScar] APPLY SUCCESS")


def execute():
    job = run()

    def tick(_dt):
        try:
            next(job)
            return
        except StopIteration:
            pass
        except Exception:
            import traceback
            ue.log_error(traceback.format_exc())
        ue.unregister_slate_post_tick_callback(handle)
        ue.EditorPythonScripting.set_keep_python_script_alive(False)

    ue.EditorPythonScripting.set_keep_python_script_alive(True)
    handle = ue.register_slate_post_tick_callback(tick)


if __name__ == "__main__":
    execute()
