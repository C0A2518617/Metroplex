"""Contract tests for benchmark argument construction and frame statistics."""
import importlib.util
from pathlib import Path
import tempfile
import subprocess
from types import SimpleNamespace
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("benchmark_memory", ROOT / "scripts/benchmark_memory.py")
runner = importlib.util.module_from_spec(spec)
spec.loader.exec_module(runner)


def arguments(**overrides):
    data = dict(exe=Path("game.exe"), city_source=None, city=None, terrain=None, seed=None,
                scenario=None, seconds="30", warmup="60", height="145", live=False,
                speed="1", cpu_serial=False, disable_loading_prefetch=False, still=False,
                fixed_ui=False, time_based_camera=False, freeze_animation=False, hour=None, weather=None)
    data.update(overrides)
    return SimpleNamespace(**data)


class BenchmarkMemoryTests(unittest.TestCase):
    def test_existing_fixture_defaults_and_explicit_fixture(self):
        command, scenario = runner.build_command(arguments(), Path("out"), Path("profile"))
        self.assertIn("--play-city=200000", command)
        self.assertIn("--flat-terrain", command)
        self.assertEqual(scenario, "city200k")
        command, _ = runner.build_command(arguments(city="50000", terrain="natural", seed=42,
                                    scenario="pan", weather="rain", hour="22", fixed_ui=True, time_based_camera=True),
                                    Path("out"), Path("profile"))
        for expected in ("--play-city=50000", "--seed=42", "--weather=rain", "--time-of-day=22",
                         "--perf-scenario=pan", "--perf-fixed-ui", "--perf-time-based-camera"):
            self.assertIn(expected, command)
        self.assertNotIn("--flat-terrain", command)
        self.assertNotIn("--perf-still-camera", command)

    def test_save_owns_terrain_and_seed(self):
        command, scenario = runner.build_command(arguments(city_source=Path("empty.mplxsave")),
                                                  Path("out"), Path("profile"))
        self.assertEqual(scenario, "static")
        self.assertTrue(any(item.startswith("--perf-city-source=") for item in command))
        self.assertFalse(any(item.startswith(("--play-city=", "--seed=")) for item in command))
        self.assertNotIn("--flat-terrain", command)

    def test_process_timeout_and_interruption_are_reaped(self):
        class InterruptedProcess:
            returncode = None
            def __init__(self, error):
                self.error = error
                self.killed = False
                self.waits = 0
            def wait(self, timeout=None):
                self.waits += 1
                if self.waits == 1:
                    raise self.error
                self.returncode = -1
                return -1
            def poll(self):
                return self.returncode
            def kill(self):
                self.killed = True
        for error in (subprocess.TimeoutExpired("game", 1), KeyboardInterrupt()):
            process = InterruptedProcess(error)
            with self.assertRaises(type(error)):
                runner.wait_for_process(process, 1, ["game"])
            self.assertTrue(process.killed)
            self.assertEqual(process.waits, 2)

    def test_scene_capture_default_and_explicit_opt_out(self):
        command, _ = runner.build_command(arguments(), Path("out"), Path("profile"))
        self.assertIn("--perf-scene-capture", command)
        self.assertIn("--perf-scene-png", command)
        command, _ = runner.build_command(arguments(no_scene_capture=True), Path("out"), Path("profile"))
        self.assertNotIn("--perf-scene-capture", command)
        self.assertNotIn("--perf-scene-png", command)
        self.assertIn("--perf-width=1920", command)

    def test_material_format_and_water_controls(self):
        controls = runner.runtime_controls({}, False)
        self.assertTrue(controls['virtual_material_compact_effective'])
        self.assertEqual(controls['virtual_material_bytes_per_texel_effective'], 8)
        controls = runner.runtime_controls({'METROPLEX_EXPERIMENTAL_VIRTUAL_MATERIAL_COMPACT':'0'}, False)
        self.assertEqual(controls['virtual_material_bytes_per_texel_effective'], 12)
        self.assertEqual(controls['virtual_material_compact_override'], '0')
        controls = runner.runtime_controls({'METROPLEX_EXPERIMENTAL_VIRTUAL_MATERIAL_COMPACT':'0',
            'METROPLEX_EXPERIMENTAL_VIRTUAL_MATERIAL_PACKED_NORMAL':'0'}, False)
        self.assertEqual(controls['virtual_material_bytes_per_texel_effective'], 16)
        controls = runner.runtime_controls({'METROPLEX_EXPERIMENTAL_VIRTUAL_MATERIAL_COMPACT':'01',
            'METROPLEX_EXPERIMENTAL_VIRTUAL_MATERIAL_PACKED_NORMAL':'0'}, False)
        self.assertTrue(controls['virtual_material_compact_effective'])
        self.assertEqual(controls['virtual_material_bytes_per_texel_effective'], 8)

    def test_runtime_controls_default_on_and_explicit_override(self):
        controls = runner.runtime_controls({}, False)
        self.assertTrue(controls['specialized_terrain_requested'])
        self.assertTrue(controls['water_predication_requested'])
        self.assertTrue(controls['terrain_material_cache_requested'])
        self.assertTrue(controls['water_range_cull_requested'])
        self.assertTrue(controls['normal_composite_requested'])
        self.assertTrue(controls['ground_air_lut_requested'])
        self.assertTrue(controls['coarse_shadow_snap_requested'])
        self.assertFalse(controls['water_query_every_frame_requested'])
        self.assertIsNone(controls['default_on_overrides']['METROPLEX_EXPERIMENTAL_SPECIALIZED_TERRAIN'])
        controls = runner.runtime_controls({'METROPLEX_EXPERIMENTAL_SPECIALIZED_TERRAIN': '0',
                                            'METROPLEX_WATER_QUERY_EVERY_FRAME': '1',
                                            'METROPLEX_EXPERIMENTAL_TERRAIN_MATERIAL_CACHE': '0',
                                            'METROPLEX_EXPERIMENTAL_WATER_RANGE_CULL': '0',
                                            'METROPLEX_EXPERIMENTAL_NORMAL_COMPOSITE': '0',
                                            'METROPLEX_EXPERIMENTAL_GROUND_AIR_LUT': '0',
                                            'METROPLEX_EXPERIMENTAL_COARSE_SHADOW_SNAP': '0'}, True)
        self.assertFalse(controls['specialized_terrain_requested'])
        self.assertFalse(controls['terrain_material_cache_requested'])
        self.assertFalse(controls['water_range_cull_requested'])
        self.assertFalse(controls['normal_composite_requested'])
        self.assertEqual(controls['default_on_overrides']['METROPLEX_EXPERIMENTAL_NORMAL_COMPOSITE'], '0')
        self.assertFalse(controls['ground_air_lut_requested'])
        self.assertEqual(controls['default_on_overrides']['METROPLEX_EXPERIMENTAL_GROUND_AIR_LUT'], '0')
        self.assertFalse(controls['coarse_shadow_snap_requested'])
        self.assertEqual(controls['coarse_shadow_snap_override'], '0')
        self.assertEqual(controls['default_on_overrides']['METROPLEX_EXPERIMENTAL_TERRAIN_MATERIAL_CACHE'], '0')
        self.assertEqual(controls['default_on_overrides']['METROPLEX_EXPERIMENTAL_WATER_RANGE_CULL'], '0')
        self.assertEqual(controls['default_on_overrides']['METROPLEX_EXPERIMENTAL_SPECIALIZED_TERRAIN'], '0')
        self.assertTrue(controls['water_query_every_frame_requested'])
        self.assertFalse(controls['loading_prefetch_requested'])

    def test_experimental_effective_controls(self):
        controls = runner.runtime_controls({}, False)
        self.assertTrue(controls['virtual_material_requested'])
        self.assertTrue(controls['virtual_material_packed_normal_effective'])
        self.assertTrue(controls['small_noise_prefix_effective'])
        self.assertEqual(controls['virtual_material_fill_budget_effective'], 1)
        self.assertEqual(controls['shadow_snap_step_effective'], 32)
        flags = {'METROPLEX_EXPERIMENTAL_VIRTUAL_MATERIAL': '0',
                 'METROPLEX_EXPERIMENTAL_VIRTUAL_MATERIAL_PACKED_NORMAL': '0',
                 'METROPLEX_EXPERIMENTAL_SMALL_NOISE_PREFIX': '0',
                 'METROPLEX_VIRTUAL_MATERIAL_FILL_BUDGET': '2',
                 'METROPLEX_EXPERIMENTAL_SHADOW_SNAP_STEP': '16'}
        controls = runner.runtime_controls(flags, False)
        self.assertFalse(controls['virtual_material_requested'])
        self.assertFalse(controls['virtual_material_packed_normal_effective'])
        self.assertFalse(controls['small_noise_prefix_effective'])
        self.assertEqual(controls['virtual_material_fill_budget_effective'], 2)
        self.assertEqual(controls['shadow_snap_step_effective'], 16)
        controls = runner.runtime_controls({key: '01' for key in flags}, False)
        self.assertTrue(controls['virtual_material_requested'])
        self.assertTrue(controls['small_noise_prefix_effective'])
        self.assertTrue(controls['virtual_material_packed_normal_effective'])
        self.assertEqual(controls['virtual_material_fill_budget_effective'], 1)
        self.assertEqual(controls['shadow_snap_step_effective'], 32)

    def test_freeze_animation_is_opt_in(self):
        command, _ = runner.build_command(arguments(), Path("out"), Path("profile"))
        self.assertNotIn("--perf-frozen-animation", command)
        command, _ = runner.build_command(arguments(freeze_animation=True), Path("out"), Path("profile"))
        self.assertIn("--perf-frozen-animation", command)

    def test_cloud_volume_runtime_controls(self):
        controls = runner.runtime_controls({}, False)
        self.assertTrue(controls['cloud_volume_lut_requested'])
        self.assertEqual(controls['cloud_volume_scale_effective'], 4)
        controls = runner.runtime_controls({'METROPLEX_EXPERIMENTAL_CLOUD_VOLUME_LUT': '1',
                                           'METROPLEX_CLOUD_VOLUME_SCALE': '2'}, False)
        self.assertTrue(controls['cloud_volume_lut_requested'])
        self.assertEqual(controls['cloud_volume_scale_effective'], 2)
        controls = runner.runtime_controls({'METROPLEX_EXPERIMENTAL_CLOUD_VOLUME_LUT': '01',
                                           'METROPLEX_CLOUD_VOLUME_SCALE': '02'}, False)
        self.assertTrue(controls['cloud_volume_lut_requested'])
        self.assertEqual(controls['cloud_volume_scale_effective'], 4)
        controls = runner.runtime_controls({'METROPLEX_EXPERIMENTAL_CLOUD_VOLUME_LUT': '0'}, False)
        self.assertFalse(controls['cloud_volume_lut_requested'])

    def test_preview_default_and_opt_in(self):
        command, _ = runner.build_command(arguments(), Path("out"), Path("profile"))
        self.assertIn("--perf-no-ui-preview", command)
        command, _ = runner.build_command(arguments(ui_preview=True), Path("out"), Path("profile"))
        self.assertNotIn("--perf-no-ui-preview", command)

    def test_frame_percentiles_and_budget(self):
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp)
            (directory / "perf.txt").write_text("fps=40\nshadow_static_bind_cascades=2\nwater_empty_passes_skipped=3\n", encoding="utf-8")
            (directory / "perf.txt.frames.csv").write_text("frame_ms\n10\n16\n20\n40\n", encoding="utf-8")
            summary = runner.summarize_performance(directory)
            self.assertEqual(summary["shadow_static_bind_cascades"], 2)
            self.assertEqual(summary["water_empty_passes_skipped"], 3)
            self.assertEqual(summary["frame_time_p50_ms"], 18)
            self.assertEqual(summary["frame_time_p95_ms"], 40)
            self.assertEqual(summary["frame_time_p99_ms"], 40)
            self.assertEqual(summary["frames_over_60fps_budget_percent"], 50)
            self.assertEqual(summary["frames_over_30fps_budget_percent"], 25)


if __name__ == "__main__":
    unittest.main()
