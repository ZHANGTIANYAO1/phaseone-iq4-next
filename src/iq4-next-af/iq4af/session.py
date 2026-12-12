"""Join captured planes, independent sweeps and optional event records."""
import csv
import hashlib
import json
import math
from collections import defaultdict
from pathlib import Path
from statistics import median

from .latency import analyze_event_csv
from .sequence import META_FIELDS, REQUIRED_FIELDS, analyze_rows
from .separation import audit
from .sharpness import digest, load_profile, moments, score_file, score_roi

FRAME_FIELDS = tuple(k for k in REQUIRED_FIELDS if k not in ("valid", "score")) + META_FIELDS + ("path",)
CONDITIONS = ("evidence_class", "direction") + META_FIELDS


def write_json(path, obj):
    text = json.dumps(obj, indent=2, ensure_ascii=False, allow_nan=False)
    with Path(path).open("x", encoding="utf-8") as f:
        f.write(text+"\n")


def read_frames(path):
    with Path(path).open(encoding="utf-8-sig", newline="") as stream:
        reader = csv.DictReader(stream)
        fields = reader.fieldnames or []
        if len(fields) != len(set(fields)) or set(fields) != set(FRAME_FIELDS):
            raise ValueError("expected unique manifest fields " + ",".join(FRAME_FIELDS))
        rows = []
        seen = set()
        for row in reader:
            if None in row or None in row.values():
                raise ValueError("incomplete manifest row or extra cells")
            item = {k: v.strip() for k, v in row.items()}
            if not item["group_id"]:
                raise ValueError("group_id must identify a fixed capture setup")
            if item["role"] == "af":
                if item["trial_id"] in seen:
                    raise ValueError("only one AF result per trial_id allowed")
                seen.add(item["trial_id"])
            rows.append(item)
    # Structural checks before file I/O. Missing/failed exposures can have empty positions.
    analyze_rows([dict(r, score="", valid=False) for r in rows])
    return rows


def _ref_key(row):
    seq = row["sequence_id"] if row["role"] == "bracket" else row["reference_sequence_id"]
    return (seq,) + tuple(row[k] for k in CONDITIONS)


def score_path(path, profile, kernel=None, reader="map"):
    if reader == "map":
        return score_file(path, profile, kernel or moments)
    if reader != "pread":
        raise ValueError("unknown read mode")
    from .rowread import read_roi_pread
    crop = read_roi_pread(path, profile)
    result = score_roi(crop, profile, kernel or moments)
    result["roi_sha256"] = hashlib.sha256(crop.astype("<u2", copy=False).tobytes()).hexdigest()
    return result


def score_manifest(path, profile, max_drift=.10, kernel=None, reader="map"):
    if not 0 <= max_drift < 1:
        raise ValueError("max_drift must lie in [0, 1)")
    rows = read_frames(path)
    diagnostics, sweeps, hashes = {}, defaultdict(list), defaultdict(list)
    for row in rows:
        if row["role"] == "bracket":
            sweeps[_ref_key(row)].append(row)
        if row["path"]:
            frame_path = Path(path).parent / row["path"]
            detail = score_path(frame_path, profile, kernel, reader)
            hashes[detail["roi_sha256"]].append(row)
        else:
            detail = dict(valid=False, score=None, issues=["no_capture"])
        diagnostics[row["frame_id"]] = detail

    def info(row):
        return diagnostics[row["frame_id"]]

    def reject(row, issue):
        info(row)["issues"].append(issue)
        info(row)["valid"] = False

    for copies in hashes.values():
        if len(copies) > 1:
            # Do not let a reused bracket crop serve as an independent AF hit.
            for row in copies:
                if row["role"] == "af" or sum(r["role"] == "bracket" for r in copies) > 1:
                    reject(row, "duplicate_roi_content")
    baselines = {}
    for key, members in sweeps.items():
        if len(set(row["trial_id"] for row in members)) != 1:
            raise ValueError("assign unique sequence_id to each repeat of a sweep")
        good = [row for row in members if info(row)["valid"]]
        if len(good) < 3:
            continue
        phases = info(good[0])["phases"]
        baselines[key] = {p: median(info(r)["phases"][p]["signal_dn"] for r in good) for p in phases}
        # No channel may put its discrete best at a different focus step.
        peaks = {max(range(len(good)), key=lambda i: info(good[i])["phases"][p]["score"])
                 for p in phases}
        if len(peaks) != 1:
            for row in good:
                reject(row, "phase_peak_disagreement")
    for row in rows:
        diag = info(row)
        base = baselines.get(_ref_key(row))
        if diag["valid"] and base:
            drift = max(abs(diag["phases"][p]["signal_dn"]/v - 1) for p, v in base.items())
            diag["max_relative_signal_drift"] = drift
            if drift > max_drift:
                reject(row, "signal_drift")
        row.update(score=diag["score"], valid=diag["valid"], invalid_reason=",".join(diag["issues"]))
    return rows, diagnostics


