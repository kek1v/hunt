"""Deterministic Pacific Northwest / Rocky Mountain terrain generator for Hunt (UE 5.9).

Generates a 505x505 (504x504 m) heightmap with:
- Encircling ridged mountain walls (Alaska / Montana / Washington valley feel)
- S-curved glacial valley with a broad central alpine hunting clearing
- SW mountain lake basin and a monotonically descending NE->SW creek channel
- Thermal talus relaxation and simple hydraulic gully erosion (pure Python, fast)
- 5 normalized biome weightmaps (Grass, ForestFloor, Dirt, Mud, Rock) with strict
  water-channel exclusion so PCG vegetation never spawns inside water.

Run inside Unreal Editor Python (or via MCP execute_python).
"""

from __future__ import annotations

import math
import random
from typing import Callable, Dict, List, Tuple

import unreal

DEFAULT_SEED = 104729
GRID_SIZE = 505
COARSE_SIZE = 253
CELL_CM = 100.0
ORIGIN_X_CM = -25200.0
ORIGIN_Y_CM = -25200.0
WATER_LEVEL_CM = 0.0

# Lake basin in SW quadrant (world cm)
LAKE_CENTER_X = -10200.0
LAKE_CENTER_Y = 10800.0
LAKE_RX = 6400.0
LAKE_RY = 5000.0

# Central alpine hunting clearing (world cm)
MEADOW_CENTER_X = 600.0
MEADOW_CENTER_Y = -2200.0
MEADOW_RX = 7800.0
MEADOW_RY = 6200.0

# Explicit creek control points: (x_cm, y_cm, water_z_cm, half_width_cm)
STREAM_CONTROL_POINTS: List[Tuple[float, float, float, float]] = [
    (21500.0, -21000.0, 2150.0, 175.0),
    (16800.0, -16200.0, 1520.0, 210.0),
    (12400.0, -11000.0, 980.0, 240.0),
    (8200.0, -6800.0, 620.0, 260.0),
    (4200.0, -2400.0, 420.0, 280.0),
    (400.0, 1800.0, 260.0, 310.0),
    (-2800.0, 5200.0, 110.0, 350.0),
    (-5600.0, 7800.0, 15.0, 420.0),
    (-7600.0, 9400.0, -5.0, 520.0),
]

LAYER_NAMES = ("Grass", "ForestFloor", "Dirt", "Mud", "Rock")


def _smoothstep(edge0: float, edge1: float, x: float) -> float:
    if edge1 == edge0:
        return 0.0
    t = (x - edge0) / (edge1 - edge0)
    if t < 0.0:
        t = 0.0
    elif t > 1.0:
        t = 1.0
    return t * t * (3.0 - 2.0 * t)


def _clamp01(x: float) -> float:
    if x < 0.0:
        return 0.0
    if x > 1.0:
        return 1.0
    return x


class ValueNoise2D:
    """Deterministic tiled value noise for terrain synthesis without numpy."""

    def __init__(self, seed: int) -> None:
        rng = random.Random(seed)
        perm = list(range(256))
        rng.shuffle(perm)
        self.perm = perm + perm

    def _hash(self, ix: int, iy: int) -> float:
        p = self.perm
        return p[(p[ix & 255] + (iy & 255)) & 255] / 255.0

    def noise(self, x: float, y: float) -> float:
        ix = math.floor(x)
        iy = math.floor(y)
        fx = x - ix
        fy = y - iy
        u = fx * fx * (3.0 - 2.0 * fx)
        v = fy * fy * (3.0 - 2.0 * fy)
        a = self._hash(ix, iy)
        b = self._hash(ix + 1, iy)
        c = self._hash(ix, iy + 1)
        d = self._hash(ix + 1, iy + 1)
        ab = a + (b - a) * u
        cd = c + (d - c) * u
        return ab + (cd - ab) * v

    def fbm(self, x: float, y: float, octaves: int = 5, lacunarity: float = 2.03, gain: float = 0.5) -> float:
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

    def ridged_fbm(self, x: float, y: float, octaves: int = 4, lacunarity: float = 2.1, gain: float = 0.52) -> float:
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


def sample_stream_polyline(samples_per_segment: int = 12) -> List[Tuple[float, float, float, float]]:
    """Catmull-Rom smooth spline with guaranteed monotonic non-increasing water_z."""
    pts = STREAM_CONTROL_POINTS
    n = len(pts)
    out: List[Tuple[float, float, float, float]] = []

    def get(i: int) -> Tuple[float, float, float, float]:
        return pts[max(0, min(n - 1, i))]

    for i in range(n - 1):
        p0, p1, p2, p3 = get(i - 1), get(i), get(i + 1), get(i + 2)
        steps = samples_per_segment if i < n - 2 else samples_per_segment + 1
        for s in range(steps):
            t = s / float(samples_per_segment)
            t2 = t * t
            t3 = t2 * t
            vals = []
            for k in range(4):
                v = 0.5 * (
                    (2.0 * p1[k])
                    + (-p0[k] + p2[k]) * t
                    + (2.0 * p0[k] - 5.0 * p1[k] + 4.0 * p2[k] - p3[k]) * t2
                    + (-p0[k] + 3.0 * p1[k] - 3.0 * p2[k] + p3[k]) * t3
                )
                vals.append(v)
            out.append((vals[0], vals[1], vals[2], max(140.0, vals[3])))

    # Enforce monotonic downhill slope on water_z
    running_z = out[0][2]
    mono: List[Tuple[float, float, float, float]] = []
    for x, y, wz, hw in out:
        running_z = min(running_z, wz)
        mono.append((x, y, running_z, hw))
    return mono


