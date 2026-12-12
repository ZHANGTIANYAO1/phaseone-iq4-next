#!/usr/bin/env python3
"""Paired RAW capture-matrix validation and fixed-ROI temporal statistics.

Synthetic inputs only. Use a fresh output directory. Hash binding authenticates bytes, not measurement provenance.
"""
import argparse
from collections import Counter
from hashlib import sha256
import itertools
import json
import math
from pathlib import Path

import numpy as np

HERE = Path(__file__).resolve().parent
ISOS = [50, 100, 200, 320, 400, 500, 640, 800, 1000, 1250, 1600, 3200]
PHASES = ("EE", "EO", "OE", "OO")
MAX_NS = (1 << 63) - 1
TOP = {"schema", "evidence_class", "camera_id", "lens_id", "firmware", "raw_mode", "decoder_id", "clock_id",
       "monitor_id", "layout", "code_domain", "policy", "iso_values", "temperatures", "levels", "gray_rois", "pairs"}
META = {"schema", "frame_id", "pair_id", "iso", "temperature_c", "temperature_kind", "clock_id",
        "exposure_start_ns", "exposure_end_ns", "exposure_kind", "aperture_f", "monitor_value", "monitor_kind",
        "camera_id", "lens_id", "firmware", "raw_mode", "decoder_id", "monitor_id",
        "raw_sha256", "source_sha256", "black_subtracted"}
POLICY = {"exposure_ns", "exposure_rtol", "aperture_f", "aperture_atol", "temperature_atol_c",
          "pair_temperature_atol_c", "illumination_rtol", "pair_gap_max_ns", "clip_fraction_fit_limit"}


def digest(path):
    state = sha256()
    with Path(path).open("rb") as stream:
        for block in iter(lambda: stream.read(1 << 20), b""):
            state.update(block)
    return state.hexdigest()


def unique(pairs):
    result = dict(pairs)
    if len(result) != len(pairs):
        raise ValueError("duplicate JSON field")
    return result


def load(path):
    return json.loads(Path(path).read_text(encoding="utf-8-sig"), object_pairs_hook=unique,
                      parse_constant=lambda value: (_ for _ in ()).throw(ValueError("nonfinite JSON number")))


def save(path, data):
    with Path(path).open("x", encoding="utf-8") as stream:
        json.dump(data, stream, ensure_ascii=False, indent=2, allow_nan=False)
        stream.write("\n")


def number(value, low=None, high=None):
    if type(value) not in (int, float):
        return False
    if low is not None and value < low or high is not None and value > high:
        return False
    try:
        return math.isfinite(value)
    except OverflowError:
        return False


def label(value):
    return type(value) is str and value.strip() == value and value.lower() not in ("", "none", "unknown")


def exact(value, keys):
    return type(value) is dict and set(value) == set(keys)


def rect(value, bounds):
    if type(value) is not list or len(value) != 4 or any(type(v) is not int for v in value):
        return False
    x, y, w, h = value
    bx, by, bw, bh = bounds
    return w >= 8 and h >= 8 and x >= bx and y >= by and x + w <= bx + bw and y + h <= by + bh


def interval(value):
    return type(value) is list and len(value) == 2 and all(type(v) is int and 0 <= v <= MAX_NS for v in value) and value[0] <= value[1]


def new_directory(path):
    path = Path(path).resolve()
    path.mkdir(parents=True, exist_ok=False)
    return path


