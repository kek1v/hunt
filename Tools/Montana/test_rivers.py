"""Unit tests for Big Hole river geomorphology, deepening, smooth WaterZ, and Poisson placement."""
import unittest
import numpy as np

from rivers import (
    CONFLUENCE_VERTEX,
    DZ,
    _SpatialPoisson,
    build_protection_mask,
    compute_hydrology,
    sculpt_riverbed,
)


class RiverGeomorphologyTests(unittest.TestCase):
    def _curved_channel(self, n=128, step=7.874):
        """Synthetic curved channel turning in a circular arc to verify inner/outer bend math."""
        y, x = np.mgrid[:n, :n].astype(np.float32) * step
        cx, cy = 70.0 * step, 70.0 * step
        r = np.hypot(x - cx, y - cy)
        r0 = 42.0 * step
        hw = 22.0
        half_w_dist = hw - np.abs(r - r0)
        wet = half_w_dist > 0
        surf = np.full((n, n), 1000.0, np.float32)
        depth = np.where(wet, np.clip(0.35 + 0.06 * half_w_dist, 0.1, 1.8), -0.4).astype(np.float32)
        bed = surf - depth
        tx = -(y - cy) / np.maximum(r, 1.0)
        ty = (x - cx) / np.maximum(r, 1.0)
        vx = np.where(wet, tx * 1.1, 0.0).astype(np.float32)
        vy = np.where(wet, ty * 1.1, 0.0).astype(np.float32)
        return bed, surf, depth, vx, vy, r, r0, wet

    def test_deepening_and_meander_asymmetry(self):
        step = 7.874
        bed, surf, depth, vx, vy, r, r0, wet = self._curved_channel(step=step)
        hydro = compute_hydrology(bed, surf, depth, vx, vy, step=step)
        inner = wet & (r < r0 - 6.0) & (r > r0 - 18.0)
        outer = wet & (r > r0 + 6.0) & (r < r0 + 18.0)
        self.assertGreater(hydro["bend_strength"][inner].mean(), 0.25)
        self.assertLess(hydro["bend_strength"][outer].mean(), -0.25)

        prot = np.zeros_like(wet)
        dz_steps, bed_new, depth_new, vx_new, vy_new = sculpt_riverbed(bed, surf, depth, vx, vy, hydro, prot)
        # Rivers become genuinely deeper overall, and outer thalweg cuts substantially deeper than inner bar!
        self.assertGreater(depth_new[wet].mean(), depth[wet].mean() + 0.30)
        self.assertGreater(depth_new[outer].mean(), depth_new[inner].mean() + 0.55)
        # Wide river outermost shoreline ring (in_dist == 1*STEP) stays untouched -> zero 90-deg sawtooth banks!
        shore_ring = wet & (hydro["in_dist"] <= step * 1.01) & (hydro["half_width"] > 12.0)
        self.assertTrue(shore_ring.any())
        self.assertTrue(np.all(dz_steps[shore_ring] == 0))
        # No wet cell pops dry
        self.assertTrue(np.all(depth_new[wet] >= 0.10))
        # Exact bed + depth == surf invariant
        np.testing.assert_allclose(bed_new[wet] + depth_new[wet], surf[wet], atol=1e-4)
        # Quantized to Landscape DZ
        np.testing.assert_allclose(bed_new - bed, dz_steps * DZ, atol=1e-6)
        # Downstream flow direction strictly preserved
        dot = vx_new[wet] * vx[wet] + vy_new[wet] * vy[wet]
        self.assertTrue(np.all(dot > 0))

    def test_poisson_rejection_prevents_overlaps(self):
        p = _SpatialPoisson(cell_m=1.0)
        self.assertTrue(p.try_insert(10.0, 10.0, 2.0))
        self.assertFalse(p.try_insert(11.0, 10.5, 2.0))
        self.assertTrue(p.try_insert(12.5, 10.0, 2.0))

    def test_protection_mask_guards_confluence_and_vistas(self):
        prot = build_protection_mask(4065)
        ci, cj = CONFLUENCE_VERTEX
        self.assertTrue(prot[cj - 2 : cj + 3, ci - 2 : ci + 3].all())

    def test_shallow_creek_smoothing_and_deepening(self):
        """A narrow 1-cell diagonal shallow creek becomes smooth, wider (>=2 cells), and genuinely deep."""
        n, step = 96, 7.874
        y, x = np.mgrid[:n, :n].astype(np.float32) * step
        # Diagonal line y = x
        vec_dist = np.abs(y - x) / np.sqrt(2.0)
        # Legacy 1-cell-wide shallow (0.18 m) staircase cut
        wet = vec_dist <= step * 0.55
        surf = np.full((n, n), 900.0, np.float32)
        bed = np.where(wet, 899.82, 900.35).astype(np.float32)
        depth = np.where(wet, surf - bed, -0.35).astype(np.float32)
        vx = np.where(wet, 0.55, 0.0).astype(np.float32)
        vy = np.where(wet, 0.55, 0.0).astype(np.float32)

        hydro = compute_hydrology(bed, surf, depth, vx, vy, step=step)
        prot = np.zeros((n, n), dtype=bool)
        vec_perm = np.zeros((n, n), dtype=np.float32)
        dz, bed_new, surf_new, depth_new, vx_new, vy_new = sculpt_riverbed(
            bed, surf, depth, vx, vy, hydro, prot, vec_dist=vec_dist, vec_perm=vec_perm
        )
        # Centerline of diagonal creek is now genuinely deep (>= 1.25 m vs 0.18 m!)
        center = (vec_dist < 4.0) & (x > 120) & (x < 620)
        self.assertGreater(depth_new[center].mean(), 1.25)
        # Widened beyond 1-cell staircase so diagonal triangles are Nyquist-smooth!
        wet_new = depth_new > 0
        self.assertGreater(wet_new[15:80, 15:80].sum(), wet[15:80, 15:80].sum() * 1.6)
        # Dry far meadow remains untouched
        far = vec_dist > 40.0
        self.assertTrue(np.all(dz[far] == 0))


if __name__ == "__main__":
    unittest.main()