def _closest_stream_point(
    x: float, y: float, poly: List[Tuple[float, float, float, float]]
) -> Tuple[float, float, float]:
    """Returns (distance_cm, water_z_cm, half_width_cm) to nearest segment."""
    best_d2 = 1e30
    best_wz = 0.0
    best_hw = 200.0
    for i in range(len(poly) - 1):
        x0, y0, z0, w0 = poly[i]
        x1, y1, z1, w1 = poly[i + 1]
        dx = x1 - x0
        dy = y1 - y0
        l2 = dx * dx + dy * dy
        if l2 < 1e-6:
            t = 0.0
        else:
            t = ((x - x0) * dx + (y - y0) * dy) / l2
            if t < 0.0:
                t = 0.0
            elif t > 1.0:
                t = 1.0
        px = x0 + dx * t
        py = y0 + dy * t
        d2 = (x - px) * (x - px) + (y - py) * (y - py)
        if d2 < best_d2:
            best_d2 = d2
            best_wz = z0 + (z1 - z0) * t
            best_hw = w0 + (w1 - w0) * t
    return math.sqrt(best_d2), best_wz, best_hw


def _thermal_erosion(grid: List[float], size: int, iterations: int, talus_cm: float, rate: float) -> None:
    """Relax slopes steeper than talus_cm across 4 cardinal neighbors."""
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
                total_excess = 0.0
                max_d = 0.0
                if d1 > talus_cm:
                    total_excess += d1
                    if d1 > max_d:
                        max_d = d1
                if d2 > talus_cm:
                    total_excess += d2
                    if d2 > max_d:
                        max_d = d2
                if d3 > talus_cm:
                    total_excess += d3
                    if d3 > max_d:
                        max_d = d3
                if d4 > talus_cm:
                    total_excess += d4
                    if d4 > max_d:
                        max_d = d4
                if total_excess <= 0.0:
                    continue
                move = rate * (max_d - talus_cm)
                inv = move / total_excess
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
        # Mirror border edges from interior neighbors so no cliff wall forms at map rim
        for ix in range(size):
            grid[ix] = grid[size + ix]
            grid[(size - 1) * size + ix] = grid[(size - 2) * size + ix]
        for iy in range(size):
            grid[iy * size] = grid[iy * size + 1]
            grid[iy * size + size - 1] = grid[iy * size + size - 2]


