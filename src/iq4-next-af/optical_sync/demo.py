#!/usr/bin/env python3
"""Fixed offline optical timing fixtures. New output directory only."""
import argparse
from fractions import Fraction
import json
import math
from pathlib import Path
import random
import sys

sys.dont_write_bytecode = True
import audit


def save(path, value):
    path.write_text(json.dumps(value,ensure_ascii=False,indent=2)+'\n')


def reference(path):
    return dict(path=path.name,sha256=audit.sha(path))


def fixture(directory, name='constant_exact'):
    """No fitted parameters, randomness, images, device APIs, or input mutation."""
    directory=Path(directory);directory.mkdir(parents=True,exist_ok=False)
    session='sim-optical-'+name
    context=dict(session_id=session,evidence_class='simulation')
    base_imu,base_optical,base_common=100000000,200000000,1000000000
    linear=name in ('linear_bounded','wide_angle','false_clock_declaration')
    negative=name == 'negative_rotation'
    rate0=-200000000 if negative else (100000000 if linear else 200000000)
    slope=5000000000 if linear else 0
    error=1000 if linear else 0
    anchor_error=100 if linear else 0
    drift=100 if linear else 0
    if name in ('wide_time','wide_angle'):
        anchor_error=150000
    step=500000
    capture=directory/'capture.bin'
    capture.write_bytes(('SIMULATION FRAME TOKEN, NOT IMAGE QUALITY EVIDENCE: '+session+'\n').encode())
    imu=dict(schema='iq4af.imu-acquisition.v1',clock_id='imu-clock',
             time_semantics='sample_acquisition',counter_semantics='sensor_sample_counter',
             samples=[],**context)
    for i,t in enumerate(range(0,40000001,step)):
        rate=rate0+slope*t//audit.NANO
        imu['samples'].append(dict(record_id='gyro-%03d'%i,sample_index=1000+i,
                                   interval_ns=[base_imu+t]*2,rate_nrad_s=[0,rate,0]))
    exposure=dict(schema='iq4af.optical-edges.v1',clock_id='optical-clock',frame_id='frame-token',
                  sensor_mode_id='synthetic-full-sensor',
                  start=dict(record_id='optical-open',kind='optical_exposure_start',
                             interval_ns=[base_optical+10000000]*2),
                  end=dict(record_id='optical-close',kind='optical_exposure_end',
                           interval_ns=[base_optical+30000000]*2),capture=reference(capture),**context)
    calibration=dict(schema='iq4af.rotation-calibration.v1',calibration_id='known-sim-calibration',
                     basis='analytic single-axis fixture, not measured XF/IQ4 calibration',
                     lens_id='sim-80mm-LS',sensor_mode_id='synthetic-full-sensor',
                     camera_from_imu=[[1,0,0],[0,1,0],[0,0,1]],bias_nrad_s=[0,0,0],
                     rate_error_nrad_s=[error]*3,acceleration_bound_nrad_s2=[0,slope,0],
                     focal_length_um=[80000,80000],pixel_pitch_nm=[3760,3760],**context)
    mappings=[]
    for clock,source_base in (('imu-clock',base_imu),('optical-clock',base_optical)):
        offset=1000000 if name=='false_clock_declaration' and clock=='optical-clock' else 0
        anchors=[dict(pair_id=clock+'-anchor-'+str(i),source_ns=[source_base+t]*2,
                      target_ns=[base_common+t+offset-anchor_error,base_common+t+offset+anchor_error])
                 for i,t in enumerate((0,20000000,40000000))]
        mappings.append(dict(source_clock_id=clock,target_clock_id='common-clock',anchors=anchors,
                             max_drift_ppb=drift,valid_source_ns=[source_base,source_base+40000000],
                             rate_id='sim-rate-'+clock,rate_basis='analytic synthetic clock rate bound'))
    clocks=dict(schema='iq4af.optical-clocks.v1',mappings=mappings,**context)
    limits=dict(max_gap_ns=1000000,quadrature_step_ns=50000,max_time_interval_width_ns=10000,
                max_angle_interval_width_nrad=1000000,axis='yaw',
                expected_direction='negative' if negative else 'positive')
    expected=True
    if name=='batch_time':
        imu['time_semantics']='FIFO_drain_batch';expected=False
    elif name=='notification_edge':
        exposure['start']['kind']='frame_submitted';expected=False
    elif name=='lost_sample':
        del imu['samples'][40];expected=False
    elif name=='unproven_counter':
        imu['counter_semantics']='receiver_record_id';expected=False
    elif name=='focal_missing':
        calibration['focal_length_um']=[0,0];expected=False
    elif name=='mirrored_axes':
        calibration['camera_from_imu'][0][0]=-1;expected=False
    elif name=='wrong_lens':
        calibration['lens_id']='another-lens';expected=False
    elif name=='uncovered_exposure':
        exposure['end']['interval_ns']=[base_optical+41000000]*2;expected=False
    elif name=='clock_map_missing':
        clocks['mappings'].pop();expected=False
    elif name=='inconsistent_anchors':
        mappings[1]['anchors'][1]['target_ns']=[base_common+21000000]*2;expected=False
    elif name=='sample_order_uncertain':
        imu['samples'][40]['interval_ns']=imu['samples'][39]['interval_ns'][:];expected=False
    elif name=='wide_time':
        expected=False
    elif name=='wide_angle':
        limits['max_time_interval_width_ns']=400000
        limits['max_angle_interval_width_nrad']=10000;expected=False
    elif name=='acceleration_contradiction':
        imu['samples'][40]['rate_nrad_s'][1]+=100000000;expected=False
    elif name=='overflow':
        for item in mappings:
            for anchor in item['anchors']:
                anchor['target_ns']=[audit.MAX+1]*2
        expected=False
    elif name=='reversing_motion':
        for sample in imu['samples']:
            t=sample['interval_ns'][0]-base_imu
            sample['rate_nrad_s'][1]=-100000000+5000000000*t//audit.NANO
        calibration['acceleration_bound_nrad_s2']=[0,5000000000,0]
        expected=False
    documents=dict(imu=imu,exposure=exposure,calibration=calibration,clocks=clocks)
    for key,document in documents.items():save(directory/(key+'.json'),document)
    job=dict(schema='iq4af.optical-sync.v1',common_clock_id='common-clock',lens_id='sim-80mm-LS',
             sensor_mode_id='synthetic-full-sensor',limits=limits,**context)
    for key in documents:job[key]=reference(directory/(key+'.json'))
    save(directory/'job.json',job)
    start,end=Fraction(1,100),Fraction(3,100)
    truth=Fraction(rate0)*(end-start)+Fraction(slope,2)*(end*end-start*start)
    if name=='reversing_motion':truth=Fraction(0)
    truth_note='analytic component angle; generated per-sample acquisition times and optical edges are known'
    if name=='false_clock_declaration':
        truth_note=('Deliberately false optical sync anchors consistently shifted +1ms. Structural checks '
                    'cannot validate a false caller calibration; known truth must expose the exclusion.')
    metadata=dict(case=name,expected_eligible=expected,truth_angle_nrad=[truth.numerator,truth.denominator],
                  calibration_truth_valid=name!='false_clock_declaration',truth_note=truth_note)
    save(directory/'truth.json',metadata)
    return directory/'job.json',metadata


