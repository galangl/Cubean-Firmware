"""Run with python3 tools/test_inspect_stune.py."""
import math
import unittest

from inspect_stune import inspect


def fixture():
    d = dict(heaterStartMs=80000, heaterOffMs=380000, heldOffFromMs=1220000,
             baselineC=25, trainGain=2, trainTau=500, trainDelay=8,
             evaluated=True, pulsePercent=25, rmseLimit=1.5)
    plan = dict(heat=25, baselineSeconds=60, stune=True)
    rows = [[t, 25 - (t - 50) * .005 if t >= 20 else 30, 0, 35, 1, 2] for t in range(81)]
    for t in range(81, 1581):
        bt = 25 + 50 * (1 - math.exp(-max(0, t - 88) / 500))
        if t > 388:
            bt -= 50 * (1 - math.exp(-(t - 388) / 500))
        if t >= 1220:
            bt -= 2
        rows.append([t, bt, 25 if t <= 380 else 0, 35, 2 if t <= 380 else 10, 2])
    rows.append([1581, 3, 0, 100, 6, 2])  # Forced cooling is outside the holdout.
    return dict(schema=2, runId=1, columns=["sec", "bt", "heat", "fan", "phase", "drum"],
                details=dict(calibrationPlan=plan, identification=d, runId=1,
                             calibrationSamples=len(rows), model=dict(gain=9)), samples=rows)


class TestReplay(unittest.TestCase):
    def test_late_bias(self):
        data = fixture()
        output = inspect(data)
        self.assertIn("(match)", output)
        self.assertIn("-0.3000 C/min (outside", output)
        self.assertIn("361 samples) RMSE 2.0000 C", output)
        self.assertIn("+2.0000 C (too warm)", output)
        for row in data["samples"][1220:-1]:
            row[1] += 3
        self.assertIn("-1.0000 C (too cool)", inspect(data))

    def test_missing_fit_or_window(self):
        data = fixture()
        del data["details"]["identification"]["trainGain"]
        del data["samples"][70]
        data["details"]["calibrationSamples"] -= 1
        data["details"]["calibrationPlan"]["heat"] = 20
        report = inspect(data)
        self.assertIn("check discrepancy", report)
        self.assertIn("No complete", report)
        self.assertIn("replay unavailable", report)

    def test_settling_only(self):
        data = fixture()
        data["samples"] = data["samples"][:81]
        for row in data["samples"]:
            row[1] = 18
        data["details"].update(calibrationSamples=81, identification=dict(pulsePercent=0))
        report = inspect(data)
        self.assertIn("(no pulse)", report)
        self.assertIn("0.0000 C/min (within", report)
        self.assertIn("replay unavailable", report)

    def test_bad_run(self):
        for run in (None, False, True, 0, 1.0, -2, 2):
            data = fixture()
            data["runId"] = run
            with self.assertRaises(ValueError):
                inspect(data)
        data = fixture()
        del data["runId"], data["details"]["runId"]
        with self.assertRaises(ValueError):
            inspect(data)

    def test_bad_data(self):
        for field, value in ((0, 0), (1, math.inf), (2, 12), (4, "10")):
            data = fixture()
            data["samples"][1240][field] = value
            with self.assertRaises(ValueError):
                inspect(data)


if __name__ == "__main__":
    unittest.main()
