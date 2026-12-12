"""Offline AF timing analysis. No camera access; all times are caller supplied.

CSV timestamps are decimal integer nanoseconds in one clock per trial. Durations
use integer subtraction before conversion to milliseconds. Quantiles use the
nearest-rank rule, rank=ceil(p*n), and include their sample count.

Direction on non-motion events describes the trial condition. Direction on a
lens_move_start/end describes that segment (near/far or forward/reverse); only
explicit, consistently named segment directions can establish reversals.
status is optional: ok/success/unknown do not prove focus, while
failed/timeout/cancelled mark an unsuccessful focus attempt. A focus_confirm
event is a confirmation signal, not proof of image sharpness.

Optional frame_id may appear only on exposure_start. A nonempty ID is unique
across trials and labels that trial's exposure; it does not prove that a file
was captured at the supplied time. Ambiguous frame associations reject input.
"""

import argparse
import csv
import hashlib
import io
import json
import math
import re
from collections import defaultdict
from pathlib import Path


EVENTS = frozenset((
    "half_press", "af_start", "focus_confirm", "release", "exposure_start",
    "exposure_end", "preview_ready", "lens_move_start", "lens_move_end",
))
MOTION_EVENTS = frozenset(("lens_move_start", "lens_move_end"))
EVIDENCE_CLASSES = frozenset(("simulation", "host", "back"))
STATUSES = frozenset(("ok", "success", "failed", "timeout", "cancelled", "unknown"))
FAILED_STATUSES = frozenset(("failed", "timeout", "cancelled"))
REQUIRED_COLUMNS = frozenset(("trial_id", "event", "timestamp_ns", "clock_id", "evidence_class"))
MAX_TIMESTAMP_NS = (1 << 63) - 1
GROUP_FIELDS = ("evidence_class", "clock_id", "group_id", "lens_id", "hap_generation", "direction", "lux")
METRIC_PAIRS = {
    "first_focus_ms": ("half_press", "focus_confirm"),
    "af_to_focus_ms": ("af_start", "focus_confirm"),
    "focus_to_exposure_ms": ("focus_confirm", "exposure_start"),
    "shutter_lag_ms": ("release", "exposure_start"),
    "exposure_to_preview_ms": ("exposure_start", "preview_ready"),
}
DIRECTION_FAMILIES = {
    "near": "near_far", "far": "near_far",
    "forward": "forward_reverse", "reverse": "forward_reverse",
}


def _value(row, key):
    value = row.get(key, "")
    return "" if value is None else str(value).strip()


def _timestamp(value):
    if isinstance(value, bool):
        raise ValueError("timestamp_ns must be a nonnegative decimal integer")
    text = str(value).strip()
    if not re.fullmatch(r"[0-9]+", text):
        raise ValueError("timestamp_ns must be a nonnegative decimal integer")
    if len(text.lstrip("0")) > 19:
        raise ValueError("timestamp_ns exceeds signed 64-bit nanosecond range")
    timestamp = int(text)
    if timestamp > MAX_TIMESTAMP_NS:
        raise ValueError("timestamp_ns exceeds signed 64-bit nanosecond range")
    return timestamp


def _quantiles(values):
    values = sorted(values)
    if not values:
        return {"n": 0, "p50": None, "p95": None, "min": None, "max": None}
    def pick(fraction):
        return values[max(0, math.ceil(fraction * len(values)) - 1)]
    return {"n": len(values), "p50": pick(0.50), "p95": pick(0.95),
            "min": values[0], "max": values[-1]}


