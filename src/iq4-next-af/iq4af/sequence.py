"""Conservative offline focus-sweep validation; no camera or lens operations.

Position values are caller supplied units.  ``near_to_far`` requires increasing
position and ``far_to_near`` requires decreasing position.  A reference is an
independent, complete bracket with a unique interior sampled maximum.  The
optional fitted maximum is descriptive and is never substituted for a sample.
"""

import argparse
import csv
import json
import math
from pathlib import Path
import statistics
import sys


REQUIRED_FIELDS = (
    "sequence_id", "frame_id", "position", "score", "valid", "direction",
    "trial_id", "role", "reference_sequence_id", "evidence_class",
)
META_FIELDS = ("group_id", "lens_id", "aperture", "lux")
DIRECTIONS = ("near_to_far", "far_to_near")
EVIDENCE_CLASSES = ("simulation", "host", "back")
MIN_PEAK_MARGIN_FRACTION = 0.01
COMPETING_PEAK_RATIO = 0.95


def _string(value):
    return "" if value is None else str(value).strip()


def _finite(value, name, row_number, allow_empty=False):
    if _string(value) == "" and allow_empty:
        return None
    if isinstance(value, bool):
        raise ValueError("row %d: %s must be a finite number" % (row_number, name))
    try:
        number = float(value)
    except (TypeError, ValueError):
        raise ValueError("row %d: %s must be a finite number" % (row_number, name))
    if not math.isfinite(number):
        raise ValueError("row %d: %s must be finite" % (row_number, name))
    return number


def _boolean(value, row_number):
    if isinstance(value, bool):
        return value
    if isinstance(value, str) and value.strip().lower() in ("true", "false", "1", "0"):
        return value.strip().lower() in ("true", "1")
    raise ValueError("row %d: valid must be true/false or 1/0" % row_number)


def _parse_rows(rows):
    parsed = []
    frame_ids = set()
    for row_number, row in enumerate(rows, 2):
        if not isinstance(row, dict):
            raise ValueError("row %d: expected a mapping" % row_number)
        missing = [key for key in REQUIRED_FIELDS if key not in row]
        if missing:
            raise ValueError("row %d: missing fields %s" % (row_number, ", ".join(missing)))
        if None in row or any(value is None for key, value in row.items() if key in REQUIRED_FIELDS):
            # API callers may use None only for optional position/score cells.
            if None in row or any(row[key] is None for key in REQUIRED_FIELDS if key not in ("position", "score")):
                raise ValueError("row %d: malformed or incomplete CSV row" % row_number)
        item = {key: _string(row.get(key)) for key in REQUIRED_FIELDS + META_FIELDS}
        for key in ("sequence_id", "frame_id", "trial_id"):
            if not item[key]:
                raise ValueError("row %d: %s is required" % (row_number, key))
        if item["frame_id"] in frame_ids:
            raise ValueError("row %d: duplicate frame_id %s" % (row_number, item["frame_id"]))
        frame_ids.add(item["frame_id"])
        if item["role"] not in ("bracket", "af"):
            raise ValueError("row %d: role must be bracket or af" % row_number)
        if item["direction"] not in DIRECTIONS:
            raise ValueError("row %d: direction must be near_to_far or far_to_near" % row_number)
        if item["evidence_class"] not in EVIDENCE_CLASSES:
            raise ValueError("row %d: unsupported evidence_class" % row_number)
        item["valid"] = _boolean(row["valid"], row_number)
        item["position"] = _finite(row["position"], "position", row_number,
                                     allow_empty=item["role"] == "af" or not item["valid"])
        item["score"] = _finite(row["score"], "score", row_number,
                                  allow_empty=not item["valid"])
        if item["score"] is not None and item["score"] < 0:
            raise ValueError("row %d: score must be nonnegative" % row_number)
        item["invalid_reason"] = _string(row.get("invalid_reason", row.get("reason", "")))
        item["row_number"] = row_number
        parsed.append(item)
    if not parsed:
        raise ValueError("input has no frames")
    return parsed


def _metadata(row):
    return {key: row[key] for key in ("evidence_class",) + META_FIELDS}


def _compatible(left, right):
    return all(left[key] == right[key] for key in ("evidence_class",) + META_FIELDS)


def _summary(values):
    if not values:
        return {"count": 0, "mean": None, "median": None, "min": None, "max": None,
                "range": None, "sample_stddev": None}
    def finite_or_none(value):
        return value if math.isfinite(value) else None
    try:
        deviation = statistics.stdev(values) if len(values) > 1 else None
    except (OverflowError, ValueError):
        deviation = None
    return {"count": len(values), "mean": finite_or_none(statistics.mean(values)),
            "median": finite_or_none(statistics.median(values)), "min": min(values), "max": max(values),
            "range": finite_or_none(max(values) - min(values)),
            "sample_stddev": finite_or_none(deviation) if deviation is not None else None}