def _hydraulic_droplet_erosion(
    grid: List[float], size: int, droplets: int, seed: int
) -> None:
    """Meter-scale particle-based hydraulic erosion with 3x3 brush to carve smooth gullies."""
    rng = random.Random(seed + 7919)
    # Convert to meters (1 cell = 2.0 m on the 253x253 coarse grid)
    g = [h * 0.01 for h in grid]
    max_steps = 30
    inertia = 0.25
    gravity = 4.0
    evap = 0.04
    erode_rate = 0.06
    deposit_rate = 0.08
    capacity_mult = 1.6
    min_slope = 0.02
    max_erode_m = 0.12

    # Normalized 3x3 smoothing brush (center 0.4, cardinals 0.1, diagonals 0.05)
    brush = (
        (-1, -1, 0.05), (0, -1, 0.10), (1, -1, 0.05),
        (-1,  0, 0.10), (0,  0, 0.40), (1,  0, 0.10),
        (-1,  1, 0.05), (0,  1, 0.10), (1,  1, 0.05),
    )

    for _ in range(droplets):
        px = rng.uniform(2.0, size - 3.0)
        py = rng.uniform(2.0, size - 3.0)
        dir_x = 0.0
        dir_y = 0.0
        speed = 1.0
        water = 1.0
        sediment = 0.0

        for _step in range(max_steps):
            ix = int(px)
            iy = int(py)
            if ix < 2 or ix >= size - 3 or iy < 2 or iy >= size - 3:
                break
            u = px - ix
            v = py - iy
            idx = iy * size + ix
            h00 = g[idx]
            h10 = g[idx + 1]
            h01 = g[idx + size]
            h11 = g[idx + size + 1]

            # Gradient in meters per cell (cell = 2 m -> divide by 2 for slope)
            gx = ((h10 - h00) * (1.0 - v) + (h11 - h01) * v) * 0.5
            gy = ((h01 - h00) * (1.0 - u) + (h11 - h10) * u) * 0.5
            h_old = (h00 * (1.0 - u) + h10 * u) * (1.0 - v) + (h01 * (1.0 - u) + h11 * u) * v

            dir_x = dir_x * inertia - gx * (1.0 - inertia)
            dir_y = dir_y * inertia - gy * (1.0 - inertia)
            norm = math.hypot(dir_x, dir_y)
            if norm < 1e-6:
                angle = rng.uniform(0.0, math.tau)
                dir_x = math.cos(angle)
                dir_y = math.sin(angle)
            else:
                dir_x /= norm
                dir_y /= norm

            nx = px + dir_x
            ny = py + dir_y
            nix = int(nx)
            niy = int(ny)
            if nix < 2 or nix >= size - 3 or niy < 2 or niy >= size - 3:
                break
            nu = nx - nix
            nv = ny - niy
            nidx = niy * size + nix
            nh00 = g[nidx]
            nh10 = g[nidx + 1]
            nh01 = g[nidx + size]
            nh11 = g[nidx + size + 1]
            h_new = (nh00 * (1.0 - nu) + nh10 * nu) * (1.0 - nv) + (nh01 * (1.0 - nu) + nh11 * nu) * nv

            dh = h_new - h_old
            cap = max(-dh, min_slope) * speed * water * capacity_mult

            if sediment > cap or dh > 0.0:
                amt = dh if dh > 0.0 else (sediment - cap) * deposit_rate
                amt = min(amt, sediment)
                sediment -= amt
                g[idx] += amt * (1.0 - u) * (1.0 - v)
                g[idx + 1] += amt * u * (1.0 - v)
                g[idx + size] += amt * (1.0 - u) * v
                g[idx + size + 1] += amt * u * v
            else:
                amt = min((cap - sediment) * erode_rate, max(0.0, -dh * 0.45), max_erode_m)
                sediment += amt
                for bx, by, bw in brush:
                    g[(iy + by) * size + (ix + bx)] -= amt * bw

            speed_sq = speed * speed + max(-dh, 0.0) * gravity
            speed = math.sqrt(max(0.01, min(16.0, speed_sq)))
            water *= (1.0 - evap)
            px = nx
            py = ny

    for i in range(size * size):
        grid[i] = g[i] * 100.0


def _gaussian_smooth(grid: List[float], size: int, passes: int = 2) -> None:
    """Apply gentle 3x3 Gaussian smoothing [1,2,1; 2,4,2; 1,2,1]/16."""
    buf = list(grid)
    for _ in range(passes):
        for iy in range(1, size - 1):
            row = iy * size
            rm = row - size
            rp = row + size
            for ix in range(1, size - 1):
                val = (
                    grid[rm + ix - 1] + 2.0 * grid[rm + ix] + grid[rm + ix + 1]
                    + 2.0 * grid[row + ix - 1] + 4.0 * grid[row + ix] + 2.0 * grid[row + ix + 1]
                    + grid[rp + ix - 1] + 2.0 * grid[rp + ix] + grid[rp + ix + 1]
                ) * (1.0 / 16.0)
                buf[row + ix] = val
        for i in range(size * size):
            grid[i] = buf[i]
        for ix in range(size):
            grid[ix] = grid[size + ix]
            grid[(size - 1) * size + ix] = grid[(size - 2) * size + ix]
        for iy in range(size):
            grid[iy * size] = grid[iy * size + 1]
            grid[iy * size + size - 1] = grid[iy * size + size - 2]


def _upsample_bilinear(coarse: List[float], csize: int, fsize: int) -> List[float]:
    fine = [0.0] * (fsize * fsize)
    scale = (csize - 1) / float(fsize - 1)
    for iy in range(fsize):
        fy = iy * scale
        cy = min(csize - 2, int(fy))
        vy = fy - cy
        row_c = cy * csize
        row_f = iy * fsize
        for ix in range(fsize):
            fx = ix * scale
            cx = min(csize - 2, int(fx))
            vx = fx - cx
            a = coarse[row_c + cx]
            b = coarse[row_c + cx + 1]
            c = coarse[row_c + csize + cx]
            d = coarse[row_c + csize + cx + 1]
            ab = a + (b - a) * vx
            cd = c + (d - c) * vx
            fine[row_f + ix] = ab + (cd - ab) * vy
    return fine


