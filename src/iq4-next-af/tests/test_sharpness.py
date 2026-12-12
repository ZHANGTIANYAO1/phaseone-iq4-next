import copy
from pathlib import Path
import tempfile
import unittest

import numpy as np

from iq4af.sharpness import PARITY, moments, score_file, score_roi, validate
from iq4af.simulate import chart, PROFILE

ROOT = Path(__file__).resolve().parents[3] / "build/iq4-next-af"


class ScoreTests(unittest.TestCase):
    def setUp(self):
        self.rng = np.random.default_rng(3108)
        self.profile = copy.deepcopy(PROFILE)

    def score(self, raw):
        return score_roi(raw[16:272, 16:272], self.profile)

    def test_known_edge_energy(self):
        # A single 100 DN vertical step gives gx=400 at two columns, gy=hh=0.
        edge = np.zeros((1025, 129), dtype=np.uint16)
        edge[:, 64:] = 100
        self.assertEqual(moments(edge), (2*1023*400**2, 0))
        self.assertEqual(moments(edge.T), (2*1023*400**2, 0))

    def test_odd_sensor_origin_and_cfa_color_edges(self):
        self.profile["roi"] = [5, 7, 129, 131]
        color = np.tile(np.array([[2000, 6000], [10000, 5000]], dtype=np.uint16), (144,144))
        out = score_roi(color[7:138, 5:134], self.profile)
        self.assertFalse(out["valid"])
        self.assertIsNone(out["score"])
        for i, p in enumerate(PARITY):
            phase = out["phases"][p]
            self.assertEqual(phase["sum_sobel2"], 0)
            self.assertEqual(phase["signal_dn"], int(color[i//2, i%2])-PROFILE["black"][i])

    def test_order_preserving_under_blur_and_gain(self):
        sharp, mild, blurred = [self.score(chart(self.rng, delta, noise_scale=0.))
                                for delta in (0, 1, 3)]
        dark = self.score(chart(self.rng, 0, signal=3400., noise_scale=0.))
        self.assertGreater(sharp["score"], mild["score"])
        self.assertGreater(mild["score"], blurred["score"])
        self.assertLess(abs(sharp["score"]/dark["score"]-1), .01)

    def test_white_noise_hot_pixel_stripe_and_clipping(self):
        raw = chart(self.rng, 0, flat=True, noise_scale=5.)
        self.assertIn("EE.weak_texture", self.score(raw)["issues"])
        raw = np.full(raw.shape, 4500, dtype=np.uint16)
        raw[202, 202] = 65535
        self.assertFalse(self.score(raw)["valid"])
        raw[202, 202] = 4500
        raw[::8] = 8000
        self.assertIn("EE.single_axis_pattern", self.score(raw)["issues"])
        raw = chart(self.rng, 0)
        raw[16:28, :] = 65535
        for factor in (1, 2, 4):
            self.profile["bin"] = factor
            self.assertIn("EE.clipping", self.score(raw)["issues"])
        self.assertIn("EO.low_signal", self.score(np.zeros_like(raw))["issues"])

    def test_slab_boundary_matches_whole_plane(self):
        roi = self.rng.integers(1, 65535, size=(524, 193), dtype=np.uint16)
        self.profile.update(size=[193,524], active=[0,0,193,524], roi=[0,0,193,524])
        p = score_roi(roi, self.profile)["phases"]["EO"]
        self.assertEqual((p["sum_sobel2"], p["sum_hh2"]), moments(roi[::2,1::2]))

    def test_reject_invalid_profile_and_wrong_file_length(self):
        for change in (dict(roi=[3,4,90,90]), dict(roi=[4,4,90,281]), dict(white=500),
                       dict(white=float("nan")), dict(bin=True), dict(roi=[6,6,133,133], bin=2),
                       dict(black=[0,1,2]), dict(phases=["EO","EO"]), dict(format="iiq")):
            with self.assertRaises(ValueError):
                validate(dict(PROFILE, **change))
        ROOT.mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=str(ROOT)) as temp:
            path = Path(temp)/"plain"
            profile = dict(format="mono8", size=[64,64], active=[0,0,64,64],
                           roi=[7,8,32,34], black=0, white=255)
            path.write_bytes(bytes([100])*4096)
            self.assertEqual(score_file(path, profile)["phases"]["Y"]["signal_dn"], 100)
            for length in (4095,4097):
                path.write_bytes(bytes(length))
                with self.assertRaises(ValueError):
                    score_file(path, profile)
