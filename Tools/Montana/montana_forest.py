"""Generate expanded Montana multi-species Nanite forest and rich forest-floor details.

Layers cleanly on top of the post-Rivers terrain (`Rivers/merged.r16`, `Rivers/field.bin`,
`Rivers/T_BigHoleRiverbed.png`, `Rivers/T_BigHoleWaterZ.png`) while preserving:
- All deepened rivers, creeks, gravel point bars, and Confluence C++ test vertex.
- Vistas overlooks, spring pond, cascade chutes, Player Start clearing, and rock outcrops.
- Deterministic 28-byte `<7f4` binary tiles compatible with `HuntForestEditorLibrary::BakeForestCell`.
"""
from __future__ import annotations

import hashlib
import json
import math
from pathlib import Path
from typing import Dict, List, Tuple

import numpy as np
from PIL import Image
from scipy import ndimage as ndi

from forest import HALF, N, ROOT, STEP, clip, surface
from highlands import DZ
from river_field import RECORD
from rivers import CONFLUENCE_VERTEX, WATER_Z_MIN_M, WATER_Z_RANGE_M, _SpatialPoisson
from vistas import VIEWS

RIVERS = ROOT / "Rivers"
CANYONS = ROOT / "Canyons"
OUT = ROOT / "MontanaForest"

SEED = 20260419

# 21 distinct photorealistic Nanite Foliage tree slots (6 Montana species, ZERO HillTree_02 / SM_Hemlock!)
# Each entry: (slot_name, mesh_path, mat_overrides_dict, cull_end_cm, sink_cm, base_radius_cm)
# Tiered cull distances keep tall skyline canopy visible to 1.95 km while trimming sub-pixel distant saplings.
TREE_SPECS: List[Tuple[str, str, Dict[int, str], int, float, float]] = [
    # 0..3: Rocky Mountain Lodgepole & Ponderosa Pine
    ("Pine_A", "/Game/Environment/Montana/Trees/SM_Montana_Pine_A",
     {0: "/Game/Environment/Montana/Trees/MI_Montana_Pine_Bark_Moss"}, 195000, 14.0, 235.0),
    ("Pine_B", "/Game/Environment/Montana/Trees/SM_Montana_Pine_B",
     {0: "/Game/Environment/Montana/Trees/MI_Montana_Pine_Bark_Moss"}, 195000, 14.0, 240.0),
    ("Pine_C", "/Game/Environment/Montana/Trees/SM_Montana_Pine_C",
     {0: "/Game/Environment/Montana/Trees/MI_Montana_Pine_Bark_Moss"}, 135000, 12.0, 170.0),
    ("Pine_D", "/Game/Environment/Montana/Trees/SM_Montana_Pine_D",
     {0: "/Game/Environment/Montana/Trees/MI_Montana_Pine_Bark_Moss"}, 82000, 10.0, 150.0),

    # 4..7: Engelmann Spruce & Subalpine Fir
    ("Spruce_A", "/Game/Environment/Montana/Trees/SM_Montana_Spruce_A",
     {0: "/Game/Environment/Montana/Trees/MI_Montana_Spruce_Bark_Moss"}, 195000, 16.0, 245.0),
    ("Spruce_B", "/Game/Environment/Montana/Trees/SM_Montana_Spruce_B",
     {0: "/Game/Environment/Montana/Trees/MI_Montana_Spruce_Bark_Moss"}, 185000, 15.0, 225.0),
    ("Spruce_C", "/Game/Environment/Montana/Trees/SM_Montana_Spruce_C",
     {0: "/Game/Environment/Montana/Trees/MI_Montana_Spruce_Bark_Moss"}, 138000, 13.0, 185.0),
    ("Spruce_D", "/Game/Environment/Montana/Trees/SM_Montana_Spruce_D",
     {0: "/Game/Environment/Montana/Trees/MI_Montana_Spruce_Bark_Moss"}, 75000, 9.0, 135.0),

    # 8..10: Western Larch (Montana Tamarack — sunlit golden-olive mountain conifer)
    ("Larch_A", "/Game/Environment/Montana/Trees/SM_Montana_Spruce_B",
     {0: "/Game/Environment/Montana/Trees/MI_Montana_Larch_Bark_Moss",
      1: "/Game/Environment/Montana/Trees/MI_Montana_Larch_Foliage"}, 185000, 15.0, 220.0),
    ("Larch_B", "/Game/Environment/Montana/Trees/SM_Montana_Spruce_C",
     {0: "/Game/Environment/Montana/Trees/MI_Montana_Larch_Bark_Moss",
      1: "/Game/Environment/Montana/Trees/MI_Montana_Larch_Foliage"}, 135000, 13.0, 180.0),
    ("Larch_C", "/Game/Environment/Montana/Trees/SM_Montana_Spruce_D",
     {0: "/Game/Environment/Montana/Trees/MI_Montana_Larch_Bark_Moss",
      1: "/Game/Environment/Montana/Trees/MI_Montana_Larch_Foliage"}, 75000, 9.0, 135.0),

    # 11..14: Riparian Mountain Black Alder (replaces HillTree_02 along rivers/creeks)
    ("Alder_A", "/Game/Environment/Montana/Trees/SM_Montana_BlackAlder_A",
     {0: "/Game/Environment/Montana/Trees/MI_Montana_Alder_Bark_Moss"}, 140000, 16.0, 195.0),
    ("Alder_B", "/Game/Environment/Montana/Trees/SM_Montana_BlackAlder_B",
     {0: "/Game/Environment/Montana/Trees/MI_Montana_Alder_Bark_Moss"}, 85000, 14.0, 160.0),
    ("Alder_C", "/Game/Environment/Montana/Trees/SM_Montana_BlackAlder_C",
     {0: "/Game/Environment/Montana/Trees/MI_Montana_Alder_Bark_Moss"}, 128000, 13.0, 168.0),
    ("Alder_D", "/Game/Environment/Montana/Trees/SM_Montana_BlackAlder_D",
     {0: "/Game/Environment/Montana/Trees/MI_Montana_Alder_Bark_Moss"}, 142000, 14.0, 190.0),

    # 15..17: Quaking Aspen (chalky white bark + golden-lime clonal groves)
    ("Aspen_B", "/Game/Environment/Montana/Trees/SM_Montana_BlackAlder_B",
     {0: "/Game/Environment/Montana/Trees/MI_Montana_Aspen_Bark_Moss",
      1: "/Game/Environment/Montana/Trees/MI_Montana_Aspen_Foliage"}, 88000, 14.0, 150.0),
    ("Aspen_C", "/Game/Environment/Montana/Trees/SM_Montana_BlackAlder_C",
     {0: "/Game/Environment/Montana/Trees/MI_Montana_Aspen_Bark_Moss",
      1: "/Game/Environment/Montana/Trees/MI_Montana_Aspen_Foliage"}, 132000, 13.0, 158.0),
    ("Aspen_D", "/Game/Environment/Montana/Trees/SM_Montana_BlackAlder_D",
     {0: "/Game/Environment/Montana/Trees/MI_Montana_Aspen_Bark_Moss",
      1: "/Game/Environment/Montana/Trees/MI_Montana_Aspen_Foliage"}, 145000, 14.0, 175.0),

    # 18..20: Standing Dead Mossy Pine Snags (old-growth wildlife habitat)
    ("DeadPine_A", "/Game/Environment/Montana/Trees/SM_Montana_DeadPine_A",
     {0: "/Game/Environment/Montana/Trees/MI_Montana_DeadPine_Bark_Moss"}, 140000, 16.0, 200.0),
    ("DeadPine_B", "/Game/Environment/Montana/Trees/SM_Montana_DeadPine_B",
     {0: "/Game/Environment/Montana/Trees/MI_Montana_DeadPine_Bark_Moss"}, 135000, 22.0, 185.0),
    ("DeadPine_C", "/Game/Environment/Montana/Trees/SM_Montana_DeadPine_C",
     {0: "/Game/Environment/Montana/Trees/MI_Montana_DeadPine_Bark_Moss"}, 92000, 16.0, 170.0),
]

