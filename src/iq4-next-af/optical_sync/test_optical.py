#!/usr/bin/env python3
"""Failure gates and analytic rate truths; writes temp fixtures only in a temporary directory."""
from fractions import Fraction
from pathlib import Path
import tempfile
import unittest

import audit
import demo




class OpticalTests(unittest.TestCase):
    def setUp(self):
        self.temporary=tempfile.TemporaryDirectory()
        self.base=Path(self.temporary.name)

    def tearDown(self):
        self.temporary.cleanup()

    def make(self,name='constant_exact'):
        path,truth=demo.fixture(self.base/name,name)
        return path,truth

    def edit(self,path,key,callback):
        job=audit.sync.read_json(path)
        source=path.parent/job[key]['path']
        value=audit.sync.read_json(source)
        callback(value)
        demo.save(source,value)
        job[key]=demo.reference(source)
        demo.save(path,job)

    def refused(self,name,reason):
        path,_=self.make(name)
        result=audit.analyze(path)
        self.assertFalse(result['eligible'],result)
        self.assertIn(reason,';'.join(result['reasons']))
        return result

    def test_constant_and_negative_exact(self):
        for name,expected in [('constant_exact',[4000000]*2),('negative_rotation',[-4000000]*2)]:
            path,_=self.make(name)
            result=audit.analyze(path)
            self.assertTrue(result['eligible'],result)
            self.assertEqual(result['integral_angle_nrad'],expected)
            self.assertTrue(result['no_midpoint_timestamp_used'])
            self.assertEqual(len(result['sample_bindings']),81)
            self.assertFalse(result['optical_psf_or_stabilization_proven'])

    def test_linear_truth_enclosed_without_midpoint(self):
        path,truth=self.make('linear_bounded');result=audit.analyze(path)
        self.assertTrue(result['eligible'],result)
        angle=result['integral_angle_nrad'];true=Fraction(*truth['truth_angle_nrad'])
        self.assertLess(angle[0],true);self.assertGreater(angle[1],true)
        self.assertLess(angle[1]-angle[0],10000)

    def test_batch_and_receiver_identifiers_cannot_stand_in(self):
        self.refused('batch_time','per_sample_acquisition_time_required')
        self.refused('unproven_counter','sensor_counter_coverage_required')

    def test_notifications_are_not_optical_edges(self):
        self.refused('notification_edge','optical_edge_required_notification_is_not_exposure')

    def test_missing_time_and_reversed_exposure(self):
        path,_=self.make('missing-time')
        self.edit(path,'imu',lambda d:d['samples'][20].update(interval_ns=None))
        self.assertFalse(audit.analyze(path)['eligible'])
        path,_=self.make('reversed-exposure')
        self.edit(path,'exposure',lambda d:d['end'].update(interval_ns=d['start']['interval_ns'][:]))
        self.assertIn('nonempty_exposure_order_not_proven',audit.analyze(path)['reasons'])

    def test_missing_sample_and_unknown_order(self):
        self.refused('lost_sample','missing_sensor_samples')
        self.refused('sample_order_uncertain','sample_order_not_proven')

    def test_uncertain_time_and_integral_have_separate_gates(self):
        self.refused('wide_time','sample_time_uncertainty_exceeds_limit')
        result=self.refused('wide_angle','integrated_angle_uncertainty_exceeds_limit')
        self.assertIsNotNone(result['integral_angle_nrad'])

    def test_independent_clocks_and_anchors(self):
        self.refused('clock_map_missing','independent_clock_mapping_missing')
        self.refused('inconsistent_anchors','inconsistent_sync_anchors')

    def test_no_extrapolation_or_exposure_undercoverage(self):
        self.refused('uncovered_exposure','extrapolation_forbidden')
        path,_=self.make()
        self.edit(path,'imu',lambda d:d['samples'].__setitem__(slice(None),d['samples'][30:]))
        self.assertIn('all_possible_exposure_times_require_sample_coverage',audit.analyze(path)['reasons'])

    def test_calibration_conditions_and_handedness(self):
        self.refused('focal_missing','positive_calibrated_focal')
        self.refused('mirrored_axes','alignment must preserve handedness')
        self.refused('wrong_lens','calibration_condition_mismatch')

    def test_rate_bound_inconsistency_and_reversing_direction(self):
        self.refused('acceleration_contradiction','rates_contradict_error_and_acceleration_bounds')
        result=self.refused('reversing_motion','rotation_direction_not_proven')
        self.assertLess(result['integral_angle_nrad'][0],0)
        self.assertGreater(result['integral_angle_nrad'][1],0)

    def test_overflow_and_boolean_timestamp(self):
        self.refused('overflow','closed ordered int64-ns interval')
        path,_=self.make()
        self.edit(path,'imu',lambda d:d['samples'][0].update(interval_ns=[False,False]))
        self.assertFalse(audit.analyze(path)['eligible'])

    def test_projection_overflow(self):
        path,_=self.make()
        self.edit(path,'calibration',lambda d:d.update(focal_length_um=[audit.MAX]*2,pixel_pitch_nm=[1,1]))
        self.assertIn('integral_or_projection_overflow',audit.analyze(path)['reasons'])

    def test_source_hash_and_session_mismatch(self):
        path,_=self.make()
        imu=path.parent/'imu.json';imu.write_bytes(imu.read_bytes()+b' ')
        result=audit.analyze(path)
        self.assertIn('source_hash_mismatch_or_missing',result['reasons'])
        self.assertTrue(any(not r['hash_matches'] for r in result['rejected_source_snapshots']))
        self.edit(path,'imu',lambda d:d.update(session_id='another-capture'))
        self.assertIn('source_session_or_evidence_mismatch',audit.analyze(path)['reasons'])

    def test_duplicate_json_field(self):
        path,_=self.make();raw=path.read_text()
        path.write_text(raw.replace('"limits": {','"session_id":"duplicate", "limits": {'))
        self.assertIn('duplicate JSON field',audit.analyze(path)['reasons'])

    def test_signed_axis_transform_uses_calibration(self):
        path,_=self.make()
        self.edit(path,'calibration',lambda d:d.update(camera_from_imu=[[0,1,0],[-1,0,0],[0,0,1]]))
        def change(d):
            for record in d['samples']:record['rate_nrad_s']=[-200000000,0,0]
        self.edit(path,'imu',change)
        result=audit.analyze(path)
        self.assertTrue(result['eligible'],result)
        self.assertEqual(result['integral_angle_nrad'],[4000000]*2)

    def test_uncertain_exposure_edges_signed_enclosure(self):
        for name,expected in [('constant_exact',[3999800,4000200]),
                              ('negative_rotation',[-4000200,-3999800])]:
            path,_=self.make(name)
            def change(d):
                for key in ('start','end'):
                    value=d[key]['interval_ns'][0];d[key]['interval_ns']=[value-500,value+500]
            self.edit(path,'exposure',change)
            result=audit.analyze(path)
            self.assertTrue(result['eligible'],result)
            self.assertEqual(result['integral_angle_nrad'],expected)

    def test_integer_timestamps_above_float_exact_range(self):
        path,_=self.make();delta=1<<60
        def samples(d):
            for r in d['samples']:r['interval_ns']=[v+delta for v in r['interval_ns']]
        self.edit(path,'imu',samples)
        def clocks(d):
            item=d['mappings'][0]
            item['valid_source_ns']=[v+delta for v in item['valid_source_ns']]
            for anchor in item['anchors']:anchor['source_ns']=[v+delta for v in anchor['source_ns']]
        self.edit(path,'clocks',clocks)
        result=audit.analyze(path)
        self.assertTrue(result['eligible'],result)
        self.assertEqual(result['integral_angle_nrad'],[4000000]*2)

    def test_false_calibration_needs_independent_truth(self):
        path,metadata=self.make('false_clock_declaration');result=audit.analyze(path)
        self.assertTrue(result['eligible'])
        angle=result['integral_angle_nrad'];truth=Fraction(*metadata['truth_angle_nrad'])
        self.assertFalse(angle[0]<=truth<=angle[1])
        self.assertLess(angle[0]-truth,105000)
        self.assertGreater(angle[0]-truth,95000)

    def test_nonlinear_truth_with_independent_noise_and_time_intervals(self):
        # Fixed holdout seeds and a sine rate not used in the linear demo.
        # Lipschitz |d omega/dt| <= 13 rad/s^2, finite rounding error <= 51 nrad/s.
        for seed in demo.SINE_SEEDS:
            path,_=demo.sine_fixture(self.base/('sine-'+str(seed)),seed)
            result=audit.analyze(path)
            self.assertTrue(result['eligible'],(seed,result))
            angle=result['integral_angle_nrad']
            # Sine integrates to zero over the symmetric 10..30ms interval.
            self.assertLessEqual(angle[0],4000000);self.assertGreaterEqual(angle[1],4000000)


if __name__=='__main__':unittest.main()
