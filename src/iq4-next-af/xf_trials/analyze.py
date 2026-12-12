#!/usr/bin/env python3
"""Offline XF trial statistics from conservative clock intervals and ledgers."""
import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
import sys
from collections import Counter, defaultdict

sys.dont_write_bytecode=True
HERE=Path(__file__).resolve().parent
ROOT=HERE.parents[2]
_spec=importlib.util.spec_from_file_location("iq4af_xf_trial_clock_sync",HERE.parent/"xf_timing/sync.py")
sync=importlib.util.module_from_spec(_spec)
sys.modules[_spec.name]=sync
_spec.loader.exec_module(sync)

OUTCOMES={"confirmed","timeout","failed","unconfirmed","cancelled","missing"}
CONDITIONS=("test_group","hap_generation","lens_id","light_id","lux_milli","direction")
TRIAL_FIELDS={"trial_id",*CONDITIONS,"af_outcome","af_log_complete","half_press","focus_confirmations",
              "capture_confirmation","release","exposure_start","capture_frame_id","image_review_id"}
EVENT_KINDS={"half_press":"half_press","release":"release","exposure_start":"optical_exposure_start","focus":"focus_confirm"}
METRICS=("first_focus_ns","confirmation_to_exposure_ns","release_to_exposure_ns")


def linked_file(ref,directory):
    sync.fields(ref,{"path","sha256"})
    sync.require(sync.label(ref["path"]) and "://" not in ref["path"],"explicit local source path required")
    path=Path(ref["path"])
    path=(path if path.is_absolute() else Path(directory)/path).resolve()
    raw=path.read_bytes()
    actual=hashlib.sha256(raw).hexdigest()
    sync.require(actual==ref["sha256"],"source SHA256 mismatch: "+str(path))
    return sync.parse_json(raw),dict(path=str(path),sha256=actual,bytes=len(raw))


def ref_key(value):
    if value is None:
        return None
    sync.fields(value,{"log_kind","record_id"})
    sync.require(value["log_kind"] in ("motion","liveview") and sync.label(value["record_id"]),"invalid event reference")
    return value["log_kind"],value["record_id"]


def quantile_bounds(intervals,total):
    """Deterministic order-statistic bounds, not sampling confidence intervals."""
    sync.require(type(total) is int and total>=len(intervals),"invalid quantile denominator")
    for value in intervals:
        sync.interval(value)
    def quantiles(lowers,uppers,n):
        result={}
        for name,numerator,denominator in (("p50",1,2),("p95",19,20)):
            rank=(numerator*n+denominator-1)//denominator if n else None
            result[name]=dict(rank=rank,lower_ns=lowers[rank-1] if rank else None,
                              upper_ns=uppers[rank-1] if rank else None,
                              upper_unbounded=bool(rank and uppers[rank-1] is None))
        return result
    n=len(intervals)
    lo,hi=sorted(v[0] for v in intervals),sorted(v[1] for v in intervals)
    observed=quantiles(lo,hi,n)
    unknown=total-n
    all_lo=sorted(lo+[0]*unknown)
    all_hi=hi+[None]*unknown  # None is +infinity, never zero.
    return dict(n_trials=total,n_observed=n,n_unknown=unknown,observed_quantiles=observed,
                all_trial_bounds=quantiles(all_lo,all_hi,total),
                scope="Observed subset is conditional. All-trial bounds allow each unobserved nonnegative endpoint delay anywhere in [0,+infinity]; failure/timeout is never assigned a finite duration.")


def metric(start,end,reason=None):
    if reason:
        return dict(eligible=False,interval_ns=None,reason=reason)
    if start is None or end is None:
        return dict(eligible=False,interval_ns=None,reason="missing_endpoint")
    if start.get("interval_ns") is None or end.get("interval_ns") is None:
        return dict(eligible=False,interval_ns=None,reason="clock_mapping_unavailable")
    a,b=start["interval_ns"],end["interval_ns"]
    proof=sync.compare_intervals(a,b,True)
    if not proof["proven"]:
        return dict(eligible=False,interval_ns=None,reason="temporal_contradiction" if proof["relation"]=="proven_opposite" else "order_not_proven",
                    difference_ns=proof["gap_ns"])
    return dict(eligible=True,interval_ns=proof["gap_ns"],reason=None)


