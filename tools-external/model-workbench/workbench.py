#!/usr/bin/env python3
"""Portable authoring, validation, and preview tools for Metroplex models.

This intentionally uses only the Python standard library so that the same source
files can be produced on Windows and macOS.  Metroplex's native Asset Builder CLI
remains the authority for publication.
"""

from __future__ import annotations

import argparse
import base64
import copy
import json
import math
import os
import re
import secrets
import shutil
import subprocess
import sys
import tempfile
import unicodedata
import webbrowser
from dataclasses import dataclass, field
from pathlib import Path, PurePosixPath
from typing import Any, Iterable


MAX_BYTES = 1024 * 1024
MAX_DEPTH = 16
MAX_NODES = 16_384
MAX_COMMANDS = 1_024
MAX_MATERIALS = 256
MAX_OBJECTS = 512
MAX_INSTANCES = 4_096
PORTABLE_OBJECT_TARGET = 32
PORTABLE_INSTANCE_TARGET = 128
PORTABLE_MATERIAL_TARGET = 8
PORTABLE_TRIANGLE_TARGET = 20_000

ASSET_TYPES = {"building", "station_component", "prop", "vehicle", "infrastructure"}
OBJECT_KINDS = {"box", "plane", "cylinder", "imported_mesh"}
BUILDING_USES = {"residential", "commercial", "industrial", "office"}
DENSITIES = {"low", "medium", "high"}
ALPHA_MODES = {"opaque", "mask"}
OPS = {
    "new": {"op", "id", "name", "asset_type", "provenance"},
    "set_asset": {
        "op", "name", "asset_type", "mesh_path", "provenance", "size",
        "ground_offset", "orientation", "preview_camera", "thumbnail",
    },
    "set_building": {
        "op", "enabled", "use", "density", "level", "footprint",
        "road_frontage", "scale_range", "theme",
    },
    "upsert_material": {
        "op", "name", "texture", "reflectivity", "roughness", "emission",
        "color", "texture_scale_m", "alpha_mode", "alpha_cutoff", "double_sided",
    },
    "upsert_object": {
        "op", "id", "name", "kind", "position", "rotation", "dimensions",
        "array_count", "array_spacing", "segments", "materials",
    },
    "delete_object": {"op", "id", "name"},
}
FACE_NAMES = ("front", "back", "left", "right", "top", "bottom")


class DuplicateKey(ValueError):
    pass


def _pairs_no_duplicates(pairs: list[tuple[str, Any]]) -> dict[str, Any]:
    result: dict[str, Any] = {}
    for key, value in pairs:
        if key in result:
            raise DuplicateKey(f"duplicate JSON key: {key}")
        result[key] = value
    return result


def _bad_constant(value: str) -> None:
    raise ValueError(f"invalid JSON number: {value}")


def load_json(path: Path) -> Any:
    data = path.read_bytes()
    if len(data) > MAX_BYTES:
        raise ValueError(f"command file exceeds {MAX_BYTES} bytes")
    return json.loads(
        data.decode("utf-8-sig"),
        object_pairs_hook=_pairs_no_duplicates,
        parse_constant=_bad_constant,
    )


def json_complexity(value: Any, depth: int = 1) -> tuple[int, int]:
    if depth > MAX_DEPTH:
        raise ValueError(f"JSON nesting exceeds {MAX_DEPTH} levels")
    count = 1
    deepest = depth
    children: Iterable[Any] = value.values() if isinstance(value, dict) else value if isinstance(value, list) else ()
    for child in children:
        child_count, child_depth = json_complexity(child, depth + 1)
        count += child_count
        deepest = max(deepest, child_depth)
        if count > MAX_NODES:
            raise ValueError(f"JSON node count exceeds {MAX_NODES}")
    return count, deepest


def is_number(value: Any) -> bool:
    return isinstance(value, (int, float)) and not isinstance(value, bool) and math.isfinite(float(value))


def vec(value: Any, length: int, label: str, errors: list[str]) -> list[float] | None:
    if not isinstance(value, list) or len(value) != length or not all(is_number(v) for v in value):
        errors.append(f"{label} must contain {length} finite numbers")
        return None
    return [float(v) for v in value]


def safe_relative(path_text: str) -> bool:
    if not path_text or "\\" in path_text:
        return False
    path = PurePosixPath(path_text)
    return not path.is_absolute() and ".." not in path.parts and ":" not in path_text


def has_control(value: str) -> bool:
    return any(ord(character) < 32 or ord(character) == 127 for character in value)


def has_replacement(value: str) -> bool:
    return "\ufffd" in value


def new_asset_id() -> str:
    return "-".join(secrets.token_hex(4) for _ in range(4))


def valid_asset_id(value: Any) -> bool:
    return isinstance(value, str) and re.fullmatch(r"[0-9a-fA-F]{8}(?:-[0-9a-fA-F]{8}){3}", value) is not None


def default_document() -> dict[str, Any]:
    return {
        "id": "",
        "name": "Untitled asset",
        "asset_type": "building",
        "mesh_path": "",
        "provenance": "",
        "size": 1.0,
        "ground_offset": 0.0,
        "orientation": 0.0,
        "preview_camera": "",
        "thumbnail": "",
        "building": {
            "enabled": False,
            "use": "residential",
            "density": "low",
            "level": 1,
            "footprint": [8.0, 8.0],
            "road_frontage": 8.0,
            "scale_range": [0.85, 1.15],
            "theme": "metroplex",
        },
        "materials": [],
        "objects": [],
    }


