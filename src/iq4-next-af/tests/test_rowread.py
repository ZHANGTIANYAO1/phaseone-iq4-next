import copy
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock

import numpy as np


DIRECTORY = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(DIRECTORY))
from iq4af.rowread import read_roi_pread
from iq4af.sharpness import read_roi


TEST_ROOT = DIRECTORY.parents[1] / "build/iq4-next-af/io"


class RowReadTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        TEST_ROOT.mkdir(parents=True, exist_ok=True)

    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="unit-", dir=str(TEST_ROOT))
        self.directory = Path(self.temporary.name)
        self.addCleanup(self.temporary.cleanup)

    def fixture(self, fmt="cfa16le", roi=None):
        width, height = 132, 104
        values = ((np.arange(width * height, dtype=np.uint32) * 251 + 12345) % 65536).astype(np.uint16).reshape(height, width)
        if fmt == "mono8":
            values = (values % 256).astype(np.uint8)
        raw = self.directory / (fmt + ".raw")
        raw.write_bytes(values.astype("u1" if fmt == "mono8" else "<u2").tobytes())
        profile = {"format": fmt, "size": [width, height], "active": [0, 0, width, height],
                   "roi": [3, 5, 65, 67] if roi is None else roi,
                   "black": 0, "white": 255 if fmt == "mono8" else 65535}
        return raw, profile, values

    def test_all_formats_match_mapping_and_expected_odd_sensor_crop(self):
        for fmt in ("mono8", "mono16le", "cfa16le"):
            with self.subTest(fmt=fmt):
                raw, profile, values = self.fixture(fmt)
                before = raw.read_bytes()
                saved_profile = copy.deepcopy(profile)
                stats = {}
                result = read_roi_pread(raw, profile, stats=stats)
                self.assertEqual(result.dtype, np.dtype(np.uint16))
                self.assertTrue(result.flags.c_contiguous)
                self.assertTrue(result.flags.writeable)
                np.testing.assert_array_equal(result, values[5:72, 3:68])
                np.testing.assert_array_equal(result, read_roi(raw, profile))
                self.assertEqual(stats["row_count"], 67)
                self.assertEqual(stats["pread_calls"], 67)
                self.assertEqual(stats["returned_bytes"], 65 * 67 * (1 if fmt == "mono8" else 2))
                self.assertEqual(stats["short_read_retries"], 0)
                self.assertEqual(raw.read_bytes(), before)
                self.assertEqual(profile, saved_profile)

    def test_little_endian_words_include_extreme_codes_and_detached_output(self):
        raw, profile, values = self.fixture("mono16le", [0, 0, 64, 64])
        values[0, :4] = [0, 1, 256, 65535]
        raw.write_bytes(values.astype("<u2").tobytes())
        result = read_roi_pread(raw, profile)
        self.assertEqual(result[0, :4].tolist(), [0, 1, 256, 65535])
        result[0, 0] = 100
        self.assertEqual(raw.read_bytes()[:2], b"\0\0")

    def test_short_reads_are_completed_at_the_correct_next_offset(self):
        raw, profile, _ = self.fixture()
        actual_pread = os.pread
        stats = {}
        with mock.patch("iq4af.rowread.os.pread", side_effect=lambda fd, size, at: actual_pread(fd, min(size, 7), at)):
            result = read_roi_pread(raw, profile, stats=stats)
        np.testing.assert_array_equal(result, read_roi(raw, profile))
        self.assertGreater(stats["short_read_retries"], 0)
        self.assertGreater(stats["pread_calls"], stats["row_count"])
        self.assertEqual(stats["returned_bytes"], 65 * 67 * 2)

    def test_interrupted_read_is_retried(self):
        raw, profile, _ = self.fixture()
        actual_pread = os.pread
        seen = []
        def interrupt_once(fd, size, at):
            if not seen:
                seen.append(True)
                raise InterruptedError("test signal")
            return actual_pread(fd, size, at)
        stats = {}
        with mock.patch("iq4af.rowread.os.pread", side_effect=interrupt_once):
            result = read_roi_pread(raw, profile, stats=stats)
        np.testing.assert_array_equal(result, read_roi(raw, profile))
        self.assertEqual(stats["interrupted_calls"], 1)
        self.assertEqual(stats["pread_calls"], 68)

    def test_unexpected_eof_closes_input_and_does_not_publish_stats(self):
        raw, profile, _ = self.fixture()
        actual_close = os.close
        stats = {"sentinel": 1}
        with mock.patch("iq4af.rowread.os.pread", return_value=b""), mock.patch("iq4af.rowread.os.close", wraps=actual_close) as close:
            with self.assertRaisesRegex(ValueError, "EOF"):
                read_roi_pread(raw, profile, stats=stats)
            close.assert_called_once()
        self.assertEqual(stats, {"sentinel": 1})

    def test_extra_or_missing_packed_file_bytes_are_rejected_before_read(self):
        for difference in (-1, 1):
            with self.subTest(difference=difference):
                raw, profile, _ = self.fixture()
                data = raw.read_bytes()
                raw.write_bytes(data[:-1] if difference < 0 else data + b"x")
                with mock.patch("iq4af.rowread.os.pread") as pread:
                    with self.assertRaisesRegex(ValueError, "byte count"):
                        read_roi_pread(raw, profile)
                    pread.assert_not_called()

    def test_input_metadata_change_fails_closed(self):
        raw, profile, _ = self.fixture()
        original = os.stat(raw)
        for field in ("st_mtime_ns", "st_ctime_ns"):
            with self.subTest(changed=field):
                changed = mock.Mock(st_dev=original.st_dev, st_ino=original.st_ino, st_size=original.st_size,
                                    st_mode=original.st_mode, st_mtime_ns=original.st_mtime_ns,
                                    st_ctime_ns=original.st_ctime_ns)
                setattr(changed, field, getattr(original, field) + 1)
                with mock.patch("iq4af.rowread.os.fstat", side_effect=[original, changed]):
                    with self.assertRaisesRegex(ValueError, "metadata changed"):
                        read_roi_pread(raw, profile)

    def test_invalid_profiles_reuse_existing_validation_and_do_not_open(self):
        raw, profile, _ = self.fixture()
        for changes in ({"format": "rgb8"}, {"roi": [0, 0, 63, 64]}, {"roi": [100, 0, 64, 64]},
                        {"size": [132.0, 104]}, {"bin": 3}, {"white": -1}):
            broken = copy.deepcopy(profile)
            broken.update(changes)
            with self.subTest(changes=changes), mock.patch("iq4af.rowread.os.open") as opening:
                with self.assertRaises(ValueError):
                    read_roi_pread(raw, broken)
                opening.assert_not_called()

    def test_non_regular_directory_is_rejected_and_closed(self):
        _, profile, _ = self.fixture()
        with self.assertRaises((ValueError, OSError)):
            read_roi_pread(self.directory, profile)

    def test_stats_type_is_checked_before_open(self):
        raw, profile, _ = self.fixture()
        with mock.patch("iq4af.rowread.os.open") as opening:
            with self.assertRaises(TypeError):
                read_roi_pread(raw, profile, stats=[])
            opening.assert_not_called()


if __name__ == "__main__":
    unittest.main()