CASES=('constant_exact','linear_bounded','negative_rotation','wide_time','wide_angle','batch_time',
       'notification_edge','lost_sample','unproven_counter','focal_missing','mirrored_axes','wrong_lens',
       'uncovered_exposure','clock_map_missing','inconsistent_anchors','sample_order_uncertain',
       'acceleration_contradiction','overflow','reversing_motion','false_clock_declaration')

SINE_SEEDS=(2026121201,2026121207,2026121219,2026121231,2026121249,2026121261)


def sine_fixture(directory,seed):
    """Independent nonlinear analytic holdout, fixed before scoring its bounds."""
    path,_=fixture(directory,'linear_bounded')
    generator=random.Random(seed)
    job=audit.sync.read_json(path)
    def edit(key,callback):
        source=path.parent/job[key]['path'];value=audit.sync.read_json(source)
        callback(value);save(source,value);job[key]=reference(source)
    def samples(d):
        for record in d['samples']:
            source=record['interval_ns'][0];t=(source-100000000)/audit.NANO
            jitter=generator.randint(-2500,2500)
            record['interval_ns']=[source+jitter-3000,source+jitter+3000]
            record['rate_nrad_s']=[0,round(200000000+80000000*math.sin(2*math.pi*t/.04))+
                                  generator.randint(-50,50),0]
        d['samples'][0]['interval_ns']=[100000000,100003000]
        d['samples'][-1]['interval_ns']=[139997000,140000000]
    edit('imu',samples)
    edit('calibration',lambda d:d.update(rate_error_nrad_s=[51]*3,
         acceleration_bound_nrad_s2=[0,13000000000,0]))
    def edges(d):
        for name in ('start','end'):
            value=d[name]['interval_ns'][0];d[name]['interval_ns']=[value-3000,value+3000]
    edit('exposure',edges)
    save(path,job)
    truth=dict(case='nonlinear_sine_holdout',seed=seed,truth_angle_nrad=[4000000,1],
               analytic_rate='0.2 + 0.08*sin(2*pi*t/0.04) rad/s; t in seconds',
               optical_truth_seconds=['0.010','0.030'],
               calibration_truth_valid=True,expected_eligible=True,
               truth_note='Sine integral cancels on the symmetric window; noise and timestamp interval shifts independent.')
    save(path.parent/'truth.json',truth)
    return path,truth


