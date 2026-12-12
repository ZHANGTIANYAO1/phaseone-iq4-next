"""Contract and numeric checks; all generated data are explicitly simulated."""
import copy
import json
from pathlib import Path
import tempfile
import unittest

import numpy as np

import calibration as cal
import simulate


class MatrixTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temporary = tempfile.TemporaryDirectory(prefix="tests-")
        cls.base = Path(cls.temporary.name)
        cls.manifest = simulate.generate(cls.base / "simulation")
        cls.original = cal.load(cls.manifest)
        cls.serial = 0

    @classmethod
    def tearDownClass(cls): cls.temporary.cleanup()

    def document(self):
        doc = copy.deepcopy(self.original)
        for pair in doc["pairs"]:
            for frame in pair["frames"]:
                for kind in ("raw", "source", "metadata"):
                    frame[kind]["path"] = str((self.manifest.parent / frame[kind]["path"]).resolve())
        return doc

    def path(self, suffix):
        type(self).serial += 1
        return self.base / ("case%03d-" % type(self).serial + suffix)

    def check(self, doc, expected):
        manifest = self.path("manifest.json")
        cal.save(manifest, doc)
        result = cal.validate_manifest(manifest)[0]
        self.assertFalse(result["valid"], result)
        self.assertIn(expected, result["issue_counts"], result["issue_counts"])
        return result

    def metadata(self, doc, change, pair=0, member=0):
        frame = doc["pairs"][pair]["frames"][member]
        item = cal.load(frame["metadata"]["path"])
        change(item)
        target = self.path("metadata.json")
        cal.save(target, item)
        frame["metadata"] = {"path": str(target), "bytes": target.stat().st_size, "sha256": cal.digest(target)}

    def test_complete_matrix(self):
        result, rows, _ = cal.validate_manifest(self.manifest)
        self.assertTrue(result["valid"], result["issues"])
        self.assertEqual((result["required_pairs"], result["required_frames"], len(rows)), (240, 480, 240))
        self.assertEqual(len(result["file_pins"]), 1440)

    def test_missing_iso(self):
        doc = self.document(); doc["pairs"] = [p for p in doc["pairs"] if p["iso"] != 3200]
        result = self.check(doc, "incomplete_capture_matrix")
        self.assertEqual(len(result["missing_cells"]), 20)

    def test_incomplete_pair(self):
        doc = self.document(); doc["pairs"][0]["frames"].pop()
        self.check(doc, "not_exactly_two_independent_frames")

    def test_duplicate_cell(self):
        doc = self.document(); doc["pairs"].append(copy.deepcopy(doc["pairs"][0]))
        self.check(doc, "duplicate_matrix_cell")

    def test_reused_raw_and_source(self):
        doc = self.document(); doc["pairs"][0]["frames"][1] = copy.deepcopy(doc["pairs"][0]["frames"][0])
        result = self.check(doc, "reused_raw_file")
        self.assertIn("reused_original_capture", result["issue_counts"])
        self.assertIn("reused_original_bytes", result["issue_counts"])

    def test_distinct_path_cannot_reuse_original_bytes(self):
        doc = self.document(); first, second = doc["pairs"][0]["frames"]
        duplicate = self.path("original.json"); duplicate.write_bytes(Path(first["source"]["path"]).read_bytes())
        second["source"] = {"path": str(duplicate), "sha256": cal.digest(duplicate), "bytes": duplicate.stat().st_size, "kind": "synthetic"}
        self.check(doc, "reused_original_bytes")

    def test_missing_metadata_file(self):
        doc = self.document()
        doc["pairs"][0]["frames"][1]["metadata"]["path"] = str(self.path("missing.json"))
        self.check(doc, "file_missing_or_size")

    def test_wrong_pair_identity(self):
        doc = self.document()
        self.metadata(doc, lambda m: m.update(pair_id="wrong-pair"), member=1)
        self.check(doc, "metadata_identity_or_domain_mismatch")

    def test_missing_monitor_field(self):
        doc = self.document()
        self.metadata(doc, lambda m: m.pop("monitor_value"))
        self.check(doc, "invalid_frame_metadata")

    def test_pair_gap(self):
        doc = self.document()
        def delay(m):
            for key in ("exposure_start_ns", "exposure_end_ns"):
                m[key] = [v + 100000000000 for v in m[key]]
        self.metadata(doc, delay, member=1)
        self.check(doc, "pair_gap_exceeded")

    def test_corrupt_raw_hash(self):
        doc = self.document(); doc["pairs"][0]["frames"][0]["raw"]["sha256"] = "0" * 64
        self.check(doc, "file_hash_mismatch")

    def test_wrong_geometry_size(self):
        doc = self.document(); doc["layout"]["sensor_size"] = [130, 128]
        self.check(doc, "raw_geometry_byte_count")

    def test_requested_time_cannot_replace_actual(self):
        doc = self.document(); self.metadata(doc, lambda m: m.update(exposure_kind="requested_exif"))
        self.check(doc, "unproven_measurement_kind")

    def test_actual_exposure_long(self):
        doc = self.document()
        self.metadata(doc, lambda m: m.update(exposure_end_ns=[v + 1000000 for v in m["exposure_end_ns"]]))
        self.check(doc, "actual_exposure_outside_fixed_target")

    def test_exposure_uncertainty_must_fit(self):
        doc = self.document()
        self.metadata(doc, lambda m: m.update(exposure_start_ns=[m["exposure_start_ns"][0]-200000, m["exposure_start_ns"][1]+200000]))
        self.check(doc, "actual_exposure_outside_fixed_target")

    def test_aperture_changed(self):
        doc = self.document(); self.metadata(doc, lambda m: m.update(aperture_f=11))
        self.check(doc, "aperture_changed")

    def test_pair_temperature_drift(self):
        doc = self.document(); self.metadata(doc, lambda m: m.update(temperature_c=20.3))
        self.check(doc, "pair_temperature_drift")

    def test_temperature_outside_bin(self):
        doc = self.document(); self.metadata(doc, lambda m: m.update(temperature_c=22.0))
        self.check(doc, "temperature_outside_bin")

    def test_illumination_changed(self):
        doc = self.document(); self.metadata(doc, lambda m: m.update(monitor_value=55), pair=1)
        self.check(doc, "illumination_changed")

    def test_clock_binding(self):
        doc = self.document(); self.metadata(doc, lambda m: m.update(clock_id="other-clock"))
        self.check(doc, "capture_binding_mismatch")

    def test_pair_time_order(self):
        doc = self.document()
        frame_a = cal.load(doc["pairs"][0]["frames"][0]["metadata"]["path"])
        self.metadata(doc, lambda m: m.update(exposure_start_ns=frame_a["exposure_start_ns"], exposure_end_ns=frame_a["exposure_end_ns"]), member=1)
        result = self.check(doc, "pair_capture_order")
        self.assertIn("overlapping_capture_intervals", result["issue_counts"])

    def test_non_synthetic_manifest_refused(self):
        doc = self.document(); doc["evidence_class"] = "back"
        self.check(doc, "invalid_evidence")

    def test_source_evidence_mismatch(self):
        doc = self.document(); doc["pairs"][0]["frames"][0]["source"]["kind"] = "IIQ"
        self.check(doc, "source_evidence_kind_mismatch")

    def test_decoder_identity_binding(self):
        doc = self.document(); self.metadata(doc, lambda m: m.update(decoder_id="other-decoder"))
        self.check(doc, "capture_binding_mismatch")

    def test_white_span_and_subtraction_rejected(self):
        doc = self.document(); doc["code_domain"]["white_code"] = 64508
        self.check(doc, "invalid_raw_code_domain")
        doc = self.document(); self.metadata(doc, lambda m: m.update(black_subtracted=True))
        self.check(doc, "metadata_identity_or_domain_mismatch")

    def test_malformed_fields_fail_closed(self):
        for change, code in [
            (lambda d: d["policy"].update(exposure_ns=True), "invalid_policy"),
            (lambda d: d.update(temperatures=[20, [30]]), "invalid_temperature_bins"),
            (lambda d: d["pairs"][0].update(level_id=[]), "invalid_matrix_coordinate"),
            (lambda d: d["layout"].update(active=[]), "invalid_roi"),
            (lambda d: d["policy"].update(aperture_f=1 << 4096), "invalid_policy")]:
            with self.subTest(code=code):
                doc = self.document(); change(doc); self.check(doc, code)

    def test_invalid_intervals_no_exception(self):
        doc = self.document(); self.metadata(doc, lambda m: m.update(exposure_start_ns=[None]))
        self.check(doc, "invalid_optical_interval")

    def test_invalid_json_no_statistics(self):
        path = self.path("duplicate.json"); path.write_text('{"schema":1,"schema":2}')
        with self.assertRaises(ValueError): cal.validate_manifest(path)
        path = self.path("nan.json"); path.write_text('{"schema":NaN}')
        with self.assertRaises(ValueError): cal.load(path)

    def test_invalid_matrix_cannot_analyze(self):
        doc = self.document(); doc["pairs"].pop()
        manifest = self.path("invalid.json"); cal.save(manifest, doc)
        output = self.path("rejected")
        with self.assertRaises(ValueError): cal.analyze(manifest, output)
        self.assertTrue((output / "validation.json").is_file())
        self.assertFalse((output / "statistics.json").exists())

    def test_outputs_exclusive(self):
        path = self.path("exclusive"); cal.new_directory(path)
        with self.assertRaises(FileExistsError): cal.new_directory(path)