def _parabolic_peak(left, center, right):
    """Return a finite, concave vertex strictly inside its two neighbours."""
    u = left["position"] - center["position"]
    v = right["position"] - center["position"]
    try:
        slope_left = (left["score"] - center["score"]) / u
        slope_right = (right["score"] - center["score"]) / v
        a = (slope_left - slope_right) / (u - v)
        b = slope_right - a * v
        vertex = center["position"] - 0.5 * (b / a)
    except (ZeroDivisionError, OverflowError):
        return None
    if (not all(math.isfinite(value) for value in (a, b, vertex)) or a >= 0 or
            not left["position"] < vertex < right["position"]):
        return None
    return vertex


def _analyze_bracket(sweep_rows, ordinal):
    first = sweep_rows[0]
    result = {"sweep_id": "bracket-%04d" % ordinal,
              "sequence_id": first["sequence_id"], "trial_id": first["trial_id"],
              "direction": first["direction"], "frame_count": len(sweep_rows),
              "frame_ids": [row["frame_id"] for row in sweep_rows],
              "reference_eligible": False, "issues": [], "discrete_peak": None,
              "peak_margin_fraction": None, "competing_local_peaks": [],
              "interpolated_position": None, "reference_position": None,
              "reference_position_method": "observed_discrete_peak", **_metadata(first)}
    issues = result["issues"]
    if any(not _compatible(first, row) for row in sweep_rows):
        issues.append("inconsistent_metadata")
    invalid = [{"frame_id": row["frame_id"],
                "reason": row["invalid_reason"] or "input_marked_invalid"}
               for row in sweep_rows if not row["valid"]]
    result["invalid_frames"] = invalid
    if invalid:
        issues.append("invalid_frames")
    if len(sweep_rows) < 3:
        issues.append("fewer_than_three_frames")
    positions = [row["position"] for row in sweep_rows]
    if any(position is None for position in positions):
        issues.append("missing_bracket_position")
    else:
        if len(set(positions)) != len(positions):
            issues.append("duplicate_positions")
        delta = [right - left for left, right in zip(positions, positions[1:])]
        if any(not math.isfinite(value) for value in delta):
            issues.append("position_difference_overflow")
        elif ((first["direction"] == "near_to_far" and any(value <= 0 for value in delta)) or
              (first["direction"] == "far_to_near" and any(value >= 0 for value in delta))):
            issues.append("nonmonotonic_or_direction_mismatch")
    scored = [row for row in sweep_rows if row["valid"] and row["score"] is not None]
    if not scored:
        issues.append("no_valid_scores")
        return result
    best = max(scored, key=lambda row: row["score"])
    result["discrete_peak"] = {key: best[key] for key in ("frame_id", "position", "score")}
    scores = [row["score"] for row in scored]
    epsilon = max(max(abs(value) for value in scores) * 1e-9, 1e-15)
    if max(scores) - min(scores) <= epsilon:
        issues.append("flat_scores")
    elif sum(abs(row["score"] - best["score"]) <= epsilon for row in scored) != 1:
        issues.append("ambiguous_maximum")
    if len(scores) > 1 and best["score"] > 0:
        runner_up = sorted(scores, reverse=True)[1]
        result["peak_margin_fraction"] = (best["score"] - runner_up) / best["score"]
        if result["peak_margin_fraction"] + 1e-12 < MIN_PEAK_MARGIN_FRACTION:
            issues.append("insufficient_peak_margin")
    if best["position"] is not None:
        ordered = sorted([row for row in sweep_rows if row["position"] is not None],
                         key=lambda row: row["position"])
        best_index = next(index for index, row in enumerate(ordered) if row["frame_id"] == best["frame_id"])
        for index in range(1, len(ordered) - 1):
            candidate = ordered[index]
            left, right = ordered[index - 1], ordered[index + 1]
            if (candidate["frame_id"] != best["frame_id"] and candidate["valid"] and
                    left["valid"] and right["valid"] and best["score"] > 0 and
                    candidate["score"] >= left["score"] and candidate["score"] >= right["score"] and
                    (candidate["score"] > left["score"] or candidate["score"] > right["score"]) and
                    candidate["score"] / best["score"] + 1e-12 >= COMPETING_PEAK_RATIO):
                result["competing_local_peaks"].append({key: candidate[key] for key in ("frame_id", "position", "score")})
        if result["competing_local_peaks"]:
            issues.append("competing_local_maximum")
        if best_index == 0 or best_index == len(ordered) - 1:
            issues.append("boundary_maximum")
        if not issues:
            result["reference_eligible"] = True
            result["reference_position"] = best["position"]
            result["interpolated_position"] = _parabolic_peak(
                ordered[best_index - 1], ordered[best_index], ordered[best_index + 1])
    return result