def _analyze_trial(trial_id, raw_rows):
    errors, warnings, parsed = [], [], []
    metadata = {}
    # Empty optional metadata may be inherited within a trial, but conflicting
    # nonempty metadata are invalid. Unknown conditions remain separate groups.
    for key in GROUP_FIELDS:
        source = raw_rows
        if key == "direction":
            source = [r for r in raw_rows if _value(r, "event") not in MOTION_EVENTS]
        values = sorted(set(_value(r, key) for r in source if _value(r, key)))
        metadata[key] = values[0] if len(values) == 1 else ("mixed" if values else "unknown")
        if len(values) > 1:
            errors.append("mixed_" + key)
    statuses = set()
    for index, row in enumerate(raw_rows):
        event = _value(row, "event")
        evidence = _value(row, "evidence_class")
        clock_id = _value(row, "clock_id")
        status = _value(row, "status")
        if event not in EVENTS:
            errors.append("unknown_event:" + (event or "empty"))
        if evidence not in EVIDENCE_CLASSES:
            errors.append("invalid_evidence_class")
        if not clock_id:
            errors.append("missing_clock_id")
        if status:
            if status not in STATUSES:
                errors.append("invalid_status:" + status)
            statuses.add(status)
        try:
            timestamp_ns = _timestamp(row.get("timestamp_ns", ""))
        except ValueError:
            errors.append("invalid_timestamp_ns:row_" + str(index + 1))
            continue
        parsed.append({"event": event, "timestamp_ns": timestamp_ns,
                       "direction": _value(row, "direction"), "row": index})
    by_event = defaultdict(list)
    for row in parsed:
        if row["event"] in EVENTS:
            by_event[row["event"]].append(row)
    for event, records in by_event.items():
        if event not in MOTION_EVENTS and len(records) > 1:
            errors.append("duplicate_event:" + event)
    single = {event: records[0]["timestamp_ns"] for event, records in by_event.items()
              if event not in MOTION_EVENTS and len(records) == 1}
    # CSV row order has no meaning; independently timestamped events may arrive
    # asynchronously. Validate causal event order rather than input order.
    ordered = ("half_press", "af_start", "focus_confirm", "exposure_start", "exposure_end", "preview_ready")
    for i, first in enumerate(ordered):
        for second in ordered[i + 1:]:
            if first in single and second in single and single[first] > single[second]:
                errors.append("event_order:" + first + ">" + second)
    for first, second in (("half_press", "release"), ("release", "exposure_start"),
                          ("release", "exposure_end"), ("release", "preview_ready")):
        if first in single and second in single and single[first] > single[second]:
            errors.append("event_order:" + first + ">" + second)

    moves, active = [], None
    motion_rows = [r for r in parsed if r["event"] in MOTION_EVENTS]
    # At an exact boundary, end the active move before starting the next one,
    # independent of CSV row order. A same-timestamp isolated start/end pair is
    # unpaired/invalid: it cannot establish a positive-length movement.
    edge_counts = defaultdict(lambda: defaultdict(int))
    for row in motion_rows:
        edge_counts[row["timestamp_ns"]][row["event"]] += 1
    for counts in edge_counts.values():
        if any(count > 1 for count in counts.values()):
            errors.append("ambiguous_simultaneous_motion_edges")
    motion_rows.sort(key=lambda r: (r["timestamp_ns"], 0 if r["event"] == "lens_move_end" else 1, r["row"]))
    for row in motion_rows:
        if row["event"] == "lens_move_start":
            if active is not None:
                errors.append("overlapping_lens_moves")
            else:
                active = row
        else:
            if active is None:
                errors.append("unpaired_lens_move_end")
                continue
            direction = active["direction"] or row["direction"]
            if active["direction"] and row["direction"] and active["direction"] != row["direction"]:
                errors.append("lens_move_direction_conflict")
            if direction and direction not in DIRECTION_FAMILIES:
                errors.append("invalid_lens_move_direction:" + direction)
            moves.append({"start_ns": active["timestamp_ns"], "end_ns": row["timestamp_ns"],
                          "duration_ns": row["timestamp_ns"] - active["timestamp_ns"],
                          "direction": direction or None})
            active = None
    if active is not None:
        errors.append("unpaired_lens_move_start")
    af_window_start = single.get("af_start", single.get("half_press"))
    af_window_end = single.get("focus_confirm")
    for move in moves:
        if af_window_start is not None and move["start_ns"] < af_window_start:
            errors.append("lens_move_before_af_window")
        if af_window_end is not None and move["end_ns"] > af_window_end:
            errors.append("lens_move_after_focus_confirm")
    if moves and af_window_start is None:
        warnings.append("af_window_start_unknown")
    if moves and af_window_end is None:
        warnings.append("af_window_end_unknown_without_unique_focus_confirm")
    direction_families = set(DIRECTION_FAMILIES.get(m["direction"]) for m in moves if m["direction"])
    directions_complete = bool(moves) and all(m["direction"] in DIRECTION_FAMILIES for m in moves)
    if len(direction_families) > 1:
        warnings.append("mixed_lens_direction_naming")
        directions_complete = False
    reversals = None
    if directions_complete:
        reversals = sum(moves[i]["direction"] != moves[i - 1]["direction"] for i in range(1, len(moves)))
    elif moves:
        warnings.append("search_reversals_unknown_without_complete_explicit_directions")

    explicit_failure = bool(statuses & FAILED_STATUSES)
    unique_focus = "focus_confirm" in single
    if unique_focus and explicit_failure:
        errors.append("status_focus_conflict")
    if not unique_focus:
        warnings.append("missing_unique_focus_confirm")
    if "half_press" not in single:
        warnings.append("missing_unique_half_press")
    errors = sorted(set(errors))
    valid = not errors
    confirmed = valid and unique_focus and not explicit_failure
    outcome = "invalid" if not valid else ("confirmed" if confirmed else ("failed" if explicit_failure else "unconfirmed"))
    metrics = {}
    metric_missing = {}
    for metric, (first, second) in METRIC_PAIRS.items():
        if not valid:
            metrics[metric] = None
            metric_missing[metric] = "invalid_trial"
        elif first not in single or second not in single:
            metrics[metric] = None
            metric_missing[metric] = "missing_endpoint"
        else:
            metrics[metric] = (single[second] - single[first]) / 1_000_000.0
    metrics["lens_motion_total_ms"] = sum(m["duration_ns"] for m in moves) / 1_000_000.0 if valid and moves else None
    metrics["lens_move_count"] = len(moves) if valid and moves else None
    metrics["search_reversals"] = reversals if valid else None
    if not moves:
        metric_missing["lens_motion_total_ms"] = "no_recorded_lens_moves"
        metric_missing["lens_move_count"] = "no_recorded_lens_moves_does_not_prove_no_movement"
        metric_missing["search_reversals"] = "no_recorded_lens_moves"
    elif reversals is None:
        metric_missing["search_reversals"] = "missing_or_incompatible_direction"
    exposure_rows = [r for r in raw_rows if _value(r, "event") == "exposure_start"]
    exposure_frame_id = (_value(exposure_rows[0], "frame_id") or None) if len(exposure_rows) == 1 else None
    return {
        "trial_id": trial_id, "conditions": metadata, "valid": valid,
        "exposure_frame_id": exposure_frame_id,
        "focus_outcome": outcome, "focus_confirmed": confirmed,
        "errors": errors, "warnings": sorted(set(warnings)),
        "statuses": sorted(statuses), "event_count": len(raw_rows),
        "timestamps_ns": single, "metrics": metrics, "metric_missing": metric_missing,
        "lens_moves": moves,
    }


