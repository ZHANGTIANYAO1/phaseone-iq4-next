import importlib.util
from pathlib import Path
import unittest

HERE = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("iq4_trace", HERE / "trace.py")
trace = importlib.util.module_from_spec(spec)
spec.loader.exec_module(trace)
data = (HERE / "qemu-example.txt").read_bytes()


class Recording(unittest.TestCase):
    def test_guest(self):
        result = trace.report(data)
        self.assertTrue(result["complete"])
        self.assertEqual(result["cost_us"]["p95"], 4433)
        self.assertEqual(result["khz"], [])
        self.assertEqual(result["full_native_slots"], [])
        self.assertIsNone(result["energy_joules"])

    def test_short_recording(self):
        rows = data.splitlines()
        partial = b"\n".join(rows[:2] + [rows[-1].replace(b"31 0", b"2 1")])
        result = trace.report(partial)
        self.assertTrue(result["cancelled"])
        self.assertFalse(result["complete"])

    def test_malformed(self):
        with self.assertRaises(ValueError):
            trace.report(data.split(b"\n", 1)[1])