def _reference_for(row, sweeps):
    if not row["reference_sequence_id"]:
        return None, "missing_reference_sequence_id"
    if row["sequence_id"] == row["reference_sequence_id"]:
        return None, "reference_is_not_independent"
    named = [sweep for sweep in sweeps if sweep["sequence_id"] == row["reference_sequence_id"]]
    if not named:
        return None, "reference_not_found"
    compatible = [sweep for sweep in named if _compatible(row, sweep)]
    if not compatible:
        return None, "reference_metadata_or_evidence_mismatch"
    compatible = [sweep for sweep in compatible if sweep["direction"] == row["direction"]]
    if not compatible:
        return None, "reference_direction_mismatch"
    if len(compatible) > 1:
        same_trial = [sweep for sweep in compatible if sweep["trial_id"] == row["trial_id"]]
        if same_trial:
            compatible = same_trial
    if len(compatible) != 1:
        return None, "ambiguous_reference"
    selected = compatible[0]
    if not selected["reference_eligible"]:
        return selected, "reference_ineligible"
    return selected, None


def _analyze_af(row, sweeps, tolerance):
    reference, reason = _reference_for(row, sweeps)
    result = {key: row[key] for key in ("sequence_id", "frame_id", "position", "score",
                                       "valid", "direction", "trial_id", "reference_sequence_id")}
    result.update(_metadata(row))
    result.update({"reference_sweep_id": reference["sweep_id"] if reference else None,
                   "reference_peak_score": (reference["discrete_peak"]["score"]
                                            if reference and reference["discrete_peak"] else None),
                   "reference_position": reference["reference_position"] if reference else None,
                   "position_error": None, "absolute_position_error": None,
                   "status": "unknown", "reason": reason})
    if not row["valid"]:
        result["reason"] = "invalid_af_frame"
        result["invalid_reason"] = row["invalid_reason"] or "input_marked_invalid"
    elif reason is None:
        if row["position"] is None:
            result["reason"] = "missing_af_position"
        else:
            error = row["position"] - reference["reference_position"]
            if not math.isfinite(error):
                result["reason"] = "position_difference_overflow"
            else:
                result["position_error"] = error
                result["absolute_position_error"] = abs(error)
                result["status"] = "hit" if abs(error) <= tolerance else "miss"
    return result


def _group_key(row):
    # Without an explicit group, no repeatability pooling across sequences.
    return tuple(row[key] for key in ("evidence_class",) + META_FIELDS) + (
        "" if row["group_id"] else row["sequence_id"],)


def _repeatability(sweeps):
    grouped = {}
    for sweep in sweeps:
        grouped.setdefault(_group_key(sweep), []).append(sweep)
    output = []
    for members in grouped.values():
        item = {**_metadata(members[0]), "sequence_ids": sorted({member["sequence_id"] for member in members}),
                "eligible_sweeps": sum(member["reference_eligible"] for member in members),
                "excluded_sweeps": sum(not member["reference_eligible"] for member in members),
                "directions": {}, "paired_hysteresis": None}
        for direction in DIRECTIONS:
            values = [member["reference_position"] for member in members
                      if member["reference_eligible"] and member["direction"] == direction]
            item["directions"][direction] = _summary(values)
        pairs = {}
        for member in members:
            if member["reference_eligible"]:
                pairs.setdefault(member["trial_id"], {}).setdefault(member["direction"], []).append(member)
        differences = []
        pair_details = []
        ambiguous_trials = []
        for trial_id, directions in pairs.items():
            if any(len(values) != 1 for values in directions.values()):
                ambiguous_trials.append(trial_id)
            elif all(direction in directions for direction in DIRECTIONS):
                forward = directions["near_to_far"][0]
                reverse = directions["far_to_near"][0]
                delta = forward["reference_position"] - reverse["reference_position"]
                if math.isfinite(delta):
                    differences.append(delta)
                    pair_details.append({"trial_id": trial_id,
                                         "near_to_far_sweep_id": forward["sweep_id"],
                                         "far_to_near_sweep_id": reverse["sweep_id"],
                                         "position_difference": delta})
        item["paired_hysteresis"] = {"definition": "near_to_far minus far_to_near sampled peak position",
                                     "summary": _summary(differences), "pairs": pair_details,
                                     "ambiguous_trial_ids": sorted(ambiguous_trials)}
        output.append(item)
    return output


def _af_summaries(results):
    groups = {}
    for result in results:
        groups.setdefault(_group_key(result) + (result["direction"],), []).append(result)
    summaries = []
    for members in groups.values():
        counts = {status: sum(member["status"] == status for member in members)
                  for status in ("hit", "miss", "unknown")}
        summaries.append({**_metadata(members[0]),
                          "direction": members[0]["direction"],
                          "sequence_ids": sorted({member["sequence_id"] for member in members}),
                          "af_frames_total": len(members), **counts,
                          "hit_fraction_all_af_frames": counts["hit"] / float(len(members)),
                          "position_error": _summary([member["position_error"] for member in members
                                                       if member["position_error"] is not None])})
    return summaries


