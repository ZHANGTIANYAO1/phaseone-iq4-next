#!/usr/bin/env python3
"""Offline exposure/IMU evidence gate and bounded single-axis rate integral.

This is neither an image stabilizer nor a PSF estimator. Clock intervals use
the existing exact paired-clock mapper. No interval midpoint is substituted.
"""
import argparse
from collections import Counter, defaultdict
from fractions import Fraction
import hashlib
import importlib.util
import json
from pathlib import Path
import sys

sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
MAX = (1 << 63)-1
NANO = 1000000000


def load(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    module = importlib.util.module_from_spec(spec)
    sys.modules[name] = module
    spec.loader.exec_module(module)
    return module


sync = load('iq4af_optical_clock_sync', HERE.parent/'xf_timing/sync.py')
motion_path = HERE/'rotation.py'
motion = load('iq4af_optical_existing_geometry', motion_path)
require, fields, label, interval = sync.require, sync.fields, sync.label, sync.interval


def sha(path):
    h = hashlib.sha256()
    with Path(path).open('rb') as source:
        for chunk in iter(lambda: source.read(1024*1024), b''):
            h.update(chunk)
    return h.hexdigest()


def integer(value, positive=False, signed=False):
    return type(value) is int and (-MAX if signed else (1 if positive else 0)) <= value <= MAX


def vector(value, nonnegative=False):
    require(type(value) is list and len(value) == 3 and
            all(integer(v, signed=not nonnegative) for v in value), 'invalid_integer_rate_vector')
    return value


def outward(lo, hi):
    require(lo <= hi, 'empty_numerical_interval')
    lower = lo.numerator//lo.denominator
    upper = -((-hi.numerator)//hi.denominator)
    require(-MAX <= lower <= upper <= MAX, 'integral_or_projection_overflow')
    return [lower, upper]


def multiply(a, b):
    values = [x*y for x in a for y in b]
    return min(values), max(values)


def ref(directory, reference, pins):
    fields(reference, {'path', 'sha256'})
    require(label(reference['path']) and type(reference['sha256']) is str and
            len(reference['sha256']) == 64 and
            all(c in '0123456789abcdef' for c in reference['sha256']), 'invalid_source_reference')
    path = (directory/reference['path']).resolve()
    require(path.is_file() and sha(path) == reference['sha256'], 'source_hash_mismatch_or_missing')
    pins[str(path)] = reference['sha256']
    return path


def same_context(document, job):
    require(document['session_id'] == job['session_id'] and
            document['evidence_class'] == job['evidence_class'], 'source_session_or_evidence_mismatch')


def _analyze(path):
    path = Path(path).resolve()
    pins = {str(path): sha(path), str(Path(__file__).resolve()): sha(__file__),
            str(Path(sync.__file__).resolve()): sha(sync.__file__), str(motion_path): sha(motion_path)}
    job = sync.read_json(path)
    fields(job, {'schema','session_id','evidence_class','common_clock_id','lens_id','sensor_mode_id',
                 'imu','exposure','calibration','clocks','limits'})
    require(job['schema'] == 'iq4af.optical-sync.v1', 'wrong_job_schema')
    require(all(label(job[k]) for k in ('session_id','common_clock_id','lens_id','sensor_mode_id')),
            'missing_condition_identity')
    require(job['evidence_class'] in ('simulation','host','back'), 'invalid_evidence_class')
    docs = {key:sync.read_json(ref(path.parent,job[key],pins))
            for key in ('imu','exposure','calibration','clocks')}
    require(len({str((path.parent/job[key]['path']).resolve()) for key in docs}) == 4,
            'distinct_source_documents_required')
    for document in docs.values():
        same_context(document, job)
    imu, exposure, calibration, clocks = (docs[k] for k in ('imu','exposure','calibration','clocks'))
    fields(imu, {'schema','session_id','evidence_class','clock_id','time_semantics',
                 'counter_semantics','samples'})
    require(imu['schema'] == 'iq4af.imu-acquisition.v1', 'wrong_imu_schema')
    require(imu['time_semantics'] == 'sample_acquisition', 'per_sample_acquisition_time_required')
    require(imu['counter_semantics'] == 'sensor_sample_counter', 'sensor_counter_coverage_required')
    fields(exposure, {'schema','session_id','evidence_class','clock_id','frame_id','sensor_mode_id',
                      'start','end','capture'})
    require(exposure['schema'] == 'iq4af.optical-edges.v1', 'wrong_exposure_schema')
    require(label(exposure['frame_id']) and exposure['sensor_mode_id'] == job['sensor_mode_id'],
            'capture_frame_or_sensor_mode_mismatch')
    capture = ref(path.parent, exposure['capture'], pins)
    require(capture not in [(path.parent/job[k]['path']).resolve() for k in docs] and capture != path,
            'capture_must_be_distinct_from_logs')
    fields(clocks, {'schema','session_id','evidence_class','mappings'})
    require(clocks['schema'] == 'iq4af.optical-clocks.v1' and type(clocks['mappings']) is list,
            'wrong_clock_schema')
    maps = {}
    for item in clocks['mappings']:
        fields(item, {'source_clock_id','target_clock_id','anchors','max_drift_ppb',
                      'valid_source_ns','rate_id','rate_basis'})
        source = item['source_clock_id']
        require(source not in maps and source != job['common_clock_id'] and
                item['target_clock_id'] == job['common_clock_id'], 'clock_mapping_conflict')
        maps[source] = sync.ClockMap(source,item['target_clock_id'],item['anchors'],item['max_drift_ppb'],
                                     item['valid_source_ns'],item['rate_id'],item['rate_basis'])

    def mapped(clock, value):
        require(label(clock), 'invalid_clock_identity')
        interval(value)
        if clock == job['common_clock_id']:
            return value[:]
        require(clock in maps, 'independent_clock_mapping_missing')
        return maps[clock].map_interval(value)

    limits = job['limits']
    fields(limits, {'max_gap_ns','quadrature_step_ns','max_time_interval_width_ns',
                    'max_angle_interval_width_nrad','axis','expected_direction'})
    require(all(integer(limits[k],positive=True) for k in
                ('max_gap_ns','quadrature_step_ns','max_angle_interval_width_nrad')) and
            integer(limits['max_time_interval_width_ns']), 'invalid_analysis_limits')
    require(limits['axis'] in ('pitch','yaw') and limits['expected_direction'] in ('positive','negative'),
            'explicit_camera_axis_and_rotation_direction_required')
    fields(calibration, {'schema','session_id','evidence_class','calibration_id','basis','lens_id',
                         'sensor_mode_id','camera_from_imu','bias_nrad_s','rate_error_nrad_s',
                         'acceleration_bound_nrad_s2','focal_length_um','pixel_pitch_nm'})
    require(calibration['schema'] == 'iq4af.rotation-calibration.v1' and
            label(calibration['calibration_id']) and label(calibration['basis']), 'calibration_basis_missing')
    require(calibration['lens_id'] == job['lens_id'] and
            calibration['sensor_mode_id'] == job['sensor_mode_id'], 'calibration_condition_mismatch')
    rotation = calibration['camera_from_imu']
    require(type(rotation) is list and all(type(row) is list for row in rotation) and
            all(type(v) in (int,float) for row in rotation for v in row), 'invalid_alignment_values')
    motion.validate_rotation(rotation)  # Reuse existing right-handed/orthonormal calibration gate.
    # Rational values preserve the supplied finite decimal matrix coefficients.
    row = [Fraction(str(v)) for v in rotation[0 if limits['axis'] == 'pitch' else 1]]
    bias = vector(calibration['bias_nrad_s'])
    error = vector(calibration['rate_error_nrad_s'],True)
    acceleration = vector(calibration['acceleration_bound_nrad_s2'],True)
    epsilon = sum(abs(a)*b for a,b in zip(row,error))
    slope = sum(abs(a)*b for a,b in zip(row,acceleration))
    optics = []
    for name in ('focal_length_um','pixel_pitch_nm'):
        value = calibration[name]
        require(type(value) is list and len(value) == 2 and
                all(integer(v,positive=True) for v in value) and value[0] <= value[1],
                'positive_calibrated_focal_and_pixel_pitch_bounds_required')
        optics.append(value)
    focal, pitch = optics
    focal_pixels = [Fraction(focal[0]*1000,pitch[1]),Fraction(focal[1]*1000,pitch[0])]
    require(type(imu['samples']) is list and 2 <= len(imu['samples']) <= 512, 'bounded_sample_count_required')
    samples, ids, previous = [], set(), None
    for record in imu['samples']:
        fields(record, {'record_id','sample_index','interval_ns','rate_nrad_s'})
        require(label(record['record_id']) and record['record_id'] not in ids, 'duplicate_or_invalid_sample_record')
        ids.add(record['record_id'])
        require(integer(record['sample_index']), 'invalid_sample_counter')
        time = mapped(imu['clock_id'],record['interval_ns'])
        require(time[1]-time[0] <= limits['max_time_interval_width_ns'], 'sample_time_uncertainty_exceeds_limit')
        if previous is not None:
            require(record['sample_index'] == previous['sample_index']+1, 'missing_sensor_samples')
            require(samples[-1]['time_ns'][1] < time[0], 'sample_order_not_proven')
            require(time[1]-samples[-1]['time_ns'][0] <= limits['max_gap_ns'], 'sample_gap_exceeds_limit')
        rate = vector(record['rate_nrad_s'])
        value = sum(a*(v-b) for a,v,b in zip(row,rate,bias))
        samples.append(dict(record_id=record['record_id'],sample_index=record['sample_index'],
                            source_interval_ns=record['interval_ns'],time_ns=time,rate=value))
        previous = record
    edge_times = []
    edge_records = []
    for name, kind in (('start','optical_exposure_start'),('end','optical_exposure_end')):
        record = exposure[name]
        fields(record, {'record_id','kind','interval_ns'})
        require(label(record['record_id']) and record['record_id'] not in ids, 'duplicate_or_invalid_edge_record')
        ids.add(record['record_id'])
        require(record['kind'] == kind, 'optical_edge_required_notification_is_not_exposure')
        value = mapped(exposure['clock_id'],record['interval_ns'])
        require(value[1]-value[0] <= limits['max_time_interval_width_ns'], 'exposure_time_uncertainty_exceeds_limit')
        edge_times.append(value)
        edge_records.append(dict(record_id=record['record_id'],kind=kind,
                                 source_interval_ns=record['interval_ns'],time_ns=value))
    start, end = edge_times
    require(start[1] < end[0], 'nonempty_exposure_order_not_proven')
    require(samples[0]['time_ns'][1] <= start[0] and samples[-1]['time_ns'][0] >= end[1],
            'all_possible_exposure_times_require_sample_coverage')
    for i,a in enumerate(samples):
        for b in samples[i+1:]:
            maximum_dt = b['time_ns'][1]-a['time_ns'][0]
            require(abs(b['rate']-a['rate']) <= 2*epsilon+slope*maximum_dt/NANO,
                    'rates_contradict_error_and_acceleration_bounds')
    step = limits['quadrature_step_ns']
    require((end[1]-start[0]+step-1)//step <= 4092, 'quadrature_cell_limit_exceeded')
    edges = sorted({start[0],start[1],end[0],end[1]} |
                   set(range(start[0],end[1],step)))
    lower, upper = Fraction(0), Fraction(0)
    cells = []
    for a,b in zip(edges,edges[1:]):
        bounds = []
        for sample in samples:
            lo,hi = sample['time_ns']
            # Actual acquisition time is somewhere in [lo,hi]. Farthest
            # endpoint distance is safe for every t in the quadrature cell.
            radius = max(abs(a-lo),abs(a-hi),abs(b-lo),abs(b-hi))
            tolerance = epsilon+slope*radius/NANO
            bounds.append((sample['rate']-tolerance,sample['rate']+tolerance))
        low, high = max(v[0] for v in bounds),min(v[1] for v in bounds)
        require(low <= high, 'inconsistent_rate_envelopes')
        core = a >= start[1] and b <= end[0]
        # Optional edge bands may contribute only a partial interval. This
        # enclosure remains valid for negative/reversing angular rates.
        if not core:
            low,high = min(Fraction(0),low),max(Fraction(0),high)
        dt = Fraction(b-a,NANO)
        lower += low*dt
        upper += high*dt
        cells.append(dict(interval_ns=[a,b],guaranteed_exposed=core))
    angle = outward(lower,upper)
    projected = outward(*multiply((lower,upper),focal_pixels))
    reasons = []
    if angle[1]-angle[0] > limits['max_angle_interval_width_nrad']:
        reasons.append('integrated_angle_uncertainty_exceeds_limit')
    direction_proven = lower > 0 if limits['expected_direction'] == 'positive' else upper < 0
    if not direction_proven:
        reasons.append('rotation_direction_not_proven')
    require(all(sha(p) == h for p,h in pins.items()), 'source_changed_during_analysis')
    return dict(schema='iq4af.optical-sync-result.v1',eligible=not reasons,
                status='conditional_interval_only' if not reasons else 'unavailable',reasons=reasons,
                session_id=job['session_id'],evidence_class=job['evidence_class'],
                frame_id=exposure['frame_id'],lens_id=job['lens_id'],sensor_mode_id=job['sensor_mode_id'],
                camera_rotation_axis=limits['axis'],expected_rotation_direction=limits['expected_direction'],
                common_clock_id=job['common_clock_id'],source_pins=pins,
                clock_mappings=[v.describe() for v in maps.values()],limits=limits,
                calibration_id=calibration['calibration_id'],calibration_basis=calibration['basis'],
                calibration_is_caller_declared_not_verified_by_tool=True,
                capture=dict(path=str(capture),sha256=sha(capture)),edges=edge_records,
                sample_bindings=[dict(record_id=s['record_id'],sample_index=s['sample_index'],
                                      source_interval_ns=s['source_interval_ns'],time_ns=s['time_ns']) for s in samples],
                integral_angle_nrad=angle,small_angle_component_displacement_nanopx=projected,
                focal_pixels_rational=[[f.numerator,f.denominator] for f in focal_pixels],
                quadrature_cells=cells,no_midpoint_timestamp_used=True,
                this_execution_hardware_or_network_access=False,
                optical_psf_or_stabilization_proven=False,
                limits_text=['Integral of one camera-axis angular-rate component, not a full SO(3) pose or blur path.',
                             'Lipschitz acceleration and measurement/calibration bounds are caller declarations.',
                             'f/p times angle is a small-angle single-axis diagnostic; no image or RAW is modified.',
                             'Optical edge span does not describe leaf-shutter transmission, rolling rows, depth, or subject motion.',
                             'Simulation and host evidence are not back measurements; back labels do not establish calibration.'])


def analyze(path):
    """Invalid data returns an explicit refusal; no partial angle is fabricated."""
    try:
        return _analyze(path)
    except (ValueError,KeyError,TypeError,OverflowError,OSError) as error:
        # These hashes describe the rejected bytes, not trusted provenance.
        # Keep a failed run reviewable even when semantic validation stops early.
        path=Path(path).resolve()
        snapshots=[]
        try:
            job=sync.read_json(path)
            for key in ('imu','exposure','calibration','clocks'):
                item=job.get(key)
                if type(item) is dict and type(item.get('path')) is str:
                    source=(path.parent/item['path']).resolve()
                    actual=sha(source) if source.is_file() else None
                    snapshots.append(dict(role=key,path=str(source),actual_sha256=actual,
                                          expected_sha256=item.get('sha256'),
                                          hash_matches=actual is not None and actual==item.get('sha256')))
        except (ValueError,KeyError,TypeError,OSError):
            pass
        return dict(schema='iq4af.optical-sync-result.v1',eligible=False,status='unavailable',
                    reasons=[str(error)],input_path=str(path),input_sha256=sha(path) if path.is_file() else None,
                    rejected_source_snapshots=snapshots,snapshots_are_not_validated_provenance=True,
                    integral_angle_nrad=None,small_angle_component_displacement_nanopx=None,
                    this_execution_hardware_or_network_access=False,optical_psf_or_stabilization_proven=False)


def write_result(out, result):
    (out/'report.json').write_text(json.dumps(result,ensure_ascii=False,indent=2)+'\n')
    text = ['# 光学曝光与 IMU 对时离线复核','',
            '可用于条件模型积分：'+str(result['eligible']),
            '角度区间（nrad）：'+str(result['integral_angle_nrad']),
            '小角度分量位移区间（nanopx）：'+str(result['small_angle_component_displacement_nanopx']),
            '', '拒绝原因：'+('；'.join(result['reasons']) or '无；仍限调用者声明的条件模型。'),
            '', '未使用时间中点，不执行硬件或网络操作，不推断真实防抖成效。',
            '边界跨度和角速度分量积分不能给出 LS 透光曲线、完整旋转轨迹或光学 PSF。']
    (out/'report.md').write_text('\n'.join(text)+'\n')


def main(argv=None):
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--input',type=Path,required=True)
    parser.add_argument('--output',type=Path,required=True)
    args=parser.parse_args(argv);out=args.output.resolve();out.mkdir(parents=True,exist_ok=False)
    result=analyze(args.input)
    write_result(out,result)
    print(json.dumps(dict(eligible=result['eligible'],reasons=result['reasons'],output=str(out)),ensure_ascii=False))
    return 0


if __name__ == '__main__':
    sys.exit(main())