class NumericTests(unittest.TestCase):
    def test_global_parity_with_odd_origin(self):
        array = np.indices((40, 40))
        raw = (array[0] % 2 * 2 + array[1] % 2).astype("u2")
        for phase in range(4): self.assertTrue(np.all(cal.phase_view(raw, [1, 3, 32, 30], phase) == phase))

    def test_temporal_variance_cancels_fixed_pattern(self):
        rng = np.random.default_rng(81)
        fixed = (np.arange(128)[:, None] * 20 + np.arange(128)[None, :] * 5 + 2000)
        a = np.rint(fixed + rng.normal(0, 5, fixed.shape)).astype("u2")
        b = np.rint(fixed + rng.normal(0, 5, fixed.shape)).astype("u2")
        result = cal.paired_stats(a, b, 1024, 65532)
        truth = float(np.var(a.astype(float) - b.astype(float), ddof=1) / 2)
        self.assertEqual(result["temporal_variance_dn2"], truth)
        self.assertLess(abs(truth - 25), 1)
        self.assertGreater(result["spatial_sd_of_pair_mean"], 500)
        self.assertGreater(result["row_offset_rms_dn"], 500)

    def test_mean_drift_is_separate_from_variance(self):
        a = np.full((32, 32), 2020, dtype="u2"); b = a + 10
        result = cal.paired_stats(a, b, 1024, 65532)
        self.assertEqual(result["temporal_variance_dn2"], 0)
        self.assertEqual(result["pair_mean_difference"], -10)
        self.assertFalse(result["identical_pair_pixels"])

    def test_nominal_clipping_and_identical(self):
        a = np.full((32, 32), 65532, dtype="u2")
        result = cal.paired_stats(a, a, 1024, 65532)
        self.assertEqual(result["clipped_fraction"], 1)
        self.assertEqual(result["at_or_above_nominal_white"], 2048)
        self.assertTrue(result["identical_pair_pixels"])

    def test_invalid_numeric_inputs(self):
        a = np.zeros((32, 32), dtype="u2")
        for first, second, black, white, bootstrap in [(a.astype(float), a, 0, 65532, 128),
            (a[:, :1], a[:, :1], 0, 65532, 128), (a, a, 65532, 65532, 128), (a, a, 0, 65532, 0)]:
            with self.assertRaises(ValueError): cal.paired_stats(first, second, black, white, bootstrap=bootstrap)

if __name__ == "__main__": unittest.main()
