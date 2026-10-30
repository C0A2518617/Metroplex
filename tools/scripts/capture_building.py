#!/usr/bin/env python3
"""Build and export production Metroplex building meshes for local viewers."""

from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
import datetime as dt
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys


REPOSITORY = Path(__file__).resolve().parents[2]
BUILDINGS = {
    "shirakabe": {
        "slot": 0,
        "camera": "tools/mac_building_viewer/cameras/low-rise.json",
    },
    "gojo": {
        "slot": 45,
        "camera": "references/visual/review_inputs/gojo-polish-2026-10-14/cameras.json",
    },
    "minamo": {
        "slot": 46,
        "camera": "references/visual/review_inputs/minamo-polish-2026-10-14/cameras.json",
    },
}
BUILDING_ALIASES = {"0": "shirakabe", "45": "gojo", "46": "minamo", **{name: name for name in BUILDINGS}}
LODS = ("near", "compact", "far")
VIEWS = ("front", "oblique")


class CaptureError(RuntimeError):
    pass


def executable(explicit: str | None, name: str, app_candidate: Path | None = None) -> Path | None:
    if explicit:
        candidate = Path(explicit).expanduser().resolve()
        return candidate if candidate.is_file() and os.access(candidate, os.X_OK) else None
    found = shutil.which(name)
    if found:
        return Path(found).resolve()
    if app_candidate and app_candidate.is_file():
        return app_candidate
    return None


def run(command: list[str], *, capture: bool = False, timeout: int | None = None) -> subprocess.CompletedProcess[str]:
    print("+", " ".join(command), flush=True)
    return subprocess.run(
        command,
        cwd=REPOSITORY,
        text=True,
        stdout=subprocess.PIPE if capture else None,
        stderr=subprocess.STDOUT if capture else None,
        timeout=timeout,
        check=False,
    )


def parse_csv(value: str, supported: tuple[str, ...], label: str) -> list[str]:
    values = [item.strip().lower() for item in value.split(",") if item.strip()]
    unsupported = [item for item in values if item not in supported]
    if not values or unsupported:
        allowed = ", ".join(supported)
        raise CaptureError(f"unsupported {label}: {', '.join(unsupported) or '(empty)'}; supported: {allowed}")
    return list(dict.fromkeys(values))


def parse_resolution(value: str) -> tuple[int, int]:
    match = re.fullmatch(r"([1-9][0-9]{1,4})x([1-9][0-9]{1,4})", value.lower())
    if not match:
        raise CaptureError("resolution must be WIDTHxHEIGHT, for example 1280x720")
    width, height = (int(part) for part in match.groups())
    if width > 16384 or height > 16384:
        raise CaptureError("resolution cannot exceed 16384x16384")
    return width, height


def probe(cmake: Path | None) -> dict[str, object]:
    result: dict[str, object] = {
        "platform": sys.platform,
        "machine": os.uname().machine,
        "python": sys.version.split()[0],
        "cmake": str(cmake) if cmake else None,
    }
    if cmake:
        check = run([str(cmake), "--version"], capture=True, timeout=15)
        result["cmake_version"] = (check.stdout or "").splitlines()[0] if check.returncode == 0 else None
    return result


def direct_engine_sources() -> list[Path]:
    cmake_text = (REPOSITORY / "CMakeLists.txt").read_text(encoding="utf-8")
    match = re.search(r"set\(METROPLEX_ENGINE_SOURCES(.*?)\n\)", cmake_text, re.DOTALL)
    if not match:
        raise CaptureError("cannot locate METROPLEX_ENGINE_SOURCES in CMakeLists.txt")
    sources = re.findall(r"(engine/[^\s\)]+\.cpp)", match.group(1))
    sources.extend(("engine/environment/environment.cpp", "engine/environment/environment_runtime.cpp"))
    return [REPOSITORY / source for source in sources]


