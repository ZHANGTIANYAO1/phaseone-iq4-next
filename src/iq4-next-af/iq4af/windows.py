"""Offline association of measured lens positions with LiveView exposure windows.

One uninterrupted session per input. Timestamps are *closed uncertainty
intervals* in integer ns in one demonstrated clock domain. No extrapolation,
actuator commands, frame substitution, or inference from delivery timestamps.
"""
import hashlib
import json
from collections import Counter
from pathlib import Path

from .latency import _quantiles

MAX_NS = (1 << 63) - 1
HEADER = {"schema", "session_id", "clock_id", "evidence_class", "lens_id", "direction",
          "max_age_ns", "continuous_motion_log", "recorded_from_ns", "recorded_until_ns",
          "motion_coverage", "steps", "frames"}
OPTIONAL_HEADER = {"source_logs"}
COVERAGE = {"start_ns", "end_ns"}
LOG_KINDS = ("motion", "liveview", "clock")
STEP = {"session_id", "clock_id", "step_id", "position_kind", "position",
        "move_start_ns", "settle_kind", "settled_ns", "floor_frame"}
FRAME = {"session_id", "clock_id", "frame_id", "timing_kind", "exposure_start_ns",
         "exposure_end_ns", "completed_ns", "submitted_ns"}


def _require(ok, message):
    if not ok:
        raise ValueError(message)


def _integer(n):
    return type(n) is int and 0 <= n <= MAX_NS


def _label(x):
    return type(x) is str and x.strip() == x and x.lower() not in ("", "unknown", "none")


def _check_row(row, fields, optional=()):
    _require(type(row) is dict and fields <= set(row) <= fields | set(optional),
             "expected fields " + ", ".join(sorted(fields)))
    for key, val in row.items():
        if key.endswith("_ns") and key != "max_age_ns" and val is not None:
            _require(type(val) is list and len(val) == 2 and all(map(_integer, val))
                     and val[0] <= val[1], "expected ordered integer ns interval for " + key)


def _check(doc):
    _check_row(doc, HEADER, OPTIONAL_HEADER)
    _require(doc["schema"] == "iq4af.windows.v1", "unknown schema")
    _require(doc["evidence_class"] in ("host", "simulation", "back"), "unknown evidence")
    _require(all(_label(doc[k]) for k in ("session_id", "clock_id", "lens_id")), "missing identity")
    _require(_integer(doc["max_age_ns"]) and doc["max_age_ns"] > 0, "invalid freshness budget")
    _require(doc["direction"] in ("near_to_far", "far_to_near"), "unknown direction")
    _require(type(doc["continuous_motion_log"]) is bool, "declare motion coverage explicitly")
    coverage = doc["motion_coverage"]
    _require(coverage is None or type(coverage) is list and len(coverage) <= 4096,
             "motion_coverage must be explicit intervals or null")
    for span in coverage or []:
        _check_row(span, COVERAGE)
    _require(type(doc["steps"]) is list and 3 <= len(doc["steps"]) <= 15, "expected 3 to 15 steps")
    _require(type(doc["frames"]) is list, "expected ordered frames")
    ids, frames, previous = set(), {}, -1
    for step in doc["steps"]:
        _check_row(step, STEP)
        _require(_label(step["step_id"]) and step["step_id"] not in ids, "invalid or repeated step")
        ids.add(step["step_id"])
        _require(step["position_kind"] in ("observed", "relative_command", "unknown"), "position kind")
        _require(step["settle_kind"] in ("observed_stable", "ack_only", "unknown"), "settlement kind")
        v = step["position"]
        _require(v is None or type(v) is int and abs(v) <= MAX_NS, "position must be an integer or null")
        floor = step["floor_frame"]
        _require(floor is None or _integer(floor) and floor < MAX_NS, "unknown floor must be null")
    for f in doc["frames"]:
        _check_row(f, FRAME)
        n = f["frame_id"]
        _require(_integer(n) and n > previous, "unordered, wrapped or duplicate frame")
        _require(f["timing_kind"] in ("optical_interval", "arrival_only", "unknown"), "timing kind")
        frames[n], previous = f, n
    return frames


def _difference(after, before):
    return [after[0]-before[1], after[1]-before[0]]


def _before(a, b, strict=True):
    if a is None or b is None:
        return False
    return a[1] < b[0] if strict else a[1] <= b[0]