def generate_terrain_data(
    seed: int = DEFAULT_SEED,
) -> Tuple[List[float], Dict[str, List[float]], List[Tuple[float, float, float, float]]]:
    """Synthesize heightmap (world cm), 5 normalized weightmaps, and creek polyline."""
    noise_macro = ValueNoise2D(seed)
    noise_ridge = ValueNoise2D(seed + 131)
    noise_detail = ValueNoise2D(seed + 547)
    noise_biome = ValueNoise2D(seed + 997)

    stream_poly = sample_stream_polyline(samples_per_segment=16)

    # 1. Coarse heightfield synthesis (253x253)
    coarse = [0.0] * (COARSE_SIZE * COARSE_SIZE)
    c_step_cm = CELL_CM * ((GRID_SIZE - 1) / float(COARSE_SIZE - 1))

    for iy in range(COARSE_SIZE):
        y = ORIGIN_Y_CM + iy * c_step_cm
        ny = y / 25200.0  # -1..1
        row = iy * COARSE_SIZE
        for ix in range(COARSE_SIZE):
            x = ORIGIN_X_CM + ix * c_step_cm
            nx = x / 25200.0  # -1..1

            # Macro rolling mountain foothills
            base_fbm = noise_macro.fbm(nx * 2.1 + 1.3, ny * 2.1 - 0.7, octaves=5)
            ridges = noise_ridge.ridged_fbm(nx * 2.6 - 0.4, ny * 2.6 + 1.1, octaves=4)

            # Encircling amphitheater walls: high North, West, East; gently open South edge
            north_wall = _smoothstep(-0.15, -0.95, ny)
            west_wall = _smoothstep(-0.18, -0.98, nx)
            east_wall = _smoothstep(0.18, 0.98, nx)
            south_shoulder = _smoothstep(0.35, 1.0, ny) * 0.45
            rim = max(north_wall, west_wall * 0.92, east_wall * 0.95, south_shoulder)

            # Base valley height + natural rim peaks (up to ~58-68 m on a 504 m map)
            h_cm = 660.0 + base_fbm * 820.0 + rim * (2050.0 + ridges * 3550.0)

            # Carve gentle central hunting meadow clearing
            dm = math.hypot((x - MEADOW_CENTER_X) / MEADOW_RX, (y - MEADOW_CENTER_Y) / MEADOW_RY)
            meadow_mask = 1.0 - _smoothstep(0.35, 1.15, dm)
            meadow_target = 640.0 + noise_macro.fbm(nx * 4.0, ny * 4.0, octaves=3) * 165.0
            h_cm = h_cm * (1.0 - meadow_mask * 0.85) + meadow_target * (meadow_mask * 0.85)

            # Subtle S-valley opening along NE->SW corridor so the creek sits naturally
            sd, wz, hw = _closest_stream_point(x, y, stream_poly)
            valley_mask = 1.0 - _smoothstep(hw + 600.0, hw + 5800.0, sd)
            valley_target = wz + 360.0 + base_fbm * 240.0
            h_cm = h_cm * (1.0 - valley_mask * 0.65) + valley_target * (valley_mask * 0.65)

            coarse[row + ix] = h_cm

    # 2. Meter-scale hydraulic gully erosion + strong thermal talus relaxation
    _hydraulic_droplet_erosion(coarse, COARSE_SIZE, droplets=5000, seed=seed)
    _thermal_erosion(coarse, COARSE_SIZE, iterations=18, talus_cm=125.0, rate=0.35)

    # 3. Upsample to 505x505 + smooth + gentle micro-relief + exact lake & creek carving
    heights = _upsample_bilinear(coarse, COARSE_SIZE, GRID_SIZE)
    _gaussian_smooth(heights, GRID_SIZE, passes=2)

    for iy in range(GRID_SIZE):
        y = ORIGIN_Y_CM + iy * CELL_CM
        ny = y / 25200.0
        row = iy * GRID_SIZE
        for ix in range(GRID_SIZE):
            x = ORIGIN_X_CM + ix * CELL_CM
            nx = x / 25200.0
            idx = row + ix

            h = heights[idx]
            h += noise_detail.fbm(nx * 14.0 + 3.1, ny * 14.0 - 2.3, octaves=3) * 55.0

            # Carve exact creek bed smoothly below monotonic water surface
            sd, wz, hw = _closest_stream_point(x, y, stream_poly)
            if sd < hw + 1150.0:
                bank_t = _smoothstep(hw * 0.55, hw + 1050.0, sd)
                bed_depth = 155.0 + 45.0 * _clamp01((hw - 175.0) / 345.0)
                bed_z = wz - bed_depth * (1.0 - _smoothstep(0.0, hw * 0.9, sd))
                # Gentle bank terrace up to wz + 140 cm at edge
                profile_z = bed_z if sd <= hw else (wz + (sd - hw) * 0.16)
                h = profile_z * (1.0 - bank_t) + h * bank_t

            # Carve SW mountain lake basin cleanly below WATER_LEVEL_CM (0.0)
            warp = noise_biome.fbm(nx * 6.2 - 1.7, ny * 6.2 + 2.4, octaves=3) * 0.16
            dl = math.hypot((x - LAKE_CENTER_X) / LAKE_RX, (y - LAKE_CENTER_Y) / LAKE_RY) + warp
            if dl < 1.55:
                lake_t = 1.0 - _smoothstep(0.42, 1.55, dl)
                # Deepest center -440 cm, sloping through 0 cm near dl ~ 0.92
                lake_target = -440.0 + _smoothstep(0.25, 1.0, dl) * 480.0
                if dl > 0.92:
                    lake_target = 40.0 + (dl - 0.92) * 520.0
                h = h * (1.0 - lake_t) + lake_target * lake_t

            # Keep absolute range safely inside UE default Scale.Z=100 (+/- 25600 cm)
            heights[idx] = max(-2000.0, min(6800.0, h))

    # Final soft talus cap on fine grid so diagonal slopes stay < ~45 deg
    _thermal_erosion(heights, GRID_SIZE, iterations=22, talus_cm=56.0, rate=0.42)
    _gaussian_smooth(heights, GRID_SIZE, passes=4)

    # 4. Compute slope- and biome-driven normalized weightmaps
    w_grass = [0.0] * (GRID_SIZE * GRID_SIZE)
    w_forest = [0.0] * (GRID_SIZE * GRID_SIZE)
    w_dirt = [0.0] * (GRID_SIZE * GRID_SIZE)
    w_mud = [0.0] * (GRID_SIZE * GRID_SIZE)
    w_rock = [0.0] * (GRID_SIZE * GRID_SIZE)

    for iy in range(GRID_SIZE):
        y = ORIGIN_Y_CM + iy * CELL_CM
        ny = y / 25200.0
        row = iy * GRID_SIZE
        ym = max(0, iy - 1) * GRID_SIZE
        yp = min(GRID_SIZE - 1, iy + 1) * GRID_SIZE
        for ix in range(GRID_SIZE):
            x = ORIGIN_X_CM + ix * CELL_CM
            nx = x / 25200.0
            idx = row + ix
            h = heights[idx]
            h_m = h * 0.01

            xm = max(0, ix - 1)
            xp = min(GRID_SIZE - 1, ix + 1)
            dx = (heights[row + xp] - heights[row + xm]) / (2.0 * CELL_CM)
            dy = (heights[yp + ix] - heights[ym + ix]) / (2.0 * CELL_CM)
            slope_deg = math.degrees(math.atan(math.hypot(dx, dy)))

            # Strict water exclusion rule: submerged lake & creek channel -> Mud=1.0
            sd, wz, hw = _closest_stream_point(x, y, stream_poly)
            in_stream_core = sd < (hw + 260.0)
            in_lake_core = h < 140.0
            if in_stream_core or in_lake_core:
                w_mud[idx] = 1.0
                continue

            # Organic biome patches
            patch = noise_biome.fbm(nx * 5.2 + 0.8, ny * 5.2 - 1.4, octaves=4) * 0.5 + 0.5
            trail = abs(noise_biome.fbm(nx * 3.8 - 2.2, ny * 3.8 + 0.6, octaves=3))

            dm = math.hypot((x - MEADOW_CENTER_X) / MEADOW_RX, (y - MEADOW_CENTER_Y) / MEADOW_RY)
            in_meadow = 1.0 - _smoothstep(0.52, 1.08, dm)

            # Rock on steeper slopes (>26 deg) and upper alpine ridges (>44 m)
            rock = _smoothstep(26.0, 35.0, slope_deg)
            rock = max(rock, _smoothstep(42.0, 54.0, h_m) * (0.45 + 0.55 * _smoothstep(16.0, 28.0, slope_deg)))
            rock = max(rock, _smoothstep(50.0, 62.0, h_m))

            # Mud along wet lake shore and creek banks
            mud = 1.0 - _smoothstep(140.0, 260.0, h)
            mud = max(mud, 1.0 - _smoothstep(hw + 250.0, hw + 540.0, sd))

            # Grass in central hunting meadow + generous sunny sub-alpine clearings
            clearing = _smoothstep(0.50, 0.70, patch) * (1.0 - _smoothstep(28.0, 42.0, h_m))
            grass = max(in_meadow, clearing) * (1.0 - _smoothstep(20.0, 28.0, slope_deg))
            grass *= (1.0 - _smoothstep(0.30, 0.75, rock))
            grass *= (1.0 - _smoothstep(0.45, 0.90, mud))

            # ForestFloor dominates habitable conifer slopes
            forest = (1.0 - _smoothstep(29.0, 38.0, slope_deg)) * (1.0 - _smoothstep(46.0, 58.0, h_m))
            forest *= (1.0 - grass * 0.88)
            forest *= (1.0 - rock)
            forest *= (1.0 - mud)

            # Dirt accents along ridges/dry game-trail bands/transitions
            dirt = (1.0 - _smoothstep(0.0, 0.08, trail)) * 0.45 * (1.0 - _smoothstep(28.0, 38.0, slope_deg))
            dirt *= (1.0 - mud) * (1.0 - rock * 0.8)
            dirt += (1.0 - _smoothstep(0.18, 0.55, abs(grass - forest))) * 0.12 * (1.0 - rock) * (1.0 - mud)

            total = grass + forest + dirt + mud + rock
            if total <= 1e-5:
                w_forest[idx] = 1.0
            else:
                inv = 1.0 / total
                w_grass[idx] = grass * inv
                w_forest[idx] = forest * inv
                w_dirt[idx] = dirt * inv
                w_mud[idx] = mud * inv
                w_rock[idx] = rock * inv

    weightmaps = {
        "Grass": w_grass,
        "ForestFloor": w_forest,
        "Dirt": w_dirt,
        "Mud": w_mud,
        "Rock": w_rock,
    }
    return heights, weightmaps, stream_poly