@dataclass
class Result:
    source: str
    ok: bool = True
    errors: list[str] = field(default_factory=list)
    warnings: list[str] = field(default_factory=list)
    metrics: dict[str, Any] = field(default_factory=dict)
    document: dict[str, Any] | None = None

    def error(self, message: str) -> None:
        self.errors.append(message)
        self.ok = False

    def warn(self, message: str) -> None:
        self.warnings.append(message)

    def public(self) -> dict[str, Any]:
        return {
            "ok": self.ok,
            "source": self.source,
            "errors": self.errors,
            "warnings": self.warnings,
            "metrics": self.metrics,
        }


def command_error(result: Result, index: int, message: str) -> None:
    result.error(f"commands[{index}]: {message}")


def material_defaults(name: str) -> dict[str, Any]:
    return {
        "name": name,
        "texture": "",
        "reflectivity": 0.0,
        "roughness": 0.8,
        "emission": 0.0,
        "color": [1.0, 1.0, 1.0, 1.0],
        "texture_scale_m": 1.0,
        "alpha_mode": "opaque",
        "alpha_cutoff": 0.5,
        "double_sided": False,
    }


def object_defaults(object_id: int, name: str, kind: str) -> dict[str, Any]:
    return {
        "id": object_id,
        "name": name,
        "kind": kind,
        "position": [0.0, 0.0, 0.0],
        "rotation": [0.0, 0.0, 0.0],
        "dimensions": [1.0, 1.0, 1.0],
        "array_count": [1, 1, 1],
        "array_spacing": [0.0, 0.0, 0.0],
        "segments": 12,
        "materials": {},
    }


def update_known(target: dict[str, Any], command: dict[str, Any], ignored: set[str]) -> None:
    for key, value in command.items():
        if key not in ignored:
            target[key] = copy.deepcopy(value)


def apply_commands(root: Any, result: Result) -> dict[str, Any] | None:
    if not isinstance(root, dict):
        result.error("root must be an object")
        return None
    unknown_root = set(root) - {"version", "commands"}
    if unknown_root:
        result.error(f"unknown root fields: {', '.join(sorted(unknown_root))}")
    if root.get("version") != 1:
        result.error("version must be 1")
    commands = root.get("commands")
    if not isinstance(commands, list):
        result.error("commands must be an array")
        return None
    if len(commands) > MAX_COMMANDS:
        result.error(f"commands exceeds {MAX_COMMANDS}")
        return None

    document = default_document()
    initialized = False
    for index, command in enumerate(commands):
        if not isinstance(command, dict):
            command_error(result, index, "command must be an object")
            continue
        op = command.get("op")
        if op not in OPS:
            command_error(result, index, f"unsupported op: {op!r}")
            continue
        unknown = set(command) - OPS[op]
        if unknown:
            command_error(result, index, f"unknown fields for {op}: {', '.join(sorted(unknown))}")
            continue

        if op == "new":
            name = command.get("name")
            if not isinstance(name, str) or not name.strip():
                command_error(result, index, "new.name must be non-empty")
                continue
            document = default_document()
            document["name"] = name.strip()
            document["id"] = command.get("id", new_asset_id())
            document["asset_type"] = command.get("asset_type", "building")
            document["provenance"] = command.get("provenance", "")
            initialized = True
            continue

        if not initialized:
            command_error(result, index, "the first modifying command must follow new")
            continue

        if op == "set_asset":
            update_known(document, command, {"op"})
        elif op == "set_building":
            update_known(document["building"], command, {"op"})
        elif op == "upsert_material":
            name = command.get("name")
            if not isinstance(name, str) or not name.strip():
                command_error(result, index, "material name must be non-empty")
                continue
            material = next((m for m in document["materials"] if m["name"] == name), None)
            if material is None:
                material = material_defaults(name)
                document["materials"].append(material)
            update_known(material, command, {"op"})
        elif op == "upsert_object":
            object_id = command.get("id")
            name = command.get("name")
            obj = None
            if isinstance(object_id, int) and not isinstance(object_id, bool):
                obj = next((o for o in document["objects"] if o["id"] == object_id), None)
            if obj is None and isinstance(name, str):
                obj = next((o for o in document["objects"] if o["name"] == name), None)
            if obj is None:
                kind = command.get("kind")
                if not isinstance(name, str) or not name.strip() or kind not in OBJECT_KINDS:
                    command_error(result, index, "new object requires a non-empty name and valid kind")
                    continue
                next_id = max((o["id"] for o in document["objects"]), default=0) + 1
                obj = object_defaults(object_id if isinstance(object_id, int) else next_id, name.strip(), kind)
                document["objects"].append(obj)
            update_known(obj, command, {"op"})
        elif op == "delete_object":
            has_id = "id" in command
            has_name = "name" in command
            if has_id == has_name:
                command_error(result, index, "delete_object requires exactly one of id or name")
                continue
            before = len(document["objects"])
            key = "id" if has_id else "name"
            document["objects"] = [o for o in document["objects"] if o.get(key) != command[key]]
            if before == len(document["objects"]):
                command_error(result, index, f"object {command[key]!r} was not found")
    if not initialized:
        result.error("command batch does not contain new")
    return document


