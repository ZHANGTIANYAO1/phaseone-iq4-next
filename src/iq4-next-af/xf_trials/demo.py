#!/usr/bin/env python3
"""Repeatable trial ledgers; image outcomes are explicit simulation oracles."""
import argparse
from fractions import Fraction
import hashlib
from pathlib import Path
import sys
sys.dont_write_bytecode=True
import analyze
sync=analyze.sync


def write(path,value):
    sync.write_json(path,value)
    return dict(path=path.name,sha256=sync.digest(path))


def fixture(root,name,direction,night=False):
    root=Path(root)
    root.mkdir(parents=True,exist_ok=False)
    common="sim-common"
    source="sim-XF-clock"
    sensor="sim-IQ-clock"
    session="sim-"+name
    logs={kind:dict(schema="iq4af.clock-log.v1",log_kind=kind,session_id=session,evidence_class="simulation",records=[])
          for kind in sync.LOG_KINDS}
    clock_rates={source:(Fraction(1),-2000000000),sensor:(Fraction(100002,100000),400000000)}
    def local(clock,ns,error=1000):
        rate,offset=clock_rates.get(clock,(Fraction(1),0))
        value=(Fraction(ns)-offset)/rate
        return [value.numerator//value.denominator-error,-((-value.numerator)//value.denominator)+error]
    observations=[]
    def event(identity,kind,clock,ns,error=1000,frame=None):
        group="liveview" if kind=="optical_exposure_start" else "motion"
        record=dict(record_id=identity,clock_id=clock,kind=kind,interval_ns=local(clock,ns,error))
        if frame is not None:
            record["frame_id"]=frame
        logs[group]["records"].append(record)
        observations.append(dict(event_id=identity,log_kind=group,record_id=identity))
        return dict(log_kind=group,record_id=identity)
    pairs=[]
    for i,ns in enumerate((1000000000,7000000000,14000000000)):
        pair="sync-%d"%i
        pairs.append(pair)
        for clock in (common,source,sensor):
            logs["clock"]["records"].append(dict(record_id=pair+"-"+clock,pair_id=pair,kind="paired_sync",clock_id=clock,interval_ns=local(clock,ns,100)))
    logs["clock"]["rate_bounds"]=[]
    for clock in (source,sensor):
        ranges=[r["interval_ns"] for r in logs["clock"]["records"] if r["clock_id"]==clock]
        logs["clock"]["rate_bounds"].append(dict(rate_id="bound-"+clock,source_clock_id=clock,target_clock_id=common,max_drift_ppb=75000,
            valid_source_ns=[min(v[0] for v in ranges),max(v[1] for v in ranges)],basis="Known simulation rate with explicit 75 ppm bound."))
    states=("confirmed","confirmed","unconfirmed","timeout","missing","confirmed") if night else ("confirmed","confirmed","confirmed","unconfirmed","timeout","missing")
    trials,reviews=[],[]
    for i,outcome in enumerate(states):
        identity="trial-%02d"%i
        base=2000000000+i*2000000000
        frame_id=100+i if outcome not in ("timeout","missing") else None
        half=event(identity+"-half","half_press",source,base) if outcome!="missing" else None
        confirmations=[]
        if outcome=="confirmed":
            delays=(650,900,600) if night else (80,90,65)
            delay=delays[0 if i==0 else 1 if i==1 else 2]
            if not night and i==2:
                confirmations.append(event(identity+"-confirm-first","focus_confirm",source,base+45000000))
            confirmations.append(event(identity+"-confirm","focus_confirm",source,base+delay*1000000))
        release_ns=base+(1100000000 if night else 130000000)
        exposure_ns=release_ns+(5000000 if night and i==5 else 20000000)
        release=event(identity+"-release","release",source,release_ns,20000000 if night and i==5 else 1000) if frame_id is not None else None
        exposure=event(identity+"-exposure","optical_exposure_start",sensor,exposure_ns,20000000 if night and i==5 else 1000,frame_id) if frame_id is not None else None
        review_id="review-"+identity if frame_id is not None else None
        trials.append(dict(trial_id=identity,test_group="night-search" if night else "day-static",hap_generation="sim-HAP-v2",lens_id="sim-80mm-LS",
            light_id="night-fixture" if night else "day-fixture",lux_milli=100 if night else 100000,direction=direction,
            af_outcome=outcome,af_log_complete=not(i==0 and direction=="far_to_near"),half_press=half,
            focus_confirmations=confirmations,capture_confirmation=confirmations[-1] if confirmations else None,
            release=release,exposure_start=exposure,capture_frame_id=frame_id,image_review_id=review_id))
        if review_id:
            def image_file(tag,frame):
                path=root/(identity+"-"+tag+".token")
                with path.open("xb") as stream:
                    stream.write(hashlib.sha256((name+identity+tag).encode()).digest())
                return dict(frame_id=frame,path=path.name,sha256=sync.digest(path))
            reviews.append(dict(review_id=review_id,trial_id=identity,frame_id=frame_id,result="miss" if i==1 else "hit",
                independent=True,method="simulation_oracle_only_no_image_algorithm_executed",
                capture=image_file("capture",frame_id),references=[image_file("reference-%d"%k,9000+i*3+k) for k in range(3)]))
    source_refs={kind:write(root/(kind+".json"),doc) for kind,doc in logs.items()}
    job=dict(schema="iq4af.clock-sync.v1",session_id=session,evidence_class="simulation",common_clock_id=common,source_logs=source_refs,
             mappings=[dict(source_clock_id=clock,rate_id="bound-"+clock,pair_ids=pairs) for clock in (source,sensor)],observations=observations,comparisons=[])
    timing=write(root/"sync-job.json",job)
    ledger=write(root/"trials.json",dict(schema="iq4af.xf-trial-log.v1",session_id=session,evidence_class="simulation",trials=trials))
    image=write(root/"images.json",dict(schema="iq4af.image-review-log.v1",session_id=session,evidence_class="simulation",reviews=reviews))
    return dict(sync_job=dict(timing,path=name+"/"+timing["path"]),trial_log=dict(ledger,path=name+"/"+ledger["path"]),image_log=dict(image,path=name+"/"+image["path"]))


def generate(output):
    output=Path(output).resolve()
    output.mkdir(parents=True,exist_ok=False)
    sessions=[fixture(output/name,name,direction,night) for name,direction,night in
              (("day-near","near_to_far",False),("day-far","far_to_near",False),("night-search","near_to_far",True))]
    path=output/"manifest.json"
    write(path,dict(schema="iq4af.xf-trials.v1",sessions=sessions))
    report=analyze.run(path,output/"analysis")
    assert report["n_trials"]==18 and len(report["groups"])==3
    assert all(t["sync_error"] is None and not t["validation_errors"] for t in report["trials"])
    assert sum(g["n_uncertain_time"] for g in report["groups"])==1
    assert sum(g["af_confirmed_image_miss"] for g in report["groups"])==3
    write(output/"verification.json",dict(schema="iq4af.xf-trials-demo.v1",physical_hardware_tested=False,n_trials=18,n_groups=3,
        n_uncertain_time=1,af_confirmed_image_miss=3,report_sha256=sync.digest(output/"analysis/report.json"),
        source_sha256={str(p):sync.digest(p) for p in (Path(__file__),Path(analyze.__file__),Path(sync.__file__))},
        image_scope="Independent simulation result tokens exercise binding/statistics only; no image-quality algorithm or physical capture is claimed."))
    return report


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output",required=True)
    args=parser.parse_args()
    result=generate(args.output)
    print(dict(n_trials=result["n_trials"],groups=len(result["groups"])))
