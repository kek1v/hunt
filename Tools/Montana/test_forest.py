import unittest

import numpy as np

from forest import HALF, N, surface, tile


class ForestTests(unittest.TestCase):
    def test_diagonal(self):
        z = np.array([[0, 2], [4, 10]])
        a, b = np.array([.25, .75, .5]), np.array([.75, .25, .5])
        np.testing.assert_allclose(surface(z, a, b), [4.5, 3.5, 5.])

    def test_cell_format_and_exclusions(self):
        def field(value):
            return np.broadcast_to(np.float32(value), (N,N))

        def sample(x, cover):
            return tile(field(900),field(cover),field(0),x,0,np.random.default_rng(9))

        self.assertEqual(sample(0,0).shape,(0,7))
        east = sample(0,1)
        west = sample(-1000,1)
        self.assertGreater(len(east),10000)
        np.testing.assert_array_equal(east,sample(0,1))
        self.assertEqual(east.dtype,np.dtype("<f4"))
        self.assertTrue(np.all(east[:,0]-east[:,5]>0))
        self.assertTrue(np.all(west[:,0]+west[:,5]<0))
        self.assertTrue(np.all((east[:,2]>89960)&(east[:,2]<90000)))
        self.assertEqual(set(east[:,6]),{0,1,2})
        self.assertEqual(HALF*2,N-1)