def load_texture_manifest(asset_root: Path | None) -> dict[str, Path]:
    found: dict[str, Path] = {}
    if asset_root is None:
        return found
    texture_root = asset_root / "textures" / "buildings"
    manifest = texture_root / "textures.manifest"
    if not manifest.is_file():
        return found
    for raw_line in manifest.read_text(encoding="utf-8-sig").splitlines():
        line = raw_line.strip()
        if not line or line.startswith("#"):
            continue
        parts = [p.strip() for p in line.split("|")]
        if len(parts) < 4:
            continue
        relative = parts[3]
        path = texture_root / relative
        for key in (parts[1], parts[2], relative, Path(relative).stem):
            if key:
                found[key] = path
    return found


def load_bundled_texture_names() -> set[str]:
    catalog = Path(__file__).resolve().parent / "catalogs" / "building-textures.json"
    try:
        payload = json.loads(catalog.read_text(encoding="utf-8"))
    except (OSError, ValueError, json.JSONDecodeError):
        return set()
    names: set[str] = set()
    for texture in payload.get("textures", []):
        if not isinstance(texture, dict):
            continue
        for key in ("id", "name", "file"):
            value = texture.get(key)
            if isinstance(value, str) and value:
                names.add(value)
                names.add(Path(value).stem)
    return names


def validate_material(material: dict[str, Any], index: int, result: Result) -> None:
    label = f"material[{index}]"
    if not isinstance(material.get("name"), str) or not material["name"].strip():
        result.error(f"{label} name must be non-empty")
    elif has_control(material["name"]) or has_replacement(material["name"]):
        result.error(f"{label}.name contains an invalid character")
    if not isinstance(material.get("texture"), str):
        result.error(f"{label}.texture must be a string")
    elif has_control(material["texture"]) or has_replacement(material["texture"]):
        result.error(f"{label}.texture contains an invalid character")
    for key in ("reflectivity", "roughness", "alpha_cutoff"):
        value = material.get(key)
        if not is_number(value) or not 0 <= float(value) <= 1:
            result.error(f"{label}.{key} must be between 0 and 1")
    if not is_number(material.get("emission")) or not 0 <= float(material["emission"]) <= 1000:
        result.error(f"{label}.emission must be between 0 and 1000")
    if not is_number(material.get("texture_scale_m")) or not 0 < float(material["texture_scale_m"]) <= 10000:
        result.error(f"{label}.texture_scale_m must be greater than 0 and at most 10000")
    color = vec(material.get("color"), 4, f"{label}.color", result.errors)
    if color is not None and any(v < 0 or v > 1 for v in color):
        result.error(f"{label}.color components must be between 0 and 1")
    if material.get("alpha_mode") not in ALPHA_MODES:
        result.error(f"{label}.alpha_mode must be opaque or mask")
    if material.get("alpha_mode") == "mask" and not material.get("texture"):
        result.error(f"{label} alpha mask requires a texture")
    if not isinstance(material.get("double_sided"), bool):
        result.error(f"{label}.double_sided must be boolean")


def validate_object(obj: dict[str, Any], index: int, material_names: set[str], result: Result) -> tuple[int, int, int]:
    label = f"object[{index}]"
    if not isinstance(obj.get("id"), int) or isinstance(obj.get("id"), bool) or obj["id"] <= 0:
        result.error(f"{label}.id must be a positive integer")
    if not isinstance(obj.get("name"), str) or not obj["name"].strip():
        result.error(f"{label}.name must be non-empty")
    kind = obj.get("kind")
    if kind not in OBJECT_KINDS:
        result.error(f"{label}.kind is invalid")
    for key in ("position", "rotation", "dimensions", "array_spacing"):
        values = vec(obj.get(key), 3, f"{label}.{key}", result.errors)
        if key == "dimensions" and values is not None and any(v <= 0 or v > 10000 for v in values):
            result.error(f"{label}.dimensions must be greater than 0 and at most 10000")
        if key == "position" and values is not None and any(abs(v) > 100000 for v in values):
            result.error(f"{label}.position must be within +/-100000")
        if key == "array_spacing" and values is not None and any(abs(v) > 10000 for v in values):
            result.error(f"{label}.array_spacing must be within +/-10000")
    counts = obj.get("array_count")
    if not isinstance(counts, list) or len(counts) != 3 or any(not isinstance(v, int) or isinstance(v, bool) or not 1 <= v <= 64 for v in counts):
        result.error(f"{label}.array_count must contain three integers from 1 to 64")
        instances = 0
    else:
        instances = math.prod(counts)
    segments = obj.get("segments")
    if kind == "cylinder" and (not isinstance(segments, int) or isinstance(segments, bool) or not 3 <= segments <= 64):
        result.error(f"{label}.segments must be an integer from 3 to 64")
        segments = 3
    elif not isinstance(segments, int) or isinstance(segments, bool):
        segments = 12
    if kind == "imported_mesh":
        result.warn(f"{label} uses the document mesh_path and requires native preview validation")
    materials = obj.get("materials")
    refs: list[str]
    if isinstance(materials, str):
        refs = [materials]
    elif isinstance(materials, dict):
        bad_faces = set(materials) - {"all", "sides", *FACE_NAMES}
        if bad_faces:
            result.error(f"{label}.materials has invalid faces: {', '.join(sorted(bad_faces))}")
        refs = list(materials.values())
        if any(not isinstance(value, str) for value in refs):
            result.error(f"{label}.materials values must be material names")
            refs = [value for value in refs if isinstance(value, str)]
    else:
        result.error(f"{label}.materials must be a material name or face map")
        refs = []
    for name in refs:
        if name not in material_names:
            result.error(f"{label} references missing material {name!r}")
    if not refs and not material_names:
        result.error(f"{label} requires at least one document material")

    if kind == "box":
        vertices, triangles = 24, 12
    elif kind == "plane":
        vertices, triangles = 4, 2
    elif kind == "cylinder":
        vertices, triangles = 10 * segments, 4 * segments
    else:
        vertices, triangles = 0, 0
    return instances, vertices * instances, triangles * instances


