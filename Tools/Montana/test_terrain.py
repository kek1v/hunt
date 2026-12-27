import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

import numpy as np
import rasterio as rio

from terrain import HERE, encode, layout, mosaic, read_tiles, ue_transform, write_tiles
from survey_layers import profile, bed_delta
from valley import CFG, reachable
from river_field import RECORD, write_surface
from highlands import relief


class TerrainTests(unittest.TestCase):
    def test_ridges_protect_bank_and_boundary(self):
        z = np.full((257,257), 930, dtype=np.float32)
        distance = np.full_like(z, 800)
        distance[:,98:104] = 20
        hills = relief(z, distance, 125)
        self.assertFalse(hills[:,98:104].any())
        self.assertFalse(hills[:16,:].any() or hills[:,-16:].any())
        self.assertGreater(hills.max(), 45)
        self.assertGreaterEqual(hills.min(), 0)

    def test_junction_at_four_tile_corner(self):
        j,i = np.indices((33,33))
        depth = np.where((i == 16) | ((j == 16) & (i < 16)), 1., -.1)
        report = write_surface(200-j*.01,depth,np.stack([j*.01,i*.01]),2,self.folder)
        field = np.fromfile(self.folder/"field.bin", RECORD)
        counts = np.zeros(len(field), np.int32)
        faces = set()
        for tile in report["tiles"]:
            with (self.folder/(tile["name"]+".bin")).open("rb") as stream:
                local = np.fromfile(stream, RECORD, count=tile["vertices"])
                tri = np.fromfile(stream,"<i4").reshape(-1,3)
            index = np.searchsorted(field["key"],local["key"])
            np.testing.assert_array_equal(local,field[index])
            counts[index] += 1
            for face in index[tri]:
                faces.add(tuple(sorted(face)))
        self.assertEqual(len(faces),report["triangles"])
        self.assertEqual(counts[field["key"] == 16*33+16].item(),4)

    def test_valley_bounds(self):
        n, step, tf = layout(CFG)
        self.assertEqual(tf @ (n-0.5, n-0.5), (318000, 5034000))
        self.assertAlmostEqual(step*(n-1), 32000)
        self.assertEqual(ue_transform(CFG, step)["center_cm"], [0, 0, 153600])

    def test_pass_and_ridge(self):
        axis = np.arange(400) - 200
        z = np.clip((np.hypot(axis, axis[:,None])-192)*25, -250, 0)
        self.assertTrue(reachable(z, 8)[200,200])
        z[:26,195:205] = -250
        with self.assertRaisesRegex(ValueError, "Pass through perimeter"):
            reachable(z, 8)

    def setUp(self):
        self.tmp = TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.folder = Path(self.tmp.name)
        self.cfg = json.loads((HERE/"bull_lake.json").read_text())

    def test_layout_and_axes(self):
        n, step, tf = layout(self.cfg)
        self.assertEqual(n, 4065)
        self.assertAlmostEqual(step*(n-1), 4000)
        self.assertEqual(tf @ (0.5, 0.5), tuple(self.cfg["northwest_m"]))
        self.assertEqual(tf @ (n-0.5, n-0.5), (588500, 5343500))
        offset = ue_transform(self.cfg, step)
        self.assertEqual(offset["center_cm"], [0, 0, 51200])
        self.assertEqual(offset["scale_cm"][2], 600)

    def test_global_scale(self):
        h = np.array([0., 712.9, 1536., 3071.94])
        code = encode(h, [0, 3072])
        self.assertEqual(code[2], 32768)
        self.assertEqual(code.dtype.str, "<u2")
        decoded = (code.astype(float)-32768)*600/128/100 + 1536
        np.testing.assert_allclose(h, decoded, atol=0.0234375)
        for bad in [np.nan, np.inf, -1, 3072]:
            with self.assertRaises(ValueError):
                encode(np.array([bad]), [0, 3072])

    def test_tiles_and_seam_corruption(self):
        a = np.arange(81, dtype="<u2").reshape(9, 9)
        for shared, count in [(True, 2), (False, 3)]:
            folder = self.folder/str(count)
            write_tiles(folder, a, count, shared)
            np.testing.assert_array_equal(a, read_tiles(folder, 9, count, shared))
            if shared:
                for name in ["dem_x0_y1.r16", "dem_x1_y0.r16"]:
                    t = folder/name
                    raw = t.read_bytes()
                    t.write_bytes(b"\xff\xff" + raw[2:])
                    with self.assertRaisesRegex(ValueError, "edge"):
                        read_tiles(folder, 9, count, shared)
                    t.write_bytes(raw)
            (folder/"dem_x0_y0.r16").unlink()
            with self.assertRaises(ValueError):
                read_tiles(folder, 9, count, shared)

    def test_mosaic_and_missing_coverage(self):
        tf = rio.Affine(1, 0, 580000, 0, -1, 5348000)
        sources = []
        for x in (0, 4):
            path = self.folder/f"{x}.tif"
            with rio.open(path, "w", driver="GTiff", width=4, height=4, count=1,
                          dtype="float32", crs="EPSG:26911", nodata=-9999,
                          transform=tf @ rio.Affine.translation(x, 0)) as dst:
                dst.write(np.full((4,4), x+720, "float32"), 1)
            sources.append(path)
        with self.assertRaisesRegex(ValueError, "missing samples"):
            mosaic(sources[:1], 26911, (4,8), tf)
        z = mosaic(sources, 26911, (4,8), tf)
        np.testing.assert_array_equal(z[0], [720]*4+[724]*4)

    def test_confluence(self):
        a = profile(np.array([130.1, 118, 122, 104, 105.1]))
        b = profile(np.array([105.1, 106, 102, 99.8]))
        self.assertTrue(np.all(np.diff(np.r_[a, b]) <= 0))
        self.assertEqual(a[-1], b[0])
        with self.assertRaises(ValueError):
            profile(np.array([20, 25]))

    def test_edit_layer(self):
        ids = np.zeros((70, 70), dtype="uint8")
        ids[:25, :25] = 1
        ids[48, :] = 2
        ids[68, :] = 4
        delta = bed_delta(ids, 1, 0.046875)
        self.assertEqual(delta.max(), 32768)
        self.assertLess(delta[15,15], delta[48,50])
        self.assertLess(delta[48,50], 32768)
        self.assertEqual(delta[68,50], 32768)
