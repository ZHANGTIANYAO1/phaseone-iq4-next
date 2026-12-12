#!/usr/bin/env python3
"""Explicitly simulated paired RAW matrix; no camera/ISO calibration evidence."""
import argparse
import csv
import json
from pathlib import Path

import numpy as np

import calibration as cal


def header():
    return {"schema": "iq4af.calibration.v1", "evidence_class": "simulation",
            "camera_id": "simulated-iq4-layout-small", "lens_id": "simulated-fixed-lens",
            "firmware": "simulation-not-firmware", "raw_mode": "synthetic-unsubtracted-cfa16le",
            "decoder_id": "numpy-simulation-no-decoder", "clock_id": "simulation-monotonic-ns",
            "monitor_id": "simulation-fixed-irradiance",
            "layout": {"sensor_size": [128, 128], "active": [2, 2, 124, 124],
                       "analysis_roi": [2, 2, 124, 124], "format": "cfa16le"},
            "code_domain": {"black_tag21d": 1024, "white_code": 65532,
                            "white_kind": "nominal_unverified", "black_subtracted": False},
            "policy": {"exposure_ns": 10000000, "exposure_rtol": .005, "aperture_f": 8.0,
                       "aperture_atol": .01, "temperature_atol_c": .5, "pair_temperature_atol_c": .1,
                       "illumination_rtol": .01, "pair_gap_max_ns": 1000000000, "clip_fraction_fit_limit": .001},
            "iso_values": list(cal.ISOS), "temperatures": [20.0, 30.0],
            "levels": [{"kind": "dark", "id": "dark", "monitor": 0.0}] +
                      [{"kind": "flat", "id": "flat%02d" % i, "monitor": float(value)} for i, value in
                       enumerate([50, 200, 800, 3200, 12800, 51200, 200000, 400000])] +
                      [{"kind": "gray", "id": "gray", "monitor": 3200.0}],
            "gray_rois": [{"id": "gray%02d" % i, "rect": [2 + 20 * i, 2, 20 if i < 5 else 24, 124],
                           "reflectance": value} for i, value in enumerate([.01, .03, .1, .18, .45, .9])], "pairs": []}


def reference(path, base, kind=None):
    result = {"path": str(path.relative_to(base)), "sha256": cal.digest(path), "bytes": path.stat().st_size}
    if kind is not None: result["kind"] = kind
    return result