def validate_manifest(path):
    """Return (JSON report, validated pair records, document).

    No incomplete/invalid matrix is eligible for statistical gain comparison.
    Header errors stop the check; frame/pair errors accumulate with locations.
    """
    path = Path(path).resolve()
    issues, pins, records = [], {}, []
    def fail(code, where, detail=""):
        issues.append({"code": code, "where": where, "detail": detail})
    doc = load(path)
    report = {"schema": "iq4af.calibration-validation.v1", "execution": "host", "acquisition_performed": False,
              "physical_hardware_tested": False, "manifest_sha256": digest(path), "issues": issues}
    def finish():
        report.update(valid=not issues, validated_pairs=len(records), issue_counts=dict(Counter(i["code"] for i in issues)),
                      file_pins=pins, input_evidence=doc.get("evidence_class") if type(doc) is dict else None,
                      scope="Byte/metadata consistency and declared capture constraints; provenance is not independently authenticated.")
        return report, records, doc
    if not exact(doc, TOP) or doc["schema"] != "iq4af.calibration.v1":
        fail("invalid_manifest", "header"); return finish()
    if doc["evidence_class"] != "simulation":
        fail("invalid_evidence", "header"); return finish()
    for key in ("camera_id", "lens_id", "firmware", "raw_mode", "decoder_id", "clock_id", "monitor_id"):
        if not label(doc[key]): fail("missing_identity", key)
    if doc["iso_values"] != ISOS or any(type(v) is not int for v in doc["iso_values"]):
        fail("required_12_iso_matrix", "iso_values")
    policy = doc["policy"]
    if not exact(policy, POLICY) or not all(number(v, 0) for v in policy.values()):
        fail("invalid_policy", "policy"); return finish()
    if (type(policy["exposure_ns"]) is not int or not 0 < policy["exposure_ns"] <= MAX_NS or
            type(policy["pair_gap_max_ns"]) is not int or policy["pair_gap_max_ns"] <= 0 or
            not 0 <= policy["exposure_rtol"] <= .1 or not 0 <= policy["illumination_rtol"] <= .1 or
            not 0 <= policy["clip_fraction_fit_limit"] <= .01 or policy["aperture_f"] <= 0 or
            policy["temperature_atol_c"] <= 0 or policy["pair_temperature_atol_c"] <= 0):
        fail("invalid_policy", "policy")
    temperatures = doc["temperatures"]
    if (type(temperatures) is not list or len(temperatures) < 2 or
            any(not number(t, -80, 120) for t in temperatures) or len(set(temperatures)) != len(temperatures) or
            any(abs(a - b) <= 2 * policy["temperature_atol_c"] for a, b in itertools.combinations(temperatures, 2))):
        fail("invalid_temperature_bins", "temperatures")
    layout = doc["layout"]
    if not exact(layout, {"sensor_size", "active", "analysis_roi", "format"}):
        fail("invalid_layout", "layout"); return finish()
    size = layout["sensor_size"]
    if (type(size) is not list or len(size) != 2 or any(type(v) is not int or not 16 <= v <= 20000 for v in size) or
            layout["format"] != "cfa16le"):
        fail("invalid_layout", "layout"); return finish()
    if not rect(layout["active"], [0, 0] + size) or not rect(layout["analysis_roi"], layout["active"]):
        fail("invalid_roi", "layout")
    elif min(layout["analysis_roi"][2:]) < 64 or max(layout["analysis_roi"][2:]) > 2048:
        fail("invalid_analysis_roi_size", "layout")
    if issues: return finish()
    domain = doc["code_domain"]
    if (not exact(domain, {"black_tag21d", "white_code", "white_kind", "black_subtracted"}) or
            type(domain["black_tag21d"]) is not int or not 0 <= domain["black_tag21d"] < 65532 or
            domain["white_code"] != 65532 or type(domain["white_code"]) is not int or
            domain["white_kind"] != "nominal_unverified" or domain["black_subtracted"] is not False):
        fail("invalid_raw_code_domain", "code_domain")
    levels = doc["levels"]
    valid_levels = (type(levels) is list and all(exact(level, {"kind", "id", "monitor"}) and label(level["id"]) and
                    level["kind"] in ("dark", "flat", "gray") and number(level["monitor"], 0) and
                    (level["monitor"] == 0 if level["kind"] == "dark" else level["monitor"] > 0) for level in levels))
    if not valid_levels:
        fail("invalid_levels", "levels"); return finish()
    if (len({level["id"] for level in levels}) != len(levels) or
            sum(l["kind"] == "dark" for l in levels) != 1 or sum(l["kind"] == "gray" for l in levels) != 1 or
            sum(l["kind"] == "flat" for l in levels) < 3 or
            len({l["monitor"] for l in levels if l["kind"] == "flat"}) != sum(l["kind"] == "flat" for l in levels)):
        fail("incomplete_or_duplicate_levels", "levels")
    rois = doc["gray_rois"]
    if (type(rois) is not list or len(rois) < 3 or any(not exact(r, {"id", "rect", "reflectance"}) or
            not label(r["id"]) or not rect(r["rect"], layout["active"]) or min(r["rect"][2:]) < 16 or max(r["rect"][2:]) > 2048 or
            not number(r["reflectance"], .0001, 1) for r in rois)):
        fail("invalid_gray_rois", "gray_rois")
    else:
        if len({r["id"] for r in rois}) != len(rois) or len({r["reflectance"] for r in rois}) != len(rois):
            fail("duplicate_gray_roi", "gray_rois")
        for a, b in itertools.combinations(rois, 2):
            x, y, w, h = a["rect"]; u, v, s, t = b["rect"]
            if max(x, u) < min(x + w, u + s) and max(y, v) < min(y + h, v + t):
                fail("overlapping_gray_rois", "gray_rois")
    if issues: return finish()
    level_by_id = {level["id"]: level for level in levels}
    expected = set(itertools.product(ISOS, temperatures, level_by_id))
    report["required_pairs"] = len(expected)
    report["required_frames"] = 2 * len(expected)
    pairs = doc["pairs"]
    if type(pairs) is not list:
        fail("invalid_pairs", "pairs"); return finish()
    observed, pair_ids, frame_ids, source_paths, source_hashes, raw_paths, times = set(), set(), set(), set(), set(), set(), []
    def file_record(record, where, source=False):
        keys = {"path", "sha256", "bytes"} | ({"kind"} if source else set())
        if not exact(record, keys):
            fail("invalid_file_record", where); return None
        text, expected_hash = record["path"], record["sha256"]
        if (not label(text) or "://" in text or type(expected_hash) is not str or len(expected_hash) != 64 or
                any(c not in "0123456789abcdef" for c in expected_hash) or
                type(record["bytes"]) is not int or record["bytes"] <= 0):
            fail("invalid_file_reference", where); return None
        try:
            resolved = (path.parent / text).resolve()
            if not resolved.is_file() or resolved.stat().st_size != record["bytes"]:
                fail("file_missing_or_size", where); return None
            actual = digest(resolved)
            if actual != expected_hash:
                fail("file_hash_mismatch", where); return None
            pins[str(resolved)] = actual
            return resolved
        except (OSError, ValueError) as error:
            fail("file_reference_error", where, str(error)); return None
    for pair_index, pair in enumerate(pairs):
        where = "pairs[%d]" % pair_index
        before = len(issues)
        if not exact(pair, {"pair_id", "iso", "temperature_target_c", "level_id", "frames"}):
            fail("invalid_pair", where); continue
        pid = pair["pair_id"]
        if not label(pid) or pid in pair_ids:
            fail("duplicate_or_missing_pair_id", where)
        pair_ids.add(pid) if type(pid) is str else None
        if (type(pair["iso"]) is not int or pair["iso"] not in ISOS or not number(pair["temperature_target_c"]) or
                not label(pair["level_id"])):
            fail("invalid_matrix_coordinate", where); continue
        key = (pair["iso"], pair["temperature_target_c"], pair["level_id"])
        if key not in expected:
            fail("unexpected_matrix_cell", where); continue
        if key in observed: fail("duplicate_matrix_cell", where)
        observed.add(key)
        frames, data, sources = pair["frames"], [], []
        if type(frames) is not list or len(frames) != 2:
            fail("not_exactly_two_independent_frames", where); continue
        for index, frame in enumerate(frames):
            fw = where + ".frames[%d]" % index
            if not exact(frame, {"frame_id", "raw", "source", "metadata"}) or not label(frame["frame_id"]):
                fail("invalid_frame", fw); continue
            fid = frame["frame_id"]
            if fid in frame_ids: fail("duplicate_frame_id", fw)
            frame_ids.add(fid)
            raw = file_record(frame["raw"], fw + ".raw")
            original = file_record(frame["source"], fw + ".source", True)
            metadata_path = file_record(frame["metadata"], fw + ".metadata")
            if raw is None or original is None or metadata_path is None: continue
            if raw in raw_paths: fail("reused_raw_file", fw)
            if original in source_paths: fail("reused_original_capture", fw)
            if frame["source"]["sha256"] in source_hashes: fail("reused_original_bytes", fw)
            raw_paths.add(raw); source_paths.add(original)
            source_hashes.add(frame["source"]["sha256"])
            if frame["raw"]["bytes"] != 2 * size[0] * size[1]: fail("raw_geometry_byte_count", fw)
            if frame["metadata"]["bytes"] > 1 << 20:
                fail("oversized_metadata", fw); continue
            try:
                m = load(metadata_path)
            except (OSError, ValueError) as error:
                fail("invalid_frame_metadata", fw, str(error)); continue
            if not exact(m, META) or m["schema"] != "iq4af.calibration-frame.v1":
                fail("invalid_frame_metadata", fw); continue
            for name in ("camera_id", "lens_id", "firmware", "raw_mode", "decoder_id", "clock_id", "monitor_id"):
                if m[name] != doc[name]: fail("capture_binding_mismatch", fw + "." + name)
            if (m["frame_id"] != fid or m["pair_id"] != pid or type(m["iso"]) is not int or m["iso"] != pair["iso"] or
                    m["raw_sha256"] != frame["raw"]["sha256"] or m["source_sha256"] != frame["source"]["sha256"] or
                    m["black_subtracted"] is not False):
                fail("metadata_identity_or_domain_mismatch", fw)
            kinds = ("simulation",) * 3
            if (m["temperature_kind"], m["exposure_kind"], m["monitor_kind"]) != kinds:
                fail("unproven_measurement_kind", fw)
            if frame["source"]["kind"] != "synthetic":
                fail("source_evidence_kind_mismatch", fw)
            start, end = m["exposure_start_ns"], m["exposure_end_ns"]
            if not interval(start) or not interval(end) or start[1] >= end[0]:
                fail("invalid_optical_interval", fw)
            else:
                duration = (end[0] - start[1], end[1] - start[0])
                target, tol = policy["exposure_ns"], policy["exposure_rtol"]
                if duration[0] < target * (1 - tol) or duration[1] > target * (1 + tol):
                    fail("actual_exposure_outside_fixed_target", fw)
                times.append((start[0], end[1], fid))
            if not number(m["aperture_f"], .1) or abs(m["aperture_f"] - policy["aperture_f"]) > policy["aperture_atol"]:
                fail("aperture_changed", fw)
            if (not number(m["temperature_c"], -80, 120) or
                    abs(m["temperature_c"] - pair["temperature_target_c"]) > policy["temperature_atol_c"]):
                fail("temperature_outside_bin", fw)
            target_monitor = level_by_id[pair["level_id"]]["monitor"]
            if (not number(m["monitor_value"], 0) or
                    abs(m["monitor_value"] - target_monitor) > policy["illumination_rtol"] * target_monitor):
                fail("illumination_changed", fw)
            data.append((raw, m)); sources.append(original)
        if len(data) == 2:
            a, b = (item[1] for item in data)
            if number(a["temperature_c"]) and number(b["temperature_c"]) and abs(a["temperature_c"] - b["temperature_c"]) > policy["pair_temperature_atol_c"]:
                fail("pair_temperature_drift", where)
            if interval(a["exposure_end_ns"]) and interval(b["exposure_start_ns"]) and interval(a["exposure_start_ns"]):
                if a["exposure_end_ns"][1] >= b["exposure_start_ns"][0]: fail("pair_capture_order", where)
                if b["exposure_start_ns"][1] - a["exposure_start_ns"][0] > policy["pair_gap_max_ns"]:
                    fail("pair_gap_exceeded", where)
            if number(a["monitor_value"], 0) and number(b["monitor_value"], 0):
                if abs(a["monitor_value"] - b["monitor_value"]) > policy["illumination_rtol"] * max(a["monitor_value"], b["monitor_value"]):
                    fail("pair_illumination_drift", where)
        if len(issues) == before and len(data) == 2:
            records.append({"pair_id": pid, "iso": pair["iso"], "temperature_target_c": pair["temperature_target_c"],
                            "level": level_by_id[pair["level_id"]], "raw_paths": [str(item[0]) for item in data],
                            "metadata": [item[1] for item in data]})
    missing = sorted(expected - observed)
    report["missing_cells"] = [{"iso": iso, "temperature_c": temperature, "level": level} for iso, temperature, level in missing]
    if missing: fail("incomplete_capture_matrix", "pairs", "%d cells missing" % len(missing))
    times.sort()
    if any(a[1] >= b[0] for a, b in zip(times, times[1:])):
        fail("overlapping_capture_intervals", "frames")
    return finish()


