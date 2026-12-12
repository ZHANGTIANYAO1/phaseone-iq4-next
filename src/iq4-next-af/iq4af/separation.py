"""Check whether an image threshold distinguishes known off-target positions."""
from collections import Counter, defaultdict


def repeat_check(checks, tolerance):
    """Conservative consensus across repeated brackets of the same setup."""
    issues = []
    if len(checks) < 2:
        issues.append("no_independent_repeat")
    if any(not c["eligible"] for c in checks):
        issues.append("unresolved_bracket")
    if any(c["sample_positions"] != checks[0]["sample_positions"] for c in checks):
        issues.append("different_sampling_grid")
    peaks = [c["peak"] for c in checks if c["peak"] is not None]
    spread = max(peaks)-min(peaks) if peaks else None
    if spread is not None and spread > tolerance:
        issues.append("inconsistent_peak_positions")
    return dict(eligible=not issues, reasons=issues, n=len(checks), peak_range=spread)


def audit(sequence, scored_rows, image_ratio):
    """Do not train the threshold on AF trials. Evaluate only bracket points.

    Raw photometric acceptance is retained even when it is not discriminating.
    This empirical check is limited to tested offsets in the reference sweep.
    """
    if not 0 < image_ratio <= 1:
        raise ValueError("image ratio must be in (0,1]")
    tolerance = sequence["position_tolerance"]
    rows = {r["frame_id"]: r for r in scored_rows}
    sweeps = {}
    groups = defaultdict(list)
    for s in sequence["bracket_sweeps"]:
        info = dict(eligible=False, reason="reference_ineligible", side_counts=[0, 0],
                    outside_window_hits=[], max_outside_ratio=None, peak=s["reference_position"],
                    sample_positions=[float(rows[f]["position"]) if rows[f]["position"] not in (None, "")
                                      else None for f in s["frame_ids"]])
        sweeps[s["sweep_id"]] = info
        group = tuple(s[k] for k in ("evidence_class", "group_id", "lens_id", "direction", "aperture", "lux"))
        groups[group + ("" if s["group_id"] else s["sweep_id"],)].append(s["sweep_id"])
        if not s["reference_eligible"]:
            continue
        peak = s["discrete_peak"]
        ratios = []
        for frame in s["frame_ids"]:
            row = rows[frame]
            delta = float(row["position"]) - peak["position"]
            if abs(delta) <= tolerance:
                continue
            info["side_counts"][int(delta > 0)] += 1
            ratio = float(row["score"])/peak["score"]
            ratios.append(ratio)
            if ratio >= image_ratio:
                info["outside_window_hits"].append(dict(frame_id=frame, offset=delta, ratio=ratio))
        info["max_outside_ratio"] = max(ratios, default=None)
        if info["outside_window_hits"]:
            info["reason"] = "off_target_reference_also_passes"
        elif not all(info["side_counts"]):
            info["reason"] = "missing_off_target_side"
        else:
            info.update(eligible=True, reason=None)

    repetitions = {}
    for ids in groups.values():
        check = repeat_check([sweeps[i] for i in ids], tolerance)
        for i in ids:
            repetitions[i] = dict(check, sweep_ids=ids)
    results = []
    for af in sequence["af_results"]:
        ref = sweeps.get(af["reference_sweep_id"])
        status = "unknown"
        reason = af["reason"]
        if af["valid"] and ref:
            reason = ref["reason"]
            if ref["eligible"]:
                ratio = af["score"]/af["reference_peak_score"]
                status = "above" if ratio >= image_ratio else "below"
        sid = af["reference_sweep_id"]
        resolved = status if sid in repetitions and repetitions[sid]["eligible"] else "unknown"
        results.append(dict(frame_id=af["frame_id"], trial_id=af["trial_id"], repeated_result=resolved,
                            reference_sweep_id=sid, result=status, reason=reason))
    return dict(image_ratio=image_ratio, position_tolerance=tolerance,
                scope="Sampled bracket points only. Neither an estimate of position nor a focus guarantee.",
                references=sweeps, repeats=repetitions, trials=results,
                repeated_counts=dict(Counter(r["repeated_result"] for r in results)),
                counts=dict(Counter(r["result"] for r in results)))
