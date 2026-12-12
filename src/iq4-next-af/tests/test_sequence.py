import copy
import csv
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest


MODULE_PATH = Path(__file__).resolve().parents[1] / "iq4af" / "sequence.py"
SPEC = importlib.util.spec_from_file_location("iq4af_sequence_under_test", str(MODULE_PATH))
sequence = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(sequence)


def frame(frame_id, position, score, **changes):
    row = {"sequence_id": "ref", "frame_id": frame_id, "position": position,
           "score": score, "valid": True, "direction": "near_to_far", "trial_id": "t1",
           "role": "bracket", "reference_sequence_id": "", "evidence_class": "simulation",
           "group_id": "scene1", "lens_id": "80-LS", "aperture": "5.6", "lux": "100"}
    row.update(changes)
    return row


def bracket(sequence_id="ref", trial_id="t1", direction="near_to_far", peak=2.0, **changes):
    positions = [0.0, 1.0, 2.0, 3.0, 4.0]
    if direction == "far_to_near":
        positions.reverse()
    return [frame("%s-%s-%s-%s" % (sequence_id, trial_id, direction, position),
                  position, 10.0 - (position - peak) ** 2, sequence_id=sequence_id,
                  trial_id=trial_id, direction=direction, **changes) for position in positions]


def af(frame_id="af1", position=2.0, score=10.0, **changes):
    row = frame(frame_id, position, score, sequence_id="afseq", role="af", reference_sequence_id="ref")
    row.update(changes)
    return row