def image_result(trial,reviews,directory,provenance):
    identity=trial["image_review_id"]
    if identity is None:
        return dict(result="unknown",reason="no_independent_image_review")
    review=reviews.get(identity)
    if review is None:
        return dict(result="unknown",reason="image_review_missing")
    try:
        sync.fields(review,{"review_id","trial_id","frame_id","result","independent","method","capture","references"})
        sync.require(review["trial_id"]==trial["trial_id"] and review["frame_id"]==trial["capture_frame_id"] and
                     sync.integer(review["frame_id"]),"image_trial_or_frame_mismatch")
        sync.require(review["result"] in ("hit","miss","unknown") and review["independent"] is True and sync.label(review["method"]),"image_review_not_independent")
        sync.require(type(review["references"]) is list and len(review["references"])>=3,"need_independent_reference_frames")
        def pixels(ref):
            sync.fields(ref,{"frame_id","path","sha256"})
            sync.require(sync.integer(ref["frame_id"]),"invalid image frame ID")
            path=Path(ref["path"])
            path=(path if path.is_absolute() else directory/path).resolve()
            actual=sync.digest(path)
            sync.require(actual==ref["sha256"],"image_source_hash_mismatch")
            provenance[str(path)]=dict(path=str(path),sha256=actual,bytes=path.stat().st_size)
            return actual
        sync.require(review["capture"]["frame_id"]==review["frame_id"],"capture_file_frame_mismatch")
        captured=pixels(review["capture"])
        ids=[r["frame_id"] for r in review["references"]]
        sync.require(len(ids)==len(set(ids)) and review["frame_id"] not in ids,"reference_frame_reuse")
        hashes=[pixels(r) for r in review["references"]]
        sync.require(captured not in hashes and len(set(hashes))==len(hashes),"reference_pixels_reused")
        return dict(result=review["result"],reason=None,method=review["method"],review_id=identity,
                    frame_id=review["frame_id"],scope="Caller-supplied independent image result; this statistics tool does not score pixels or authenticate physical capture.")
    except (OSError,ValueError,KeyError,TypeError) as error:
        return dict(result="unknown",reason=str(error))


