"""Synthetic controls for single-array margin diagnostics."""

import json
import unittest

import numpy as np

from margins import PHASES, inspect


def synthetic(shared):
    """Keep the margins identical while changing the central line pattern."""
    rng = np.random.default_rng(37)
    x, y, width, height = 89, 93, 2049, 2051
    raw = np.empty((height + y + 3, width + x + 3), dtype="<u2")
    centers = (509, 511, 513, 515)
    for index, center in enumerate(centers):
        py, px = divmod(index, 2)
        plane = raw[py::2, px::2]
        rows, cols = plane.shape
        iy, ix = (y + 1 - py) // 2, (x + 1 - px) // 2
        row = rng.normal(0, 2, (rows, 1))
        col = rng.normal(0, 2, (1, cols))
        codes = rng.normal(center, 4, plane.shape)
        codes[:iy, ix:] += col[:, ix:]
        codes[iy:, :ix] += row[iy:]
        codes[iy:, ix:] += 300
        if shared:
            codes[iy:, ix:] += row[iy:] + col[:, ix:]
        plane[:] = np.rint(codes)
    raw[:, :4] = 12345
    raw[:6, x:] = np.rint(rng.normal(512, 1, (6, raw.shape[1] - x)))
    raw[y - 5:y, x:] += 150
    raw[y:, x - 5:x] += 150
    raw.setflags(write=False)
    return raw, (x, y, width, height), centers


class MarginTests(unittest.TestCase):
    def test_proxy_control(self):
        reports = []
        for shared in (True, False):
            raw, active, centers = synthetic(shared)
            result = inspect(raw, active, 512)
            json.dumps(result, allow_nan=False)
            self.assertEqual(result["bottom"]["reason"], "too_narrow")
            self.assertEqual(result["right"]["reason"], "too_narrow")
            self.assertEqual(result["left"]["constant_lines"], 4)
            for side, first, stop in (("left", 4, active[0] - 5),
                                      ("top", 6, active[1] - 5)):
                band = result[side]
                start, end = band["use"]
                self.assertGreaterEqual(start, first)
                self.assertLessEqual(end, stop)
                self.assertEqual(len(band["phases"]), 4)
                for name, center in zip(PHASES, centers):
                    phase = band["phases"][name]
                    self.assertAlmostEqual(phase["full"]["center_dn"], center, delta=0.4)
                    self.assertEqual(len(phase["folds"]), 2)
                    for fold in phase["folds"]:
                        self.assertLess(fold["shrunk"]["rms_dn"],
                                        fold["centered_null"]["rms_dn"])
                    self.assertEqual(len(phase["probes"]), 4)
                    for probe in phase["probes"]:
                        before = probe["baseline"]["capped_rms_dn"]
                        after = probe["candidate"]["capped_rms_dn"]
                        if shared:
                            self.assertLess(after, before)
                        else:
                            self.assertGreater(after, before)
            reports.append(result)
        for side in ("left", "top"):
            for phase in PHASES:
                a, b = [r[side]["phases"][phase] for r in reports]
                self.assertEqual(a["full"], b["full"])
                self.assertEqual(a["folds"], b["folds"])

    def test_empty_and_constant(self):
        raw = np.full((512, 512), 512, dtype="<u2")
        for box, reason in (((0, 0, 512, 512), "empty"),
                            ((64, 64, 384, 384), "no_stationary_cells")):
            result = inspect(raw, box, 512)
            self.assertEqual(len(result), 4)
            for side in result.values():
                self.assertEqual(side["reason"], reason)
                self.assertNotIn("use", side)

    def test_invalid_inputs(self):
        raw = np.full((512, 512), 512, dtype="<u2")
        box = (64, 64, 384, 384)
        for data, active, tag in ((raw, box, 0), (raw, box, 65535),
                                  (raw, box, True), (raw[0], box, 512),
                                  (raw.astype(">u2"), box, 512),
                                  (raw, (-1, 0, 256, 256), 512),
                                  (raw, (0, 0, 255, 256), 512),
                                  (raw, (0, 0, 512, 513), 512)):
            with self.assertRaises(ValueError):
                inspect(data, active, tag)


if __name__ == "__main__":
    unittest.main()