def build_exporter_with_clang(build_directory: Path) -> Path:
    compiler_name = shutil.which("clang++")
    if not compiler_name:
        raise CaptureError("Apple Clang is required for the CMake-free exporter build but clang++ was not found")
    compiler = Path(compiler_name).resolve()
    generated = build_directory / "generated"
    objects = build_directory / "direct-objects"
    output = build_directory / "bin" / "metroplex_building_capture_export"
    generated.mkdir(parents=True, exist_ok=True)
    objects.mkdir(parents=True, exist_ok=True)
    output.parent.mkdir(parents=True, exist_ok=True)
    version = (REPOSITORY / "VERSION").read_text(encoding="utf-8").strip()
    (generated / "product_version.h").write_text(
        "#pragma once\n#include <string_view>\nnamespace metroplex::shipping {\n"
        f'inline constexpr std::string_view generated_build_version = "{version}";\n'
        "} // namespace metroplex::shipping\n",
        encoding="utf-8",
    )
    sources = direct_engine_sources() + [REPOSITORY / "tools/scripts/building_capture_export.cpp"]
    common = [
        str(compiler), "-std=c++20", "-O2", "-DNDEBUG", "-iquote", str(REPOSITORY),
        "-I", str(generated), "-Wno-c++11-narrowing", "-c",
    ]

    def compile_one(source: Path) -> tuple[Path, str | None]:
        digest = hashlib.sha256(str(source.relative_to(REPOSITORY)).encode()).hexdigest()[:12]
        object_path = objects / f"{source.stem}-{digest}.o"
        # Every render consumer must be rebuilt together when vertex transport
        # changes. Mixing old 48-byte objects with the new stride corrupts meshes.
        dependencies = [source, REPOSITORY / "CMakeLists.txt",
                        REPOSITORY / "engine/graphics/road_render.h",
                        REPOSITORY / "shaders/authored_texture_encoding.h"]
        if object_path.is_file() and object_path.stat().st_mtime >= max(path.stat().st_mtime for path in dependencies):
            return object_path, None
        result = subprocess.run(
            common + [str(source), "-o", str(object_path)], cwd=REPOSITORY,
            text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, check=False,
        )
        return object_path, None if result.returncode == 0 else result.stdout

    print(f"Building production exporter with Apple Clang ({len(sources)} translation units)...", flush=True)
    compiled: dict[Path, Path] = {}
    failures: list[tuple[Path, str]] = []
    with ThreadPoolExecutor(max_workers=min(8, os.cpu_count() or 4)) as pool:
        pending = {pool.submit(compile_one, source): source for source in sources}
        for index, future in enumerate(as_completed(pending), 1):
            object_path, error = future.result()
            if error:
                failures.append((pending[future], error))
            else:
                compiled[pending[future]] = object_path
            if index % 20 == 0 or index == len(sources):
                print(f"  compiled {index}/{len(sources)}", flush=True)
    if failures:
        print("  skipped platform-incompatible translation units not needed by the capture target:")
        for source, _ in failures:
            print(f"    {source.relative_to(REPOSITORY)}")
    exporter_source = REPOSITORY / "tools/scripts/building_capture_export.cpp"
    exporter_object = compiled.get(exporter_source)
    if not exporter_object:
        error = next((message for source, message in failures if source == exporter_source), "unknown error")
        raise CaptureError(f"capture exporter did not compile:\n{error}")
    archive = build_directory / "lib" / "libmetroplex_capture_engine.a"
    archive.parent.mkdir(parents=True, exist_ok=True)
    engine_objects = [object_path for source, object_path in compiled.items() if source != exporter_source]
    librarian = run(["/usr/bin/ar", "rcs", str(archive), *map(str, engine_objects)])
    if librarian.returncode != 0:
        raise CaptureError(f"static archive creation failed with exit code {librarian.returncode}")
    link = run([str(compiler), str(exporter_object), str(archive), "-Wl,-dead_strip", "-o", str(output)])
    if link.returncode != 0 or not output.is_file():
        raise CaptureError(f"Apple Clang exporter link failed with exit code {link.returncode}")
    return output