def analyze_session(entry,directory,provenance):
    sync.fields(entry,{"sync_job","trial_log","image_log"})
    ledger,ledger_stamp=linked_file(entry["trial_log"],directory)
    provenance[ledger_stamp["path"]]=ledger_stamp
    sync.fields(ledger,{"schema","session_id","evidence_class","trials"})
    sync.require(ledger["schema"]=="iq4af.xf-trial-log.v1" and sync.label(ledger["session_id"])
                 and ledger["evidence_class"] in ("simulation","host","back"),"invalid trial ledger")
    sync.require(type(ledger["trials"]) is list and len(ledger["trials"])<=4096,"invalid trial list")
    trial_ids=set()
    for trial in ledger["trials"]:
        sync.fields(trial,TRIAL_FIELDS)
        sync.require(sync.label(trial["trial_id"]) and trial["trial_id"] not in trial_ids,"duplicate/invalid trial ID")
        trial_ids.add(trial["trial_id"])
        sync.require(trial["af_outcome"] in OUTCOMES and type(trial["af_log_complete"]) is bool,"invalid AF outcome/completeness")
        sync.require(type(trial["focus_confirmations"]) is list and len(trial["focus_confirmations"])<=64,"invalid confirmation list")
        for value in [trial[k] for k in ("half_press","capture_confirmation","release","exposure_start")]+trial["focus_confirmations"]:
            ref_key(value)
        sync.require(trial["capture_frame_id"] is None or sync.integer(trial["capture_frame_id"]),"invalid capture frame ID")
        sync.require(trial["image_review_id"] is None or sync.label(trial["image_review_id"]),"invalid image review ID")
        for key in CONDITIONS:
            if key=="lux_milli":
                sync.require(trial[key] is None or sync.integer(trial[key]),"lux_milli must be nonnegative integer or null")
            else:
                sync.require(trial[key] is None or type(trial[key]) is str,"condition must be string or null")
        sync.require(trial["direction"] in ("near_to_far","far_to_near",None,"unknown"),"invalid test direction")
    job_stamp=None
    source_records={}
    source_stamps={}
    mapped={}
    converted=None
    sync_error=None
    try:
        job,job_stamp=linked_file(entry["sync_job"],directory)
        provenance[job_stamp["path"]]=job_stamp
        sync.require(job["session_id"]==ledger["session_id"] and job["evidence_class"]==ledger["evidence_class"],"timing/ledger session or evidence mismatch")
        logs,rates,source_stamps=sync.load_sources(job,Path(job_stamp["path"]).parent)
        provenance.update({stamp["path"]:stamp for stamp in source_stamps.values()})
        for kind in ("motion","liveview"):
            for identity,record in logs[kind].items():
                source_records[(kind,identity)]=record
        converted=sync.convert(job,Path(job_stamp["path"]).parent)
        for event in converted["observations"].values():
            mapped[(event["source_log_kind"],event["source_record_id"])]=event
    except (OSError,ValueError,KeyError,TypeError) as error:
        sync_error=str(error)
    reviews={}
    image_error=None
    if entry["image_log"] is not None:
        try:
            image_doc,image_stamp=linked_file(entry["image_log"],directory)
            provenance[image_stamp["path"]]=image_stamp
            sync.fields(image_doc,{"schema","session_id","evidence_class","reviews"})
            sync.require(image_doc["schema"]=="iq4af.image-review-log.v1" and image_doc["session_id"]==ledger["session_id"]
                         and image_doc["evidence_class"]==ledger["evidence_class"],"image log session/evidence mismatch")
            for review in image_doc["reviews"]:
                sync.require(sync.label(review["review_id"]) and review["review_id"] not in reviews,"duplicate image review ID")
                reviews[review["review_id"]]=review
            image_directory=Path(image_stamp["path"]).parent
        except (OSError,ValueError,KeyError,TypeError) as error:
            image_error=str(error)
    owners=defaultdict(set)
    frame_owners=defaultdict(set)
    for trial in ledger["trials"]:
        refs=[trial[k] for k in ("half_press","capture_confirmation","release","exposure_start")]+trial["focus_confirmations"]
        for value in refs:
            if value is not None:
                owners[ref_key(value)].add(trial["trial_id"])
        if trial["capture_frame_id"] is not None:
            frame_owners[trial["capture_frame_id"]].add(trial["trial_id"])
    results=[]
    for trial in ledger["trials"]:
        errors=[]
        bound={}
        def resolve(value,kind):
            if value is None:
                return None
            key=ref_key(value)
            record=source_records.get(key)
            if len(owners[key])>1:
                errors.append("event_reused_across_trials")
            if record is None or record["kind"]!=EVENT_KINDS[kind]:
                errors.append("missing_or_wrong_source_event:"+kind)
                return None
            event=mapped.get(key)
            source_stamp=source_stamps.get(key[0],{})
            return dict(source_log_kind=key[0],source_record_id=key[1],source_clock_id=record["clock_id"],
                        source_path=source_stamp.get("path"),source_sha256=source_stamp.get("sha256"),
                        source_interval_ns=record["interval_ns"],interval_ns=event["interval_ns"] if event else None,
                        source_metadata=event["source_metadata"] if event else {k:v for k,v in record.items() if k not in ("record_id","kind","clock_id","interval_ns")})
        for key in ("half_press","release","exposure_start"):
            bound[key]=resolve(trial[key],key)
        confirmations=[resolve(value,"focus") for value in trial["focus_confirmations"]]
        keys=[ref_key(value) for value in trial["focus_confirmations"]]
        if None in keys or len(keys)!=len(set(keys)):
            errors.append("duplicate_or_missing_confirmation_reference")
        capture_confirmation=resolve(trial["capture_confirmation"],"focus")
        if trial["capture_confirmation"] is not None and ref_key(trial["capture_confirmation"]) not in keys:
            errors.append("capture_confirmation_not_in_trial")
        if bound["exposure_start"] is not None:
            if bound["exposure_start"]["source_metadata"].get("frame_id")!=trial["capture_frame_id"]:
                errors.append("capture_frame_source_mismatch")
        if trial["capture_frame_id"] is not None and len(frame_owners[trial["capture_frame_id"]])>1:
            errors.append("capture_frame_reused_across_trials")
        if (trial["af_outcome"]=="confirmed") != bool(confirmations):
            errors.append("declared_AF_outcome_conflicts_with_signal_log")
        first=None
        first_reason=None
        if not trial["af_log_complete"]:
            first_reason="AF_log_not_complete"
        elif not confirmations:
            first_reason="missing_endpoint"
        elif any(c is None or c["interval_ns"] is None for c in confirmations):
            first_reason="clock_mapping_unavailable"
        else:
            candidates=[c for c in confirmations if all(c is other or c["interval_ns"][1]<other["interval_ns"][0] for other in confirmations)]
            if len(candidates)==1:
                first=candidates[0]
            else:
                first_reason="first_confirmation_order_unknown"
        metrics=dict(first_focus_ns=metric(bound["half_press"],first,first_reason),
                     confirmation_to_exposure_ns=metric(capture_confirmation,bound["exposure_start"]),
                     release_to_exposure_ns=metric(bound["release"],bound["exposure_start"]))
        image=(dict(result="unknown",reason=image_error) if image_error else
               image_result(trial,reviews,image_directory,provenance) if entry["image_log"] is not None else
               dict(result="unknown",reason="image_log_absent"))
        if errors:
            metrics={key:metric(None,None,"invalid_trial_binding") for key in METRICS}
            image=dict(result="unknown",reason="invalid_trial_binding")
        conditions={key:trial[key] for key in CONDITIONS}
        conditions["evidence_class"]=ledger["evidence_class"]
        unknown=any(not sync.label(conditions[k]) or conditions[k].lower() in ("unverified","unidentified","not_recorded")
                    for k in CONDITIONS if k!="lux_milli")
        results.append(dict(session_id=ledger["session_id"],trial_id=trial["trial_id"] ,conditions=conditions,
                    pooling_scope="single_trial_unknown_conditions" if unknown else "matching_declared_conditions",
                    af_declared_outcome=trial["af_outcome"],af_signal_outcome="invalid" if errors else trial["af_outcome"],
                    af_log_complete=trial["af_log_complete"],capture_frame_id=trial["capture_frame_id"],
                    validation_errors=sorted(set(errors)),sync_error=sync_error,metrics=metrics,image=image,
                    source_bindings=dict(bound,first_confirmation=first,capture_confirmation=capture_confirmation,all_confirmations=confirmations),
                    timing_context=dict(job=job_stamp,mappings=converted["mappings"] if converted else None),
                    trial_log=ledger_stamp))
    return results


