"""Summarize independent frame timestamps without summing overlapping stages."""
import argparse
from collections import defaultdict
import json
from pathlib import Path
from math import ceil, isfinite

STAGES=("sensor","processing","compression","preview","storage","tether_queue")
SOURCES=("simulation","host","back")
OUTCOMES=("complete","dropped","incomplete")
FIELDS={"evidence","session","frame","configuration","scene","clock","start","finish","outcome",
        "stages","peak_bytes","temperature_C","power_mW","pixel_sha256"}

def need(valid,why):
    if not valid: raise ValueError(why)

def integer(n):
    return type(n) is int and 0<=n<=2**63-1

def string(s):
    return type(s) is str and len(s.strip())>0

def validate(row):
    need(type(row) is dict and set(row)==FIELDS,"unexpected frame keys")
    need(row["evidence"] in SOURCES and row["outcome"] in OUTCOMES,"class or outcome")
    need(all(string(row[k]) for k in ("session","configuration","scene","clock")) and integer(row["frame"]),"identity")
    begin,end=row["start"],row["finish"]
    need(integer(begin) and (end is None or (integer(end) and end>begin)),"frame interval")
    done=row["outcome"]=="complete"
    need(not done or end is not None,"complete frame needs a finish")
    stages=row["stages"]
    need(type(stages) is dict and set(stages)==set(STAGES),"explicit stage coverage")
    for stage,interval in stages.items():
        if interval is None: continue
        need(type(interval) is list and len(interval)==2 and all(integer(v) for v in interval) and
             begin<=interval[0]<=interval[1] and (end is None or interval[1]<=end),stage+" clock bounds")
    for k in ("power_mW","temperature_C"):
        v=row[k]
        need(v is None or (type(v) in (int,float) and isfinite(v) and (v>=0 if k=="power_mW" else v>=-273.15)),k)
    need(row["peak_bytes"] is None or integer(row["peak_bytes"]),"peak")
    h=row["pixel_sha256"]
    need(h is None or (done and type(h) is str and len(h)==64 and all(c in "0123456789abcdef" for c in h)),"hash")

def time_breakdown(row):
    stages=row["stages"]
    result={k:(None if s is None else s[1]-s[0]) for k,s in stages.items()}
    complete=row["outcome"]=="complete"
    result["elapsed"]=row["finish"]-row["start"] if complete else None
    result["overlap_excess"]=result["unassigned"]=None
    if complete and all(s is not None for s in stages.values()):
        cursor=row["start"]
        occupied=0
        for lo,hi in sorted(stages.values()):
            occupied+=max(hi-max(cursor,lo),0)
            cursor=max(cursor,hi)
        result["overlap_excess"]=sum(result[k] for k in STAGES)-occupied
        result["unassigned"]=result["elapsed"]-occupied
    return result

def distribution(series):
    values=sorted(v for v in series if v is not None)
    n=len(values)
    missing=len(series)-n
    result={"observed":n,"missing":missing}
    for p in (50,95):
        rank=ceil(p*len(series)/100)
        result["p"+str(p)]=values[ceil(p*n/100)-1] if n else None
        result["all_upper_p"+str(p)]=values[rank-1] if rank<=n else None
    return result

def analyze(rows):
    need(type(rows) is list and rows,"frame list")
    groups=defaultdict(list)
    seen=set()
    for row in rows:
        validate(row)
        identity=tuple(row[k] for k in ("evidence","session","frame"))
        need(identity not in seen,"duplicate frame")
        seen.add(identity)
        groups[tuple(row[k] for k in ("evidence","configuration","scene","clock"))].append(row)
    report=[]
    for keys,frames in sorted(groups.items()):
        times=[time_breakdown(r) for r in frames]
        report.append(dict(evidence=keys[0],configuration=keys[1],scene=keys[2],clock=keys[3],
                    n=len(frames),outcomes={k:sum(r["outcome"]==k for r in frames) for k in OUTCOMES},
                    ns={k:distribution([v[k] for v in times]) for k in times[0]},
                    resources={k:distribution([r[k] for r in frames]) for k in
                              ("temperature_C","power_mW","peak_bytes")},
                    peak_bytes=max((r["peak_bytes"] for r in frames if r["peak_bytes"] is not None),default=None),
                    hashes_present=sum(r["pixel_sha256"] is not None for r in frames)))
    return dict(schema="iq4.pipeline.v1",groups=report,hardware_accessed=False,
                note="Evidence labels supplied by caller. Upper bounds null when uncovered tail is not bounded. No pixel equivalence inferred.")

def unique(pairs):
    obj={}
    for key,value in pairs:
        need(key not in obj,"duplicate key")
        obj[key]=value
    return obj

def example():
    rows=[]
    for i in range(40):
        offset=i*5_000_000
        drop=i in (3,22,29)
        schedule=([0,3],[2,7],[4,10],[3,7],[9,13+i%3],[12,15])
        stages={k:[offset+t*1_000_000 for t in span] if not drop or k=="sensor" else None
                for k,span in zip(STAGES,schedule)}
        rows.append(dict(evidence="simulation",session="example",frame=i,configuration="mock",scene="fixed",
                         clock="demo_ns",start=offset,finish=None if drop else offset+16_000_000,
                         outcome="dropped" if drop else "complete",stages=stages,temperature_C=None,power_mW=None,
                         peak_bytes=None,pixel_sha256=None))
    return rows

if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    src=p.add_mutually_exclusive_group(required=True)
    src.add_argument("--input",type=Path)
    src.add_argument("--example",action="store_true")
    p.add_argument("--output",required=True,type=Path)
    args=p.parse_args()
    dest=args.output.resolve()
    data=example() if args.example else json.loads(args.input.read_bytes(),object_pairs_hook=unique)
    result=analyze(data)
    dest.mkdir(parents=True)
    if args.example: (dest/"input.json").write_text(json.dumps(data,indent=2)+"\n")
    (dest/"report.json").write_text(json.dumps(result,indent=2,allow_nan=False)+"\n")
    print(len(data),len(result["groups"]))
