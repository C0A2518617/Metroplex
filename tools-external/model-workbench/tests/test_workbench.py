import importlib.util
import contextlib
import io
import json
import sys
import tempfile
import unittest
from pathlib import Path


WORKBENCH = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location("model_workbench", WORKBENCH / "workbench.py")
wb = importlib.util.module_from_spec(SPEC)
assert SPEC.loader is not None
sys.modules[SPEC.name] = wb
SPEC.loader.exec_module(wb)


class WorkbenchTests(unittest.TestCase):
    def setUp(self):
        candidate = Path(__file__).resolve().parents[3] / "assets_source"
        manifest = candidate / "textures" / "buildings" / "textures.manifest"
        self.asset_root = candidate if manifest.is_file() else None

    def test_templates_pass_portable_validation(self):
        for source in sorted((WORKBENCH / "templates").glob("*.commands.json")):
            with self.subTest(source=source.name):
                result = wb.validate_file(source, self.asset_root)
                self.assertTrue(result.ok, result.errors)
                self.assertGreater(result.metrics["estimated_triangles"], 0)

    def test_duplicate_json_key_is_rejected(self):
        with tempfile.TemporaryDirectory() as folder:
            source = Path(folder) / "duplicate.commands.json"
            source.write_text('{"version":1,"version":1,"commands":[]}', encoding="utf-8")
            result = wb.validate_file(source)
            self.assertFalse(result.ok)
            self.assertIn("duplicate JSON key", result.errors[0])

    def test_unsafe_document_mesh_path_is_rejected(self):
        with tempfile.TemporaryDirectory() as folder:
            source = Path(folder) / "unsafe.commands.json"
            payload = {
                "version": 1,
                "commands": [
                    {"op": "new", "name": "Unsafe"},
                    {"op": "set_asset", "mesh_path": "../outside.obj"},
                    {"op": "upsert_material", "name": "Plain"},
                    {"op": "upsert_object", "name": "Mesh", "kind": "imported_mesh", "materials": "Plain"},
                ],
            }
            source.write_text(json.dumps(payload), encoding="utf-8")
            result = wb.validate_file(source)
            self.assertFalse(result.ok)
            self.assertTrue(any("safe relative" in error for error in result.errors))

    def test_missing_texture_is_rejected_when_asset_root_is_known(self):
        with tempfile.TemporaryDirectory() as folder:
            folder_path = Path(folder)
            source = folder_path / "missing.commands.json"
            payload = {
                "version": 1,
                "commands": [
                    {"op": "new", "name": "Missing texture"},
                    {"op": "upsert_material", "name": "Missing", "texture": "no_such_texture"},
                    {"op": "upsert_object", "name": "Body", "kind": "box", "materials": "Missing"},
                ],
            }
            source.write_text(json.dumps(payload), encoding="utf-8")
            result = wb.validate_file(source, self.asset_root)
            self.assertFalse(result.ok)
            self.assertTrue(any(
                "textures.manifest" in error or "texture catalog" in error
                for error in result.errors
            ))

    def test_preview_writes_obj_and_mtl(self):
        source = WORKBENCH / "templates" / "japanese-detached-house.commands.json"
        result = wb.validate_file(source, self.asset_root)
        with tempfile.TemporaryDirectory() as folder:
            output = Path(folder) / "house.obj"
            viewer = wb.write_preview(result, output, self.asset_root)
            self.assertIn("mtllib house.mtl", output.read_text(encoding="utf-8"))
            material_text = output.with_suffix(".mtl").read_text(encoding="utf-8")
            if self.asset_root is not None:
                self.assertIn("map_Kd", material_text)
            else:
                self.assertNotIn("map_Kd", material_text)
            self.assertTrue(viewer.is_file())
            self.assertNotIn("const EMBEDDED_OBJ_BASE64=null;", viewer.read_text(encoding="utf-8"))

    def test_new_assigns_stable_metroplex_id(self):
        parser = wb.build_parser()
        with tempfile.TemporaryDirectory() as folder:
            output = Path(folder) / "new.commands.json"
            args = parser.parse_args([
                "new", "--template", "japanese-lowrise-office", "--name", "大町駅前ビル",
                "--slug", "omachi-ekimae", "--output", str(output),
            ])
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(args.func(args), 0)
            payload = json.loads(output.read_text(encoding="utf-8"))
            asset_id = payload["commands"][0]["id"]
            self.assertTrue(wb.valid_asset_id(asset_id))
            self.assertEqual(payload["commands"][0]["name"], "大町駅前ビル")


if __name__ == "__main__":
    unittest.main()
