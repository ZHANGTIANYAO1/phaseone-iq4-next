import copy
import json
from pathlib import Path
import tempfile
import unittest

import analyze
import demo


class BoundsTests(unittest.TestCase):
    def test_order_statistic_bounds_and_full_denominator(self):
        result=analyze.quantile_bounds([[10,15],[20,25],[30,35]],5)
        self.assertEqual(result["observed_quantiles"]["p50"]["lower_ns"],20)
        self.assertEqual(result["observed_quantiles"]["p95"]["upper_ns"],35)
        self.assertEqual(result["all_trial_bounds"]["p50"]["lower_ns"],10)
        self.assertEqual(result["all_trial_bounds"]["p50"]["upper_ns"],35)
        self.assertTrue(result["all_trial_bounds"]["p95"]["upper_unbounded"])
        self.assertEqual(result["n_unknown"],2)

    def test_no_midpoint_and_no_timeout_zero_duration(self):
        result=analyze.quantile_bounds([[1,101],[2,102]],3)
        self.assertEqual(result["observed_quantiles"]["p50"]["lower_ns"],1)
        self.assertEqual(result["observed_quantiles"]["p50"]["upper_ns"],101)
        self.assertIsNone(result["all_trial_bounds"]["p95"]["upper_ns"])
        self.assertEqual(analyze.quantile_bounds([],4)["n_observed"],0)

    def test_uncertain_or_opposite_order_refuses_latency(self):
        self.assertEqual(analyze.metric({"interval_ns":[1,3]},{"interval_ns":[2,4]})["reason"],"order_not_proven")
        self.assertEqual(analyze.metric({"interval_ns":[10,11]},{"interval_ns":[2,4]})["reason"],"temporal_contradiction")
        self.assertEqual(analyze.metric({"interval_ns":[1,2]},{"interval_ns":[4,6]})["interval_ns"],[2,5])