class SequenceTests(unittest.TestCase):
    def test_known_peak_and_position_hits_use_all_af_denominator(self):
        rows = bracket() + [af(), af("af2", 3.0), af("af3", ""),
                            af("af4", 2.0, valid=False, invalid_reason="low_texture")]
        report = sequence.analyze_rows(rows, position_tolerance=0.25)
        peak = report["bracket_sweeps"][0]
        self.assertTrue(peak["reference_eligible"])
        self.assertEqual(peak["reference_position"], 2.0)
        self.assertAlmostEqual(peak["interpolated_position"], 2.0)
        self.assertEqual(report["counts"]["af_hits"], 1)
        self.assertEqual(report["counts"]["af_misses"], 1)
        self.assertEqual(report["counts"]["af_unknown"], 2)
        self.assertEqual(report["af_summary"][0]["hit_fraction_all_af_frames"], 0.25)
        unknown = report["af_results"][2]
        self.assertEqual(unknown["reason"], "missing_af_position")
        self.assertEqual(unknown["score"], 10.0)
        self.assertEqual(unknown["reference_peak_score"], 10.0)

    def test_nonuniform_parabola_fit_is_advisory(self):
        rows = [frame("n1", 0.0, 8.4375), frame("n2", 1.0, 9.9375), frame("n3", 3.0, 6.9375)]
        report = sequence.analyze_rows(rows + [af(position=1.25)], position_tolerance=0.1)
        peak = report["bracket_sweeps"][0]
        self.assertAlmostEqual(peak["interpolated_position"], 1.25)
        self.assertEqual(peak["reference_position"], 1.0)
        self.assertEqual(report["af_results"][0]["status"], "miss")

    def test_flat_tied_boundary_and_reversal_are_ineligible(self):
        cases = [([1, 1, 1], [0, 1, 2], "flat_scores"),
                 ([1, 3, 3, 1], [0, 1, 2, 3], "ambiguous_maximum"),
                 ([3, 2, 1], [0, 1, 2], "boundary_maximum"),
                 ([1, 3, 2, 1], [0, 2, 1, 3], "nonmonotonic_or_direction_mismatch")]
        for scores, positions, expected in cases:
            with self.subTest(expected=expected):
                report = sequence.analyze_rows([frame("f%d" % index, position, score)
                                                for index, (position, score) in enumerate(zip(positions, scores))])
                sweep = report["bracket_sweeps"][0]
                self.assertFalse(sweep["reference_eligible"])
                self.assertIn(expected, sweep["issues"])

    def test_duplicate_positions_and_wrong_direction_are_flagged(self):
        rows = [frame("f1", 0, 1), frame("f2", 1, 3), frame("f3", 1, 2)]
        sweep = sequence.analyze_rows(rows)["bracket_sweeps"][0]
        self.assertIn("duplicate_positions", sweep["issues"])
        wrong = bracket(direction="far_to_near")
        wrong.reverse()
        sweep = sequence.analyze_rows(wrong)["bracket_sweeps"][0]
        self.assertIn("nonmonotonic_or_direction_mismatch", sweep["issues"])

    def test_invalid_bracket_cannot_silently_skip_possible_peak(self):
        rows = bracket()
        rows[1]["valid"] = False
        rows[1]["score"] = ""
        rows[1]["invalid_reason"] = "noise"
        report = sequence.analyze_rows(rows + [af()])
        sweep = report["bracket_sweeps"][0]
        self.assertFalse(sweep["reference_eligible"])
        self.assertEqual(sweep["invalid_frames"][0]["reason"], "noise")
        self.assertEqual(report["af_results"][0]["reason"], "reference_ineligible")

    def test_reference_must_be_independent_and_metadata_compatible(self):
        rows = bracket() + [af("same", sequence_id="ref"),
                            af("missing", reference_sequence_id="other"),
                            af("ev", evidence_class="back"), af("lux", lux="1")]
        report = sequence.analyze_rows(rows)
        self.assertEqual([row["reason"] for row in report["af_results"]],
                         ["reference_is_not_independent", "reference_not_found",
                          "reference_metadata_or_evidence_mismatch", "reference_metadata_or_evidence_mismatch"])
        self.assertEqual(report["counts"]["af_unknown"], 4)

    def test_direction_and_trial_disambiguate_reference(self):
        rows = bracket(trial_id="t1") + bracket(trial_id="t1", direction="far_to_near", peak=3)
        report = sequence.analyze_rows(rows + [af(direction="far_to_near", position=3)], 0)
        self.assertEqual(report["af_results"][0]["status"], "hit")
        self.assertEqual(report["af_results"][0]["reference_position"], 3)
        rows = bracket(trial_id="t1") + bracket(trial_id="t2")
        report = sequence.analyze_rows(rows + [af(trial_id="t3")])
        self.assertEqual(report["af_results"][0]["reason"], "ambiguous_reference")

    def test_single_opposite_direction_reference_is_unknown(self):
        report = sequence.analyze_rows(bracket() + [af(direction="far_to_near")])
        self.assertEqual(report["af_results"][0]["status"], "unknown")
        self.assertEqual(report["af_results"][0]["reason"], "reference_direction_mismatch")

    def test_near_plateau_and_competing_local_peaks_are_ineligible(self):
        cases = [([1, 9.95, 10, 9, 1], "insufficient_peak_margin"),
                 ([1, 10, 3, 9.6, 1], "competing_local_maximum")]
        for scores, expected in cases:
            with self.subTest(expected=expected):
                rows = [frame("f%d" % index, index, score) for index, score in enumerate(scores)]
                sweep = sequence.analyze_rows(rows)["bracket_sweeps"][0]
                self.assertFalse(sweep["reference_eligible"])
                self.assertIn(expected, sweep["issues"])
        report = sequence.analyze_rows(bracket())
        self.assertEqual(report["ambiguity_policy"]["minimum_sampled_peak_margin_fraction"], 0.01)
        self.assertEqual(report["ambiguity_policy"]["competing_interior_local_peak_ratio"], 0.95)

    def test_af_summary_separates_directions(self):
        rows = bracket() + bracket(direction="far_to_near")
        rows += [af("fwd", 2), af("rev", 3, direction="far_to_near")]
        report = sequence.analyze_rows(rows, 0)
        self.assertEqual(len(report["af_summary"]), 2)
        summaries = {summary["direction"]: summary for summary in report["af_summary"]}
        self.assertEqual(summaries["near_to_far"]["hit_fraction_all_af_frames"], 1.0)
        self.assertEqual(summaries["far_to_near"]["hit_fraction_all_af_frames"], 0.0)

    def test_repeatability_and_paired_hysteresis_separate_evidence(self):
        rows = bracket(trial_id="t1", peak=2) + bracket(trial_id="t1", direction="far_to_near", peak=1)
        rows += bracket(trial_id="t2", peak=3) + bracket(trial_id="t2", direction="far_to_near", peak=2)
        rows += bracket(sequence_id="physical", evidence_class="back")
        report = sequence.analyze_rows(rows)
        self.assertEqual(len(report["repeatability"]), 2)
        simulation = next(group for group in report["repeatability"] if group["evidence_class"] == "simulation")
        self.assertEqual(simulation["directions"]["near_to_far"]["range"], 1)
        self.assertEqual(simulation["paired_hysteresis"]["summary"]["count"], 2)
        self.assertEqual(simulation["paired_hysteresis"]["summary"]["mean"], 1)
        physical = next(group for group in report["repeatability"] if group["evidence_class"] == "back")
        self.assertEqual(physical["paired_hysteresis"]["summary"]["count"], 0)

    def test_missing_group_does_not_pool_unrelated_sequences(self):
        report = sequence.analyze_rows(bracket(group_id="") + bracket(sequence_id="other", group_id=""))
        self.assertEqual(len(report["repeatability"]), 2)

    def test_inconsistent_metadata_within_sweep_is_rejected_as_reference(self):
        rows = bracket()
        rows[1]["aperture"] = "8"
        sweep = sequence.analyze_rows(rows)["bracket_sweeps"][0]
        self.assertIn("inconsistent_metadata", sweep["issues"])
        self.assertFalse(sweep["reference_eligible"])

    def test_invalid_numbers_booleans_ids_and_required_fields_fail_closed(self):
        changes = [{"score": float("nan")}, {"position": float("inf")}, {"valid": "yes"},
                   {"direction": "ascending"}, {"score": -1}, {"evidence_class": "physical"}]
        for change in changes:
            with self.subTest(change=change), self.assertRaises(ValueError):
                row = frame("x", 0, 1)
                row.update(change)
                sequence.analyze_rows([row])
        with self.assertRaises(ValueError):
            sequence.analyze_rows([frame("x", 0, 1), frame("x", 1, 2)])
        row = frame("x", 0, 1)
        del row["valid"]
        with self.assertRaises(ValueError):
            sequence.analyze_rows([row])
        for tolerance in (float("nan"), -1, True, "bad"):
            with self.subTest(tolerance=tolerance), self.assertRaises(ValueError):
                sequence.analyze_rows(bracket(), tolerance)

    def test_csv_cli_refuses_overwrite_and_rejects_extra_or_duplicate_columns(self):
        with tempfile.TemporaryDirectory() as temp:
            source = Path(temp) / "scored.csv"
            target = Path(temp) / "report.json"
            rows = bracket() + [af(position="")]
            with source.open("w", newline="") as handle:
                writer = csv.DictWriter(handle, fieldnames=list(rows[0]))
                writer.writeheader()
                writer.writerows(rows)
            self.assertEqual(sequence.main(["--input", str(source), "--output", str(target)]), 0)
            saved = target.read_bytes()
            self.assertEqual(json.loads(saved)["counts"]["af_unknown"], 1)
            self.assertEqual(sequence.main(["--input", str(source), "--output", str(target)]), 2)
            self.assertEqual(target.read_bytes(), saved)
            source.write_text("sequence_id,sequence_id\na,b\n")
            with self.assertRaises(ValueError):
                sequence.analyze_sequence_csv(source)
            with source.open("w", newline="") as handle:
                writer = csv.DictWriter(handle, fieldnames=list(rows[0]))
                writer.writeheader()
                writer.writerow(rows[0])
            with source.open("a") as handle:
                handle.write(",".join(["x"] * (len(rows[0]) + 1)) + "\n")
            with self.assertRaises(ValueError):
                sequence.analyze_sequence_csv(source)

    def test_report_is_json_finite_and_does_not_mutate_input(self):
        rows = bracket() + [af(position=None)]
        original = copy.deepcopy(rows)
        json.dumps(sequence.analyze_rows(rows), allow_nan=False)
        self.assertEqual(rows, original)


if __name__ == "__main__":
    unittest.main()
