import csv
import json
from pathlib import Path
import tempfile
import unittest

import numpy as np

from iq4af.sequence import analyze_sequence_csv
from iq4af.session import run
from iq4af.simulate import csv_file, generate

ROOT = Path(__file__).resolve().parents[3] / "build/iq4-next-af"


class SessionTests(unittest.TestCase):
    def setUp(self):
        ROOT.mkdir(parents=True, exist_ok=True)
        temp = tempfile.TemporaryDirectory(dir=str(ROOT))
        self.addCleanup(temp.cleanup)
        self.directory = Path(temp.name)/"demo"
        generate(self.directory)
        with (self.directory/"frames.csv").open() as stream:
            self.frames = list(csv.DictReader(stream))
        with (self.directory/"events.csv").open() as stream:
            self.events = list(csv.DictReader(stream))

    def analyze(self):
        d = self.directory
        csv_file(d/"test-frames.csv", self.frames)
        csv_file(d/"test-events.csv", self.events)
        return run(d/"profile.json", d/"test-frames.csv", d/"result", 1, .9, d/"test-events.csv")

    def test_reference_latency_and_three_outcomes(self):
        r = self.analyze()
        self.assertEqual([b["reference_position"] for b in r["sequence"]["bracket_sweeps"]], [5,6])
        self.assertEqual(r["sequence"]["repeatability"][0]["paired_hysteresis"]["summary"]["mean"], -1)
        self.assertEqual(r["review"]["n_unique_trials"], 10)
        for g in r["review"]["groups"]:
            self.assertEqual(g["n_trials"], 5)
            self.assertEqual(g["position"]["unknown"], 2)
            self.assertEqual(g["image"]["unknown"], 1)
            self.assertEqual(g["confirmed_image_miss"], 2)
            self.assertEqual(g["paired_confirmations"], 4)
        t = {t["trial_id"]: t for t in r["review"]["trials"]}
        self.assertEqual((t["trial-0-3"]["position"],t["trial-0-3"]["image"]), ("unknown", "hit"))
        self.assertEqual(t["trial-0-4"]["focus_outcome"], "failed")
        by_dir = {g["conditions"]["direction"]: g for g in r["latency"]["groups"]}
        near = by_dir["near_to_far"]
        self.assertEqual(near["metrics"]["first_focus_ms"]["p50"], 84.)
        self.assertEqual(near["metrics"]["first_focus_ms"]["p95"], 100.)
        self.assertEqual(near["metrics"]["shutter_lag_ms"]["p95"], 28.)
        self.assertEqual(near["focus_confirmation_fraction_all_trials"], .8)
        seq = analyze_sequence_csv(self.directory/"result/scores.csv", 1.)
        self.assertEqual(seq, r["sequence"])
        self.assertEqual(json.loads((self.directory/"result/report.json").read_text()), r)

    def test_event_only_timeout_in_denominator(self):
        self.frames = [row for row in self.frames if row["trial_id"] != "trial-0-4"]
        review = self.analyze()["review"]
        self.assertEqual(review["event_only_trials"], ["trial-0-4"])
        self.assertEqual([g["image"]["hit_fraction_all_trials"] for g in review["groups"]], [.4,.4])

    def test_inadequate_threshold_never_promoted_to_image_hit(self):
        d = self.directory
        report = run(d/"profile.json", d/"frames.csv", d/"low", 0, .5, d/"events.csv")
        first = report["review"]["trials"][0]
        self.assertEqual(first["threshold_only"], "above")
        self.assertEqual(first["image"], "unknown")
        self.assertEqual(first["image_reason"], "off_target_reference_also_passes")
        self.assertEqual(report["review"]["groups"][0]["image"]["unknown"], 5)

    def test_mismatched_capture_identity_or_clock_evidence(self):
        for event in self.events:
            if event["trial_id"] == "trial-0-0" and event["event"] == "exposure_start":
                event["frame_id"] = "foreign"
            if event["trial_id"] == "trial-0-1":
                event["evidence_class"] = "host"
            if event["trial_id"] == "trial-1-2":
                event["frame_id"] = ""
        trials = {t["trial_id"]: t for t in self.analyze()["review"]["trials"]}
        self.assertEqual(trials["trial-0-0"]["image"], "unknown")
        self.assertEqual(trials["trial-0-1"]["pairing"], "unpaired")
        self.assertEqual(trials["trial-1-2"]["pairing"], "trial_label_only")

    def test_reused_bracket_and_exposure_change(self):
        self.frames[9]["path"] = self.frames[4]["path"]
        file = self.directory/self.frames[10]["path"]
        image = np.fromfile(file, dtype="<u2")
        ((image.astype(float)-1024)*1.3+1024).astype("<u2").tofile(file)
        r = self.analyze()
        self.assertIn("duplicate_roi_content", r["frame_diagnostics"]["frame-009"]["issues"])
        self.assertIn("signal_drift", r["frame_diagnostics"]["frame-010"]["issues"])
        self.assertEqual(r["sequence"]["counts"]["eligible_references"], 2)
        self.assertEqual(r["review"]["trials"][0]["image"], "unknown")

    def test_incompatible_phase_peaks_reject_reference(self):
        def read(index):
            return np.fromfile(self.directory/self.frames[index]["path"], dtype="<u2").reshape(288,288)
        a, b = read(4), read(5)
        a[::2,::2], b[::2,::2] = b[::2,::2].copy(), a[::2,::2].copy()
        for index, image in ((4,a),(5,b)):
            image.tofile(self.directory/self.frames[index]["path"])
        r = self.analyze()
        self.assertIn("phase_peak_disagreement", r["frame_diagnostics"]["frame-004"]["issues"])
        self.assertEqual(r["sequence"]["counts"]["eligible_references"], 1)
        self.assertEqual(r["review"]["trials"][0]["image"], "unknown")

    def test_af_trial_cannot_count_twice(self):
        self.frames[10]["trial_id"] = self.frames[9]["trial_id"]
        with self.assertRaisesRegex(ValueError, "one AF"):
            self.analyze()