def sample_height_at_world(heights: List[float], x_cm: float, y_cm: float) -> float:
    fx = (x_cm - ORIGIN_X_CM) / CELL_CM
    fy = (y_cm - ORIGIN_Y_CM) / CELL_CM
    ix = max(0, min(GRID_SIZE - 2, int(fx)))
    iy = max(0, min(GRID_SIZE - 2, int(fy)))
    u = _clamp01(fx - ix)
    v = _clamp01(fy - iy)
    idx = iy * GRID_SIZE + ix
    h00 = heights[idx]
    h10 = heights[idx + 1]
    h01 = heights[idx + GRID_SIZE]
    h11 = heights[idx + GRID_SIZE + 1]
    ab = h00 + (h10 - h00) * u
    cd = h01 + (h11 - h01) * u
    return ab + (cd - ab) * v


def rebuild_lake_mesh(
    asset_path: str = "/Game/Environment/Meshes/SM_HuntLakeMesh",
    size_x_cm: float = 16500.0,
    size_y_cm: float = 14000.0,
    subdiv_x: int = 110,
    subdiv_y: int = 110,
) -> unreal.StaticMesh:
    """Build a subdivided horizontal lake grid facing +Z for smooth 3D waves and GPU ripples."""
    dyn_mesh = unreal.DynamicMesh()
    mesh_buffers = unreal.GeometryScriptSimpleMeshBuffers()
    vertices: List[unreal.Vector] = []
    normals: List[unreal.Vector] = []
    uv0: List[unreal.Vector2D] = []
    triangles: List[unreal.IntVector] = []

    half_x = size_x_cm * 0.5
    half_y = size_y_cm * 0.5
    nx = subdiv_x + 1
    ny = subdiv_y + 1
    for iy in range(ny):
        v = iy / float(subdiv_y)
        y = -half_y + v * size_y_cm
        for ix in range(nx):
            u = ix / float(subdiv_x)
            x = -half_x + u * size_x_cm
            vertices.append(unreal.Vector(x, y, 0.0))
            normals.append(unreal.Vector(0.0, 0.0, 1.0))
            uv0.append(unreal.Vector2D(u, v))

    for iy in range(subdiv_y):
        for ix in range(subdiv_x):
            i0 = iy * nx + ix
            i1 = i0 + 1
            i2 = i0 + nx
            i3 = i2 + 1
            triangles.append(unreal.IntVector(i0, i2, i1))
            triangles.append(unreal.IntVector(i1, i2, i3))

    mesh_buffers.vertices = vertices
    mesh_buffers.normals = normals
    mesh_buffers.uv0 = uv0
    mesh_buffers.triangles = triangles

    unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(dyn_mesh, mesh_buffers, 0)
    unreal.GeometryScript_Normals.recompute_normals(dyn_mesh, unreal.GeometryScriptCalculateNormalsOptions())

    sm = unreal.EditorAssetLibrary.load_asset(asset_path)
    if sm is None:
        create_opts = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
        create_opts.enable_recompute_normals = False
        create_opts.enable_recompute_tangents = True
        sm, _outcome = unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(
            dyn_mesh, asset_path, create_opts
        )
    else:
        copy_opts = unreal.GeometryScriptCopyMeshToAssetOptions()
        copy_opts.enable_recompute_normals = False
        copy_opts.enable_recompute_tangents = True
        copy_opts.replace_materials = False
        unreal.GeometryScript_AssetUtils.copy_mesh_to_static_mesh(
            dyn_mesh, sm, copy_opts, unreal.GeometryScriptMeshWriteLOD(), use_section_materials=False
        )

    unreal.EditorAssetLibrary.save_loaded_asset(sm)
    return sm


