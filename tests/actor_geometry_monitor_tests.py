"""Exercise synthetic faults, then parse the automatically saved diagnostics."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile

with tempfile.TemporaryDirectory(prefix="metroplex-actor-monitor-") as temporary:
    root = Path(temporary)
    subprocess.run([sys.argv[1], str(root)], check=True)
    reports = [json.loads(p.read_text(encoding="utf-8"))
               for p in root.rglob("*.json")]
    reports = [r for r in reports if r]
    assert len(reports) == 14, len(reports)
    for report in reports:
        assert report["schema"] == 1
        assert report["source_stamp"] == 1234567
        assert report["terrain_seed"] == 998877
        assert report["tick"] == 246 and report["tick_known"]
        assert report["checked_count"] > 0
        assert report["invalid_in_checked_range"] > 0
        assert len(report["observed_words"]) == report["vertex_stride"] // 4
        assert len(report["reread_flags"]) == 3
        assert 1 <= len(report["nearby_vertices"]) <= 5
        assert report["build_identity"].startswith("test-injected")
        if sys.platform == "win32":
            assert report["physical_memory_bytes"] > 0
            assert report["page_bytes"] > 0
            assert report["cpu_brand"].strip()
    patrol = next(r for r in reports if r["vertex_index"] == 2801)
    assert patrol["stage"] == "synthetic-retained-patrol"
    assert patrol["flags"] == "0x1501" and patrol["checked_count"] <= 17
    assert patrol["observed_words"][10] == "0x1501"
    assert "\"quoted\"\n" in patrol["build_identity"]
    assert {r["reason"] for r in reports} == {
        "packed-normal-tag-missing", "packed-normal-high-bits", "nonfinite-actor-position"}
    assert not list(root.rglob("*.tmp"))
print("Automatic diagnostic JSON, raw snapshots, context and retention verified")