def rotate_xyz(point: tuple[float, float, float], rotation: list[float]) -> tuple[float, float, float]:
    x, y, z = point
    rx, ry, rz = (math.radians(v) for v in rotation)
    y, z = y * math.cos(rx) - z * math.sin(rx), y * math.sin(rx) + z * math.cos(rx)
    x, z = x * math.cos(ry) + z * math.sin(ry), -x * math.sin(ry) + z * math.cos(ry)
    x, y = x * math.cos(rz) - y * math.sin(rz), x * math.sin(rz) + y * math.cos(rz)
    return x, y, z


def world_point(point: tuple[float, float, float], obj: dict[str, Any], document: dict[str, Any], offset: tuple[float, float, float]) -> tuple[float, float, float]:
    x, y, z = rotate_xyz(point, obj["rotation"])
    x += obj["position"][0] + offset[0]
    y += obj["position"][1] + offset[1]
    z += obj["position"][2] + offset[2]
    x *= document["size"]
    y = y * document["size"] + document["ground_offset"]
    z *= document["size"]
    angle = math.radians(document["orientation"])
    return x * math.cos(angle) + z * math.sin(angle), y, -x * math.sin(angle) + z * math.cos(angle)


def object_offsets(obj: dict[str, Any]) -> Iterable[tuple[float, float, float]]:
    counts = obj["array_count"]
    spacing = obj["array_spacing"]
    for ix in range(counts[0]):
        for iy in range(counts[1]):
            for iz in range(counts[2]):
                yield ix * spacing[0], iy * spacing[1], iz * spacing[2]


def approximate_bounds(document: dict[str, Any]) -> list[list[float]] | None:
    points: list[tuple[float, float, float]] = []
    for obj in document["objects"]:
        if obj["kind"] == "imported_mesh":
            continue
        hx, hy, hz = (v / 2 for v in obj["dimensions"])
        for offset in object_offsets(obj):
            for x in (-hx, hx):
                for y in (-hy, hy):
                    for z in (-hz, hz):
                        points.append(world_point((x, y, z), obj, document, offset))
    if not points:
        return None
    return [[min(p[axis] for p in points), max(p[axis] for p in points)] for axis in range(3)]


