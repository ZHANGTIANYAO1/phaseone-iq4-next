"""Static chart AF review by leave-one-sweep-out gradient projection.

No AF position, filename, event latency or detector output enters the fit. Per
frame memory depends on ROI dimensions; the template bank stores one pair of
float32 gradients per sweep. All spatial transforms act within one CFA phase.
"""
from collections import defaultdict, Counter
from hashlib import sha256
from pathlib import Path

import numpy as np

from .rowread import read_roi_pread
from .session import CONDITIONS, read_frames
from .sharpness import validate, digest, load_profile

POLICY = dict(min_sweeps=3, max_sweeps=8, min_points=5, max_points=15, max_signal_drift=.08,
              min_gradient_rms=.001, min_template_correlation=.65, max_displacement=.35,
              min_gap=.01, gap_to_repeat_range=2., max_overshoot=.08,
              deadband_fraction=.15)


class Reject(ValueError):
    pass


def _smooth(x):
    # Two separable [1 2 1] stages at native phase spacing. No synthetic edges.
    for axis in (-1, -2):
        x = np.swapaxes(x, axis, -1)
        for _ in range(2):
            x = .25 * (x[..., :-2] + 2*x[..., 1:-1] + x[..., 2:])
        x = np.swapaxes(x, axis, -1)
    return x