def ensure_exporter(cmake: Path | None, build_directory: Path, no_build: bool) -> Path:
    exporter = build_directory / "bin" / "metroplex_building_capture_export"
    exporter_inputs = [REPOSITORY / "tools/scripts/building_capture_export.cpp",
                       REPOSITORY / "CMakeLists.txt",
                       REPOSITORY / "engine/graphics/road_render.h",
                       REPOSITORY / "shaders/authored_texture_encoding.h"]
    current = (exporter.is_file() and os.access(exporter, os.X_OK)
               and exporter.stat().st_mtime >= max(path.stat().st_mtime for path in exporter_inputs))
    if current:
        return exporter
    if no_build:
        state = "stale" if exporter.is_file() else "missing"
        raise CaptureError(f"exporter is {state}: {exporter}; rerun without --no-build")
    if not cmake:
        return build_exporter_with_clang(build_directory)
    configure = run([
        str(cmake), "-S", str(REPOSITORY), "-B", str(build_directory),
        "-DCMAKE_BUILD_TYPE=Release", "-DBUILD_TESTING=OFF",
        "-DMETROPLEX_ENABLE_SYSTEM_FONTS=OFF",
    ])
    if configure.returncode != 0:
        raise CaptureError(f"CMake configuration failed with exit code {configure.returncode}")
    build = run([
        str(cmake), "--build", str(build_directory), "--target",
        "metroplex_building_capture_export", "--parallel",
    ])
    if build.returncode != 0 or not exporter.is_file():
        raise CaptureError(f"exporter build failed with exit code {build.returncode}")
    return exporter


def referenced_textures(mesh_paths: list[Path]) -> set[int]:
    indices: set[int] = set()
    for mesh_path in mesh_paths:
        with mesh_path.open(encoding="utf-8") as stream:
            header = stream.readline().split()
            if len(header) != 2:
                raise CaptureError(f"invalid production mesh header: {mesh_path}")
            vertex_count = int(header[0])
            for _ in range(vertex_count):
                row = stream.readline().split()
                if len(row) not in (12, 13):
                    raise CaptureError(f"invalid production mesh vertex in {mesh_path}")
                flags, material = int(row[8]), int(row[11])
                texture = (flags >> 24) & 127
                extended = bool(material & (1 << 23) and material & (1 << 7) and not material & (1 << 30))
                texture = int(row[12]) if len(row) == 13 and int(row[12]) else texture | (128 if extended else 0)
                if texture:
                    indices.add(texture)
    return indices


def validate_textures(mesh_paths: list[Path], texture_cache: Path) -> list[dict[str, object]]:
    manifest = REPOSITORY / "assets_source/textures/buildings/textures.manifest"
    if not manifest.is_file():
        raise CaptureError(f"texture manifest is missing: {manifest}")
    textures = {}
    for line in manifest.read_text(encoding="utf-8").splitlines():
        if not line.startswith("texture|"):
            continue
        fields = line.split("|")
        if len(fields) <= 3:
            raise CaptureError("invalid production texture manifest entry")
        identity = int(fields[1])
        if not 0 < identity <= 0xffffffff or identity in textures:
            raise CaptureError(f"invalid or duplicate production texture ID {identity}")
        textures[identity] = fields[3]
    verified: list[dict[str, object]] = []
    for index in sorted(referenced_textures(mesh_paths)):
        if index not in textures:
            raise CaptureError(f"production mesh references unknown texture ID {index}")
        path = REPOSITORY / "assets_source/textures/buildings" / textures[index]
        if not path.is_file():
            raise CaptureError(f"required production texture is missing: {path}")
        data = path.read_bytes()
        render_path = path
        if data.startswith(b"version https://git-lfs.github.com/spec"):
            pointer = data.decode("utf-8", errors="replace")
            match = re.search(r"oid sha256:([0-9a-f]{64})", pointer)
            if not match:
                raise CaptureError(f"invalid Git LFS pointer: {path}")
            oid = match.group(1)
            lfs_object = REPOSITORY / ".git/lfs/objects" / oid[:2] / oid[2:4] / oid
            if not lfs_object.is_file():
                raise CaptureError(
                    f"required production texture is still a Git LFS pointer and its object is not cached: {path}. "
                    "Fetch this exact LFS object first; the tool will not substitute a placeholder."
                )
            render_path = lfs_object
            data = render_path.read_bytes()
        cached_path = texture_cache / textures[index]
        cached_path.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(render_path, cached_path)
        verified.append({
            "slice": index,  # Retained metadata key for existing review consumers.
            "texture_id": index,
            "path": str(path.relative_to(REPOSITORY)),
            "sha256": hashlib.sha256(data).hexdigest(),
            "bytes": len(data),
            "render_path": str(cached_path.relative_to(texture_cache.parent)),
        })
    return verified


