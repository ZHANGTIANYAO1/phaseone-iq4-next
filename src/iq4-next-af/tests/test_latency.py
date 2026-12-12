import csv
import contextlib
import importlib.util
import io
import json
import tempfile
import unittest
from pathlib import Path


MODULE_PATH = Path(__file__).resolve().parents[1] / "iq4af" / "latency.py"
SPEC = importlib.util.spec_from_file_location("iq4af_latency_test", str(MODULE_PATH))
latency = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(latency)


def event(trial, name, ns, **extra):
    row = dict(trial_id=trial, event=name, timestamp_ns=str(ns),
               clock_id="mono-a", evidence_class="simulation", group_id="chart-a",
               lens_id="80mm-ls-fixture", hap_generation="declared-sim", direction="near",
               lux="100")
    row.update(extra)
    return row


def successful(trial="t1", focus_ms=40, base=0, **extra):
    return [event(trial, "half_press", base, **extra),
            event(trial, "af_start", base + 5_000_000, **extra),
            event(trial, "focus_confirm", base + focus_ms * 1_000_000, **extra),
            event(trial, "release", base + 50_000_000, **extra),
            event(trial, "exposure_start", base + 60_000_000, **extra),
            event(trial, "exposure_end", base + 70_000_000, **extra),
            event(trial, "preview_ready", base + 90_000_000, **extra)]


