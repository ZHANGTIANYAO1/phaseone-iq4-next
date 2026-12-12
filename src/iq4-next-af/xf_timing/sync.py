#!/usr/bin/env python3
"""Conservative paired-clock interval mapping. Offline; no timestamp fitting.

The rate bound applies throughout the stated clock segment, not just at sync
anchors. All computation uses exact rational numbers and outward rounding.
"""
import argparse
import copy
from fractions import Fraction
import hashlib
import json
from pathlib import Path
import sys

sys.dont_write_bytecode = True
HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
MAX_NS = (1 << 63)-1
PPB = 1000000000
LOG_KINDS = ("motion", "liveview", "clock")
RECORD_KINDS = {
    "motion": {"lens_move_start", "lens_move_end", "lens_settled", "recording_start", "recording_end",
               "motion_coverage_start", "motion_coverage_end", "half_press", "af_start", "focus_confirm", "release"},
    "liveview": {"optical_exposure_start", "optical_exposure_end", "frame_completed", "frame_submitted", "preview_ready"},
    "clock": {"paired_sync"},
}
TIME_KINDS = {
    "recorded_from_ns": {"recording_start"}, "recorded_until_ns": {"recording_end"},
    "move_start_ns": {"lens_move_start"}, "settled_ns": {"lens_settled"},
    "exposure_start_ns": {"optical_exposure_start"}, "exposure_end_ns": {"optical_exposure_end"},
    "completed_ns": {"frame_completed"}, "submitted_ns": {"frame_submitted"},
    "start_ns": {"motion_coverage_start", "recording_start"},
    "end_ns": {"motion_coverage_end", "recording_end"},
}


def require(value, message):
    if not value:
        raise ValueError(message)


def label(value):
    return type(value) is str and value.strip() == value and value.lower() not in ("", "none", "unknown")


def integer(value):
    return type(value) is int and 0 <= value <= MAX_NS


def interval(value):
    require(type(value) is list and len(value) == 2 and all(integer(v) for v in value)
            and value[0] <= value[1], "expected closed ordered int64-ns interval")
    return value


def fields(value, required, optional=()):
    require(type(value) is dict and set(required) <= set(value) <= set(required)|set(optional),
            "unexpected fields; required " + ",".join(sorted(required)))


