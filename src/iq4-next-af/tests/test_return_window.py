import copy
import hashlib
import json
from pathlib import Path
import tempfile
import unittest

from iq4af.return_window import review_series, run
from iq4af.windows import review as review_sweep

ROOT = Path(__file__).resolve().parents[3]
EXAMPLE = ROOT / "src/iq4-next-af/examples/return-simulation.json"


def clean():
    return json.loads(EXAMPLE.read_text())


def interval(value):
    return [value - 50000, value + 50000]


def long_series(count):
    """Explicit simulated observations, not a repair of measured input."""
    doc = clean()
    doc["steps"] = []
    doc["frames"] = [doc["frames"][0]]
    for index in range(count):
        offset = index * 40000000
        doc["steps"].append(dict(session_id=doc["session_id"], clock_id=doc["clock_id"],
            step_id="S"+str(index+1), position_kind="observed", position=35+2*index,
            move_start_ns=interval(offset+11000000), settle_kind="observed_stable",
            settled_ns=interval(offset+20000000), floor_frame=50+index))
        doc["frames"].append(dict(session_id=doc["session_id"], clock_id=doc["clock_id"],
            frame_id=51+index, timing_kind="optical_interval",
            exposure_start_ns=interval(offset+23000000), exposure_end_ns=interval(offset+30000000),
            completed_ns=interval(offset+32000000), submitted_ns=interval(offset+34000000)))
    offset=count*40000000
    doc["return_step"]=dict(session_id=doc["session_id"],clock_id=doc["clock_id"],
        step_id="CHECK",position_kind="observed",position=doc["steps"][count//2]["position"],
        move_start_ns=interval(offset+11000000),settle_kind="observed_stable",
        settled_ns=interval(offset+20000000),floor_frame=50+count)
    doc["frames"].append(dict(session_id=doc["session_id"],clock_id=doc["clock_id"],
        frame_id=51+count,timing_kind="optical_interval",
        exposure_start_ns=interval(offset+23000000),exposure_end_ns=interval(offset+30000000),
        completed_ns=interval(offset+32000000),submitted_ns=interval(offset+34000000)))
    doc["recorded_until_ns"]=interval((count+1)*40000000)
    doc["motion_coverage"][0]["end_ns"]=doc["recorded_until_ns"][:]
    return doc


class ReturnWindow(unittest.TestCase):
    def reject(self, doc, issue, prefix=None):
        original=copy.deepcopy(doc)
        result=review_series(doc)
        self.assertEqual(doc,original)
        self.assertFalse(result["series_eligible"])
        self.assertIn(issue,result["issue_counts"])
        if prefix is not None:
            self.assertEqual(prefix,result["eligible_prefix"])
        self.assertTrue(all(not row["delays_ns"] for row in result["steps"] if not row["eligible"]))
        return result

    def test_positive_example_and_compatible_report_shape(self):
        doc=clean()
        original=copy.deepcopy(doc)
        result=review_series(doc)
        self.assertEqual([35,37,39,42,45],[s["position"] for s in doc["steps"]])
        self.assertEqual(doc,original)
        self.assertTrue(result["series_eligible"])
        self.assertEqual((6,6),(result["n_steps"],result["eligible_prefix"]))
        self.assertEqual(("CHECK",39,56),(result["steps"][-1]["step_id"],
            result["steps"][-1]["position"],result["steps"][-1]["expected_frame_id"]))
        self.assertFalse(result["physical_hardware_tested"])
        normal={k:v for k,v in doc.items() if k!="return_step"}
        normal["schema"]="iq4af.windows.v1"
        self.assertEqual(set(result),set(review_sweep(normal)))

    def test_reverse_sweep_and_independent_return(self):
        doc=clean()
        doc["direction"]="far_to_near"
        for step in doc["steps"]+[doc["return_step"]]:
            step["position"]=-step["position"]
        self.assertTrue(review_series(doc)["series_eligible"])
        self.assertEqual(-39,review_series(doc)["steps"][-1]["position"])

    def test_three_and_fifteen_sweep_steps_plus_return(self):
        for count in (3,15):
            with self.subTest(count=count):
                result=review_series(long_series(count))
                self.assertTrue(result["series_eligible"])
                self.assertEqual(count+1,result["n_steps"])
                self.assertEqual(count+1,result["eligible_prefix"])
        for count in (2,16):
            with self.assertRaisesRegex(ValueError,"3 to 15"):
                review_series(long_series(count))

    def test_return_is_sampled_interior_but_not_peak_choice(self):
        doc=clean()
        doc["return_step"]["position"]=37
        self.assertTrue(review_series(doc)["series_eligible"])
        for position in (35,45,40):
            doc=clean()
            doc["return_step"]["position"]=position
            self.reject(doc,"return_position_not_sampled_interior",5)

    def test_no_command_ack_unknown_or_synthetic_observation(self):
        for field,value,issue in (("position_kind","relative_command","no_position_observation"),
                                  ("position",None,"no_position_observation"),
                                  ("settle_kind","ack_only","unverified_move_and_settle"),
                                  ("settled_ns",None,"unverified_move_and_settle")):
            doc=clean();doc["return_step"][field]=value
            self.reject(doc,issue,5)
        doc=clean();doc["return_step"]["position_kind"]="synthetic"
        with self.assertRaises(ValueError):
            review_series(doc)

    def test_return_requires_start_after_previous_submission(self):
        doc=clean()
        doc["return_step"]["move_start_ns"]=[173950000,174050000]
        result=self.reject(doc,"motion_before_previous_submission",4)
        self.assertIn("submission_outside_window",result["steps"][-2]["issues"])
        doc["return_step"]["move_start_ns"]=[174050001,174150000]
        self.assertTrue(review_series(doc)["series_eligible"])

    def test_early_return_exposure_cannot_use_late_delivery(self):
        doc=clean()
        frame=doc["frames"][-1]
        frame["exposure_start_ns"]=[189950000,190050000]
        frame["exposure_end_ns"]=[194950000,195050000]
        result=self.reject(doc,"exposure_not_proven_after_settle",5)
        self.assertFalse(result["steps"][-1]["eligible"])

    def test_uncertainty_must_clear_return_settlement(self):
        doc=clean()
        doc["frames"][-1]["exposure_start_ns"]=[198050000,198150000]
        self.reject(doc,"exposure_not_proven_after_settle",5)
        doc["frames"][-1]["exposure_start_ns"][0]+=1
        self.assertTrue(review_series(doc)["series_eligible"])

    def test_return_exposure_completion_submission_order(self):
        cases=(
            ("exposure_start_ns",None,"no_optical_interval"),
            ("timing_kind","arrival_only","no_optical_interval"),
            ("exposure_end_ns",[200000000,200100000],"invalid_exposure_or_completion_order"),
            ("completed_ns",[205000000,205100000],"invalid_exposure_or_completion_order"),
            ("submitted_ns",[209500000,209600000],"unverified_submission"),
            ("submitted_ns",[220000000,220100000],"worst_case_age_exceeded"),
        )
        for field,value,issue in cases:
            with self.subTest(field=field,issue=issue):
                doc=clean();doc["frames"][-1][field]=value
                self.reject(doc,issue,5)
        doc=clean()
        doc["return_step"]["settled_ns"]=[180000000,180100000]
        self.reject(doc,"unverified_move_and_settle",5)

    def test_return_must_have_new_first_frame_and_known_floor(self):
        doc=clean();doc["frames"].pop()
        self.reject(doc,"missing_first_frame",5)
        doc=clean();doc["frames"][-1]["frame_id"]=57
        self.reject(doc,"missing_first_frame",5)
        doc=clean();doc["return_step"]["floor_frame"]=None
        self.reject(doc,"unverified_floor_frame",5)
        doc=clean();doc["return_step"]["floor_frame"]=54
        self.reject(doc,"frame_reuse",5)
        doc=clean();doc["frames"][-1]["frame_id"]=55
        with self.assertRaises(ValueError):
            review_series(doc)

    def test_same_clock_session_and_completion_history(self):
        for section in ("return_step","frame"):
            for field in ("clock_id","session_id"):
                doc=clean()
                row=doc["return_step"] if section=="return_step" else doc["frames"][-1]
                row[field]="other"
                result=self.reject(doc,"unverified_"+field,0)
                self.assertEqual({},result["eligible_prefix_timing"])
        doc=clean()
        doc["frames"][-1]["completed_ns"]=doc["frames"][-2]["completed_ns"][:]
        self.reject(doc,"unverifiable_completion_order",0)

    def test_recording_and_coverage_extend_through_return(self):
        doc=clean()
        doc["recorded_until_ns"]=[199950000,200050000]
        self.reject(doc,"exposure_not_proven_inside_window",5)
        doc=clean()
        doc["motion_coverage"][0]["end_ns"]=[199950000,200050000]
        self.reject(doc,"incomplete_motion_coverage",0)
        doc=clean()
        doc["motion_coverage"]=[dict(start_ns=[0,0],end_ns=[179000000,179100000]),
            dict(start_ns=[180000000,180100000],end_ns=doc["recorded_until_ns"][:])]
        self.reject(doc,"motion_coverage_gap",0)
        doc=clean();doc["continuous_motion_log"]=False
        self.reject(doc,"unverified_motion_coverage",0)

    def test_prior_sweep_failure_cannot_be_recovered_by_return(self):
        doc=clean();doc["steps"][1]["position"]=34
        result=self.reject(doc,"wrong_position_order",1)
        self.assertIn("prior_failure_requires_new_series",result["steps"][-1]["issues"])

    def test_exact_large_integer_times_no_input_rewriting(self):
        doc=clean()
        baseline=review_series(doc)
        for row in [doc]+doc["steps"]+[doc["return_step"]]+doc["frames"]+doc["motion_coverage"]:
            for key,value in row.items():
                if key.endswith("_ns") and type(value) is list:
                    row[key]=[n+(1<<62) for n in value]
        original=copy.deepcopy(doc)
        result=review_series(doc)
        self.assertEqual(result["steps"],baseline["steps"])
        self.assertEqual(result["eligible_prefix_timing"],baseline["eligible_prefix_timing"])
        self.assertEqual(doc,original)

    def test_return_structure_types_and_id_are_strict(self):
        for field,value in (("position",True),("floor_frame",True),("settled_ns",[1,2.5]),
                            ("move_start_ns",[False,1]),("step_id","not-CHECK")):
            doc=clean();doc["return_step"][field]=value
            with self.assertRaises(ValueError):
                review_series(doc)
        doc=clean();doc["steps"][-1]["step_id"]="CHECK"
        with self.assertRaises(ValueError):
            review_series(doc)
        doc=clean();del doc["return_step"]
        with self.assertRaises(ValueError):
            review_series(doc)

    def test_host_back_require_explicit_local_raw_logs(self):
        for evidence in ("host","back"):
            doc=clean();doc["evidence_class"]=evidence
            self.reject(doc,"missing_source_log:motion",0)
        with tempfile.TemporaryDirectory() as temporary:
            base=Path(temporary)
            doc=clean();doc["evidence_class"]="host";doc["source_logs"]={}
            for kind in ("motion","liveview","clock"):
                data=(kind+" simulated unit-test file").encode()
                (base/(kind+".log")).write_bytes(data)
                doc["source_logs"][kind]=dict(path=kind+".log",sha256=hashlib.sha256(data).hexdigest())
            result=review_series(doc,base_directory=base)
            self.assertTrue(result["series_eligible"])
            self.assertFalse(result["physical_hardware_tested"])
            doc["source_logs"]["clock"]["sha256"]="0"*64
            with self.assertRaisesRegex(ValueError,"SHA-256 mismatch"):
                review_series(doc,base_directory=base)

    def test_saved_input_duplicate_json_exclusive_output(self):
        with tempfile.TemporaryDirectory() as temporary:
            base=Path(temporary)
            source=base/"input.json";source.write_text(json.dumps(clean()))
            before=source.read_bytes()
            output=base/"result.json"
            result=run(source,output)
            self.assertEqual(json.loads(output.read_text()),result)
            self.assertEqual(source.read_bytes(),before)
            with self.assertRaises(FileExistsError):
                run(source,output)
            duplicate=base/"duplicate.json"
            duplicate.write_text('{"return_step":{},'+source.read_text()[1:])
            with self.assertRaisesRegex(ValueError,"duplicate JSON"):
                run(duplicate,base/"must-not-exist.json")
            self.assertFalse((base/"must-not-exist.json").exists())


if __name__=="__main__":
    unittest.main()
