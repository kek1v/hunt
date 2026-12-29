import json
import unittest

import numpy as np

from timber import HERE, fields, mix


class TimberTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.cfg = json.loads((HERE/"timber.json").read_text())
        cls.grids = fields(cls.cfg["seed"])
        cls.source = np.random.default_rng(12).random((64000,7),dtype=np.float32)
        cls.source[:,:2] *= 100000
        cls.source[:,4] += .55
        cls.source[:,6] = np.arange(len(cls.source))%4
        cls.out = mix(cls.source,"16_16",cls.cfg,cls.grids)

    def test_pruning_and_reference(self):
        np.testing.assert_array_equal(self.out[:,[0,1,2,3,5]],self.source[:,[0,1,2,3,5]])
        leafy = self.source[:,6]==3
        np.testing.assert_array_equal(self.out[leafy],self.source[leafy])
        np.testing.assert_array_equal(self.out,mix(self.source,"16_16",self.cfg,self.grids))

    def test_patches_and_rarity(self):
        x,y,_,_,scale,_,kind = self.out.T
        self.assertEqual(set(kind),set(range(11)))
        self.assertTrue(np.all((scale>0)&(scale<2)))
        self.assertLess(np.mean(kind>=9),.008)
        self.assertGreater(np.mean(kind>=6),.01)
        rate,_,_ = np.histogram2d(x,y,10,weights=kind>=6)
        self.assertGreater(np.std(rate),np.mean(rate)*.38)


if __name__=="__main__":
    unittest.main()
