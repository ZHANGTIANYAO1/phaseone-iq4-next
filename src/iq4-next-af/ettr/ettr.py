"""Read-only host diagnostics. A numeric hint exists only for pinned synthetic fixtures."""
import argparse
import math
from pathlib import Path
import sys
import numpy as np

HERE = Path(__file__).resolve().parent
sys.path[:0] = [str(HERE.parent), str(HERE.parent / "calibration")]
import simulate
import calibration as cal


P = cal.PHASES
WHITE = 65532
RESERVE_EV = 1/3


def require(ok, why):
    if not ok:
        raise ValueError(why)


def histograms(raw, active):
    require(raw.ndim == 2 and raw.dtype == np.dtype("<u2") and
            cal.rect(active, [0, 0, raw.shape[1], raw.shape[0]]), "invalid raw or active bounds")
    hist = np.zeros((4, 65536), dtype=np.int64)
    for i in range(4):
        phase = cal.phase_view(raw, active, i)
        for y in range(0, phase.shape[0], 128):
            hist[i] += np.bincount(phase[y:y+128].ravel(), minlength=65536)
    return hist


def summary(hist, black):
    count = int(hist.sum())
    cum = hist.cumsum()
    result = {"n": count, "mean_raw_dn": float(np.dot(hist, np.arange(65536)) / count),
              "max_dn": int(np.flatnonzero(hist)[-1]), "at_or_above_nominal_white": int(hist[WHITE:].sum()),
              "at_or_above_99pct_nominal_span": int(hist[math.ceil(black + .99*(WHITE-black)):].sum())}
    for k in (99, 999, 9999, 99999):
        result["p0_" + str(k) + "_dn"] = int(np.searchsorted(cum, count - count // (10 ** len(str(k)))))
    return result


def scan(path, size, active, black, sha, out):
    require(path.stat().st_size == 2*size[0]*size[1] and cal.digest(path) == sha, "RAW hash/size mismatch")
    raw = np.memmap(path, mode="r", dtype="<u2", shape=tuple(size[::-1]))
    hist = histograms(raw, active)
    require(cal.digest(path) == sha and hist.sum() == active[2]*active[3], "RAW changed or incomplete coverage")
    with out.open("xb") as fp:
        np.save(fp, hist, allow_pickle=False)
    return {"raw_sha256": sha, "size": size, "active_xywh": active, "pixels": int(hist.sum()),
            "black_tag21d": black, "nominal_white_dn": WHITE, "histogram": out.name,
            "histogram_sha256": cal.digest(out), "phases": {k: summary(h, black) for k, h in zip(P, hist)},
            "pooled": summary(hist.sum(axis=0), black)}


def decide(kind, phases, model, exposure, motion_ns):
    """Exposure is the bounded current duration (ns), not an EXIF request."""
    reasons = []
    result = {"status": "abstain", "reasons": reasons, "increase_ev": None, "target_ns": None,
              "actual_duration_bounds_ns": exposure, "motion_ceiling_ns": motion_ns}
    if kind != "simulation":
        reasons.append("real_capture_advice_disabled")
        if any(p.get("max_dn", 0) >= WHITE for p in phases.values()):
            reasons.append("nominal_white_reached")
    if not model:
        reasons.append("missing_matching_calibration")
    elif kind != "simulation" or model.get("evidence") != "simulation":
        reasons.append("ineligible_calibration")
    if not cal.interval(exposure) or exposure[0] <= 0:
        reasons.append("missing_or_invalid_optical_duration")
    if type(motion_ns) is not int or not 0 < motion_ns <= cal.MAX_NS:
        reasons.append("missing_or_invalid_motion_ceiling")
    if reasons:
        return result
    if set(phases) != set(P) or set(model.get("black", {})) != set(P):
        reasons.append("incomplete_phase_data")
        return result
    limits = {}
    for name in P:
        peak, black = phases[name].get("max_dn"), model["black"][name]
        if type(peak) is not int or not cal.number(black, 0, WHITE-1) or not black < peak < WHITE:
            reasons.append(name + ".clipped_or_no_signal")
            continue
        limits[name] = math.log2((WHITE-black)/(peak-black)) - RESERVE_EV
    if reasons:
        return result
    lo, hi = exposure
    peak_phase = min(limits, key=limits.get)
    ceiling = min(math.floor(lo * 2**limits[peak_phase]), motion_ns, hi * 2)
    result.update(phase_headroom_after_reserve_ev=limits, limiting_highlight_phase=peak_phase,
                  limiting_constraint="motion" if ceiling == motion_ns else ("step_cap" if ceiling == hi * 2 else "highlight"))
    # Round down both EV and duration. Recheck the integer-time bound.
    steps = min(3, math.floor(3*math.log2(max(1, ceiling)/hi)))
    if steps < 1 or math.floor(hi*2**(steps/3)) > ceiling:
        reasons.append("no_safe_third_stop")
        return result
    result.update(status="simulation_hint_only", increase_ev=steps/3, target_ns=math.floor(hi*2**(steps/3)))
    return result


def simulations(out, motion):
    manifest = simulate.generate(out / "synthetic")
    identity = cal.digest(manifest)
    stats = cal.analyze(manifest, out / "analysis")
    doc = cal.load(manifest)
    require(identity == cal.digest(manifest) and stats["all_inputs_unchanged"], "calibration changed")
    require(doc["evidence_class"] == stats["input_evidence"] == "simulation" and
            doc["layout"]["sensor_size"] == [128,128] and doc["code_domain"]["white_code"] == WHITE, "simulation domain")
    model = {"evidence": "simulation", "black": {f["phase"]: f["dark_mean_raw"]
             for f in stats["per_iso_temperature_phase_fits"] if f["iso"] == 50 and f["temperature_c"] == 20}}
    results = []
    for level, limit in [("flat04", motion), ("flat05", 80000000), ("flat03", 11000000), ("flat07", motion)]:
        pair = next(p for p in doc["pairs"] if p["iso"] == 50 and p["temperature_target_c"] == 20 and p["level_id"] == level)
        frame = pair["frames"][0]
        meta = manifest.parent / frame["metadata"]["path"]
        require(cal.digest(meta) == frame["metadata"]["sha256"], "metadata changed")
        m = cal.load(meta)
        require(m["exposure_kind"] == "simulation" and m["raw_sha256"] == frame["raw"]["sha256"], "wrong evidence")
        a, b = m["exposure_start_ns"], m["exposure_end_ns"]
        duration = [b[0]-a[1], b[1]-a[0]]
        data = scan(manifest.parent / frame["raw"]["path"], [128,128], doc["layout"]["active"],
                    doc["code_domain"]["black_tag21d"], m["raw_sha256"], out / (level + ".npy"))
        data.update(frame=m["frame_id"], evidence="simulation", decision=decide("simulation", data["phases"], model, duration, limit))
        results.append(data)
    return {"calibration_sha256": cal.digest(out / "analysis/statistics.json"), "model": model, "cases": results}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--sim-motion-ns", type=int, default=16000000)
    args = parser.parse_args()
    out = args.output.resolve()
    out.mkdir(parents=True, exist_ok=False)
    report = {"schema": "iq4af.ettr.v1", "execution": "host", "hardware_tested": False, "camera_commands": False,
              "implementation_sha256": cal.digest(__file__), "numpy": np.__version__, "phase_order": list(P),
              "reserve_ev": RESERVE_EV, "max_increase_ev": 1, "physical_white_proven": False,
              "simulation": simulations(out, args.sim_motion_ns)}
    cal.save(out / "report.json", report)
    print(out / "report.json")


if __name__ == "__main__":
    main()