def analyze_events(rows):
    """Analyze event dictionaries. Malformed records remain invalid trials.

    A record with no trial_id cannot be safely assigned and raises ValueError.
    Empty input is rejected. Simulated/host/back intervals are never pooled.
    """
    grouped = defaultdict(list)
    frame_trials = {}
    for row in rows:
        trial_id = _value(row, "trial_id")
        if not trial_id:
            raise ValueError("every event requires a nonempty trial_id")
        frame_id = _value(row, "frame_id")
        if frame_id:
            if _value(row, "event") != "exposure_start":
                raise ValueError("nonempty frame_id is allowed only on exposure_start")
            if frame_id in frame_trials and frame_trials[frame_id] != trial_id:
                raise ValueError("frame_id reused across trials: " + frame_id)
            frame_trials[frame_id] = trial_id
        grouped[trial_id].append(row)
    if not grouped:
        raise ValueError("event input is empty")
    trials = [_analyze_trial(key, grouped[key]) for key in sorted(grouped)]
    condition_groups = defaultdict(list)
    for trial in trials:
        key = tuple(trial["conditions"][field] for field in GROUP_FIELDS)
        # Unknown lens/HAP/light/direction cannot establish comparable trials.
        # Keep them singly rather than infer that blank labels are equal facts.
        unknown_conditions = any(trial["conditions"][field] in ("unknown", "mixed")
                                 for field in ("lens_id", "hap_generation", "direction", "lux"))
        key += (trial["trial_id"] if unknown_conditions else "",)
        condition_groups[key].append(trial)
    summaries = []
    metric_names = tuple(METRIC_PAIRS) + ("lens_motion_total_ms", "lens_move_count", "search_reversals")
    for key, members in sorted(condition_groups.items()):
        confirmed = sum(t["focus_confirmed"] for t in members)
        summaries.append({
            "conditions": dict(zip(GROUP_FIELDS, key)), "n_trials": len(members),
            "pooling_scope": "single_trial_unknown_conditions" if key[-1] else "matching_declared_conditions",
            "trial_ids": [t["trial_id"] for t in members],
            "n_valid": sum(t["valid"] for t in members),
            "n_invalid": sum(not t["valid"] for t in members),
            "n_focus_confirmed": confirmed,
            "n_not_confirmed": len(members) - confirmed,
            "n_explicit_failures": sum(t["focus_outcome"] == "failed" for t in members),
            "focus_confirmation_fraction_all_trials": confirmed / len(members),
            "metrics": {name: _quantiles([t["metrics"][name] for t in members if t["metrics"][name] is not None])
                        for name in metric_names},
        })
    evidence = sorted(set(t["conditions"]["evidence_class"] for t in trials))
    return {
        "schema": "iq4-next-af.latency.v1", "analysis_kind": "offline_supplied_event_timestamps",
        "quantile_method": "nearest_rank: sorted[ceil(p*n)-1]",
        "timestamp_unit": "integer_nanoseconds", "duration_unit": "milliseconds",
        "n_trials": len(trials), "n_events": sum(len(r) for r in grouped.values()),
        "evidence_classes": evidence,
        "physical_hardware_tested": False,
        "evidence_note": "Evidence labels are supplied by the caller, not verified by this tool. Offline analysis never establishes camera execution, HAP latency, image focus accuracy, or shutter timing by itself.",
        "denominator_note": "Counts include every trial_id present in the log, including missing-focus and invalid trials. Entirely unlogged attempts cannot be counted.",
        "grouping_fields": list(GROUP_FIELDS), "groups": summaries, "trials": trials,
    }


