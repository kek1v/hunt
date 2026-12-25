"""Reusable large-map wilderness reserve terrain generator for Hunt (UE 5.9).

Generates a brand-new 1009x1009 (2520m x 2520m, 6.35 km^2) Pacific Northwest /
Alpine valley map — 5x the linear dimensions of L_HuntTest (504m x 504m).
Pure Python 3.13 (no NumPy required). Designed to be imported from Unreal Editor
Python scripts or run directly to generate heightmaps, weightmaps, and the
scale-independent meandering river centerline.
"""

from __future__ import annotations

import math
import random
from typing import Dict, List, Tuple

DEFAULT_SEED = 739151

# 16x16 components, 1 section/component, 63 quads/section -> 1009x1009 vertices
GRID_SIZE = 1009
COARSE_SIZE = 505
CELL_CM = 250.0
COARSE_CELL_CM = 500.0
HALF_EXTENT_CM = (GRID_SIZE - 1) * CELL_CM * 0.5  # 126000.0 cm (1.26 km half-size)
ORIGIN_X_CM = -HALF_EXTENT_CM
ORIGIN_Y_CM = -HALF_EXTENT_CM
WATER_LEVEL_CM = 0.0

# Brand-new Southern Glacial Lake (world cm): ~280m x 240m basin
LAKE_CENTER_X = 32000.0
LAKE_CENTER_Y = 78000.0
LAKE_RX = 14800.0
LAKE_RY = 12800.0

# Named alpine meadows / hunting clearings: (cx, cy, rx, ry, target_elevation_hint_cm)
UPPER_MEADOW = (-28000.0, -48000.0, 22000.0, 16000.0)
CENTRAL_VALLEY = (8000.0, -6000.0, 24000.0, 19000.0)
WESTERN_PLATEAU = (-66000.0, 40000.0, 26000.0, 21000.0)

# Scenic lower valley overlook bluff near southern river bend & glacial lake
PLAYER_OVERLOOK_XY = (21000.0, 52000.0)

# Broad S-valley anchor path from NW headwaters (~+65m) down to Southern Glacial Lake (0m)
RIVER_VALLEY_ANCHORS: List[Tuple[float, float]] = [
    (-94000.0, -86000.0),
    (-76000.0, -76000.0),
    (-56000.0, -64000.0),
    (-34000.0, -52000.0),
    (-16000.0, -36000.0),
    (2000.0, -18000.0),
    (12000.0, 0.0),
    (10000.0, 20000.0),
    (14000.0, 38000.0),
    (22000.0, 54000.0),
    (28000.0, 65000.0),
    (30200.0, 72500.0),  # enters lake mouth cleanly at Z = 0
]

LAYER_NAMES = ("Grass", "ForestFloor", "Dirt", "Mud", "Rock")

# Realistic scanned rock meshes only (excludes low-poly placeholder SM_HuntRock_* / SM_HuntBoulder_Flat).
# Keep river placement sparse (~10 rocks across 2.15 km, ~110-280 m spacing, lateral bank offsets) to avoid repetition.
REALISTIC_RIVER_BOULDER_MESHES: Tuple[str, ...] = (
    "/Game/Frostscape/Meshes/SM_Rock_A",
    "/Game/Frostscape/Meshes/SM_Rock_B",
    "/Game/Frostscape/Meshes/SM_Rock_C",
    "/Game/Frostscape/Meshes/SM_Rock_D",
    "/Game/Frostscape/Meshes/SM_Rock_E",
    "/Game/Frostscape/Meshes/SM_Rock_F",
    "/Game/MWLandscapeAutoMaterial/Meshes/Cover/SM_MWAM_StoneA",
    "/Game/MWLandscapeAutoMaterial/Meshes/Cover/SM_MWAM_StoneB",
    "/Game/MWLandscapeAutoMaterial/Meshes/Cover/SM_MWAM_StoneC",
    "/Game/MWLandscapeAutoMaterial/Meshes/Cover/SM_MWAM_StoneD",
    "/Game/Frostscape/Meshes/SM_Cliff_01",
    "/Game/Frostscape/Meshes/SM_Cliff_04",
)


def _clamp01(x: float) -> float:
    if x < 0.0:
        return 0.0
    if x > 1.0:
        return 1.0
    return x