def _coverage(doc):
    """Check guaranteed inner boundaries of declared continuous coverage spans.

    This verifies the declared interval union, not the contents/semantics of an
    opaque raw logger file. A caller must already have established what each
    logger span means and converted its boundaries to the documented clock.
    """
    begin, end = doc["recorded_from_ns"], doc["recorded_until_ns"]
    spans = doc["motion_coverage"]
    problems = []
    if not doc["continuous_motion_log"] or begin is None or end is None or not spans:
        problems.append("unverified_motion_coverage")
    if begin is not None and end is not None and not _before(begin, end):
        problems.append("invalid_recording_interval")
    bounds = []
    previous = None
    for span in spans or []:
        start, stop = span["start_ns"], span["end_ns"]
        if not _before(start, stop):
            problems.append("unverified_motion_coverage_interval")
            continue
        current = (start[1], stop[0])
        if previous is not None and current[0] < previous:
            problems.append("unordered_motion_coverage")
        previous = current[0]
        bounds.append(current)
    if not problems:
        cursor = begin[1]
        for start, stop in bounds:
            if cursor >= end[0]:
                break
            if stop < cursor:
                continue
            if start > cursor:
                problems.append("motion_coverage_gap")
                break
            cursor = max(cursor, stop)
        if cursor < end[0] and not problems:
            problems.append("incomplete_motion_coverage")
    # The log must already cover the earliest possible motion, rather than
    # beginning only when a later frame was delivered or the lens settled.
    if begin is not None:
        if any(not _before(begin, step["move_start_ns"], strict=False) for step in doc["steps"]):
            problems.append("recording_starts_after_motion")
    return dict(verified=not problems, issues=sorted(set(problems)),
                guaranteed_recording_ns=[begin[1], end[0]] if begin and end else None,
                guaranteed_coverage_spans_ns=[list(span) for span in bounds],
                scope="Union of caller-declared coverage intervals; raw logger continuity semantics are not inferred.")


def _file_hash(path):
    state = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            state.update(block)
    return state.hexdigest()


def _logs(doc, base_directory):
    required = doc["evidence_class"] in ("host", "back")
    supplied = doc.get("source_logs", {})
    _require(type(supplied) is dict and set(supplied) <= set(LOG_KINDS),
             "source_logs permits only motion, liveview and clock")
    problems, records, resolved = [], {}, set()
    base = Path.cwd() if base_directory is None else Path(base_directory)
    for kind in LOG_KINDS:
        entry = supplied.get(kind)
        if entry is None:
            if required:
                problems.append("missing_source_log:" + kind)
            continue
        _require(type(entry) is dict and set(entry) == {"path", "sha256"},
                 "source log requires exactly path and sha256")
        text, expected = entry["path"], entry["sha256"]
        _require(type(text) is str and text.strip() == text and text and "://" not in text,
                 "source log path must be explicitly local")
        _require(type(expected) is str and len(expected) == 64 and
                 all(c in "0123456789abcdef" for c in expected), "invalid source log SHA-256")
        path = Path(text).expanduser()
        path = (path if path.is_absolute() else base / path).resolve()
        _require(path not in resolved, "source logs must name three distinct local files")
        resolved.add(path)
        if not path.is_file():
            problems.append("missing_source_log_file:" + kind)
            continue
        actual = _file_hash(path)
        _require(actual == expected, "SHA-256 mismatch for " + kind + " source log")
        records[kind] = dict(path=str(path), sha256=actual, bytes=path.stat().st_size)
    return dict(required=required, complete=len(records) == len(LOG_KINDS),
                verified=not problems, issues=problems, files=records,
                scope="SHA-256 binds explicitly named local raw files; their timing, clock mapping and motion semantics are not automatically authenticated.")


