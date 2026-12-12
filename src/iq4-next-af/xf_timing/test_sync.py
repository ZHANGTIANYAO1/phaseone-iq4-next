import copy
from fractions import Fraction
import json
from pathlib import Path
import random
import tempfile
import unittest

import demo
import sync
import sys
sys.path.insert(0,str(sync.HERE.parent))


def anchor(name,s,t):
    return dict(pair_id=name,source_ns=s,target_ns=t)


class EnvelopeTests(unittest.TestCase):
    def model(self,anchors=None,drift=100000000,valid=None):
        return sync.ClockMap("source","common",anchors or [anchor("a",[0,0],[100,100]),anchor("b",[1000,1000],[1100,1100])],
                             drift,valid or [0,1000],"rate","test bound")

    def test_outward_rounding_uses_exact_rationals(self):
        self.assertEqual(sync.outward(Fraction(3,2),Fraction(9,4)),[1,3])
        self.assertEqual(sync.outward(Fraction(0),Fraction(sync.MAX_NS)),[0,sync.MAX_NS])

    def test_known_affine_relation_and_uncertainty(self):
        model=self.model(drift=0)
        self.assertEqual(model.map_interval([250,260]),[350,360])
        uncertain=self.model([anchor("a",[0,2],[100,104]),anchor("b",[998,1000],[1098,1102])],0)
        result=uncertain.map_interval([250,260])
        self.assertLessEqual(result[0],350)
        self.assertGreaterEqual(result[1],360)

    def test_third_anchor_tightens_without_outlier_removal(self):
        two=self.model()
        three=self.model(two.anchors+[anchor("middle",[500,500],[600,600])])
        a,b=two.map_interval([500,500]),three.map_interval([500,500])
        self.assertGreater(a[1]-a[0],b[1]-b[0])
        self.assertEqual(b,[600,600])

    def test_variable_drift_truth_inside_every_interval(self):
        # Exact piecewise clock rate changes sign around nominal. This would
        # be wrongly treated as a single fitted slope by an affine-only tool.
        rng=random.Random(415004)
        for trial in range(80):
            bound=rng.randrange(1,90000000)
            rates=[Fraction(sync.PPB+rng.randrange(-bound,bound+1),sync.PPB) for _ in range(4)]
            def truth(x):
                total=Fraction(1000000)
                for segment,rate in enumerate(rates):
                    n=max(0,min(10000,x-segment*10000))
                    total+=n*rate
                return total
            anchors=[]
            for i,x in enumerate((100,10000,20000,30000,39900)):
                y=truth(x)
                anchors.append(anchor(str(i),[x-2,x+2],[demo.floor(y)-3,demo.ceil(y)+3]))
            model=self.model(anchors,bound,[0,40000])
            for _ in range(30):
                left=rng.randrange(103,39890)
                right=left+rng.randrange(0,min(9,39898-left))
                low,high=model.map_interval([left,right])
                self.assertLessEqual(Fraction(low),truth(left))
                self.assertGreaterEqual(Fraction(high),truth(right))

    def test_inverse_direction_uses_reciprocal_bounds(self):
        model=self.model(drift=100000000)
        inverse=model.inverse()
        self.assertEqual(inverse.source,"common")
        self.assertEqual(inverse.lower_rate,Fraction(10,11))
        self.assertEqual(inverse.upper_rate,Fraction(10,9))
        lo,hi=inverse.map_interval([350,360])
        self.assertLessEqual(lo,250)
        self.assertGreaterEqual(hi,260)

    def test_inconsistent_anchors_fail_globally(self):
        with self.assertRaisesRegex(ValueError,"inconsistent_sync_anchors"):
            self.model([anchor("a",[0,0],[100,100]),anchor("b",[1000,1000],[1100,1100]),anchor("c",[500,500],[800,800])],1)

    def test_reversed_clock_or_reset_is_not_repaired(self):
        with self.assertRaisesRegex(ValueError,"inconsistent_sync_anchors"):
            self.model([anchor("a",[0,0],[1100,1100]),anchor("b",[1000,1000],[100,100])])

    def test_duplicate_missing_and_unbracketed_anchors_refuse(self):
        for values in ([anchor("a",[0,0],[100,100])],
                       [anchor("a",[0,0],[100,100]),anchor("a",[1000,1000],[1100,1100])],
                       [anchor("a",[0,0],[100,100]),anchor("b",[0,0],[100,100])],
                       [anchor("a",[0,600],[100,700]),anchor("b",[400,1000],[500,1100])]):
            with self.subTest(anchors=values),self.assertRaises(ValueError):
                self.model(values)

    def test_no_extrapolation_even_inside_uncertain_outer_anchor(self):
        model=self.model([anchor("a",[0,10],[100,110]),anchor("b",[990,1000],[1090,1100])],0)
        for value in ([0,5],[9,10],[990,991],[1001,1001]):
            with self.subTest(value=value),self.assertRaisesRegex(ValueError,"extrapolation_forbidden"):
                model.map_interval(value)
        self.assertEqual(model.map_interval([10,990]),[100,1100])

    def test_drift_validity_and_unknown_bound_fail(self):
        for drift in (None,True,-1,1.5,1000000000):
            with self.subTest(drift=drift),self.assertRaises(ValueError):
                self.model(drift=drift)
        with self.assertRaises(ValueError):
            self.model(valid=[1,1000])

    def test_int64_boundaries_and_no_clamping(self):
        model=self.model([anchor("a",[0,0],[0,0]),anchor("b",[sync.MAX_NS,sync.MAX_NS],[sync.MAX_NS,sync.MAX_NS])],0,[0,sync.MAX_NS])
        self.assertEqual(model.map_interval([sync.MAX_NS-1,sync.MAX_NS]),[sync.MAX_NS-1,sync.MAX_NS])
        for value in ([0,sync.MAX_NS+1],[True,1],[1.,2],[2,1],[-1,0]):
            with self.subTest(value=value),self.assertRaises(ValueError):
                model.map_interval(value)
        with self.assertRaises(ValueError):
            sync.outward(Fraction(-1,10),Fraction(1))
        with self.assertRaises(ValueError):
            sync.outward(Fraction(sync.MAX_NS),Fraction(sync.MAX_NS)+Fraction(1,10))

    def test_caller_mutation_does_not_change_model(self):
        values=[anchor("a",[0,0],[100,100]),anchor("b",[1000,1000],[1100,1100])]
        valid=[0,1000]
        model=self.model(values,0,valid)
        values[0]["target_ns"][0]=99
        valid[0]=999
        self.assertEqual(model.map_interval([250,250]),[350,350])

    def test_closed_intervals_do_not_invent_order(self):
        self.assertFalse(sync.compare_intervals([1,2],[2,3])["proven"])
        self.assertTrue(sync.compare_intervals([1,2],[2,3],False)["proven"])
        self.assertEqual(sync.compare_intervals([10,12],[2,3])["relation"],"proven_opposite")
        self.assertFalse(sync.compare_intervals([1,10],[2,3])["proven"])

    def test_latency_cannot_silently_take_midpoint(self):
        with self.assertRaises(ValueError):
            sync.latency_point([10,11])
        self.assertEqual(sync.latency_point([10,10]),10)
        from iq4af.latency import analyze_events
        model=self.model(drift=0)
        values=[sync.latency_point(model.map_interval([x,x])) for x in (100,400)]
        rows=[dict(trial_id="sim",event=event,timestamp_ns=str(value),clock_id="common",evidence_class="simulation")
              for event,value in zip(("half_press","focus_confirm"),values)]
        result=analyze_events(rows)
        self.assertEqual(result["trials"][0]["metrics"]["first_focus_ms"],.0003)


