import unittest

import numpy as np

from iq4af.projector import prepare, guarded_measure, measure, full_measure
from iq4af.reference import features, Reject
from iq4af.simulate import PROFILE, chart


class ProjectionCacheTests(unittest.TestCase):
    def setUp(self):
        self.rng = np.random.default_rng(987)
        self.profile = dict(PROFILE, roi=[15, 17, 182, 130], phases=["EE","OE","OO"])
        self.template_roi = chart(self.rng,.5)[17:147,15:197]
        self.crop = chart(self.rng,1)[17:147,15:197]
        self.template = features(self.template_roi, self.profile)[0]
        self.template /= np.mean(self.template*self.template)

    def test_phase_parity_non_square_and_different_input(self):
        plan = prepare(self.template, self.profile)
        self.assertFalse(plan.weights.flags.writeable)
        for delta in (0, .5, 1, 2):
            roi = chart(self.rng, delta)[17:147,15:197]
            direct = full_measure(roi, self.profile, self.template)
            cached = measure(roi, plan)
            np.testing.assert_allclose(direct[:2],cached[:2], atol=2e-6, rtol=0)
            np.testing.assert_array_equal(direct[2],cached[2])

    def test_oracle_used_at_threshold(self):
        plan = prepare(self.template, self.profile)
        direct = full_measure(self.crop, self.profile, self.template)
        ref = {"upper_cut":direct[0]+.00001, "lower_cut":direct[0]-.2}
        guarded = guarded_measure(self.crop,plan,self.template,self.profile,ref)
        self.assertTrue(guarded[-1])
        self.assertEqual(guarded[:2],direct[:2])

    def test_clipping_and_unknown_layout(self):
        plan = prepare(self.template, self.profile)
        self.crop[:8] = 65535
        with self.assertRaisesRegex(Reject, "clipped"):
            measure(self.crop, plan)
        with self.assertRaises(ValueError):
            measure(self.crop.T, plan)
        with self.assertRaises(ValueError):
            prepare(self.template, dict(self.profile, phases=["EO"]))

    def test_mono_sensor(self):
        profile = dict(format="mono8", black=2, white=255, size=[64, 68],
                       active=[0,0,64,68], roi=[0,0,64,68])
        roi = self.rng.integers(18,220,(68,64),dtype=np.uint16)
        tmpl = features(roi,profile)[0]
        plan = prepare(tmpl,profile)
        np.testing.assert_allclose(measure(roi,plan)[:2],full_measure(roi,profile,tmpl)[:2],
                                   atol=1e-6,rtol=0)
