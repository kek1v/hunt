"""Idempotent Unreal Engine 5.9 importer for Big Hole natural rivers and banks (V2).

Applies:
1. 16-bit smooth water-surface elevation atlas (`T_BigHoleWaterZ`, `TC_SINGLE_FLOAT`)
   and 4096x4096 atlases (`T_BigHoleRiverbed`, `T_BigHoleWaterAux`, updated `T_BigHoleBiomes`).
2. In-place rebuild of `M_BigHoleForest`: pixel-exact `PosWS.z - WaterZ` shoreline (zero oval
   staircase blobs!), rich dark organic river silt, gravel, cobbles, and non-periodic anti-tiling.
3. In-place rebuild of `M_BigHoleRiver`: calibrated for deepened channels (0.2-4.3 m),
   3-octave anti-tiling flow normals, silty turbidity, and delicate crest/wake/confluence foam.
   Does NOT alter `M_BigHoleSpring` or `BigHole_Falls`.
4. Synchronized Landscape `Valley_Ridges` heights, `BigHole_Current` RiverGrid, and modified `SM_BigHole_*` tiles.
5. World Partition `RiverDetail_<row>_<col>` HISM actors (`runtime_grid="Forest"`, 21 Nanite rock/cobble meshes x 4 tones).
"""
from __future__ import annotations

import json
import os
import struct
import sys
from pathlib import Path
from typing import Dict, List

import unreal as ue

HERE = Path(__file__).resolve().parent
if str(HERE) not in sys.path:
    sys.path.insert(0, str(HERE))

from forest_material import ASSETS, FOLDER, LIB, grass_type, props, summer_materials
from import_highlands import HISM, LAYER, MAP, ROOT, component, digest, require
from import_water import FIELD, FOLDER as WATER_FOLDER

OUT = ROOT / "Rivers"
FOREST_MAT = FOLDER + "/M_BigHoleForest"
RIVER_MAT = WATER_FOLDER + "/M_BigHoleRiver"
BIOMES_TEX = FOLDER + "/T_BigHoleBiomes"
RIVERBED_TEX = FOLDER + "/T_BigHoleRiverbed"
WATER_Z_TEX = FOLDER + "/T_BigHoleWaterZ"
WATER_AUX_TEX = WATER_FOLDER + "/T_BigHoleWaterAux"

# 21 distinct Nanite stone/cobble/boulder meshes + wood + riparian plants verified in UE 5.9 Content
MESH_PATHS: Dict[str, str] = {
    "Cobble_01": "/Game/RP_Vol_01/Mesh/SM_RP_Vol_01_01",
    "Cobble_05": "/Game/RP_Vol_01/Mesh/SM_RP_Vol_01_05",
    "Cobble_06": "/Game/RP_Vol_01/Mesh/SM_RP_Vol_01_06",
    "Cobble_07": "/Game/RP_Vol_01/Mesh/SM_RP_Vol_01_07",
    "Cobble_08": "/Game/RP_Vol_01/Mesh/SM_RP_Vol_01_08",
    "Cobble_10": "/Game/RP_Vol_01/Mesh/SM_RP_Vol_01_10",
    "Cobble_12": "/Game/RP_Vol_01/Mesh/SM_RP_Vol_01_12",
    "Stone_A": "/Game/MWLandscapeAutoMaterial/Meshes/Cover/SM_MWAM_StoneA",
    "Stone_B": "/Game/MWLandscapeAutoMaterial/Meshes/Cover/SM_MWAM_StoneB",
    "Stone_C": "/Game/MWLandscapeAutoMaterial/Meshes/Cover/SM_MWAM_StoneC",
    "Stone_D": "/Game/MWLandscapeAutoMaterial/Meshes/Cover/SM_MWAM_StoneD",
    "Rock_A": "/Game/Frostscape/Meshes/SM_Rock_A",
    "Rock_B": "/Game/Frostscape/Meshes/SM_Rock_B",
    "Rock_D": "/Game/Frostscape/Meshes/SM_Rock_D",
    "Rock_E": "/Game/Frostscape/Meshes/SM_Rock_E",
    "Simple_03": "/Game/SimpleRocks/3D_Assets/Meshes/Rocks/SM_SimpleRock_03A",
    "Simple_05": "/Game/SimpleRocks/3D_Assets/Meshes/Rocks/SM_SimpleRock_05A",
    "Simple_08": "/Game/SimpleRocks/3D_Assets/Meshes/Rocks/SM_SimpleRock_08A",
    "Simple_10": "/Game/SimpleRocks/3D_Assets/Meshes/Rocks/SM_SimpleRock_10A",
    "Simple_16": "/Game/SimpleRocks/3D_Assets/Meshes/Rocks/SM_SimpleRock_16A",
    "Simple_18": "/Game/SimpleRocks/3D_Assets/Meshes/Rocks/SM_SimpleRock_18A",
    "Branch_A": "/Game/Frostscape/Meshes/SM_Branch_A",
    "Branch_B": "/Game/Frostscape/Meshes/SM_Branch_B",
    "Branch_C": "/Game/Frostscape/Meshes/SM_Branch_C",
    "Branch_D": "/Game/Frostscape/Meshes/SM_Branch_D",
    "Branch_E": "/Game/Frostscape/Meshes/SM_Branch_E",
    "Trunk_01": "/Game/BlackCherryBrokenTrunks01/0_RAW/Static_Meshes/SM_BlackCherryBrokenTrunk01_RAW",
    "Trunk_02": "/Game/BlackCherryBrokenTrunks01/0_RAW/Static_Meshes/SM_BlackCherryBrokenTrunk02_RAW",
    "Stump_2": "/Game/Stump_Scanned/Meshes/Stump_2_mesh",
    "Stump_3": "/Game/Stump_Scanned/Meshes/Stump_3_mesh",
    "Stump_6": "/Game/Stump_Scanned/Meshes/Stump_6_mesh",
    "Sedge_04": "/Game/PN_GrassLibrary/Meshes/grassMesh/lowGrass_04_03_SM",
    "Sedge_07": "/Game/PN_GrassLibrary/Meshes/grassMesh/lowGrass_07_02_SM",
    "Sedge_09": "/Game/PN_GrassLibrary/Meshes/grassMesh/lowGrass_09_02_SM",
    "Fern_A": "/Game/Frostscape/Meshes/SM_Fern_A",
    "Fern_B": "/Game/Frostscape/Meshes/SM_Fern_B",
    "Fern_C": "/Game/Frostscape/Meshes/SM_Fern_C",
    "Bush_A": "/Game/Frostscape/Meshes/SM_Bush_A",
    "Bush_D": "/Game/Frostscape/Meshes/SM_Bush_D",
}

MAT_COBBLE = {
    "Wet": "/Game/Environment/Materials/RiverRocks/MI_RiverCobble_WetCharcoal",
    "Slate": "/Game/Environment/Materials/RiverRocks/MI_RiverCobble_SlateMid",
    "Light": "/Game/Environment/Materials/RiverRocks/MI_RiverCobble_GraniteLight",
    "Warm": "/Game/Environment/Materials/RiverRocks/MI_RiverCobble_SlateMid",
}