def run(out):
    out=Path(out).resolve();out.mkdir(parents=True,exist_ok=False)
    rows=[]
    for name in CASES:
        path,metadata=fixture(out/name,name)
        result=audit.analyze(path)
        result_dir=out/name/'analysis';result_dir.mkdir()
        audit.write_result(result_dir,result)
        truth=Fraction(*metadata['truth_angle_nrad'])
        interval=result['integral_angle_nrad']
        contains=interval[0]<=truth<=interval[1] if interval is not None else None
        worst=max(abs(Fraction(interval[0])-truth),abs(Fraction(interval[1])-truth)) if interval else None
        row=dict(**metadata,eligible=result['eligible'],reasons=result['reasons'],
                 integral_angle_nrad=interval,truth_enclosed=contains,
                 maximum_endpoint_error_nrad=[worst.numerator,worst.denominator] if worst is not None else None)
        require=result['eligible']==metadata['expected_eligible']
        if not require:raise AssertionError(row)
        if result['eligible'] and metadata['calibration_truth_valid'] and not contains:raise AssertionError(row)
        if name=='false_clock_declaration' and contains:raise AssertionError('false declaration control must exclude truth')
        rows.append(row)
    nonlinear=[]
    for seed in SINE_SEEDS:
        path,truth=sine_fixture(out/('sine-'+str(seed)),seed)
        result=audit.analyze(path);result_dir=path.parent/'analysis';result_dir.mkdir()
        audit.write_result(result_dir,result)
        angle=result['integral_angle_nrad']
        contains=angle is not None and angle[0] <= 4000000 <= angle[1]
        if not result['eligible'] or not contains:raise AssertionError((seed,result))
        nonlinear.append(dict(seed=seed,eligible=result['eligible'],integral_angle_nrad=angle,
                              truth_enclosed=contains,interval_width_nrad=angle[1]-angle[0],
                              maximum_endpoint_error_nrad=max(abs(v-4000000) for v in angle)))
    report=dict(schema='iq4af.optical-sync-demo.v1',passed=True,simulation_cases=rows,
                case_count=len(rows),conditional_eligible=sum(r['eligible'] for r in rows),
                refusals=sum(not r['eligible'] for r in rows),
                honest_eligible_truth_enclosed=all(r['truth_enclosed'] for r in rows
                                                if r['eligible'] and r['calibration_truth_valid']),
                false_declaration_is_detectable_only_by_independent_truth=True,
                nonlinear_holdout=nonlinear,
                sources={str(p):audit.sha(p) for p in (Path(__file__).resolve(),Path(audit.__file__),
                                                      Path(audit.sync.__file__),audit.motion_path)},
                hardware_or_network_access=False,real_stabilization_claim=False)
    save(out/'verification.json',report)
    lines=['# P1 曝光同步离线实验','',
           '固定 20 例：%d 个条件模型接纳，%d 个拒绝。'%(report['conditional_eligible'],report['refusals']),
           '有效且真实声明的模拟条件，其解析转动真值全部落在积分区间。',
           '另外一个故意将光学对时锚点整体错移 1ms 的反例通过结构检查，但排除了真值；因此校准声明需要独立证据。',
           '', '|条件|条件接纳|积分区间 nrad|包含解析真值|', '|---|---|---|---|']
    for row in rows:lines.append('|%s|%s|%s|%s|'%(row['case'],row['eligible'],row['integral_angle_nrad'],row['truth_enclosed']))
    lines+=['','独立正弦角速度留出：6 个固定种子，包含独立帧时刻区间和角速度测量噪声；6/6 接纳且全部包住解析真值。',
            '区间宽度 nrad：'+str([row['interval_width_nrad'] for row in nonlinear]),
            '这是积分误差包络，未以区间中点当测量结果。']
    lines+=['','不执行设备/网络操作，不改原片。小角度分量积分不是完整姿态、PSF、去抖效果或实机验收。']
    (out/'report.md').write_text('\n'.join(lines)+'\n')
    return report


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output',type=Path,required=True)
    args=parser.parse_args();report=run(args.output)
    print(json.dumps(dict(passed=report['passed'],cases=report['case_count'],
                         conditional_eligible=report['conditional_eligible'],refusals=report['refusals'])))


if __name__=='__main__':main()
