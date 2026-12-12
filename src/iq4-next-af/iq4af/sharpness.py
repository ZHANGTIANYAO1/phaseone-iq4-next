"""Sensor-coordinate ROI, same-phase gradients. No demosaic, camera or lens control."""
import hashlib
import json
import math
from pathlib import Path
from statistics import median

import numpy as np

PARITY = ("EE", "EO", "OE", "OO")
METHOD = "same-phase-sobel-hh-v1"


def digest(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def _vector(obj, key, size, limit):
    values = obj[key]
    if type(values) in (float, int):
        values = [values] * size
    if not isinstance(values, list) or len(values) != size or any(
        type(v) not in (int, float) or not (0 <= v <= limit) for v in values
    ):
        raise ValueError("invalid " + key)
    return values


def _rect(rect, bounds):
    if not isinstance(rect, list) or len(rect) != 4 or any(type(v) is not int for v in rect):
        raise ValueError("expected [x, y, width, height] in full sensor coordinates")
    x, y, w, h = rect
    bx, by, bw, bh = bounds
    if x < bx or y < by or min(w, h) < 1 or x+w > bx+bw or y+h > by+bh:
        raise ValueError("rectangle outside active sensor area")
    return rect


def validate(profile):
    required = {"format", "size", "active", "roi", "black", "white"}
    optional = {"read_sigma_dn", "shot_variance_per_dn", "phases", "bin"}
    if not isinstance(profile, dict) or not required <= profile.keys() or (
            profile.keys() - required - optional):
        raise ValueError("invalid profile fields")
    fmt = profile["format"]
    if fmt not in ("cfa16le", "mono16le", "mono8"):
        raise ValueError("unsupported sensor layout")
    size = profile["size"]
    if not isinstance(size, list) or len(size) != 2 or any(
            type(v) is not int or not 1 <= v <= 65536 for v in size):
        raise ValueError("expected [width,height]")
    active = _rect(profile["active"], [0, 0] + size)
    x, y, w, h = _rect(profile["roi"], active)
    cfa = fmt == "cfa16le"
    step = 2 if cfa else 1
    factor = profile.get("bin", 1)
    if type(factor) is not int or factor not in (1, 2, 4):
        raise ValueError("bin must be 1, 2 or 4")
    if factor > 1 and (w % (step*factor) or h % (step*factor)):
        raise ValueError("incomplete phase bin at ROI boundary")
    if min(w, h) < 32*step*factor or max(w, h) > 4096:
        raise ValueError("ROI requires at least 32x32 per phase and at most 4096x4096 total")
    names = PARITY if cfa else ("Y",)
    selected = profile.get("phases", list(names))
    if not isinstance(selected, list) or not selected or any(p not in names for p in selected
            ) or len(set(selected)) != len(selected):
        raise ValueError("invalid or duplicate phases")
    limit = 255 if fmt == "mono8" else 65535
    black = _vector(profile, "black", len(names), limit)
    white = _vector(profile, "white", len(names), limit)
    if any(a >= b for a, b in zip(black, white)):
        raise ValueError("white must exceed black in raw code values")
    if ("read_sigma_dn" in profile) != ("shot_variance_per_dn" in profile):
        raise ValueError("supply both noise parameters or neither")
    if "read_sigma_dn" in profile:
        read = _vector(profile, "read_sigma_dn", len(names), limit)
        shot = _vector(profile, "shot_variance_per_dn", len(names), limit)
    else:
        read = shot = [None] * len(names)
    return [(name, i, black[i], white[i], read[i], shot[i])
            for i, name in enumerate(names) if name in selected]


def read_roi(path, profile):
    validate(profile)
    width, height = profile["size"]
    dtype = np.dtype("u1" if profile["format"] == "mono8" else "<u2")
    x, y, w, h = profile["roi"]
    # Map only the addressed row span. Copy the crop, then release the read-only map.
    with Path(path).open("rb") as stream:
        if stream.seek(0, 2) != width * height * dtype.itemsize:
            raise ValueError("wrong byte count (packed rows only, no header or padding)")
        block = np.memmap(stream, dtype=dtype, mode="r", offset=y*width*dtype.itemsize,
                          shape=(h, width))
        return block[:, x:x+w].astype(np.uint16, copy=True)


def moments(plane):
    """Unscaled Sobel magnitude squared and mixed second difference squared."""
    p = plane.astype(np.int32)
    a, b, c = p[:-2, :-2], p[:-2, 1:-1], p[:-2, 2:]
    d, e, f = p[1:-1, :-2], p[1:-1, 1:-1], p[1:-1, 2:]
    g, h, i = p[2:, :-2], p[2:, 1:-1], p[2:, 2:]
    gx = c - a + 2*(f-d) + i - g
    gy = g - a + 2*(h-b) + i - c
    hh = a+c+g+i - 2*(b+d+f+h) + 4*e
    def norm(arr):
        return int(np.square(arr, dtype=np.int64).sum(dtype=np.int64))
    return norm(gx) + norm(gy), norm(hh)


def _phase(plane, black, white, read, shot, kernel, factor):
    signal = float(plane.mean()) - black
    saturated = int(np.count_nonzero(plane >= white)) / plane.size
    low = int(np.count_nonzero(plane <= black)) / plane.size
    if factor > 1:
        height, width = plane.shape
        blocks = plane.reshape(height//factor, factor, width//factor, factor)
        # Average within a single phase, rounding to nearest input DN.
        sums = blocks.sum(axis=(1, 3), dtype=np.uint32)
        plane = ((sums + factor**2//2) // factor**2).astype(np.uint16)
    # Bound scratch space even for a large mono ROI. Keep a two-row overlap.
    g2 = h2 = 0
    for start in range(0, len(plane)-2, 128):
        grad, high = kernel(plane[start:start+130])
        g2 += grad
        h2 += high
    n = (plane.shape[0]-2)*(plane.shape[1]-2)
    # Sum of squared coefficients: 12 per Sobel axis, 36 for HH.
    spatial = h2 / (36*n)
    variance = spatial if read is None else (read**2 + shot * max(0., signal)) / factor**2
    floor = 24 * variance
    gradient = g2 / n
    corrected = max(0., gradient - floor) / 64.
    score = 1e6 * corrected / (signal*signal) if signal > 0 else None
    # An isolated axis-aligned stripe pattern can mimic a target. This is a
    # conservative chart gate; an isolated horizontal edge can also trigger it.
    row_var = float(plane.mean(axis=1).var())
    col_var = float(plane.mean(axis=0).var())
    total_var = sum(float(np.square(b.astype(float) - (signal+black)).sum())
                    for b in (plane[i:i+128] for i in range(0, len(plane), 128))) / plane.size
    axis_fraction = max(row_var, col_var)/total_var if total_var else 0.
    issues = []
    if saturated > .005:
        issues.append("clipping")
    if low > .1 or signal <= max(1, 4*math.sqrt(variance)):
        issues.append("low_signal")
    if axis_fraction > .98:
        issues.append("single_axis_pattern")
    if gradient <= 1.35 * 24 * max(spatial, variance) or score is None or score < 1.:
        issues.append("weak_texture")
    return dict(n_centers=n, sum_sobel2=g2, sum_hh2=h2, signal_dn=signal,
                saturation_fraction=saturated, below_or_at_black_fraction=low,
                hh_proxy_variance_dn2=spatial, variance_used_dn2=variance, axis_fraction=axis_fraction,
                gradient_dn2=gradient/64., corrected_gradient_dn2=corrected,
                score=score, issues=issues)


def score_roi(roi, profile, kernel=moments):
    params = validate(profile)
    x, y, w, h = profile["roi"]
    if roi.shape != (h, w) or roi.dtype != np.uint16:
        raise ValueError("ROI shape/type mismatch")
    if profile["format"] == "mono8" and roi.max() > 255:
        raise ValueError("8-bit codes out of range")
    phases = {}
    for name, index, black, white, read, shot in params:
        plane = roi if name == "Y" else roi[(index//2-y)%2::2, (index%2-x)%2::2]
        phases[name] = _phase(plane, black, white, read, shot, kernel, profile.get("bin", 1))
    reasons = [name + "." + issue for name, detail in phases.items() for issue in detail["issues"]]
    return dict(method=METHOD, bin=profile.get("bin", 1), valid=not reasons, issues=reasons, phases=phases,
                noise_source="supplied_model" if "read_sigma_dn" in profile else "spatial_hh_proxy",
                mean_signal_dn=median(p["signal_dn"] for p in phases.values()),
                score=None if reasons else median(p["score"] for p in phases.values()))


def score_file(path, profile, kernel=moments):
    crop = read_roi(path, profile)
    result = score_roi(crop, profile, kernel)
    result["roi_sha256"] = hashlib.sha256(crop.astype("<u2", copy=False).tobytes()).hexdigest()
    return result


def load_profile(path):
    profile = json.loads(Path(path).read_text(encoding="utf-8"))
    validate(profile)
    return profile