def parse_export_metadata(output: str) -> dict[str, object]:
    result: dict[str, object] = {}
    for line in output.splitlines():
        if "=" not in line:
            continue
        key, value = line.split("=", 1)
        result[key] = int(value) if value.isdigit() else value
    return result


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Render actual production Metroplex building meshes and textures on macOS.",
        epilog="Exports a backend-neutral, self-contained viewer contract; it is not Windows/DX12 acceptance.",
    )
    parser.add_argument("--building", help="building name or catalog slot: shirakabe/0, minamo/46, gojo/45")
    parser.add_argument("--output", type=Path, help="capture output directory")
    parser.add_argument("--views", default="front,oblique", help="comma-separated: front,oblique")
    parser.add_argument("--lod", default="near", help="comma-separated: near,compact,far")
    parser.add_argument("--resolution", default="1280x720", help="WIDTHxHEIGHT")
    parser.add_argument("--build-dir", type=Path, default=REPOSITORY / "build/mac-capture")
    parser.add_argument("--cmake", help="explicit CMake executable")
    parser.add_argument("--no-build", action="store_true", help="require an existing exporter")
    parser.add_argument("--probe", action="store_true", help="report exporter build tools")
    args = parser.parse_args()

    cmake = executable(args.cmake, "cmake", Path("/Applications/CMake.app/Contents/bin/cmake"))
    if args.probe:
        print(json.dumps(probe(cmake), indent=2))
        return 0

    if not args.building or args.building.lower() not in BUILDING_ALIASES:
        raise CaptureError("--building is required and must be one of: shirakabe, 0, minamo, 46, gojo, 45")
    building_name = BUILDING_ALIASES[args.building.lower()]
    building = BUILDINGS[building_name]
    views = parse_csv(args.views, VIEWS, "view")
    lods = parse_csv(args.lod, LODS, "LOD")
    width, height = parse_resolution(args.resolution)

    timestamp = dt.datetime.now(dt.timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    output = (args.output or REPOSITORY / "out/visual_review/mac-building-capture" / f"{building_name}-{timestamp}").resolve()
    output.mkdir(parents=True, exist_ok=True)
    exporter = ensure_exporter(cmake, args.build_dir.resolve(), args.no_build)
    exported = run([
        str(exporter), str(REPOSITORY / "assets_source"), str(output),
        str(building["slot"]), ",".join(lods),
    ], capture=True)
    if exported.stdout:
        print(exported.stdout, end="")
    if exported.returncode != 0:
        raise CaptureError(f"production mesh export failed with exit code {exported.returncode}")

    mesh_paths = [output / f"shop-{lod}.mesh" for lod in lods]
    texture_cache = output / "texture-cache"
    verified_textures = validate_textures(mesh_paths, texture_cache)
    metadata = {
        "building": building_name,
        "slot": building["slot"],
        "export": parse_export_metadata(exported.stdout or ""),
        "lods": lods,
        "views": views,
        "resolution": [width, height],
        "renderer_requested": "backend-neutral viewer asset contract",
        "production_textures": verified_textures,
        "limits": "Reference capture only; not Windows/DX12 parity or acceptance.",
    }
    (output / "capture.json").write_text(json.dumps(metadata, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    shutil.copyfile(REPOSITORY / building["camera"], output / "cameras.json")
    shutil.copyfile(
        REPOSITORY / "assets_source/textures/buildings/textures.manifest",
        texture_cache / "textures.manifest",
    )
    contract = {
        "schema": 1,
        "building": building_name,
        "slot": building["slot"],
        "revision": metadata["export"].get("revision"),
        "lods": lods,
        "mesh_pattern": "shop-{lod}.mesh",
        "texture_manifest": "texture-cache/textures.manifest",
        "texture_source_root": "texture-cache",
        "texture_cache": "texture-cache",
        "cameras": "cameras.json",
        "material_contract": "Metroplex RoadRenderVertex flags; sRGB texture array; alpha mask, glass alpha, daytime emission",
    }
    (output / "viewer-contract.json").write_text(
        json.dumps(contract, indent=2, ensure_ascii=False) + "\n", encoding="utf-8"
    )
    print(f"Prepared production viewer assets: {output}")
    print(f"Contract: {output / 'viewer-contract.json'}")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except CaptureError as error:
        print(f"error: {error}", file=sys.stderr)
        raise SystemExit(2)