def analyze(path):
    path=Path(path).resolve()
    raw=path.read_bytes()
    doc=sync.parse_json(raw)
    sync.fields(doc,{"schema","sessions"})
    sync.require(doc["schema"]=="iq4af.xf-trials.v1" and type(doc["sessions"]) is list,"invalid XF trial manifest")
    provenance={str(path):dict(path=str(path),sha256=hashlib.sha256(raw).hexdigest(),bytes=len(raw))}
    trials=[]
    sessions=set()
    for entry in doc["sessions"]:
        rows=analyze_session(entry,path.parent,provenance)
        if rows:
            identity=rows[0]["session_id"]
            sync.require(identity not in sessions,"duplicate session ledger; do not split or reuse its events")
            sessions.add(identity)
        trials.extend(rows)
    sync.require(trials,"no declared trials")
    keys=[(trial["session_id"],trial["trial_id"]) for trial in trials]
    sync.require(len(keys)==len(set(keys)),"duplicate session/trial across ledgers")
    grouped=defaultdict(list)
    for trial in trials:
        key=tuple(trial["conditions"][k] for k in (*CONDITIONS,"evidence_class"))
        key+=(trial["session_id"],trial["trial_id"]) if trial["pooling_scope"]=="single_trial_unknown_conditions" else (None,None)
        grouped[key].append(trial)
    groups=[]
    for members in grouped.values():
        total=len(members)
        groups.append(dict(conditions=members[0]["conditions"],pooling_scope=members[0]["pooling_scope"],n_trials=total,
            trial_keys=[dict(session_id=t["session_id"],trial_id=t["trial_id"]) for t in members],
            af_declared_counts={s:sum(t["af_declared_outcome"]==s for t in members) for s in sorted(OUTCOMES)},
            af_signal_counts={s:sum(t["af_signal_outcome"]==s for t in members) for s in sorted(OUTCOMES|{"invalid"})},
            n_AF_not_confirmed=sum(t["af_signal_outcome"]!="confirmed" for t in members),
            n_AF_failed_or_timeout=sum(t["af_signal_outcome"] in ("failed","timeout") for t in members),
            n_invalid_trial_bindings=sum(bool(t["validation_errors"]) for t in members),
            n_sync_unusable=sum(t["sync_error"] is not None for t in members),
            n_capture_missing=sum(t["capture_frame_id"] is None for t in members),
            n_incomplete_AF_logs=sum(not t["af_log_complete"] for t in members),
            n_uncertain_time=sum(any(m["reason"] in ("order_not_proven","first_confirmation_order_unknown") for m in t["metrics"].values()) for t in members),
            image_counts={s:sum(t["image"]["result"]==s for t in members) for s in ("hit","miss","unknown")},
            af_confirmed_image_miss=sum(t["af_signal_outcome"]=="confirmed" and t["image"]["result"]=="miss" for t in members),
            metrics={name:dict(quantile_bounds([t["metrics"][name]["interval_ns"] for t in members if t["metrics"][name]["eligible"]],total),
                         rejection_counts=dict(Counter(t["metrics"][name]["reason"] for t in members if not t["metrics"][name]["eligible"]))) for name in METRICS}))
    for item in provenance.values():
        sync.require(sync.digest(item["path"])==item["sha256"],"source changed during trial analysis")
    return dict(schema="iq4af.xf-trials-report.v1",execution="host",physical_hardware_tested=False,n_trials=len(trials),
                groups=groups,trials=trials,sources=sorted(provenance.values(),key=lambda p:p["path"]),
                algorithm_sources={str(p):sync.digest(p) for p in (Path(__file__),Path(sync.__file__))},
                time_unit="integer nanoseconds; closed conservative intervals; no midpoint",
                quantiles="nearest rank on endpoint bounds, not statistical confidence intervals",
                scope="AF signal, optical timing and caller-supplied independent image review remain separate; evidence labels and physical logging semantics are not authenticated.")