def phase_view(raw, region, phase):
    x, y, width, height = region
    row, col = divmod(phase, 2)
    return raw[y + (row - y) % 2:y + height:2, x + (col - x) % 2:x + width:2]


def paired_stats(a, b, black, white, seed=0, bootstrap=128):
    if (not isinstance(a, np.ndarray) or not isinstance(b, np.ndarray) or a.shape != b.shape or a.ndim != 2 or a.size < 64 or
            a.dtype.kind not in ("u", "i") or b.dtype.kind not in ("u", "i") or
            min(a.min(), b.min()) < 0 or max(a.max(), b.max()) > 65535):
        raise ValueError("paired phase ROI needs identical 2D shapes and >=64 pixels")
    if not number(black, 0, 65535) or not number(white, 0, 65535) or black >= white or type(bootstrap) is not int or bootstrap < 32:
        raise ValueError("invalid code markers or bootstrap count")
    a, b = a.astype(np.float64), b.astype(np.float64)
    mean, difference = (a + b) * .5, a - b
    variance = float(difference.var(ddof=1) * .5)
    row = mean.mean(axis=1) - mean.mean()
    col = mean.mean(axis=0) - mean.mean()
    edge = max(4, math.ceil(max(a.shape) / 16))
    height, width = a.shape[0] // edge * edge, a.shape[1] // edge * edge
    if not height or not width:
        edge = min(a.shape)
        height, width = a.shape[0] // edge * edge, a.shape[1] // edge * edge
    def block_means(image):
        return image[:height, :width].reshape(height // edge, edge, width // edge, edge).mean(axis=(1, 3)).ravel()
    m, d, d2 = block_means(mean), block_means(difference), block_means(difference * difference)
    rng = np.random.default_rng(seed)
    indices = rng.integers(0, len(m), (bootstrap, len(m)))
    boot_mean = m[indices].mean(axis=1)
    boot_d = d[indices].mean(axis=1)
    boot_var = np.maximum(0, d2[indices].mean(axis=1) - boot_d * boot_d) * (height * width) / (height * width - 1) * .5
    return {"pixels_per_frame": int(a.size), "mean_a": float(a.mean()), "mean_b": float(b.mean()),
            "pair_mean_raw": float(mean.mean()), "pair_mean_difference": float(difference.mean()),
            "temporal_variance_dn2": variance, "temporal_sigma_dn": math.sqrt(variance),
            "mean_ci95_block_bootstrap": np.percentile(boot_mean, [2.5, 97.5]).tolist(),
            "variance_ci95_block_bootstrap": np.percentile(boot_var, [2.5, 97.5]).tolist(),
            "bootstrap_phase_block_edge": edge, "bootstrap_pixels": height * width,
            "bootstrap_replicates": bootstrap, "spatial_sd_of_pair_mean": float(mean.std(ddof=1)),
            "row_offset_dn": row.tolist(), "column_offset_dn": col.tolist(),
            "row_offset_rms_dn": float(np.sqrt(np.mean(row * row))), "column_offset_rms_dn": float(np.sqrt(np.mean(col * col))),
            "at_or_above_nominal_white": int(np.count_nonzero(a >= white) + np.count_nonzero(b >= white)),
            "below_black_tag": int(np.count_nonzero(a < black) + np.count_nonzero(b < black)),
            "clipped_fraction": float((np.count_nonzero(a >= white) + np.count_nonzero(b >= white)) / (2 * a.size)),
            "identical_pair_pixels": bool(np.array_equal(a, b)), "raw_min": int(min(a.min(), b.min())),
            "raw_max": int(max(a.max(), b.max()))}


def analyze(manifest, output):
    output = new_directory(output)
    validation, records, doc = validate_manifest(manifest)
    save(output / "validation.json", validation)
    if not validation["valid"]:
        raise ValueError("capture matrix rejected; see validation.json")
    layout, domain = doc["layout"], doc["code_domain"]
    rows = []
    for pair in records:
        raw = [np.memmap(path, mode="r", dtype="<u2", shape=tuple(layout["sensor_size"][::-1])) for path in pair["raw_paths"]]
        regions = doc["gray_rois"] if pair["level"]["kind"] == "gray" else [{"id": "analysis", "rect": layout["analysis_roi"], "reflectance": None}]
        for region in regions:
            phases = {}
            for phase, label in enumerate(PHASES):
                seed = int.from_bytes(sha256((pair["pair_id"] + region["id"] + label).encode()).digest()[:8], "big")
                phases[label] = paired_stats(*(phase_view(image, region["rect"], phase) for image in raw),
                                            domain["black_tag21d"], domain["white_code"], seed)
            row = {key: pair[key] for key in ("pair_id", "iso", "temperature_target_c", "level")}
            row.update(region=region, phases=phases, actual_temperature_mean_c=float(np.mean([m["temperature_c"] for m in pair["metadata"]])))
            rows.append(row)
        del raw
    fits = []
    for iso, temperature, phase in itertools.product(ISOS, doc["temperatures"], PHASES):
        subset = [row for row in rows if row["iso"] == iso and row["temperature_target_c"] == temperature]
        dark = next(row["phases"][phase] for row in subset if row["level"]["kind"] == "dark")
        usable = [row for row in subset if row["level"]["kind"] == "flat" and
                  row["phases"][phase]["clipped_fraction"] <= doc["policy"]["clip_fraction_fit_limit"] and
                  not row["phases"][phase]["identical_pair_pixels"]]
        points = [(row["phases"][phase]["pair_mean_raw"] - dark["pair_mean_raw"], row["phases"][phase]["temporal_variance_dn2"]) for row in usable]
        points = [(x, y) for x, y in points if x > 0]
        result = {"iso": iso, "temperature_c": temperature, "phase": phase, "unsaturated_flat_levels": len(points),
                  "dark_mean_raw": dark["pair_mean_raw"], "dark_temporal_sigma_dn": dark["temporal_sigma_dn"],
                  "physical_gain_proven": False, "method": "unweighted variance vs dark-subtracted mean, descriptive Poisson-model candidate only"}
        if len({x for x, _ in points}) >= 3:
            x, y = np.array(points).T
            slope = float(np.sum((x - x.mean()) * (y - y.mean())) / np.sum((x - x.mean()) ** 2))
            intercept = float(y.mean() - slope * x.mean())
            result.update(variance_signal_slope=slope, intercept_dn2=intercept,
                          residual_rms_dn2=float(np.sqrt(np.mean((y - slope * x - intercept) ** 2))))
        else:
            result["fit_unavailable"] = "need at least three distinct positive unsaturated flat signals"
        fits.append(result)
    relative, thermal, gray = [], [], []
    def lookup(iso, temperature, kind, phase, level_id=None):
        return [row for row in rows if row["iso"] == iso and row["temperature_target_c"] == temperature and
                row["level"]["kind"] == kind and (level_id is None or row["level"]["id"] == level_id)]
    for temperature, phase in itertools.product(doc["temperatures"], PHASES):
        reference_dark = lookup(50, temperature, "dark", phase)[0]["phases"][phase]["pair_mean_raw"]
        for iso in ISOS:
            dark_mean = lookup(iso, temperature, "dark", phase)[0]["phases"][phase]["pair_mean_raw"]
            for row in lookup(iso, temperature, "flat", phase):
                reference = lookup(50, temperature, "flat", phase, row["level"]["id"])[0]["phases"][phase]
                measured = row["phases"][phase]
                denominator = reference["pair_mean_raw"] - reference_dark
                result = {"iso": iso, "temperature_c": temperature, "phase": phase, "level_id": row["level"]["id"],
                          "certified_iso_gain": False}
                if (denominator > 0 and reference["clipped_fraction"] <= doc["policy"]["clip_fraction_fit_limit"] and
                        measured["clipped_fraction"] <= doc["policy"]["clip_fraction_fit_limit"]):
                    result["response_ratio_to_iso50"] = (measured["pair_mean_raw"] - dark_mean) / denominator
                else:
                    result["unavailable"] = "nonpositive reference signal or nominal clipping"
                relative.append(result)
    for iso, phase in itertools.product(ISOS, PHASES):
        dark_rows = sorted((row for row in rows if row["iso"] == iso and row["level"]["kind"] == "dark"),
                           key=lambda row: row["actual_temperature_mean_c"])
        first, last = dark_rows[0], dark_rows[-1]
        delta = last["actual_temperature_mean_c"] - first["actual_temperature_mean_c"]
        thermal.append({"iso": iso, "phase": phase, "observed_temperature_span_c": delta,
                        "endpoint_dark_mean_change_dn": last["phases"][phase]["pair_mean_raw"] - first["phases"][phase]["pair_mean_raw"],
                        "endpoint_dark_sigma_change_dn": last["phases"][phase]["temporal_sigma_dn"] - first["phases"][phase]["temporal_sigma_dn"],
                        "temperature_law_proven": False})
    for iso, temperature, phase in itertools.product(ISOS, doc["temperatures"], PHASES):
        dark_mean = lookup(iso, temperature, "dark", phase)[0]["phases"][phase]["pair_mean_raw"]
        candidates = lookup(iso, temperature, "gray", phase)
        usable = [row for row in candidates if row["phases"][phase]["clipped_fraction"] <= doc["policy"]["clip_fraction_fit_limit"]]
        result = {"iso": iso, "temperature_c": temperature, "phase": phase, "usable_patches": len(usable),
                  "reflectance_provenance": "declared input; not independently certified", "physical_linearity_proven": False}
        if len(usable) >= 3:
            x = np.array([row["region"]["reflectance"] for row in usable])
            y = np.array([row["phases"][phase]["pair_mean_raw"] - dark_mean for row in usable])
            slope = float(np.sum((x - x.mean()) * (y - y.mean())) / np.sum((x - x.mean()) ** 2))
            intercept = float(y.mean() - slope * x.mean())
            result.update(slope_dn_per_declared_reflectance=slope, intercept_dn=intercept,
                          residual_rms_dn=float(np.sqrt(np.mean((y - slope * x - intercept) ** 2))))
        else: result["unavailable"] = "need three unsaturated patches"
        gray.append(result)
    if (digest(manifest) != validation["manifest_sha256"] or
            any(digest(path) != expected for path, expected in validation["file_pins"].items())):
        raise ValueError("capture input changed during analysis")
    report = {"schema": "iq4af.calibration-statistics.v1", "execution": "host", "input_evidence": doc["evidence_class"],
              "physical_hardware_tested": False, "acquisition_performed": False, "validation_sha256": digest(output / "validation.json"),
              "source_sha256": digest(Path(__file__).resolve()), "numpy": np.__version__, "paired_region_statistics": rows,
              "per_iso_temperature_phase_fits": fits, "relative_response_to_iso50": relative,
              "temperature_endpoint_comparisons": thermal, "gray_patch_descriptive_fits": gray,
              "phase_order": list(PHASES), "white_is_physical_saturation": False,
              "all_inputs_unchanged": True, "statistics_scope": "Declared fixed ROIs only, full-sensor parity; full-frame clipping not scanned.",
              "limits": ["Capture provenance, optical-clock mapping and illumination monitor calibration remain caller responsibilities.",
                         "ISO labels are not gain measurements; variance/signal fits require valid Poisson/linearity assumptions.",
                         "Nominal 65532 is an absolute code marker, not measured physical white or the LibRaw signal span 64508.",
                         "Row/column profiles include illumination/scene nonuniformity; they are not pure electronics bias.",
                         "Block-bootstrap intervals assume approximately independent blocks; one pair is not a population noise model.",
                         "Two temperature bins do not establish a temperature law; no real capture was performed by this tool."]}
    save(output / "statistics.json", report)
    return report


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    for name in ("validate", "analyze"):
        p = sub.add_parser(name)
        p.add_argument("--manifest", required=True)
        p.add_argument("--output", required=True)
    args = parser.parse_args()
    if args.command == "validate":
        out = new_directory(args.output)
        result = validate_manifest(args.manifest)[0]
        save(out / "validation.json", result)
        print(json.dumps({key: result.get(key) for key in ("valid", "required_pairs", "validated_pairs", "issue_counts")}))
        return 0 if result["valid"] else 1
    result = analyze(args.manifest, args.output)
    print(json.dumps({"region_pairs": len(result["paired_region_statistics"]), "fits": len(result["per_iso_temperature_phase_fits"])}))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
