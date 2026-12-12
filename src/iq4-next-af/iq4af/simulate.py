"""Deterministic chart and synthetic events for end-to-end offline replay."""
import csv
import json
from pathlib import Path

import numpy as np

PROFILE = dict(format="cfa16le", size=[288, 288], active=[4, 4, 280, 280],
               roi=[16, 16, 256, 256], black=[1024, 1010, 1050, 998], white=65532,
               read_sigma_dn=[9, 12, 11, 14], shot_variance_per_dn=[.4, .6, .6, .3])
SEED = 415076


def chart(rng, defocus, signal=6800, noise_scale=1., flat=False):
    """Known symmetric Gaussian blur of periodic patterns, sampled per CFA site."""
    y, x = np.indices((PROFILE["size"][1], PROFILE["size"][0])) / 2.
    level = np.ones(x.shape)
    if not flat:
        sigma = .38 + .55*abs(defocus)
        for fx, fy, amplitude in ((1/8, 0, .25), (0, 1/16, .24), (1/8, 1/16, .16),
                                   (1/32, -1/32, .15)):
            k2 = (2*np.pi)**2 * (fx**2+fy**2)
            level += amplitude*np.exp(-.5*sigma*sigma*k2)*np.sin(2*np.pi*(fx*x+fy*y))
    raw = np.zeros(x.shape, dtype="<u2")
    for index, gain in enumerate((.8, 1., .98, .62)):
        sl = np.s_[index//2::2, index%2::2]
        source = level[sl]*gain*signal
        variance = PROFILE["read_sigma_dn"][index]**2 + PROFILE["shot_variance_per_dn"][index]*source
        source += rng.normal(size=source.shape) * np.sqrt(variance) * noise_scale
        raw[sl] = np.rint(source + PROFILE["black"][index]).clip(0, 65535)
    return raw


def csv_file(path, rows):
    with path.open("x", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(f, fieldnames=list(rows[0]))
        writer.writeheader()
        writer.writerows(rows)


def generate(directory):
    directory = Path(directory)
    directory.mkdir(parents=True, exist_ok=False)
    with (directory/"profile.json").open("x", encoding="utf-8") as f:
        json.dump(PROFILE, f, indent=2)
    rng = np.random.default_rng(SEED)
    frames, events = [], []
    for k, direction in enumerate(("near_to_far", "far_to_near")):
        base = dict(evidence_class="simulation", group_id="chart-A", lens_id="sim-LS",
                    direction=direction, lux="200")
        peak = 5 + k
        ref = "ref-" + str(k)

        def frame(trial, pos, delta, bracket=False, missing=False, hidden=False):
            name = "frame-%03d" % len(frames)
            path = "" if missing else name + ".u16"
            if path:
                with (directory/path).open("xb") as f:
                    chart(rng, delta).tofile(f)
            frames.append(dict(base, aperture="2.8", sequence_id=ref if bracket else "af-"+str(k),
                               frame_id=name, trial_id=trial, position="" if hidden or missing else pos,
                               role="bracket" if bracket else "af",
                               reference_sequence_id="" if bracket else ref, path=path))

        for pos in (range(1, 10) if not k else range(10, 1, -1)):
            frame("pair-1", pos, pos-peak, bracket=True)
        for j, error in enumerate((0, 1, -2, 0, None)):
            trial = "trial-%s-%s" % (k, j)
            origin = 1797058194000000000 + (10*k+j)*10**9
            frame(trial, peak+(error or 0), error, missing=error is None, hidden=j == 3)

            def event(label, ms, move=None, status=""):
                ev = dict(base, trial_id=trial, event=label, clock_id="sim-clock", hap_generation="model",
                          timestamp_ns=origin+ms*1000000, status=status,
                          frame_id=frames[-1]["frame_id"] if label == "exposure_start" else "")
                if move is not None:
                    ev["direction"] = move
                events.append(ev)

            event("half_press", 0)
            event("af_start", 5, status="timeout" if error is None else "")
            motion = ["far", "near"] if not k else ["near", "far"]
            for i in range(1 if j == 0 else 2):
                event("lens_move_start", 10+i*30, motion[i])
                event("lens_move_end", 30+i*30, motion[i])
            if error is not None:
                t = 76 + j*8 + k*12
                event("focus_confirm", t)
                event("release", t+15)
                event("exposure_start", t+40+j)
                event("exposure_end", t+45+j)
                event("preview_ready", t+125+j)
    csv_file(directory/"frames.csv", frames)
    csv_file(directory/"events.csv", events)