class LogIntegrationTests(unittest.TestCase):
    def setUp(self):
        self.temp=tempfile.TemporaryDirectory()
        self.root=Path(self.temp.name)
        self.folder=self.root/"input"
        self.job,self.logs=demo.fixture(self.folder)
        self.original={path:sync.digest(path) for path in (sync.HERE.parent/"iq4af/windows.py",sync.HERE.parent/"iq4af/return_window.py",sync.HERE.parent/"iq4af/latency.py")}

    def tearDown(self):
        for path,expected in self.original.items():
            self.assertEqual(sync.digest(path),expected)
        self.temp.cleanup()

    def changed(self,kind):
        path=self.folder/(kind+".json")
        path.unlink()
        sync.write_json(path,self.logs[kind])
        self.job["source_logs"][kind]["sha256"]=sync.digest(path)

    def test_full_return_and_no_input_mutation(self):
        before=copy.deepcopy(self.job)
        result=sync.convert(self.job,self.folder)
        from iq4af.return_window import review_series
        review=review_series(result["mapped_window"],self.folder)
        self.assertTrue(review["series_eligible"])
        self.assertEqual(review["eligible_prefix"],4)
        self.assertTrue(all(c["proven"] for c in result["comparisons"]))
        self.assertEqual(before,self.job)
        self.assertFalse(result["physical_hardware_tested"])

    def test_clock_mapping_missing(self):
        self.job["mappings"].pop()
        with self.assertRaisesRegex(ValueError,"missing clock mapping"):
            sync.convert(self.job,self.folder)

    def test_mapping_direction_not_guessed(self):
        rate=self.logs["clock"]["rate_bounds"][0]
        rate["source_clock_id"],rate["target_clock_id"]=rate["target_clock_id"],rate["source_clock_id"]
        self.changed("clock")
        with self.assertRaisesRegex(ValueError,"direction mismatch"):
            sync.convert(self.job,self.folder)

    def test_missing_source_or_sync_capture(self):
        self.job["observations"][0]["record_id"]="absent"
        with self.assertRaisesRegex(ValueError,"missing source observation"):
            sync.convert(self.job,self.folder)
        self.job["observations"][0]["record_id"]="record-start"
        self.logs["clock"]["records"].pop(0)
        self.changed("clock")
        with self.assertRaisesRegex(ValueError,"missing paired sync capture"):
            sync.convert(self.job,self.folder)

    def test_hash_mismatch_and_wrong_log_role(self):
        self.job["source_logs"]["motion"]["sha256"]="0"*64
        with self.assertRaisesRegex(ValueError,"SHA256 mismatch"):
            sync.convert(self.job,self.folder)
        self.changed("motion")
        self.logs["motion"]["log_kind"]="liveview"
        self.changed("motion")
        with self.assertRaisesRegex(ValueError,"schema/kind mismatch"):
            sync.convert(self.job,self.folder)

    def test_session_evidence_and_duplicate_source_records(self):
        self.logs["motion"]["session_id"]="another-session"
        self.changed("motion")
        with self.assertRaisesRegex(ValueError,"session/evidence mismatch"):
            sync.convert(self.job,self.folder)
        self.logs["motion"]["session_id"]=self.job["session_id"]
        self.logs["motion"]["records"].append(copy.deepcopy(self.logs["motion"]["records"][0]))
        self.changed("motion")
        with self.assertRaisesRegex(ValueError,"duplicate source record"):
            sync.convert(self.job,self.folder)

    def test_notifications_and_ack_cannot_become_optical_or_settled(self):
        record=next(r for r in self.logs["liveview"]["records"] if r["record_id"]=="exposure-start-51")
        record["kind"]="frame_submitted"
        self.changed("liveview")
        with self.assertRaisesRegex(ValueError,"semantic mismatch"):
            sync.convert(self.job,self.folder)
        record["kind"]="optical_exposure_start"
        self.changed("liveview")
        record=next(r for r in self.logs["motion"]["records"] if r["record_id"]=="settle-1")
        record["kind"]="af_start"
        for key in ("step_id","position_kind","position","floor_frame","settle_kind"):
            record.pop(key)
        self.changed("motion")
        with self.assertRaisesRegex(ValueError,"semantic mismatch"):
            sync.convert(self.job,self.folder)

    def test_wrong_frame_or_step_source_cannot_be_substituted(self):
        original=copy.deepcopy(self.job)
        self.job["window_template"]["frames"][1]["exposure_start_ns"]={"event_id":"exposure-start-52"}
        with self.assertRaisesRegex(ValueError,"source frame binding mismatch"):
            sync.convert(self.job,self.folder)
        self.job=copy.deepcopy(original)
        self.job["window_template"]["steps"][0]["settled_ns"]={"event_id":"settle-2"}
        with self.assertRaisesRegex(ValueError,"settlement binding mismatch"):
            sync.convert(self.job,self.folder)

    def test_position_and_floor_are_bound_to_observed_source(self):
        for field,value in (("position",36),("floor_frame",49),("settle_kind","ack_only"),("position_kind","relative_command")):
            with self.subTest(field=field):
                job=copy.deepcopy(self.job)
                job["window_template"]["steps"][0][field]=value
                with self.assertRaisesRegex(ValueError,"settlement binding mismatch"):
                    sync.convert(job,self.folder)

    def test_missing_rate_basis_and_duplicate_event_alias(self):
        self.logs["clock"]["rate_bounds"][0]["basis"]=""
        self.changed("clock")
        with self.assertRaises(ValueError):
            sync.convert(self.job,self.folder)
        self.logs["clock"]["rate_bounds"][0]["basis"]="known simulation bound"
        self.changed("clock")
        alias=dict(self.job["observations"][0],event_id="another-event")
        self.job["observations"].append(alias)
        with self.assertRaisesRegex(ValueError,"reused"):
            sync.convert(self.job,self.folder)

    def test_output_no_overwrite_and_invalid_json(self):
        output=self.root/"converted"
        result=sync.run(self.folder/"job.json",output)
        original=(output/"report.json").read_bytes()
        with self.assertRaisesRegex(ValueError,"already exists"):
            sync.run(self.folder/"job.json",output)
        self.assertEqual((output/"report.json").read_bytes(),original)
        with self.assertRaises(ValueError):
            sync.parse_json(b'{"a":1,"a":2}')
        with self.assertRaises(ValueError):
            sync.parse_json(b'{"a":NaN}')

    def test_no_uncertainty_or_semantic_fields_are_upgraded(self):
        self.job["window_template"]["frames"][1]["timing_kind"]="arrival_only"
        result=sync.convert(self.job,self.folder)
        from iq4af.return_window import review_series
        report=review_series(result["mapped_window"],self.folder)
        self.assertFalse(report["series_eligible"])
        self.assertEqual(result["mapped_window"]["frames"][1]["timing_kind"],"arrival_only")


if __name__=="__main__":
    unittest.main()
