import json
import unittest
from pathlib import Path

import numpy as np

from montana_forest import (
    NUM_SPECIES,
    OUT,
    TREE_SPECS,
    sample_woodland_tile,
)
from forest import N


class MontanaForestTests(unittest.TestCase):
    def test_no_legacy_hilltree_or_hemlock(self):
        self.assertEqual(NUM_SPECIES, 21)
        for name, mesh, mats, cull, sink, rad in TREE_SPECS:
            self.assertNotIn("HillTree", mesh, f"Legacy tree forbidden: {name}")
            self.assertNotIn("Hemlock", mesh, f"Legacy hemlock forbidden: {name}")
            self.assertTrue(mesh.startswith("/Game/Environment/Montana/Trees/SM_Montana_"), mesh)
            self.assertIn(0, mats, f"Missing mossy bark override on {name}")
            self.assertGreater(cull, 50000)

    def test_tile_format_and_seam_margin(self):
        z = np.full((N, N), 960.0, dtype=np.float32)
        ones = np.full((N, N), 0.85, dtype=np.float32)
        zeros = np.zeros((N, N), dtype=np.float32)
        hab = dict(
            canopy=ones,
            stand_density=ones,
            grade=np.full((N, N), 0.10, dtype=np.float32),
            pine_w=ones,
            spruce_w=ones,
            larch_w=np.full((N, N), 0.35, dtype=np.float32),
            alder_w=np.full((N, N), 0.30, dtype=np.float32),
            aspen_w=np.full((N, N), 0.35, dtype=np.float32),
            old_growth=np.full((N, N), 0.65, dtype=np.float32),
        )
        pts_e, heroes = sample_woodland_tile(z, hab, 0.0, 0.0, np.random.default_rng(7))
        pts_w, _ = sample_woodland_tile(z, hab, -1000.0, 0.0, np.random.default_rng(7))
        self.assertEqual(pts_e.dtype, np.dtype("<f4"))
        self.assertEqual(pts_e.shape[1], 7)
        self.assertGreater(len(pts_e), 2000)
        # Seam safety: no point's pruning radius crosses 0
        self.assertTrue(np.all(pts_e[:, 0] - pts_e[:, 5] > 0.0))
        self.assertTrue(np.all(pts_w[:, 0] + pts_w[:, 5] < 0.0))
        # All 6 species groups represented
        kinds = set(pts_e[:, 6].astype(int).tolist())
        self.assertTrue(kinds & {0, 1, 2, 3}, "Missing Pine")
        self.assertTrue(kinds & {4, 5, 6, 7}, "Missing Spruce")
        self.assertTrue(kinds & {8, 9, 10}, "Missing Western Larch")
        self.assertTrue(kinds & {11, 12, 13, 14}, "Missing Black Alder")
        self.assertTrue(kinds & {15, 16, 17}, "Missing Quaking Aspen")
        self.assertTrue(kinds & {18, 19, 20}, "Missing Dead Pine Snags")
        # Empty canopy yields empty tile
        hab_empty = dict(hab, canopy=zeros)
        pts_empty, h_empty = sample_woodland_tile(z, hab_empty, 0.0, 0.0, np.random.default_rng(7))
        self.assertEqual(pts_empty.shape, (0, 7))
        self.assertEqual(h_empty, [])

    def test_baked_manifest_if_present(self):
        manifest_path = OUT / "montana_forest.json"
        if not manifest_path.exists():
            return
        m = json.loads(manifest_path.read_text())
        self.assertGreaterEqual(m["forested_frac"], 0.50, "Forest coverage should expand significantly")
        self.assertGreaterEqual(m["hills_forested_frac"], 0.72, "Bare hills should be well forested")
        self.assertGreater(m["total_moss_decals"], 2000)
        self.assertGreater(m["detail_counts"].get("Stump", 0), 3000)
        self.assertGreater(m["detail_counts"].get("FallenLog", 0), 1500)
        for grp in ("Pine", "Spruce", "WesternLarch", "BlackAlder", "QuakingAspen", "DeadPineSnag"):
            self.assertGreater(m["group_counts"][grp], 10000, f"Too few {grp}")


if __name__ == "__main__":
    unittest.main()