def features(roi, profile):
    x, y, _, _ = profile["roi"]
    arrays, means = [], []
    for label, k, black, white, _, _ in validate(profile):
        p = roi if label == "Y" else roi[(k//2-y)%2::2, (k%2-x)%2::2]
        if np.count_nonzero(p >= white) > .005*p.size:
            raise Reject("clipped_" + label)
        if np.count_nonzero(p <= black) > .10*p.size:
            raise Reject("black_floor_" + label)
        level = float(p.mean()) - black
        if level <= 1.:
            raise Reject("low_signal_" + label)
        means.append(level)
        z = (p.astype(np.float32)-black)/level
        # Orthogonal projection away from additive row/column bands.
        z -= z.mean(axis=1, keepdims=True)
        z -= z.mean(axis=0, keepdims=True)
        arrays.append(z)
    blurred = _smooth(np.stack(arrays))
    gx = (blurred[:, 1:-1, 2:] - blurred[:, 1:-1, :-2])*.5
    gy = (blurred[:, 2:, 1:-1] - blurred[:, :-2, 1:-1])*.5
    return np.stack([gx, gy]), np.array(means)


def dot(a, b):
    return float(np.sum(a*b, dtype=np.float64))/a.size


def projection(frame, template):
    """Gradient projection and first-order shift estimate in phase pixels."""
    gain = dot(frame, template)
    if gain <= 0:
        raise Reject("no_coherent_detail")
    center = template[:, :, 1:-1, 1:-1]
    dx = .5*(template[:, :, 1:-1, 2:]-template[:, :, 1:-1, :-2])
    dy = .5*(template[:, :, 2:, 1:-1]-template[:, :, :-2, 1:-1])
    residual = frame[:, :, 1:-1, 1:-1]*(dot(template, template)/gain)-center
    xx, xy, yy = dot(dx, dx), dot(dx, dy), dot(dy, dy)
    det = xx*yy-xy*xy
    if det <= .001*(xx+yy)**2:
        raise Reject("insufficient_two_axis_structure")
    u, v = dot(dx, residual), dot(dy, residual)
    drift = np.hypot(yy*u-xy*v, xx*v-xy*u) / det
    return gain, float(drift)


def _grid(rows):
    sweeps = defaultdict(list)
    for row in rows:
        if row["reference_sequence_id"] or not row["path"]:
            raise Reject("incomplete_bracket")
        sweeps[row["sequence_id"]].append(row)
    if not POLICY["min_sweeps"] <= len(sweeps) <= POLICY["max_sweeps"]:
        raise Reject("need_3_to_8_independent_sweeps")
    trials = set()
    grid = None
    for sweep in sweeps.values():
        if not POLICY["min_points"] <= len(sweep) <= POLICY["max_points"]:
            raise Reject("need_5_to_15_positions")
        ids = {r["trial_id"] for r in sweep}
        if len(ids) != 1 or ids & trials:
            raise Reject("non_independent_trial")
        trials.update(ids)
        if any(not r["position"] for r in sweep):
            raise Reject("missing_position")
        positions = [float(r["position"]) for r in sweep]
        sign = 1 if sweep[0]["direction"] == "near_to_far" else -1
        if any(sign*(b-a) <= 0 or not np.isfinite(b-a) for a, b in zip(positions, positions[1:])):
            raise Reject("invalid_direction_or_grid")
        if grid is not None and positions != grid:
            raise Reject("different_grids")
        grid = positions
    return sweeps, np.array(grid)


def _load(base, row, profile, seen, second=False):
    if not row["path"]:
        raise Reject("no_capture")
    crop = read_roi_pread(base/row["path"], profile)
    key = sha256(crop.astype("<u2", copy=False).tobytes()).hexdigest()
    if second:
        if seen.get(key) != row["frame_id"]:
            raise ValueError("reference pixels changed during second pass")
    elif key in seen:
        raise Reject("duplicate_roi")
    else:
        seen[key] = row["frame_id"]
    return features(crop, profile)


def _fit(base, bracket, profile, tolerance, seen, info):
    sweeps, grid = _grid(bracket)
    info.update(grid=grid.tolist(), sweep_ids=list(sweeps))
    # First pass: accumulate independently for each sweep; never retain a stack of frames.
    templates, levels = [], []
    for sweep in sweeps.values():
        template = None
        for row in sweep:
            a, means = _load(base, row, profile, seen)
            levels.append(means)
            if template is None:
                template = np.zeros_like(a)
            template += a
        templates.append(template / len(sweep))
    baseline = np.median(levels, axis=0)
    info["phase_signal_dn"] = baseline.tolist()
    info["max_signal_drift"] = float(np.max(np.abs(levels/baseline-1)))
    if info["max_signal_drift"] > POLICY["max_signal_drift"]:
        raise Reject("reference_signal_drift")
    agreement = []
    for i, a in enumerate(templates):
        for b in templates[:i]:
            energy = dot(a, b)
            if energy < POLICY["min_gradient_rms"]**2:
                raise Reject("weak_reference_texture")
            agreement.append(energy / np.sqrt(dot(a, a)*dot(b, b)))
    info["min_template_correlation"] = float(min(agreement))
    if min(agreement) < POLICY["min_template_correlation"]:
        raise Reject("no_repeatable_detail")
    # Each test sweep is compared to templates made only from other exposures.
    # Sum explicitly (not total minus self) so the held-out signal cannot leak.
    projections, peaks = [], []
    info["sweep_results"] = []
    for i, (seq, sweep) in enumerate(sweeps.items()):
        template = sum(t for j,t in enumerate(templates) if i != j)/(len(templates)-1)
        curve, shifts = [], []
        for row in sweep:
            a, _ = _load(base, row, profile, seen, second=True)
            score, drift = projection(a, template)
            curve.append(score)
            shifts.append(drift)
        best = int(np.argmax(curve))
        ratios = np.array(curve)/curve[best]
        info["sweep_results"].append(dict(sequence_id=seq, peak=float(grid[best]),
            projection=curve, normalized=ratios.tolist(), estimated_shift=shifts))
        if best in (0, len(grid)-1):
            raise Reject("boundary_maximum")
        if max(shifts) > POLICY["max_displacement"]:
            raise Reject("reference_scene_shift")
        peaks.append(best)
        projections.append(ratios)
    if len(set(peaks)) != 1:
        raise Reject("inconsistent_discrete_peak")
    peak = float(grid[peaks[0]])
    info["reference_position"] = peak
    above, below = grid-peak > tolerance, peak-grid > tolerance
    if not (np.any(above) and np.any(below)):
        raise Reject("no_two_sided_control")
    ratios = np.array(projections)
    outside = above | below
    lower = float(ratios[:, ~outside].min())
    upper = float(ratios[:, outside].max())
    gap = lower - upper
    # Estimate repeat spread on the hardest outside points in both directions.
    repeat_range = max(float(np.ptp(ratios[:, side].max(axis=1))) for side in (above, below))
    info.update(inside_min=lower, outside_max=upper, gap=gap, repeat_range=repeat_range)
    if gap < max(POLICY["min_gap"], POLICY["gap_to_repeat_range"]*repeat_range):
        raise Reject("overlapping_reference_scores")
    boundary = (upper+lower)/2.
    half = max(POLICY["deadband_fraction"]*gap, repeat_range/2.)
    info.update(lower_cut=boundary-half, upper_cut=boundary+half, valid=True)
    # Linearity allows candidate evaluation with one averaged normalized template.
    combined = np.zeros_like(templates[0])
    for i, result in enumerate(info["sweep_results"]):
        for j, t in enumerate(templates):
            if i != j:
                combined += t / ((len(templates)-1)*len(templates)*max(result["projection"]))
    return combined, baseline, sweeps


def _trial(base, row, profile, seen, fit, info, result):
    template, baseline, sweeps = fit
    if row["reference_sequence_id"] not in sweeps or row["sequence_id"] in sweeps:
        raise Reject("unmatched_or_non_independent_reference")
    if row["trial_id"] in {s[0]["trial_id"] for s in sweeps.values()}:
        raise Reject("reused_trial")
    a, means = _load(base, row, profile, seen)
    drift = float(np.max(np.abs(means/baseline-1)))
    result.update(max_signal_drift=drift)
    if drift > POLICY["max_signal_drift"]:
        raise Reject("candidate_signal_drift")
    score, shift = projection(a, template)
    result.update(score=score, estimated_shift=shift)
    if shift > POLICY["max_displacement"]:
        raise Reject("candidate_scene_shift")
    if score > 1+POLICY["max_overshoot"]:
        raise Reject("unexpectedly_strong_detail")
    if score <= info["lower_cut"]:
        result.update(result="below")
    elif score >= info["upper_cut"]:
        result.update(result="above")
    else:
        raise Reject("ambiguous_score")


def analyze(profile_path, manifest, tolerance=0.):
    if isinstance(tolerance, bool) or not np.isfinite(tolerance) or tolerance < 0:
        raise ValueError("position tolerance must be finite and nonnegative")
    before = (digest(profile_path), digest(manifest))
    profile = load_profile(profile_path)
    if profile.get("bin", 1) != 1:
        raise ValueError("provide native phase samples, bin=1")
    w, h = profile["roi"][2:]
    if w % 2 or h % 2 or w*h > 1024**2:
        raise ValueError("reference ROI requires even sides and at most 1,048,576 pixels")
    base = Path(manifest).parent
    grouped = defaultdict(list)
    for row in read_frames(manifest):
        grouped[tuple(row[k] for k in CONDITIONS)].append(row)
    report = dict(schema="iq4af.projection.v1", execution="host", physical_hardware_tested=False,
                  profile_sha256=before[0], manifest_sha256=before[1], algorithm_sha256=digest(__file__),
                  limitations=["Static registered chart only. A low projection can also reflect motion or a change of subject.",
                               "Assumes stable phase responses and independent frame noise. No lens actuation or position inferred."],
                  policy=POLICY, position_tolerance=tolerance, groups=[])
    for key, entries in grouped.items():
        seen = {}
        info, results = dict(valid=False), []
        bracket = [r for r in entries if r["role"] == "bracket"]
        fit = None
        try:
            fit = _fit(base, bracket, profile, tolerance, seen, info)
        except Reject as exc:
            info["reason"] = str(exc)
        for row in entries:
            if row["role"] != "af":
                continue
            result = dict(trial_id=row["trial_id"], frame_id=row["frame_id"], result="unknown")
            try:
                if fit is None:
                    raise Reject("unresolved_reference")
                _trial(base, row, profile, seen, fit, info, result)
            except Reject as exc:
                result["reason"] = str(exc)
            results.append(result)
        counts = Counter(r["result"] for r in results)
        report["groups"].append(dict(conditions=dict(zip(CONDITIONS, key)), reference=info,
            trials=results, n_trials=len(results), counts={k:counts[k] for k in ("above","below","unknown")},
            roi_sha256={v:k for k,v in seen.items()}))
    if before != (digest(profile_path), digest(manifest)):
        raise ValueError("profile or manifest changed during review")
    return report
