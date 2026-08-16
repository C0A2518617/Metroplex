#!/usr/bin/env python3
"""Fetch and validate only Metroplex's manifest-selected Tabler UI icons.

Network access is disabled by default. Pass --fetch explicitly to download
from the immutable upstream commit pinned below. Normal Metroplex builds do
not run this tool in network mode.
"""
from __future__ import annotations

import argparse
import concurrent.futures
import dataclasses
import hashlib
import os
import re
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.parse
import urllib.request
import xml.etree.ElementTree as ET
from pathlib import Path, PurePosixPath


UPSTREAM_REPOSITORY = "https://github.com/tabler/tabler-icons"
UPSTREAM_RELEASE = "v3.46.0"
UPSTREAM_COMMIT = "8ac7d81b72ece11072ef25ea9fd92e80c6f3c9fc"
RAW_ROOT = (
    "https://raw.githubusercontent.com/tabler/tabler-icons/"
    f"{UPSTREAM_COMMIT}"
)
LICENSE_SHA256 = "b740a1d46122672da62833e97f7e7c8a13fa85cbc7445b584b297cc00dde93db"
USER_AGENT = "Metroplex-Tabler-Icon-Updater/1.0"

WORKSPACE_ROOT = Path(__file__).resolve().parents[1]
ICON_ROOT = WORKSPACE_ROOT / "assets_source" / "ui" / "icons"
MANIFEST_PATH = ICON_ROOT / "icon_manifest.inc"
TABLER_ROOT = ICON_ROOT / "tabler"
OUTLINE_ROOT = TABLER_ROOT / "outline"
CHECKSUM_PATH = TABLER_ROOT / "SHA256SUMS"
LICENSE_PATH = WORKSPACE_ROOT / "third_party" / "tabler-icons" / "LICENSE"

MANIFEST_RE = re.compile(
    r'^METROPLEX_UI_ICON\('
    r'([A-Za-z][A-Za-z0-9]*),\s*'
    r'"([^"]+)",\s*'
    r'"([^"]+)"\)$'
)


class ValidationError(RuntimeError):
    """A local or downloaded asset does not match the icon contract."""


@dataclasses.dataclass(frozen=True)
class ManifestEntry:
    symbol: str
    source: PurePosixPath
    tooltip: str

    @property
    def local_path(self) -> Path:
        return ICON_ROOT.joinpath(*self.source.parts)

    @property
    def upstream_path(self) -> PurePosixPath:
        return PurePosixPath("icons", *self.source.relative_to("tabler").parts)


