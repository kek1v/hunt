"""Unit tests for the 15%-area Montana Post-Wildfire Burn Scar biome generator."""
import json
import unittest
from pathlib import Path

import numpy as np
from PIL import Image

from burn_scar import (
    ALL_TREE_SPECS,
    BURN_TREE_SPECS,
    NUM_ALL_SPECIES,
    OUT,
    TARGET_PLAYABLE_FRACTION,
    sample_burn_woodland_tile,
)
from forest import N
from montana_forest import NUM_SPECIES as BASE_NUM_SPECIES


class BurnScarTests(unittest.TestCase):
    def test_species_specs_valid_and_clean(self):
        self.assertEqual(NUM_ALL_SPECIES, BASE_NUM_SPECIES + len(BURN_TREE_SPECS))
        self.assertEqual(len(BURN_TREE_SPECS), 9)
        for name, mesh, mats, cull, sink, rad in ALL_TREE_SPECS:
            self.assertNotIn("HillTree", mesh, f"Legacy HillTree forbidden: {name}")
            self.assertNotIn("Hemlock", mesh, f"Legacy Hemlock forbidden: {name}")
            self.assertTrue(mesh.startswith("/Game/Environment/Montana/Trees/SM_Montana_"), mesh)
            self.assertIn(0, mats, f"Missing bark material override on {name}")
            self.assertGreater(cull, 50000)

    def test_seamless_tree_transition_and_tile_margins(self):
        z = np.full((N, N), 950.0, dtype=np.float32)
        ones = np.full((N, N), 0.85, dtype=np.float32)
        hab = dict(
            canopy=ones,
            stand_density=ones,
            grade=np.full((N, N), 0.10, dtype=np.float32),
            pine_w=ones,
            spruce_w=ones,
            larch_w=np.full((N, N), 0.30, dtype=np.float32),
            alder_w=np.full((N, N), 0.25, dtype=np.float32),
            aspen_w=np.full((N, N), 0.30, dtype=np.float32),
            old_growth=np.full((N, N), 0.55, dtype=np.float32),
        )

        def run_with_burn(burn_val: float):
            bf = dict(
                burn=np.full((N, N), burn_val, dtype=np.float32),
                ash=np.full((N, N), burn_val * 0.7, dtype=np.float32),
                snag_mosaic=np.zeros((N, N), dtype=np.float32),
                dist_water=np.full((N, N), 120.0, dtype=np.float32),
            )
            return sample_burn_woodland_tile(z, hab, bf, 0.0, 0.0, np.random.default_rng(19))

        # 1. Outside burn (burn=0.0): 100% green Montana forest, ZERO burnt snags!
        pts_green, _ = run_with_burn(0.0)
        self.assertGreater(len(pts_green), 1500)
        self.assertTrue(np.all(pts_green[:, 6] < BASE_NUM_SPECIES))

        # 2. Mid transition ecotone (burn=0.5): smooth organic mix of live green trees + burnt snags!
        pts_mid, _ = run_with_burn(0.5)
        burnt_frac_mid = float((pts_mid[:, 6] >= BASE_NUM_SPECIES).mean())
        self.assertGreater(burnt_frac_mid, 0.30, "Transition must mix burnt snags")
        self.assertLess(burnt_frac_mid, 0.75, "Transition must retain green trees")

        # 3. Core burn scar (burn=1.0): predominantly standing burnt conifer snags (>= 90%), seam-safe!
        pts_core, _ = run_with_burn(1.0)
        burnt_frac_core = float((pts_core[:, 6] >= BASE_NUM_SPECIES).mean())
        self.assertGreaterEqual(burnt_frac_core, 0.90, "Core burn must be dominated by burnt snags")
        # Tile seam safety: no point's pruning radius crosses X=0 or X=1000m
        self.assertTrue(np.all(pts_core[:, 0] - pts_core[:, 5] > 0.0))
        self.assertTrue(np.all(pts_core[:, 0] + pts_core[:, 5] < 100000.0))
        # All 9 burnt snag species variants represented
        core_kinds = set(pts_core[:, 6].astype(int).tolist())
        for k in range(BASE_NUM_SPECIES, NUM_ALL_SPECIES):
            self.assertIn(k, core_kinds, f"Missing burnt snag slot {k}")

    def test_baked_manifest_area_15_percent_and_invariants(self):
        manifest_path = OUT / "burn_scar.json"
        if not manifest_path.exists():
            self.skipTest("Run burn_scar.py first")

        m = json.loads(manifest_path.read_text())
        # Exact 15% of playable interior area (excluding boundary mountains!)
        self.assertGreater(m["playable_interior_km2"], 800.0)
        self.assertLess(m["playable_interior_km2"], 920.0)
        self.assertAlmostEqual(m["burn_ge50_frac"], TARGET_PLAYABLE_FRACTION, delta=0.002)
        self.assertAlmostEqual(m["burn_integral_frac"], TARGET_PLAYABLE_FRACTION, delta=0.006)
        self.assertGreater(m["transition_belt_km2"], 15.0, "Needs wide seamless transition belt")
        self.assertGreater(m["min_dist_protected_m"], 2500.0, "Must keep safe buffer from PlayerStart/Vistas/Confluence")
        self.assertGreater(m["burnt_snag_candidates"], 250000)
        self.assertGreater(m["detail_counts"].get("BurnLogChar", 0), 2500)
        self.assertGreater(m["detail_counts"].get("BurnLogBleached", 0), 800)
        self.assertGreater(m["detail_counts"].get("BurnStump", 0), 2500)

        # Verify T_BigHoleBurnMask.png dimensions & zero out-of-bounds leakage
        mask_img = np.array(Image.open(OUT / "T_BigHoleBurnMask.png"))
        self.assertEqual(mask_img.shape, (4096, 4096, 3))
        # Boundary edge pixels (outer mountain rim) must be strictly zero
        self.assertEqual(int(mask_img[0, :, 0].max()), 0)
        self.assertEqual(int(mask_img[N - 1, :, 0].max()), 0)
        self.assertEqual(int(mask_img[:, 0, 0].max()), 0)
        self.assertEqual(int(mask_img[:, N - 1, 0].max()), 0)


if __name__ == "__main__":
    unittest.main()
