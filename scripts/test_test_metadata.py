"""Configure compiler-free CMake fixtures; inspect metadata without running tests."""
from __future__ import annotations

import argparse
import json
from pathlib import Path
import shutil
import subprocess
import tempfile


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cmake", default=shutil.which("cmake"))
    args = parser.parse_args()
    if not args.cmake:
        parser.error("CMake is required; supply --cmake when it is not on PATH")
    cmake = Path(args.cmake).resolve()
    ctest = cmake.with_name("ctest.exe" if cmake.suffix == ".exe" else "ctest")
    repo = Path(__file__).resolve().parents[1]
    module = (repo / "cmake/MetroplexTestMetadata.cmake").as_posix()
    root_source = (repo / "CMakeLists.txt").read_text(encoding="utf-8-sig")
    root_include = "include(cmake/MetroplexTestMetadata.cmake)"
    assert root_source.count(root_include) == 1
    assert root_source.rstrip().endswith(root_include)
    assert root_source.index("if(METROPLEX_CPU_CONTRACTS_ONLY)\n") < root_source.index(root_include)
    assert root_source.index("    return()", root_source.index("if(METROPLEX_CPU_CONTRACTS_ONLY)\n")) < root_source.index(root_include)

    reviewed = [
        "metroplex_actor_geometry_diagnostics_tests",
        "metroplex_new_world_creation_tests",
        "metroplex_private_development_ledger_tests",
        "metroplex_private_procurement_bootstrap_tests",
        "metroplex_construction_goods_supply_tests",
        "metroplex_private_development_surplus_tests",
        "metroplex_private_procurement_save_tests",
        "metroplex_actor_geometry_monitor_tests",
    ]
    extended = {
        "metroplex_terrain_cutout_geometry_tests": {"cpu"},
        "metroplex_daily_shop_10": {"cpu", "assets", "filesystem"},
        "metroplex_startup_loading": {"desktop", "filesystem"},
        "metroplex_photo_cursor_focus": {"gpu", "desktop", "runtime-assets", "filesystem"},
        "metroplex_voicevox_runtime_smoke": {"cpu", "assets", "native-runtime"},
    }
    # Echo would be harmless, but these commands must never be executed here.
    header = 'cmake_minimum_required(VERSION 3.25)\nproject(MetadataHarness NONE)\nenable_testing()\nset(BUILD_TESTING ON)\n'
    registrations = ""
    for name in reviewed:
        timeout = 30 if "actor_geometry" in name else 10 if "new_world" in name else 60
        registrations += f'add_test(NAME {name} COMMAND "${{CMAKE_COMMAND}}" -E echo "{name}")\n'
        registrations += f'set_tests_properties({name} PROPERTIES TIMEOUT {timeout} LABELS "domain;regression")\n'
    for name in extended:
        registrations += f'add_test(NAME {name} COMMAND "${{CMAKE_COMMAND}}" -E echo "{name}")\n'
        registrations += f'set_tests_properties({name} PROPERTIES TIMEOUT 17 LABELS "domain")\n'
    registrations += '''
add_test(NAME unknown_graphics COMMAND "${CMAKE_COMMAND}" -E echo unknown)
set_tests_properties(unknown_graphics PROPERTIES TIMEOUT 123 LABELS "graphics")
add_test(NAME existing_cpu COMMAND "${CMAKE_COMMAND}" -E echo cpu)
set_tests_properties(existing_cpu PROPERTIES LABELS "cpu")
add_test(NAME gpu COMMAND "${CMAKE_COMMAND}" -E echo gpu)
set_tests_properties(gpu PROPERTIES LABELS "dx12;graphics")
add_test(NAME mixed_dx12 COMMAND "${CMAKE_COMMAND}" -E echo mixed)
set_tests_properties(mixed_dx12 PROPERTIES LABELS "cpu;dx12")
add_test(NAME mixed_gpu COMMAND "${CMAKE_COMMAND}" -E echo mixed)
set_tests_properties(mixed_gpu PROPERTIES LABELS "cpu;gpu")
add_test(NAME scheduled COMMAND "${CMAKE_COMMAND}" -E echo startup)
set_tests_properties(scheduled PROPERTIES LABELS "startup")
set_property(TEST metroplex_new_world_creation_tests APPEND PROPERTY LABELS startup)
set_tests_properties(unknown_graphics PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    ENVIRONMENT "METROPLEX_METADATA_HARNESS=1" RUN_SERIAL TRUE FIXTURES_REQUIRED synthetic)
'''

    def configure(source: Path, build: Path, body: str) -> tuple[dict, Path]:
        source.mkdir()
        (source / "CMakeLists.txt").write_text(header + body, encoding="utf-8")
        subprocess.run([str(cmake), "-S", str(source), "-B", str(build)], check=True,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        result = subprocess.run([str(ctest), "--test-dir", str(build), "--show-only=json-v1"],
                                check=True, stdout=subprocess.PIPE, text=True)
        inventory = json.loads(result.stdout)
        return {test["name"]: test for test in inventory["tests"]}, build / "metroplex-test-metadata.txt"

    with tempfile.TemporaryDirectory(prefix="metroplex-metadata-") as temporary:
        temporary = Path(temporary)
        before, _ = configure(temporary / "before", temporary / "before-build", registrations)
        after, report_path = configure(temporary / "after", temporary / "after-build",
                                       registrations + f'\ninclude("{module}")\n')
        assert before.keys() == after.keys(), "metadata must preserve every test registration"
        for name, test in before.items():
            def properties(value):
                return {p["name"]: p["value"] for p in value["properties"]}
            old, new = properties(test), properties(after[name])
            assert test["command"] == after[name]["command"], name
            # Fixture working directories differ by construction; each remains its source dir.
            if name == "unknown_graphics":
                assert new.pop("WORKING_DIRECTORY") == str(temporary / "after").replace("\\", "/")
                old.pop("WORKING_DIRECTORY")
            old_labels, new_labels = set(old.pop("LABELS", [])), set(new.pop("LABELS", []))
            assert old == new, (name, old, new)
            expected = old_labels | ({"cpu"} if name in reviewed else set()) | extended.get(name, set())
            if name == "metroplex_actor_geometry_monitor_tests":
                expected.add("performance")
            assert new_labels == expected, (name, new_labels, expected)
        report = report_path.read_text(encoding="utf-8")
        assert "unclassified\tunknown_graphics\ttimeout=123\tlabels=graphics" in report
        assert "cpu\texisting_cpu\ttimeout=unset-or-unbounded" in report
        assert "explicit-gpu\tgpu\t" in report
        assert "mixed-explicit\tmixed_dx12\t" in report
        assert "mixed-explicit\tmixed_gpu\t" in report
        assert "scheduling-only\tscheduled\t" in report
        assert "registered=19\nunclassified=1\n" in report
        assert "desktop\tmetroplex_startup_loading\t" in report
        assert "explicit-gpu\tmetroplex_photo_cursor_focus\t" in report
        # Real repository configurations must refuse a new unreviewed test.
        try:
            configure(temporary / "strict", temporary / "strict-build",
                registrations + f'\nset(PROJECT_NAME Metroplex)\ninclude("{module}")\n')
        except subprocess.CalledProcessError as error:
            assert "unclassified tests" in error.stdout
        else:
            raise AssertionError("unreviewed root tests must fail configuration")
        disabled, disabled_report = configure(temporary / "disabled", temporary / "disabled-build",
            registrations + f'\nset(BUILD_TESTING OFF)\ninclude("{module}")\n')
        assert len(disabled) == len(before) and not disabled_report.exists()
        early, early_report = configure(temporary / "early", temporary / "early-build",
            registrations + f'\nset(BUILD_TESTING ON)\nreturn()\ninclude("{module}")\n')
        assert len(early) == len(before) and not early_report.exists()
    print("CTest metadata harness PASS: labels, commands, limits, fixtures and unknowns preserved; no tests executed")


if __name__ == "__main__":
    main()
