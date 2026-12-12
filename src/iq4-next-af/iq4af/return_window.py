"""Offline timing checks for an observed monotonic sweep plus one real return.

The CHECK observation is separate from the 3..15 sweep samples. No time,
position, frame, or movement is invented to make it fit windows.review's
monotonic scan interface. Image peak identity is an independent upper layer.
"""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path

from . import windows

SCHEMA = "iq4af.return-windows.v1"


def _check(doc):
    windows._check_row(doc, windows.HEADER | {"return_step"}, windows.OPTIONAL_HEADER)
    windows._require(doc["schema"] == SCHEMA, "unknown return-window schema")
    # Schema adaptation only. All input observations retain their actual values
    # and ordering; windows.py is not modified and no filler steps are created.
    normal = {key: value for key, value in doc.items() if key != "return_step"}
    normal["schema"] = "iq4af.windows.v1"
    frames = windows._check(normal)
    step = doc["return_step"]
    windows._check_row(step, windows.STEP)
    windows._require(step["step_id"] == "CHECK", "return step_id must be CHECK")
    windows._require(all(row["step_id"] != step["step_id"] for row in doc["steps"]),
                     "return step_id must be distinct from sweep steps")
    windows._require(step["position_kind"] in ("observed", "relative_command", "unknown"),
                     "position kind")
    windows._require(step["settle_kind"] in ("observed_stable", "ack_only", "unknown"),
                     "settlement kind")
    position, floor = step["position"], step["floor_frame"]
    windows._require(position is None or type(position) is int and abs(position) <= windows.MAX_NS,
                     "position must be an integer or null")
    windows._require(floor is None or windows._integer(floor) and floor < windows.MAX_NS,
                     "unknown floor must be null")
    return normal, frames


