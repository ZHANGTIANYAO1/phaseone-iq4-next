"""Bit equality and boundary protection; host execution only, no device access."""
import json
import os
from pathlib import Path
import subprocess
import sys
import unittest

import numpy as np

from iq4af.native import build_native
from iq4af.sharpness import moments, score_roi


class NativeMomentsTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.root = Path(__file__).resolve().parents[3]
        cls.output = cls.root / "build" / "iq4-next-af" / "native" / "tests"
        cls.backends = build_native(cls.output)

    def compare(self, plane):
        expected = moments(plane)
        original = plane.copy()
        for name, function in self.backends.items():
            with self.subTest(backend=name, shape=plane.shape, strides=plane.strides):
                self.assertEqual(expected, function(plane))
                np.testing.assert_array_equal(original, plane)

    def test_random_odd_even_shapes_and_tails(self):
        rng = np.random.default_rng(6014)
        for h in (3, 4, 5, 7, 17, 65, 130):
            for w in (3, 4, 5, 6, 7, 8, 9, 10, 11, 16, 17, 33, 65):
                self.compare(rng.integers(0, 65536, (h, w), dtype=np.uint16))

    def test_no_centers_matches_reference(self):
        for h in range(5):
            for w in range(5):
                if min(h, w) < 3:
                    self.compare(np.full((h, w), 65535, dtype=np.uint16))

    def test_extreme_codes_and_wide_accumulation(self):
        for value in (0, 1, 32767, 32768, 65534, 65535):
            self.compare(np.full((17, 19), value, dtype=np.uint16))
        y, x = np.indices((513, 511))
        checker = ((x + y) % 2 * 65535).astype(np.uint16)
        self.assertGreater(moments(checker)[1], 1 << 32)
        self.compare(checker)
        self.compare((x % 2 * 65535).astype(np.uint16))
        self.compare((y % 2 * 65535).astype(np.uint16))
        impulse = np.zeros((9, 11), dtype=np.uint16)
        impulse[4, 5] = 65535
        self.compare(impulse)

    def test_non_contiguous_cfa_negative_and_byte_strides(self):
        rng = np.random.default_rng(1711)
        raw = rng.integers(0, 65536, (137, 145), dtype=np.uint16)
        for view in (raw[1::2, 1::2], raw[::2, ::2], raw.T, raw[::-1, ::-1],
                     raw[1:130:3, 2:139:4], raw[10:100, 5:76]):
            self.compare(view)
        # Odd byte strides and a one-byte origin force an aligned packed copy.
        storage = bytearray([0xA7] * 4096)
        view = np.ndarray((13, 17), dtype=np.uint16, buffer=storage, offset=1,
                          strides=(79, 4))
        view[:] = rng.integers(0, 65536, view.shape, dtype=np.uint16)
        before = bytes(storage)
        self.compare(view)
        self.assertEqual(before, bytes(storage))

    def test_score_roi_kernel_replacement(self):
        rng = np.random.default_rng(9911)
        raw = rng.integers(1000, 30001, (129, 131), dtype=np.uint16)
        profile = dict(format="cfa16le", size=[140, 140], active=[0, 0, 140, 140],
                       roi=[3, 5, 131, 129], black=[512] * 4, white=[65535] * 4,
                       read_sigma_dn=[4] * 4, shot_variance_per_dn=[0.1] * 4)
        expected = score_roi(raw, profile)
        for name, function in self.backends.items():
            with self.subTest(backend=name):
                self.assertEqual(expected, score_roi(raw, profile, kernel=function))

    def test_reject_invalid_input(self):
        for function in self.backends.values():
            for bad in (np.zeros((4, 4), dtype=np.int16), np.zeros((4, 4), dtype=np.uint8),
                        np.zeros((4,), dtype=np.uint16), [[1, 2, 3]]):
                with self.assertRaises(ValueError):
                    function(bad)

    def test_guard_page_at_plane_end(self):
        if os.name != "posix":
            self.skipTest("mprotect requires POSIX")
        # A subprocess makes an accidental overread a bounded test failure.
        code = r'''
import ctypes, json, mmap, sys
import numpy as np
from iq4af.native import build_native
from iq4af.sharpness import moments
functions = build_native(sys.argv[1])
libc = ctypes.CDLL(None)
libc.mprotect.argtypes = [ctypes.c_void_p, ctypes.c_size_t, ctypes.c_int]
libc.mprotect.restype = ctypes.c_int
page = mmap.PAGESIZE
for h in (3, 4, 7):
    for w in range(3, 24):
        memory = mmap.mmap(-1, 2 * page, prot=mmap.PROT_READ | mmap.PROT_WRITE)
        holder = ctypes.c_char.from_buffer(memory)
        address = ctypes.addressof(holder)
        assert libc.mprotect(address + page, page, 0) == 0
        plane = np.ndarray((h, w), dtype=np.uint16, buffer=memory, offset=page - h*w*2)
        plane[:] = np.arange(h*w, dtype=np.uint16).reshape(h, w) * 977
        expected = moments(plane)
        for function in functions.values():
            assert function(plane) == expected
        del plane
        assert libc.mprotect(address + page, page, mmap.PROT_READ | mmap.PROT_WRITE) == 0
        del holder
        memory.close()
print(json.dumps({"guard_page_cases": 63, "backends": sorted(functions)}))
'''
        env = os.environ.copy()
        env["PYTHONPATH"] = str(self.root / "src" / "iq4-next-af")
        env["PYTHONDONTWRITEBYTECODE"] = "1"
        run = subprocess.run([sys.executable, "-B", "-c", code, str(self.output)],
                             stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
                             env=env, timeout=30)
        self.assertEqual(0, run.returncode, run.stderr)
        self.assertEqual(63, json.loads(run.stdout)["guard_page_cases"])


if __name__ == "__main__":
    unittest.main()
