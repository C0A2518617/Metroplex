"""Small capture fragments: commits, boundaries, rejection and 3080 comparison."""
import importlib.util
import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("construction_battery", ROOT / "scripts/construction_battery.py")
battery = importlib.util.module_from_spec(spec)
spec.loader.exec_module(battery)


class BatteryReportTest(unittest.TestCase):
    def test_commit_and_deferred_work_stay_in_their_step(self):
        steps = {1: dict(frame="10", seconds="0", command="0 rail 0 0 20 0"),
                 2: dict(frame="20", seconds="6", command="6 station 0 0 island")}
        text = """[2026-11-05 00:00:00] Hitch: startup 999 ms
[2026-11-05 00:00:01] BuildScript: step 1 begin frame=10 t=0.000000 cmd=0 rail 0 0 20 0
[2026-11-05 00:00:01] Hitch: rail-commit 8.0 ms (requests=1)
[2026-11-05 00:00:01] BuildScript: step 1 exec frame=10 t=0.000000 cmd=0 rail 0 0 20 0 result=success reason=Applied
[2026-11-05 00:00:01] Hitch: terrain-deferred-flush 30.0 ms (pages=2)
[2026-11-05 00:00:01] Hitch: rail-commit 9.0 ms (requests=1)
[2026-11-05 00:00:01] BuildScript: step 2 begin frame=20 t=6.000000 cmd=6 station 0 0 island
[2026-11-05 00:00:01] Hitch: station-commit 5.0 ms (stations=0)
[2026-11-05 00:00:01] BuildScript: step 2 exec frame=20 t=6.000000 cmd=6 station 0 0 island result=rejected reason=TerrainUneven
"""
        with tempfile.TemporaryDirectory(dir=ROOT / "out") as temp:
            directory = Path(temp)
            (directory / "battery_run.json").write_text(json.dumps(dict(battery="rail", variant="off", repeat=1,
                flags=[], planned_steps=3, returncode=0)), encoding="utf-8")
            perf = []
            for n, step in steps.items():
                step.update(result="success" if n == 1 else "rejected", reason="Applied" if n == 1 else "TerrainUneven")
                perf.extend(f"build_script_step_{n}_{k}={v}" for k, v in step.items())
            (directory / "perf.txt").write_text("\n".join(perf), encoding="utf-8")
            log = directory / "metroplex.log"
            log.write_text(text, encoding="utf-8")
            (directory / "perf.txt.frames.csv").write_text(
                "sample_rendered_frame,frame_ms,commands_ms,sim_ms\n9,999,0,0\n10,40,30,10\n19,8,2,6\n20,12,5,7\n21,9,3,6\n", encoding="utf-8")
            run = battery.analyze_run(directory)
            self.assertEqual(run["missing"], [3])
            a, b = run["windows"]
            self.assertEqual(a["hitches"]["rail-commit"], [8, 9])
            self.assertEqual(a["hitches"]["terrain-deferred-flush"], [30])
            self.assertEqual(b["hitches"]["station-commit"], [5])
            self.assertEqual(a["max_frame"], 40)
            self.assertEqual(b["max_frame"], 12)
            self.assertEqual(a["frames"], 2)
            report = battery.render_report([run], [], {"rail-commit": [26, 27]}, "fixture")
            self.assertIn("rail-commit: 9.0 / 17.0 / 2", report)
            self.assertIn("rejected / TerrainUneven", report)
            self.assertIn("27.0 / 53.0 / 2", report)
            self.assertIn("commands_ms=30.00", report)
            self.assertIn("未実行ステップ: [3]", report)
            self.assertNotIn("999.0", report)
            # Appended previous run with matching frame/command must not double-count.
            log.write_text(text + text, encoding="utf-8")
            hitches, _, _ = battery.read_hitches(log, steps)
            self.assertEqual(hitches[1]["rail-commit"], [8, 9])
            # Fatal startup/WebView errors can prevent perf finalization, but
            # completed command outcomes and their hitches are still useful.
            (directory / "perf.txt").unlink()
            (directory / "perf.txt.frames.csv").unlink()
            partial = battery.analyze_run(directory)
            self.assertFalse(partial["has_perf"])
            self.assertIsNone(partial["windows"][0]["max_frame"])
            self.assertEqual(partial["windows"][1]["result"], "rejected")
            self.assertIn("perf capture 未完了", battery.render_report([partial], [], {}, "fixture"))

    def test_reference_filters_the_requested_utc_interval(self):
        with tempfile.TemporaryDirectory(dir=ROOT / "out") as temp:
            log = Path(temp) / "metroplex.log"
            log.write_text("[2026-11-04 15:29:59] Hitch: commands 999 ms\n"
                           "[2026-11-04 15:30:00.1234567] Hitch: commands 44 ms\n"
                           "[2026-11-04 15:33:59] Hitch: commands 57 ms\n"
                           "[2026-11-04 15:34:00] Hitch: commands 888 ms\n", encoding="utf-8")
            result = battery.reference_hitches(log, "2026-11-04 15:30:00", "2026-11-04 15:33:59")
            self.assertEqual(result["commands"], [44, 57])

    def test_unmatched_marker_ends_a_window(self):
        with tempfile.TemporaryDirectory(dir=ROOT / "out") as temp:
            log = Path(temp) / "metroplex.log"
            log.write_text("BuildScript: step 1 begin frame=10 t=0.000000 cmd=0 rail 0 0 20 0\n"
                           "Hitch: commands 8 ms\n"
                           "BuildScript: step 1 begin frame=10 t=0.000000 cmd=0 road 0 0 20 0\n"
                           "Hitch: commands 999 ms\n", encoding="utf-8")
            result, _, _ = battery.read_hitches(log, {1: dict(frame="10", seconds="0", command="0 rail 0 0 20 0")})
            self.assertEqual(result[1]["commands"], [8])

if __name__ == "__main__":
    unittest.main()
