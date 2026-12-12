import csv
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest

import numpy as np

from iq4af.reference import analyze
from iq4af.session import FRAME_FIELDS
from iq4af.simulate import PROFILE, chart

OUT = Path(__file__).resolve().parents[3] / "build/iq4-next-af"


class CrossSweepTests(unittest.TestCase):
    def setUp(self):
        OUT.mkdir(exist_ok=True, parents=True)
        work = tempfile.TemporaryDirectory(dir=OUT)
        self.addCleanup(work.cleanup)
        self.base = Path(work.name)
        self.profile = self.base / "profile.json"
        self.profile.write_text(json.dumps(PROFILE))
        self.rows = []
        self.rng = np.random.default_rng(10152)

    def _frame(self, name, data, trial, sequence, direction, position=None):
        path = self.base/name
        data.tofile(path)
        # In this macOS workspace new files acquire UF_TRACKED asynchronously,
        # moving ctime during pread. Set that flag **only** on these generated
        # temporary planes before the reader takes its first snapshot.
        if sys.platform == "darwin" and hasattr(os, "chflags"):
            flags = path.stat().st_flags
            tracked = 0x00000040  # Darwin sys/stat.h: UF_TRACKED
            if not flags & tracked:
                try:
                    os.chflags(path, flags | tracked)
                except OSError:
                    # Some volumes cannot store this flag. Do not bypass
                    # reader validation even there.
                    pass
        self.rows.append(dict(sequence_id=sequence, frame_id=name, trial_id=trial,
            direction=direction, evidence_class="simulation", path=name, group_id="test",
            role="bracket" if position is not None else "af", position=position,
            reference_sequence_id="" if position is not None else "s0", lens_id="fixture",
            lux="declared", aperture="2.8"))

    def dataset(self, peaks=(3,3,3), reverse=False):
        direction = "far_to_near" if reverse else "near_to_far"
        for repeat, peak in enumerate(peaks):
            for pos in (range(9,0,-1) if reverse else range(1,10)):
                self._frame("img%d_%d" % (repeat,pos), chart(self.rng, pos-peak),
                            "t%d"%repeat,"s%d"%repeat,direction,pos)
        for i, offset in enumerate((1,0,-1)):
            self._frame("af%d"%i, chart(self.rng, offset), str(i),"candidate",direction)

    def run_group(self, tol=0):
        manifest = self.base/"frames.csv"
        with manifest.open("w",newline="") as out:
            writer = csv.DictWriter(out, fieldnames=FRAME_FIELDS)
            writer.writeheader()
            writer.writerows(self.rows)
        result = analyze(self.profile,manifest,tol)
        json.dumps(result, allow_nan=False)
        group, = result["groups"]
        return group

    def test_off_center_and_no_position_leak(self):
        self.dataset()
        first = self.run_group()
        self.assertTrue(first["reference"]["valid"])
        self.assertEqual(first["reference"]["reference_position"],3)
        self.assertEqual([t["result"] for t in first["trials"]], ["below","above","below"])
        for row in self.rows[-3:]:
            row["position"] = 999999
        self.assertEqual(first,self.run_group())

    def test_nonuniform_reverse_grid_and_unseen_candidates(self):
        self.dataset((7,7,7),True)
        for row in self.rows[:-3]:
            row["position"] = row["position"]**2
        self.rows[-3]["path"] = ""
        self.rows[-2]["path"] = self.rows[0]["path"]
        self.rows[-1]["reference_sequence_id"] = "missing"
        g = self.run_group()
        self.assertEqual(g["reference"]["reference_position"],49)
        self.assertEqual([t["reason"] for t in g["trials"]],
                         ["no_capture","duplicate_roi","unmatched_or_non_independent_reference"])

    def test_ambiguous_peak_and_missing_control(self):
        self.dataset((4,5,4))
        self.assertEqual(self.run_group()["reference"]["reason"], "inconsistent_discrete_peak")
        self.rows.clear()
        self.dataset()
        self.assertEqual(self.run_group(2)["reference"]["reason"], "no_two_sided_control")

    def test_unstable_target_and_exposure(self):
        self.dataset()
        ref = self.run_group()["reference"]
        np.roll(chart(self.rng,0), 4, axis=0).tofile(self.base/"af0")
        chart(self.rng,0,signal=9600).tofile(self.base/"af1")
        g = self.run_group()
        self.assertEqual(ref,g["reference"])
        self.assertEqual(g["trials"][0]["reason"],"candidate_scene_shift")
        self.assertEqual(g["trials"][1]["reason"],"candidate_signal_drift")

    def test_missing_sweep_grid_change_and_copy(self):
        self.dataset()
        self.rows[10]["position"] = 2.5
        self.assertEqual(self.run_group()["reference"]["reason"],"different_grids")
        self.rows[10]["position"] = 2
        self.rows[10]["path"] = self.rows[0]["path"]
        self.assertEqual(self.run_group()["reference"]["reason"],"duplicate_roi")
        del self.rows[9:18]
        g = self.run_group()
        self.assertEqual(g["counts"]["unknown"],3)
        self.assertEqual(g["reference"]["reason"],"need_3_to_8_independent_sweeps")