def markdown(report):
    lines=["# XF＋LS 离线试验指标", "", "所有试验保留在分母；本报告只处理已提供日志，未连接硬件。AF确认是信号，图像命中另由独立参考结果声明。", "",
           "| 测试组/方向/光照 | 全试验 | AF信号计数 | 图像命中/未命中/未知 |", "|---|---:|---|---|"]
    for group in report["groups"]:
        c=group["conditions"]; im=group["image_counts"]
        lines.append("| %s / %s / %s | %d | %s | %d/%d/%d |"%(c["test_group"],c["direction"],c["light_id"],group["n_trials"],json.dumps(group["af_signal_counts"],ensure_ascii=False),im["hit"],im["miss"],im["unknown"]))
    lines += ["", "以下p50/p95只针对有完整端点、可证明严格先后的观测子集；每项同时显示全试验分母。数值是纳秒闭区间上下界，不能当作采样置信区间。", "",
              "| 测试组 | 指标 | 有效/全试验 | p50下界–上界(ns) | p95下界–上界(ns) | 全分母p95上界 |", "|---|---|---:|---|---|---|"]
    for group in report["groups"]:
        for name,stat in group["metrics"].items():
            observed=stat["observed_quantiles"]
            fmt=lambda q:"%s–%s"%(q["lower_ns"],q["upper_ns"])
            all95=stat["all_trial_bounds"]["p95"]
            lines.append("| %s/%s | %s | %d/%d | %s | %s | %s |"%(group["conditions"]["test_group"],group["conditions"]["direction"],name,
                stat["n_observed"],stat["n_trials"],fmt(observed["p50"]),fmt(observed["p95"]),
                "无有限上界" if all95["upper_unbounded"] else str(all95["upper_ns"])))
    lines += ["", "超时、失败、缺失及不确定时序不会补成零或平均时间。全分母界将未观察到的非负延迟保留为[0,+∞]，所以尾部上界可能未知；不是把成功子集p95当成全试验p95。", "",
              "低分或图像未命中可能来自运动、场景或曝光变化，不能仅据此推断镜头失焦。图像结果由调用方独立核验日志提供，本工具不重新评分，也不认证拍摄来源。", ""]
    return "\n".join(lines)


def run(path,output):
    output=Path(output).resolve()
    sync.require(not output.exists(),"output already exists")
    result=analyze(path)
    output.mkdir(parents=True,exist_ok=False)
    sync.write_json(output/"report.json",result)
    with (output/"report.md").open("x",encoding="utf-8") as stream:
        stream.write(markdown(result))
    return result


if __name__=="__main__":
    parser=argparse.ArgumentParser(description="XF＋LS跨钟域试验延迟与独立图像统计")
    parser.add_argument("--input",required=True)
    parser.add_argument("--output",required=True)
    args=parser.parse_args()
    try:
        result=run(args.input,args.output)
    except (OSError,ValueError,KeyError,TypeError) as error:
        parser.exit(2,"xf-trials: "+str(error)+"\n")
    print(json.dumps(dict(n_trials=result["n_trials"],groups=len(result["groups"]))))
