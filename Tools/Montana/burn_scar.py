"""Generate 15%-area Montana Post-Wildfire Burn Scar biome on L_BigHole_32km.

Creates a seamless, organically fingered post-wildfire conifer burn scar occupying
EXACTLY 15.0% of the playable interior area (excluding the outer boundary mountain
perimeter computed by `valley.reachable`), matching Montana lodgepole-pine burn scars:
- Dense standing charred, peeling-bark (black/ochre), and weathered silver-grey conifer snags
- Crisp reddish-brown gravelly mineral forest soil + matte dark charcoal-ash humus pockets
- Lush regenerating green undergrowth + billowing pink-magenta Fireweed (Chamaenerion
  angustifolium) carpets + white & yellow companion wildflowers
- Fallen charred logs, bleached creekside fallen timber, jagged blackened stubs, and lush
  regenerating green riparian shrubs along mountain streams
- Wide (~900 m) multi-scale mosaic transition belt with seamless blending into surrounding
  healthy green Montana forest (soil, trees, flowers, grass, fallen timber, and riverbanks).

Outputs into `Saved/Montana/Valley/BurnScar/` without modifying unrelated tiles or landmarks
(PlayerStart, Vistas, Falls, Confluence, river water surfaces, or boundary mountains).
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

import valley
from forest import HALF, N, ROOT, STEP, clip, surface
from highlands import DZ
from montana_forest import (
    CANYONS,
    RIVERS,
    SCALE_TRIANGULAR as BASE_SCALE_TRIANGULAR,
    SEED as FOREST_SEED,
    TREE_SPECS as BASE_TREE_SPECS,
    compute_montana_habitat,
)
from river_field import RECORD
from rivers import CONFLUENCE_VERTEX, PLAYER_START_M, WATER_Z_MIN_M, WATER_Z_RANGE_M, _SpatialPoisson

OUT = ROOT / "BurnScar"
WOOD_OUT = OUT / "woodland"

BURN_SEED = 20270101
TARGET_PLAYABLE_FRACTION = 0.15

# Geographic anchor in the scenic NW / West-Central creek & foothill drainage:
# - Rich network of shallow rocky mountain streams & climbing forested ridges
# - 100% inside playable interior (excluding outer boundary mountains)
# - Well clear (> 2.8 km) of PlayerStart, Vistas/Falls, and Confluence C++ test vertex
BURN_CENTER_M = (-6850.0, -4850.0)
BURN_AXIS_DEG = -28.0  # Montana WSW->ENE prevailing Chinook wildfire wind axis
TRANSITION_WIDTH_M = 880.0

# 9 dedicated burnt standing conifer snag slots appended cleanly after the 21 green species (indices 21..29)
# Each entry: (slot_name, mesh_path, mat_overrides_dict, cull_end_cm, sink_cm, base_radius_cm)
BURN_TREE_SPECS: List[Tuple[str, str, Dict[int, str], int, float, float]] = [
    # 21..22: Tall 18.9m ultra-slender pointed conifer spires (signature silhouette of Montana burn hillsides!)
    ("BurntSpire_HeavyChar_A", "/Game/Environment/Montana/Trees/SM_Montana_BurntSpire_A",
     {0: "/Game/Environment/Montana/BurnScar/MI_Montana_BurntSpire_HeavyChar"}, 190000, 14.0, 155.0),
    ("BurntSpire_SilverChar_A", "/Game/Environment/Montana/Trees/SM_Montana_BurntSpire_A",
     {0: "/Game/Environment/Montana/BurnScar/MI_Montana_BurntSpire_SilverChar"}, 195000, 14.0, 155.0),

    # 23..24: Slender 14.7m broken-top conifer spires
    ("BurntSpire_HeavyChar_B", "/Game/Environment/Montana/Trees/SM_Montana_BurntSpire_B",
     {0: "/Game/Environment/Montana/BurnScar/MI_Montana_BurntSpire_HeavyChar"}, 155000, 12.0, 145.0),
    ("BurntSpire_SilverChar_B", "/Game/Environment/Montana/Trees/SM_Montana_BurntSpire_B",
     {0: "/Game/Environment/Montana/BurnScar/MI_Montana_BurntSpire_SilverChar"}, 160000, 12.0, 145.0),

    # 25..26: Straight tall 23.2m peeling-bark & deeply charred pine trunks (signature close-up burn trunks!)
    ("BurntPine_Peeling_B", "/Game/Environment/Montana/Trees/SM_Montana_DeadPine_B",
     {0: "/Game/Environment/Montana/BurnScar/MI_Montana_BurntSnag_PeelingChar",
      1: "/Game/Environment/Montana/BurnScar/MI_Montana_BurntBarkPlates_Char",
      2: "/Game/Environment/Montana/BurnScar/MI_Montana_BurntBranch_Char"}, 195000, 22.0, 165.0),
    ("BurntPine_HeavyChar_B", "/Game/Environment/Montana/Trees/SM_Montana_DeadPine_B",
     {0: "/Game/Environment/Montana/BurnScar/MI_Montana_BurntSnag_HeavyChar",
      1: "/Game/Environment/Montana/BurnScar/MI_Montana_BurntBarkPlates_Char",
      2: "/Game/Environment/Montana/BurnScar/MI_Montana_BurntBranch_Char"}, 195000, 22.0, 165.0),

    # 27: Straight 19.2m peeling-bark snag with sparse skeletal upper limbs
    ("BurntPine_Peeling_C", "/Game/Environment/Montana/Trees/SM_Montana_DeadPine_C",
     {0: "/Game/Environment/Montana/BurnScar/MI_Montana_BurntSnag_PeelingChar",
      1: "/Game/Environment/Montana/BurnScar/MI_Montana_BurntBarkPlates_Char",
      2: "/Game/Environment/Montana/BurnScar/MI_Montana_BurntBranch_Char"}, 170000, 16.0, 160.0),

    # 28: Slender 13.4m weathered silver-grey snag with charred root collar
    ("BurntPine_Silver_D", "/Game/Environment/Montana/Trees/SM_Montana_DeadPine_D",
     {0: "/Game/Environment/Montana/BurnScar/MI_Montana_BurntSnag_SilverChar",
      1: "/Game/Environment/Montana/BurnScar/MI_Montana_BurntBarkPlates_Weathered",
      2: "/Game/Environment/Montana/BurnScar/MI_Montana_BurntBranch_Silver"}, 135000, 12.0, 140.0),

    # 29: Tall 23.5m veteran branched charred snag (landmark skyline silhouettes)
    ("BurntPine_Charred_A", "/Game/Environment/Montana/Trees/SM_Montana_DeadPine_A",
     {0: "/Game/Environment/Montana/BurnScar/MI_Montana_BurntSnag_PeelingChar",
      1: "/Game/Environment/Montana/BurnScar/MI_Montana_BurntBarkPlates_Char",
      2: "/Game/Environment/Montana/BurnScar/MI_Montana_BurntBranch_Char"}, 190000, 16.0, 185.0),
]

ALL_TREE_SPECS = BASE_TREE_SPECS + BURN_TREE_SPECS
NUM_ALL_SPECIES = len(ALL_TREE_SPECS)

BURN_SCALE_TRIANGULAR: List[Tuple[float, float, float]] = [
    (0.76, 1.02, 1.32),  # BurntSpire_HeavyChar_A (14..25m spires)
    (0.78, 1.06, 1.36),  # BurntSpire_SilverChar_A
    (0.72, 0.96, 1.24),  # BurntSpire_HeavyChar_B (11..18m spires)
    (0.74, 0.98, 1.28),  # BurntSpire_SilverChar_B
    (0.62, 0.82, 1.06),  # BurntPine_Peeling_B (14..24m straight trunks)
    (0.60, 0.80, 1.04),  # BurntPine_HeavyChar_B
    (0.64, 0.86, 1.10),  # BurntPine_Peeling_C (12..21m)
    (0.70, 0.94, 1.22),  # BurntPine_Silver_D (9..16m)
    (0.60, 0.78, 1.00),  # BurntPine_Charred_A (14..23m veteran)
]
ALL_SCALE_TRIANGULAR = BASE_SCALE_TRIANGULAR + BURN_SCALE_TRIANGULAR
ALL_SINK_CM = np.array([s[4] for s in ALL_TREE_SPECS], dtype=np.float32)
ALL_BASE_RADIUS_CM = np.array([s[5] for s in ALL_TREE_SPECS], dtype=np.float32)


def sha(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def _smootherstep(x: np.ndarray) -> np.ndarray:
    t = np.clip(x, 0.0, 1.0)
    return (t * t * t * (t * (t * 6.0 - 15.0) + 10.0)).astype(np.float32)


def _fbm_fast(rng: np.random.Generator, scales: List[Tuple[float, float]], grid_m: int = 1024) -> np.ndarray:
    """Fast smooth multi-scale cubic fBM on `grid_m^2` upsampled bilinearly to `(N, N)`."""
    acc = np.zeros((grid_m, grid_m), dtype=np.float32)
    for wl, w in scales:
        k = max(6, round(32000.0 / wl))
        acc += ndi.zoom(rng.standard_normal((k, k), dtype=np.float32), grid_m / k, order=3) * np.float32(w)
    return ndi.zoom(acc, N / grid_m, order=1).astype(np.float32)


def compute_burn_scar_fields(
    z: np.ndarray,
    wet: np.ndarray,
    riverbed_rgba: np.ndarray,
    water_z_m: np.ndarray,
    canopy: np.ndarray,
    grade: np.ndarray,
    cliff_mask: np.ndarray | None = None,
    target_fraction: float = TARGET_PLAYABLE_FRACTION,
    seed: int = BURN_SEED,
) -> Dict[str, np.ndarray | float]:
    """Compute exact 15%-area organic wildfire burn mask and RGBA mask channels.

    Playable interior area is defined strictly by `valley.reachable(z, STEP)` — the exact
    interior bounded by the impassable perimeter mountain ridge (`~858.3 km2` out of `1024 km2`).
    """
    inside_cells = valley.reachable(z, STEP)  # (N-1, N-1)
    inside_full = np.zeros((N, N), dtype=bool)
    inside_full[:-1, :-1] = inside_cells
    dist_boundary = ndi.distance_transform_edt(inside_full).astype(np.float32) * STEP
    dist_water = ndi.distance_transform_edt(~wet).astype(np.float32) * STEP

    y_idx, x_idx = np.ogrid[:N, :N]
    xm = (x_idx - HALF) * STEP
    ym = (y_idx - HALF) * STEP

    rng = np.random.default_rng(seed)
    warp_x = _fbm_fast(rng, [(4900.0, 1380.0), (1950.0, 580.0), (790.0, 240.0), (310.0, 95.0)])
    warp_y = _fbm_fast(rng, [(4700.0, 1380.0), (1880.0, 580.0), (740.0, 240.0), (295.0, 95.0)])
    edge_noise = _fbm_fast(rng, [(2700.0, 0.42), (1120.0, 0.30), (470.0, 0.18), (190.0, 0.10)])
    ash_noise = _fbm_fast(rng, [(1400.0, 0.42), (520.0, 0.30), (195.0, 0.18), (78.0, 0.10)])
    bloom_noise = _fbm_fast(rng, [(1150.0, 0.38), (430.0, 0.30), (165.0, 0.20), (68.0, 0.12)])
    snag_mosaic = _fbm_fast(rng, [(760.0, 0.50), (290.0, 0.32), (115.0, 0.18)])

    cx, cy = BURN_CENTER_M
    th = math.radians(BURN_AXIS_DEG)
    dx = (xm + warp_x) - cx
    dy = (ym + warp_y) - cy
    u_rot = dx * math.cos(th) + dy * math.sin(th)
    v_rot = -dx * math.sin(th) + dy * math.cos(th)

    # Topographic fire behavior: dry sunlit ridges burn readily; wide wet bottoms slightly resist
    topo_bias = np.clip((z - 940.0) * 1.25, -200.0, 300.0) - np.exp(-dist_water / 45.0) * 95.0
    raw_dist = np.hypot(u_rot / 1.24, v_rot / 0.92) + edge_noise * 650.0 - topo_bias

    # Keep 100% cleanly inside the playable interior (do not spill onto outer boundary mountain walls)
    boundary_push = np.clip((580.0 - dist_boundary) / 580.0, 0.0, 1.0) * 3600.0
    # Strict safety buffer protecting PlayerStart, Vistas/Spring/Falls, and Confluence C++ test vertex
    d_start = np.hypot(xm - PLAYER_START_M[0], ym - PLAYER_START_M[1])
    d_vistas = np.hypot(xm - 3500.0, ym + 980.0)
    ci, cj = CONFLUENCE_VERTEX
    d_conf = np.hypot(xm - (ci - HALF) * STEP, ym - (cj - HALF) * STEP)
    d_protected = np.minimum(np.minimum(d_start, d_vistas), d_conf)
    landmark_push = np.clip((3200.0 - d_protected) / 1000.0, 0.0, 1.0) * 5500.0

    field = (raw_dist + boundary_push + landmark_push).astype(np.float32)

    # Ensure ONE coherent organic main burn scar (no stray micro-speckles disconnected across the valley)
    def evaluate_burn(radius_m: float) -> np.ndarray:
        t = (radius_m - field) / TRANSITION_WIDTH_M + 0.5
        b = _smootherstep(t)
        # Keep only the primary connected wildfire basin (anything above 0.005 connected to anchor)
        active = b > 0.005
        labels, n_comp = ndi.label(active)
        if n_comp > 1:
            ax = int(round(cx / STEP + HALF))
            ay = int(round(cy / STEP + HALF))
            main_lbl = int(labels[ay, ax])
            if main_lbl == 0:
                # Fallback to largest component
                sizes = np.bincount(labels.ravel())
                sizes[0] = 0
                main_lbl = int(np.argmax(sizes))
            b = np.where(labels == main_lbl, b, 0.0).astype(np.float32)
        b *= np.clip(dist_boundary / 200.0, 0.0, 1.0)
        b[~inside_full] = 0.0
        return b

    # Exact binary search for `area(burn >= 0.5 inside playable) / area(playable) == target_fraction`
    lo, hi = 2800.0, 11500.0
    for _ in range(32):
        mid = 0.5 * (lo + hi)
        frac = float((evaluate_burn(mid)[inside_full] >= 0.5).mean())
        if frac < target_fraction:
            lo = mid
        else:
            hi = mid

    radius_m = 0.5 * (lo + hi)
    burn = evaluate_burn(radius_m)

    # Channel G: Ash & charcoal soil severity (0 outside burn; 0.20..0.95 inside burn)
    # Higher under dense former timber and slopes, softer on open gravelly paths & creek flats
    ash_raw = clip(0.48 + 0.34 * canopy + 0.36 * ash_noise - 0.28 * np.exp(-dist_water / 32.0))
    ash = (burn * ash_raw).astype(np.float32)

    # Channel B: Post-fire Pink-Magenta Fireweed (Chamaenerion angustifolium) bloom density
    # Thrives on sunlit burnt hillsides & creekside terraces; cleared from wet channels, point bars, cliffs
    corridor_gate = riverbed_rgba[:N, :N, 0].astype(np.float32) / 255.0
    point_bar = riverbed_rgba[:N, :N, 1].astype(np.float32) / 255.0
    haw = (z - water_z_m).astype(np.float32)
    wet_clear = wet | ((point_bar > 0.22) & (haw < 0.85)) | ((haw < 0.14) & (corridor_gate > 0.40))
    if cliff_mask is not None:
        wet_clear = wet_clear | cliff_mask
    keep_flora = clip(1.0 - ndi.gaussian_filter(wet_clear.astype(np.float32), sigma=0.55))
    keep_flora[wet] = 0.0

    # Organic billowing carpets of fireweed (high in sunlit burn interior & terraces, softer on rocky/steep scree)
    slope_ok = clip((0.58 - grade) / 0.26)
    elev_ok = clip((1580.0 - z) / 240.0)
    terrace_bonus = 0.22 * np.exp(-np.maximum(0.0, dist_water - 8.0) / 38.0)
    bloom_pattern = clip(0.68 + 0.36 * bloom_noise + terrace_bonus - 0.22 * clip(ash_noise - 0.35))
    # Smoothly ramps in across the outer transition belt so pioneer fireweed leads into the burn!
    fireweed = (_smootherstep((burn - 0.02) / 0.72) * bloom_pattern * slope_ok * elev_ok * keep_flora).astype(np.float32)

    mask_rgb = np.zeros((4096, 4096, 3), dtype=np.uint8)
    mask_rgb[:N, :N, 0] = np.rint(clip(burn) * 255.0).astype(np.uint8)
    mask_rgb[:N, :N, 1] = np.rint(clip(ash) * 255.0).astype(np.uint8)
    mask_rgb[:N, :N, 2] = np.rint(clip(fireweed) * 255.0).astype(np.uint8)
    assert not mask_rgb[:N, :N, 2][wet].any(), "Fireweed mask leaked onto wet river cells!"

    playable_km2 = float(inside_cells.mean() * 1024.0)
    bin_frac = float((burn[inside_full] >= 0.5).mean())
    int_frac = float(burn[inside_full].mean())
    core_frac = float((burn[inside_full] >= 0.85).mean())
    trans_frac = float(((burn[inside_full] > 0.02) & (burn[inside_full] < 0.85)).mean())

    return dict(
        inside_full=inside_full,
        dist_water=dist_water,
        burn=burn,
        ash=ash,
        fireweed=fireweed,
        snag_mosaic=snag_mosaic,
        mask_rgb=mask_rgb,
        radius_m=float(radius_m),
        playable_km2=playable_km2,
        burn_ge50_km2=bin_frac * playable_km2,
        burn_ge50_frac=bin_frac,
        burn_integral_km2=int_frac * playable_km2,
        burn_integral_frac=int_frac,
        burn_core_km2=core_frac * playable_km2,
        transition_belt_km2=trans_frac * playable_km2,
        min_dist_protected_m=float(d_protected[burn > 0.02].min()),
    )


def sample_burn_woodland_tile(
    z: np.ndarray,
    hab: Dict[str, np.ndarray],
    burn_fields: Dict[str, np.ndarray | float],
    tx: float,
    ty: float,
    rng: np.random.Generator,
) -> Tuple[np.ndarray, List[Tuple[float, float, float, float, int]]]:
    """Generate deterministic 28-byte `<7f4` tree points for a 1x1 km tile overlapping the burn scar.

    Seamlessly blends healthy green Montana trees (kinds 0..20) into standing burnt conifer snags
    (kinds 21..29) across the wide mosaic transition belt, with slightly denser slender snag
    pole-timber rhythm inside the burn core and natural surviving riparian refugia along creeks.
    """
    n = 112  # ~8.9 m base cell -> supports rhythmic dense lodgepole snag groves while staying fast
    a, b = np.meshgrid(np.arange(n, dtype=np.float32), np.arange(n, dtype=np.float32))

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
    b_val = burn_fields["burn"][iy, ix]

    # Match surrounding forest density outside burn; allow authentic dense vertical snag stands in burn core
    base_prob = c_val * (0.56 + 0.36 * d_val)
    # Slightly enhance hillside snag coverage inside the burn so slopes look authentically pole-forested
    burn_boost = b_val * (0.14 + 0.16 * clip((hab["grade"][iy, ix] - 0.04) / 0.18)) * (c_val > 0.03)
    keep_prob = np.clip(base_prob + burn_boost, 0.0, 0.94)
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
    bk = b_val[keep]
    ashk = burn_fields["ash"][iyk, ixk]
    mosaick = burn_fields["snag_mosaic"][iyk, ixk]
    dwk = burn_fields["dist_water"][iyk, ixk]

    # --- 1. Sample base green Montana species (identical ecology to montana_forest.py) ---
    w_pine = hab["pine_w"][iyk, ixk]
    w_spruce = hab["spruce_w"][iyk, ixk]
    w_larch = hab["larch_w"][iyk, ixk]
    w_alder = hab["alder_w"][iyk, ixk]
    w_aspen = hab["aspen_w"][iyk, ixk]
    og = hab["old_growth"][iyk, ixk]
    w_dead = (0.015 + 0.075 * og * og) * (w_pine + w_spruce + 0.20)

    w_stack = np.vstack((w_pine, w_spruce, w_larch, w_alder, w_aspen, w_dead))
    w_sum = np.maximum(1e-5, w_stack.sum(axis=0))
    cdf = np.cumsum(w_stack / w_sum, axis=0)
    group = np.argmax(rng.random(count)[None, :] < cdf, axis=0)

    r_var = rng.random(count)
    kind = np.zeros(count, dtype=np.int32)

    m0 = group == 0
    if m0.any():
        rv, og0 = r_var[m0], og[m0]
        p_a = 0.24 + 0.16 * og0
        p_b = p_a + 0.24 + 0.14 * og0
        p_c = p_b + 0.24
        kind[m0] = np.where(rv < p_a, 0, np.where(rv < p_b, 1, np.where(rv < p_c, 2, 3)))
    m1 = group == 1
    if m1.any():
        rv, og1 = r_var[m1], og[m1]
        p_a = 0.22 + 0.16 * og1
        p_b = p_a + 0.28 + 0.10 * og1
        p_c = p_b + 0.26
        kind[m1] = np.where(rv < p_a, 4, np.where(rv < p_b, 5, np.where(rv < p_c, 6, 7)))
    m2 = group == 2
    if m2.any():
        rv = r_var[m2]
        kind[m2] = np.where(rv < 0.42, 8, np.where(rv < 0.80, 9, 10))
    m3 = group == 3
    if m3.any():
        rv = r_var[m3]
        kind[m3] = np.where(rv < 0.28, 11, np.where(rv < 0.56, 12, np.where(rv < 0.80, 13, 14)))
    m4 = group == 4
    if m4.any():
        rv = r_var[m4]
        kind[m4] = np.where(rv < 0.40, 15, np.where(rv < 0.76, 16, 17))
    m5 = group == 5
    if m5.any():
        rv = r_var[m5]
        kind[m5] = np.where(rv < 0.38, 18, np.where(rv < 0.74, 19, 20))

    # --- 2. Seamless Wildfire Mortality Transition -> Burnt Standing Conifer Snags (kinds 21..29) ---
    # Damp creek margins retain slightly more surviving green alders/spruces (refugia!),
    # while ridges and dry slopes burn intensely into 95%+ standing charred & silver snags!
    creek_refugia = np.exp(-dwk / 24.0) * 0.20
    # Smooth mosaic burn mortality probability: 0.0 when bk==0, smooth S-curve across transition, ~0.95 in core
    p_burnt = _smootherstep((bk - 0.015) / 0.86) * np.clip(0.96 + 0.14 * mosaick - creek_refugia, 0.72, 0.985)
    p_burnt = np.where(bk <= 0.01, 0.0, p_burnt)
    is_burnt = rng.random(count) < p_burnt

    if is_burnt.any():
        nb = int(is_burnt.sum())
        rb = rng.random(nb)
        # Higher ash severity -> more heavily charred black/peeling trunks; lower -> more silver-grey snags!
        char_bias = np.clip(0.35 + 0.48 * ashk[is_burnt] + 0.18 * mosaick[is_burnt], 0.15, 0.85)
        # Species mix calibrated directly to reference photos 1 & 2:
        # ~44% tall ultra-slender conifer spires (21..24: Silver + HeavyChar) — Image 1 skyline & hillsides!
        # ~36% straight peeling-bark & deeply charred pine trunks (25..27) — Image 2 foreground trunks!
        # ~13% slender shorter weathered silver-char snags (28)
        # ~7%  tall veteran branched charred snags (29)
        b_kind = np.empty(nb, dtype=np.int32)
        for idx_b in range(nb):
            r = float(rb[idx_b])
            cb = float(char_bias[idx_b])
            if r < 0.26:
                b_kind[idx_b] = 21 if (r / 0.26) < cb else 22  # Tall Spire A (HeavyChar vs SilverChar)
            elif r < 0.44:
                b_kind[idx_b] = 23 if ((r - 0.26) / 0.18) < cb else 24  # Mid Spire B
            elif r < 0.66:
                b_kind[idx_b] = 25  # Straight tall Peeling-Bark Black/Ochre trunk (Image 2 hero!)
            elif r < 0.75:
                b_kind[idx_b] = 26  # Straight tall Heavy-Charred Black trunk
            elif r < 0.85:
                b_kind[idx_b] = 27  # 19m Peeling-Bark snag C
            elif r < 0.94:
                b_kind[idx_b] = 28  # 13m Slender Silver-Char snag D
            else:
                b_kind[idx_b] = 29  # 23m Branched Charred Veteran snag A
        kind[is_burnt] = b_kind

    scale = np.empty(count, dtype=np.float32)
    for k_idx, (lo_s, md_s, hi_s) in enumerate(ALL_SCALE_TRIANGULAR):
        mk = kind == k_idx
        if mk.any():
            scale[mk] = rng.triangular(lo_s, md_s, hi_s, int(mk.sum())).astype(np.float32)

    radius = np.clip(ALL_BASE_RADIUS_CM[kind] * scale * rng.uniform(0.84, 1.14, count), 115.0, 390.0).astype(np.float32)
    z_cm = (hk * 100.0 - (ALL_SINK_CM[kind] + 46.0 * gk) * scale).astype(np.float32)
    yaw = rng.uniform(-180.0, 180.0, count).astype(np.float32)

    points = np.column_stack((xk * 100.0, yk * 100.0, z_cm, yaw, scale, radius, kind.astype(np.float32))).astype("<f4")
    rng.shuffle(points)

    # Keep hero trunk moss anchors ONLY for surviving green trees (burn < 0.35)
    hero_trunks: List[Tuple[float, float, float, float, int]] = []
    if float(bk.min()) < 0.35:
        hero_poisson = _SpatialPoisson(70.0)
        for idx in range(len(points)):
            k_int = int(points[idx, 6])
            if k_int not in (0, 1, 4, 5, 8, 11, 14):
                continue
            cx_m, cy_m = float(points[idx, 0]) * 0.01, float(points[idx, 1]) * 0.01
            ii = max(0, min(N - 1, int(round(cx_m / STEP + HALF))))
            jj = max(0, min(N - 1, int(round(cy_m / STEP + HALF))))
            if float(burn_fields["burn"][jj, ii]) > 0.35:
                continue
            if hero_poisson.try_insert(cx_m, cy_m, 75.0):
                hero_trunks.append((cx_m, cy_m, float(points[idx, 2]) * 0.01, float(points[idx, 4]), k_int))
                if len(hero_trunks) >= 12:
                    break

    return points, hero_trunks


def generate_burn_details(
    z: np.ndarray,
    hab: Dict[str, np.ndarray],
    burn_fields: Dict[str, np.ndarray | float],
    hero_trunks_by_2km: Dict[str, List[Tuple[float, float, float, float, int]]],
    rng_seed: int,
) -> Dict[str, Dict[str, object]]:
    """Generate 2x2 km ForestDetail tiles ONLY for blocks overlapping the burn scar + transition belt.

    Inside the burn scar:
    - Criss-crossing charred fallen logs (`BurnLogChar_01/02`)
    - Sun-bleached fallen trunks across creek gravel banks & terraces (`BurnLogBleached_01/02`) — Image 1!
    - Tall jagged blackened broken snag stubs & charred stumps (`BurnStump_1..10`) — Image 1 & 2!
    - Dense charred & scorched broken branches (`BurnBranch_A..E`) — Image 2!
    - Lush bright-green regenerating pioneer shrubs especially along creek banks (`LushBush_A..D`) — Image 1!
    - Smoothly blends back into mossy green forest details across the ~900 m ecotone!
    """
    canopy = hab["canopy"]
    grade = hab["grade"]
    gx_arr = hab["gx"]
    gy_arr = hab["gy"]
    moisture = hab["moisture"]
    old_growth = hab["old_growth"]
    no_detail = hab["no_detail"]
    dry_tree = hab["dry_tree"]
    wet = hab["wet"]
    burn = burn_fields["burn"]
    dist_water = burn_fields["dist_water"]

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
        rad = math.radians(yaw_deg)
        fwd_slope = gx_v * math.cos(rad) + gy_v * math.sin(rad)
        right_slope = -gx_v * math.sin(rad) + gy_v * math.cos(rad)
        return math.degrees(math.atan(fwd_slope)) * align, -math.degrees(math.atan(right_slope)) * align

    stump_scales = {
        1: (0.95, 1.35, 1.95),   # Tall jagged blackened broken snag stub (2.0..4.1m!)
        2: (1.40, 1.75, 2.15),
        3: (1.05, 1.32, 1.65),
        4: (0.98, 1.24, 1.55),
        5: (0.96, 1.22, 1.52),
        6: (1.00, 1.24, 1.55),
        7: (0.95, 1.38, 2.05),   # Tall jagged blackened broken trunk stub (2.2..4.7m!)
        8: (1.00, 1.25, 1.55),
        9: (1.60, 1.95, 2.40),
        10: (1.15, 1.42, 1.75),
    }

    for tj in range(16):
        y0_m = (tj - 8) * 2000.0
        for ti in range(16):
            x0_m = (ti - 8) * 2000.0
            i0 = max(0, int((x0_m / STEP) + HALF))
            i1 = min(N, int(((x0_m + 2000.0) / STEP) + HALF))
            j0 = max(0, int((y0_m / STEP) + HALF))
            j1 = min(N, int(((y0_m + 2000.0) / STEP) + HALF))
            if float(burn[j0:j1, i0:i1].max()) <= 0.005:
                continue

            key = f"{tj:02}_{ti:02}"
            trng = np.random.default_rng([rng_seed, 7411, tj, ti])
            insts: Dict[str, List[List[float]]] = {}
            decals: List[List[float]] = []

            poisson_big = _SpatialPoisson(7.0)
            poisson_med = _SpatialPoisson(2.8)
            poisson_small = _SpatialPoisson(1.6)

            def valid_spot(xm: float, ym: float, min_can: float = 0.14, max_grade: float = 0.48, allow_bank: bool = False) -> Tuple[bool, int, int]:
                if xm < -15850.0 or xm > 15850.0 or ym < -15850.0 or ym > 15850.0:
                    return False, 0, 0
                ii = max(0, min(N - 1, int(round(xm / STEP + HALF))))
                jj = max(0, min(N - 1, int(round(ym / STEP + HALF))))
                if no_detail[jj, ii] or wet[jj, ii]:
                    return False, ii, jj
                if not allow_bank and not dry_tree[jj, ii]:
                    return False, ii, jj
                if float(grade[jj, ii]) > max_grade:
                    return False, ii, jj
                if not allow_bank and float(canopy[jj, ii]) < min_can:
                    return False, ii, jj
                return True, ii, jj

            # 1. Charred Broken Snag Stubs & Stumps (+ green mossy stumps outside burn edge)
            n_stump_tries = 1080
            xs = x0_m + trng.uniform(12.0, 1988.0, n_stump_tries)
            ys = y0_m + trng.uniform(12.0, 1988.0, n_stump_tries)
            for xm, ym in zip(xs, ys):
                ok, ii, jj = valid_spot(float(xm), float(ym), min_can=0.16, max_grade=0.46)
                if not ok:
                    continue
                bv = float(burn[jj, ii])
                og_v = float(old_growth[jj, ii])
                # More jagged broken burnt stubs inside burn scar!
                if trng.random() > (0.22 + 0.36 * og_v + 0.24 * bv):
                    continue
                if not poisson_big.try_insert(float(xm), float(ym), float(trng.uniform(7.5, 15.0))):
                    continue

                h, gxv, gyv = sample_ground(float(xm), float(ym))
                is_burnt_prop = trng.random() < bv
                if is_burnt_prop and trng.random() < 0.42:
                    # Emphasize tall jagged blackened broken tree stubs (Stump_1 & Stump_7) like Image 1!
                    stump_id = 1 if trng.random() < 0.5 else 7
                else:
                    stump_id = int(trng.integers(1, 11))
                lo_s, md_s, hi_s = stump_scales[stump_id]
                if not is_burnt_prop and stump_id in (1, 7):
                    lo_s, md_s, hi_s = 0.76, 0.96, 1.18
                sc = float(trng.triangular(lo_s, md_s, hi_s))
                yaw = float(trng.uniform(-180.0, 180.0))
                pitch, roll = slope_angles(yaw, gxv, gyv, align=0.28)
                z_cm = h * 100.0 - (3.0 + 22.0 * float(grade[jj, ii])) * sc
                prefix_s = "BurnStump" if is_burnt_prop else "Stump"
                insts.setdefault(f"{prefix_s}_{stump_id}", []).append([
                    round(float(xm) * 100.0, 1), round(float(ym) * 100.0, 1), round(z_cm, 1),
                    round(yaw, 1), round(pitch, 1), round(roll, 1),
                    round(sc, 3), round(sc * float(trng.uniform(0.92, 1.08)), 3), round(sc * float(trng.uniform(0.92, 1.14)), 3),
                ])

                # Scattered charred/normal broken branches around stump
                n_br = int(trng.integers(2, 5)) if is_burnt_prop else int(trng.integers(1, 3))
                for _ in range(n_br):
                    ang = float(trng.uniform(0.0, 2.0 * math.pi))
                    rad_m = float(trng.uniform(0.9, 4.4))
                    bx, by = float(xm) + math.cos(ang) * rad_m, float(ym) + math.sin(ang) * rad_m
                    if poisson_small.try_insert(bx, by, 1.0):
                        bh, bgx, bgy = sample_ground(bx, by)
                        byaw = float(trng.uniform(-180.0, 180.0))
                        bp, br = slope_angles(byaw, bgx, bgy, align=0.90)
                        bsc = float(trng.uniform(0.55, 1.40))
                        b_pre = "BurnBranch" if is_burnt_prop else "Branch"
                        bbk = f"{b_pre}_{'ABCDE'[int(trng.integers(0, 5))]}"
                        insts.setdefault(bbk, []).append([
                            round(bx * 100.0, 1), round(by * 100.0, 1), round(bh * 100.0 - 2.0, 1),
                            round(byaw, 1), round(bp, 1), round(br, 1),
                            round(bsc, 3), round(bsc, 3), round(bsc, 3),
                        ])

            # 2. Fallen Timber: Criss-crossing Charred Logs (Image 2) + Bleached Creekbank Logs (Image 1)!
            n_log_tries = 980
            lxs = x0_m + trng.uniform(16.0, 1984.0, n_log_tries)
            lys = y0_m + trng.uniform(16.0, 1984.0, n_log_tries)
            for xm, ym in zip(lxs, lys):
                ok, ii, jj = valid_spot(float(xm), float(ym), min_can=0.14, max_grade=0.38, allow_bank=True)
                if not ok:
                    continue
                bv = float(burn[jj, ii])
                dw = float(dist_water[jj, ii])
                near_creek = dw < 26.0
                # Allow bleached logs right onto dry creek gravel bars (like Image 1!), require forest elsewhere
                if not near_creek and (not dry_tree[jj, ii] or float(canopy[jj, ii]) < 0.18):
                    continue
                og_v = float(old_growth[jj, ii])
                prob_log = (0.20 + 0.34 * og_v + 0.36 * bv + (0.28 * bv if near_creek else 0.0))
                if trng.random() > prob_log:
                    continue
                min_sp = float(trng.uniform(7.5, 14.5)) if bv > 0.4 else float(trng.uniform(11.0, 20.0))
                if not poisson_big.try_insert(float(xm), float(ym), min_sp):
                    continue

                h, gxv, gyv = sample_ground(float(xm), float(ym))
                yaw = float(trng.uniform(-180.0, 180.0))
                pitch, roll = slope_angles(yaw, gxv, gyv, align=0.92)
                rad = math.radians(yaw)
                h_a, _, _ = sample_ground(float(xm) + 2.6 * math.cos(rad), float(ym) + 2.6 * math.sin(rad))
                h_b, _, _ = sample_ground(float(xm) - 2.6 * math.cos(rad), float(ym) - 2.6 * math.sin(rad))
                if abs(0.5 * (h_a + h_b) - h) > 0.42:
                    continue

                variant = "01" if trng.random() < 0.55 else "02"
                if trng.random() < bv:
                    # Near rocky creeks, sun-bleached pale logs dominate (Image 1!);
                    # inside the burnt forest floor, ~72% charred black logs + ~28% weathered silver logs (Image 2!)
                    is_bleached = (trng.random() < 0.72) if near_creek else (trng.random() < 0.28)
                    lbk = f"BurnLogBleached_{variant}" if is_bleached else f"BurnLogChar_{variant}"
                else:
                    lbk = f"FallenLog_{variant}"

                len_sc = float(trng.uniform(2.8, 4.8))  # 5.5..9.5 m fallen trunks
                rad_sc = float(trng.uniform(2.4, 4.2))  # slender-to-medium lodgepole trunk thickness
                z_cm = min(h, 0.5 * (h_a + h_b)) * 100.0 - 4.0
                insts.setdefault(lbk, []).append([
                    round(float(xm) * 100.0, 1), round(float(ym) * 100.0, 1), round(z_cm, 1),
                    round(yaw, 1), round(pitch, 1), round(roll, 1),
                    round(len_sc, 3), round(rad_sc, 3), round(rad_sc * float(trng.uniform(0.92, 1.08)), 3),
                ])

                # Scattered charred branches right along burnt logs
                if lbk.startswith("BurnLog"):
                    for _ in range(int(trng.integers(2, 4))):
                        side = -1.0 if trng.random() < 0.5 else 1.0
                        along_l = float(trng.uniform(-2.4, 2.4))
                        bx = float(xm) + along_l * math.cos(rad) - side * float(trng.uniform(0.6, 1.9)) * math.sin(rad)
                        by = float(ym) + along_l * math.sin(rad) + side * float(trng.uniform(0.6, 1.9)) * math.cos(rad)
                        if poisson_small.try_insert(bx, by, 0.9):
                            bh, bgx, bgy = sample_ground(bx, by)
                            byaw = float(trng.uniform(-180.0, 180.0))
                            bp, br = slope_angles(byaw, bgx, bgy, align=0.88)
                            bsc = float(trng.uniform(0.55, 1.30))
                            insts.setdefault(f"BurnBranch_{'ABCDE'[int(trng.integers(0, 5))]}", []).append([
                                round(bx * 100.0, 1), round(by * 100.0, 1), round(bh * 100.0 - 2.0, 1),
                                round(byaw, 1), round(bp, 1), round(br, 1),
                                round(bsc, 3), round(bsc, 3), round(bsc, 3),
                            ])

            # 3. Lush Regenerating Green Creekside Shrubs (Image 1!) & Burn Pioneer Undergrowth
            n_shrub_tries = 780
            uxs = x0_m + trng.uniform(10.0, 1990.0, n_shrub_tries)
            uys = y0_m + trng.uniform(10.0, 1990.0, n_shrub_tries)
            for xm, ym in zip(uxs, uys):
                ok, ii, jj = valid_spot(float(xm), float(ym), min_can=0.05, max_grade=0.45, allow_bank=True)
                if not ok:
                    continue
                bv = float(burn[jj, ii])
                dw = float(dist_water[jj, ii])
                moist_v = float(moisture[jj, ii])
                near_creek = (dw >= 4.0) and (dw <= 28.0)
                if near_creek:
                    # Lush green pioneer shrubs lining creek banks just like Image 1!
                    if trng.random() > (0.48 + 0.35 * bv):
                        continue
                    if not poisson_med.try_insert(float(xm), float(ym), 3.6):
                        continue
                    h, gxv, gyv = sample_ground(float(xm), float(ym))
                    yaw = float(trng.uniform(-180.0, 180.0))
                    p, r = slope_angles(yaw, gxv, gyv, align=0.35)
                    sc = float(trng.uniform(0.65, 1.38))
                    sbk = f"LushBush_{'ABCD'[int(trng.integers(0, 4))]}"
                    insts.setdefault(sbk, []).append([
                        round(float(xm) * 100.0, 1), round(float(ym) * 100.0, 1), round(h * 100.0 - 6.0, 1),
                        round(yaw, 1), round(p, 1), round(r, 1),
                        round(sc, 3), round(sc, 3), round(sc, 3),
                    ])
                elif dry_tree[jj, ii] and float(canopy[jj, ii]) >= 0.16:
                    # Sparse green pioneer shrubs & ferns across burn floor + normal green understory on edge
                    if trng.random() > (0.18 + 0.38 * moist_v):
                        continue
                    if trng.random() < (0.42 if bv > 0.5 else 0.60):
                        if not poisson_small.try_insert(float(xm), float(ym), 2.4):
                            continue
                        h, gxv, gyv = sample_ground(float(xm), float(ym))
                        yaw = float(trng.uniform(-180.0, 180.0))
                        p, r = slope_angles(yaw, gxv, gyv, align=0.50)
                        sc = float(trng.uniform(0.62, 1.32))
                        insts.setdefault(f"Fern_{'ABCD'[int(trng.integers(0, 4))]}", []).append([
                            round(float(xm) * 100.0, 1), round(float(ym) * 100.0, 1), round(h * 100.0 - 4.0, 1),
                            round(yaw, 1), round(p, 1), round(r, 1),
                            round(sc, 3), round(sc, 3), round(sc, 3),
                        ])
                    else:
                        if not poisson_med.try_insert(float(xm), float(ym), 5.2):
                            continue
                        h, gxv, gyv = sample_ground(float(xm), float(ym))
                        yaw = float(trng.uniform(-180.0, 180.0))
                        p, r = slope_angles(yaw, gxv, gyv, align=0.35)
                        sc = float(trng.uniform(0.54, 1.18))
                        insts.setdefault(f"LushBush_{'ABCD'[int(trng.integers(0, 4))]}", []).append([
                            round(float(xm) * 100.0, 1), round(float(ym) * 100.0, 1), round(h * 100.0 - 6.0, 1),
                            round(yaw, 1), round(p, 1), round(r, 1),
                            round(sc, 3), round(sc, 3), round(sc, 3),
                        ])

            # 4. Preserve trunk moss decals ONLY on unburned/edge green trees (burn < 0.35)
            trunks = hero_trunks_by_2km.get(key, [])
            if trunks:
                trng.shuffle(trunks)
                for tx_m, ty_m, tz_m, tsc, _ in trunks[:20]:
                    proj_yaw = float(trng.choice([90.0, -90.0, 60.0, 120.0]) + trng.uniform(-22.0, 22.0))
                    proj_pitch = float(trng.uniform(-12.0, 8.0))
                    height_cm = float(trng.uniform(68.0, 138.0)) * tsc
                    decals.append([
                        round(tx_m * 100.0, 1), round(ty_m * 100.0, 1), round(tz_m * 100.0 + height_cm, 1),
                        round(proj_pitch, 1), round(proj_yaw, 1), 0.0,
                        round(58.0 * tsc, 1), round(52.0 * tsc, 1), round(95.0 * tsc, 1),
                    ])

            if insts or decals:
                tiles[key] = {"instances": insts, "decals": decals}

    return tiles


def pick_showcase_cameras(
    z: np.ndarray,
    hab: Dict[str, np.ndarray],
    burn_fields: Dict[str, np.ndarray | float],
) -> Dict[str, dict]:
    """Select verified BugItGo showcase camera viewpoints inside the burn scar & along its transition."""
    burn = burn_fields["burn"]
    fireweed = burn_fields["fireweed"]
    dist_water = burn_fields["dist_water"]
    canopy = hab["canopy"]
    grade = hab["grade"]
    wet = hab["wet"]

    y_idx, x_idx = np.ogrid[:N, :N]
    xm = (x_idx - HALF) * STEP
    ym = (y_idx - HALF) * STEP

    def to_bugit(i: int, j: int, eye_m: float, pitch: float, yaw: float) -> dict:
        x_cm = float((i - HALF) * STEP * 100.0)
        y_cm = float((j - HALF) * STEP * 100.0)
        z_cm = float((z[j, i] + eye_m) * 100.0)
        return dict(
            x_cm=round(x_cm, 1),
            y_cm=round(y_cm, 1),
            z_cm=round(z_cm, 1),
            pitch=round(pitch, 1),
            yaw=round(yaw, 1),
            bugit=f"BugItGo {x_cm:.0f} {y_cm:.0f} {z_cm:.0f} {pitch:.1f} {yaw:.1f} 0",
            burn=round(float(burn[j, i]), 3),
            fireweed=round(float(fireweed[j, i]), 3),
        )

    cams: Dict[str, dict] = {}

    # 1. Creek vista (Image 1 composition): right beside a shallow mountain creek in deep burn looking uphill!
    creek_cand = (
        (burn > 0.90)
        & (dist_water >= 4.0)
        & (dist_water <= 16.0)
        & (~wet)
        & (grade < 0.20)
        & (fireweed > 0.35)
    )
    if creek_cand.any():
        # Prefer a creek bank with rising burnt forested ridge nearby (~150-300m away)
        z_blur = ndi.gaussian_filter(z, 25.0)
        ridge_backdrop = z_blur - z
        score = np.where(creek_cand, ridge_backdrop + 40.0 * fireweed + 25.0 * canopy, -1e9)
        flat_idx = int(np.argmax(score))
        cj, ci = divmod(flat_idx, N)
        # Aim toward the nearest water + rising slope direction
        gy_b, gx_b = float(z_blur[min(N-1, cj+8), ci] - z_blur[max(0, cj-8), ci]), float(z_blur[cj, min(N-1, ci+8)] - z_blur[cj, max(0, ci-8)])
        yaw = math.degrees(math.atan2(gy_b, gx_b))
        cams["creek_vista"] = to_bugit(ci, cj, 2.2, -3.5, yaw)

    # 2. Deep burnt forest & fireweed floor (Image 2 composition): dense snags + lush pink fireweed carpet!
    trail_cand = (
        (burn > 0.92)
        & (fireweed > 0.72)
        & (canopy > 0.62)
        & (grade >= 0.04)
        & (grade <= 0.22)
        & (dist_water > 35.0)
    )
    if trail_cand.any():
        score = np.where(trail_cand, fireweed * 2.0 + canopy + burn_fields["ash"] * 0.6, -1e9)
        flat_idx = int(np.argmax(score))
        tj, ti = divmod(flat_idx, N)
        # Look gently uphill into the sea of charred trunks & magenta fireweed
        yaw = math.degrees(math.atan2(float(hab["gy"][tj, ti]), float(hab["gx"][tj, ti])))
        cams["deep_fireweed_trail"] = to_bugit(ti, tj, 1.85, -9.0, yaw)

    # 3. Seamless ecotone transition shot: right on burn ~= 0.50 looking along the gradual green<->burnt boundary!
    edge_cand = (
        (burn >= 0.42)
        & (burn <= 0.58)
        & (canopy > 0.55)
        & (grade < 0.24)
        & (dist_water > 25.0)
        & (xm > -5000.0)
    )
    if edge_cand.any():
        score = np.where(edge_cand, canopy + 1.0 - np.abs(burn - 0.50) * 5.0, -1e9)
        flat_idx = int(np.argmax(score))
        ej, ei = divmod(flat_idx, N)
        # Tangent to burn gradient so left side is green forest & right side is burnt snags + fireweed!
        bg_y = float(burn[min(N-1, ej+6), ei] - burn[max(0, ej-6), ei])
        bg_x = float(burn[ej, min(N-1, ei+6)] - burn[ej, max(0, ei-6)])
        yaw = math.degrees(math.atan2(bg_x, -bg_y))
        cams["transition_ecotone_ground"] = to_bugit(ei, ej, 2.4, -5.0, yaw)
        cams["transition_ecotone_aerial"] = to_bugit(ei, ej, 165.0, -24.0, yaw)

    # 4. High overview across the heart of the burn scar toward the green valley
    cx_i = int(round(BURN_CENTER_M[0] / STEP + HALF))
    cy_j = int(round(BURN_CENTER_M[1] / STEP + HALF))
    cams["aerial_burn_basin"] = to_bugit(cx_i, cy_j, 340.0, -22.0, 28.0)

    return cams


def main() -> None:
    OUT.mkdir(parents=True, exist_ok=True)
    WOOD_OUT.mkdir(parents=True, exist_ok=True)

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

    # Reconstruct exact MontanaForest habitat fields so outside the burn scar everything matches 100%!
    hab = compute_montana_habitat(
        z, water_records, riverbed_rgba, water_z_m, relief, vistas_meta,
        np.random.default_rng(FOREST_SEED), cliff_mask,
    )

    burn_fields = compute_burn_scar_fields(
        z, hab["wet"], riverbed_rgba, water_z_m, hab["canopy"], hab["grade"], cliff_mask,
    )

    burn_mask_path = OUT / "T_BigHoleBurnMask.png"
    Image.fromarray(burn_fields["mask_rgb"]).save(burn_mask_path)

    # Generate ONLY the 1x1 km Woodland tiles overlapping the burn scar + transition belt!
    burn = burn_fields["burn"]
    tiles: Dict[str, List[object]] = {}
    species_counts = np.zeros(NUM_ALL_SPECIES, dtype=np.int64)
    hero_trunks_by_2km: Dict[str, List[Tuple[float, float, float, float, int]]] = {}

    for j in range(32):
        y0_m = (j - 16) * 1000.0
        j0 = max(0, int((y0_m / STEP) + HALF))
        j1 = min(N, int(((y0_m + 1000.0) / STEP) + HALF))
        for i in range(32):
            x0_m = (i - 16) * 1000.0
            i0 = max(0, int((x0_m / STEP) + HALF))
            i1 = min(N, int(((x0_m + 1000.0) / STEP) + HALF))
            if float(burn[j0:j1, i0:i1].max()) <= 0.005:
                continue

            pts, hero_trunks = sample_burn_woodland_tile(
                z, hab, burn_fields, x0_m, y0_m,
                np.random.default_rng([BURN_SEED, i, j]),
            )
            if not len(pts):
                continue
            species_counts += np.bincount(pts[:, 6].astype(np.int32), minlength=NUM_ALL_SPECIES)
            key = f"{j:02}_{i:02}"
            bin_path = WOOD_OUT / f"{key}.bin"
            pts.tofile(bin_path)
            tiles[key] = [int(len(pts)), sha(bin_path)]
            if hero_trunks:
                k2 = f"{j // 2:02}_{i // 2:02}"
                hero_trunks_by_2km.setdefault(k2, []).extend(hero_trunks)

    detail_tiles = generate_burn_details(z, hab, burn_fields, hero_trunks_by_2km, BURN_SEED)
    details_path = OUT / "burn_details.json"
    details_path.write_text(json.dumps(detail_tiles))

    detail_counts: Dict[str, int] = {}
    total_decals = 0
    for td in detail_tiles.values():
        for bk, rows in td["instances"].items():
            grp = bk.split("_")[0]
            detail_counts[grp] = detail_counts.get(grp, 0) + len(rows)
        total_decals += len(td["decals"])

    cameras = pick_showcase_cameras(z, hab, burn_fields)

    species_summary = {ALL_TREE_SPECS[idx][0]: int(species_counts[idx]) for idx in range(NUM_ALL_SPECIES)}
    burn_snag_total = int(species_counts[len(BASE_TREE_SPECS):].sum())
    green_edge_total = int(species_counts[:len(BASE_TREE_SPECS)].sum())

    manifest = dict(
        seed=BURN_SEED,
        target_playable_fraction=TARGET_PLAYABLE_FRACTION,
        playable_interior_km2=round(float(burn_fields["playable_km2"]), 3),
        burn_ge50_km2=round(float(burn_fields["burn_ge50_km2"]), 3),
        burn_ge50_frac=round(float(burn_fields["burn_ge50_frac"]), 5),
        burn_integral_km2=round(float(burn_fields["burn_integral_km2"]), 3),
        burn_integral_frac=round(float(burn_fields["burn_integral_frac"]), 5),
        burn_core_km2=round(float(burn_fields["burn_core_km2"]), 3),
        transition_belt_km2=round(float(burn_fields["transition_belt_km2"]), 3),
        calibrated_radius_m=round(float(burn_fields["radius_m"]), 2),
        transition_width_m=TRANSITION_WIDTH_M,
        min_dist_protected_m=round(float(burn_fields["min_dist_protected_m"]), 1),
        species=[
            dict(name=s[0], mesh=s[1], materials={str(k): v for k, v in s[2].items()}, cull_end_cm=s[3])
            for s in ALL_TREE_SPECS
        ],
        tiles=tiles,
        woodland_tile_count=len(tiles),
        total_tree_candidates=int(species_counts.sum()),
        burnt_snag_candidates=burn_snag_total,
        green_edge_candidates=green_edge_total,
        species_counts=species_summary,
        detail_tile_count=len(detail_tiles),
        detail_counts=detail_counts,
        total_detail_instances=int(sum(detail_counts.values())),
        total_edge_moss_decals=int(total_decals),
        cameras=cameras,
        heights_hash=sha(heights_path),
        field_hash=sha(field_path),
        burn_mask_hash=sha(burn_mask_path),
        details_hash=sha(details_path),
    )
    (OUT / "burn_scar.json").write_text(json.dumps(manifest, indent=2))
    print(json.dumps({k: v for k, v in manifest.items() if k not in ("tiles", "species")}, indent=2))


if __name__ == "__main__":
    main()
