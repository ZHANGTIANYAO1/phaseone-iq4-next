import unittest
import numpy as np
from photon_transfer import estimate


class PhotonTransfer(unittest.TestCase):
    def setUp(self):
        self.data = np.empty((4, 5, 4, 2))
        self.gain = np.array([0.5, 1, 1.5, 2])
        signal = np.array([0, 100, 250, 500])[:, None, None]
        self.data[..., 0] = 256 + signal
        self.data[..., 1] = 9 + self.gain * signal

    def test_gain(self):
        result = estimate(self.data)
        np.testing.assert_allclose(result["gain_dn_per_e"]["estimate"], self.gain)
        np.testing.assert_allclose(result["total_dark_e"]["estimate"], 3 / self.gain)

    def test_pair_uncertainty(self):
        self.data[..., 1] *= np.linspace(0.9, 1.1, 5)[None, :, None]
        gain = estimate(self.data)["gain_dn_per_e"]
        self.assertTrue(np.all(gain["p025"] < self.gain))
        self.assertTrue(np.all(gain["p975"] > self.gain))

    def test_reject_invalid(self):
        for data in (
            self.data[:2],
            self.data[:, :1],
            self.data[:, :, :3],
            self.data * 0,
        ):
            with self.assertRaises(ValueError):
                estimate(data)