def _smoothstep(edge0: float, edge1: float, x: float) -> float:
    if edge1 == edge0:
        return 0.0
    t = _clamp01((x - edge0) / (edge1 - edge0))
    return t * t * (3.0 - 2.0 * t)


class ValueNoise2D:
    """Deterministic tiled value noise without external dependencies."""

    def __init__(self, seed: int) -> None:
        rng = random.Random(seed)
        perm = list(range(256))
        rng.shuffle(perm)
        self.perm = perm + perm

    def noise(self, x: float, y: float) -> float:
        p = self.perm
        ix = math.floor(x)
        iy = math.floor(y)
        fx = x - ix
        fy = y - iy
        u = fx * fx * (3.0 - 2.0 * fx)
        v = fy * fy * (3.0 - 2.0 * fy)
        ix0 = ix & 255
        ix1 = (ix + 1) & 255
        iy0 = iy & 255
        iy1 = (iy + 1) & 255
        a = p[(p[ix0] + iy0) & 255] / 255.0
        b = p[(p[ix1] + iy0) & 255] / 255.0
        c = p[(p[ix0] + iy1) & 255] / 255.0
        d = p[(p[ix1] + iy1) & 255] / 255.0
        return (a + (b - a) * u) + ((c + (d - c) * u) - (a + (b - a) * u)) * v

    def fbm(self, x: float, y: float, octaves: int = 5, lacunarity: float = 2.02, gain: float = 0.5) -> float:
        total = 0.0
        amp = 0.5
        freq = 1.0
        norm = 0.0
        for _ in range(octaves):
            total += (self.noise(x * freq, y * freq) * 2.0 - 1.0) * amp
            norm += amp
            freq *= lacunarity
            amp *= gain
        return total / norm if norm > 0.0 else 0.0

    def ridged_fbm(self, x: float, y: float, octaves: int = 4, lacunarity: float = 2.12, gain: float = 0.52) -> float:
        total = 0.0
        amp = 0.5
        freq = 1.0
        norm = 0.0
        for _ in range(octaves):
            n = self.noise(x * freq, y * freq) * 2.0 - 1.0
            r = 1.0 - abs(n)
            total += (r * r) * amp
            norm += amp
            freq *= lacunarity
            amp *= gain
        return total / norm if norm > 0.0 else 0.0


def _smooth_anchors(anchors: List[Tuple[float, float]], passes: int = 3) -> List[Tuple[float, float]]:
    cur = list(anchors)
    for _ in range(passes):
        nxt = [cur[0]]
        for i in range(1, len(cur) - 1):
            nxt.append((
                0.2 * cur[i - 1][0] + 0.6 * cur[i][0] + 0.2 * cur[i + 1][0],
                0.2 * cur[i - 1][1] + 0.6 * cur[i][1] + 0.2 * cur[i + 1][1],
            ))
        nxt.append(cur[-1])
        cur = nxt
    return cur


def _eval_polyline(anchors: List[Tuple[float, float]], t: float) -> Tuple[float, float]:
    n = len(anchors) - 1
    scaled = max(0.0, min(float(n), t * n))
    idx = min(n - 1, int(scaled))
    frac = scaled - idx
    ax, ay = anchors[idx]
    bx, by = anchors[idx + 1]
    return ax + (bx - ax) * frac, ay + (by - ay) * frac


def _pchip_interp(xs: List[float], ys: List[float], xq: float) -> float:
    """Monotone cubic Hermite (Fritsch-Carlson) interpolation without overshoot."""
    n = len(xs)
    if xq <= xs[0]:
        return ys[0]
    if xq >= xs[-1]:
        return ys[-1]
    h = [xs[i + 1] - xs[i] for i in range(n - 1)]
    delta = [(ys[i + 1] - ys[i]) / h[i] for i in range(n - 1)]
    m = [0.0] * n
    m[0] = ((2.0 * h[0] + h[1]) * delta[0] - h[0] * delta[1]) / (h[0] + h[1]) if n > 2 else delta[0]
    if m[0] * delta[0] <= 0.0:
        m[0] = 0.0
    elif abs(m[0]) > 3.0 * abs(delta[0]):
        m[0] = 3.0 * delta[0]
    m[-1] = ((2.0 * h[-1] + h[-2]) * delta[-1] - h[-1] * delta[-2]) / (h[-1] + h[-2]) if n > 2 else delta[-1]
    if m[-1] * delta[-1] <= 0.0:
        m[-1] = 0.0
    elif abs(m[-1]) > 3.0 * abs(delta[-1]):
        m[-1] = 3.0 * delta[-1]
    for i in range(1, n - 1):
        if delta[i - 1] * delta[i] <= 0.0:
            m[i] = 0.0
        else:
            w1 = 2.0 * h[i] + h[i - 1]
            w2 = h[i] + 2.0 * h[i - 1]
            m[i] = (w1 + w2) / (w1 / delta[i - 1] + w2 / delta[i])
    k = 0
    for i in range(n - 1):
        if xs[i] <= xq <= xs[i + 1]:
            k = i
            break
    t = (xq - xs[k]) / h[k]
    t2 = t * t
    t3 = t2 * t
    return (
        (2.0 * t3 - 3.0 * t2 + 1.0) * ys[k]
        + (t3 - 2.0 * t2 + t) * h[k] * m[k]
        + (-2.0 * t3 + 3.0 * t2) * ys[k + 1]
        + (t3 - t2) * h[k] * m[k + 1]
    )