def analyze_rows(rows, position_tolerance=1.0):
    """Validate scored rows and compare AF positions against independent brackets.

    ``valid`` accepts booleans or CSV true/false/1/0 strings.  Invalid frames may
    omit scores and positions.  Valid AF frames may omit positions: they remain
    in the denominator with an unknown position hit and retain image scores.
    Every nonempty numeric field must be finite.  Missing/invalid references
    cannot become hits.  Metadata strings compare exactly after stripping.
    """
    if isinstance(position_tolerance, bool):
        raise ValueError("position_tolerance must be a finite nonnegative number")
    try:
        tolerance = float(position_tolerance)
    except (TypeError, ValueError):
        raise ValueError("position_tolerance must be a finite nonnegative number")
    if not math.isfinite(tolerance) or tolerance < 0:
        raise ValueError("position_tolerance must be a finite nonnegative number")
    parsed = _parse_rows(rows)
    grouped = {}
    for row in parsed:
        if row["role"] == "bracket":
            key = (row["sequence_id"], row["trial_id"], row["direction"])
            grouped.setdefault(key, []).append(row)
    sweeps = [_analyze_bracket(members, index) for index, members in enumerate(grouped.values(), 1)]
    af_results = [_analyze_af(row, sweeps, tolerance) for row in parsed if row["role"] == "af"]
    return {
        "schema_version": "iq4af.sequence.v1",
        "acquisition_performed": False,
        "evidence_classes": sorted({row["evidence_class"] for row in parsed}),
        "position_units": "caller_supplied_position_units",
        "position_tolerance": tolerance,
        "reference_policy": "independent complete monotonic bracket; unique interior sampled peak",
        "interpolation_policy": "concave three-point nonuniform fit; descriptive only, never used for hits",
        "ambiguity_policy": {"minimum_sampled_peak_margin_fraction": MIN_PEAK_MARGIN_FRACTION,
                             "competing_interior_local_peak_ratio": COMPETING_PEAK_RATIO},
        "counts": {"frames": len(parsed), "bracket_frames": sum(row["role"] == "bracket" for row in parsed),
                   "bracket_sweeps": len(sweeps), "eligible_references": sum(sweep["reference_eligible"] for sweep in sweeps),
                   "af_frames": len(af_results),
                   "af_hits": sum(result["status"] == "hit" for result in af_results),
                   "af_misses": sum(result["status"] == "miss" for result in af_results),
                   "af_unknown": sum(result["status"] == "unknown" for result in af_results)},
        "bracket_sweeps": sweeps,
        "af_results": af_results,
        "af_summary": _af_summaries(af_results),
        "repeatability": _repeatability(sweeps),
        "limitations": [
            "Input evidence labels and calibration provenance are not independently authenticated.",
            "Position hit rate uses caller units and tolerance; it is not physical AF accuracy.",
            "A sampled maximum does not prove the optical optimum lies at that position.",
            "Noise, motion, lighting, texture and exposure must be controlled before comparing scores.",
            "No HAP generation, lens travel, timing, camera control or hardware limit is inferred.",
        ],
    }


def analyze_sequence_csv(path, position_tolerance=1.0):
    with Path(path).open("r", encoding="utf-8-sig", newline="") as handle:
        reader = csv.DictReader(handle)
        headers = reader.fieldnames
        if headers is None or len(set(headers)) != len(headers):
            raise ValueError("CSV needs unique column headers")
        if any(key not in headers for key in REQUIRED_FIELDS):
            raise ValueError("CSV missing required columns")
        rows = list(reader)
        if any(None in row or any(row.get(key) is None for key in headers) for row in rows):
            raise ValueError("CSV contains an incomplete row or extra fields")
    return analyze_rows(rows, position_tolerance=position_tolerance)


def main(argv=None):
    parser = argparse.ArgumentParser(description="Offline independent focus-bracket validation (no camera I/O)")
    parser.add_argument("--input", required=True, help="scored CSV")
    parser.add_argument("--output", required=True, help="new JSON file; existing files are never overwritten")
    parser.add_argument("--position-tolerance", type=float, default=1.0, help="hit tolerance in caller position units")
    args = parser.parse_args(argv)
    try:
        report = analyze_sequence_csv(args.input, args.position_tolerance)
        serialized = json.dumps(report, ensure_ascii=False, indent=2, allow_nan=False) + "\n"
        with Path(args.output).open("x", encoding="utf-8") as handle:
            handle.write(serialized)
    except (ValueError, OSError) as error:
        print("sequence: %s" % error, file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