MAT_FROST = {
    "Wet": "/Game/Environment/Materials/RiverRocks/MI_RiverFrost_WetCharcoal",
    "Slate": "/Game/Environment/Materials/RiverRocks/MI_RiverFrost_SlateMid",
    "Light": "/Game/Environment/Materials/RiverRocks/MI_RiverFrost_GraniteLight",
    "Warm": "/Game/Environment/Materials/RiverRocks/MI_RiverFrost_WeatheredWarm",
}

MAT_SIMPLE = {
    "Wet": "/Game/Environment/Materials/RiverRocks/MI_RiverSimple_WetCharcoal",
    "Slate": "/Game/Environment/Materials/RiverRocks/MI_RiverSimple_SlateMid",
    "Light": "/Game/Environment/Materials/RiverRocks/MI_RiverSimple_GraniteLight",
    "Warm": "/Game/Environment/Materials/RiverRocks/MI_RiverSimple_WeatheredWarm",
}


def import_mask_texture(
    png_path: Path,
    dest_folder: str,
    asset_name: str,
    no_mips: bool = True,
    single_float: bool = False,
) -> ue.Texture2D:
    """Import or replace a linear 4096x4096 mask/float texture safely."""
    require(png_path.exists(), f"Missing PNG {png_path}")
    task = props(
        ue.AssetImportTask(),
        filename=png_path.as_posix(),
        destination_path=dest_folder,
        destination_name=asset_name,
        automated=True,
        replace_existing=True,
        save=False,
    )
    ue.AssetToolsHelpers.get_asset_tools().import_asset_tasks([task])
    full_path = f"{dest_folder}/{asset_name}"
    tex = ue.load_asset(full_path)
    require(tex is not None, f"Failed importing {full_path}")
    comp = (
        ue.TextureCompressionSettings.TC_SINGLE_FLOAT
        if single_float
        else ue.TextureCompressionSettings.TC_MASKS
    )
    props(
        tex,
        srgb=False,
        never_stream=True,
        compression_settings=comp,
        mip_gen_settings=(
            ue.TextureMipGenSettings.TMGS_NO_MIPMAPS
            if no_mips
            else ue.TextureMipGenSettings.TMGS_FROM_TEXTURE_GROUP
        ),
    )
    require(ASSETS.save_loaded_asset(tex), f"Failed saving {full_path}")
    return tex


