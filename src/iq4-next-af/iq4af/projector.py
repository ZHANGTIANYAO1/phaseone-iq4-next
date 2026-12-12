"""Precompute the adjoint of the static reference measurement.

A single prepared object is bound to one fitted setup. No serialization,
device calls or global caches. The original projection is the numerical oracle.
"""
from dataclasses import dataclass

import numpy as np

from .reference import POLICY, Reject, dot, features, projection
from .sharpness import validate


def adjoint(gradient):
    # Transpose of both valid central differences.
    gx, gy = gradient.astype(np.float64)
    p, h, w = gx.shape
    z = np.zeros((p,h+2,w+2))
    z[:, 1:-1, 2:] += .5*gx
    z[:, 1:-1, :-2] -= .5*gx
    z[:, 2:, 1:-1] += .5*gy
    z[:, :-2, 1:-1] -= .5*gy
    # Transpose of the four valid smoothing passes. Output expands by 2 per pass.
    for axis in (-2, -1):
        z = z.swapaxes(axis, -1)
        for _ in range(2):
            acc = np.zeros(z.shape[:-1]+(z.shape[-1]+2,))
            acc[..., :-2] += .25*z
            acc[..., 1:-1] += .5*z
            acc[..., 2:] += .25*z
            z = acc
        z = z.swapaxes(axis, -1)
    # The row and column centering operators are symmetric.
    z -= z.mean(axis=1, keepdims=True)
    z -= z.mean(axis=2, keepdims=True)
    return z


@dataclass(frozen=True)
class Plan:
    weights: np.ndarray
    reference_norm: float
    residual_offset: tuple
    inverse: tuple
    params: tuple
    shape: tuple
    origin: tuple
    mono8: bool


def prepare(template, profile):
    params = validate(profile)
    x,y,w,h = profile["roi"]
    mono = profile["format"] != "cfa16le"
    step = 1 if mono else 2
    if (profile.get("bin",1) != 1 or h%2 or w%2 or w*h > 1024**2 or
            template.shape != (2,len(params),h//step-6,w//step-6) or
            template.dtype != np.float32 or not np.isfinite(template).all()):
        raise ValueError("expected an unbinned float32 template for the exact profile")
    center = template[:, :, 1:-1, 1:-1]
    dx = .5*(template[:, :, 1:-1, 2:]-template[:, :, 1:-1, :-2])
    dy = .5*(template[:, :, 2:, 1:-1]-template[:, :, :-2, 1:-1])
    xx, xy, yy = dot(dx, dx), dot(dx, dy), dot(dy, dy)
    det = xx*yy-xy*xy
    if det <= .001*(xx+yy)**2:
        raise Reject("insufficient_two_axis_structure")
    weights = np.empty((len(params), 3, h//step, w//step), dtype=np.float32)
    weights[:,0] = adjoint(template) / template.size
    for k, derivative in enumerate((dx, dy), 1):
        padded = np.zeros_like(template)
        padded[:, :, 1:-1, 1:-1] = derivative
        weights[:,k] = adjoint(padded) / derivative.size
    weights.flags.writeable = False
    return Plan(weights, dot(template,template), (dot(dx,center),dot(dy,center)),
                (yy/det,-xy/det,xx/det), tuple(params), (h,w), (x,y), profile["format"]=="mono8")


def measure(crop, plan):
    if crop.dtype != np.uint16 or crop.shape != plan.shape or (plan.mono8 and crop.max()>255):
        raise ValueError("unexpected candidate ROI")
    x,y = plan.origin
    moments = np.zeros(3)
    levels = []
    for index, (label, k, black, white, _, _) in enumerate(plan.params):
        p = crop if label=="Y" else crop[(k//2-y)%2::2, (k%2-x)%2::2]
        if np.count_nonzero(p >= white) > .005*p.size:
            raise Reject("clipped_" + label)
        if np.count_nonzero(p <= black) > .1*p.size:
            raise Reject("black_floor_" + label)
        mean = float(p.mean()) - black
        if mean <= 1:
            raise Reject("low_signal_" + label)
        levels.append(mean)
        residual = p.astype(np.float32) - np.float32(mean+black)
        moments += np.einsum("ij,kij->k", residual, plan.weights[index], dtype=np.float64) / mean
    gain = float(moments[0])
    if gain <= 0:
        raise Reject("no_coherent_detail")
    u, v = moments[1:]*plan.reference_norm/gain - plan.residual_offset
    xx, xy, yy = plan.inverse
    return gain, float(np.hypot(xx*u + xy*v, xy*u + yy*v)), np.asarray(levels)


def full_measure(crop, profile, template):
    a, means = features(crop, profile)
    return (*projection(a, template), means)


def guarded_measure(crop, plan, template, profile, reference):
    """Use the oracle at decision boundaries. Margins are empirical, not error bounds."""
    try:
        score, shift, levels = measure(crop, plan)
    except Reject:
        return (*full_measure(crop, profile, template), True)
    boundaries = (0., reference["lower_cut"], reference["upper_cut"], 1.+POLICY["max_overshoot"])
    if (not np.isfinite(score+shift) or min(abs(score-cut) for cut in boundaries) <= .0001
            or abs(shift-POLICY["max_displacement"]) <= .001):
        return (*full_measure(crop, profile, template), True)
    return score, shift, levels, False