def build_river_centerline(
    num_points: int = 192,
    mean_width_cm: float = 2650.0,
    spacing_widths_min: float = 5.0,
    spacing_widths_max: float = 7.0,
    spacing_jitter: float = 0.18,
    pool_v_min: float = 10.0,
    pool_v_max: float = 40.0,
    riffle_v_min: float = 80.0,
    riffle_v_max: float = 150.0,
    width_seed: int = 91427,
) -> List[Dict[str, float]]:
    """Generate scale-independent meandering river points with non-periodic random widths."""
    smooth_valley = _smooth_anchors(RIVER_VALLEY_ANCHORS, passes=3)
    raw_xy: List[Tuple[float, float]] = []

    for i in range(num_points):
        u = i / float(num_points - 1)
        bx, by = _eval_polyline(smooth_valley, u)
        bx1, by1 = _eval_polyline(smooth_valley, max(0.0, u - 0.008))
        bx2, by2 = _eval_polyline(smooth_valley, min(1.0, u + 0.008))
        tx, ty = bx2 - bx1, by2 - by1
        tlen = math.hypot(tx, ty) or 1.0
        nx, ny = -ty / tlen, tx / tlen

        end_taper = math.sin(math.pi * u) ** 0.65
        # Keep gentle bend entering lake mouth
        mouth_taper = 1.0 - 0.85 * _smoothstep(0.86, 1.0, u)
        amp = end_taper * mouth_taper

        # Multi-harmonic meandering scaled strictly by channel width
        offset = amp * (
            1.10 * mean_width_cm * math.sin(u * 2.0 * math.pi * 6.2 + 0.4)
            + 0.43 * mean_width_cm * math.sin(u * 2.0 * math.pi * 11.4 - 0.7)
            + 0.23 * mean_width_cm * math.cos(u * 2.0 * math.pi * 17.5 + 1.2)
        )
        raw_xy.append((bx + nx * offset, by + ny * offset))

    arc_s = [0.0]
    for i in range(1, num_points):
        arc_s.append(arc_s[-1] + math.hypot(raw_xy[i][0] - raw_xy[i - 1][0], raw_xy[i][1] - raw_xy[i - 1][1]))
    total_len = arc_s[-1]

    # Irregularly spaced random control knots for non-periodic widening/narrowing (~17.5–35.5 m, mouth ~35–44 m)
    rng = random.Random(width_seed)
    mouth_start = max(1, int(num_points * 0.93))
    mouth_mid = max(mouth_start + 1, int(num_points * 0.965))
    w_knots_x: List[float] = [0.0]
    while w_knots_x[-1] < mouth_start - 8:
        nxt = w_knots_x[-1] + rng.randint(5, 21)
        if nxt >= mouth_start - 3:
            break
        w_knots_x.append(float(nxt))
    w_knots_x.extend([float(mouth_start), float(mouth_mid), float(num_points - 1)])
    w_knots_y: List[float] = [
        rng.uniform(1750.0, 3550.0) if kx < mouth_start
        else (rng.uniform(2700.0, 3450.0) if kx == mouth_start
              else (rng.uniform(3500.0, 4100.0) if kx == mouth_mid else 4350.0))
        for kx in w_knots_x
    ]

    d_knots_x: List[float] = [0.0]
    while d_knots_x[-1] < mouth_start - 2:
        d_knots_x.append(float(min(mouth_start + 4, int(d_knots_x[-1]) + rng.randint(7, 19))))
    if d_knots_x[-1] < num_points - 1:
        d_knots_x.append(float(num_points - 1))
    d_knots_y: List[float] = [rng.uniform(180.0, 270.0) for _ in d_knots_x]
    d_knots_y[-1] = 240.0

    mean_spacing = 0.5 * (spacing_widths_min + spacing_widths_max) * mean_width_cm
    out: List[Dict[str, float]] = []

    for i in range(num_points):
        s = arc_s[i]
        u = s / total_len
        # Strictly monotonic downhill elevation profile: +65m headwater -> gentle valley -> 0m lake
        z_surface = 6500.0 * ((1.0 - u) ** 1.48)
        if u > 0.90:
            blend = _smoothstep(0.90, 0.985, u)
            z_surface *= (1.0 - blend)
        if i == num_points - 1:
            z_surface = 0.0

        local_period = mean_spacing * (1.0 + spacing_jitter * math.sin(s / (mean_spacing * 2.6) + 0.9))
        raw_wave = 0.5 - 0.5 * math.cos(2.0 * math.pi * (s / local_period) + 0.35)
        riffle = raw_wave ** 1.25
        if u > 0.93:
            riffle *= (1.0 - _smoothstep(0.93, 1.0, u))

        # Signed bend curvature for outer cut-bank / inner bar asymmetry
        signed_curv = 0.0
        if 1 <= i < num_points - 1:
            ax, ay = raw_xy[i][0] - raw_xy[i - 1][0], raw_xy[i][1] - raw_xy[i - 1][1]
            bx, by = raw_xy[i + 1][0] - raw_xy[i][0], raw_xy[i + 1][1] - raw_xy[i][1]
            al, bl = math.hypot(ax, ay) or 1.0, math.hypot(bx, by) or 1.0
            signed_curv = (ax * by - ay * bx) / (al * bl)
        curv = min(1.0, abs(signed_curv) * 4.5)

        width = max(1750.0, min(4450.0, _pchip_interp(w_knots_x, w_knots_y, float(i))))
        depth = max(165.0, min(275.0, _pchip_interp(d_knots_x, d_knots_y, float(i))))

        v_pool = pool_v_min + (pool_v_max - pool_v_min) * (0.45 + 0.35 * curv)
        v_riffle = riffle_v_min + (riffle_v_max - riffle_v_min) * (0.55 + 0.25 * math.sin(s * 0.00038 + 0.7))
        vel = v_pool * (1.0 - riffle) + v_riffle * riffle
        if u > 0.94:
            vel *= (1.0 - 0.72 * _smoothstep(0.94, 1.0, u))

        audio = 0.16 * (1.0 - riffle) + 0.90 * riffle

        out.append({
            "x": raw_xy[i][0],
            "y": raw_xy[i][1],
            "z": z_surface,
            "s": s,
            "width": width,
            "depth": depth,
            "velocity": vel,
            "audio": audio,
            "riffle": riffle,
            "signed_curv": signed_curv,
        })

    # Enforce strict monotonic non-increasing Z
    for i in range(num_points - 2, -1, -1):
        out[i]["z"] = max(out[i]["z"], out[i + 1]["z"])
    out[-1]["z"] = 0.0
    return out


