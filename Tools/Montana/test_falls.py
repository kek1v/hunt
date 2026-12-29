import struct
import tempfile
import unittest
from pathlib import Path

from falls import BOULDERS, POOLS, REACHES, sounds, spray_points, surface_sampler


class FallsTests(unittest.TestCase):
    def test_mesh_diagonal_and_shore(self):
        report = {"n":3,"step_cm":100,"tile":{"vertices":4}}
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder)/"spring.bin"
            rows = [(4,0,100),(5,400,100),(7,800,100),(8,0,-100)]
            path.write_bytes(b"".join(struct.pack("<Iffhh",i,z,d,0,0) for i,z,d in rows))
            sample = surface_sampler(path,report)
        self.assertAlmostEqual(sample(.75,.25),2)
        self.assertAlmostEqual(sample(.25,.75),4)
        self.assertAlmostEqual(sample(.25,.25),0)
        with self.assertRaisesRegex(ValueError,"Dry impact"):
            sample(.75,.75)

    def test_impacts_follow_surface(self):
        def height(x,y):
            return 1000-.3*(x-3500)+.01*y

        points = set(spray_points(height))
        self.assertEqual(len(points),len(BOULDERS)+3*len(POOLS))
        for x,y,z in points:
            self.assertTrue(.3 < z-height(x,y) < .4)

    def test_spatial_audio(self):
        sources = list(sounds(lambda x,y:900))
        falls = [row for row in sources if row[1]==row[2]]
        brook = [row for row in sources if row[1]!=row[2]]
        self.assertEqual([a[:2] for _,a,*_ in falls],list(POOLS))
        self.assertEqual([(a[:2],b[:2]) for _,a,b,*_ in brook],
                         [(a,b) for reach in REACHES for a,b in zip(reach,reach[1:])])
        self.assertGreater(min(row[4] for row in falls),max(row[4] for row in brook))
        for a,b in zip(brook,brook[1:]):
            self.assertNotEqual(a[0],b[0])
