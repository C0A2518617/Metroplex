"""Verify failure visibility, bounded output, and honest incomplete status."""
import json
from contextlib import redirect_stdout
import io
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from summarize_dev_log import summarize
import dev_check


class DevLogTests(unittest.TestCase):
    def summary(self, text, code=None, encoding="utf-8"):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "build.log"
            path.write_text(text, encoding=encoding)
            return summarize(path, code)

    def test_success_requires_exit_code(self):
        text = "111/111 Test #111: final ... Passed\n100% tests passed, 0 tests failed out of 111\n"
        self.assertEqual(self.summary(text)["status"], "unrecorded")
        result = self.summary(text, 0)
        self.assertEqual(result["status"], "passed")
        self.assertEqual(result["tests"]["completed"], 111)

    def test_compiler_error_preserves_first_context_and_bounds_output(self):
        text = "before\nfile.cpp(8): error C2065: missing\n" + ("x" * 10000 + "\n") * 100
        result = self.summary(text, 1)
        self.assertEqual(result["status"], "failed")
        self.assertIn("C2065", result["first_error_context"][1]["text"])
        self.assertLess(len(json.dumps(result)), 4000)

    def test_ctest_failure(self):
        result = self.summary("2/4 Test #2: shader ... ***Failed 0.5 sec\nreason\n", 8)
        self.assertEqual(result["tests"]["completed"], 2)
        self.assertEqual(result["error_matches"], 1)
        self.assertEqual(result["first_error_context"][-1]["text"], "reason")

    def test_unknown_failure_has_tail(self):
        result = self.summary("unexpected termination\n", 12)
        self.assertEqual(result["failure_tail"][-1]["text"], "unexpected termination")

    def test_powershell_utf16_log(self):
        result = self.summary("[Metroplex] 検証\n100% tests passed, 0 tests failed out of 111\n", 0, "utf-16")
        self.assertEqual(result["phase"], "[Metroplex] 検証")
        self.assertIn("111", result["test_result"])

    def test_missing(self):
        with tempfile.TemporaryDirectory() as directory:
            self.assertEqual(summarize(Path(directory) / "missing.log")["status"], "missing")

    def test_runner_preserves_exit_and_keeps_full_failure_locally(self):
        def fail(command, **kwargs):
            self.assertEqual(command[-2:], ["build.bat", "test"])
            self.assertEqual(kwargs["stderr"], dev_check.subprocess.STDOUT)
            kwargs["stdout"].write(b"first\nFAILED: shader\n" + b"detail\n" * 1000)
            return SimpleNamespace(returncode=8)
        with tempfile.TemporaryDirectory() as directory, patch.object(dev_check.subprocess, "run", side_effect=fail):
            output = io.StringIO()
            with redirect_stdout(output):
                code = dev_check.run_check(Path(directory), "test")
            self.assertEqual(code, 8)
            messages = [json.loads(line) for line in output.getvalue().splitlines()]
            log = Path(messages[0]["log"])
            self.assertEqual(log.read_bytes().count(b"detail"), 1000)
            self.assertEqual(messages[1]["status"], "failed")
            self.assertEqual(json.loads(Path(str(log) + ".exit.json").read_text())["exit_code"], 8)
            self.assertLess(len(output.getvalue()), 4000)

    def test_runner_success_summary_and_unique_log_paths(self):
        def succeed(command, **kwargs):
            kwargs["stdout"].write(b"[Metroplex] web-ui-release build passed.\n")
            return SimpleNamespace(returncode=0)
        with tempfile.TemporaryDirectory() as directory, patch.object(dev_check.subprocess, "run", side_effect=succeed):
            with redirect_stdout(io.StringIO()):
                self.assertEqual(dev_check.run_check(Path(directory), "build"), 0)
                self.assertEqual(dev_check.run_check(Path(directory), "build"), 0)
            logs = list((Path(directory) / "out" / "dev-check").glob("*.log"))
            self.assertEqual(len(logs), 2)
            self.assertEqual(json.loads(Path(str(logs[0]) + ".summary.json").read_text())["status"], "passed")


if __name__ == "__main__":
    unittest.main()