def generate(output, seed=11939):
    output = cal.new_directory(output)
    data = output / "captures"
    data.mkdir()
    doc = header()
    yy, xx = np.indices((128, 128))
    phase = (yy % 2) * 2 + xx % 2
    factors = np.array([.95, 1.0, 1.02, .98])[phase]
    dark = np.array([1024, 1031, 1040, 1019])[phase]
    fixed_pattern = 1.5 * np.sin(yy * .2) + 1.0 * np.cos(xx * .17)
    checklist = []
    counter = 0
    for iso in cal.ISOS:
        for temperature in doc["temperatures"]:
            for level in doc["levels"]:
                pid = "iso%04d-t%02d-%s" % (iso, temperature, level["id"])
                pair = {"pair_id": pid, "iso": iso, "temperature_target_c": temperature,
                        "level_id": level["id"], "frames": []}
                for index in range(2):
                    fid = pid + ("-a" if index == 0 else "-b")
                    rng = np.random.default_rng(seed + counter)
                    observed_monitor = level["monitor"] * (1 + (-1 if index == 0 else 1) * .001)
                    irradiance = np.full((128, 128), observed_monitor)
                    if level["kind"] == "gray":
                        irradiance[:] = 0
                        for roi in doc["gray_rois"]:
                            x, y, w, h = roi["rect"]
                            irradiance[y:y+h, x:x+w] = observed_monitor * roi["reflectance"]
                    gain = .25 * (iso / 50) * factors
                    signal = gain * irradiance
                    read_sigma = np.array([3.0, 3.5, 4.0, 4.5])[phase] * (1 + .004 * (temperature - 20))
                    noise = rng.normal(size=signal.shape) * np.sqrt(read_sigma ** 2 + gain * signal)
                    values = dark + .15 * (temperature - 20) + fixed_pattern + signal + noise
                    raw_path = data / (fid + ".u16")
                    np.clip(np.rint(values), 0, 65532).astype("<u2").tofile(raw_path)
                    source_path = data / (fid + ".source.json")
                    cal.save(source_path, {"evidence_class": "simulation", "frame_id": fid,
                                           "seed": seed + counter, "model": "Gaussian approximation of read plus signal-dependent variance",
                                           "truth": {"gain_factor": .25 * (iso / 50), "temperature_c": temperature}})
                    raw_ref, source_ref = reference(raw_path, output), reference(source_path, output, "synthetic")
                    start = 1000000000 + counter * 100000000
                    metadata = {"schema": "iq4af.calibration-frame.v1", "frame_id": fid, "pair_id": pid,
                                "iso": iso, "temperature_c": temperature + (-.03 if index == 0 else .03),
                                "temperature_kind": "simulation", "clock_id": doc["clock_id"],
                                "exposure_start_ns": [start - 1000, start + 1000],
                                "exposure_end_ns": [start + 10000000 - 1000, start + 10000000 + 1000],
                                "exposure_kind": "simulation", "aperture_f": 8.0,
                                "monitor_value": observed_monitor, "monitor_kind": "simulation",
                                "raw_sha256": raw_ref["sha256"], "source_sha256": source_ref["sha256"],
                                "black_subtracted": False}
                    metadata.update({key: doc[key] for key in ("camera_id", "lens_id", "firmware", "raw_mode", "decoder_id", "monitor_id")})
                    metadata_path = data / (fid + ".metadata.json")
                    cal.save(metadata_path, metadata)
                    pair["frames"].append({"frame_id": fid, "raw": raw_ref, "source": source_ref,
                                           "metadata": reference(metadata_path, output)})
                    checklist.append([pid, fid, iso, temperature, level["kind"], level["id"], "A" if index == 0 else "B",
                                      doc["policy"]["exposure_ns"], doc["policy"]["aperture_f"], level["monitor"],
                                      raw_ref["path"], source_ref["path"], str(metadata_path.relative_to(output))])
                    counter += 1
                doc["pairs"].append(pair)
    cal.save(output / "manifest.json", doc)
    with (output / "capture-checklist.csv").open("x", newline="", encoding="utf-8") as stream:
        writer = csv.writer(stream)
        writer.writerow(["pair_id", "frame_id", "iso", "temperature_target_c", "kind", "level_id", "pair_member",
                         "fixed_requested_exposure_ns", "fixed_aperture_f", "reference_monitor", "raw_path", "source_path", "metadata_path"])
        writer.writerows(checklist)
    cal.save(output / "generator.json", {"schema": "iq4af.calibration-simulation.v1", "evidence_class": "simulation",
                                        "source_sha256": cal.digest(Path(__file__).resolve()), "numpy": np.__version__,
                                        "seed": seed, "pairs": len(doc["pairs"]), "frames": counter,
                                        "gain_truth_dn_per_simulated_electron_iso50": .25,
                                        "phase_gain_factors": [.95, 1, 1.02, .98], "dark_mean_thermal_dn_per_c": .15,
                                        "limitations": ["Small artificial geometry; not IQ4 RAW capture.",
                                                        "ISO, temperature, monitor and exposure are simulated labels, not measurements.",
                                                        "Gaussian signal-dependent noise is not a verified sensor noise model.",
                                                        "Clipping at 65532 is chosen by the generator, not a physical white-point finding."]})
    return output / "manifest.json"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output", required=True)
    parser.add_argument("--seed", type=int, default=11939)
    args = parser.parse_args()
    print(generate(args.output, args.seed))


if __name__ == "__main__": main()
