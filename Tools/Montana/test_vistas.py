import unittest
import numpy as np
from scipy import ndimage as ndi

from vistas import DZ, STEP, X, Y, VIEWS, headwater, hill, surface


class VistaTests(unittest.TestCase):
    def test_downstream(self):
        h,level,depth,flow = headwater(np.full(X.shape,844.))
        wet = depth>0
        self.assertEqual(ndi.label(wet)[1],1)
        self.assertTrue(wet[:,501-254].any())
        self.assertTrue(np.all(np.diff(level,axis=1)<=0))
        self.assertTrue(np.all(flow[:,:,0][wet]>0))
        np.testing.assert_allclose(np.rint(h[wet]/DZ)*DZ+depth[wet],level[wet])
        self.assertGreater(depth.max(),2.4)

    def test_views(self):
        h = hill(np.full(X.shape,844.),X>3940)
        bed = np.rint(headwater(h)[0]/DZ)*DZ
        for x,y,yaw in VIEWS:
            for t in np.deg2rad(np.arange(yaw-30,yaw+31,5)):
                r = np.arange(0,470,2)
                path = surface(bed,(x+r*np.cos(t))/STEP-254,(y+r*np.sin(t))/STEP+254)
                self.assertGreater(path[0]-path[-1],115)
                self.assertTrue(np.all(path[1:]<path[0]+1.6-.08*r[1:]))