def _thermal_relax(grid: List[float], size: int, iterations: int, talus_cm: float, rate: float) -> None:
    buf = [0.0] * (size * size)
    for _ in range(iterations):
        for i in range(size * size):
            buf[i] = 0.0
        for iy in range(1, size - 1):
            row = iy * size
            for ix in range(1, size - 1):
                idx = row + ix
                h = grid[idx]
                d1 = h - grid[idx - 1]
                d2 = h - grid[idx + 1]
                d3 = h - grid[idx - size]
                d4 = h - grid[idx + size]
                excess = 0.0
                max_d = 0.0
                if d1 > talus_cm:
                    excess += d1
                    if d1 > max_d:
                        max_d = d1
                if d2 > talus_cm:
                    excess += d2
                    if d2 > max_d:
                        max_d = d2
                if d3 > talus_cm:
                    excess += d3
                    if d3 > max_d:
                        max_d = d3
                if d4 > talus_cm:
                    excess += d4
                    if d4 > max_d:
                        max_d = d4
                if excess <= 0.0:
                    continue
                move = rate * (max_d - talus_cm)
                inv = move / excess
                buf[idx] -= move
                if d1 > talus_cm:
                    buf[idx - 1] += d1 * inv
                if d2 > talus_cm:
                    buf[idx + 1] += d2 * inv
                if d3 > talus_cm:
                    buf[idx - size] += d3 * inv
                if d4 > talus_cm:
                    buf[idx + size] += d4 * inv
        for i in range(size * size):
            grid[i] += buf[i]
        for ix in range(size):
            grid[ix] = grid[size + ix]
            grid[(size - 1) * size + ix] = grid[(size - 2) * size + ix]
        for iy in range(size):
            grid[iy * size] = grid[iy * size + 1]
            grid[iy * size + size - 1] = grid[iy * size + size - 2]