def validate_document(document: dict[str, Any], result: Result, asset_root: Path | None) -> None:
    if not valid_asset_id(document.get("id")):
        result.error("asset id must contain four groups of eight hexadecimal digits")
    if not isinstance(document.get("name"), str) or not document["name"].strip():
        result.error("asset name must be non-empty")
    elif has_control(document["name"]) or has_replacement(document["name"]):
        result.error("asset name contains an invalid character; on Windows use model-workbench.ps1 or python3 instead of passing Japanese text through the BAT wrapper")
    if document.get("asset_type") not in ASSET_TYPES:
        result.error("asset_type is invalid")
    size = document.get("size")
    if not is_number(size) or not 0 < float(size) <= 10000:
        result.error("size must be greater than 0 and at most 10000")
    ground_offset = document.get("ground_offset")
    if not is_number(ground_offset) or abs(float(ground_offset)) > 100000:
        result.error("ground_offset must be finite and within +/-100000")
    if not is_number(document.get("orientation")):
        result.error("orientation must be a finite number")
    mesh_path = document.get("mesh_path", "")
    if mesh_path:
        if not isinstance(mesh_path, str) or not safe_relative(mesh_path):
            result.error("mesh_path must be a safe relative path")
        elif Path(mesh_path).suffix.lower() not in {".obj", ".gltf", ".glb", ".fbx"}:
            result.error("mesh_path extension must be OBJ, glTF, GLB, or FBX")
        elif Path(mesh_path).suffix.lower() != ".obj":
            result.warn("native Asset Builder preview currently expands OBJ geometry only")
    for key in ("provenance", "preview_camera", "thumbnail"):
        value = document.get(key)
        if not isinstance(value, str):
            result.error(f"{key} must be a string")
        elif has_control(value) or has_replacement(value):
            result.error(f"{key} contains an invalid character")
    if len(document["materials"]) > MAX_MATERIALS:
        result.error(f"material count exceeds {MAX_MATERIALS}")
    if len(document["objects"]) > MAX_OBJECTS:
        result.error(f"object count exceeds {MAX_OBJECTS}")

    material_names: set[str] = set()
    duplicate_materials: set[str] = set()
    for index, material in enumerate(document["materials"]):
        validate_material(material, index, result)
        name = material.get("name")
        if name in material_names:
            duplicate_materials.add(str(name))
        if isinstance(name, str):
            material_names.add(name)
    if duplicate_materials:
        result.error(f"duplicate material names: {', '.join(sorted(duplicate_materials))}")

    total_instances = total_vertices = total_triangles = 0
    object_ids: set[int] = set()
    object_names: set[str] = set()
    for index, obj in enumerate(document["objects"]):
        instances, vertices, triangles = validate_object(obj, index, material_names, result)
        total_instances += instances
        total_vertices += vertices
        total_triangles += triangles
        if obj.get("id") in object_ids:
            result.error(f"duplicate object id: {obj.get('id')}")
        if isinstance(obj.get("id"), int):
            object_ids.add(obj["id"])
        if obj.get("name") in object_names:
            result.error(f"duplicate object name: {obj.get('name')}")
        if isinstance(obj.get("name"), str):
            object_names.add(obj["name"])
        if obj.get("kind") == "imported_mesh" and not mesh_path:
            result.error(f"object[{index}] imported mesh requires document mesh_path")
    if total_instances > MAX_INSTANCES:
        result.error(f"instance count exceeds {MAX_INSTANCES}")
    if not document["objects"]:
        result.error("asset has no objects")

    building = document["building"]
    if not isinstance(building.get("enabled"), bool):
        result.error("building.enabled must be boolean")
    if building.get("enabled"):
        if document.get("asset_type") != "building":
            result.error("growable metadata requires asset_type building")
        if building.get("use") not in BUILDING_USES:
            result.error("building.use is invalid")
        if building.get("density") not in DENSITIES:
            result.error("building.density is invalid")
        if not isinstance(building.get("level"), int) or isinstance(building.get("level"), bool) or not 1 <= building["level"] <= 5:
            result.error("building.level must be an integer from 1 to 5")
        footprint = vec(building.get("footprint"), 2, "building.footprint", result.errors)
        if footprint is not None and any(v <= 0 or v > 256 for v in footprint):
            result.error("building.footprint components must be greater than 0 and at most 256")
        frontage = building.get("road_frontage")
        if not is_number(frontage) or float(frontage) <= 0 or (footprint and float(frontage) > footprint[0]):
            result.error("building.road_frontage must be positive and fit the footprint width")
        scale_range = vec(building.get("scale_range"), 2, "building.scale_range", result.errors)
        if scale_range is not None and (not 0.5 <= scale_range[0] <= scale_range[1] <= 2.0):
            result.error("building.scale_range must be ordered within 0.5..2.0")
        if not isinstance(building.get("theme"), str) or not building["theme"].strip():
            result.error("building.theme must be non-empty")

    textures = load_texture_manifest(asset_root)
    bundled_textures = load_bundled_texture_names()
    texture_refs = sorted({m["texture"] for m in document["materials"] if isinstance(m.get("texture"), str) and m["texture"]})
    if texture_refs and asset_root is None:
        result.warn("texture names use the bundled catalog; source image files were not checked because --asset-root was not provided")
    for texture in texture_refs:
        if asset_root is None:
            if texture not in bundled_textures:
                result.error(f"texture {texture!r} is absent from the bundled texture catalog")
        else:
            path = textures.get(texture)
            if path is None:
                result.error(f"texture {texture!r} is absent from textures.manifest")
            elif not path.is_file():
                result.error(f"texture file is missing: {path}")

    if not str(document.get("provenance", "")).strip():
        result.warn("provenance is empty; record the author or generation source before publication")
    if len(document["objects"]) > PORTABLE_OBJECT_TARGET:
        result.warn(f"object count {len(document['objects'])} exceeds the workbench target {PORTABLE_OBJECT_TARGET}")
    if total_instances > PORTABLE_INSTANCE_TARGET:
        result.warn(f"instance count {total_instances} exceeds the workbench target {PORTABLE_INSTANCE_TARGET}")
    if len(document["materials"]) > PORTABLE_MATERIAL_TARGET:
        result.warn(f"material count {len(document['materials'])} exceeds the workbench target {PORTABLE_MATERIAL_TARGET}")
    if total_triangles > PORTABLE_TRIANGLE_TARGET:
        result.warn(f"triangle estimate {total_triangles} exceeds the workbench target {PORTABLE_TRIANGLE_TARGET}")
    if any(o["kind"] == "imported_mesh" for o in document["objects"]):
        result.warn("portable preview does not expand imported OBJ geometry; native validation is required")

    bounds = approximate_bounds(document) if not result.errors else None
    if bounds and bounds[1][0] < -0.01:
        result.warn(f"geometry extends {abs(bounds[1][0]):.2f} m below ground")
    if building.get("enabled") and bounds:
        footprint = building.get("footprint")
        if isinstance(footprint, list) and len(footprint) == 2:
            width = bounds[0][1] - bounds[0][0]
            depth = bounds[2][1] - bounds[2][0]
            if width > footprint[0] + 0.01 or depth > footprint[1] + 0.01:
                result.warn(f"geometry bounds {width:.1f} x {depth:.1f} m exceed footprint {footprint[0]} x {footprint[1]} m")
        cue_words = ("entrance", "front", "canopy", "porch", "shop", "load", "玄関", "入口", "正面")
        if not any(any(word in o["name"].lower() for word in cue_words) for o in document["objects"]):
            result.warn("no object name identifies a +Z road-facing entrance or frontage cue")

    result.metrics = {
        "asset_id": document.get("id"),
        "name": document.get("name"),
        "asset_type": document.get("asset_type"),
        "materials": len(document["materials"]),
        "objects": len(document["objects"]),
        "instances": total_instances,
        "estimated_vertices": total_vertices,
        "estimated_triangles": total_triangles,
        "bounds_xyz": bounds,
        "textures": texture_refs,
    }