def rebuild_stream_mesh(
    stream_poly: List[Tuple[float, float, float, float]],
    asset_path: str = "/Game/Environment/Meshes/SM_HuntStreamMesh",
    cross_segments: int = 16,
) -> unreal.StaticMesh:
    """Build a continuous subdivided flowing water ribbon mesh facing +Z."""
    dyn_mesh = unreal.DynamicMesh()
    n = len(stream_poly)
    dist_accum = [0.0] * n
    row_stride = cross_segments + 1

    mesh_buffers = unreal.GeometryScriptSimpleMeshBuffers()
    vertices: List[unreal.Vector] = []
    normals: List[unreal.Vector] = []
    uv0: List[unreal.Vector2D] = []
    triangles: List[unreal.IntVector] = []

    for i in range(n):
        x, y, wz, hw = stream_poly[i]
        if i > 0:
            px, py, _, _ = stream_poly[i - 1]
            dist_accum[i] = dist_accum[i - 1] + math.hypot(x - px, y - py)
        if i == 0:
            tx = stream_poly[1][0] - x
            ty = stream_poly[1][1] - y
        elif i == n - 1:
            tx = x - stream_poly[n - 2][0]
            ty = y - stream_poly[n - 2][1]
        else:
            tx = stream_poly[i + 1][0] - stream_poly[i - 1][0]
            ty = stream_poly[i + 1][1] - stream_poly[i - 1][1]
        tl = math.hypot(tx, ty) or 1.0
        nx = -ty / tl
        ny = tx / tl
        # Slightly wider than carved bank edge so water tucks cleanly under terrain banks
        w = hw + 170.0
        v_coord = dist_accum[i] / 600.0
        for c in range(row_stride):
            u_coord = c / float(cross_segments)
            lat = (1.0 - 2.0 * u_coord) * w
            vertices.append(unreal.Vector(x + nx * lat, y + ny * lat, wz))
            normals.append(unreal.Vector(0.0, 0.0, 1.0))
            uv0.append(unreal.Vector2D(u_coord, v_coord))

    for i in range(n - 1):
        base = i * row_stride
        nxt = (i + 1) * row_stride
        for c in range(cross_segments):
            i0 = base + c
            i1 = i0 + 1
            i2 = nxt + c
            i3 = i2 + 1
            # Counter-clockwise viewed from +Z for UE upward facing normal
            triangles.append(unreal.IntVector(i0, i2, i1))
            triangles.append(unreal.IntVector(i1, i2, i3))

    mesh_buffers.vertices = vertices
    mesh_buffers.normals = normals
    mesh_buffers.uv0 = uv0
    mesh_buffers.triangles = triangles

    unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(dyn_mesh, mesh_buffers, 0)
    unreal.GeometryScript_Normals.recompute_normals(dyn_mesh, unreal.GeometryScriptCalculateNormalsOptions())

    sm = unreal.EditorAssetLibrary.load_asset(asset_path)
    if sm is None:
        create_opts = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
        create_opts.enable_recompute_normals = False
        create_opts.enable_recompute_tangents = True
        sm, _outcome = unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(
            dyn_mesh, asset_path, create_opts
        )
    else:
        copy_opts = unreal.GeometryScriptCopyMeshToAssetOptions()
        copy_opts.enable_recompute_normals = False
        copy_opts.enable_recompute_tangents = True
        copy_opts.replace_materials = False
        target_lod = unreal.GeometryScriptMeshWriteLOD()
        unreal.GeometryScript_AssetUtils.copy_mesh_to_static_mesh(
            dyn_mesh, sm, copy_opts, target_lod, use_section_materials=False
        )

    unreal.EditorAssetLibrary.save_loaded_asset(sm)
    return sm