NUM_SPECIES = len(TREE_SPECS)

# Scale ranges (min, mode, max) calibrated to real Montana heights for each exported mesh
SCALE_TRIANGULAR: List[Tuple[float, float, float]] = [
    # Pine A(27m), B(30m), C(14.6m), D(12m)
    (0.58, 0.78, 0.98),
    (0.55, 0.74, 0.94),
    (0.62, 0.86, 1.12),
    (0.58, 0.82, 1.08),
    # Spruce A(29m), B(23.6m), C(18m), D(8m)
    (0.58, 0.76, 0.96),
    (0.62, 0.82, 1.04),
    (0.64, 0.85, 1.08),
    (0.68, 0.92, 1.22),
    # Larch A(23.6m), B(18m), C(8m)
    (0.60, 0.80, 1.00),
    (0.64, 0.85, 1.08),
    (0.70, 0.94, 1.20),
    # Alder A(16.5m), B(11.8m), C(15.3m), D(17.4m)
    (0.60, 0.82, 1.02),
    (0.66, 0.88, 1.12),
    (0.62, 0.84, 1.04),
    (0.58, 0.78, 0.98),
    # Aspen B(11.8m), C(15.3m), D(17.4m)
    (0.68, 0.90, 1.14),
    (0.64, 0.86, 1.08),
    (0.58, 0.80, 1.00),
    # DeadPine A(23.5m), B(23.2m), C(19.2m)
    (0.58, 0.78, 0.98),
    (0.58, 0.78, 0.98),
    (0.60, 0.82, 1.04),
]

SINK_CM = np.array([s[4] for s in TREE_SPECS], dtype=np.float32)
BASE_RADIUS_CM = np.array([s[5] for s in TREE_SPECS], dtype=np.float32)


