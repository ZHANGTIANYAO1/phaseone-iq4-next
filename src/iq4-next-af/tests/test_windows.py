import hashlib
import json
import tempfile
import unittest
from pathlib import Path

from iq4af.windows import review, run

FIXTURE = Path(__file__).resolve().parents[1]/"examples/windows.json"


def clean():
    return json.loads(FIXTURE.read_text())


class Windows(unittest.TestCase):
    def reject(self, data, issue, expected=None):
        r = review(data)
        self.assertFalse(r["series_eligible"])
        self.assertIn(issue, r["issue_counts"])
        if expected is not None:
            self.assertEqual(r["eligible_prefix"], expected)
        self.assertTrue(all(not s["delays_ns"] for s in r["steps"] if not s["eligible"]))
        return r

    def test_complete(self):
        r = review(clean())
        self.assertTrue(r["series_eligible"])
        self.assertFalse(r["physical_hardware_tested"])
        self.assertEqual(r["eligible_prefix"], 5)
        self.assertEqual([s["expected_frame_id"] for s in r["steps"]], [51,52,53,54,55])
        t = r["eligible_prefix_timing"]
        self.assertEqual(t["move_to_settle"]["upper_ns"]["p95"], 12100000)
        self.assertEqual(t["settle_to_exposure"]["lower_ns"]["p50"], 2900000)
        self.assertEqual(t["settle_to_submit"]["upper_ns"]["p95"], 17100000)

    def test_decreasing_irregular_grid(self):
        d = clean()
        for step in d["steps"]:
            step["position"] = -step["position"]
        d["direction"] = "far_to_near"
        self.assertTrue(review(d)["series_eligible"])
        d["steps"][3]["position"] = -38
        self.reject(d, "wrong_position_order", 3)

    def test_orphan_and_skipped(self):
        d = clean()
        d["frames"].pop(2)
        self.reject(d, "missing_first_frame", 1)
        d = clean()
        d["steps"][1]["floor_frame"] = None
        self.reject(d, "unverified_floor_frame", 1)

    def test_prior_exposure_delivered_after_settlement(self):
        d = clean()
        d["frames"][1]["exposure_start_ns"] = [18000000,18100000]
        r = self.reject(d,"exposure_not_proven_after_settle",0)
        self.assertIn("prior_failure_requires_new_series", r["steps"][1]["issues"])
        self.assertEqual(r["eligible_prefix_timing"], {})

    def test_uncertainty_overlap_even_with_later_nominal(self):
        d = clean()
        d["frames"][1]["exposure_start_ns"] = [20050000,20150000]
        self.reject(d, "exposure_not_proven_after_settle", 0)
        d["frames"][1]["exposure_start_ns"][0] += 1
        self.assertTrue(review(d)["series_eligible"])

    def test_no_arrival_as_capture(self):
        d = clean()
        d["frames"][2]["timing_kind"] = "arrival_only"
        self.reject(d,"no_optical_interval",1)
        d = clean()
        d["frames"][2]["exposure_end_ns"] = None
        self.reject(d,"no_optical_interval",1)

    def test_ack_and_command_are_not_measurements(self):
        d = clean()
        d["steps"][2]["position_kind"] = "relative_command"
        r = self.reject(d, "no_position_observation", 2)
        self.assertIsNone(r["steps"][2]["position"])
        d = clean()
        d["steps"][1]["settle_kind"] = "ack_only"
        self.reject(d, "unverified_move_and_settle", 1)

    def test_cross_session_or_clock_no_statistics(self):
        for field in ("session_id", "clock_id"):
            for section in ("frames","steps"):
                d = clean()
                d[section][-1][field] = "unrelated"
                r = self.reject(d, "unverified_"+field, 0)
                self.assertEqual(list(r["issue_counts"]), ["unverified_"+field])

    def test_session_coverage(self):
        d = clean()
        d["continuous_motion_log"] = False
        self.reject(d, "unverified_motion_coverage", 0)
        d = clean()
        d["recorded_until_ns"] = [166000000,166100000]
        self.reject(d, "exposure_not_proven_inside_window", 4)
        d = clean()
        d["steps"][1]["move_start_ns"] = [30000000,32000000]
        self.reject(d,"exposure_not_proven_inside_window",0)

    def test_age_and_delivery(self):
        d = clean()
        d["max_age_ns"] = 17100000
        self.assertTrue(review(d)["series_eligible"])
        d["max_age_ns"] -= 1
        self.reject(d, "worst_case_age_exceeded", 2)
        d = clean()
        d["frames"][1]["submitted_ns"] = [48000000,49000000]
        self.reject(d, "submission_outside_window", 0)
        d = clean()
        d["frames"][2]["submitted_ns"] = d["frames"][2]["exposure_end_ns"]
        self.reject(d, "unverified_submission", 1)

    def test_duplicate_and_inconsistent_completions(self):
        d = clean()
        d["frames"][1]["frame_id"] -= 1
        with self.assertRaises(ValueError):
            review(d)
        d = clean()
        d["steps"][2]["floor_frame"] = 51
        self.reject(d, "frame_reuse", 2)
        d = clean()
        d["frames"][1]["completed_ns"] = d["frames"][2]["completed_ns"]
        self.reject(d, "unverifiable_completion_order", 0)
        d = clean()
        d["frames"][0]["completed_ns"] = [20100000,20100001]
        self.reject(d, "unverified_floor_frame", 0)

    def test_exact_large_int_time(self):
        d = clean()
        for obj in [d] + d["frames"] + d["steps"] + d["motion_coverage"]:
            for k,v in obj.items():
                if k.endswith("_ns") and type(v) is list:
                    obj[k] = [a+(1<<62) for a in v]
        self.assertEqual(review(d)["steps"],review(clean())["steps"])
        for value in ([False,1], [-1,0], [1,0], [0,2**63], [1,2.5], "123", [1]):
            d["recorded_until_ns"] = value
            with self.assertRaises(ValueError):
                review(d)

    def test_json_exclusive_and_strict(self):
        with tempfile.TemporaryDirectory() as t:
            output = Path(t)/"report.json"
            r = run(FIXTURE,output)
            self.assertEqual(json.loads(output.read_text()),r)
            with self.assertRaises(FileExistsError):
                run(FIXTURE,output)
            duplicate = Path(t)/"invalid.json"
            duplicate.write_text('{"session_id":"other",'+FIXTURE.read_text()[1:])
            with self.assertRaisesRegex(ValueError,"duplicate JSON"):
                run(duplicate, output)

    def test_recording_start_must_cover_motion(self):
        d = clean()
        d["recorded_from_ns"] = None
        self.reject(d, "unverified_motion_coverage", 0)
        d = clean()
        d["recorded_from_ns"] = [10950000, 10950000]
        self.assertTrue(review(d)["series_eligible"])
        d["recorded_from_ns"][1] += 1
        self.reject(d, "recording_starts_after_motion", 0)
        d = clean()
        d["recorded_from_ns"] = [210000000, 210000001]
        self.reject(d, "invalid_recording_interval", 0)

    def test_motion_coverage_gaps_and_uncertainty(self):
        d = clean()
        d["motion_coverage"] = None
        self.reject(d, "unverified_motion_coverage", 0)
        d = clean()
        d["motion_coverage"] = [
            dict(start_ns=[0,0], end_ns=[100000000,100000100]),
            dict(start_ns=[100000000,100000100], end_ns=d["recorded_until_ns"])]
        self.reject(d, "motion_coverage_gap", 0)
        d["motion_coverage"][1]["start_ns"] = [99999900,100000000]
        self.assertTrue(review(d)["series_eligible"])
        d["motion_coverage"] = list(reversed(d["motion_coverage"]))
        self.reject(d, "unordered_motion_coverage", 0)
        d = clean()
        d["motion_coverage"][0]["end_ns"] = [199949999,199949999]
        self.reject(d, "incomplete_motion_coverage", 0)

    def test_host_back_require_all_three_raw_logs(self):
        for evidence in ("host", "back"):
            d = clean()
            d["evidence_class"] = evidence
            r = self.reject(d, "missing_source_log:motion", 0)
            self.assertTrue(r["source_logs"]["required"])
            self.assertFalse(r["source_logs"]["complete"])
            self.assertEqual(r["eligible_prefix_timing"], {})
        self.assertTrue(review(clean())["series_eligible"])

    def test_local_raw_log_hash_binding_and_missing_file(self):
        with tempfile.TemporaryDirectory() as t:
            base = Path(t)
            d = clean()
            d["evidence_class"] = "back"
            d["source_logs"] = {}
            for kind in ("motion", "liveview", "clock"):
                data = (kind + " raw fixture, not physical evidence\n").encode()
                (base / (kind + ".log")).write_bytes(data)
                d["source_logs"][kind] = dict(path=kind+".log", sha256=hashlib.sha256(data).hexdigest())
            r = review(d, base_directory=base)
            self.assertTrue(r["series_eligible"])
            self.assertFalse(r["physical_hardware_tested"])
            self.assertTrue(r["source_logs"]["complete"])
            self.assertEqual(set(r["source_logs"]["files"]), {"motion","liveview","clock"})
            wrong = json.loads(json.dumps(d))
            wrong["source_logs"]["motion"]["sha256"] = "0"*64
            with self.assertRaisesRegex(ValueError, "SHA-256 mismatch"):
                review(wrong, base_directory=base)
            bad_input=base/"wrong-hash.json"
            bad_input.write_text(json.dumps(wrong))
            with self.assertRaisesRegex(ValueError, "SHA-256 mismatch"):
                run(bad_input,base/"must-not-exist.json")
            self.assertFalse((base/"must-not-exist.json").exists())
            for kind in ("motion","liveview","clock"):
                self.assertEqual(hashlib.sha256((base/(kind+".log")).read_bytes()).hexdigest(),
                                 d["source_logs"][kind]["sha256"])
            (base/"liveview.log").unlink()
            r = review(d, base_directory=base)
            self.assertFalse(r["series_eligible"])
            self.assertIn("missing_source_log_file:liveview", r["issue_counts"])

    def test_local_log_paths_are_explicit_and_distinct(self):
        d = clean()
        d["source_logs"] = dict(motion=dict(path="https://example.com/raw.log", sha256="0"*64))
        with self.assertRaisesRegex(ValueError, "explicitly local"):
            review(d)
        with tempfile.TemporaryDirectory() as t:
            path = Path(t)/"one.log"
            path.write_bytes(b"one")
            entry = dict(path=str(path), sha256=hashlib.sha256(b"one").hexdigest())
            d["source_logs"] = dict(motion=entry, liveview=entry)
            with self.assertRaisesRegex(ValueError, "distinct"):
                review(d)

    def test_run_resolves_only_input_relative_log_paths(self):
        with tempfile.TemporaryDirectory() as t:
            base=Path(t)
            d=clean()
            d["evidence_class"]="host"
            d["source_logs"]={}
            for kind in ("motion","liveview","clock"):
                data=kind.encode()
                (base/(kind+".log")).write_bytes(data)
                d["source_logs"][kind]=dict(path=kind+".log",sha256=hashlib.sha256(data).hexdigest())
            source=base/"input.json"
            source.write_text(json.dumps(d))
            before=source.read_bytes()
            report=run(source,base/"result.json")
            self.assertTrue(report["series_eligible"])
            self.assertEqual(source.read_bytes(),before)
            self.assertEqual(report["source_logs"]["files"]["clock"]["path"],str((base/"clock.log").resolve()))
