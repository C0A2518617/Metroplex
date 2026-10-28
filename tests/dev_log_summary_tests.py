"""Verify failure visibility, bounded output, and honest incomplete status."""
import json
from contextlib import redirect_stdout
import io
from pathlib import Path
import sys
import subprocess
import tempfile
import unittest
from unittest.mock import patch
from types import SimpleNamespace

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from summarize_dev_log import summarize
import dev_check
from check_receipt import file_manifest, source_manifest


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
        with tempfile.TemporaryDirectory() as directory, patch.object(dev_check.subprocess, "run", side_effect=fail), patch.object(dev_check, "source_manifest", return_value={"complete": True, "sha256": "a", "files": []}):
            output = io.StringIO()
            with redirect_stdout(output):
                code = dev_check.run_check(Path(directory), "test")
            self.assertEqual(code, 8)
            messages = [json.loads(line) for line in output.getvalue().splitlines()]
            log = Path(messages[0]["log"])
            self.assertEqual(log.read_bytes().count(b"detail"), 1000)
            self.assertEqual(messages[1]["status"], "failed")
            self.assertEqual(json.loads(Path(str(log) + ".exit.json").read_text())["exit_code"], 8)
            receipt = json.loads(Path(str(log) + ".receipt.json").read_text())
            self.assertEqual(receipt["suite_result"], "FAIL")
            self.assertFalse(receipt["reuse_proof"])
            self.assertLess(len(output.getvalue()), 4000)

    def test_runner_success_summary_and_unique_log_paths(self):
        def succeed(command, **kwargs):
            kwargs["stdout"].write(b"[Metroplex] web-ui-release build passed.\n")
            return SimpleNamespace(returncode=0)
        with tempfile.TemporaryDirectory() as directory, patch.object(dev_check.subprocess, "run", side_effect=succeed), patch.object(dev_check, "source_manifest", return_value={"complete": True, "sha256": "a", "files": []}):
            with redirect_stdout(io.StringIO()):
                self.assertEqual(dev_check.run_check(Path(directory), "build"), 0)
                self.assertEqual(dev_check.run_check(Path(directory), "build"), 0)
            logs = list((Path(directory) / "out" / "dev-check").glob("*.log"))
            self.assertEqual(len(logs), 2)
            self.assertEqual(json.loads(Path(str(logs[0]) + ".summary.json").read_text())["status"], "passed")

    def test_source_manifest_includes_dirty_and_new_files(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "tracked.cpp").write_text("dirty source")
            (root / "new.cpp").write_text("new source")
            listing = SimpleNamespace(returncode=0, stdout=b"tracked.cpp\0new.cpp\0")
            with patch("check_receipt.subprocess.run", return_value=listing):
                before = source_manifest(root)
                (root / "new.cpp").write_text("changed source")
                after = source_manifest(root)
            self.assertEqual([entry["path"] for entry in before["files"]], ["new.cpp", "tracked.cpp"])
            self.assertNotEqual(before["sha256"], after["sha256"])

    def test_configuration_missing_and_changed_are_explicit(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            before = file_manifest(root, ["CMakeUserPresets.json"])
            self.assertEqual(before["files"][0]["state"], "absent")
            (root / "CMakeUserPresets.json").write_text("{}")
            self.assertNotEqual(before["sha256"], file_manifest(root, ["CMakeUserPresets.json"])["sha256"])

    def test_git_failure_is_unproven(self):
        with patch("check_receipt.subprocess.run", side_effect=FileNotFoundError("git")):
            self.assertFalse(source_manifest(Path("."))["complete"])

    def test_symlink_content_proof_is_incomplete_including_dangling(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            with patch.object(Path, "is_symlink", return_value=True), patch.object(Path, "readlink", return_value=Path("target.cpp")):
                result = file_manifest(root, ["link.cpp"])
            self.assertFalse(result["complete"])
            self.assertEqual(result["files"][0]["state"], "symlink")

    def test_ctest_success_with_skipped_or_disabled_is_not_proven(self):
        from check_receipt import execution_receipt
        stable = {"complete": True, "sha256": "same"}
        for marker in ("***Skipped", "***Not Run (Disabled)", "The following tests did not run:"):
            with self.subTest(marker=marker), tempfile.TemporaryDirectory() as directory:
                log = Path(directory) / "run.log"
                log.write_text("1/1 Test #1: gpu ... " + marker + "\n100% tests passed, 0 tests failed out of 1\n")
                summary = summarize(log, 0)
                self.assertGreater(summary["skipped_or_not_run_matches"], 0)
                receipt = execution_receipt("test", 0, log, summary, stable, stable, stable, stable, {})
                self.assertEqual(receipt["suite_result"], "NOT_PROVEN")
                receipt = execution_receipt("test", 8, log, summary, stable, stable, stable, stable, {})
                self.assertEqual(receipt["suite_result"], "FAIL")

    def test_real_git_discovery_hashes_worktree_including_untracked(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            subprocess.run(["git", "init", "-q", str(root)], check=True, capture_output=True)
            (root / "tracked.cpp").write_text("original")
            subprocess.run(["git", "add", "tracked.cpp"], cwd=root, check=True, capture_output=True)
            (root / "tracked.cpp").write_text("dirty")
            (root / "new.cpp").write_text("new")
            (root / ".gitignore").write_text("ignored.cpp\n")
            (root / "ignored.cpp").write_text("generated")
            first = source_manifest(root)
            paths = [entry["path"] for entry in first["files"]]
            self.assertIn("tracked.cpp", paths)
            self.assertIn("new.cpp", paths)
            self.assertNotIn("ignored.cpp", paths)
            (root / "tracked.cpp").write_text("edited again")
            self.assertNotEqual(first["sha256"], source_manifest(root)["sha256"])

    def test_zero_exit_without_tests_and_changed_source_are_not_suite_pass(self):
        from check_receipt import execution_receipt
        with tempfile.TemporaryDirectory() as directory:
            log = Path(directory) / "run.log"
            log.write_text("100% tests passed, 0 tests failed out of 1\n")
            before = {"complete": True, "sha256": "old"}
            changed = {"complete": True, "sha256": "new"}
            summary = {"test_result": "100% tests passed, 0 tests failed out of 1", "tests": {"completed": 1, "total": 1}}
            receipt = execution_receipt("test", 0, log, summary, before, changed, {}, {}, {})
            self.assertEqual(receipt["suite_result"], "NOT_PROVEN")
            receipt = execution_receipt("test", 0, log, {}, before, before, {}, {}, {})
            self.assertEqual(receipt["suite_result"], "NOT_PROVEN")
            receipt = execution_receipt("test", 8, log, summary, before, changed, {}, {}, {})
            self.assertEqual(receipt["suite_result"], "FAIL")
            receipt = execution_receipt("test", 0, log, summary, before, before, before, before, {})
            self.assertEqual(receipt["suite_result"], "PASS")
            receipt = execution_receipt("test", 0, log, summary, before, before, before, changed, {})
            self.assertEqual(receipt["suite_result"], "NOT_PROVEN")
            summary["test_result"] = "100% tests passed, 0 tests failed out of 0"
            receipt = execution_receipt("test", 0, log, summary, before, before, before, before, {})
            self.assertEqual(receipt["suite_result"], "NOT_PROVEN")


if __name__ == "__main__":
    unittest.main()