class LatencyTests(unittest.TestCase):
    def test_shuffled_rows_and_large_integer_clock(self):
        rows = successful(base=2**62)
        result = latency.analyze_events(list(reversed(rows)))
        trial = result["trials"][0]
        self.assertTrue(trial["valid"])
        self.assertEqual(trial["metrics"]["first_focus_ms"], 40)
        self.assertEqual(trial["metrics"]["af_to_focus_ms"], 35)
        self.assertEqual(trial["metrics"]["shutter_lag_ms"], 10)
        self.assertEqual(trial["metrics"]["exposure_to_preview_ms"], 30)
        self.assertFalse(result["physical_hardware_tested"])
        json.dumps(result, allow_nan=False)

    def test_missing_focus_preserves_failure_denominator(self):
        rows = successful("ok")
        rows += [event("timeout", "half_press", 0),
                 event("timeout", "af_start", 1, status="timeout")]
        result = latency.analyze_events(rows)
        summary = result["groups"][0]
        self.assertEqual(summary["n_trials"], 2)
        self.assertEqual(summary["n_focus_confirmed"], 1)
        self.assertEqual(summary["n_explicit_failures"], 1)
        self.assertEqual(summary["focus_confirmation_fraction_all_trials"], 0.5)
        self.assertEqual(summary["metrics"]["first_focus_ms"]["n"], 1)

    def test_mixed_clock_invalidates_intervals(self):
        rows = successful()
        rows[-1]["clock_id"] = "another-unmapped-clock"
        trial = latency.analyze_events(rows)["trials"][0]
        self.assertFalse(trial["valid"])
        self.assertIn("mixed_clock_id", trial["errors"])
        self.assertTrue(all(value is None for value in trial["metrics"].values()))

    def test_duplicate_focus_is_ambiguous(self):
        rows = successful()
        rows.append(event("t1", "focus_confirm", 41_000_000))
        trial = latency.analyze_events(rows)["trials"][0]
        self.assertFalse(trial["valid"])
        self.assertIn("duplicate_event:focus_confirm", trial["errors"])
        self.assertFalse(trial["focus_confirmed"])

    def test_negative_float_nonfinite_or_bool_time_rejected(self):
        for stamp in ("-1", "1.5", "1e9", "NaN", float("inf"), True,
                      str(2**63), "9" * 10000):
            with self.subTest(timestamp=stamp):
                rows = successful()
                rows[0]["timestamp_ns"] = stamp
                self.assertFalse(latency.analyze_events(rows)["trials"][0]["valid"])

    def test_inverted_causal_event_order(self):
        rows = successful()
        rows[2]["timestamp_ns"] = "100000000"
        trial = latency.analyze_events(rows)["trials"][0]
        self.assertFalse(trial["valid"])
        self.assertIn("event_order:focus_confirm>exposure_start", trial["errors"])

    def test_segment_pairing_duration_and_explicit_reversal(self):
        rows = successful()
        rows += [event("t1", "lens_move_start", 6_000_000, direction="near"),
                 event("t1", "lens_move_end", 12_000_000, direction="near"),
                 event("t1", "lens_move_start", 14_000_000, direction="far"),
                 event("t1", "lens_move_end", 24_000_000, direction="far"),
                 event("t1", "lens_move_start", 26_000_000, direction="far"),
                 event("t1", "lens_move_end", 30_000_000, direction="far")]
        trial = latency.analyze_events(list(reversed(rows)))["trials"][0]
        self.assertTrue(trial["valid"])
        self.assertEqual(trial["metrics"]["lens_motion_total_ms"], 20)
        self.assertEqual(trial["metrics"]["lens_move_count"], 3)
        self.assertEqual(trial["metrics"]["search_reversals"], 1)
        self.assertEqual(trial["conditions"]["direction"], "near")

    def test_simultaneous_segment_boundary_ignores_csv_order(self):
        rows = successful()
        rows += [event("t1", "lens_move_start", 6_000_000, direction="near"),
                 event("t1", "lens_move_start", 12_000_000, direction="far"),
                 event("t1", "lens_move_end", 12_000_000, direction="near"),
                 event("t1", "lens_move_end", 20_000_000, direction="far")]
        for ordered in (rows, list(reversed(rows))):
            trial = latency.analyze_events(ordered)["trials"][0]
            self.assertTrue(trial["valid"])
            self.assertEqual(trial["metrics"]["lens_move_count"], 2)
            self.assertEqual(trial["metrics"]["search_reversals"], 1)

    def test_isolated_zero_duration_or_duplicate_motion_edges_invalid(self):
        for moves in (
            [event("t1", "lens_move_start", 6_000_000), event("t1", "lens_move_end", 6_000_000)],
            [event("t1", "lens_move_start", 6_000_000), event("t1", "lens_move_start", 6_000_000),
             event("t1", "lens_move_end", 8_000_000)],
        ):
            with self.subTest(moves=moves):
                self.assertFalse(latency.analyze_events(successful() + moves)["trials"][0]["valid"])

    def test_missing_motion_telemetry_is_unknown_not_zero_moves(self):
        trial = latency.analyze_events(successful())["trials"][0]
        self.assertIsNone(trial["metrics"]["lens_move_count"])

    def test_motion_outside_af_window_is_invalid(self):
        for start, end in ((1_000_000, 8_000_000), (39_000_000, 41_000_000)):
            rows = successful() + [event("t1", "lens_move_start", start),
                                   event("t1", "lens_move_end", end)]
            self.assertFalse(latency.analyze_events(rows)["trials"][0]["valid"])

    def test_release_order_without_exposure_start_still_checked(self):
        for endpoint in ("exposure_end", "preview_ready"):
            rows = [event("t1", "half_press", 0), event("t1", "release", 100),
                    event("t1", endpoint, 50)]
            trial = latency.analyze_events(rows)["trials"][0]
            self.assertFalse(trial["valid"])
            self.assertIn("event_order:release>" + endpoint, trial["errors"])

    def test_unknown_segment_direction_cannot_infer_search(self):
        rows = successful()
        rows += [event("t1", "lens_move_start", 6_000_000, direction=""),
                 event("t1", "lens_move_end", 12_000_000, direction="")]
        trial = latency.analyze_events(rows)["trials"][0]
        self.assertTrue(trial["valid"])
        self.assertIsNone(trial["metrics"]["search_reversals"])

    def test_unpaired_or_overlapping_segments_fail(self):
        for moves in (
            [event("t1", "lens_move_end", 10)],
            [event("t1", "lens_move_start", 10)],
            [event("t1", "lens_move_start", 10), event("t1", "lens_move_start", 20),
             event("t1", "lens_move_end", 30)],
        ):
            with self.subTest(moves=moves):
                self.assertFalse(latency.analyze_events(successful() + moves)["trials"][0]["valid"])

    def test_incompatible_conditions_never_pool(self):
        variants = [dict(), dict(evidence_class="host"), dict(evidence_class="back"),
                    dict(lens_id="different-lens"), dict(hap_generation="different-hap"),
                    dict(direction="far"), dict(lux="1"), dict(group_id="chart-b")]
        rows = []
        for i, extra in enumerate(variants):
            rows.extend(successful(str(i), **extra))
        result = latency.analyze_events(rows)
        self.assertEqual(len(result["groups"]), len(variants))
        self.assertTrue(all(g["n_trials"] == 1 for g in result["groups"]))

    def test_unknown_conditions_keep_individual_trials(self):
        rows = successful("a", hap_generation="") + successful("b", hap_generation="")
        result = latency.analyze_events(rows)
        self.assertEqual(len(result["groups"]), 2)
        self.assertTrue(all(g["pooling_scope"] == "single_trial_unknown_conditions" for g in result["groups"]))

    def test_nearest_rank_tail_and_count(self):
        rows = []
        for i in range(1, 21):
            rows += successful(str(i), focus_ms=i + 5)
        stats = latency.analyze_events(rows)["groups"][0]["metrics"]["first_focus_ms"]
        self.assertEqual(stats["n"], 20)
        self.assertEqual(stats["p50"], 15)
        self.assertEqual(stats["p95"], 24)

    def test_explicit_failure_cannot_also_be_confirmed(self):
        rows = successful()
        rows[0]["status"] = "failed"
        trial = latency.analyze_events(rows)["trials"][0]
        self.assertFalse(trial["valid"])
        self.assertIn("status_focus_conflict", trial["errors"])

    def test_invalid_metadata_keeps_trial_in_denominator(self):
        rows = successful("a") + successful("b")
        rows[-1]["evidence_class"] = "anything"
        result = latency.analyze_events(rows)
        self.assertEqual(result["n_trials"], 2)
        self.assertEqual(sum(g["n_trials"] for g in result["groups"]), 2)
        self.assertEqual(sum(g["n_invalid"] for g in result["groups"]), 1)

    def test_missing_identifier_and_empty_input_are_rejected(self):
        with self.assertRaises(ValueError):
            latency.analyze_events([])
        with self.assertRaises(ValueError):
            latency.analyze_events([dict(event="half_press", timestamp_ns="0")])

    def test_optional_exposure_frame_id(self):
        rows = successful()
        self.assertIsNone(latency.analyze_events(rows)["trials"][0]["exposure_frame_id"])
        rows[4]["frame_id"] = "  captured-0001  "
        trial = latency.analyze_events(rows)["trials"][0]
        self.assertTrue(trial["valid"])
        self.assertEqual(trial["exposure_frame_id"], "captured-0001")
        rows[4]["frame_id"] = "  "
        self.assertIsNone(latency.analyze_events(rows)["trials"][0]["exposure_frame_id"])

    def test_frame_id_on_wrong_event_rejected(self):
        rows = successful()
        rows[2]["frame_id"] = "captured-0001"
        with self.assertRaisesRegex(ValueError, "only on exposure_start"):
            latency.analyze_events(rows)

    def test_frame_id_reuse_across_trials_rejected(self):
        rows = successful("a") + successful("b")
        for row in rows:
            if row["event"] == "exposure_start":
                row["frame_id"] = "reused-frame"
        with self.assertRaisesRegex(ValueError, "reused across trials"):
            latency.analyze_events(rows)

    def test_duplicate_exposure_start_has_no_unambiguous_frame_id(self):
        rows = successful()
        rows[4]["frame_id"] = "captured-0001"
        rows.append(dict(rows[4]))
        trial = latency.analyze_events(rows)["trials"][0]
        self.assertFalse(trial["valid"])
        self.assertIsNone(trial["exposure_frame_id"])

    def test_csv_optional_frame_id_and_reuse(self):
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / "events.csv"
            rows = successful()
            rows[4]["frame_id"] = "captured-0001"
            with source.open("w", newline="") as stream:
                writer = csv.DictWriter(stream, fieldnames=list(rows[0]) + ["frame_id"])
                writer.writeheader()
                writer.writerows(rows)
            result = latency.analyze_event_csv(source)
            self.assertEqual(result["trials"][0]["exposure_frame_id"], "captured-0001")

    def test_csv_and_output_no_overwrite(self):
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / "events.csv"
            output = Path(directory) / "result.json"
            rows = successful()
            with source.open("w", newline="") as stream:
                writer = csv.DictWriter(stream, fieldnames=list(rows[0]))
                writer.writeheader()
                writer.writerows(rows)
            self.assertEqual(latency.main(["--input", str(source), "--output", str(output)]), 0)
            original = output.read_bytes()
            with contextlib.redirect_stderr(io.StringIO()):
                with self.assertRaises(SystemExit) as error:
                    latency.main(["--input", str(source), "--output", str(output)])
            self.assertEqual(error.exception.code, 2)
            self.assertEqual(output.read_bytes(), original)

    def test_csv_header_ambiguity_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / "bad.csv"
            source.write_text("trial_id,event,timestamp_ns,clock_id,evidence_class,event\na,half_press,0,c,simulation,af_start\n")
            with self.assertRaises(ValueError):
                latency.analyze_event_csv(source)

    def test_csv_excess_columns_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            source = Path(directory) / "bad.csv"
            source.write_text("trial_id,event,timestamp_ns,clock_id,evidence_class\na,half_press,0,c,simulation,extra\n")
            with self.assertRaises(ValueError):
                latency.analyze_event_csv(source)


if __name__ == "__main__":
    unittest.main()