def validate_file(path: Path, asset_root: Path | None = None) -> Result:
    result = Result(str(path))
    if not path.is_file():
        result.error(
            f"source file does not exist: {path}. Create it with the 'new' command "
            "or preview a file from templates/."
        )
        return result
    try:
        root = load_json(path)
        nodes, depth = json_complexity(root)
        document = apply_commands(root, result)
        if document is not None:
            validate_document(document, result, asset_root)
            result.document = document
        result.metrics = {"json_nodes": nodes, "json_depth": depth, **result.metrics}
    except (OSError, UnicodeError, json.JSONDecodeError, ValueError) as exc:
        result.error(str(exc))
    return result


def material_for_face(obj: dict[str, Any], face: str, fallback: str) -> str:
    value = obj["materials"]
    if isinstance(value, str):
        return value
    material = value.get("all", fallback)
    if face in ("front", "back", "left", "right"):
        material = value.get("sides", material)
    return value.get(face, material)


def primitive_faces(obj: dict[str, Any]) -> Iterable[tuple[str, list[tuple[float, float, float]]]]:
    dx, dy, dz = obj["dimensions"]
    hx, hy, hz = dx / 2, dy / 2, dz / 2
    if obj["kind"] == "box":
        yield "front", [(-hx, -hy, hz), (hx, -hy, hz), (hx, hy, hz), (-hx, hy, hz)]
        yield "back", [(hx, -hy, -hz), (-hx, -hy, -hz), (-hx, hy, -hz), (hx, hy, -hz)]
        yield "left", [(-hx, -hy, -hz), (-hx, -hy, hz), (-hx, hy, hz), (-hx, hy, -hz)]
        yield "right", [(hx, -hy, hz), (hx, -hy, -hz), (hx, hy, -hz), (hx, hy, hz)]
        yield "top", [(-hx, hy, hz), (hx, hy, hz), (hx, hy, -hz), (-hx, hy, -hz)]
        yield "bottom", [(-hx, -hy, -hz), (hx, -hy, -hz), (hx, -hy, hz), (-hx, -hy, hz)]
    elif obj["kind"] == "plane":
        yield "front", [(-hx, 0, -hz), (-hx, 0, hz), (hx, 0, hz), (hx, 0, -hz)]
    elif obj["kind"] == "cylinder":
        segments = obj["segments"]
        for i in range(segments):
            a0 = 2 * math.pi * i / segments
            a1 = 2 * math.pi * (i + 1) / segments
            p0 = (hx * math.cos(a0), -hy, hz * math.sin(a0))
            p1 = (hx * math.cos(a1), -hy, hz * math.sin(a1))
            p2 = (hx * math.cos(a1), hy, hz * math.sin(a1))
            p3 = (hx * math.cos(a0), hy, hz * math.sin(a0))
            yield "front", [p0, p1, p2, p3]
            yield "top", [(0, hy, 0), p3, p2]
            yield "bottom", [(0, -hy, 0), p1, p0]


def write_preview(result: Result, output: Path, asset_root: Path | None) -> Path:
    if not result.ok or result.document is None:
        raise ValueError("preview requires a valid command file")
    document = result.document
    output.parent.mkdir(parents=True, exist_ok=True)
    mtl_path = output.with_suffix(".mtl")
    fallback = document["materials"][0]["name"]
    lines = [f"# Metroplex Model Workbench preview", f"mtllib {mtl_path.name}"]
    vertex_index = 1
    for obj in document["objects"]:
        if obj["kind"] == "imported_mesh":
            continue
        lines.append(f"o {obj['name'].replace(' ', '_')}")
        for offset in object_offsets(obj):
            for face, points in primitive_faces(obj):
                transformed = [world_point(point, obj, document, offset) for point in points]
                for x, y, z in transformed:
                    lines.append(f"v {x:.6f} {y:.6f} {z:.6f}")
                lines.append(f"usemtl {material_for_face(obj, face, fallback).replace(' ', '_')}")
                indices = " ".join(str(vertex_index + i) for i in range(len(points)))
                lines.append(f"f {indices}")
                vertex_index += len(points)
    output.write_text("\n".join(lines) + "\n", encoding="utf-8")

    textures = load_texture_manifest(asset_root)
    mtl: list[str] = ["# Metroplex Model Workbench materials"]
    for material in document["materials"]:
        r, g, b, alpha = material["color"]
        mtl.extend([
            f"newmtl {material['name'].replace(' ', '_')}",
            f"Kd {r:.6f} {g:.6f} {b:.6f}",
            f"d {alpha:.6f}",
            f"Ns {(1.0 - material['roughness']) * 1000:.3f}",
            f"Ke {r * material['emission']:.6f} {g * material['emission']:.6f} {b * material['emission']:.6f}",
        ])
        texture = textures.get(material["texture"])
        if texture and texture.is_file():
            relative = os.path.relpath(texture, mtl_path.parent).replace("\\", "/")
            mtl.append(f"map_Kd {relative}")
        mtl.append("")
    mtl_path.write_text("\n".join(mtl), encoding="utf-8")
    viewer_template = Path(__file__).resolve().parent / "viewer" / "index.html"
    preview_page = output.with_suffix(".html")
    encoded = base64.b64encode(output.read_bytes()).decode("ascii")
    html = viewer_template.read_text(encoding="utf-8").replace(
        "const EMBEDDED_OBJ_BASE64=null;",
        f"const EMBEDDED_OBJ_BASE64={json.dumps(encoded)};",
        1,
    )
    preview_page.write_text(html, encoding="utf-8")
    return preview_page