def review(doc, base_directory=None):
    frames = _check(doc)
    steps = doc["steps"]
    sign = 1 if doc["direction"] == "near_to_far" else -1
    coverage = _coverage(doc)
    logs = _logs(doc, base_directory)
    session_issues = coverage["issues"] + logs["issues"]
    for k in ("session_id", "clock_id"):
        if any(row[k] != doc[k] for rows in (steps, doc["frames"]) for row in rows):
            session_issues.append("unverified_" + k)
    # Completion order is used only to validate a recorded floor. Never derive
    # the floor retrospectively, or assume that a delivered frame is fresh.
    prev_done = None
    for row in doc["frames"]:
        if session_issues:
            break
        done = row["completed_ns"]
        if done is None or (prev_done is not None and not _before(prev_done, done)):
            session_issues.append("unverifiable_completion_order")
            break
        prev_done = done

    previous_pos, previous_submit, previous_id = None, None, None
    output = []
    running = not session_issues
    for i, step in enumerate(steps):
        if session_issues:
            output.append(dict(step_id=step["step_id"], expected_frame_id=None, position=None,
                               eligible=False, issues=list(session_issues), delays_ns={}))
            continue
        problems = list(session_issues)
        start, settled = step["move_start_ns"], step["settled_ns"]
        floor, pos = step["floor_frame"], step["position"]
        last = i+1 == len(steps)
        limit = doc["recorded_until_ns"] if last else steps[i+1]["move_start_ns"]
        key = floor+1 if floor is not None else None
        row = frames.get(key)
        delays = {}
        if step["position_kind"] != "observed" or pos is None:
            problems.append("no_position_observation")
        elif previous_pos is not None and sign*(pos-previous_pos) <= 0:
            problems.append("wrong_position_order")
        if step["settle_kind"] != "observed_stable" or not _before(start, settled):
            problems.append("unverified_move_and_settle")
        if i and not _before(previous_submit, start):
            problems.append("motion_before_previous_submission")
        if not _before(settled, limit) or not _before(settled, doc["recorded_until_ns"]):
            problems.append("unverified_stationary_window")
        if floor not in frames or not _before(frames[floor]["completed_ns"], settled, strict=False):
            problems.append("unverified_floor_frame")
        if row is None:
            problems.append("missing_first_frame")
        else:
            if previous_id is not None and key <= previous_id:
                problems.append("frame_reuse")
            a, b = row["exposure_start_ns"], row["exposure_end_ns"]
            done, submit = row["completed_ns"], row["submitted_ns"]
            if row["timing_kind"] != "optical_interval" or a is None or b is None:
                problems.append("no_optical_interval")
            if not _before(settled, a):
                problems.append("exposure_not_proven_after_settle")
            if not _before(a, b) or not _before(b, done, strict=False):
                problems.append("invalid_exposure_or_completion_order")
            if not _before(b, limit):
                problems.append("exposure_not_proven_inside_window")
            if not _before(done, submit, strict=False):
                problems.append("unverified_submission")
            if not _before(submit, limit, strict=not last) or not _before(
                    submit, doc["recorded_until_ns"], strict=False):
                problems.append("submission_outside_window")
            if submit is not None and settled is not None and submit[1]-settled[0] > doc["max_age_ns"]:
                problems.append("worst_case_age_exceeded")
            if not problems:
                delays = dict(move_to_settle=_difference(settled, start),
                              settle_to_exposure=_difference(a, settled),
                              exposure_duration=_difference(b, a),
                              exposure_end_to_complete=_difference(done, b),
                              settle_to_submit=_difference(submit, settled))
        eligible = running and not problems
        if not running and not problems:
            problems.append("prior_failure_requires_new_series")
        running = eligible
        output.append(dict(step_id=step["step_id"], expected_frame_id=key,
                           position=pos if step["position_kind"] == "observed" else None,
                           eligible=eligible, issues=problems, delays_ns=delays if eligible else {}))
        previous_pos = pos if step["position_kind"] == "observed" else None
        previous_submit = row["submitted_ns"] if row else None
        previous_id = key
    accepted = [o for o in output if o["eligible"]]
    stats = {}
    if accepted:
        for metric in accepted[0]["delays_ns"]:
            stats[metric] = {bound:_quantiles([s["delays_ns"][metric][j] for s in accepted])
                             for j, bound in enumerate(("lower_ns", "upper_ns"))}
    for record in logs["files"].values():
        _require(_file_hash(Path(record["path"])) == record["sha256"],
                 "source log changed during review")
    return dict(schema="iq4af.windows-report.v1", execution="host", physical_hardware_tested=False,
                input_evidence=doc["evidence_class"], clock_id=doc["clock_id"], lens_id=doc["lens_id"],
                session_id=doc["session_id"], direction=doc["direction"], max_age_ns=doc["max_age_ns"],
                n_steps=len(steps), eligible_prefix=len(accepted), series_eligible=running,
                recorded_from_ns=doc["recorded_from_ns"], recorded_until_ns=doc["recorded_until_ns"],
                motion_coverage=coverage, source_logs=logs,
                issue_counts=dict(Counter(e for o in output for e in o["issues"])), steps=output,
                eligible_prefix_timing=stats, quantiles="nearest rank over eligible prefix, interval endpoints separately",
                scope="Temporal eligibility only. No image focus, actuation or hardware capability inferred.")


def _distinct(pairs):
    obj = dict(pairs)
    _require(len(obj) == len(pairs), "duplicate JSON field")
    return obj


def run(path, output):
    raw = Path(path).read_bytes()
    doc = json.loads(raw.decode("utf-8-sig"), object_pairs_hook=_distinct)
    report = review(doc, base_directory=Path(path).resolve().parent)
    report["input_sha256"] = hashlib.sha256(raw).hexdigest()
    report["source_sha256"] = hashlib.sha256(Path(__file__).read_bytes()).hexdigest()
    with Path(output).open("x", encoding="utf-8") as f:
        json.dump(report, f, indent=2, ensure_ascii=False, allow_nan=False)
        f.write("\n")
    return report