def _smooth_grid(grid: List[float], size: int, passes: int = 1) -> None:
    tmp = [0.0] * (size * size)
    for _ in range(passes):
        for iy in range(1, size - 1):
            row = iy * size
            ym = row - size
            yp = row + size
            for ix in range(1, size - 1):
                idx = row + ix
                tmp[idx] = (
                    grid[idx] * 4.0
                    + (grid[idx - 1] + grid[idx + 1] + grid[ym + ix] + grid[yp + ix]) * 2.0
                    + (grid[ym + ix - 1] + grid[ym + ix + 1] + grid[yp + ix - 1] + grid[yp + ix + 1])
                ) / 16.0
        for iy in range(1, size - 1):
            row = iy * size
            for ix in range(1, size - 1):
                grid[row + ix] = tmp[row + ix]


def generate_reserve_data(seed: int = DEFAULT_SEED) -> Tuple[List[float], Dict[str, List[float]], List[Dict[str, float]], Dict[str, object]]:
    """Generate 1009x1009 (2520m x 2520m) heights, 5 biome weightmaps, and river centerline."""
    noise = ValueNoise2D(seed)
    river_pts = build_river_centerline()

    # Build coarse spatial bucket grid over river segments for O(1) distance lookup!
    bucket_cell = 14000.0
    buckets: Dict[Tuple[int, int], List[int]] = {}
    for i in range(len(river_pts) - 1):
        p0, p1 = river_pts[i], river_pts[i + 1]
        bx0 = int(math.floor((min(p0["x"], p1["x"]) - 18000.0) / bucket_cell))
        bx1 = int(math.floor((max(p0["x"], p1["x"]) + 18000.0) / bucket_cell))
        by0 = int(math.floor((min(p0["y"], p1["y"]) - 18000.0) / bucket_cell))
        by1 = int(math.floor((max(p0["y"], p1["y"]) + 18000.0) / bucket_cell))
        for bx in range(bx0, bx1 + 1):
            for by in range(by0, by1 + 1):
                buckets.setdefault((bx, by), []).append(i)

    def closest_river(x: float, y: float) -> Tuple[float, float, float, float]:
        key = (int(math.floor(x / bucket_cell)), int(math.floor(y / bucket_cell)))
        segs = buckets.get(key)
        if not segs:
            return 1e9, 0.0, 650.0, 100.0
        best_d2 = 1e30
        best_z = 0.0
        best_hw = 650.0
        best_d = 100.0
        for i in segs:
            p0, p1 = river_pts[i], river_pts[i + 1]
            dx, dy = p1["x"] - p0["x"], p1["y"] - p0["y"]
            l2 = dx * dx + dy * dy
            t = 0.0 if l2 < 1e-6 else _clamp01(((x - p0["x"]) * dx + (y - p0["y"]) * dy) / l2)
            px, py = p0["x"] + dx * t, p0["y"] + dy * t
            d2 = (x - px) * (x - px) + (y - py) * (y - py)
            if d2 < best_d2:
                best_d2 = d2
                best_z = p0["z"] + (p1["z"] - p0["z"]) * t
                best_hw = (p0["width"] + (p1["width"] - p0["width"]) * t) * 0.5
                best_d = p0["depth"] + (p1["depth"] - p0["depth"]) * t
        return math.sqrt(best_d2), best_z, best_hw, best_d

    # Stage A: 505x505 macro landform synthesis + thermal relaxation + smoothing
    coarse = [0.0] * (COARSE_SIZE * COARSE_SIZE)
    for iy in range(COARSE_SIZE):
        wy = ORIGIN_Y_CM + iy * COARSE_CELL_CM
        ny = wy / HALF_EXTENT_CM
        row = iy * COARSE_SIZE
        for ix in range(COARSE_SIZE):
            wx = ORIGIN_X_CM + ix * COARSE_CELL_CM
            nx = wx / HALF_EXTENT_CM

            # Macro rolling foothills & broad alpine topography
            base = noise.fbm(wx * 0.000014, wy * 0.000014, octaves=5) * 4200.0
            detail = noise.fbm(wx * 0.000052 + 7.1, wy * 0.000052 - 3.4, octaves=4) * 1050.0
            ridge = noise.ridged_fbm(wx * 0.000021 - 2.3, wy * 0.000021 + 5.7, octaves=4)

            # Framing mountain amphitheater stronger in NW/N/NE and along outer perimeter
            edge_dist = max(abs(nx), abs(ny))
            radial = math.hypot(nx, ny)
            rim_mask = _smoothstep(0.55, 1.05, max(edge_dist, radial * 0.85))
            north_bias = _smoothstep(0.45, -0.85, ny)  # higher mountains in the north
            mountains = rim_mask * (5200.0 + 7800.0 * north_bias) * (0.35 + 0.65 * ridge)
            # Distant summit peaks in corners
            h = 1800.0 + base * 0.72 + detail + mountains

            # Flatten alpine meadows gently for authentic sightlines
            for (mx, my, mrx, mry, elev_hint) in (
                (UPPER_MEADOW[0], UPPER_MEADOW[1], UPPER_MEADOW[2], UPPER_MEADOW[3], 4200.0),
                (CENTRAL_VALLEY[0], CENTRAL_VALLEY[1], CENTRAL_VALLEY[2], CENTRAL_VALLEY[3], 1850.0),
                (WESTERN_PLATEAU[0], WESTERN_PLATEAU[1], WESTERN_PLATEAU[2], WESTERN_PLATEAU[3], 3400.0),
            ):
                md = math.hypot((wx - mx) / mrx, (wy - my) / mry)
                if md < 1.35:
                    mt = 1.0 - _smoothstep(0.35, 1.25, md)
                    target = elev_hint + detail * 0.25
                    h = h * (1.0 - mt * 0.65) + target * (mt * 0.65)

            # Broad river valley floor shaping (keeps mountains rising gracefully away from the gorge)
            rdist, rz, rhw, rdepth = closest_river(wx, wy)
            if rdist < 16500.0:
                vt = 1.0 - _smoothstep(rhw + 1800.0, 16500.0, rdist)
                # Gentle valley bench sloping up out of the flood zone
                bench = rz + 320.0 + 0.085 * max(0.0, rdist - rhw) + detail * 0.22
                h = h * (1.0 - vt * 0.82) + bench * (vt * 0.82)

            coarse[row + ix] = h

    _thermal_relax(coarse, COARSE_SIZE, iterations=18, talus_cm=320.0, rate=0.38)
    _smooth_grid(coarse, COARSE_SIZE, passes=2)

    # Stage B: Upsample to 1009x1009 + fine micro-relief + exact river & lake carving
    heights = [0.0] * (GRID_SIZE * GRID_SIZE)
    for iy in range(GRID_SIZE):
        wy = ORIGIN_Y_CM + iy * CELL_CM
        cy_f = iy * 0.5
        cy0 = min(COARSE_SIZE - 2, int(cy_f))
        fy = cy_f - cy0
        row = iy * GRID_SIZE
        c0_row = cy0 * COARSE_SIZE
        c1_row = (cy0 + 1) * COARSE_SIZE
        for ix in range(GRID_SIZE):
            wx = ORIGIN_X_CM + ix * CELL_CM
            cx_f = ix * 0.5
            cx0 = min(COARSE_SIZE - 2, int(cx_f))
            fx = cx_f - cx0

            h00 = coarse[c0_row + cx0]
            h10 = coarse[c0_row + cx0 + 1]
            h01 = coarse[c1_row + cx0]
            h11 = coarse[c1_row + cx0 + 1]
            h = (h00 + (h10 - h00) * fx) + ((h01 + (h11 - h01) * fx) - (h00 + (h10 - h00) * fx)) * fy

            # Subtle high-frequency terrain breakup (2.5m scale)
            micro = noise.fbm(wx * 0.00024 + 13.7, wy * 0.00024 - 9.2, octaves=2) * 145.0
            h += micro

            # Exact river channel carving below water surface (so baked flow stays cleanly contained!)
            rdist, rz, rhw, rdepth = closest_river(wx, wy)
            if rdist < rhw + 2200.0:
                if rdist <= rhw + 400.0:
                    ct = 1.0 - _smoothstep(rhw * 0.35, rhw + 400.0, rdist)
                    bed_z = rz - rdepth * (0.25 + 0.75 * ct)
                    bank_blend = 1.0 - _smoothstep(rhw, rhw + 400.0, rdist)
                    # Inside channel force bed below surface; rim blends smoothly into valley bench
                    h = min(h, rz + 140.0 * (1.0 - bank_blend)) * (1.0 - bank_blend) + bed_z * bank_blend
                else:
                    rt = 1.0 - _smoothstep(rhw + 400.0, rhw + 2200.0, rdist)
                    rim_target = rz + 120.0 + 0.14 * (rdist - (rhw + 400.0))
                    h = h * (1.0 - rt * 0.65) + min(h, rim_target) * (rt * 0.65)

            # Exact southern glacial lake basin carving
            ld_norm = math.hypot((wx - LAKE_CENTER_X) / LAKE_RX, (wy - LAKE_CENTER_Y) / LAKE_RY)
            if ld_norm < 1.85:
                l_wobble = 0.07 * noise.fbm(wx * 0.00008, wy * 0.00008, octaves=3)
                d_eff = ld_norm + l_wobble
                if d_eff < 1.0:
                    bt = 1.0 - _smoothstep(0.25, 1.0, d_eff)
                    lake_bed = -460.0 * (bt ** 0.85) - 20.0 * (1.0 - bt)
                    h = lake_bed
                else:
                    st = 1.0 - _smoothstep(1.0, 1.85, d_eff)
                    shore_target = 60.0 + 1450.0 * ((d_eff - 1.0) / 0.85) ** 1.35
                    h = h * (1.0 - st * 0.78) + min(h, shore_target) * (st * 0.78)

            # Clamp softly within Unreal Scale.Z=100 representable range (-24000..+24000 cm)
            heights[row + ix] = max(-2200.0, min(22500.0, h))

    # Stage C: Compute 5 normalized biome weightmaps (Grass, ForestFloor, Dirt, Mud, Rock)
    n_verts = GRID_SIZE * GRID_SIZE
    w_grass = [0.0] * n_verts
    w_forest = [0.0] * n_verts
    w_dirt = [0.0] * n_verts
    w_mud = [0.0] * n_verts
    w_rock = [0.0] * n_verts

    slopes: List[float] = []
    over_40 = 0
    for iy in range(GRID_SIZE):
        wy = ORIGIN_Y_CM + iy * CELL_CM
        ym = max(0, iy - 1) * GRID_SIZE
        yp = min(GRID_SIZE - 1, iy + 1) * GRID_SIZE
        row = iy * GRID_SIZE
        for ix in range(GRID_SIZE):
            xm = max(0, ix - 1)
            xp = min(GRID_SIZE - 1, ix + 1)
            idx = row + ix
            h = heights[idx]
            dx = (heights[row + xp] - heights[row + xm]) / (2.0 * CELL_CM)
            dy = (heights[yp + ix] - heights[ym + ix]) / (2.0 * CELL_CM)
            slope_deg = math.degrees(math.atan(math.hypot(dx, dy)))
            if 0 < iy < GRID_SIZE - 1 and 0 < ix < GRID_SIZE - 1 and (ix & 1) == 0 and (iy & 1) == 0:
                slopes.append(slope_deg)
                if slope_deg > 40.0:
                    over_40 += 1

            wx = ORIGIN_X_CM + ix * CELL_CM
            rdist, rz, rhw, _rdepth = closest_river(wx, wy)
            ld_norm = math.hypot((wx - LAKE_CENTER_X) / LAKE_RX, (wy - LAKE_CENTER_Y) / LAKE_RY)

            # Rock on steep cliffs and high alpine ridges
            rock = max(_smoothstep(23.0, 36.0, slope_deg), _smoothstep(9500.0, 15500.0, h) * 0.72)

            # Mud strictly along riverbanks, riverbed, and lake shoreline
            mud_river = 1.0 - _smoothstep(rhw * 0.6, rhw + 650.0, rdist)
            mud_lake = 1.0 - _smoothstep(0.88, 1.18, ld_norm)
            mud = max(mud_river, mud_lake) * (1.0 - rock * 0.6)

            # Dirt on moderate shoulders and dry alpine scree patches
            patch = noise.fbm(wx * 0.00008 + 3.1, wy * 0.00008 - 1.9, octaves=3) * 0.5 + 0.5
            dirt = _smoothstep(14.0, 26.0, slope_deg) * (1.0 - rock) * 0.55 + _smoothstep(0.68, 0.90, patch) * 0.25

            # Grass in meadows & open sunny benches; ForestFloor across mid-elevation timbered slopes
            grass_meadow = 0.0
            for (mx, my, mrx, mry) in (UPPER_MEADOW, CENTRAL_VALLEY, WESTERN_PLATEAU):
                md = math.hypot((wx - mx) / mrx, (wy - my) / mry)
                grass_meadow = max(grass_meadow, 1.0 - _smoothstep(0.4, 1.15, md))
            grass = (0.12 + 0.78 * grass_meadow + 0.25 * (1.0 - patch)) * (1.0 - _smoothstep(16.0, 28.0, slope_deg))
            grass *= (1.0 - mud * 0.92) * (1.0 - rock * 0.95) * (1.0 - _smoothstep(7500.0, 12000.0, h))

            forest = max(0.05, 0.85 * (1.0 - grass_meadow * 0.65)) * (1.0 - mud * 0.95) * (1.0 - rock * 0.88)

            total = grass + forest + dirt + mud + rock
            if total < 1e-5:
                forest = 1.0
                total = 1.0
            inv = 1.0 / total
            w_grass[idx] = grass * inv
            w_forest[idx] = forest * inv
            w_dirt[idx] = dirt * inv
            w_mud[idx] = mud * inv
            w_rock[idx] = rock * inv

    slopes.sort()
    p99 = slopes[int(len(slopes) * 0.99)] if slopes else 0.0
    max_s = slopes[-1] if slopes else 0.0
    pct40 = (100.0 * over_40 / len(slopes)) if slopes else 0.0
    river_len_m = river_pts[-1]["s"] * 0.01

    stats = {
        "seed": seed,
        "grid": f"{GRID_SIZE}x{GRID_SIZE}",
        "world_size_m": round((GRID_SIZE - 1) * CELL_CM * 0.01, 1),
        "area_km2": round(((GRID_SIZE - 1) * CELL_CM * 0.0001) ** 2, 2),
        "height_range_m": [round(min(heights) * 0.01, 2), round(max(heights) * 0.01, 2)],
        "p99_slope_deg": round(p99, 2),
        "max_slope_deg": round(max_s, 2),
        "pct_over_40_deg": round(pct40, 3),
        "river_len_m": round(river_len_m, 1),
        "avg_weights": {
            "Grass": round(sum(w_grass) / n_verts, 3),
            "ForestFloor": round(sum(w_forest) / n_verts, 3),
            "Dirt": round(sum(w_dirt) / n_verts, 3),
            "Mud": round(sum(w_mud) / n_verts, 3),
            "Rock": round(sum(w_rock) / n_verts, 3),
        },
    }
    return heights, {
        "Grass": w_grass,
        "ForestFloor": w_forest,
        "Dirt": w_dirt,
        "Mud": w_mud,
        "Rock": w_rock,
    }, river_pts, stats


def sample_height_world(heights: List[float], wx: float, wy: float) -> float:
    """Bilinear sample height (cm) from generated 1009x1009 array at world XY."""
    fx = (wx - ORIGIN_X_CM) / CELL_CM
    fy = (wy - ORIGIN_Y_CM) / CELL_CM
    ix = max(0, min(GRID_SIZE - 2, int(math.floor(fx))))
    iy = max(0, min(GRID_SIZE - 2, int(math.floor(fy))))
    u = _clamp01(fx - ix)
    v = _clamp01(fy - iy)
    idx = iy * GRID_SIZE + ix
    h00, h10 = heights[idx], heights[idx + 1]
    h01, h11 = heights[idx + GRID_SIZE], heights[idx + GRID_SIZE + 1]
    return (h00 + (h10 - h00) * u) + ((h01 + (h11 - h01) * u) - (h00 + (h10 - h00) * u)) * v
