"""Planner tests only: no native binaries, subprocesses, build or CTest."""
import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location("test_plan", Path(__file__).resolve().parents[1] / "scripts/test_plan.py")
planner = importlib.util.module_from_spec(spec)
spec.loader.exec_module(planner)


def case(name, labels=(), timeout=None):
    props = [{"name": "LABELS", "value": list(labels)}]
    if timeout is not None:
        props.append({"name": "TIMEOUT", "value": timeout})
    return {"name": name, "properties": props}


def inventory(*tests):
    return {"kind": "ctestInfo", "tests": list(tests)}


class PlanTests(unittest.TestCase):
    def test_explicit_bounded_cpu(self):
        self.assertEqual(planner.tier(case("small", ["cpu"], 30)), "fast")

    def test_unbounded_cpu_is_not_fast(self):
        self.assertEqual(planner.tier(case("small", ["cpu"])), "related")
        self.assertEqual(planner.tier(case("small", ["cpu"], 0)), "related")

    def test_gpu_precedes_cpu(self):
        self.assertEqual(planner.tier(case("small", ["cpu", "dx12"], 10)), "slow")
        self.assertIn("slow labels: dx12", planner.classification(case("small", ["cpu", "dx12"], 10))["reasons"])

    def test_external_runtime_precedes_cpu(self):
        for label in ("desktop", "webview2", "native-runtime"):
            self.assertEqual(planner.tier(case("small", ["cpu", label], 10)), "slow")

    def test_large_and_core_quarantined(self):
        for name in ("metroplex_tests", "metroplex_core_simulation_tests", "new200k", "city_fixture"):
            self.assertEqual(planner.tier(case(name)), "slow")

    def test_long_timeout(self):
        self.assertEqual(planner.tier(case("small", ["cpu"], 120)), "slow")

    def test_all_names_accounted_for(self):
        result = planner.make_plan(inventory(case("small", ["cpu"], 10), case("unknown"), case("dx12")), "slow")
        self.assertEqual(sorted(sum(result["groups"].values(), [])), ["dx12", "small", "unknown"])
        self.assertFalse(result["executed"])
        self.assertEqual(result["classifications"]["unknown"]["tier"], "related")

    def test_related_includes_fast_and_defers_gpu(self):
        result = planner.make_plan(inventory(case("economy_cpu", ["cpu"], 10), case("economy_gpu", ["gpu"])), "related", "economy")
        self.assertEqual(result["selected"], ["economy_cpu"])
        self.assertEqual(result["deferred_slow"], ["economy_gpu"])

    def test_related_requires_scope(self):
        with self.assertRaises(ValueError):
            planner.make_plan(inventory(case("x")), "related")

    def test_stale_inventory_rejected(self):
        with self.assertRaises(ValueError):
            planner.make_plan(inventory(case("x")), "fast", expected_count=278)

    def test_empty_selection_has_no_regex(self):
        result = planner.make_plan(inventory(case("unknown")), "fast")
        self.assertEqual(result["status"], "EMPTY_SELECTION")
        self.assertIsNone(result["ctest_name_regex"])

    def test_literal_ctest_names(self):
        result = planner.make_plan(inventory(case("a.b+", ["cpu"], 10)), "fast")
        self.assertEqual(result["ctest_name_regex"], r"^(?:a\.b\+)$")

    def test_duplicate_rejected(self):
        with self.assertRaises(ValueError):
            planner.make_plan(inventory(case("x"), case("x")), "slow")

    def test_same_input_failure_retained(self):
        data = inventory(case("x", ["cpu"], 10))
        identity = {k: "a" * 64 for k in planner.IDENTITY_FIELDS}
        first = planner.make_plan(data, "fast", identity=identity)
        receipt = {"plan_key": first["plan_key"], "exit_code": 8}
        second = planner.make_plan(data, "fast", identity=identity, receipt=receipt)
        self.assertEqual(second["prior_receipt"], {"status": "SAME_INPUT_RECORDED", "exit_code": 8, "result": "FAIL"})
        self.assertEqual(second["suite_result"], "NOT_RUN")
        identity["fixture_manifest_sha256"] = "b" * 64
        third = planner.make_plan(data, "fast", identity=identity, receipt=receipt)
        self.assertEqual(third["prior_receipt"]["status"], "DIFFERENT_INPUT")

    def test_incomplete_identity_rejected(self):
        with self.assertRaises(ValueError):
            planner.make_plan(inventory(case("x")), "fast", identity={"source_tree_sha256": "a" * 64})

    def test_zero_exit_requires_nonempty_executed_selection(self):
        identity = {k: "a" * 64 for k in planner.IDENTITY_FIELDS}
        data = inventory(case("x", ["cpu"], 10))
        plan = planner.make_plan(data, "fast", identity=identity)
        receipt = {"plan_key": plan["plan_key"], "exit_code": 0}
        self.assertEqual(planner.make_plan(data, "fast", identity=identity, receipt=receipt)["prior_receipt"]["result"], "NOT_PROVEN")
        receipt.update(executed=True, selected=["x"], suite_result="PASS")
        self.assertEqual(planner.make_plan(data, "fast", identity=identity, receipt=receipt)["prior_receipt"]["result"], "PASS")
        empty = planner.make_plan(data, "related", "missing", identity=identity)
        receipt.update(plan_key=empty["plan_key"], selected=[])
        self.assertEqual(planner.make_plan(data, "related", "missing", identity=identity, receipt=receipt)["prior_receipt"]["result"], "NOT_PROVEN")

    def test_source_and_config_mismatch_preserve_recorded_failure(self):
        data = inventory(case("x", ["cpu"], 10))
        identity = {k: "a" * 64 for k in planner.IDENTITY_FIELDS}
        plan = planner.make_plan(data, "fast", identity=identity)
        for field in ("source_tree_sha256", "configure_sha256"):
            changed = dict(identity, **{field: "b" * 64})
            result = planner.make_plan(data, "fast", identity=changed, receipt={"plan_key": plan["plan_key"], "exit_code": 8})
            self.assertEqual(result["prior_receipt"], {"status": "DIFFERENT_INPUT", "exit_code": 8, "result": "FAIL"})

    def test_invalid_regex_rejected(self):
        with self.assertRaises(ValueError):
            planner.make_plan(inventory(case("x")), "related", "[")


if __name__ == "__main__":
    unittest.main()