def update_forest_material(
    biomes_tex: ue.Texture2D,
    riverbed_tex: ue.Texture2D,
    water_z_tex: ue.Texture2D,
) -> ue.Material:
    """Rebuild M_BigHoleForest IN-PLACE using pixel-exact `PosWS.z - WaterZ` shoreline.

    Zero 7.87 m staircase ovals, rich dark organic river silt, crisp river gravel/cobbles,
    and non-periodic prime-ratio texture domain warping.
    """
    m = ue.load_asset(FOREST_MAT)
    require(m is not None, f"Missing {FOREST_MAT}")
    cfg = json.loads((HERE / "forest.json").read_text())
    grass_inputs = [
        props(ue.GrassInput(), name=name, grass_type=grass_type(name, cfg[name.lower()]))
        for name in ("Meadow", "Understory", "ForestFloor", "Wildflowers")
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

    pos = node(ue.MaterialExpressionWorldPosition, -2100, -900)
    camera = node(ue.MaterialExpressionCameraPositionWS, -2100, -700)

    # Reuse river sediment samples on dry ground.
    biomes = tex_obj_loaded(biomes_tex, -2100, -1650, ST.SAMPLERTYPE_MASKS)
    riverbed = tex_obj_loaded(riverbed_tex, -2100, -1400, ST.SAMPLERTYPE_MASKS)
    water_z = tex_obj_loaded(water_z_tex, -2100, -1150, ST.SAMPLERTYPE_LINEAR_GRAYSCALE)
    meadow = tex_obj("/Game/Frostscape/Textures/T_GroundGrass_Basecolor", -2100, -450, ST.SAMPLERTYPE_COLOR)
    earth = tex_obj("/Game/Frostscape/Textures/T_Ground_Basecolor", -2100, -250, ST.SAMPLERTYPE_COLOR)
    stone = tex_obj("/Game/Environment/Textures/T_HuntRockGround_D", -2100, -50, ST.SAMPLERTYPE_COLOR)
    detail_n = tex_obj("/Game/Frostscape/Textures/T_GroundGrass_Normal", -2100, 150, ST.SAMPLERTYPE_NORMAL)
    gravel_col = tex_obj("/Game/GravelGround1_01/Texture/GravelGround1_01/T_GravelGround1_01_BaseColor", -2100, 350, ST.SAMPLERTYPE_COLOR)
    gravel_nrm = tex_obj("/Game/GravelGround1_01/Texture/GravelGround1_01/T_GravelGround1_01_Normal", -2100, 550, ST.SAMPLERTYPE_NORMAL)
    sand_col = tex_obj("/Game/MWLandscapeAutoMaterial/Textures/Ground/TEX_MWAM_SandA_col", -2100, 750, ST.SAMPLERTYPE_COLOR)
    cobble_col = tex_obj("/Game/MWLandscapeAutoMaterial/Textures/Ground/TEX_MWAM_Stones_col", -2100, 950, ST.SAMPLERTYPE_COLOR)
    cobble_nrm = tex_obj("/Game/MWLandscapeAutoMaterial/Textures/Ground/TEX_MWAM_Stones_nrm", -2100, 1150, ST.SAMPLERTYPE_NORMAL)
    moss = tex_obj("/Game/RockSample/Textures/T_Moss_C", -2100, 1350, ST.SAMPLERTYPE_COLOR)
    earth_n = tex_obj("/Game/Frostscape/Textures/T_Ground_Normal", -2100, 1550, ST.SAMPLERTYPE_NORMAL)

    # Habitat mask -> LandscapeGrassOutput
    hab = custom(
        "Habitat",
        "return Texture2DSampleLevel(Biomes,BiomesSampler,(PosWS.xy*(4064./3200000.)+2032.5)/4096.,0).rgb;",
        dict(PosWS=pos, Biomes=biomes),
        -1500, -1550, CT.CMOT_FLOAT3,
    )
    # Riverbed atlas: R=CorridorGate, G=WidePointBar, B=Coarseness(0=silt,1=cobble), A=BankErosion
    rb = custom(
        "RiverbedAtlas",
        "return Texture2DSampleLevel(Riverbed,RiverbedSampler,(PosWS.xy*(4064./3200000.)+2032.5)/4096.,0);",
        dict(PosWS=pos, Riverbed=riverbed),
        -1500, -1250, CT.CMOT_FLOAT4,
    )

    # Pixel-exact height above smooth water plane (in metres, negative = submerged, zero = exact shoreline!)
    haw_node = custom(
        "PixelHeightAboveWater",
        """
float2 uv = (PosWS.xy * (4064.0 / 3200000.0) + 2032.5) / 4096.0;
float wz = 780.0 + Texture2DSampleLevel(WaterZ, WaterZSampler, uv, 0).r * 1280.0;
return PosWS.z * 0.01 - wz;
""",
        dict(PosWS=pos, WaterZ=water_z),
        -1500, -980, CT.CMOT_FLOAT1,
    )

    # Bake weights on Landscape vertices. Blue survives the river pass even
    # where meadow and shrubs are cleared, so gate new cover by water height.
    cover = custom("Ground cover", """
float2 q = PosWS.xy * 0.01;
float bank = smoothstep(0.08, 0.45, RB.r) * (1.0 - smoothstep(0.09, 0.53 + RB.g, HAW));
float stand = Habitat.b * (1.0 - bank);
float meadow = saturate(Habitat.r * 1.26 + stand * 0.64);
float patch = sin(dot(q,float2(.143,.091)) + 1.3 * sin(q.y*.053))
            + sin(dot(q,float2(-.059,.165)) + sin(q.x*.097));
float bloom = smoothstep(-.35, .92, patch) * Habitat.r * (1.0 - stand);
return float4(meadow, Habitat.g, stand, bloom);
""", dict(PosWS=pos, Habitat=hab, RB=rb, HAW=haw_node), -1180, -1840, CT.CMOT_FLOAT4)
    grass_out = node(ue.MaterialExpressionLandscapeGrassOutput, -450, -1750, grass_types=grass_inputs)
    pins = LIB.get_material_expression_input_names(grass_out)
    require(len(pins) == len(grass_inputs), f"Unexpected grass pins {pins}")
    for i, pin in enumerate(pins):
        ch = node(ue.MaterialExpressionComponentMask, -835, -1960 + i * 135,
                  r=i == 0, g=i == 1, b=i == 2, a=i == 3)
        connect(cover, ch, "")
        connect(ch, grass_out, str(pin))

    # Shared colour/normal weights. Domain-warped dual prime-ratio samples eliminate
    # any 23.7 m pale grid blotches across open green valley meadows!
    slope = node(ue.MaterialExpressionVertexNormalWS, -2100, -1900)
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

// --- Pixel-exact riverbed & shoreline (ZERO 7.87m oval staircase blobs!) ---
float gate = smoothstep(0.08, 0.45, RB.r);
float pointBar = RB.g;
float coarse = RB.b;
float erosion = RB.a;

// Non-periodic multi-octave texture noise (prime-ratio scales + irrational rotations)
float2 rotA = float2(q.x * 0.8387 - q.y * 0.5446, q.x * 0.5446 + q.y * 0.8387);
float2 rotB = float2(q.x * 0.3746 + q.y * 0.9272, -q.x * 0.9272 + q.y * 0.3746);
float nSuper = Texture2DSample(Earth, EarthSampler, rotB / 163.0).g;
float nMacro = Texture2DSample(Earth, EarthSampler, rotA / 47.3).g;
float nMid   = Texture2DSample(Earth, EarthSampler, rotB / 13.1).r;
float nFine  = Texture2DSample(GravelCol, GravelColSampler, rotA / 3.7).g;
float orgNoise = (nMacro * 0.44 + nMid * 0.36 + nFine * 0.20) - 0.5;
float reachNoise = (nSuper * 0.56 + nMacro * 0.32 + nMid * 0.12) - 0.5;

// Domain-warped non-repeating coordinates for riverbed sediments
float2 rbWarp = q + (Texture2DSample(Earth, EarthSampler, rotB / 19.7).rg - 0.5) * 1.85;
float2 rbRot = float2(rbWarp.x * 0.8387 - rbWarp.y * 0.5446, rbWarp.x * 0.5446 + rbWarp.y * 0.8387);

// 1. Rich dark organic river silt & wet mud (olive-umber organic sediment, smooth pockets in shallows, eddies & deep pools!)
float3 siltBase = lerp(soil * float3(0.36, 0.36, 0.28), weathering * float3(0.28, 0.31, 0.23), 0.54);
float3 siltDetail = Texture2DSample(Earth, EarthSampler, rbWarp / 2.65).rgb * float3(0.40, 0.39, 0.31);
float3 siltStreak = Texture2DSample(SandCol, SandColSampler, rbRot / 6.9).rgb * float3(0.32, 0.33, 0.26);
float3 silt = lerp(lerp(siltBase, siltDetail, 0.52), siltStreak, 0.26) * (0.76 + 0.44 * nMid);

// 2. Cool pale Montana river sand (desaturated, never orange)
float3 sandRaw = lerp(Texture2DSample(SandCol, SandColSampler, rbWarp / 2.9).rgb,
                      Texture2DSample(SandCol, SandColSampler, rbRot / 11.3).rgb, 0.45);
float sandLum = dot(sandRaw, float3(0.30, 0.59, 0.11));
float3 sand = lerp(float3(sandLum, sandLum, sandLum), sandRaw, 0.22) * float3(0.74, 0.73, 0.68);

// 3. Washed 1-6 cm river gravel & pebbles
float3 gravelRaw = lerp(Texture2DSample(GravelCol, GravelColSampler, rbWarp / 1.15).rgb,
                        Texture2DSample(GravelCol, GravelColSampler, rbRot / 3.95).rgb, 0.34);
float gravelLum = dot(gravelRaw, float3(0.30, 0.59, 0.11));
float3 gravel = lerp(float3(gravelLum, gravelLum, gravelLum), gravelRaw, 0.62) * float3(0.84, 0.83, 0.80);

float3 moss = Texture2DSample(Moss,MossSampler,oblique/1.85).rgb;
float3 turf = lerp(grass * float3(.62,.84,.61), soil * float3(.80,.72,.58), Patches.r);
turf = lerp(turf, moss * float3(.76,.83,.58), Patches.b * .86);
float3 grit = lerp(gravel, sand, .16 + .38 * gate);
turf = lerp(turf, grit * .73, Patches.g);
// Bridge the fade of the 3D blades. Preserve the dry patches, cliffs and shore.
float distanceFade = smoothstep(12., 41., length(ViewPos.xyz - PosWS.xyz) * .01);
float turfCover = saturate(Habitat.r * 1.36 + Habitat.b * .62) * (1. - .56 * Patches.g);
float3 farGrass = grass * lerp(float3(.50,.84,.40),float3(.86,1.04,.57),cloud);
turf = lerp(turf, farGrass, .94 * distanceFade * turfCover);
float3 upland = lerp(turf, stone * .58, rock) * (.76 + .32 * cloud) * clamp(.80 + 1.5 * weathering.g, .87, 1.36);
upland *= lerp(float3(1,1,1), float3(.57,.65,.54), Habitat.b);

// 4. Washed 8-25 cm river cobbles
float3 cobble = lerp(Texture2DSample(CobbleCol, CobbleColSampler, rbWarp / 1.85).rgb,
                     Texture2DSample(CobbleCol, CobbleColSampler, rbRot / 5.7).rgb, 0.35) * float3(0.78, 0.78, 0.77);

// Hydrological sediment sorting: calm shallows, eddies & deep pools accumulate rich dark organic silt!
float siltPocket = smoothstep(-0.14, 0.28, -orgNoise + 0.18 * (0.5 - nMacro));
float depthSiltBias = smoothstep(0.35, 1.9, -HAW) * 0.34 + siltPocket * 0.22;
float localCoarse = saturate(coarse - depthSiltBias + orgNoise * 0.46);
float3 bedCol = lerp(silt, sand, smoothstep(0.22, 0.46, localCoarse));
bedCol = lerp(bedCol, gravel, smoothstep(0.36, 0.68, localCoarse));
bedCol = lerp(bedCol, cobble, smoothstep(0.62, 0.92, localCoarse));

// Cutbanks & rocky alpine creeks expose damp dark bank earth & local slope stone
float3 cutbank = lerp(soil * float3(0.50, 0.46, 0.40), stone * 0.74, smoothstep(0.14, 0.40, 1.0 - abs(Surf.z)));
bedCol = lerp(bedCol, cutbank, saturate(erosion * 0.82));

// --- Natural irregular Montana river bank transition (uses BOTH RB.r distance envelope & HAW!) ---
// On flat valley floodplains HAW stays +0.10..+0.20m even 30m inland, so RB.r (smooth distance-from-water)
// keeps banks tight, natural, and organically varied instead of painting 30m mud corridors!
float barPresence = saturate(pointBar * 1.15 + smoothstep(0.08, 0.46, reachNoise) * 0.36 - smoothstep(-0.38, -0.02, reachNoise) * 0.28);
float bankDistNoise = orgNoise * 0.22 + (nFine - 0.5) * 0.08;
// Smooth distance-from-water envelope: 1.0 in water/immediate rim, fading organically across 2-8m (or 10-16m on point bars)
float bankEnv = smoothstep(0.73 - 0.26 * barPresence + bankDistNoise, 0.90 - 0.14 * barPresence + bankDistNoise, RB.r);
float skirtEnv = smoothstep(0.54 - 0.20 * barPresence + bankDistNoise, 0.86 - 0.10 * barPresence + bankDistNoise, RB.r);

// Organic height contour jitter breaks up 7.87 m Landscape diagonal edges
float hawWarp = HAW + orgNoise * 0.42 + (nFine - 0.5) * 0.14;
float bedTopM = 0.04 + 0.55 * barPresence;
// Submerged water ALWAYS gets riverbed (HAW < -0.04); dry bank requires BOTH low HAW AND close bankEnv!
float subBed = gate * (1.0 - smoothstep(-0.18, 0.04, hawWarp));
float dryBed = bankEnv * (1.0 - smoothstep(bedTopM - 0.14, bedTopM + 0.24, hawWarp));
float bedBlend = saturate(max(subBed, dryBed));

// Soft, natural mossy-grass + fine river-gravel transition skirt into meadow (keeps floodplain & islands lush green!)
float skirtBlend = skirtEnv * (1.0 - smoothstep(bedTopM - 0.08, bedTopM + 0.48 + 0.28 * barPresence, hawWarp));
float3 bankLoam = lerp(
    lerp(upland * float3(0.84, 0.88, 0.74), gravel * float3(0.76, 0.75, 0.70), 0.42 + 0.26 * nMid),
    moss * float3(0.54, 0.68, 0.38),
    0.24 + 0.22 * saturate(0.5 - reachNoise)
);
float3 col = lerp(upland, bankLoam, skirtBlend * (0.58 + 0.26 * saturate(nMid + 0.20)));

// Crisp dry Montana river pebbles, gravel & cobbles on EVERY dry bank (dark organic silt strictly underwater HAW < 0!)
float dryCoarse = saturate(max(localCoarse, 0.48 + 0.32 * nMid + 0.24 * (nFine - 0.5)));
float3 dryBankCol = lerp(
    lerp(sand * float3(0.74, 0.73, 0.67), gravel * float3(0.82, 0.81, 0.77), smoothstep(0.16, 0.50, dryCoarse)),
    cobble * float3(0.76, 0.76, 0.74),
    smoothstep(0.54, 0.86, dryCoarse)
);
float subMask = 1.0 - smoothstep(-0.26, -0.01, HAW + orgNoise * 0.10);
float3 finalBed = lerp(dryBankCol, bedCol, saturate(subMask + erosion * 0.38));
col = lerp(col, finalBed, bedBlend);

// Gentle shoreline wetting strictly at & below the actual waterline (-0.18..+0.12 m)
float wetAmt = gate * (1.0 - smoothstep(-0.14, 0.12 + 0.05 * barPresence, HAW + orgNoise * 0.14));
float darkMul = lerp(0.62, 0.52, dryCoarse);
col *= lerp(1.0, darkMul, wetAmt * saturate(bedBlend * 0.95 + 0.20));
return col;
"""
    base_node = custom(
        "RiverbedBaseColor",
        base_code,
        dict(
            PosWS=pos, ViewPos=camera, Surf=slope, Habitat=hab, RB=rb, HAW=haw_node, Patches=patches, Moss=moss,
            Meadow=meadow, Earth=earth, Stone=stone,
            GravelCol=gravel_col, SandCol=sand_col, CobbleCol=cobble_col,
        ),
        -750, -350, CT.CMOT_FLOAT3,
    )
    require(LIB.connect_material_property(base_node, "", MP.MP_BASE_COLOR), "BaseColor pin")

    # Normal: smooth silt in quiet/deep zones, crisp pebbles & cobbles on bars/riffles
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
// Fine silt stays soft/smooth underwater; dry banks & bars carry crisp pebble/cobble micro-relief!
float2 nBed = lerp(nGravel * 0.22, nGravel * 0.96, smoothstep(0.24, 0.58, coarse));
nBed = lerp(nBed, nCobble * 1.00, smoothstep(0.56, 0.86, coarse));
float2 nLand = lerp(nUpland * .45, nEarth * .69, Patches.r);
nLand = lerp(nLand, nGravel * .83, Patches.g);
float2 nFinal = lerp(nLand, nBed * 0.82, bedBlend);
return normalize(float3(nFinal, 1.0));
"""
    nrm_node = custom(
        "RiverbedNormal",
        nrm_code,
        dict(PosWS=pos, RB=rb, HAW=haw_node, DetailN=detail_n, GravelNrm=gravel_nrm, CobbleNrm=cobble_nrm,
             Patches=patches, EarthN=earth_n, Earth=earth),
        -750, 320, CT.CMOT_FLOAT3,
    )
    require(LIB.connect_material_property(nrm_node, "", MP.MP_NORMAL), "Normal pin")

    # Roughness: tight pixel-exact wet rim ONLY on actual riverbed/silt/cobble (never glossy glare on flat grass!)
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
float dryRough = lerp(0.88, 0.82, bedBlend);
float wetRough = lerp(0.42, 0.24, RB.b);
return saturate(lerp(dryRough, wetRough, wetAmt));
"""
    rough_node = custom(
        "RiverbedRoughness",
        rough_code,
        dict(PosWS=pos, RB=rb, HAW=haw_node, Earth=earth),
        -750, 680, CT.CMOT_FLOAT1,
    )
    require(LIB.connect_material_property(rough_node, "", MP.MP_ROUGHNESS), "Roughness pin")

    spec_code = """
float gate = smoothstep(0.08, 0.45, RB.r);
float bedTopM = 0.07 + 0.82 * RB.g;
float bedBlend = gate * (1.0 - smoothstep(bedTopM - 0.12, bedTopM + 0.15, HAW));
float wetTopM = 0.08 + 0.07 * RB.g;
float wetAmt = gate * (1.0 - smoothstep(wetTopM - 0.09, wetTopM + 0.09, HAW)) * smoothstep(0.20, 0.78, bedBlend);
return lerp(0.18, lerp(0.24, 0.36, RB.b), wetAmt);
"""
    spec_node = custom("RiverbedSpecular", spec_code, dict(RB=rb, HAW=haw_node), -750, 880, CT.CMOT_FLOAT1)
    require(LIB.connect_material_property(spec_node, "", MP.MP_SPECULAR), "Specular pin")

    require(not LIB.recompile_material(m), "M_BigHoleForest compile failed")
    require(ASSETS.save_loaded_asset(m), "M_BigHoleForest save failed")
    return m


def update_river_material(water_aux_tex: ue.Texture2D) -> ue.Material:
    """Rebuild M_BigHoleRiver IN-PLACE for deepened channels (0.2-4.3 m), silty turbidity,
    silky anti-tiling flow ripples, and delicate selective foam. Preserves M_BigHoleSpring."""
    m = ue.load_asset(RIVER_MAT)
    require(m is not None, f"Missing {RIVER_MAT}")
    m.modify()
    LIB.delete_all_material_expressions(m)
    m.set_editor_property("shading_model", ue.MaterialShadingModel.MSM_SINGLE_LAYER_WATER)
    m.set_editor_property("tangent_space_normal", False)

    def node(cls, x, y, **kw):
        return props(LIB.create_material_expression(m, cls, x, y), **kw)

    def connect(src, dst, pin):
        require(LIB.connect_material_expressions(src, "", dst, pin), f"Invalid pin {pin}")

    def custom(label, code, sources, x, y, out_type):
        args = [props(ue.CustomInput(), input_name=k) for k in sources]
        expr = node(ue.MaterialExpressionCustom, x, y, description=label, inputs=args, code=code, output_type=out_type)
        for key, src in sources.items():
            connect(src, expr, key)
        return expr

    ST = ue.MaterialSamplerType
    CT = ue.CustomMaterialOutputType
    MP = ue.MaterialProperty

    pos = node(ue.MaterialExpressionWorldPosition, -1850, 120)
    cam = node(ue.MaterialExpressionCameraPositionWS, -1850, 300)
    clock = node(ue.MaterialExpressionTime, -1850, 460)
    flow_uv = node(ue.MaterialExpressionTextureCoordinate, -1850, 620, coordinate_index=1)

    waves_a = ue.load_asset("/Water/Textures/Normals/T_Water_TilingNormal_Waves_02")
    require(waves_a is not None, "Missing wave normal texture")

    ripples = node(ue.MaterialExpressionTextureObject, -1850, 800, texture=waves_a, sampler_type=ST.SAMPLERTYPE_NORMAL)
    aux_tex = node(ue.MaterialExpressionTextureObject, -1850, 1200, texture=water_aux_tex, sampler_type=ST.SAMPLERTYPE_MASKS)

    # WaterAux: R=NormDepth (depth/4.2m), G=RiffleEnergy, B=FoamAndWakes, A=SiltTurbidity
    aux = custom(
        "WaterAuxSample",
        "return Texture2DSampleLevel(AuxTex, AuxTexSampler, (RiverPos.xy * (4064.0 / 3200000.0) + 2032.5) / 4096.0, 0);",
        dict(RiverPos=pos, AuxTex=aux_tex),
        -1350, 1180, CT.CMOT_FLOAT4,
    )

    foam_code = """
float2 p = RiverPos.xy * 0.01;
float2 v = CurrentXY.xy;
float riffle = Aux.g;
float wake = Aux.b;
float camDist = length(RiverPos.xyz - CamPos.xyz) * 0.01;

// Spatially CONSTANT phase clock -> zero banding/stripes!
float t = RiverTime * 0.34;
float a = frac(t), b = frac(t + 0.5);
float w = abs(2.0 * a - 1.0);
w = w * w * (3.0 - 2.0 * w);

float2 f = v * 2.3;
float2 qa = p - f * (a - 0.5);
float2 qb = p - f * (b - 0.5);
float2x2 rot1 = float2x2(0.8387, 0.5446, -0.5446, 0.8387);

float2 g1 = lerp(Texture2DSample(Ripples, RipplesSampler, qa / 5.4).rg,
                 Texture2DSample(Ripples, RipplesSampler, qb / 5.4).rg, w) * 2.0 - 1.0;
float2 g2 = lerp(Texture2DSample(Ripples, RipplesSampler, mul(rot1, qa) / 1.95).rg,
                 Texture2DSample(Ripples, RipplesSampler, mul(rot1, qb) / 1.95).rg, w) * 2.0 - 1.0;
float2 g3 = lerp(Texture2DSample(Ripples, RipplesSampler, qa.yx / 0.78).rg,
                 Texture2DSample(Ripples, RipplesSampler, qb.yx / 0.78).rg, w) * 2.0 - 1.0;
float crest = saturate(length(g1) * 0.42 + length(g2) * 0.52 + length(g3) * 0.34);
float lace = smoothstep(0.28, 0.72, length(g3) * 1.15 + length(g2) * 0.55);

float riffleFoam = smoothstep(0.56, 0.96, riffle) * smoothstep(0.58, 0.88, crest) * lace * 0.40;
float wakeFoam = smoothstep(0.18, 0.72, wake) * smoothstep(0.34, 0.76, crest + wake * 0.32) * (0.45 + 0.55 * lace) * 0.70;
float distFade = 1.0 - smoothstep(260.0, 950.0, camDist) * 0.45;
return saturate(max(riffleFoam, wakeFoam) * distFade);
"""
    foam = custom(
        "SelectiveFoam",
        foam_code,
        dict(RiverPos=pos, CamPos=cam, RiverTime=clock, CurrentXY=flow_uv, Ripples=ripples, Aux=aux),
        -980, -340, CT.CMOT_FLOAT1,
    )

    normal_code = """
float2 p = RiverPos.xy * 0.01;
float2 v = CurrentXY.xy;
float spd = length(v);
float depthM = Aux.r * 4.2;
float riffle = Aux.g;
float wake = Aux.b;
float camDist = length(RiverPos.xyz - CamPos.xyz) * 0.01;

// Prime-ratio dual domain warp kills long-range tiling from aerial views
float2 warp = Texture2DSample(Ripples, RipplesSampler, p / 41.7).rg - 0.5;
float2 warp2 = Texture2DSample(Ripples, RipplesSampler, p.yx / 79.3).rg - 0.5;
p += warp * 1.45 + warp2 * 0.95;

float t = RiverTime * 0.36;
float a = frac(t), b = frac(t + 0.5);
float w = abs(2.0 * a - 1.0);
w = w * w * (3.0 - 2.0 * w);

float2 adv = v * 2.35 + float2(0.06, 0.04);
float2 qa = p - adv * (a - 0.5);
float2 qb = p - adv * (b - 0.5);

float2x2 rot1 = float2x2(0.8387, 0.5446, -0.5446, 0.8387);
float2x2 rot2 = float2x2(0.3746, -0.9272, 0.9272, 0.3746);

float2 swell = lerp(Texture2DSample(Ripples, RipplesSampler, qa / 16.3).rg,
                    Texture2DSample(Ripples, RipplesSampler, qb / 16.3).rg, w) * 2.0 - 1.0;
float2 mainWave = lerp(Texture2DSample(Ripples, RipplesSampler, mul(rot1, qa) / 5.3).rg,
                       Texture2DSample(Ripples, RipplesSampler, mul(rot1, qb) / 5.3).rg, w) * 2.0 - 1.0;
float nearFade = 1.0 - smoothstep(40.0, 165.0, camDist);
float2 fineWave = lerp(Texture2DSample(Ripples, RipplesSampler, mul(rot2, qa) / 1.78).rg,
                       Texture2DSample(Ripples, RipplesSampler, mul(rot2, qb) / 1.78).rg, w) * 2.0 - 1.0;

float shoreCalm = smoothstep(0.04, 0.36, depthM);
float flowEnergy = saturate(spd * 0.72);
float amp = (0.032 + 0.105 * flowEnergy + 0.155 * riffle + 0.125 * wake) * (0.62 + 0.38 * shoreCalm);
amp *= lerp(1.0, 0.60, smoothstep(200.0, 900.0, camDist));

float2 combined = swell * 0.44 + mul(mainWave, rot1) * 0.76 + mul(fineWave, rot2) * (0.56 * nearFade);
return normalize(float3(combined * amp, 1.0));
"""
    normal_node = custom(
        "RiverFlowNormal",
        normal_code,
        dict(RiverPos=pos, CamPos=cam, RiverTime=clock, CurrentXY=flow_uv, Ripples=ripples, Aux=aux),
        -980, 260, CT.CMOT_FLOAT3,
    )
    require(LIB.connect_material_property(normal_node, "", MP.MP_NORMAL), "Normal pin")

    # Calibrated SLW optics for 0.2-4.3 m deepened channels + silty turbidity in slow stretches!
    slw = node(ue.MaterialExpressionSingleLayerWaterMaterialOutput, -160, 880)
    pins = list(LIB.get_material_expression_input_names(slw))
    require(len(pins) == 4, f"Expected 4 SLW pins, got {pins}")

    scatter_node = custom(
        "SLW_Scattering",
        "return lerp(float3(0.00018, 0.00038, 0.00030), float3(0.00085, 0.00080, 0.00042), Aux.a);",
        dict(Aux=aux), -780, 740, CT.CMOT_FLOAT3,
    )
    absorb_node = custom(
        "SLW_Absorption",
        "return lerp(float3(0.0072, 0.0038, 0.0049), float3(0.0138, 0.0092, 0.0120), Aux.a);",
        dict(Aux=aux), -780, 920, CT.CMOT_FLOAT3,
    )
    phase_node = node(ue.MaterialExpressionConstant, -780, 1100, r=0.34)
    behind_node = node(ue.MaterialExpressionConstant3Vector, -780, 1240, constant=ue.LinearColor(0.96, 0.98, 0.97, 1.0))

    connect(scatter_node, slw, pins[0])
    connect(absorb_node, slw, pins[1])
    connect(phase_node, slw, pins[2])
    connect(behind_node, slw, pins[3])

    bc_node = custom(
        "WaterBaseColor",
        "return lerp(float3(0.010, 0.018, 0.015), float3(0.78, 0.80, 0.81), Foam);",
        dict(Foam=foam), -480, -480, CT.CMOT_FLOAT3,
    )
    rough_node = custom(
        "WaterRoughness",
        "float calm = lerp(0.028, 0.068, saturate(length(CurrentXY.xy) * 0.55 + Aux.g * 0.45)); return lerp(calm, 0.44, Foam);",
        dict(CurrentXY=flow_uv, Aux=aux, Foam=foam), -480, -240, CT.CMOT_FLOAT1,
    )
    spec_node = node(ue.MaterialExpressionConstant, -480, -80, r=0.27)
    opac_node = custom(
        "WaterOpacity",
        "return lerp(0.015, 0.82, Foam);",
        dict(Foam=foam), -480, 60, CT.CMOT_FLOAT1,
    )

    require(LIB.connect_material_property(bc_node, "", MP.MP_BASE_COLOR), "BaseColor")
    require(LIB.connect_material_property(rough_node, "", MP.MP_ROUGHNESS), "Roughness")
    require(LIB.connect_material_property(spec_node, "", MP.MP_SPECULAR), "Specular")
    require(LIB.connect_material_property(opac_node, "", MP.MP_OPACITY), "Opacity")

    require(not LIB.recompile_material(m), "M_BigHoleRiver compile failed")
    require(ASSETS.save_loaded_asset(m), "M_BigHoleRiver save failed")
    return m


def rebuild_water_tile_mesh(tile: dict, manifest: dict, mat: ue.Material) -> ue.StaticMesh:
    """Update an existing SM_BigHole_* StaticMesh in-place from its updated .bin tile."""
    name = "SM_" + tile["name"]
    path = f"{WATER_FOLDER}/{name}"
    data = (OUT / (tile["name"] + ".bin")).read_bytes()
    boundary = tile["vertices"] * 16
    ox, oy, _ = tile["origin"]
    step, n = manifest["step_cm"], manifest["n"]
    positions, coords, flow = [], [], []
    for key, z, depth, vx, vy in struct.iter_unpack("<Iffhh", data[:boundary]):
        j, i = divmod(key, n)
        positions.append(ue.Vector((i - n // 2) * step - ox, (j - n // 2) * step - oy, z))
        coords.append(ue.Vector2D(i / 128.0, j / 128.0))
        flow.append(ue.Vector2D(vx * 0.01, vy * 0.01))
    faces = [ue.IntVector(*f) for f in struct.iter_unpack("<iii", data[boundary:])]
    require(len(faces) == tile["faces"], f"Bad index buffer for {name}")

    buffers = ue.GeometryScriptSimpleMeshBuffers()
    for k, v in dict(vertices=positions, triangles=faces, uv0=coords, uv1=flow).items():
        buffers.set_editor_property(k, v)
    dm = ue.DynamicMesh()
    dm.append_buffers_to_mesh(buffers)
    require(dm.get_triangle_count() == len(faces), f"Non-manifold {name}")

    asset = ue.load_asset(path)
    require(asset is not None, f"Missing water mesh {path}")
    copy_opts = ue.GeometryScriptCopyMeshToAssetOptions()
    copy_opts.set_editor_property("replace_materials", False)
    copy_opts.set_editor_property("emit_transaction", False)
    copy_opts.set_editor_property("defer_mesh_post_edit_change", False)
    lod = ue.GeometryScriptMeshWriteLOD()
    _, outcome = ue.GeometryScript_AssetUtils.copy_mesh_to_static_mesh(dm, asset, copy_opts, lod)
    require(outcome == ue.GeometryScriptOutcomePins.SUCCESS, f"Copy mesh failed for {name}: {outcome}")
    asset.set_material(0, mat)
    require(ASSETS.save_loaded_asset(asset), f"Failed saving {path}")
    return asset


def _configure_detail_hism(comp: ue.HierarchicalInstancedStaticMeshComponent, bucket: str, rows: List[List[float]]) -> None:
    """Configure mesh, material override, collision, shadows, and cull distance for a detail bucket."""
    parts = bucket.split("_")
    category = parts[0]

    tone = None
    if category in ("Cobble", "Boulder", "BoulderSmall"):
        tone = parts[-1]
        mesh_key = "_".join(parts[1:-1])
    else:
        mesh_key = "_".join(parts[1:])

    mesh_path = MESH_PATHS[mesh_key]
    sm = ue.load_asset(mesh_path)
    require(sm is not None, f"Missing mesh {mesh_path} for bucket {bucket}")

    comp.modify()
    comp.clear_instances()
    comp.set_mobility(ue.ComponentMobility.STATIC)
    comp.set_static_mesh(sm)
    props(comp, component_tags=[bucket], generate_overlap_events=False)

    # Material overrides matched to mesh family
    if category == "Cobble" and mesh_key.startswith("Cobble_"):
        mat = ue.load_asset(MAT_COBBLE[tone])
        if mat:
            props(comp, override_materials=[mat])
    elif category in ("Boulder", "BoulderSmall"):
        mat_map = MAT_SIMPLE if mesh_key.startswith("Simple_") else MAT_FROST
        mat = ue.load_asset(mat_map[tone])
        if mat:
            props(comp, override_materials=[mat])
    elif category == "Shrub":
        overrides = summer_materials(sm)
        if overrides:
            props(comp, override_materials=overrides)

    # Collision, shadow & cull distance budgets
    if category == "Cobble":
        comp.set_collision_profile_name("NoCollision")
        comp.set_collision_enabled(ue.CollisionEnabled.NO_COLLISION)
        props(comp, cast_shadow=False, visible_in_ray_tracing=False)
        comp.set_cull_distances(6200, 8800)
    elif category == "BoulderSmall":
        comp.set_collision_profile_name("NoCollision")
        comp.set_collision_enabled(ue.CollisionEnabled.NO_COLLISION)
        props(comp, cast_shadow=True, visible_in_ray_tracing=False)
        comp.set_cull_distances(10500, 14500)
    elif category == "Boulder":
        comp.set_collision_profile_name("BlockAll")
        props(comp, cast_shadow=True)
        comp.set_cull_distances(17500, 24500)
    elif category == "Driftwood":
        comp.set_collision_profile_name("BlockAll")
        props(comp, cast_shadow=True)
        comp.set_cull_distances(9500, 13000)
    elif category == "Branch":
        comp.set_collision_profile_name("NoCollision")
        comp.set_collision_enabled(ue.CollisionEnabled.NO_COLLISION)
        props(comp, cast_shadow=False, visible_in_ray_tracing=False)
        comp.set_cull_distances(4000, 5800)
    elif category == "RootStump":
        comp.set_collision_profile_name("BlockAll")
        props(comp, cast_shadow=True)
        comp.set_cull_distances(8500, 12000)
    elif category == "Sedge":
        comp.set_collision_profile_name("NoCollision")
        comp.set_collision_enabled(ue.CollisionEnabled.NO_COLLISION)
        props(comp, cast_shadow=False, visible_in_ray_tracing=False, world_position_offset_disable_distance=2600)
        comp.set_cull_distances(3800, 5600)
    elif category == "Fern":
        comp.set_collision_profile_name("NoCollision")
        comp.set_collision_enabled(ue.CollisionEnabled.NO_COLLISION)
        props(comp, cast_shadow=False, visible_in_ray_tracing=False, world_position_offset_disable_distance=2600)
        comp.set_cull_distances(4600, 6800)
    elif category == "Shrub":
        comp.set_collision_profile_name("NoCollision")
        comp.set_collision_enabled(ue.CollisionEnabled.NO_COLLISION)
        props(comp, cast_shadow=False, visible_in_ray_tracing=False, world_position_offset_disable_distance=4200)
        comp.set_cull_distances(11500, 14600)
    else:
        raise RuntimeError(f"Unknown river detail category: {category}")

    transforms = [
        ue.Transform(
            location=ue.Vector(r[0], r[1], r[2]),
            rotation=ue.Rotator(pitch=r[4], yaw=r[3], roll=r[5]),
            scale=ue.Vector(r[6], r[7], r[8]),
        )
        for r in rows
    ]
    comp.add_instances(transforms, False, True, False)


def sync_river_detail_actors(detail_tiles: Dict[str, Dict[str, List[List[float]]]]) -> List[ue.Actor]:
    """Idempotently replace all RiverDetail_* actors from detail_tiles."""
    wp = ue.WorldPartitionBlueprintLibrary
    descs = wp.get_actor_descs()
    old_guids = [d.guid for d in descs if str(d.label).startswith("RiverDetail_")]
    if old_guids:
        wp.load_actors(old_guids)

    actors_sub = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    for a in list(actors_sub.get_all_level_actors()):
        if a.get_actor_label().startswith("RiverDetail_"):
            actors_sub.destroy_actor(a)

    created: List[ue.Actor] = []
    for key, groups in sorted(detail_tiles.items()):
        tj, ti = [int(v) for v in key.split("_")]
        center = ue.Vector((ti - 7.5) * 200000.0, (tj - 7.5) * 200000.0, 0.0)
        actor = actors_sub.spawn_actor_from_class(ue.Actor, center)
        actor.set_actor_label(f"RiverDetail_{key}")
        if not actor.root_component:
            component(actor, ue.SceneComponent)
        actor.set_actor_location(center, False, True)
        actor.root_component.set_mobility(ue.ComponentMobility.STATIC)
        props(actor, runtime_grid="Forest", enable_auto_lod_generation=False)
        for bucket, rows in sorted(groups.items()):
            if not rows:
                continue
            comp = component(actor, HISM)
            _configure_detail_hism(comp, bucket, rows)
        created.append(actor)
    return created


def apply_all(save: bool = True) -> dict:
    """Apply all baked river improvements to the currently open L_BigHole_32km world."""
    world = ue.get_editor_subsystem(ue.UnrealEditorSubsystem).get_editor_world()
    require(world is not None and world.get_path_name().split(".")[0] == MAP, "Open L_BigHole_32km outside PIE")

    manifest = json.loads((OUT / "rivers.json").read_text())
    require(digest(OUT / "field.bin") == manifest["field_hash"], "Stale field.bin")
    require(digest(OUT / "uplift.r16") == manifest["uplift_hash"], "Stale uplift.r16")
    require(digest(OUT / "river_details.json") == manifest["details_hash"], "Stale river_details.json")

    biomes_tex = import_mask_texture(OUT / "T_BigHoleBiomes.png", FOLDER, "T_BigHoleBiomes", no_mips=True)
    riverbed_tex = import_mask_texture(OUT / "T_BigHoleRiverbed.png", FOLDER, "T_BigHoleRiverbed", no_mips=False)
    water_z_tex = import_mask_texture(OUT / "T_BigHoleWaterZ.png", FOLDER, "T_BigHoleWaterZ", no_mips=True, single_float=True)
    water_aux_tex = import_mask_texture(OUT / "T_BigHoleWaterAux.png", WATER_FOLDER, "T_BigHoleWaterAux", no_mips=False)

    update_forest_material(biomes_tex, riverbed_tex, water_z_tex)
    river_mat = update_river_material(water_aux_tex)

    wp = ue.WorldPartitionBlueprintLibrary
    descs = wp.get_actor_descs()
    need_labels = set(manifest["modified_proxies"]) | {FIELD, "Landscape"}
    wp.load_actors([d.guid for d in descs if str(d.label) in need_labels or str(d.label).startswith("LandscapeStreamingProxy_")])

    actors_sub = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    by_label = {a.get_actor_label(): a for a in actors_sub.get_all_level_actors()}

    ls = ue.get_editor_subsystem(ue.LandscapeEditorSubsystem)
    land = ls.get_landscapes()[0]
    if manifest["sculpted_vertices"] > 0:
        ls.import_heightmap_from_file(land, LAYER, (OUT / "uplift.r16").as_posix(), False, False)
        land.force_layers_full_update()
    ue.SystemLibrary.execute_console_command(world, "grass.FlushCache")

    field_actor = by_label[FIELD]
    require(
        field_actor.import_river_grid((OUT / "field.bin").as_posix(), manifest["n"], manifest["step_cm"]),
        "BigHole_Current import_river_grid failed",
    )
    rebuilt_meshes = []
    for tile in manifest["modified_water_tiles"]:
        rebuild_water_tile_mesh(tile, manifest, river_mat)
        rebuilt_meshes.append(tile["name"])

    detail_tiles = json.loads((OUT / "river_details.json").read_text())
    detail_actors = sync_river_detail_actors(detail_tiles)

    saved_count = 0
    if save:
        io = ue.EditorLoadingAndSavingUtils
        dirty = list(io.get_dirty_content_packages()) + list(io.get_dirty_map_packages())
        if dirty:
            require(io.save_packages(dirty, False), "Failed saving river packages")
            saved_count = len(dirty)

    result = dict(
        mode=manifest["mode"],
        sculpted_vertices=manifest["sculpted_vertices"],
        modified_proxies=len(manifest["modified_proxies"]),
        rebuilt_water_tiles=rebuilt_meshes,
        detail_actors=len(detail_actors),
        total_instances=manifest["total_instances"],
        saved_packages=saved_count,
    )
    ue.log(f"[Rivers] APPLY SUCCESS {json.dumps(result)}")
    return result


def verify_all() -> dict:
    """Verify saved river assets, actors, collision rules, and preserved Vistas/Falls."""
    world = ue.get_editor_subsystem(ue.UnrealEditorSubsystem).get_editor_world()
    require(world is not None and world.get_path_name().split(".")[0] == MAP, "Open L_BigHole_32km outside PIE")

    manifest = json.loads((OUT / "rivers.json").read_text())
    detail_tiles = json.loads((OUT / "river_details.json").read_text())

    for path in (FOREST_MAT, RIVER_MAT, WATER_FOLDER + "/M_BigHoleSpring", BIOMES_TEX, RIVERBED_TEX, WATER_Z_TEX, WATER_AUX_TEX):
        require(ASSETS.does_asset_exist(path), f"Missing asset {path}")

    wp = ue.WorldPartitionBlueprintLibrary
    descs = {str(d.label): d for d in wp.get_actor_descs()}
    expected_labels = {f"RiverDetail_{k}" for k in detail_tiles}
    found_labels = {lbl for lbl in descs if lbl.startswith("RiverDetail_")}
    require(found_labels == expected_labels, f"RiverDetail mismatch: {len(found_labels)} vs {len(expected_labels)}")
    require("BigHole_Spring" in descs and "BigHole_Falls" in descs and FIELD in descs, "Missing preserved Vistas/Falls/Current")

    sample_labels = sorted(expected_labels)[:6]
    wp.load_actors([descs[FIELD].guid] + [descs[lbl].guid for lbl in sample_labels])
    actors_sub = ue.get_editor_subsystem(ue.EditorActorSubsystem)
    by_label = {a.get_actor_label(): a for a in actors_sub.get_all_level_actors()}

    field_actor = by_label[FIELD]
    require(field_actor.get_water_body_type() == ue.HuntWaterBodyType.RIVER_GRID, "BigHole_Current not RiverGrid")

    checked_instances = 0
    for lbl in sample_labels:
        actor = by_label[lbl]
        key = lbl.removeprefix("RiverDetail_")
        expected_groups = {bk: len(rows) for bk, rows in detail_tiles[key].items() if rows}
        hismlist = actor.get_components_by_class(HISM)
        actual_groups = {}
        for c in hismlist:
            bk = str(c.get_editor_property("component_tags")[0])
            cnt = c.get_instance_count()
            actual_groups[bk] = cnt
            checked_instances += cnt
            cat = bk.split("_")[0]
            if cat in ("Cobble", "BoulderSmall", "Branch", "Sedge", "Fern", "Shrub"):
                require(c.get_collision_enabled() == ue.CollisionEnabled.NO_COLLISION, f"{lbl}/{bk} must be NoCollision")
            else:
                require(c.get_collision_enabled() != ue.CollisionEnabled.NO_COLLISION, f"{lbl}/{bk} must have collision")
        require(actual_groups == expected_groups, f"Instance count mismatch on {lbl}")

    static_sub = ue.get_editor_subsystem(ue.StaticMeshEditorSubsystem)
    for tile in manifest["modified_water_tiles"]:
        sm = ue.load_asset(f"{WATER_FOLDER}/SM_{tile['name']}")
        require(sm is not None and static_sub.get_num_uv_channels(sm, 0) >= 2, f"Missing UV1 on {tile['name']}")

    summary = dict(
        mode=manifest["mode"],
        detail_tiles_verified=len(found_labels),
        sampled_instances=checked_instances,
        total_expected_instances=manifest["total_instances"],
        modified_water_tiles=len(manifest["modified_water_tiles"]),
    )
    ue.log(f"[Rivers] VERIFY SUCCESS {json.dumps(summary)}")
    return summary


if __name__ == "__main__":
    if os.getenv("HUNT_RIVERS_VERIFY") == "1":
        verify_all()
    else:
        apply_all(save=True)