def review_series(doc, base_directory=None):
    """Return the windows.review report shape, with CHECK as the final step.

    series_eligible means temporal eligibility only. The return observation must
    match a previously sampled *interior* position. It is not required to equal
    the image peak here: the caller must establish that separately. Missing or
    invalid source evidence is never repaired by synthesizing a timestamp or
    position. The input dictionaries and lists are read only.
    """
    normal, frames = _check(doc)
    sweep = doc["steps"]
    steps = sweep + [doc["return_step"]]
    # Coverage must include CHECK as well as the original sweep. This shallow
    # view contains the original observations; only the list is extended.
    coverage_input = dict(normal, steps=steps)
    coverage = windows._coverage(coverage_input)
    logs = windows._logs(normal, base_directory)
    session_issues = coverage["issues"] + logs["issues"]
    for key in ("session_id", "clock_id"):
        if any(row[key] != doc[key] for rows in (steps, doc["frames"]) for row in rows):
            session_issues.append("unverified_" + key)
    previous_done = None
    for frame in doc["frames"]:
        if session_issues:
            break
        done = frame["completed_ns"]
        if done is None or (previous_done is not None and not windows._before(previous_done, done)):
            session_issues.append("unverifiable_completion_order")
            break
        previous_done = done

    direction = 1 if doc["direction"] == "near_to_far" else -1
    interiors = {row["position"] for row in sweep[1:-1]
                 if row["position_kind"] == "observed" and row["position"] is not None}
    previous_position, previous_submit, previous_id = None, None, None
    output = []
    running = not session_issues
    for index, step in enumerate(steps):
        if session_issues:
            output.append(dict(step_id=step["step_id"], expected_frame_id=None, position=None,
                               eligible=False, issues=list(session_issues), delays_ns={}))
            continue
        returning = index == len(sweep)
        problems = []
        position, floor = step["position"], step["floor_frame"]
        start, settled = step["move_start_ns"], step["settled_ns"]
        # Critically, the last sweep sample is bounded by the actual CHECK
        # movement. CHECK itself is bounded by the recorded session endpoint.
        limit = doc["recorded_until_ns"] if returning else steps[index + 1]["move_start_ns"]
        frame_id = floor + 1 if floor is not None else None
        frame = frames.get(frame_id)
        delays = {}
        if step["position_kind"] != "observed" or position is None:
            problems.append("no_position_observation")
        elif returning:
            if position not in interiors:
                problems.append("return_position_not_sampled_interior")
        elif previous_position is not None and direction * (position - previous_position) <= 0:
            problems.append("wrong_position_order")
        if step["settle_kind"] != "observed_stable" or not windows._before(start, settled):
            problems.append("unverified_move_and_settle")
        if index and not windows._before(previous_submit, start):
            problems.append("motion_before_previous_submission")
        if not windows._before(settled, limit) or not windows._before(settled, doc["recorded_until_ns"]):
            problems.append("unverified_stationary_window")
        if floor not in frames or not windows._before(frames[floor]["completed_ns"], settled, strict=False):
            problems.append("unverified_floor_frame")
        if frame is None:
            problems.append("missing_first_frame")
        else:
            if previous_id is not None and frame_id <= previous_id:
                problems.append("frame_reuse")
            exposure_start, exposure_end = frame["exposure_start_ns"], frame["exposure_end_ns"]
            done, submitted = frame["completed_ns"], frame["submitted_ns"]
            if frame["timing_kind"] != "optical_interval" or exposure_start is None or exposure_end is None:
                problems.append("no_optical_interval")
            if not windows._before(settled, exposure_start):
                problems.append("exposure_not_proven_after_settle")
            if not windows._before(exposure_start, exposure_end) or not windows._before(exposure_end, done, strict=False):
                problems.append("invalid_exposure_or_completion_order")
            if not windows._before(exposure_end, limit):
                problems.append("exposure_not_proven_inside_window")
            if not windows._before(done, submitted, strict=False):
                problems.append("unverified_submission")
            if not windows._before(submitted, limit, strict=not returning) or not windows._before(
                    submitted, doc["recorded_until_ns"], strict=False):
                problems.append("submission_outside_window")
            if submitted is not None and settled is not None and submitted[1] - settled[0] > doc["max_age_ns"]:
                problems.append("worst_case_age_exceeded")
            if not problems:
                delays = dict(move_to_settle=windows._difference(settled, start),
                              settle_to_exposure=windows._difference(exposure_start, settled),
                              exposure_duration=windows._difference(exposure_end, exposure_start),
                              exposure_end_to_complete=windows._difference(done, exposure_end),
                              settle_to_submit=windows._difference(submitted, settled))
        eligible = running and not problems
        if not running and not problems:
            problems.append("prior_failure_requires_new_series")
        running = eligible
        output.append(dict(step_id=step["step_id"], expected_frame_id=frame_id,
                           position=position if step["position_kind"] == "observed" else None,
                           eligible=eligible, issues=problems, delays_ns=delays if eligible else {}))
        previous_position = position if step["position_kind"] == "observed" else None
        previous_submit = frame["submitted_ns"] if frame else None
        previous_id = frame_id

    accepted = [step for step in output if step["eligible"]]
    stats = {}
    if accepted:
        for metric in accepted[0]["delays_ns"]:
            stats[metric] = {bound: windows._quantiles([step["delays_ns"][metric][index] for step in accepted])
                             for index, bound in enumerate(("lower_ns", "upper_ns"))}
    for record in logs["files"].values():
        windows._require(windows._file_hash(Path(record["path"])) == record["sha256"],
                         "source log changed during review")
    return dict(schema="iq4af.windows-report.v1", execution="host", physical_hardware_tested=False,
                input_evidence=doc["evidence_class"], clock_id=doc["clock_id"], lens_id=doc["lens_id"],
                session_id=doc["session_id"], direction=doc["direction"], max_age_ns=doc["max_age_ns"],
                n_steps=len(steps), eligible_prefix=len(accepted), series_eligible=running,
                recorded_from_ns=doc["recorded_from_ns"], recorded_until_ns=doc["recorded_until_ns"],
                motion_coverage=coverage, source_logs=logs,
                issue_counts=dict(Counter(issue for step in output for issue in step["issues"])), steps=output,
                eligible_prefix_timing=stats, quantiles="nearest rank over eligible prefix, interval endpoints separately",
                scope="Temporal eligibility only, including an observed return to a sampled interior position. Image peak matching, focus and actuation are not established.")


def run(path, output):
    raw = Path(path).read_bytes()
    doc = json.loads(raw.decode("utf-8-sig"), object_pairs_hook=windows._distinct)
    result = review_series(doc, base_directory=Path(path).resolve().parent)
    result["input_sha256"] = hashlib.sha256(raw).hexdigest()
    result["source_sha256"] = hashlib.sha256(Path(__file__).read_bytes()).hexdigest()
    result["windows_source_sha256"] = hashlib.sha256(Path(windows.__file__).read_bytes()).hexdigest()
    with Path(output).open("x", encoding="utf-8") as stream:
        json.dump(result, stream, ensure_ascii=False, indent=2, allow_nan=False)
        stream.write("\n")
    return result


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--input", required=True, help="return-windows.v1 saved JSON, read only")
    parser.add_argument("--output", required=True, help="new JSON report; no overwrite")
    args = parser.parse_args(argv)
    try:
        result = run(args.input, args.output)
    except (OSError, ValueError) as error:
        parser.exit(2, "return-window: " + str(error) + "\n")
    print(json.dumps({key: result[key] for key in ("n_steps", "eligible_prefix", "series_eligible", "issue_counts")}))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