def outward(lower, upper):
    require(lower <= upper, "inconsistent_clock_constraints")
    lo = lower.numerator // lower.denominator
    hi = -((-upper.numerator) // upper.denominator)
    require(integer(lo) and integer(hi), "mapped_interval_outside_int64_ns")
    return [lo, hi]


class ClockMap:
    """Rate-bounded monotone clock function, including time-varying drift.

    An anchor rectangle admits some simultaneous pair (s,t) within its two
    intervals. For increasing continuous f this is exactly f(s_lo)<=t_hi and
    f(s_hi)>=t_lo. We retain every anchor; none is discarded as an outlier.
    """
    def __init__(self, source_clock, target_clock, anchors, max_drift_ppb,
                 valid_source_ns, rate_id="direct", rate_basis="caller-declared", rates=None):
        require(label(source_clock) and label(target_clock) and source_clock != target_clock,
                "distinct source/target clock IDs required")
        require(type(max_drift_ppb) is int and 0 <= max_drift_ppb < PPB,
                "drift bound must be integer ppb in [0,1e9)")
        require(label(rate_id) and label(rate_basis), "explicit rate identity and basis required")
        self.source, self.target, self.rate_id, self.rate_basis = source_clock, target_clock, rate_id, rate_basis
        self.drift = max_drift_ppb
        self.valid = list(interval(valid_source_ns))
        self.lower_rate, self.upper_rate = rates or (Fraction(PPB-max_drift_ppb, PPB),Fraction(PPB+max_drift_ppb, PPB))
        require(0 < self.lower_rate <= self.upper_rate, "nonpositive rate bound")
        require(type(anchors) is list and 2 <= len(anchors) <= 64, "need 2..64 independent sync anchors")
        self.anchors = copy.deepcopy(anchors)
        ids, observations = set(), set()
        for a in self.anchors:
            fields(a, {"pair_id", "source_ns", "target_ns"})
            require(label(a["pair_id"]) and a["pair_id"] not in ids, "duplicate/invalid sync pair ID")
            ids.add(a["pair_id"])
            interval(a["source_ns"]); interval(a["target_ns"])
            require(self.valid[0] <= a["source_ns"][0] <= a["source_ns"][1] <= self.valid[1], "anchor outside rate validity")
            signature = tuple(a["source_ns"])
            require(signature not in observations, "duplicate source sync observation")
            observations.add(signature)
        self.domain = [min(a["source_ns"][1] for a in self.anchors), max(a["source_ns"][0] for a in self.anchors)]
        require(self.domain[0] < self.domain[1], "no guaranteed bracket between distinct anchors")
        # Each propagated lower-bound cone must respect every upper cap. The
        # max of these cones is itself rate-bounded, so this is a global
        # feasibility check, not merely adjacent fitted residuals.
        for lower in self.anchors:
            for upper in self.anchors:
                x = upper["source_ns"][0]
                require(self._lower(lower, x) <= upper["target_ns"][1], "inconsistent_sync_anchors")

    def _lower(self, anchor, x):
        delta = x-anchor["source_ns"][1]
        return Fraction(anchor["target_ns"][0]) + delta*(self.lower_rate if delta >= 0 else self.upper_rate)

    def _upper(self, anchor, x):
        delta = x-anchor["source_ns"][0]
        return Fraction(anchor["target_ns"][1]) + delta*(self.upper_rate if delta >= 0 else self.lower_rate)

    def map_interval(self, value):
        lo, hi = interval(value)
        require(self.domain[0] <= lo <= hi <= self.domain[1], "extrapolation_forbidden")
        require(self.valid[0] <= lo <= hi <= self.valid[1], "query_outside_rate_validity")
        lower = max(self._lower(a,lo) for a in self.anchors)
        upper = min(self._upper(a,hi) for a in self.anchors)
        return outward(lower,upper)

    def inverse(self):
        anchors = [dict(pair_id=a["pair_id"],source_ns=a["target_ns"],target_ns=a["source_ns"]) for a in self.anchors]
        valid = [min(a["source_ns"][0] for a in anchors),max(a["source_ns"][1] for a in anchors)]
        return ClockMap(self.target,self.source,anchors,self.drift,valid,self.rate_id,
                        self.rate_basis,rates=(1/self.upper_rate,1/self.lower_rate))

    def describe(self):
        ratio = lambda f: [f.numerator,f.denominator]
        return dict(source_clock_id=self.source,target_clock_id=self.target,rate_id=self.rate_id,
                    declared_max_drift_ppb=self.drift,rate_bound_basis=self.rate_basis,
                    target_per_source_rate_bounds=[ratio(self.lower_rate),ratio(self.upper_rate)],
                    guaranteed_source_domain_ns=self.domain,rate_valid_source_ns=self.valid,anchors=self.anchors,
                    model="Continuous increasing clock map with bounded rate at all times; variable drift permitted.",
                    rounding="exact rational envelope, then floor lower/ceil upper")


def compare_intervals(before, after, strict=True):
    interval(before); interval(after)
    require(type(strict) is bool, "comparison strict must be boolean")
    proven = before[1] < after[0] if strict else before[1] <= after[0]
    opposite = after[1] < before[0]
    return dict(proven=proven,relation="proven_before" if proven and strict else "proven_before_or_equal" if proven
                else "proven_opposite" if opposite else "not_proven",
                strict=strict,gap_ns=[after[0]-before[1],after[1]-before[0]])


def latency_point(mapped):
    """latency.py accepts scalar integers; do not replace uncertainty by a midpoint."""
    value = interval(mapped)
    require(value[0] == value[1], "uncertain_interval_cannot_be_scalar_latency_timestamp")
    return value[0]


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def distinct(pairs):
    result={}
    for key,value in pairs:
        require(key not in result, "duplicate JSON field")
        result[key]=value
    return result


def parse_json(raw):
    def bad(value):
        raise ValueError("non-finite JSON value")
    return json.loads(raw.decode("utf-8-sig"),object_pairs_hook=distinct,parse_constant=bad)


def read_json(path):
    return parse_json(Path(path).read_bytes())


def load_sources(job, directory):
    require(type(job["source_logs"]) is dict and set(job["source_logs"]) == set(LOG_KINDS), "three distinct source logs required")
    records, rates, identities, provenance = {}, {}, set(), {}
    for kind in LOG_KINDS:
        ref=job["source_logs"][kind]
        fields(ref,{"path","sha256"})
        require(label(ref["path"]) and "://" not in ref["path"], "source path must be explicitly local")
        path=Path(ref["path"]).expanduser()
        path=(path if path.is_absolute() else directory/path).resolve()
        require(path not in identities, "source logs must be distinct files")
        identities.add(path)
        require(type(ref["sha256"]) is str and len(ref["sha256"]) == 64 and
                all(c in "0123456789abcdef" for c in ref["sha256"]), "invalid SHA256")
        raw=path.read_bytes()
        actual=hashlib.sha256(raw).hexdigest()
        require(actual==ref["sha256"], "source SHA256 mismatch: "+kind)
        log=parse_json(raw)
        fields(log,{"schema","log_kind","session_id","evidence_class","records"}, {"rate_bounds"} if kind=="clock" else ())
        require(log["schema"]=="iq4af.clock-log.v1" and log["log_kind"]==kind, "source log schema/kind mismatch")
        require(log["session_id"]==job["session_id"] and log["evidence_class"]==job["evidence_class"], "source session/evidence mismatch")
        require(type(log["records"]) is list and len(log["records"])<=16384, "too many source records")
        seen={}
        for record in log["records"]:
            require(type(record) is dict and type(record.get("kind")) is str and record["kind"] in RECORD_KINDS[kind], "invalid source event kind")
            required={"record_id","clock_id","kind","interval_ns"}|({"pair_id"} if kind=="clock" else set())
            if kind=="liveview":
                required|={"frame_id"}
            if kind=="motion" and record["kind"] in ("lens_move_start","lens_move_end","lens_settled"):
                required|={"step_id"}
            if kind=="motion" and record["kind"]=="lens_settled":
                required|={"position_kind","position","floor_frame","settle_kind"}
            fields(record,required)
            require(label(record["record_id"]) and record["record_id"] not in seen and label(record["clock_id"]), "invalid/duplicate source record ID")
            interval(record["interval_ns"])
            if kind=="clock":
                require(label(record["pair_id"]), "sync pair identity missing")
            if kind=="liveview":
                require(integer(record["frame_id"]), "source frame identity invalid")
            if "step_id" in record:
                require(label(record["step_id"]), "source step identity invalid")
            if record["kind"]=="lens_settled":
                require(record["position_kind"] in ("observed","relative_command","unknown") and
                        record["settle_kind"] in ("observed_stable","ack_only","unknown"), "invalid source position/settle semantics")
                require(record["position"] is None or type(record["position"]) is int and abs(record["position"])<=MAX_NS,
                        "source position must be an integer or null")
                require(record["floor_frame"] is None or integer(record["floor_frame"]) and record["floor_frame"]<MAX_NS,
                        "source floor must be recorded or null")
            seen[record["record_id"]]=record
        records[kind]=seen
        provenance[kind]=dict(path=str(path),sha256=actual,bytes=len(raw))
        if kind=="clock":
            require(type(log.get("rate_bounds")) is list, "explicit rate bound records required")
            for rate in log["rate_bounds"]:
                fields(rate,{"rate_id","source_clock_id","target_clock_id","max_drift_ppb","valid_source_ns","basis"})
                require(label(rate["rate_id"]) and rate["rate_id"] not in rates, "duplicate/invalid rate ID")
                rates[rate["rate_id"]]=rate
    return records,rates,provenance


def convert(job, directory):
    fields(job,{"schema","session_id","evidence_class","common_clock_id","source_logs","mappings","observations","comparisons"}, {"window_template"})
    require(job["schema"]=="iq4af.clock-sync.v1" and job["evidence_class"] in ("simulation","host","back") and
            label(job["session_id"]) and label(job["common_clock_id"]), "invalid job identity/evidence")
    records,rates,provenance=load_sources(job,Path(directory))
    models={}
    require(type(job["mappings"]) is list and len(job["mappings"])<=16, "invalid mapping list")
    for mapping in job["mappings"]:
        fields(mapping,{"source_clock_id","rate_id","pair_ids"})
        source=mapping["source_clock_id"]
        require(label(source) and source!=job["common_clock_id"] and source not in models, "duplicate/invalid mapping direction")
        require(label(mapping["rate_id"]), "rate ID missing")
        rate=rates.get(mapping["rate_id"])
        require(rate is not None and rate["source_clock_id"]==source and rate["target_clock_id"]==job["common_clock_id"], "rate record direction mismatch")
        pair_ids=mapping["pair_ids"]
        require(type(pair_ids) is list and 2<=len(pair_ids)<=64 and all(label(i) for i in pair_ids)
                and len(set(pair_ids))==len(pair_ids), "invalid sync pair list")
        anchors=[]
        for pair in pair_ids:
            found={}
            for record in records["clock"].values():
                if record["pair_id"]==pair and record["clock_id"] in (source,job["common_clock_id"]):
                    require(record["clock_id"] not in found, "duplicate capture for one sync pair and clock")
                    found[record["clock_id"]]=record
            require(set(found)=={source,job["common_clock_id"]}, "missing paired sync capture")
            anchors.append(dict(pair_id=pair,source_ns=found[source]["interval_ns"],target_ns=found[job["common_clock_id"]]["interval_ns"]))
        models[source]=ClockMap(source,job["common_clock_id"],anchors,rate["max_drift_ppb"],rate["valid_source_ns"],rate["rate_id"],rate["basis"])
    require(type(job["observations"]) is list and len(job["observations"])<=4096, "invalid observation list")
    mapped={}
    consumed=set()
    for item in job["observations"]:
        fields(item,{"event_id","log_kind","record_id"})
        event=item["event_id"]
        require(label(event) and event not in mapped and item["log_kind"] in ("motion","liveview") and label(item["record_id"]), "invalid observation reference")
        key=(item["log_kind"],item["record_id"])
        require(key not in consumed, "source observation reused under another event ID")
        consumed.add(key)
        record=records[item["log_kind"]].get(item["record_id"])
        require(record is not None, "missing source observation")
        clock=record["clock_id"]
        require(clock==job["common_clock_id"] or clock in models, "missing clock mapping")
        value=list(record["interval_ns"]) if clock==job["common_clock_id"] else models[clock].map_interval(record["interval_ns"])
        mapped[event]=dict(event_id=event,kind=record["kind"],source_log_kind=item["log_kind"],
                           source_record_id=item["record_id"],source_clock_id=clock,source_interval_ns=record["interval_ns"],
                           source_metadata={k:v for k,v in record.items() if k not in ("record_id","clock_id","kind","interval_ns")},
                           common_clock_id=job["common_clock_id"],interval_ns=value)
    require(type(job["comparisons"]) is list and len(job["comparisons"])<=4096, "invalid comparison list")
    comparisons=[]
    for comparison in job["comparisons"]:
        fields(comparison,{"before","after","strict"})
        require(label(comparison["before"]) and label(comparison["after"]) and
                comparison["before"] in mapped and comparison["after"] in mapped, "comparison observation missing")
        comparisons.append(dict(comparison,**compare_intervals(mapped[comparison["before"]]["interval_ns"],mapped[comparison["after"]]["interval_ns"],comparison["strict"])))
    window=None
    if "window_template" in job:
        window=copy.deepcopy(job["window_template"])
        require(type(window) is dict and window.get("session_id")==job["session_id"] and
                window.get("clock_id")==job["common_clock_id"] and window.get("evidence_class")==job["evidence_class"], "template identity mismatch")
        def linked(reference,expected):
            fields(reference,{"event_id"})
            require(reference["event_id"] in mapped,"template event missing")
            event=mapped[reference["event_id"]]
            require(event["kind"] in expected,"template timestamp semantic mismatch")
            return event
        steps=list(window.get("steps",[]))+([window["return_step"]] if "return_step" in window else [])
        for step in steps:
            if step.get("move_start_ns") is not None:
                event=linked(step["move_start_ns"],{"lens_move_start"})
                require(event["source_metadata"]["step_id"]==step.get("step_id"),"source move step identity mismatch")
            if step.get("settled_ns") is not None:
                event=linked(step["settled_ns"],{"lens_settled"})
                for key in ("step_id","position_kind","position","floor_frame","settle_kind"):
                    require(event["source_metadata"][key]==step.get(key),"source settlement binding mismatch: "+key)
        for frame in window.get("frames",[]):
            for key in ("exposure_start_ns","exposure_end_ns","completed_ns","submitted_ns"):
                if frame.get(key) is not None:
                    event=linked(frame[key],TIME_KINDS[key])
                    require(event["source_metadata"]["frame_id"]==frame.get("frame_id"),"source frame binding mismatch")
        def resolve(value):
            if type(value) is list:
                return [resolve(v) for v in value]
            if type(value) is not dict:
                return value
            result={}
            for key,item in value.items():
                if key in TIME_KINDS and item is not None:
                    fields(item,{"event_id"})
                    require(item["event_id"] in mapped, "template event missing")
                    event=mapped[item["event_id"]]
                    require(event["kind"] in TIME_KINDS[key], "template timestamp semantic mismatch: "+key)
                    result[key]=list(event["interval_ns"])
                else:
                    result[key]=resolve(item)
            return result
        window=resolve(window)
        # No source clock or event semantics are changed except for proven
        # coordinate conversion. In particular timing_kind is never upgraded.
        require(all(r.get("session_id")==job["session_id"] and r.get("clock_id")==job["common_clock_id"]
                    for key in ("steps","frames","return_step") for r in
                    ([window[key]] if key=="return_step" and key in window else window.get(key,[]) if key!="return_step" else [])),
                "template row identity mismatch")
        window["source_logs"]={kind:{k:provenance[kind][k] for k in ("path","sha256")} for kind in LOG_KINDS}
    for kind,record in provenance.items():
        require(digest(record["path"])==record["sha256"], "source changed during mapping")
    return dict(schema="iq4af.clock-map-report.v1",execution="host",physical_hardware_tested=False,
                input_evidence=job["evidence_class"],session_id=job["session_id"],common_clock_id=job["common_clock_id"],
                mappings=[model.describe() for model in models.values()],observations=mapped,
                comparisons=comparisons,source_logs=provenance,mapped_window=window,
                scope="Declared paired observations and rate bounds only. No oscillator, optical boundary, lens settlement or hardware provenance is authenticated.")


def write_json(path, value):
    with Path(path).open("x",encoding="utf-8") as stream:
        json.dump(value,stream,ensure_ascii=False,indent=2,allow_nan=False)
        stream.write("\n")


def run(input_path, output):
    input_path,output=Path(input_path).resolve(),Path(output).resolve()
    require(not output.exists(), "output directory already exists")
    input_raw=input_path.read_bytes()
    input_sha=hashlib.sha256(input_raw).hexdigest()
    result=convert(parse_json(input_raw),input_path.parent)
    result["input_path"],result["input_sha256"],result["source_sha256"]=str(input_path),input_sha,digest(__file__)
    require(digest(input_path)==input_sha,"job changed during conversion")
    sys.path.insert(0,str(HERE.parent))
    if result["mapped_window"] is not None:
        from iq4af import windows, return_window
        doc=result["mapped_window"]
        review=return_window.review_series(doc,base_directory=output) if doc["schema"]==return_window.SCHEMA else windows.review(doc,base_directory=output)
        result["window_review"]=review
    output.mkdir(parents=True,exist_ok=False)
    write_json(output/"report.json",result)
    if result["mapped_window"] is not None:
        write_json(output/"windows.json",result["mapped_window"])
        write_json(output/"window-review.json",result["window_review"])
    return result


def main(argv=None):
    parser=argparse.ArgumentParser(description="离线成对对时，保守映射为公共时钟整数纳秒区间")
    parser.add_argument("--input",required=True)
    parser.add_argument("--output",required=True,help="fresh output directory")
    args=parser.parse_args(argv)
    try:
        result=run(args.input,args.output)
    except (OSError,ValueError,KeyError,TypeError) as error:
        parser.exit(2,"xf-timing: "+str(error)+"\n")
    print(json.dumps(dict(observations=len(result["observations"]),comparisons=len(result["comparisons"]),
                         series_eligible=result.get("window_review",{}).get("series_eligible"))))
    return 0


if __name__=="__main__":
    raise SystemExit(main())
