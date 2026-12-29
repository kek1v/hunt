import json
import math
import unittest

import numpy as np
from scipy import ndimage as ndi

from canyons import CLIFF_SPECS, OUT, RIVERS, build_hard_protection
from forest import HALF, N, ROOT, STEP
from highlands import DZ
from river_field import RECORD
from rivers import CONFLUENCE_VERTEX, PLAYER_START_M


class CanyonsTests(unittest.TestCase):
    def test_fab_cliff_specs_valid(self):
        for name in ("Fab_TundraFormation", "Fab_GraniteCliff", "Fab_SharpCliff", "Fab_QuarryCliff"):
            self.assertIn(name, CLIFF_SPECS)
            wx, dy, hz, min_z, min_y, max_y, is_open, embed_y = CLIFF_SPECS[name]
            self.assertGreater(wx, 5.0)
            self.assertGreater(hz, 3.0)
            self.assertTrue(is_open)
            self.assertGreater(embed_y, 0.0)

    def test_baked_canyons_invariants(self):
        manifest_path = OUT / "canyons.json"
        if not manifest_path.exists():
            self.skipTest("Run canyons.py first")

        m = json.loads(manifest_path.read_text())
        self.assertGreater(m["raised_vertices"], 500000, "Should sculpt hills & gorges across empty plains")
        self.assertGreater(m["carved_hollow_vertices"], 50000, "Should carve natural hollows/depressions")
        self.assertGreaterEqual(m["max_raise_m"], 25.0)
        self.assertGreaterEqual(m["max_hollow_cut_m"], 6.0)
        self.assertLess(m["flat_plain_after_km2"], m["flat_plain_before_km2"] * 0.65,
                        "Flat valley plains must shrink substantially")
        self.assertLess(m["view_cone_flat_after"], m["view_cone_flat_before"] * 0.65,
                        "User's screenshot view cone must gain dramatic relief")
        self.assertGreater(m["view_cone_cliffs"], 12, "User's view cone should feature prominent Fab cliffs")
        self.assertGreaterEqual(m["reachable_km2"], 620.0)
        self.assertGreater(m["total_cliffs"], 500)
        self.assertGreater(m["total_talus"], 1500)

        # Verify ZERO displacement on ALL wet cells, 16m river buffer, Confluence, PlayerStart, Vistas!
        base_m = np.fromfile(RIVERS / "merged.r16", "<u2").reshape(N, N).astype(np.int32)
        new_m = np.fromfile(OUT / "merged.r16", "<u2").reshape(N, N).astype(np.int32)
        base_u = np.fromfile(RIVERS / "uplift.r16", "<u2").reshape(N, N).astype(np.int32)
        new_u = np.fromfile(OUT / "uplift.r16", "<u2").reshape(N, N).astype(np.int32)
        dz_m = new_m - base_m
        dz_u = new_u - base_u
        self.assertTrue(np.array_equal(dz_m, dz_u), "uplift.r16 and merged.r16 deltas must match identically")

        rec = np.fromfile(RIVERS / "field.bin", RECORD)
        wet = np.zeros((N, N), dtype=bool)
        wet.flat[rec["key"]] = rec["depth"] >= 0
        out_dist = ndi.distance_transform_edt(~wet).astype(np.float32) * STEP
        self.assertFalse(dz_m[wet].any(), "Wet river cells must NEVER move")
        self.assertFalse(dz_m[out_dist <= 16.0].any(), "16m river bank buffer must NEVER move")

        # Confluence C++ automation test vertex
        ci, cj = CONFLUENCE_VERTEX
        self.assertFalse(dz_m[cj - 8 : cj + 9, ci - 8 : ci + 9].any(), "Confluence vertex moved")

        # Player start
        si = round(PLAYER_START_M[0] / STEP) + HALF
        sj = round(PLAYER_START_M[1] / STEP) + HALF
        self.assertFalse(dz_m[sj - 8 : sj + 9, si - 8 : si + 9].any(), "Player Start moved")

        # Vistas spring/cascade/overlook core
        i0 = round(3180.0 / STEP) + HALF
        i1 = round(3965.0 / STEP) + HALF
        j0 = round(-1170.0 / STEP) + HALF
        j1 = round(-780.0 / STEP) + HALF
        self.assertFalse(dz_m[j0:j1, i0:i1].any(), "Vistas protected box moved")

        # Verify cliff_mask matches exclusion & no Fab cliff placed in active wet river
        excl = np.load(OUT / "cliff_mask.npy")
        self.assertEqual(excl.shape, (N, N))
        data = json.loads((OUT / "canyons_data.json").read_text())
        for groups in data["cliffs_4km"].values():
            for kind, rows in groups.items():
                for r in rows:
                    ii = max(0, min(N - 1, round(r[0] / 100.0 / STEP) + HALF))
                    jj = max(0, min(N - 1, round(r[1] / 100.0 / STEP) + HALF))
                    self.assertFalse(wet[jj, ii], f"Cliff {kind} placed inside wet river at ({r[0]}, {r[1]})")
                    self.assertGreater(r[2], 70000.0)
                    self.assertLess(r[2], 210000.0)


if __name__ == "__main__":
    unittest.main()