def analyze_event_csv(path):
    source = Path(path).read_bytes()
    with io.StringIO(source.decode("utf-8-sig"), newline="") as stream:
        reader = csv.DictReader(stream)
        if len(reader.fieldnames or []) != len(set(reader.fieldnames or [])):
            raise ValueError("duplicate CSV columns")
        if not REQUIRED_COLUMNS <= set(reader.fieldnames or []):
            raise ValueError("missing CSV columns: " + ", ".join(sorted(REQUIRED_COLUMNS - set(reader.fieldnames or []))))
        rows = list(reader)
        if any(None in row for row in rows):
            raise ValueError("CSV row has more fields than header")
    result = analyze_events(rows)
    result["input_path"] = str(Path(path).resolve())
    result["input_sha256"] = hashlib.sha256(source).hexdigest()
    return result


def main(argv=None):
    parser = argparse.ArgumentParser(description="离线分析 XF 对焦事件；不连接相机。输出默认拒绝覆盖。")
    parser.add_argument("--input", required=True, help="CSV event file; integer timestamp_ns")
    parser.add_argument("--output", required=True, help="new JSON output path")
    args = parser.parse_args(argv)
    try:
        result = analyze_event_csv(args.input)
        encoded = json.dumps(result, ensure_ascii=False, indent=2, allow_nan=False) + "\n"
        with Path(args.output).open("x", encoding="utf-8") as stream:
            stream.write(encoded)
    except (OSError, ValueError) as exc:
        parser.exit(2, "error: " + str(exc) + "\n")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