def repo_root() -> Path:
    return Path(__file__).resolve().parents[2]


def resolve_asset_root(value: str | None) -> Path | None:
    if value:
        return Path(value).expanduser().resolve()
    candidate = repo_root() / "assets_source"
    return candidate if candidate.is_dir() else None


def resolve_cli(root: Path) -> Path | None:
    env = os.environ.get("METROPLEX_ASSET_CLI")
    candidates = [Path(env)] if env else []
    candidates.extend([
        root / "build" / "web-ui-release" / "bin" / "metroplex_asset_cli.exe",
        root / "build" / "web-ui-release" / "bin" / "metroplex_asset_cli",
        Path(__file__).resolve().parent / "build" / "bin" / "metroplex_asset_cli.exe",
        Path(__file__).resolve().parent / "build" / "bin" / "metroplex_asset_cli",
    ])
    return next((path.resolve() for path in candidates if path.is_file()), None)


def dump_json(value: Any, output: Path | None = None) -> None:
    text = json.dumps(value, ensure_ascii=False, indent=2) + "\n"
    if output:
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_text(text, encoding="utf-8")
    print(text, end="")


def cmd_doctor(args: argparse.Namespace) -> int:
    root = Path(args.metroplex_root).resolve() if args.metroplex_root else repo_root()
    asset_root = resolve_asset_root(args.asset_root)
    cli = resolve_cli(root)
    live_textures = load_texture_manifest(asset_root)
    bundled_textures = load_bundled_texture_names()
    data = {
        "ok": Path(__file__).is_file(),
        "python": sys.version.split()[0],
        "platform": sys.platform,
        "workbench": str(Path(__file__).resolve().parent),
        "metroplex_root": str(root),
        "asset_root": str(asset_root) if asset_root else None,
        "asset_root_available": bool(asset_root and asset_root.is_dir()),
        "texture_manifest_available": bool(asset_root and (asset_root / "textures" / "buildings" / "textures.manifest").is_file()),
        "live_texture_files": len({str(path) for path in live_textures.values() if path.is_file()}),
        "bundled_texture_names": len(bundled_textures),
        "native_cli": str(cli) if cli else None,
        "native_cli_available": cli is not None,
        "native_note": "Windows native validation is available." if cli else "Portable validation and OBJ preview are available; native publication requires a Windows web-ui-release CLI.",
    }
    dump_json(data)
    return 0


def slugify(value: str) -> str:
    normalized = unicodedata.normalize("NFKD", value).encode("ascii", "ignore").decode("ascii").lower()
    return re.sub(r"[^a-z0-9]+", "-", normalized).strip("-")


def source_slug(source: Path) -> str:
    name = source.name
    return name[:-len(".commands.json")] if name.endswith(".commands.json") else source.stem