class TrialTests(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory()
        self.root=Path(self.temp.name)/"demo"
        demo.generate(self.root)
        self.path=self.root/"manifest.json"

    def tearDown(self):
        self.temp.cleanup()

    def replace(self,path,value):
        path.unlink()
        analyze.sync.write_json(path,value)

    def edit_ledger(self,change):
        document=analyze.sync.read_json(self.path)
        path=self.root/document["sessions"][0]["trial_log"]["path"]
        log=analyze.sync.read_json(path)
        change(log)
        self.replace(path,log)
        document["sessions"][0]["trial_log"]["sha256"]=analyze.sync.digest(path)
        self.replace(self.path,document)

    def edit_timing_log(self,kind,change):
        document=analyze.sync.read_json(self.path)
        entry=document["sessions"][0]
        job_path=self.root/entry["sync_job"]["path"]
        job=analyze.sync.read_json(job_path)
        path=job_path.parent/job["source_logs"][kind]["path"]
        log=analyze.sync.read_json(path)
        change(log)
        self.replace(path,log)
        job["source_logs"][kind]["sha256"]=analyze.sync.digest(path)
        self.replace(job_path,job)
        entry["sync_job"]["sha256"]=analyze.sync.digest(job_path)
        self.replace(self.path,document)

    def test_all_trials_and_outcomes_remain_in_denominator(self):
        result=analyze.analyze(self.path)
        self.assertEqual(result["n_trials"],18)
        self.assertEqual([g["n_trials"] for g in result["groups"]],[6,6,6])
        for group in result["groups"]:
            self.assertEqual(sum(group["af_signal_counts"].values()),6)
            self.assertEqual(sum(group["image_counts"].values()),6)
            self.assertGreaterEqual(group["af_signal_counts"]["timeout"],1)
            self.assertEqual(group["metrics"]["first_focus_ns"]["n_trials"],6)

    def test_first_focus_and_capture_confirmation_are_distinct(self):
        result=analyze.analyze(self.path)
        row=next(t for t in result["trials"] if t["session_id"]=="sim-day-near" and t["trial_id"]=="trial-02")
        first=row["metrics"]["first_focus_ns"]["interval_ns"]
        self.assertLessEqual(first[0],45000000)
        self.assertGreaterEqual(first[1],45000000)
        later=row["metrics"]["confirmation_to_exposure_ns"]["interval_ns"]
        self.assertLessEqual(later[0],85000000)
        self.assertGreaterEqual(later[1],85000000)

    def test_AF_signal_and_independent_image_are_separate(self):
        result=analyze.analyze(self.path)
        self.assertEqual(sum(g["af_confirmed_image_miss"] for g in result["groups"]),3)
        self.assertTrue(any(t["af_signal_outcome"]=="unconfirmed" and t["image"]["result"]=="hit" for t in result["trials"]))

    def test_uncertainty_and_incomplete_AF_log_explicit(self):
        result=analyze.analyze(self.path)
        self.assertEqual(sum(g["n_uncertain_time"] for g in result["groups"]),1)
        self.assertTrue(any(t["metrics"]["first_focus_ns"]["reason"]=="AF_log_not_complete" for t in result["trials"]))
        for group in result["groups"]:
            self.assertTrue(group["metrics"]["first_focus_ns"]["all_trial_bounds"]["p95"]["upper_unbounded"])

    def test_wrong_frame_binding_rejected_but_trial_retained(self):
        self.edit_ledger(lambda log:log["trials"][0].update(capture_frame_id=999))
        result=analyze.analyze(self.path)
        self.assertEqual(result["n_trials"],18)
        self.assertIn("capture_frame_source_mismatch",result["trials"][0]["validation_errors"])
        self.assertFalse(result["trials"][0]["metrics"]["first_focus_ns"]["eligible"])

    def test_event_reuse_across_trials_invalidates_both(self):
        self.edit_ledger(lambda log:log["trials"][1].update(half_press=log["trials"][0]["half_press"]))
        result=analyze.analyze(self.path)
        self.assertTrue(all("event_reused_across_trials" in t["validation_errors"] for t in result["trials"][:2]))

    def test_metadata_separates_conditions_and_unknowns(self):
        self.edit_ledger(lambda log:log["trials"][0].update(hap_generation="another-HAP"))
        self.assertEqual(len(analyze.analyze(self.path)["groups"]),4)
        self.edit_ledger(lambda log:[t.update(lens_id=None) for t in log["trials"][:2]])
        result=analyze.analyze(self.path)
        isolated=[g for g in result["groups"] if g["pooling_scope"]=="single_trial_unknown_conditions"]
        self.assertEqual(len(isolated),2)
        self.assertTrue(all(g["n_trials"]==1 for g in isolated))

    def test_contradictory_sync_blocks_time_but_keeps_source_signal(self):
        def change(log):
            row=next(r for r in log["records"] if r["clock_id"]=="sim-common" and r["pair_id"]=="sync-1")
            row["interval_ns"]=[n+10000000 for n in row["interval_ns"]]
        self.edit_timing_log("clock",change)
        result=analyze.analyze(self.path)
        self.assertTrue(all(t["sync_error"] for t in result["trials"][:6]))
        self.assertEqual(result["groups"][0]["af_signal_counts"]["confirmed"],3)
        self.assertEqual(result["groups"][0]["metrics"]["first_focus_ns"]["n_observed"],0)

    def test_notification_cannot_replace_optical_boundary(self):
        def change(log):
            row=next(r for r in log["records"] if r["record_id"]=="trial-00-exposure")
            row["kind"]="frame_submitted"
        self.edit_timing_log("liveview",change)
        result=analyze.analyze(self.path)
        self.assertIn("missing_or_wrong_source_event:exposure_start",result["trials"][0]["validation_errors"])

    def test_image_copy_or_missing_pixels_cannot_be_independent_hit(self):
        document=analyze.sync.read_json(self.path)
        image_path=self.root/document["sessions"][0]["image_log"]["path"]
        image=analyze.sync.read_json(image_path)
        ref=image["reviews"][0]["references"][0]
        ref.update(path=image["reviews"][0]["capture"]["path"],sha256=image["reviews"][0]["capture"]["sha256"])
        self.replace(image_path,image)
        document["sessions"][0]["image_log"]["sha256"]=analyze.sync.digest(image_path)
        self.replace(self.path,document)
        result=analyze.analyze(self.path)
        self.assertEqual(result["trials"][0]["image"]["result"],"unknown")
        self.assertTrue(result["trials"][0]["metrics"]["first_focus_ns"]["eligible"])

    def test_conflicting_outcome_is_not_confirmation_success(self):
        self.edit_ledger(lambda log:log["trials"][0].update(af_outcome="timeout"))
        result=analyze.analyze(self.path)
        self.assertEqual(result["trials"][0]["af_signal_outcome"],"invalid")
        self.assertEqual(result["trials"][0]["af_declared_outcome"],"timeout")

    def test_failed_cancelled_and_missing_are_separate_full_counts(self):
        def change(log):
            log["trials"][3]["af_outcome"]="failed"
            log["trials"][4]["af_outcome"]="cancelled"
        self.edit_ledger(change)
        result=analyze.analyze(self.path)
        counts=result["groups"][0]["af_signal_counts"]
        self.assertEqual((counts["failed"],counts["cancelled"],counts["missing"]),(1,1,1))
        self.assertEqual(sum(counts.values()),6)
        self.assertEqual(result["n_trials"],18)

    def test_duplicate_session_or_untrusted_ledger_is_not_counted_twice(self):
        document=analyze.sync.read_json(self.path)
        document["sessions"].append(copy.deepcopy(document["sessions"][0]))
        self.replace(self.path,document)
        with self.assertRaises(ValueError):
            analyze.analyze(self.path)


if __name__=="__main__":
    unittest.main()