def review(sequence, latency, threshold, separation=None):
    """Retain raw ratios for stress diagnostics. Sessions always supply the audit."""
    if not 0 < threshold <= 1:
        raise ValueError("image threshold must lie in (0,1]")
    af = {r["trial_id"]: r for r in sequence["af_results"]}
    timings = {t["trial_id"]: t for t in latency["trials"]} if latency else {}
    checks = {r["frame_id"]: r for r in separation["trials"]} if separation else {}
    entries = []
    # Bind only an unambiguous aperture under the exact event setup. Missing
    # images (including timeouts) must still count in the trial denominator.
    joint_fields = ("evidence_class", "group_id", "lens_id", "direction", "lux")
    apertures = defaultdict(set)
    for frame in af.values():
        apertures[tuple(frame[k] for k in joint_fields)].add(frame["aperture"])
    incomplete = set()
    grouped = defaultdict(list)
    for trial in sorted(set(af) | set(timings)):
        frame, event = af.get(trial), timings.get(trial)
        conditions = {k: frame[k] if frame else event["conditions"].get(k, "") for k in CONDITIONS}
        conflict = []
        if event and frame:
            for field in joint_fields:
                left, right = frame[field], event["conditions"][field]
                if not left or left != right or right in ("unknown", "mixed"):
                    conflict.append(field)
        setup_key = tuple(conditions[k] for k in joint_fields)
        if not frame:
            matched = apertures.get(setup_key, set())
            if len(matched) == 1 and all(v not in ("", "mixed", "unknown") for v in setup_key):
                conditions["aperture"] = next(iter(matched))
            else:
                incomplete.add(setup_key)
        conditions["hap_generation"] = event["conditions"]["hap_generation"] if event else "unknown"
        exposure_id = event.get("exposure_frame_id") if event else None
        pairing = "unpaired"
        if frame and event and event["valid"] and not conflict:
            if exposure_id and exposure_id != frame["frame_id"]:
                conflict.append("exposure_frame_id")
            elif exposure_id:
                pairing = "declared_exposure_frame"
            else:
                pairing = "trial_label_only"
        entry = dict(trial_id=trial, conditions=conditions, conflicting_fields=conflict,
                     pairing=pairing, exposure_frame_id=exposure_id,
                     focus_outcome=event["focus_outcome"] if event else "no_events",
                     position=frame["status"] if frame else "unknown", image="unknown",
                     image_ratio=None, image_reason="no_frame_record" if not frame else frame["reason"])
        if frame and frame["valid"] and frame["reference_position"] is not None and frame["reference_peak_score"]:
            ratio = frame["score"]/frame["reference_peak_score"]
            if math.isfinite(ratio):
                entry.update(image_ratio=ratio, image="hit" if ratio >= threshold else "miss",
                             image_reason=None)
        entry["threshold_only"] = {"hit": "above", "miss": "below", "unknown": "unknown"}[entry["image"]]
        entry["repeat_checked"] = "unknown"
        if separation and frame:
            check = checks[frame["frame_id"]]
            entry["repeat_checked"] = check["repeated_result"]
            if check["result"] == "unknown":
                entry.update(image="unknown", image_reason=check["reason"])
            elif separation["repeats"][check["reference_sweep_id"]]["n"] > 1 and check["repeated_result"] == "unknown":
                entry.update(image="unknown", image_reason="inconsistent_repeated_references")
        # Preserve separate analyzer results on disagreement. Do not pair across setups.
        if conflict:
            entry.update(position="unknown", image="unknown", image_ratio=None, repeat_checked="unknown",
                         image_reason="event_condition_mismatch", focus_outcome="unpaired")
            incomplete.add(setup_key)
        grouped[tuple(conditions.items())].append(entry)
        entries.append(entry)
    groups = []
    for key, members in grouped.items():
        conditions = dict(key)
        complete = tuple(conditions[k] for k in joint_fields) not in incomplete
        counts = {name: {status: sum(r[name] == status for r in members)
                         for status in ("hit", "miss", "unknown")} for name in ("image", "position")}
        for item in counts.values():
            item["hit_fraction_all_trials"] = item["hit"]/len(members) if complete else None
        paired = [r for r in members if r["pairing"] == "declared_exposure_frame"
                  and r["focus_outcome"] == "confirmed" and r["image"] != "unknown"]
        counts["paired_confirmations"] = len(paired)
        counts["confirmed_image_miss"] = sum(r["image"] == "miss" for r in paired) if paired else None
        groups.append(dict(conditions=conditions, n_trials=len(members), **counts))
    return dict(image_ratio_threshold=threshold, trials=entries, groups=groups,
                image_policy="bracket_separation_and_available_repeats" if separation else "raw_ratio_only",
                pairing_basis="Caller-supplied exposure frame and trial IDs, not optical synchronization.",
                n_unique_trials=len(entries), event_only_trials=sorted(set(timings)-set(af)),
                frame_only_trials=sorted(set(af)-set(timings)))


def run(profile_path, manifest, output, tolerance, image_ratio, events=None, max_drift=.10,
        kernel=None, reader="map"):
    output = Path(output)
    profile = load_profile(profile_path)
    rows, detail = score_manifest(manifest, profile, max_drift, kernel, reader)
    seq = analyze_rows(rows, tolerance)
    latency = analyze_event_csv(events) if events else None
    separation = audit(seq, rows, image_ratio)
    report = dict(schema="iq4af.session.v2", physical_hardware_tested=False, profile=profile,
                  backend=getattr(kernel, "backend", "numpy"), execution="host", reader=reader,
                  profile_sha256=digest(profile_path), manifest_sha256=digest(manifest),
                  events_sha256=digest(events) if events else None, max_signal_drift=max_drift,
                  review=review(seq, latency, image_ratio, separation), separation=separation,
                  sequence=seq, latency=latency,
                  frame_diagnostics=detail)
    output.mkdir(parents=True, exist_ok=False)
    with (output/"scores.csv").open("x", newline="", encoding="utf-8") as out:
        writer = csv.DictWriter(out, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)
    write_json(output/"separation.json", separation)
    write_json(output/"report.json", report)
    return report
