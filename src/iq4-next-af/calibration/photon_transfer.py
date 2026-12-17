"""Offline RC88 photon-transfer estimator for paired, linear CFA statistics.

Rows are grouped by illumination, then independent frame pair, then CFA
phase. Each pair contributes [mean DN, temporal variance DN²]. The first
level must be dark. Keep exposure, ISO, readout mode and temperature fixed.
This estimates effective gain. It cannot identify a sensor gain switch.
"""
import numpy as np

DRAWS = 2048


def require(ok, message):
    if not ok:
        raise ValueError(message)


def _slopes(x, v):
    """Batched two-column WLS with a free intercept, identical weights to RC77 lab.fit."""
    expected = v
    for _ in range(5):
        w = expected**-2
        w = w / w.sum(axis=1, keepdims=True)
        xc = (w * x).sum(axis=1, keepdims=True)
        yc = (w * v).sum(axis=1, keepdims=True)
        sxx = (w * (x - xc) ** 2).sum(axis=1, keepdims=True)
        require((sxx > 0).all(), "unresolved gain")
        k = (w * (x - xc) * (v - yc)).sum(axis=1, keepdims=True) / sxx
        intercept = yc - k * xc
        require((intercept > 0).all() and (k > 0).all(), "nonphysical bootstrap fit")
        expected = intercept + k * x
    return k[:, 0, :]


def estimate(pairs, seed=0):
    """Return gain and total dark noise with pair-bootstrap intervals by phase.

    Input shape (levels, repeats, 4, 2). Derive each temporal variance from
    the difference of two matched flat or dark frames, divided in variance
    by two. Do not mix CFA phases or resample pixels as independent pairs.
    """
    a = np.asarray(pairs, dtype=np.float64)
    require(a.ndim == 4 and a.shape[2:] == (4, 2), "expected four CFA phases")
    levels, repeats = a.shape[:2]
    require(
        levels >= 3 and repeats >= 2, "need dark, two light levels and repeated pairs"
    )
    require(np.isfinite(a).all() and np.all(a[..., 1] > 0), "invalid measurement")
    rng = np.random.default_rng(seed)
    out = [a.mean(axis=1, keepdims=True).swapaxes(0, 1)]
    for start in range(0, DRAWS, 128):
        n = min(DRAWS - start, 128)
        idx = rng.integers(repeats, size=(n, levels, repeats))
        out.append(a[np.arange(levels)[None, :, None], idx].mean(axis=2))
    values = np.concatenate(out)
    pedestal = values[:, 0, :, 0]
    signal = values[:, :, :, 0] - pedestal[:, None, :]
    var = values[:, :, :, 1]
    require(np.all(signal[:, 1:] > 0), "unresolved light signal")
    gain = _slopes(signal, var)

    def interval(values):
        lower, upper = np.quantile(values[1:], [0.025, 0.975], axis=0)
        return dict(
            estimate=values[0].tolist(), p025=lower.tolist(), p975=upper.tolist()
        )

    return dict(
        black_dn=interval(pedestal),
        gain_dn_per_e=interval(gain),
        total_dark_e=interval(np.sqrt(var[:, 0]) / gain),
    )