def sha(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def _fbm_field(rng: np.random.Generator, wavelengths_m: List[Tuple[float, float]]) -> np.ndarray:
    """Multi-scale prime-ratio fBM field on (N, N) with zero repeating grid periodicity."""
    acc = np.zeros((N, N), dtype=np.float32)
    for wl, weight in wavelengths_m:
        k = max(6, round(32000.0 / wl))
        acc += ndi.zoom(rng.standard_normal((k, k), dtype=np.float32), N / k, order=3) * np.float32(weight)
    return acc


def build_protection_masks(
    relief: dict,
    vistas_meta: dict | None = None,
    cliff_mask: np.ndarray | None = None,
) -> Tuple[np.ndarray, np.ndarray]:
    """Return (no_tree_mask, no_detail_mask) protecting overlooks, start, cascade, confluence & outcrops."""
    y_idx, x_idx = np.ogrid[:N, :N]
    xm = (x_idx - HALF) * STEP
    ym = (y_idx - HALF) * STEP

    # 1. Player Start clearing & walking corridor
    along = xm - 3763.78
    across = ym - 566.93
    start_corridor = (along > -18.0) & (along < 64.0) & (np.abs(across - 0.213 * along) < 13.0)
    start_pad = np.hypot(along, across) < 22.0

    # 2. Vistas spring pond, cascade chutes, and both overlook sightline cones
    spring_opening = np.hypot((xm - 3355.0) / 118.0, (ym + 985.0) / 76.0) < 1.0
    cascade_core = (xm >= 3220.0) & (xm <= 3632.0) & (ym >= -1145.0) & (ym <= -810.0)
    overlook_cones = np.zeros((N, N), dtype=bool)
    for ox, oy, yaw in VIEWS:
        th = math.radians(yaw)
        r = (xm - ox) * math.cos(th) + (ym - oy) * math.sin(th)
        s = (ym - oy) * math.cos(th) - (xm - ox) * math.sin(th)
        overlook_cones |= (r > -54.0) & (r < 228.0) & (np.abs(s) < 32.0 + 0.72 * np.maximum(0.0, r))

    # 3. Confluence C++ test vertex safety buffer
    ci, cj = CONFLUENCE_VERTEX
    confluence_pad = np.zeros((N, N), dtype=bool)
    confluence_pad[max(0, cj - 4) : cj + 5, max(0, ci - 4) : ci + 5] = True

    # 4. Existing Highlands rock outcrops & Vistas spring rocks
    outcrops = np.zeros((N, N), dtype=bool)
    for groups in relief["blocks"].values():
        for kind, rows in groups.items():
            for row in rows:
                px, py, sx, sy = row[0], row[1], row[6], row[7]
                i = max(0, min(N - 1, round(px / 100.0 / STEP) + HALF))
                j = max(0, min(N - 1, round(py / 100.0 / STEP) + HALF))
                r = max(1, round(max(sx, sy) * 0.90 / STEP)) if kind.startswith("Ledge") else 1
                outcrops[max(0, j - r) : j + r + 1, max(0, i - r) : i + r + 1] = True
    if vistas_meta and "rocks" in vistas_meta:
        for kind, rows in vistas_meta["rocks"].items():
            for row in rows:
                px, py, sx, sy = row[0], row[1], row[6], row[7]
                i = max(0, min(N - 1, round(px / 100.0 / STEP) + HALF))
                j = max(0, min(N - 1, round(py / 100.0 / STEP) + HALF))
                r = max(1, round(max(sx, sy) * 0.85 / STEP))
                outcrops[max(0, j - r) : j + r + 1, max(0, i - r) : i + r + 1] = True

    if cliff_mask is not None:
        outcrops |= cliff_mask

    no_tree = start_corridor | start_pad | spring_opening | cascade_core | overlook_cones | confluence_pad | outcrops
    no_detail = start_pad | start_corridor | cascade_core | overlook_cones | confluence_pad | outcrops
    return no_tree, no_detail


def compute_montana_habitat(
    z: np.ndarray,
    water_records: np.ndarray,
    riverbed_rgba: np.ndarray,
    water_z_m: np.ndarray,
    relief: dict,
    vistas_meta: dict | None,
    rng: np.random.Generator,
    cliff_mask: np.ndarray | None = None,
) -> Dict[str, np.ndarray]:
    """Compute expanded Montana forest canopy, species dominance fields, and updated T_BigHoleBiomes.png.

    Fills large bare hills/foothills across L_BigHole_32km while preserving natural winding valley
    meadows, hunting sightlines, all wet river corridors & point bars, overlooks, and Player Start.
    """
    wet = np.zeros(z.shape, dtype=bool)
    wet.flat[water_records["key"]] = water_records["depth"] >= 0
    dist_water = ndi.distance_transform_edt(~wet).astype(np.float32) * STEP

    corridor_gate = riverbed_rgba[:N, :N, 0].astype(np.float32) / 255.0
    point_bar = riverbed_rgba[:N, :N, 1].astype(np.float32) / 255.0
    haw = (z - water_z_m).astype(np.float32)

    # Keep trees cleanly off active water, submerged beds, and wide gravel point bars,
    # while allowing lush riparian alders/aspens/pines right up to the grassy riverbank!
    bar_or_wet = wet | ((point_bar > 0.22) & (haw < 0.90)) | ((haw < 0.20) & (corridor_gate > 0.45))
    dry_tree = ~ndi.maximum_filter(bar_or_wet, size=2)

    gy, gx = np.gradient(z, STEP)
    grade = np.hypot(gy, gx).astype(np.float32)
    # In Big Hole UE coords, -Y is north-facing shadow side -> positive north when slope faces -Y (gy < 0)
    north = np.clip(-gy / (grade + 0.08), -1.0, 1.0).astype(np.float32)
    bank = np.exp(-dist_water / 68.0).astype(np.float32)
    near_bank = np.exp(-dist_water / 28.0).astype(np.float32)
    hollow = clip((ndi.gaussian_filter(z, 6.0) - z) / 6.5).astype(np.float32)

    # Non-periodic prime-ratio stand & species fields so no two hillsides look identical
    stands_broad = _fbm_field(rng, [(461.0, 0.50), (223.0, 0.34), (109.0, 0.24)])
    stands_fine = _fbm_field(rng, [(67.0, 0.55), (29.0, 0.35)])
    glade_field = _fbm_field(rng, [(293.0, 0.56), (131.0, 0.32), (59.0, 0.16)])
    species_conifer = _fbm_field(rng, [(541.0, 0.58), (223.0, 0.32), (89.0, 0.18)])
    larch_field = _fbm_field(rng, [(419.0, 0.55), (173.0, 0.35), (61.0, 0.20)])
    aspen_field = _fbm_field(rng, [(277.0, 0.52), (109.0, 0.36), (43.0, 0.22)])
    old_growth_field = _fbm_field(rng, [(463.0, 0.58), (181.0, 0.32), (59.0, 0.18)])
    density_field = _fbm_field(rng, [(197.0, 0.55), (79.0, 0.35)])

    moisture = clip(0.36 + 0.50 * bank + 0.22 * north + 0.26 * hollow + 0.11 * stands_fine).astype(np.float32)
    # Tree line rises naturally to ~1640 m on sheltered Montana slopes; keep off sheer cliff faces (grade > 0.56)
    alpine = clip((1660.0 - z) / 250.0).astype(np.float32)
    soil = (alpine * clip((0.64 - grade) / 0.22) * dry_tree).astype(np.float32)

    # Richly clothe valley plains, new rocky hills, hollow rims, and river gorge tops (~80-84% coverage),
    # leaving authentic 80-220 m hunting glades and raw cliff faces instead of 1.5 km bare lawns!
    hill_boost = (0.72 * clip((z - 832.0) / 42.0) + 0.52 * clip(grade / 0.12)).astype(np.float32)
    valley_flat = (clip((0.10 - grade) / 0.07) * clip((865.0 - z) / 38.0)).astype(np.float32)
    meadow_cut = (valley_flat * clip(0.56 - glade_field * 0.92) * clip(1.0 - bank * 1.85)).astype(np.float32)
    glade_cut = (clip((0.26 - glade_field) * 0.60) * clip((0.22 - grade) / 0.16)).astype(np.float32)

    quality = (
        0.54 * stands_broad
        + 0.24 * stands_fine
        + 0.56 * moisture
        + hill_boost
        + 0.78 * bank
        + 0.22 * hollow
        + 0.20
        - 0.44 * meadow_cut
        - 0.30 * glade_cut
    )
    canopy = clip((quality - 0.22) * 1.75) * soil

    no_tree, no_detail = build_protection_masks(relief, vistas_meta, cliff_mask)
    canopy[no_tree] = 0.0

    # --- Species ecology weights (continuous, organic, non-repeating across every hillside) ---
    # 1. Engelmann Spruce / Subalpine Fir: prefers cool north slopes, higher elevations, moist ravines
    spruce_w = clip(
        0.34
        + 0.38 * clip((z - 940.0) / 240.0)
        + 0.30 * clip(north)
        + 0.24 * moisture
        + 0.28 * species_conifer
    )
    # 2. Lodgepole / Ponderosa Pine: thrives on warm sunny hills, dry benches, south/west slopes
    pine_w = clip(
        0.48
        + 0.32 * clip(-north)
        + 0.24 * clip((1240.0 - z) / 300.0)
        - 0.26 * species_conifer
        + 0.14 * clip((0.55 - moisture) / 0.40)
    )
    # 3. Western Larch (Tamarack): distinctive golden-olive stands in mid-to-upper sunlit transition belts
    larch_w = clip(
        (larch_field - 0.18) * 1.15
        + 0.24 * clip((z - 880.0) / 140.0) * clip((1450.0 - z) / 250.0)
        + 0.15 * clip(-north)
    ) * 0.62

    # 4. Riparian Mountain Black Alder: lush river & creek banks, damp floodplains (replaces HillTree_02!)
    alder_w = (
        clip((1160.0 - z) / 220.0)
        * clip((0.38 - grade) / 0.24)
        * clip(near_bank * 1.65 + 0.65 * bank * clip(moisture - 0.25) + 0.18 * stands_fine)
    )
    # 5. Quaking Aspen: clonal pale-bark groves along meadow margins, foothills & moist draws!
    canopy_edge = clip(1.0 - np.abs(canopy - 0.46) * 2.0)
    aspen_w = (
        clip((1280.0 - z) / 260.0)
        * clip((0.44 - grade) / 0.28)
        * clip((aspen_field - 0.02) * 1.45 + 0.48 * canopy_edge + 0.32 * bank)
    ) * 0.92

    # 6. Old-growth score (drives standing dead pine snags, stumps, fallen logs, and mossy forest floor!)
    old_growth = clip(
        0.22 + 0.44 * canopy + 0.38 * old_growth_field + 0.18 * moisture
    ) * (canopy > 0.20)

    stand_density = clip(0.44 + 0.46 * canopy + 0.22 * density_field).astype(np.float32)

    # --- Bake updated T_BigHoleBiomes.png (preserving EXACT Rivers wet/bar grass clearing!) ---
    dry_ground = ~ndi.maximum_filter(wet, size=3)
    shrubs = clip(0.20 + 0.38 * bank + 0.52 * canopy + 0.32 * stands_fine + 0.24 * moisture - 0.22) * soil
    # Keep open meadows & glades lush with tall grass, while under dense conifer canopy
    # let dark needle duff, moss, ferns, stumps, and fallen logs stand out clearly!
    turf = (
        clip(0.84 + 0.16 * stands_fine + 0.15 * moisture - 0.90 * canopy)
        * clip((0.64 - grade) / 0.32)
        * dry_ground
        * clip((1610.0 - z) / 340.0)
    )

    # Keep Vistas openings meadow-green & shrub-free (matching vistas.py!)
    y_idx, x_idx = np.ogrid[:N, :N]
    xm = (x_idx - HALF) * STEP
    ym = (y_idx - HALF) * STEP
    opening = np.hypot((xm - 3355.0) / 118.0, (ym + 985.0) / 76.0) < 1.0
    for ox, oy, yaw in VIEWS:
        th = math.radians(yaw)
        r = (xm - ox) * math.cos(th) + (ym - oy) * math.sin(th)
        s = (ym - oy) * math.cos(th) - (xm - ox) * math.sin(th)
        opening |= (r > -52.0) & (r < 225.0) & (np.abs(s) < 30.0 + 0.71 * np.maximum(0.0, r))
    turf[opening] = np.maximum(turf[opening], 0.69 * clip((0.53 - grade[opening]) / 0.31))
    shrubs[opening] = 0.0
    canopy[opening] = 0.0

    # Player start corridor shrub-free
    along = xm - 3763.78
    across = ym - 566.93
    corridor = (along > -14.0) & (along < 59.0) & (np.abs(across - 0.213 * along) < 10.0)
    shrubs[corridor] = 0.0
    canopy[corridor] = 0.0

    # EXACT Rivers grass-clearing mask + clear dryland grass off cliff footprints so rocks stay crisp!
    clear_mask = wet | ((point_bar > 0.22) & (haw < 0.85)) | ((haw < 0.12) & (corridor_gate > 0.40))
    if cliff_mask is not None:
        clear_mask = clear_mask | cliff_mask
    clear_smooth = ndi.gaussian_filter(clear_mask.astype(np.float32), sigma=0.55)
    keep_grass = clip(1.0 - clear_smooth)
    keep_grass[wet] = 0.0
    turf = turf * keep_grass
    shrubs = shrubs * keep_grass
    canopy_tex = canopy * (~wet)

    rgb = np.zeros((4096, 4096, 3), dtype=np.uint8)
    rgb[:N, :N, 0] = np.rint(clip(turf) * 255.0).astype(np.uint8)
    rgb[:N, :N, 1] = np.rint(clip(shrubs) * 255.0).astype(np.uint8)
    rgb[:N, :N, 2] = np.rint(clip(canopy_tex) * 255.0).astype(np.uint8)
    assert not rgb[:N, :N][wet].any(), "Biomes mask leaked onto wet river cells!"

    return dict(
        biomes_rgb=rgb,
        canopy=canopy.astype(np.float32),
        grade=grade,
        gx=gx.astype(np.float32),
        gy=gy.astype(np.float32),
        moisture=moisture,
        bank=bank,
        pine_w=pine_w.astype(np.float32),
        spruce_w=spruce_w.astype(np.float32),
        larch_w=larch_w.astype(np.float32),
        alder_w=alder_w.astype(np.float32),
        aspen_w=aspen_w.astype(np.float32),
        old_growth=old_growth.astype(np.float32),
        stand_density=stand_density,
        dry_tree=dry_tree,
        no_tree=no_tree,
        no_detail=no_detail,
        wet=wet,
    )


def sample_woodland_tile(
    z: np.ndarray,
    hab: Dict[str, np.ndarray],
    tx: float,
    ty: float,
    rng: np.random.Generator,
) -> Tuple[np.ndarray, List[Tuple[float, float, float, float, int]]]:
    """Generate deterministic 28-byte `<7f4` candidate points for one 1x1 km Woodland tile.

    Also returns a small curated list of well-spaced hero trunk anchors `(xm, ym, zm, scale, kind)`
    guaranteed to survive PCG self-pruning (for exact side-projected trunk moss decals!).
    """
    n = 104  # ~9.6 m cell -> up to 10,816 candidates/km2 before density & PCG self-pruning
    a, b = np.meshgrid(np.arange(n, dtype=np.float32), np.arange(n, dtype=np.float32))

    # Continuous non-grid jitter + prime-ratio irrational warp -> zero lattice lines!
    jx = a.ravel() + rng.uniform(0.04, 0.96, n * n).astype(np.float32)
    jy = b.ravel() + rng.uniform(0.04, 0.96, n * n).astype(np.float32)
    x = tx + np.clip(jx * (1000.0 / n), 4.8, 995.2)
    y = ty + np.clip(jy * (1000.0 / n), 4.8, 995.2)

    u = x / STEP + HALF
    v = y / STEP + HALF
    ix = np.clip(np.rint(u).astype(np.int32), 0, N - 1)
    iy = np.clip(np.rint(v).astype(np.int32), 0, N - 1)

    c_val = hab["canopy"][iy, ix]
    d_val = hab["stand_density"][iy, ix]
    keep_prob = c_val * (0.60 + 0.36 * d_val)
    keep = (c_val > 0.04) & (rng.random(x.size) < keep_prob)
    count = int(keep.sum())
    if count == 0:
        return np.empty((0, 7), dtype="<f4"), []

    xk = x[keep]
    yk = y[keep]
    uk = u[keep]
    vk = v[keep]
    ixk = ix[keep]
    iyk = iy[keep]
    hk = surface(z, uk, vk).astype(np.float32)
    gk = hab["grade"][iyk, ixk]

    # Sample species group continuously from local ecology weights!
    w_pine = hab["pine_w"][iyk, ixk]
    w_spruce = hab["spruce_w"][iyk, ixk]
    w_larch = hab["larch_w"][iyk, ixk]
    w_alder = hab["alder_w"][iyk, ixk]
    w_aspen = hab["aspen_w"][iyk, ixk]
    og = hab["old_growth"][iyk, ixk]
    # Standing dead snags: ~2.5% in normal stands, up to ~7% in old-growth pockets!
    w_dead = (0.015 + 0.075 * og * og) * (w_pine + w_spruce + 0.20)

    w_stack = np.vstack((w_pine, w_spruce, w_larch, w_alder, w_aspen, w_dead))
    w_sum = np.maximum(1e-5, w_stack.sum(axis=0))
    cdf = np.cumsum(w_stack / w_sum, axis=0)
    r_sp = rng.random(count)
    group = np.argmax(r_sp[None, :] < cdf, axis=0)  # 0=Pine, 1=Spruce, 2=Larch, 3=Alder, 4=Aspen, 5=Dead

    # Map each group to its 3-4 mesh variants, modulated by old_growth so tall A/B dominate mature stands!
    r_var = rng.random(count)
    kind = np.zeros(count, dtype=np.int32)

    # Pine (0..3): tall A/B in mature groves, more young C/D on edges
    m0 = group == 0
    if m0.any():
        rv, og0 = r_var[m0], og[m0]
        p_a = 0.24 + 0.16 * og0
        p_b = p_a + 0.24 + 0.14 * og0
        p_c = p_b + 0.24
        kind[m0] = np.where(rv < p_a, 0, np.where(rv < p_b, 1, np.where(rv < p_c, 2, 3)))

    # Spruce (4..7)
    m1 = group == 1
    if m1.any():
        rv, og1 = r_var[m1], og[m1]
        p_a = 0.22 + 0.16 * og1
        p_b = p_a + 0.28 + 0.10 * og1
        p_c = p_b + 0.26
        kind[m1] = np.where(rv < p_a, 4, np.where(rv < p_b, 5, np.where(rv < p_c, 6, 7)))

    # Western Larch (8..10)
    m2 = group == 2
    if m2.any():
        rv = r_var[m2]
        kind[m2] = np.where(rv < 0.42, 8, np.where(rv < 0.80, 9, 10))

    # Riparian Black Alder (11..14)
    m3 = group == 3
    if m3.any():
        rv = r_var[m3]
        kind[m3] = np.where(rv < 0.28, 11, np.where(rv < 0.56, 12, np.where(rv < 0.80, 13, 14)))

    # Quaking Aspen (15..17)
    m4 = group == 4
    if m4.any():
        rv = r_var[m4]
        kind[m4] = np.where(rv < 0.40, 15, np.where(rv < 0.76, 16, 17))

    # Dead Pine Snags (18..20)
    m5 = group == 5
    if m5.any():
        rv = r_var[m5]
        kind[m5] = np.where(rv < 0.38, 18, np.where(rv < 0.74, 19, 20))

    # Per-variant natural scale distribution
    scale = np.empty(count, dtype=np.float32)
    for k_idx, (lo, mode, hi) in enumerate(SCALE_TRIANGULAR):
        mk = kind == k_idx
        if mk.any():
            scale[mk] = rng.triangular(lo, mode, hi, int(mk.sum())).astype(np.float32)

    radius = np.clip(BASE_RADIUS_CM[kind] * scale * rng.uniform(0.88, 1.14, count), 125.0, 390.0).astype(np.float32)
    # Extra root burial on steeper slopes so roots NEVER float above terrain!
    z_cm = (hk * 100.0 - (SINK_CM[kind] + 46.0 * gk) * scale).astype(np.float32)
    yaw = rng.uniform(-180.0, 180.0, count).astype(np.float32)

    points = np.column_stack((xk * 100.0, yk * 100.0, z_cm, yaw, scale, radius, kind.astype(np.float32))).astype("<f4")
    rng.shuffle(points)

    # Select well-spaced hero trunk anchors (tall Pine/Spruce/Alder/DeadPine with zero competing neighbors within 9m)
    # Because PCGSelfPruning uses AllEqual with max radius <= 3.9m, any point with nearest neighbor > 8.2m is 100%
    # guaranteed to survive PCG self-pruning intact!
    hero_trunks: List[Tuple[float, float, float, float, int]] = []
    tall_mask = np.isin(kind, [0, 1, 4, 5, 8, 11, 14, 18, 19])
    tall_indices = np.flatnonzero(tall_mask)
    if len(tall_indices):
        # Fast spatial grid check across all points in this 1x1 km tile (cell = 10 m)
        cell_inv = 0.1
        grid: Dict[Tuple[int, int], List[int]] = {}
        px_m = points[:, 0] * 0.01
        py_m = points[:, 1] * 0.01
        for idx in range(len(points)):
            gkey = (int(math.floor(px_m[idx] * cell_inv)), int(math.floor(py_m[idx] * cell_inv)))
            grid.setdefault(gkey, []).append(idx)

        hero_poisson = _SpatialPoisson(60.0)
        for idx in range(len(points)):
            k_int = int(points[idx, 6])
            if k_int not in (0, 1, 4, 5, 8, 11, 14, 18, 19):
                continue
            cx_m = float(px_m[idx])
            cy_m = float(py_m[idx])
            gx_i, gy_i = int(math.floor(cx_m * cell_inv)), int(math.floor(cy_m * cell_inv))
            isolated = True
            for dy in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    for other in grid.get((gx_i + dx, gy_i + dy), ()):
                        if other == idx:
                            continue
                        if (cx_m - float(px_m[other])) ** 2 + (cy_m - float(py_m[other])) ** 2 < 68.0:  # 8.25 m
                            isolated = False
                            break
                    if not isolated:
                        break
                if not isolated:
                    break
            if isolated and hero_poisson.try_insert(cx_m, cy_m, 70.0):
                hero_trunks.append((cx_m, cy_m, float(points[idx, 2]) * 0.01, float(points[idx, 4]), k_int))
                if len(hero_trunks) >= 18:
                    break

    return points, hero_trunks


def generate_forest_details(
    z: np.ndarray,
    hab: Dict[str, np.ndarray],
    hero_trunks_by_2km: Dict[str, List[Tuple[float, float, float, float, int]]],
    rng_seed: int,
) -> Dict[str, Dict[str, object]]:
    """Generate non-repeating stumps, fallen mossy logs, branches, mossy mounds, ferns, shrubs,
    and true DeferredDecal moss placements per 2x2 km ForestDetail_<tj>_<ti> tile.
    """
    canopy = hab["canopy"]
    grade = hab["grade"]
    gx_arr = hab["gx"]
    gy_arr = hab["gy"]
    moisture = hab["moisture"]
    old_growth = hab["old_growth"]
    no_detail = hab["no_detail"]
    dry_tree = hab["dry_tree"]

    tiles: Dict[str, Dict[str, object]] = {}

    def sample_ground(xm: float, ym: float) -> Tuple[float, float, float]:
        u = xm / STEP + HALF
        v = ym / STEP + HALF
        ix = max(1, min(N - 3, int(u)))
        iy = max(1, min(N - 3, int(v)))
        a, b = u - ix, v - iy
        h = float(
            (1.0 - max(a, b)) * z[iy, ix]
            + abs(a - b) * z[iy + (1 if b > a else 0), ix + (1 if a >= b else 0)]
            + min(a, b) * z[iy + 1, ix + 1]
        )
        return h, float(gx_arr[iy, ix]), float(gy_arr[iy, ix])

    def slope_angles(yaw_deg: float, gx_v: float, gy_v: float, align: float = 0.85) -> Tuple[float, float]:
        """Compute UE pitch & roll aligning a horizontal mesh along local terrain slope."""
        rad = math.radians(yaw_deg)
        fwd_slope = gx_v * math.cos(rad) + gy_v * math.sin(rad)
        right_slope = -gx_v * math.sin(rad) + gy_v * math.cos(rad)
        pitch = math.degrees(math.atan(fwd_slope)) * align
        roll = -math.degrees(math.atan(right_slope)) * align
        return pitch, roll

    for tj in range(16):
        y0_m = (tj - 8) * 2000.0
        for ti in range(16):
            x0_m = (ti - 8) * 2000.0
            key = f"{tj:02}_{ti:02}"
            trng = np.random.default_rng([rng_seed, 9137, tj, ti])

            # Check if this 2x2 km block has any meaningful forest
            i0 = max(0, int((x0_m / STEP) + HALF))
            i1 = min(N, int(((x0_m + 2000.0) / STEP) + HALF))
            j0 = max(0, int((y0_m / STEP) + HALF))
            j1 = min(N, int(((y0_m + 2000.0) / STEP) + HALF))
            sub_can = canopy[j0:j1, i0:i1]
            if float((sub_can > 0.22).mean()) < 0.015:
                continue

            insts: Dict[str, List[List[float]]] = {}
            decals: List[List[float]] = []

            poisson_big = _SpatialPoisson(8.0)   # stumps & fallen logs
            poisson_med = _SpatialPoisson(3.0)   # moss mounds & shrubs
            poisson_small = _SpatialPoisson(1.8) # branches & ferns

            def valid_spot(xm: float, ym: float, min_can: float = 0.24, max_grade: float = 0.48) -> Tuple[bool, int, int]:
                if xm < -15850.0 or xm > 15850.0 or ym < -15850.0 or ym > 15850.0:
                    return False, 0, 0
                ii = max(0, min(N - 1, int(round(xm / STEP + HALF))))
                jj = max(0, min(N - 1, int(round(ym / STEP + HALF))))
                if no_detail[jj, ii] or not dry_tree[jj, ii]:
                    return False, ii, jj
                if float(canopy[jj, ii]) < min_can or float(grade[jj, ii]) > max_grade:
                    return False, ii, jj
                return True, ii, jj

            # Per-stump calibrated scale ranges (measured from Stump_1..10_mesh bounding boxes so EVERY
            # stump stands 55-220 cm clearly above forest duff & grass — never buried!)
            stump_scales = {
                1: (0.76, 0.96, 1.18),   # 207cm tall broken snag
                2: (1.45, 1.75, 2.15),   # 37cm low wide flared stump -> 55-80cm
                3: (1.05, 1.32, 1.65),   # 67cm -> 70-110cm
                4: (0.98, 1.22, 1.50),   # 90cm -> 88-135cm
                5: (0.96, 1.20, 1.48),   # 95cm -> 91-140cm
                6: (1.00, 1.24, 1.52),   # 70cm wide hollow root stump
                7: (0.76, 0.96, 1.18),   # 222cm tall broken snag
                8: (1.00, 1.24, 1.55),   # 87cm -> 87-135cm
                9: (1.65, 2.00, 2.45),   # 12cm flat wide cut stump -> 20-30cm tall, 190-280cm wide!
                10: (1.15, 1.42, 1.75),  # 56cm -> 64-98cm
            }
            stump_decal_z = {1: 115.0, 2: 28.0, 3: 48.0, 4: 64.0, 5: 68.0, 6: 54.0, 7: 125.0, 8: 62.0, 9: 16.0, 10: 44.0}

            # 1. Organic Old-Growth Pockets: Stumps (all 10 Stump_Scanned meshes!) + surrounding branches, moss mounds & moss decals!
            stump_decal_count = 0
            log_decal_count = 0
            n_stump_tries = 920
            xs = x0_m + trng.uniform(12.0, 1988.0, n_stump_tries)
            ys = y0_m + trng.uniform(12.0, 1988.0, n_stump_tries)
            for xm, ym in zip(xs, ys):
                ok, ii, jj = valid_spot(float(xm), float(ym), min_can=0.22, max_grade=0.46)
                if not ok:
                    continue
                og_v = float(old_growth[jj, ii])
                if trng.random() > (0.20 + 0.50 * og_v):
                    continue
                if not poisson_big.try_insert(float(xm), float(ym), float(trng.uniform(8.5, 17.0))):
                    continue

                cluster_n = 1 + (1 if trng.random() < 0.36 * og_v else 0)
                for c_i in range(cluster_n):
                    sx_m = float(xm) if c_i == 0 else float(xm + trng.normal(0.0, 4.4))
                    sy_m = float(ym) if c_i == 0 else float(ym + trng.normal(0.0, 4.4))
                    if c_i > 0:
                        ok2, ii, jj = valid_spot(sx_m, sy_m, min_can=0.20, max_grade=0.46)
                        if not ok2 or not poisson_big.try_insert(sx_m, sy_m, 3.8):
                            continue
                    h, gxv, gyv = sample_ground(sx_m, sy_m)
                    stump_id = int(trng.integers(1, 11))  # Stump_1 .. Stump_10!
                    lo_s, md_s, hi_s = stump_scales[stump_id]
                    sc = float(trng.triangular(lo_s, md_s, hi_s))
                    yaw = float(trng.uniform(-180.0, 180.0))
                    pitch, roll = slope_angles(yaw, gxv, gyv, align=0.32)
                    # Meshes already extend below Z=0 (-3..-24cm), so only add extra slope burial!
                    z_cm = h * 100.0 - (2.0 + 22.0 * float(grade[jj, ii])) * sc
                    insts.setdefault(f"Stump_{stump_id}", []).append(
                        [round(sx_m * 100.0, 1), round(sy_m * 100.0, 1), round(z_cm, 1),
                         round(yaw, 1), round(pitch, 1), round(roll, 1),
                         round(sc, 3), round(sc * float(trng.uniform(0.92, 1.08)), 3), round(sc * float(trng.uniform(0.92, 1.12)), 3)]
                    )

                    # Real DeferredDecal moss draped over the stump top & shaded flank!
                    if stump_decal_count < 24 and trng.random() < (0.50 + 0.35 * float(moisture[jj, ii])):
                        dsz = float(trng.uniform(52.0, 82.0)) * min(1.5, sc)
                        decals.append([
                            round(sx_m * 100.0, 1), round(sy_m * 100.0, 1), round(z_cm + stump_decal_z[stump_id] * sc, 1),
                            round(float(trng.uniform(-90.0, -68.0)), 1), round(yaw, 1), 0.0,
                            round(56.0 * min(1.5, sc), 1), round(dsz, 1), round(dsz * float(trng.uniform(0.85, 1.15)), 1),
                        ])
                        stump_decal_count += 1

                    # Companion mossy mound, fallen branches, and ferns tucked organically around stump!
                    for _ in range(int(trng.integers(1, 3))):
                        ang = float(trng.uniform(0.0, 2.0 * math.pi))
                        rad_m = float(trng.uniform(0.85, 2.4))
                        mx, my = sx_m + math.cos(ang) * rad_m, sy_m + math.sin(ang) * rad_m
                        if poisson_med.try_insert(mx, my, 1.3):
                            mh, mgx, mgy = sample_ground(mx, my)
                            myaw = float(trng.uniform(-180.0, 180.0))
                            mp, mr = slope_angles(myaw, mgx, mgy, align=0.75)
                            msxy = float(trng.uniform(0.80, 1.65))
                            msz = msxy * float(trng.uniform(0.28, 0.46))
                            mbk = ("MossMound_A", "MossMound_B", "MossMound_C")[int(trng.integers(0, 3))]
                            insts.setdefault(mbk, []).append(
                                [round(mx * 100.0, 1), round(my * 100.0, 1), round(mh * 100.0 - 6.0, 1),
                                 round(myaw, 1), round(mp, 1), round(mr, 1),
                                 round(msxy, 3), round(msxy * float(trng.uniform(0.75, 1.25)), 3), round(msz, 3)]
                            )
                    for _ in range(int(trng.integers(1, 4))):
                        ang = float(trng.uniform(0.0, 2.0 * math.pi))
                        rad_m = float(trng.uniform(1.0, 4.2))
                        bx, by = sx_m + math.cos(ang) * rad_m, sy_m + math.sin(ang) * rad_m
                        if poisson_small.try_insert(bx, by, 1.1):
                            bh, bgx, bgy = sample_ground(bx, by)
                            byaw = float(trng.uniform(-180.0, 180.0))
                            bp, br = slope_angles(byaw, bgx, bgy, align=0.90)
                            bsc = float(trng.uniform(0.60, 1.35))
                            bbk = f"Branch_{'ABCDE'[int(trng.integers(0, 5))]}"
                            insts.setdefault(bbk, []).append(
                                [round(bx * 100.0, 1), round(by * 100.0, 1), round(bh * 100.0 - 2.0, 1),
                                 round(byaw, 1), round(bp, 1), round(br, 1),
                                 round(bsc, 3), round(bsc, 3), round(bsc, 3)]
                            )

            # 2. Fallen Mossy Timber Logs (photogrammetry BlackCherryBrokenTrunk01/02_LOW — hearty 5-8m x 55-75cm logs!)
            n_log_tries = 600
            lxs = x0_m + trng.uniform(16.0, 1984.0, n_log_tries)
            lys = y0_m + trng.uniform(16.0, 1984.0, n_log_tries)
            for xm, ym in zip(lxs, lys):
                ok, ii, jj = valid_spot(float(xm), float(ym), min_can=0.25, max_grade=0.38)
                if not ok:
                    continue
                og_v = float(old_growth[jj, ii])
                if trng.random() > (0.18 + 0.44 * og_v):
                    continue
                if not poisson_big.try_insert(float(xm), float(ym), float(trng.uniform(11.0, 21.0))):
                    continue

                h, gxv, gyv = sample_ground(float(xm), float(ym))
                yaw = float(trng.uniform(-180.0, 180.0))
                pitch, roll = slope_angles(yaw, gxv, gyv, align=0.92)
                rad = math.radians(yaw)
                h_a, _, _ = sample_ground(float(xm) + 2.5 * math.cos(rad), float(ym) + 2.5 * math.sin(rad))
                h_b, _, _ = sample_ground(float(xm) - 2.5 * math.cos(rad), float(ym) - 2.5 * math.sin(rad))
                if abs(0.5 * (h_a + h_b) - h) > 0.40:
                    continue

                lbk = "FallenLog_01" if trng.random() < 0.55 else "FallenLog_02"
                len_sc = float(trng.uniform(2.6, 4.2))
                rad_sc = float(trng.uniform(3.6, 5.2))
                z_cm = min(h, 0.5 * (h_a + h_b)) * 100.0 - 4.0
                insts.setdefault(lbk, []).append(
                    [round(float(xm) * 100.0, 1), round(float(ym) * 100.0, 1), round(z_cm, 1),
                     round(yaw, 1), round(pitch, 1), round(roll, 1),
                     round(len_sc, 3), round(rad_sc, 3), round(rad_sc * float(trng.uniform(0.92, 1.08)), 3)]
                )

                # Project moss decal right along the top of the fallen log!
                if log_decal_count < 16 and trng.random() < (0.55 + 0.35 * float(moisture[jj, ii])):
                    decals.append([
                        round(float(xm) * 100.0, 1), round(float(ym) * 100.0, 1), round(z_cm + 28.0, 1),
                        -88.0, round(yaw, 1), 0.0,
                        55.0, round(len_sc * 58.0, 1), round(rad_sc * 18.0, 1),
                    ])
                    log_decal_count += 1

                # Ferns & moss cushions nestled along the damp log flank
                for _ in range(int(trng.integers(2, 5))):
                    side = -1.0 if trng.random() < 0.5 else 1.0
                    along_l = float(trng.uniform(-2.0, 2.0))
                    fx = float(xm) + along_l * math.cos(rad) - side * float(trng.uniform(0.55, 1.6)) * math.sin(rad)
                    fy = float(ym) + along_l * math.sin(rad) + side * float(trng.uniform(0.55, 1.6)) * math.cos(rad)
                    if poisson_small.try_insert(fx, fy, 0.9):
                        fh, fgx, fgy = sample_ground(fx, fy)
                        fyaw = float(trng.uniform(-180.0, 180.0))
                        fp, fr = slope_angles(fyaw, fgx, fgy, align=0.55)
                        fsc = float(trng.uniform(0.65, 1.35))
                        fbk = f"Fern_{'ABCD'[int(trng.integers(0, 4))]}"
                        insts.setdefault(fbk, []).append(
                            [round(fx * 100.0, 1), round(fy * 100.0, 1), round(fh * 100.0 - 4.0, 1),
                             round(fyaw, 1), round(fp, 1), round(fr, 1),
                             round(fsc, 3), round(fsc, 3), round(fsc, 3)]
                        )

            # 3. Woodland Ferns & Lush Montana Shrubs in moist hollows & forest glade edges
            n_under_tries = 520
            uxs = x0_m + trng.uniform(10.0, 1990.0, n_under_tries)
            uys = y0_m + trng.uniform(10.0, 1990.0, n_under_tries)
            for xm, ym in zip(uxs, uys):
                ok, ii, jj = valid_spot(float(xm), float(ym), min_can=0.18, max_grade=0.45)
                if not ok:
                    continue
                moist_v = float(moisture[jj, ii])
                if trng.random() > (0.20 + 0.45 * moist_v):
                    continue
                if trng.random() < 0.62:
                    if not poisson_small.try_insert(float(xm), float(ym), 2.4):
                        continue
                    h, gxv, gyv = sample_ground(float(xm), float(ym))
                    yaw = float(trng.uniform(-180.0, 180.0))
                    p, r = slope_angles(yaw, gxv, gyv, align=0.50)
                    sc = float(trng.uniform(0.65, 1.40))
                    fbk = f"Fern_{'ABCD'[int(trng.integers(0, 4))]}"
                    insts.setdefault(fbk, []).append(
                        [round(float(xm) * 100.0, 1), round(float(ym) * 100.0, 1), round(h * 100.0 - 4.0, 1),
                         round(yaw, 1), round(p, 1), round(r, 1),
                         round(sc, 3), round(sc, 3), round(sc, 3)]
                    )
                else:
                    if not poisson_med.try_insert(float(xm), float(ym), 5.5):
                        continue
                    h, gxv, gyv = sample_ground(float(xm), float(ym))
                    yaw = float(trng.uniform(-180.0, 180.0))
                    p, r = slope_angles(yaw, gxv, gyv, align=0.35)
                    sc = float(trng.uniform(0.58, 1.25))
                    sbk = f"LushBush_{'ABCD'[int(trng.integers(0, 4))]}"
                    insts.setdefault(sbk, []).append(
                        [round(float(xm) * 100.0, 1), round(float(ym) * 100.0, 1), round(h * 100.0 - 6.0, 1),
                         round(yaw, 1), round(p, 1), round(r, 1),
                         round(sc, 3), round(sc, 3), round(sc, 3)]
                    )

            # 4. Real Tree-Trunk Moss Decals anchored to guaranteed-surviving tall hero trees in this 2x2 km block!
            trunks = hero_trunks_by_2km.get(key, [])
            if trunks:
                trng.shuffle(trunks)
                for tx_m, ty_m, tz_m, tsc, tkind in trunks[:36]:
                    # Project horizontally onto the damp north/shaded flank of the lower trunk
                    # (yaw around +90/-90 projects sideways onto cylinder; slight pitch follows trunk flare)
                    proj_yaw = float(trng.choice([90.0, -90.0, 60.0, 120.0, -60.0, -120.0]) + trng.uniform(-22.0, 22.0))
                    proj_pitch = float(trng.uniform(-12.0, 8.0))
                    height_cm = float(trng.uniform(68.0, 138.0)) * tsc
                    sx_d = float(trng.uniform(52.0, 72.0)) * tsc
                    sy_d = float(trng.uniform(44.0, 64.0)) * tsc
                    sz_d = float(trng.uniform(75.0, 125.0)) * tsc
                    decals.append([
                        round(tx_m * 100.0, 1), round(ty_m * 100.0, 1), round(tz_m * 100.0 + height_cm, 1),
                        round(proj_pitch, 1), round(proj_yaw, 1), 0.0,
                        round(sx_d, 1), round(sy_d, 1), round(sz_d, 1),
                    ])
                    # Also tuck a subtle mossy root mound right against the base of 45% of hero trunks!
                    if trng.random() < 0.45:
                        ang = math.radians(proj_yaw + 180.0)
                        mx = tx_m + math.cos(ang) * 0.65 * tsc
                        my = ty_m + math.sin(ang) * 0.65 * tsc
                        mh, mgx, mgy = sample_ground(mx, my)
                        mp, mr = slope_angles(proj_yaw, mgx, mgy, align=0.70)
                        ms = float(trng.uniform(0.70, 1.15)) * tsc
                        insts.setdefault("MossMound_A", []).append(
                            [round(mx * 100.0, 1), round(my * 100.0, 1), round(mh * 100.0 - 8.0, 1),
                             round(proj_yaw, 1), round(mp, 1), round(mr, 1),
                             round(ms, 3), round(ms * 0.82, 3), round(ms * 0.34, 3)]
                        )

            if insts or decals:
                tiles[key] = {"instances": insts, "decals": decals}

    return tiles


def main() -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    canyon_merged = CANYONS / "merged.r16"
    heights_path = canyon_merged if canyon_merged.exists() else (RIVERS / "merged.r16")
    cliff_mask_path = CANYONS / "cliff_mask.npy"
    cliff_mask = np.load(cliff_mask_path) if cliff_mask_path.exists() else None
    field_path = RIVERS / "field.bin"
    riverbed_path = RIVERS / "T_BigHoleRiverbed.png"
    water_z_path = RIVERS / "T_BigHoleWaterZ.png"
    relief_path = ROOT / "Highlands/relief.json"
    vistas_path = ROOT / "Vistas/vistas.json"

    z = np.fromfile(heights_path, "<u2").reshape(N, N).astype(np.float32) * DZ
    water_records = np.fromfile(field_path, RECORD)
    riverbed_rgba = np.array(Image.open(riverbed_path))
    wz_u16 = np.array(Image.open(water_z_path), dtype=np.float32)[:N, :N]
    water_z_m = WATER_Z_MIN_M + (wz_u16 / 65535.0) * WATER_Z_RANGE_M
    relief = json.loads(relief_path.read_text())
    vistas_meta = json.loads(vistas_path.read_text()) if vistas_path.exists() else None

    rng = np.random.default_rng(SEED)
    hab = compute_montana_habitat(z, water_records, riverbed_rgba, water_z_m, relief, vistas_meta, rng, cliff_mask)

    biomes_path = OUT / "T_BigHoleBiomes.png"
    Image.fromarray(hab["biomes_rgb"]).save(biomes_path)

    tiles: Dict[str, List[object]] = {}
    species_counts = np.zeros(NUM_SPECIES, dtype=np.int64)
    hero_trunks_by_2km: Dict[str, List[Tuple[float, float, float, float, int]]] = {}

    for j in range(32):
        for i in range(32):
            pts, hero_trunks = sample_woodland_tile(
                z, hab, (i - 16) * 1000.0, (j - 16) * 1000.0,
                np.random.default_rng([SEED, i, j]),
            )
            if not len(pts):
                continue
            species_counts += np.bincount(pts[:, 6].astype(np.int32), minlength=NUM_SPECIES)
            key = f"{j:02}_{i:02}"
            bin_path = OUT / f"{key}.bin"
            pts.tofile(bin_path)
            tiles[key] = [int(len(pts)), sha(bin_path)]
            if hero_trunks:
                k2 = f"{j // 2:02}_{i // 2:02}"
                hero_trunks_by_2km.setdefault(k2, []).extend(hero_trunks)

    detail_tiles = generate_forest_details(z, hab, hero_trunks_by_2km, SEED)
    details_path = OUT / "forest_details.json"
    details_path.write_text(json.dumps(detail_tiles))

    detail_counts: Dict[str, int] = {}
    total_decals = 0
    for td in detail_tiles.values():
        for bk, rows in td["instances"].items():
            grp = bk.split("_")[0]
            detail_counts[grp] = detail_counts.get(grp, 0) + len(rows)
        total_decals += len(td["decals"])

    can = hab["canopy"]
    hills_mask = (z > 865.0) & (z < 1550.0) & (hab["grade"] < 0.58) & (~hab["no_tree"]) & hab["dry_tree"]
    species_summary = {TREE_SPECS[idx][0]: int(species_counts[idx]) for idx in range(NUM_SPECIES)}
    group_summary = {
        "Pine": int(species_counts[0:4].sum()),
        "Spruce": int(species_counts[4:8].sum()),
        "WesternLarch": int(species_counts[8:11].sum()),
        "BlackAlder": int(species_counts[11:15].sum()),
        "QuakingAspen": int(species_counts[15:18].sum()),
        "DeadPineSnag": int(species_counts[18:21].sum()),
    }

    manifest = dict(
        seed=SEED,
        species=[
            dict(name=s[0], mesh=s[1], materials={str(k): v for k, v in s[2].items()}, cull_end_cm=s[3])
            for s in TREE_SPECS
        ],
        tiles=tiles,
        woodland_tile_count=len(tiles),
        total_tree_candidates=int(species_counts.sum()),
        species_counts=species_summary,
        group_counts=group_summary,
        open_ground_frac=round(float((can == 0).mean()), 4),
        forested_frac=round(float((can > 0.04).mean()), 4),
        hills_forested_frac=round(float((can[hills_mask] > 0.04).mean()), 4) if hills_mask.any() else 0.0,
        detail_tile_count=len(detail_tiles),
        detail_counts=detail_counts,
        total_detail_instances=int(sum(detail_counts.values())),
        total_moss_decals=int(total_decals),
        heights_hash=sha(heights_path),
        field_hash=sha(field_path),
        biomes_hash=sha(biomes_path),
        details_hash=sha(details_path),
    )
    (OUT / "montana_forest.json").write_text(json.dumps(manifest, indent=2))
    print(json.dumps({k: v for k, v in manifest.items() if k not in ("tiles", "species")}, indent=2))


if __name__ == "__main__":
    main()