def apply_to_current_level(seed: int = DEFAULT_SEED) -> dict:
    heights, weightmaps, stream_poly = generate_terrain_data(seed)

    actor_sub = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
    ls_sub = unreal.get_editor_subsystem(unreal.LandscapeEditorSubsystem)

    actors_by_label = {a.get_actor_label(): a for a in actor_sub.get_all_level_actors()}
    landscape = actors_by_label.get("HuntTerrain_Landscape")
    if landscape is None:
        raise RuntimeError("HuntTerrain_Landscape not found in current level")

    edit_layers = landscape.get_edit_layers()
    if not edit_layers:
        raise RuntimeError("HuntTerrain_Landscape has no edit layers")
    edit_layer_name = edit_layers[0].get_layer_name()

    ls_sub.set_heightmap_data(landscape, edit_layer_name, heights)
    for lname in LAYER_NAMES:
        ls_sub.set_weightmap_data(landscape, edit_layer_name, lname, weightmaps[lname])
    landscape.force_layers_full_update()

    # Prefer flowing water material instances with player ripples; fall back to Frostscape MI_Water
    mi_lake = unreal.EditorAssetLibrary.load_asset("/Game/Environment/Materials/MI_HuntLakeWater")
    mi_stream = unreal.EditorAssetLibrary.load_asset("/Game/Environment/Materials/MI_HuntStreamWater")
    mi_water = unreal.EditorAssetLibrary.load_asset("/Game/Frostscape/Materials/MI_Water")
    fallback_water = unreal.EditorAssetLibrary.load_asset("/Game/Environment/Materials/M_HuntWater")
    lake_mat = mi_lake if mi_lake is not None else (mi_water if mi_water is not None else fallback_water)
    stream_mat = mi_stream if mi_stream is not None else (mi_water if mi_water is not None else fallback_water)
    water_mat = stream_mat

    lake_sm = rebuild_lake_mesh()
    pond = actors_by_label.get("Pond_Water")
    if pond is not None:
        pond.set_actor_location(unreal.Vector(LAKE_CENTER_X, LAKE_CENTER_Y, WATER_LEVEL_CM), False, False)
        pond.set_actor_rotation(unreal.Rotator(roll=0.0, pitch=0.0, yaw=0.0), False)
        pond.set_actor_scale3d(unreal.Vector(1.0, 1.0, 1.0))
        if pond.static_mesh_component is not None:
            pond.static_mesh_component.set_static_mesh(lake_sm)
            if lake_mat is not None:
                pond.static_mesh_component.set_material(0, lake_mat)

    stream_sm = rebuild_stream_mesh(stream_poly)
    stream_actor = actors_by_label.get("Stream_Water_Ribbon")
    if stream_actor is not None:
        stream_actor.set_actor_location(unreal.Vector(0.0, 0.0, 0.0), False, False)
        stream_actor.set_actor_rotation(unreal.Rotator(roll=0.0, pitch=0.0, yaw=0.0), False)
        stream_actor.set_actor_scale3d(unreal.Vector(1.0, 1.0, 1.0))
        if stream_actor.static_mesh_component is not None:
            stream_actor.static_mesh_component.set_static_mesh(stream_sm)
            if stream_mat is not None:
                stream_actor.static_mesh_component.set_material(0, stream_mat)

    # Keep analytic physics water bodies synchronized when present
    lake_body = actors_by_label.get("HuntWater_Lake")
    if lake_body is not None:
        lake_body.set_actor_location(unreal.Vector(LAKE_CENTER_X, LAKE_CENTER_Y, WATER_LEVEL_CM), False, False)
        lake_body.set_actor_rotation(unreal.Rotator(roll=0.0, pitch=0.0, yaw=0.0), False)

    stream_body = actors_by_label.get("HuntWater_Stream")
    if stream_body is not None and hasattr(stream_body, "set_spline_points_world"):
        stream_body.set_spline_points_world([unreal.Vector(x, y, wz) for (x, y, wz, _hw) in stream_poly])

    # Remove old placeholder HISM_* actors now that PCG owns procedural scattering
    removed_hisms: List[str] = []
    for label, act in list(actors_by_label.items()):
        if label.startswith("HISM_"):
            actor_sub.destroy_actor(act)
            removed_hisms.append(label)

    # Reposition PlayerStart onto the central alpine clearing looking SW toward lake & peaks
    player_start = actors_by_label.get("PlayerStart_CentralMeadow")
    ps_loc = None
    if player_start is not None:
        pz = sample_height_at_world(heights, MEADOW_CENTER_X, MEADOW_CENTER_Y) + 105.0
        ps_loc = [round(MEADOW_CENTER_X, 1), round(MEADOW_CENTER_Y, 1), round(pz, 1)]
        dx = LAKE_CENTER_X - MEADOW_CENTER_X
        dy = LAKE_CENTER_Y - MEADOW_CENTER_Y
        yaw_deg = math.degrees(math.atan2(dy, dx))
        player_start.set_actor_location(unreal.Vector(MEADOW_CENTER_X, MEADOW_CENTER_Y, pz), False, False)
        player_start.set_actor_rotation(unreal.Rotator(roll=0.0, pitch=0.0, yaw=yaw_deg), False)

    # Compute summary stats including slope sanity metrics
    h_min = min(heights)
    h_max = max(heights)
    slopes: List[float] = []
    over_40 = 0
    for iy in range(1, GRID_SIZE - 1):
        row = iy * GRID_SIZE
        ym = row - GRID_SIZE
        yp = row + GRID_SIZE
        for ix in range(1, GRID_SIZE - 1):
            dx = (heights[row + ix + 1] - heights[row + ix - 1]) / (2.0 * CELL_CM)
            dy = (heights[yp + ix] - heights[ym + ix]) / (2.0 * CELL_CM)
            sd_deg = math.degrees(math.atan(math.hypot(dx, dy)))
            slopes.append(sd_deg)
            if sd_deg > 40.0:
                over_40 += 1
    slopes.sort()
    p99_slope = slopes[int(len(slopes) * 0.99)] if slopes else 0.0
    max_slope = slopes[-1] if slopes else 0.0
    pct_over_40 = (100.0 * over_40 / len(slopes)) if slopes else 0.0

    avg_weights = {k: round(sum(v) / len(v), 3) for k, v in weightmaps.items()}
    return {
        "seed": seed,
        "edit_layer_name": str(edit_layer_name),
        "height_range_m": [round(h_min * 0.01, 2), round(h_max * 0.01, 2)],
        "max_slope_deg": round(max_slope, 2),
        "p99_slope_deg": round(p99_slope, 2),
        "pct_over_40_deg": round(pct_over_40, 3),
        "stream_segments": len(stream_poly),
        "water_material": water_mat.get_path_name() if water_mat else None,
        "avg_weights": avg_weights,
        "removed_hisms": removed_hisms,
        "player_start_loc": ps_loc,
    }


if __name__ == "__main__":
    result = apply_to_current_level(DEFAULT_SEED)
    unreal.log(f"[HuntPNW] Terrain generated: {result}")
