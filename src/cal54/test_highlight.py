"""Synthetic integer reference for single-array highlight diagnostics."""
import json
import unittest

import numpy as np

from highlight import diagnose


def reference(raw, box, black, white):
    """Enumerate neighbors directly in the original coordinate system."""
    x, y, width, height = box
    planes = {name: {} for name in ("EE", "EO", "OE", "OO")}
    for j in range(y, y + height):
        for i in range(x, x + width):
            planes["EO"[j % 2] + "EO"[i % 2]][j, i] = int(raw[j, i])
    out = {}
    span = white - black
    for name, plane in planes.items():
        values = list(plane.values())
        adjacent = []
        blocks = []
        for (j, i), v in plane.items():
            neighbors = [plane[j + dy, i + dx] for dy in (-2, 0, 2)
                         for dx in (-2, 0, 2) if (dy or dx) and (j + dy, i + dx) in plane]
            adjacent.append((v, max(neighbors)))
            if (j + 2, i + 2) in plane:
                blocks.append(min(v, plane[j + 2, i], plane[j, i + 2], plane[j + 2, i + 2]))
        high = [(v, z) for v, z in adjacent if 100 * (v - black) >= 99 * span]
        out[name] = dict(
            n=len(values), maximum=max(values),
            below_or_equal_one=sum(100 * (v - black) <= span for v in values),
            above_or_equal_99=len(high),
            supported99=sum(100 * (z - black) >= 99 * span for _, z in high),
            isolated99=sum(100 * (z - black) < 99 * span for _, z in high),
            high_with_half_neighbor=sum(2 * (z - black) >= span for _, z in high),
            white_with_white_neighbor=sum(min(v, z) >= white for v, z in adjacent),
            adjacent_pair_peak=max(min(v, z) for v, z in adjacent),
            block_2x2_peak=max(blocks),
        )
    return out


class HighlightTests(unittest.TestCase):
    def test_thresholds(self):
        for white in (1100, 1101):
            raw = np.array([[0, 99, 100, 109], [110, 111, 112, 600],
                            [601, 1089, 1090, 1091], [1099, 1100, 1101, 65535]], dtype="<u2")
            result = diagnose(raw, (0, 0, 4, 4), 100, white)
            stats = result["summary"]
            self.assertEqual((result["low_code"], result["high_code"]), (110, white - 10))
            self.assertEqual(stats["below_or_equal_one"], 5)
            self.assertEqual(stats["percent_lt_truncated"], 25)
            self.assertEqual(stats["percent_le_one"], 31.25)
            self.assertEqual(stats["above_or_equal_99"], 6 if white == 1100 else 5)
            self.assertEqual(stats["exactly_white"], 1)
            self.assertEqual(stats["above_white"], 2 if white == 1100 else 1)
            self.assertEqual(stats["full_code"], 1)
            self.assertFalse(result["physical_clip_verified"])
            self.assertIsNone(result["exposure_advice"])
            json.dumps(result, allow_nan=False)

    def test_same_histogram_different_neighbors(self):
        reports = []
        for coords in ([2, 8], [2, 4]):
            raw = np.full((12, 12), 120, dtype="<u2")
            raw[np.ix_(coords, coords)] = 1100
            reports.append(diagnose(raw, (0, 0, 12, 12), 100, 1100)["phases"]["EE"])
        self.assertEqual([r["at_or_above_white"] for r in reports], [4, 4])
        self.assertEqual([r["isolated99"] for r in reports], [4, 0])
        self.assertEqual([r["supported99"] for r in reports], [0, 4])
        self.assertEqual([r["block_2x2_peak"] for r in reports], [120, 1100])

    def test_crop_excludes_neighbors_and_preserves_parity(self):
        raw = np.full((13, 15), 1100, dtype="<u2")
        raw[1:10, 3:12] = 120
        raw[1, 3] = raw[1, 4] = 1100
        raw.setflags(write=False)
        report = diagnose(raw, (3, 1, 9, 9), 100, 1100, step=1)
        self.assertEqual(report["summary"]["isolated99"], 2)
        self.assertEqual(report["phases"]["OO"]["n"], 25)
        self.assertEqual(report["phases"]["OE"]["isolated99"], 1)
        self.assertEqual(report["phases"]["OO"]["isolated99"], 1)

    def test_stripes_against_reference(self):
        rng = np.random.default_rng(545)
        for k in range(8):
            box = (k % 2, k // 2 % 2, 13 + k, 11 + k)
            raw = rng.choice([90, 110, 111, 600, 601, 1090, 1091, 1101, 1102],
                             size=(22, 25)).astype("<u2")
            raw.setflags(write=False)
            expected = reference(raw, box, 100, 1101)
            whole = diagnose(raw, box, 100, 1101)
            for name, values in expected.items():
                for key, value in values.items():
                    self.assertEqual(whole["phases"][name][key], value)
            for step in (1, 2, 3, 5):
                self.assertEqual(diagnose(raw, box, 100, 1101, step), whole)

    def test_invalid_inputs(self):
        a = np.zeros((8, 8), dtype="<u2")
        box = (0, 0, 8, 8)
        for args in ((a[0], box, 100, 1100), (a.astype(">u2"), box, 100, 1100),
                     (a, box, 0, 1100), (a, box, 100, 199), (a, box, 100, 65536),
                     (a, box, 100, 1100, 0), (a, box, 100, 1100, True),
                     (a, (-1, 0, 8, 8), 100, 1100), (a, (1, 0, 8, 8), 100, 1100),
                     (a, (0, 0, 8, 3), 100, 1100)):
            with self.subTest(parameters=args[1:]), self.assertRaises(ValueError):
                diagnose(*args)


if __name__ == "__main__":
    unittest.main()
