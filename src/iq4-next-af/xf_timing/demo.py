#!/usr/bin/env python3
"""Deterministic cross-clock simulation and failed-proof examples."""
import argparse
import copy
from fractions import Fraction
import json
from pathlib import Path
import sys
sys.dont_write_bytecode=True
import sync


def floor(value):
    return value.numerator//value.denominator


def ceil(value):
    return -((-value.numerator)//value.denominator)


def fixture(directory,direction="near_to_far",anchor_error=100):
    directory=Path(directory)
    directory.mkdir(parents=True,exist_ok=False)
    session="sim-sync-"+direction
    common="sim-common"
    domains={"sim-lens":(Fraction(1),-2000000000),"sim-sensor":(Fraction(100002,100000),400000000)}
    logs={kind:dict(schema="iq4af.clock-log.v1",log_kind=kind,session_id=session,evidence_class="simulation",records=[])
          for kind in sync.LOG_KINDS}
    observations=[]
    def local(clock,relative_ns,error=50000):
        target=1000000000+relative_ns
        rate,offset=domains.get(clock,(Fraction(1),0))
        source=(Fraction(target)-offset)/rate
        return [floor(source)-error,ceil(source)+error]
    def event(record_id,kind,clock,ms,log_kind,**metadata):
        logs[log_kind]["records"].append(dict(record_id=record_id,clock_id=clock,kind=kind,
                                             interval_ns=local(clock,int(ms*1000000)),**metadata))
        observations.append(dict(event_id=record_id,log_kind=log_kind,record_id=record_id))
        return {"event_id":record_id}
    logs["clock"]["rate_bounds"]=[]
    pairs=[]
    for i,ms in enumerate((-5,45,95)):
        pair="pulse-%d"%i
        pairs.append(pair)
        for clock in (common,*domains):
            logs["clock"]["records"].append(dict(record_id="%s-%s"%(pair,clock),clock_id=clock,
                kind="paired_sync",pair_id=pair,interval_ns=local(clock,ms*1000000,anchor_error)))
    for clock in domains:
        anchors=[r["interval_ns"] for r in logs["clock"]["records"] if r["clock_id"]==clock]
        logs["clock"]["rate_bounds"].append(dict(rate_id="rate-"+clock,source_clock_id=clock,target_clock_id=common,
            max_drift_ppb=75000,valid_source_ns=[min(a[0] for a in anchors)-1000000,max(a[1] for a in anchors)+1000000],
            basis="Simulation imposes known rates; declared bound 75 ppm applies throughout this segment."))
    start=event("record-start","recording_start","sim-lens",.5,"motion")
    end=event("record-end","recording_end","sim-lens",90,"motion")
    positions=(35,37,39) if direction=="near_to_far" else (39,37,35)
    steps=[]
    comparisons=[]
    for i,(move,settle,position) in enumerate(zip((10,30,50),(15,35,55),positions),1):
        steps.append(dict(session_id=session,clock_id=common,step_id="S%d"%i,position_kind="observed",position=position,
                          move_start_ns=event("move-%d"%i,"lens_move_start","sim-lens",move,"motion",step_id="S%d"%i),
                          settle_kind="observed_stable",settled_ns=event("settle-%d"%i,"lens_settled","sim-lens",settle,"motion",
                              step_id="S%d"%i,position_kind="observed",position=position,floor_frame=49+i,settle_kind="observed_stable"),floor_frame=49+i))
        comparisons.append(dict(before="settle-%d"%i,after="exposure-start-%d"%(50+i),strict=True))
    returning=dict(session_id=session,clock_id=common,step_id="CHECK",position_kind="observed",position=37,
                   move_start_ns=event("move-check","lens_move_start","sim-lens",70,"motion",step_id="CHECK"),
                   settle_kind="observed_stable",settled_ns=event("settle-check","lens_settled","sim-lens",75,"motion",
                        step_id="CHECK",position_kind="observed",position=37,floor_frame=53,settle_kind="observed_stable"),floor_frame=53)
    frames=[]
    for frame_id,times in zip(range(50,55),((1,4,5,6),(17,20,21,22),(37,40,41,42),(57,60,61,62),(77,80,81,82))):
        row=dict(session_id=session,clock_id=common,frame_id=frame_id,timing_kind="optical_interval")
        for field,kind,clock,ms in zip(("exposure_start_ns","exposure_end_ns","completed_ns","submitted_ns"),
                ("optical_exposure_start","optical_exposure_end","frame_completed","frame_submitted"),
                ("sim-sensor","sim-sensor",common,common),times):
            name={"exposure_start_ns":"exposure-start","exposure_end_ns":"exposure-end","completed_ns":"complete","submitted_ns":"submit"}[field]
            row[field]=event("%s-%d"%(name,frame_id),kind,clock,ms,"liveview",frame_id=frame_id)
        frames.append(row)
    comparisons.append(dict(before="settle-check",after="exposure-start-54",strict=True))
    window=dict(schema="iq4af.return-windows.v1",session_id=session,clock_id=common,evidence_class="simulation",
                lens_id="sim-XF-LS80",direction=direction,max_age_ns=10000000,continuous_motion_log=True,
                recorded_from_ns=start,recorded_until_ns=end,motion_coverage=[dict(start_ns=start,end_ns=end)],
                steps=steps,frames=frames,return_step=returning)
    for kind,value in logs.items():
        sync.write_json(directory/(kind+".json"),value)
    job=dict(schema="iq4af.clock-sync.v1",session_id=session,evidence_class="simulation",common_clock_id=common,
             source_logs={kind:dict(path=kind+".json",sha256=sync.digest(directory/(kind+".json"))) for kind in sync.LOG_KINDS},
             mappings=[dict(source_clock_id=clock,rate_id="rate-"+clock,pair_ids=pairs) for clock in domains],
             observations=observations,comparisons=comparisons,window_template=window)
    sync.write_json(directory/"job.json",job)
    return job,logs


def mutate_fixture(directory,name,mutation):
    folder=directory/name
    job,logs=fixture(folder)
    mutation(job,logs)
    # Only replace freshly generated, private fixture copies; originals in
    # other directories and every preexisting project file remain unchanged.
    for kind,value in logs.items():
        path=folder/(kind+".json")
        path.unlink()
        sync.write_json(path,value)
        job["source_logs"][kind]["sha256"]=sync.digest(path)
    (folder/"job.json").unlink()
    sync.write_json(folder/"job.json",job)
    return folder


def run(output):
    output=Path(output).resolve()
    output.mkdir(parents=True,exist_ok=False)
    results=[]
    for direction in ("near_to_far","far_to_near"):
        folder=output/direction
        fixture(folder,direction)
        report=sync.run(folder/"job.json",folder/"mapped")
        assert report["window_review"]["series_eligible"] and all(r["proven"] for r in report["comparisons"])
        results.append(dict(case=direction,accepted=True,eligible_prefix=report["window_review"]["eligible_prefix"]))
        # Reuse the exact mapped observations with the original monotonic-only
        # reviewer, without modifying either existing window implementation.
        from iq4af import windows
        normal=copy.deepcopy(report["mapped_window"])
        check=normal.pop("return_step")
        normal["schema"]="iq4af.windows.v1"
        # Analyze only the real prefix before the separately logged CHECK
        # movement. Retain that observed boundary; never pretend the final
        # sweep's stationary interval continued through the return movement.
        normal["recorded_until_ns"]=check["move_start_ns"]
        normal["motion_coverage"][-1]["end_ns"]=check["move_start_ns"]
        normal["frames"]=[f for f in normal["frames"] if f["frame_id"]<=check["floor_frame"]]
        review=windows.review(normal,base_directory=folder)
        assert review["series_eligible"]
        sync.write_json(folder/"mapped/monotonic-windows.json",normal)
        sync.write_json(folder/"mapped/monotonic-review.json",review)
    folder=output/"uncertain_order"
    fixture(folder,anchor_error=3000000)
    uncertain=sync.run(folder/"job.json",folder/"mapped")
    assert not uncertain["window_review"]["series_eligible"] and not all(r["proven"] for r in uncertain["comparisons"])
    results.append(dict(case="uncertain_order",accepted=False,reason="interval overlap leaves order unproven",
                        eligible_prefix=uncertain["window_review"]["eligible_prefix"]))
    def conflict(job,logs):
        r=next(r for r in logs["clock"]["records"] if r["pair_id"]=="pulse-1" and r["clock_id"]=="sim-common")
        r["interval_ns"]=[t+1000000 for t in r["interval_ns"]]
    def missing(job,logs):
        logs["clock"]["records"]=[r for r in logs["clock"]["records"] if not(r["pair_id"]=="pulse-1" and r["clock_id"]=="sim-common")]
    def outside(job,logs):
        r=next(r for r in logs["motion"]["records"] if r["record_id"]=="settle-1")
        r["interval_ns"]=[2900000000,2900000000]
    def notification(job,logs):
        r=next(r for r in logs["liveview"]["records"] if r["record_id"]=="exposure-start-51")
        r["kind"]="frame_submitted"
    for name,mutation in (("contradictory_anchors",conflict),("missing_sync_pair",missing),
                          ("extrapolated_event",outside),("notification_is_not_exposure",notification)):
        folder=mutate_fixture(output,name,mutation)
        try:
            sync.run(folder/"job.json",folder/"mapped")
        except ValueError as error:
            results.append(dict(case=name,accepted=False,reason=str(error)))
        else:
            raise AssertionError("failure fixture was accepted: "+name)
    summary=dict(schema="iq4af.clock-demo.v1",physical_hardware_tested=False,
                 n_cases=len(results),results=results,
                 sources={str(path.relative_to(sync.ROOT)):sync.digest(path) for path in
                          (Path(__file__),Path(sync.__file__),sync.HERE.parent/"iq4af/windows.py",sync.HERE.parent/"iq4af/return_window.py",sync.HERE.parent/"iq4af/latency.py")})
    sync.write_json(output/"verification.json",summary)
    return summary


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output",required=True)
    args=parser.parse_args()
    result=run(args.output)
    print(json.dumps(result["results"],ensure_ascii=False))
