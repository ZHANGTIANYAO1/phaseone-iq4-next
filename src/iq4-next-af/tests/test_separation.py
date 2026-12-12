import unittest

from iq4af.separation import audit
from iq4af.sequence import analyze_rows


def inputs(second=(.4, .65, 1., .6, .3), second_group="A"):
    rows = []
    for name, values, group in [("sw1", [.2,.54,1.,.6,.3], "A"), ("sw2", second, second_group)]:
        for step, value in enumerate(values):
            rows.append(dict(evidence_class="simulation", group_id=group, lens_id="sim",
                             frame_id=name+str(step), position=step, sequence_id=name, score=value,
                             trial_id=name, valid=True, role="bracket", direction="near_to_far",
                             reference_sequence_id=""))
    rows.append(dict(rows[0], frame_id="af01", trial_id="af1", sequence_id="test", role="af",
                     reference_sequence_id="sw1", position=None, score=.94))
    return rows


class SeparationTests(unittest.TestCase):
    def evaluate(self, rows, tol=0):
        seq = analyze_rows(rows, tol)
        self.assertEqual(seq["af_results"][0]["status"], "unknown")
        return audit(seq, rows, .9)

    def test_off_target_equals_cutoff_blocks_repeated_acceptance(self):
        result = self.evaluate(inputs(second=(.3,.9,1.,.4,.2)))
        self.assertEqual(result["trials"][0]["result"], "above")
        self.assertEqual(result["trials"][0]["repeated_result"], "unknown")
        self.assertEqual(result["references"]["bracket-0002"]["outside_window_hits"][0]["offset"], -1)

    def test_missing_off_target_controls_never_prove_resolution(self):
        result = self.evaluate(inputs(), tol=2)
        self.assertEqual(result["trials"][0]["result"], "unknown")
        self.assertEqual(result["references"]["bracket-0001"]["reason"], "missing_off_target_side")

    def test_repeats_require_same_setup_and_peak(self):
        self.assertEqual(self.evaluate(inputs())["trials"][0]["repeated_result"], "above")
        for rows in (inputs(second_group="B"), inputs(second=(.4,1.,.5,.3,.2))):
            self.assertEqual(self.evaluate(rows)["trials"][0]["repeated_result"], "unknown")