def cmd_new(args: argparse.Namespace) -> int:
    workbench = Path(__file__).resolve().parent
    template = workbench / "templates" / f"{args.template}.commands.json"
    if not template.is_file():
        print(json.dumps({"ok": False, "error": f"template not found: {template}"}, ensure_ascii=False), file=sys.stderr)
        return 1
    if has_replacement(args.name) or (args.provenance and has_replacement(args.provenance)):
        print(json.dumps({
            "ok": False,
            "error": "text was damaged by Windows command-line encoding; use .\\model-workbench.ps1 or python3 workbench.py for Japanese arguments",
        }, ensure_ascii=False), file=sys.stderr)
        return 1
    root = load_json(template)
    first = root["commands"][0]
    first["name"] = args.name
    first["id"] = new_asset_id()
    if args.provenance:
        first["provenance"] = args.provenance
    slug = args.slug or slugify(args.name) or f"asset-{first['id'].split('-')[0]}"
    output = Path(args.output) if args.output else workbench / "commands" / f"{slug}.commands.json"
    output = output.resolve()
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(root, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    dump_json({"ok": True, "output": str(output), "asset_id": first["id"], "template": args.template})
    return 0


def cmd_validate(args: argparse.Namespace) -> int:
    result = validate_file(Path(args.file).resolve(), resolve_asset_root(args.asset_root))
    dump_json(result.public(), Path(args.report).resolve() if args.report else None)
    return 0 if result.ok else 1


def cmd_preview(args: argparse.Namespace) -> int:
    source = Path(args.file).resolve()
    asset_root = resolve_asset_root(args.asset_root)
    result = validate_file(source, asset_root)
    output = Path(args.output).resolve() if args.output else Path(__file__).resolve().parent / "previews" / f"{source_slug(source)}.obj"
    preview_page = None
    if result.ok:
        preview_page = write_preview(result, output, asset_root)
        if args.open:
            webbrowser.open(preview_page.as_uri())
    public = result.public()
    public["preview"] = str(output) if result.ok else None
    public["material_library"] = str(output.with_suffix(".mtl")) if result.ok else None
    public["viewer"] = str(preview_page) if preview_page else None
    dump_json(public)
    return 0 if result.ok else 1


def run_native(command: list[str]) -> dict[str, Any]:
    completed = subprocess.run(command, text=True, capture_output=True, encoding="utf-8", errors="replace", check=False)
    return {
        "command": command,
        "returncode": completed.returncode,
        "stdout": completed.stdout.strip(),
        "stderr": completed.stderr.strip(),
    }


def cmd_pipeline(args: argparse.Namespace) -> int:
    source = Path(args.file).resolve()
    workbench = Path(__file__).resolve().parent
    asset_root = resolve_asset_root(args.asset_root)
    result = validate_file(source, asset_root)
    slug = source_slug(source)
    preview = workbench / "previews" / f"{slug}.obj"
    report_path = Path(args.report).resolve() if args.report else workbench / "reports" / f"{slug}.json"
    report = result.public()
    report["preview"] = None
    report["native"] = []
    if result.ok:
        preview_page = write_preview(result, preview, asset_root)
        report["preview"] = str(preview)
        report["viewer"] = str(preview_page)

    if args.native and result.ok:
        cli = resolve_cli(Path(args.metroplex_root).resolve() if args.metroplex_root else repo_root())
        if cli is None:
            result.error("native CLI was not found; build the web-ui-release preset on Windows or set METROPLEX_ASSET_CLI")
        elif asset_root is None:
            result.error("native pipeline requires --asset-root or a Metroplex checkout containing assets_source")
        else:
            project = Path(args.project).resolve() if args.project else workbench / "build" / "projects" / f"{slug}.massetproj"
            publish_root = Path(args.publish_root).resolve() if args.publish_root else workbench / "build" / "published"
            project.parent.mkdir(parents=True, exist_ok=True)
            publish_root.mkdir(parents=True, exist_ok=True)
            commands = [
                [str(cli), "apply", str(source), str(project), "--asset-root", str(asset_root)],
                [str(cli), "validate", str(project), "--asset-root", str(asset_root)],
                [str(cli), "build", str(project), str(publish_root), "--asset-root", str(asset_root)],
            ]
            for command in commands:
                native_result = run_native(command)
                report["native"].append(native_result)
                if native_result["returncode"] != 0:
                    result.error(f"native command failed: {' '.join(command[1:3])}")
                    break
            report["project"] = str(project)
            report["publish_root"] = str(publish_root)
    report.update(result.public())
    dump_json(report, report_path)
    return 0 if result.ok else 1


def cmd_catalog(args: argparse.Namespace) -> int:
    directory = Path(args.directory).resolve() if args.directory else Path(__file__).resolve().parent / "commands"
    asset_root = resolve_asset_root(args.asset_root)
    if not directory.is_dir():
        output = {"ok": False, "directory": str(directory), "count": 0, "error": "directory does not exist", "assets": []}
    else:
        entries = [validate_file(path, asset_root).public() for path in sorted(directory.rglob("*.commands.json"))]
        output = {"ok": all(entry["ok"] for entry in entries), "directory": str(directory), "count": len(entries), "assets": entries}
    dump_json(output, Path(args.output).resolve() if args.output else None)
    return 0 if output["ok"] else 1


def cmd_selftest(_: argparse.Namespace) -> int:
    tests = Path(__file__).resolve().parent / "tests"
    completed = subprocess.run([sys.executable, "-m", "unittest", "discover", "-s", str(tests), "-v"], check=False)
    return completed.returncode


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)

    doctor = sub.add_parser("doctor", help="show portable and native tool availability")
    doctor.add_argument("--metroplex-root")
    doctor.add_argument("--asset-root")
    doctor.set_defaults(func=cmd_doctor)

    new = sub.add_parser("new", help="create a command source from a template")
    new.add_argument("--template", required=True, choices=("japanese-lowrise-office", "japanese-detached-house"))
    new.add_argument("--name", required=True)
    new.add_argument("--slug")
    new.add_argument("--provenance")
    new.add_argument("--output")
    new.set_defaults(func=cmd_new)

    validate = sub.add_parser("validate", help="run portable structural and style validation")
    validate.add_argument("file")
    validate.add_argument("--asset-root")
    validate.add_argument("--report")
    validate.set_defaults(func=cmd_validate)

    preview = sub.add_parser("preview", help="write a portable OBJ/MTL preview")
    preview.add_argument("file")
    preview.add_argument("--asset-root")
    preview.add_argument("--output")
    preview.add_argument("--open", action="store_true", help="open the self-contained preview page in the default browser")
    preview.set_defaults(func=cmd_preview)

    pipeline = sub.add_parser("pipeline", help="validate, preview, and optionally publish with the native CLI")
    pipeline.add_argument("file")
    pipeline.add_argument("--asset-root")
    pipeline.add_argument("--report")
    pipeline.add_argument("--native", action="store_true")
    pipeline.add_argument("--metroplex-root")
    pipeline.add_argument("--project")
    pipeline.add_argument("--publish-root")
    pipeline.set_defaults(func=cmd_pipeline)

    catalog = sub.add_parser("catalog", help="validate every command source in a directory")
    catalog.add_argument("directory", nargs="?")
    catalog.add_argument("--asset-root")
    catalog.add_argument("--output")
    catalog.set_defaults(func=cmd_catalog)

    selftest = sub.add_parser("selftest", help="run the workbench unit tests")
    selftest.set_defaults(func=cmd_selftest)
    return parser


def main(argv: list[str] | None = None) -> int:
    try:
        args = build_parser().parse_args(argv)
        return int(args.func(args))
    except (OSError, ValueError, json.JSONDecodeError) as exc:
        print(json.dumps({"ok": False, "error": str(exc)}, ensure_ascii=False), file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
