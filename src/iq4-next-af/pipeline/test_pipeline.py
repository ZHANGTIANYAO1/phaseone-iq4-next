import unittest
from analyze import analyze,example,distribution,time_breakdown

class Pipeline(unittest.TestCase):
    def test_overlap(self):
        t=time_breakdown(example()[0])
        self.assertEqual((t["elapsed"],t["unassigned"],t["overlap_excess"]),(16000000,1000000,10000000))

    def test_full_denominator(self):
        g=analyze(example())["groups"][0]
        self.assertEqual(g["outcomes"]["dropped"],3)
        self.assertEqual(g["ns"]["elapsed"]["p95"],16000000)
        self.assertIsNone(g["ns"]["elapsed"]["all_upper_p95"])
        self.assertEqual(g["ns"]["sensor"]["observed"],40)
        self.assertEqual(g["resources"]["power_mW"]["observed"],0)
        self.assertEqual(distribution([1]*19+[None])["all_upper_p95"],1)

    def test_separate(self):
        data=example()
        for i,name in enumerate(("evidence","clock","scene","configuration")):
            data[i][name]="host" if name=="evidence" else "other"
        self.assertEqual(len(analyze(data)["groups"]),5)

    def test_gap(self):
        r=example()[0]
        r["stages"]["tether_queue"]=None
        self.assertIsNone(time_breakdown(r)["unassigned"])

    def test_invalid(self):
        r=example()[0]
        with self.assertRaises(ValueError): analyze([r,r])
        for change in (dict(finish=None),dict(frame=False),dict(clock=""),dict(start=-1),
                       dict(stages=dict(r["stages"],preview=[4,3])),dict(temperature_C=float("inf")),
                       dict(pixel_sha256="bogus"),dict(power_mW=-1),dict(finish=20)):
            with self.subTest(change=change), self.assertRaises(ValueError):
                analyze([dict(r,**change)])

if __name__ == "__main__":
    unittest.main()
