"""Read an existing CTest JSON inventory and print a plan. Never execute tests/builds."""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import re
import sys

VERSION = 3
SLOW_LABELS = {"dx12", "gpu", "desktop", "webview2", "native-runtime", "long", "performance", "fresh-process", "startup", "city", "e2e"}
SLOW_NAME = re.compile(r"dx12|benchmark|capture|startup|loading|fixture|soak|(?:200k|50000|200000|1000000)|shinkyo|hachiyo|core_simulation|^metroplex_tests$")
IDENTITY_FIELDS = {"source_tree_sha256", "artifact_manifest_sha256", "configure_sha256",
                   "fixture_manifest_sha256", "environment_sha256"}


def digest(value):
    return hashlib.sha256(json.dumps(value, sort_keys=True, separators=(",", ":")).encode()).hexdigest()


def classification(test):
    props = {p["name"]: p["value"] for p in test.get("properties", [])}
    labels = props.get("LABELS", [])
    if not isinstance(labels, list):
        raise ValueError("LABELS must be a list in CTest JSON")
    timeout = props.get("TIMEOUT")
    reasons = []
    if slow_labels := sorted(SLOW_LABELS.intersection(labels)):
        reasons.append("slow labels: " + ", ".join(slow_labels))
    if SLOW_NAME.search(test["name"]):
        reasons.append("conservative slow-name rule")
    if timeout is not None and float(timeout) > 60:
        reasons.append("TIMEOUT > 60 seconds")
    if reasons:
        return {"tier": "slow", "reasons": reasons}
    # Missing/unbounded metadata never implies fast. No historical failures excluded.
    if "cpu" in labels and timeout is not None and 0 < float(timeout) <= 30:
        return {"tier": "fast", "reasons": ["explicit cpu label and positive TIMEOUT <= 30 seconds"]}
    return {"tier": "related", "reasons": ["insufficient metadata for fast; manual review required"]}


def tier(test):
    return classification(test)["tier"]


def make_plan(inventory, selected_tier, pattern=None, expected_count=None, identity=None, receipt=None):
    if inventory.get("kind") != "ctestInfo":
        raise ValueError("expected CTest --show-only=json-v1 inventory")
    tests = inventory["tests"]
    names = [t["name"] for t in tests]
    if not tests or len(names) != len(set(names)):
        raise ValueError("empty inventory or duplicate test names")
    if expected_count is not None and len(tests) != expected_count:
        raise ValueError(f"inventory has {len(tests)} tests; expected {expected_count}; stale/configuration mismatch")
    if selected_tier == "related" and not pattern:
        raise ValueError("related requires --match: select names/labels deliberately")
    try:
        match = re.compile(pattern) if pattern else None
    except re.error as error:
        raise ValueError(f"invalid --match: {error}") from error
    groups = {key: [] for key in ("fast", "related", "slow")}
    selected = []
    deferred = []
    classifications = {}
    for test in sorted(tests, key=lambda t: t["name"]):
        classifications[test["name"]] = classification(test)
        group = classifications[test["name"]]["tier"]
        groups[group].append(test["name"])
        searchable = test["name"] + " " + " ".join(str(p.get("value")) for p in test.get("properties", []) if p["name"] == "LABELS")
        relevant = match is None or match.search(searchable) is not None
        # Related includes relevant fast cases; GPU/large cases remain explicitly deferred.
        eligible = group != "slow" if selected_tier == "related" else group == selected_tier
        if relevant and eligible:
            selected.append(test["name"])
        elif relevant and selected_tier == "related" and group == "slow":
            deferred.append(test["name"])
    if identity is not None:
        if set(identity) != IDENTITY_FIELDS or any(not isinstance(v, str) or re.fullmatch(r"[0-9a-f]{64}", v) is None for v in identity.values()):
            raise ValueError("identity requires exactly five SHA256 manifest fields; see documentation")
    key = digest({"version": VERSION, "inventory": inventory, "identity": identity, "selected": selected})
    prior = {"status": "NO_REUSE_PROOF"}
    if receipt is not None:
        if identity is None:
            raise ValueError("receipt comparison requires --identity")
        code = receipt.get("exit_code")
        if type(code) is not int:
            raise ValueError("receipt exit_code must be an integer")
        execution_proven = (bool(selected) and receipt.get("executed") is True
                            and receipt.get("selected") == selected
                            and receipt.get("suite_result") == "PASS")
        prior = {"status": "SAME_INPUT_RECORDED" if receipt.get("plan_key") == key else "DIFFERENT_INPUT",
                 "exit_code": code, "result": "FAIL" if code != 0 else ("PASS" if execution_proven else "NOT_PROVEN")}
    regex = "^(?:" + "|".join(re.escape(name) for name in selected) + ")$" if selected else None
    return {"status": "PLAN_ONLY" if selected else "EMPTY_SELECTION", "executed": False,
            "suite_result": "NOT_RUN", "policy_version": VERSION, "plan_key": key,
            "reuse_identity_supplied": identity is not None, "prior_receipt": prior,
            "inventory_count": len(tests), "tier": selected_tier, "groups": groups,
            "classifications": classifications,
            "selected": selected, "deferred_slow": deferred, "ctest_name_regex": regex,
            "required_gate": "build.bat test (all targets + Web UI + full CTest); unchanged",
            "warning": "Partitions are planning hints; related contains unclassified tests requiring manual review. No release acceptance implied."}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("tier", choices=("fast", "related", "slow"))
    parser.add_argument("--inventory", type=Path, required=True)
    parser.add_argument("--match")
    parser.add_argument("--expected-count", type=int)
    parser.add_argument("--identity", type=Path)
    parser.add_argument("--receipt", type=Path)
    args = parser.parse_args()
    def read(path):
        return json.loads(path.read_text(encoding="utf-8-sig")) if path else None
    try:
        plan = make_plan(read(args.inventory), args.tier, args.match, args.expected_count,
                         read(args.identity), read(args.receipt))
        print(json.dumps(plan, indent=2, ensure_ascii=True))
        return 0 if plan["selected"] else 2
    except (ValueError, KeyError, TypeError, OSError) as error:
        print(f"test_plan: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
