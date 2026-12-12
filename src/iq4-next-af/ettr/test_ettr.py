import tempfile
import unittest
from pathlib import Path
import numpy as np
import ettr as e

class Checks(unittest.TestCase):
    def setUp(self):
        self.phases = {p: {"max_dn": 10000} for p in e.P}
        self.model = {"black": dict.fromkeys(e.P, 1024), "evidence": "simulation"}

    def test_evidence_separation(self):
        for kind in ("host", "back", "unknown"):
            self.assertIsNone(e.decide(kind, self.phases, self.model, [100,100], 1000)["increase_ev"])
        self.assertIsNone(e.decide("simulation", self.phases, None, [100,100], 1000)["increase_ev"])

    def test_missing_phase(self):
        del self.model["black"]["OE"]
        self.assertIsNone(e.decide("simulation", self.phases, self.model, [100,100], 1000)["target_ns"])

    def test_bad_time_and_motion(self):
        for duration, motion in [([100, 100], True), ([100, 100], None), ([0, 100], 200),
                                 ([100,99],200), (None,200), ([100,100], 125), ([100,100], 99)]:
            self.assertIsNone(e.decide("simulation", self.phases, self.model, duration, motion)["target_ns"])

    def test_single_highlight(self):
        self.phases["OO"]["max_dn"] = 30000
        d = e.decide("simulation", self.phases, self.model, [10000,10000], 80000)
        self.assertEqual((d["limiting_constraint"],d["limiting_highlight_phase"],d["increase_ev"]), ("highlight","OO",2/3))
        for bad in (1024,60000,65532,65535):
            self.phases["OO"]["max_dn"] = bad
            self.assertIsNone(e.decide("simulation", self.phases, self.model, [100,100], 200)["target_ns"])

    def test_interval_conservative(self):
        self.phases["EE"]["max_dn"] = 30000
        self.assertIsNone(e.decide("simulation", self.phases, self.model, [100,150], 500)["target_ns"])

    def test_odd_origin(self):
        raw = np.arange(40*40,dtype="<u2").reshape(40,40)
        hist = e.histograms(raw, [1,3,21,23])
        for i in range(4):
            values = [raw[y,x] for y in range(3,26) for x in range(1,22) if 2*(y%2)+x%2==i]
            np.testing.assert_array_equal(np.flatnonzero(hist[i]),values)
            self.assertEqual(e.summary(hist[i],0)["p0_99_dn"],int(np.percentile(values,99,method="inverted_cdf")))

    def test_report(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        folder = Path(tmp.name)
        report = {"simulation": e.simulations(folder,16000000)}
        sim = report["simulation"]["cases"]
        self.assertEqual([r["decision"]["increase_ev"] for r in sim],[2/3,1,None,None])
        for r in sim:
            path = folder / r["histogram"]
            self.assertEqual(e.cal.digest(path),r["histogram_sha256"])
            h = np.load(path,allow_pickle=False)
            self.assertEqual(h.shape,(4,65536))
            self.assertEqual(int(h.sum()),r["pixels"])
            for row,p in zip(h,e.P):
                self.assertEqual(e.summary(row,r["black_tag21d"]),r["phases"][p])
            self.assertEqual(e.summary(h.sum(axis=0),r["black_tag21d"]),r["pooled"])

if __name__ == "__main__": unittest.main()