def sha256(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def parse_manifest() -> list[ManifestEntry]:
    try:
        text = MANIFEST_PATH.read_text(encoding="utf-8")
    except OSError as error:
        raise ValidationError(f"cannot read manifest {MANIFEST_PATH}: {error}") from error

    entries: list[ManifestEntry] = []
    seen_symbols: set[str] = set()
    for line_number, raw_line in enumerate(text.splitlines(), 1):
        line = raw_line.strip()
        if not line or line.startswith("//") or line.startswith("#"):
            continue
        match = MANIFEST_RE.fullmatch(line)
        if match is None:
            raise ValidationError(
                f"{MANIFEST_PATH}:{line_number}: malformed manifest row"
            )
        symbol, source_text, tooltip = match.groups()
        source = PurePosixPath(source_text)
        if symbol in seen_symbols:
            raise ValidationError(f"duplicate UiIcon symbol: {symbol}")
        if (
            source.is_absolute()
            or ".." in source.parts
            or len(source.parts) != 3
            or source.parts[:2] != ("tabler", "outline")
            or source.suffix != ".svg"
        ):
            raise ValidationError(
                f"{symbol}: expected tabler/outline/<name>.svg, got {source}"
            )
        seen_symbols.add(symbol)
        entries.append(ManifestEntry(symbol, source, tooltip))

    if not entries:
        raise ValidationError("icon manifest is empty")
    if entries[0].symbol != "Missing":
        raise ValidationError("Missing must be the first manifest entry")
    return entries


def unique_entries(entries: list[ManifestEntry]) -> list[ManifestEntry]:
    by_source: dict[PurePosixPath, ManifestEntry] = {}
    for entry in entries:
        by_source.setdefault(entry.source, entry)
    return [by_source[source] for source in sorted(by_source, key=str)]


def validate_svg(data: bytes, label: str) -> None:
    try:
        text = data.decode("utf-8")
    except UnicodeDecodeError as error:
        raise ValidationError(f"{label}: SVG is not UTF-8") from error
    lowered = text.casefold()
    for forbidden in ("<script", "javascript:", "<image", "<text", "<!entity"):
        if forbidden in lowered:
            raise ValidationError(f"{label}: forbidden SVG content {forbidden!r}")
    try:
        root = ET.fromstring(text)
    except ET.ParseError as error:
        raise ValidationError(f"{label}: invalid SVG XML: {error}") from error
    if root.tag.rsplit("}", 1)[-1] != "svg":
        raise ValidationError(f"{label}: root element is not svg")
    expected = {
        "width": "24",
        "height": "24",
        "viewBox": "0 0 24 24",
        "fill": "none",
        "stroke": "currentColor",
        "stroke-width": "2",
        "stroke-linecap": "round",
        "stroke-linejoin": "round",
    }
    for attribute, value in expected.items():
        if root.attrib.get(attribute) != value:
            raise ValidationError(
                f"{label}: expected {attribute}={value!r}, "
                f"got {root.attrib.get(attribute)!r}"
            )


def request_bytes(relative_path: PurePosixPath, attempts: int = 3) -> bytes:
    escaped_path = "/".join(urllib.parse.quote(part) for part in relative_path.parts)
    url = f"{RAW_ROOT}/{escaped_path}"
    request = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
    last_error: Exception | None = None
    for attempt in range(1, attempts + 1):
        try:
            with urllib.request.urlopen(request, timeout=30) as response:
                if response.status != 200:
                    raise ValidationError(f"HTTP {response.status} for {url}")
                return response.read()
        except (OSError, urllib.error.URLError, ValidationError) as error:
            last_error = error
            if attempt != attempts:
                time.sleep(float(attempt))
    raise ValidationError(f"failed to download {url}: {last_error}")


def write_atomic_if_changed(path: Path, data: bytes) -> bool:
    if path.exists() and path.read_bytes() == data:
        return False
    path.parent.mkdir(parents=True, exist_ok=True)
    file_descriptor, temporary_name = tempfile.mkstemp(
        prefix=f".{path.name}.", suffix=".tmp", dir=path.parent
    )
    temporary_path = Path(temporary_name)
    try:
        with os.fdopen(file_descriptor, "wb") as stream:
            stream.write(data)
            stream.flush()
            os.fsync(stream.fileno())
        temporary_path.replace(path)
    finally:
        temporary_path.unlink(missing_ok=True)
    return True


def checksum_text(entries: list[ManifestEntry]) -> bytes:
    lines = []
    for entry in unique_entries(entries):
        relative = entry.local_path.relative_to(TABLER_ROOT).as_posix()
        digest = sha256(entry.local_path.read_bytes())
        lines.append(f"{digest}  {relative}\n")
    return "".join(lines).encode("utf-8")


def fetch_assets(entries: list[ManifestEntry], jobs: int, prune: bool) -> None:
    selected = unique_entries(entries)
    print(
        f"Network fetch explicitly enabled: {UPSTREAM_RELEASE} "
        f"({UPSTREAM_COMMIT})"
    )
    downloads: dict[PurePosixPath, bytes] = {}
    with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as executor:
        futures = {
            executor.submit(request_bytes, entry.upstream_path): entry
            for entry in selected
        }
        for future in concurrent.futures.as_completed(futures):
            entry = futures[future]
            data = future.result()
            validate_svg(data, entry.upstream_path.as_posix())
            downloads[entry.source] = data

    license_data = request_bytes(PurePosixPath("LICENSE"))
    license_digest = sha256(license_data)
    if license_digest != LICENSE_SHA256:
        raise ValidationError(
            f"upstream LICENSE SHA-256 changed: expected {LICENSE_SHA256}, "
            f"got {license_digest}"
        )

    changed = 0
    for entry in selected:
        if write_atomic_if_changed(entry.local_path, downloads[entry.source]):
            changed += 1
    if write_atomic_if_changed(LICENSE_PATH, license_data):
        changed += 1

    expected_paths = {entry.local_path.resolve() for entry in selected}
    extras = sorted(
        path for path in OUTLINE_ROOT.glob("*.svg")
        if path.resolve() not in expected_paths
    )
    if extras and prune:
        for path in extras:
            path.unlink()
            print(f"Pruned unselected asset: {path.relative_to(WORKSPACE_ROOT)}")
    elif extras:
        raise ValidationError(
            "unselected SVGs are present; inspect them, then rerun with "
            f"--fetch --prune: {', '.join(path.name for path in extras)}"
        )

    write_atomic_if_changed(CHECKSUM_PATH, checksum_text(entries))
    print(f"Fetched {len(selected)} unique SVGs; changed {changed} downloaded files")


def parse_checksums() -> dict[str, str]:
    try:
        lines = CHECKSUM_PATH.read_text(encoding="utf-8").splitlines()
    except OSError as error:
        raise ValidationError(f"cannot read {CHECKSUM_PATH}: {error}") from error
    checksums: dict[str, str] = {}
    for line_number, line in enumerate(lines, 1):
        match = re.fullmatch(r"([0-9a-f]{64})  (outline/[A-Za-z0-9-]+\.svg)", line)
        if match is None:
            raise ValidationError(
                f"{CHECKSUM_PATH}:{line_number}: malformed checksum row"
            )
        digest, relative = match.groups()
        if relative in checksums:
            raise ValidationError(f"duplicate checksum path: {relative}")
        checksums[relative] = digest
    return checksums


def validate_local(entries: list[ManifestEntry]) -> str:
    selected = unique_entries(entries)
    expected_paths = {entry.local_path.resolve() for entry in selected}
    actual_paths = {path.resolve() for path in OUTLINE_ROOT.glob("*.svg")}
    missing = sorted(expected_paths - actual_paths)
    extras = sorted(actual_paths - expected_paths)
    if missing:
        raise ValidationError(
            "missing selected SVGs: "
            + ", ".join(path.name for path in missing)
        )
    if extras:
        raise ValidationError(
            "unselected SVGs found: "
            + ", ".join(path.name for path in extras)
        )

    expected_checksums = parse_checksums()
    actual_checksums: dict[str, str] = {}
    for entry in selected:
        data = entry.local_path.read_bytes()
        validate_svg(data, entry.source.as_posix())
        relative = entry.local_path.relative_to(TABLER_ROOT).as_posix()
        actual_checksums[relative] = sha256(data)
    if expected_checksums != actual_checksums:
        missing_rows = sorted(actual_checksums.keys() - expected_checksums.keys())
        extra_rows = sorted(expected_checksums.keys() - actual_checksums.keys())
        changed_rows = sorted(
            path for path in actual_checksums.keys() & expected_checksums.keys()
            if actual_checksums[path] != expected_checksums[path]
        )
        details = []
        if missing_rows:
            details.append(f"missing checksum rows: {', '.join(missing_rows)}")
        if extra_rows:
            details.append(f"extra checksum rows: {', '.join(extra_rows)}")
        if changed_rows:
            details.append(f"hash mismatches: {', '.join(changed_rows)}")
        raise ValidationError("; ".join(details))

    try:
        license_data = LICENSE_PATH.read_bytes()
    except OSError as error:
        raise ValidationError(f"cannot read {LICENSE_PATH}: {error}") from error
    license_digest = sha256(license_data)
    if license_digest != LICENSE_SHA256:
        raise ValidationError(
            f"LICENSE SHA-256 mismatch: expected {LICENSE_SHA256}, "
            f"got {license_digest}"
        )

    aggregate = hashlib.sha256()
    for path, digest in sorted(actual_checksums.items()):
        aggregate.update(path.encode("utf-8"))
        aggregate.update(b"\0")
        aggregate.update(digest.encode("ascii"))
        aggregate.update(b"\n")
    aggregate_digest = aggregate.hexdigest()
    print(
        f"Validated {len(entries)} UiIcon IDs, {len(selected)} unique SVGs, "
        f"LICENSE {license_digest}"
    )
    print(f"Selected SVG aggregate SHA-256: {aggregate_digest}")
    return aggregate_digest


def run_compiler(executable: Path, arguments: list[str]) -> None:
    command = [str(executable), *arguments]
    print("Running optional compiler:", subprocess.list2cmdline(command))
    subprocess.run(command, cwd=WORKSPACE_ROOT, check=True)


def main() -> int:
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8")
        sys.stderr.reconfigure(encoding="utf-8")
    parser = argparse.ArgumentParser(
        description=(
            "Offline-validate Metroplex UI icon sources by default. "
            "Network access occurs only with --fetch."
        )
    )
    parser.add_argument(
        "--fetch",
        action="store_true",
        help="explicitly enable network access and fetch the pinned sources",
    )
    parser.add_argument(
        "--prune",
        action="store_true",
        help="with --fetch, remove unselected SVGs from the Tabler outline directory",
    )
    parser.add_argument(
        "--jobs",
        type=int,
        default=8,
        help="parallel downloads used only with --fetch (default: 8)",
    )
    parser.add_argument(
        "--compiler",
        type=Path,
        help="optional asset compiler executable to run after successful validation",
    )
    parser.add_argument(
        "--compiler-arg",
        action="append",
        default=[],
        help="argument for --compiler; repeat for multiple arguments",
    )
    args = parser.parse_args()
    if args.prune and not args.fetch:
        parser.error("--prune requires --fetch")
    if args.jobs < 1 or args.jobs > 32:
        parser.error("--jobs must be between 1 and 32")
    if args.compiler_arg and args.compiler is None:
        parser.error("--compiler-arg requires --compiler")

    try:
        entries = parse_manifest()
        if args.fetch:
            fetch_assets(entries, args.jobs, args.prune)
        validate_local(entries)
        if args.compiler is not None:
            run_compiler(args.compiler, args.compiler_arg)
    except (ValidationError, OSError, subprocess.CalledProcessError) as error:
        print(f"error: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
