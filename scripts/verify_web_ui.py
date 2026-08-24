#!/usr/bin/env python3
"""Verify staged Metroplex WebView content without third-party packages."""

from __future__ import annotations

import argparse
import html as html_module
import re
import struct
import sys
from pathlib import Path


MANIFEST_ROW = re.compile(
    r'^\s*METROPLEX_UI_ICON\(([A-Za-z][A-Za-z0-9]*),\s*"[^"]+",\s*"[^"]+"\)\s*$'
)
METADATA_ICON = re.compile(r'"([A-Za-z][A-Za-z0-9]*)":\{tooltip:')
HTML_ICON = re.compile(r'data-ui-icon="([A-Za-z][A-Za-z0-9]*)"')
JAPANESE_TEXT = re.compile(r'[ぁ-んァ-ヶ一-龠]')
LOCALIZATION_KEY = re.compile(r"'([^'\\]*(?:\\.[^'\\]*)*)'\s*:")


class Verification:
    def __init__(self) -> None:
        self.errors: list[str] = []

    def require(self, condition: bool, message: str) -> None:
        if not condition:
            self.errors.append(message)


def read_png_header(path: Path) -> tuple[int, int, int]:
    with path.open("rb") as stream:
        header = stream.read(33)
    if len(header) < 33 or header[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("invalid PNG signature or truncated IHDR")
    if header[12:16] != b"IHDR":
        raise ValueError("PNG does not begin with IHDR")
    width, height = struct.unpack(">II", header[16:24])
    color_type = header[25]
    return width, height, color_type


def manifest_symbols(path: Path) -> set[str]:
    result: set[str] = set()
    for line_number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        stripped = line.strip()
        if not stripped or stripped.startswith(("//", "#")):
            continue
        match = MANIFEST_ROW.fullmatch(line)
        if match is None:
            raise ValueError(f"malformed manifest row at line {line_number}")
        symbol = match.group(1)
        if symbol in result:
            raise ValueError(f"duplicate manifest symbol: {symbol}")
        result.add(symbol)
    return result


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Verify staged WebView files and their semantic icon contract"
    )
    parser.add_argument("--build-dir", type=Path, default=Path("build/web-ui"))
    args = parser.parse_args()

    root = Path(__file__).resolve().parents[1]
    build_dir = args.build_dir if args.build_dir.is_absolute() else root / args.build_dir
    web_root = build_dir / "bin" / "web_ui"
    manifest = root / "assets_source" / "ui" / "icons" / "icon_manifest.inc"
    metadata_path = web_root / "icons" / "metroplex_ui_icons.js"
    png_path = web_root / "icons" / "metroplex_ui_icons.png"
    html_path = web_root / "final.html"
    localization_path = web_root / "localization.js"
    icon_runtime_path = web_root / "web_icons.js"
    native_atlas_path = build_dir / "bin" / "assets" / "ui" / "icons" / "metroplex_ui_icons.masset"

    check = Verification()
    required = (manifest, metadata_path, png_path, html_path, localization_path,
                icon_runtime_path, native_atlas_path)
    for path in required:
        check.require(path.is_file(), f"required file is missing: {path}")
    if check.errors:
        for error in check.errors:
            print(f"ERROR: {error}", file=sys.stderr)
        return 1

    try:
        expected_icons = manifest_symbols(manifest)
        metadata = metadata_path.read_text(encoding="utf-8")
        html = html_path.read_text(encoding="utf-8")
        localization = localization_path.read_text(encoding="utf-8")
        icon_runtime = icon_runtime_path.read_text(encoding="utf-8")
        native_app = (root / "engine/app/main.cpp").read_text(encoding="utf-8")
        native_renderer = (root / "engine/graphics/dx12/dx12_renderer.cpp").read_text(encoding="utf-8")
        width, height, color_type = read_png_header(png_path)
    except (OSError, UnicodeError, ValueError) as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 1

    actual_icons = set(METADATA_ICON.findall(metadata))
    referenced_icons = set(HTML_ICON.findall(html))
    missing_metadata = sorted(expected_icons - actual_icons)
    unexpected_metadata = sorted(actual_icons - expected_icons)
    missing_references = sorted(referenced_icons - actual_icons)

    check.require(actual_icons == expected_icons,
                  f"metadata/manifest mismatch; missing={missing_metadata}, unexpected={unexpected_metadata}")
    check.require(not missing_references,
                  f"HTML references unknown semantic icons: {missing_references}")
    check.require((width, height) == (512, 1024),
                  f"unexpected atlas dimensions: {width}x{height}")
    check.require(color_type in (4, 6),
                  f"PNG has no alpha channel (color type {color_type})")
    check.require('sizes:[16,20,24,32,48]' in metadata,
                  "metadata does not expose all required raster sizes")
    check.require('data-ui-icon' in icon_runtime and 'icons.Missing' in icon_runtime,
                  "Web icon runtime is missing semantic lookup or fallback support")
    check.require(all(token in localization for token in (
                      "metroplex.ui.locale", "'ja-JP'", "'en-US'",
                      "window.MetroplexI18n", "MutationObserver")),
                  "Web UI localization runtime is missing locale persistence or live translation")
    presentation_html = re.sub(
        r'<(script|style)\b.*?</\1>', '', html, flags=re.IGNORECASE | re.DOTALL
    )
    static_phrases = {
        html_module.unescape(' '.join(value.split()))
        for value in re.findall(r'>([^<>]+)<', presentation_html)
        if JAPANESE_TEXT.search(value)
    }
    static_phrases.update(
        html_module.unescape(value)
        for value in re.findall(
            r'(?:title|aria-label|placeholder)="([^"]*[ぁ-んァ-ヶ一-龠][^"]*)"',
            presentation_html,
        )
    )
    localization_keys = set(LOCALIZATION_KEY.findall(localization))
    missing_static_translations = sorted(static_phrases - localization_keys)
    check.require(not missing_static_translations,
                  "English UI is missing static translations: " +
                  repr(missing_static_translations[:10]))
    check.require(all(token in html for token in (
                      'id="languageSettings"', 'id="uiLanguage"',
                      '<script src="localization.js"></script>')),
                  "Web UI is missing the Japanese/English language selector")
    check.require(html.index('src="localization.js"') < html.index('src="runtime.js"'),
                  "localization must load before the native WebView runtime")
    runtime = (web_root / "runtime.js").read_text(encoding="utf-8")
    check.require(all(token in html for token in (
                      'window.syncPauseMenu', 'window.handlePauseMenuEscape',
                      "window.chrome?.webview?.postMessage({ type:'control', name:'PauseResume' })")) and
                  all(token in runtime for token in (
                      'Boolean(state.pauseMenuOpen)', "pauseAction === 'resume'")) and
                  all(token in native_app for token in (
                      'bool web_pause_menu_open = false;',
                      'pauseMenuOpen', 'if (web_ui_enabled)')),
                  "pause menu is not fully owned and synchronized by the WebView UI")
    check.require("setting: 'PauseSettings'" not in runtime and "exit: 'PauseExit'" not in runtime,
                  "Web pause subviews still open duplicate native settings or exit menus")
    check.require('sourceText(contextChip.textContent' in runtime and
                  'sourceText(genreChip.textContent)' in runtime and
                  'uiSource(document.querySelector' in html,
                  "localized labels are still being used as gameplay command identifiers")
    check.require('id="tutorialCard"' in html and 'updateTutorial' in runtime,
                  "Web UI is missing the native tutorial presentation bridge")
    check.require('https://metroplex.local/' in (root / "engine/platform/windows/webview2_host.cpp").read_text(encoding="utf-8"),
                  "WebView host is not using the same-origin virtual host")
    check.require('latestDevelopmentRejectionDelta = delta.some(value => value > 0) ? delta : current' not in html,
                  "zoning status revives cumulative historical rejection reasons")
    check.require('まず住宅ゾーンが必要' in html and 'powerService' in html and 'developmentAttempts' in html,
                  "zoning status is missing actionable empty-city or live utility diagnostics")
    check.require(all(token in native_app for token in (
                      "power_network.generators().empty()", "water_network.sources().empty()",
                      "sewage_network.treatments().empty()")),
                  "city status treats zero demand as unmeasured even when utility service is installed")
    check.require(all(token in html for token in (
                      'data-chart="zoning"', 'id="zoningSubs"', 'id="jobSubs"',
                      'zoningResidentialTotal', 'zoningOfficeProperties',
                      'jobsCommercialAvailable', 'jobsOfficeFilled')),
                  "statistics UI is missing zoning or R/C/I/O employment series controls")
    check.require(all(token in html for token in (
                      'data-chart="labour"', 'data-chart="unemployment"',
                      'id="housingSubs"', 'id="vacancySubs"', 'id="demandSubs"',
                      'id="rejectionSubs"', 'id="financeFlowSubs"',
                      'unemployedCount', 'jobVacancies', 'vacancyResidential',
                      'demandOffice', 'rejectionPressure', 'revenue', 'expenses')),
                  "statistics UI is missing labor, housing, demand, or finance history controls")
    check.require(all(token in html for token in (
                      'id="statsPeriod"', '<option value="36">直近3年</option>',
                      '<option value="120">直近10年</option>', '<option value="0">全履歴</option>',
                      'min = min < 0 ? min - pad', 'const fillBase = min <= 0 && max >= 0 ? yAt(0) : y1')),
                  "statistics UI is missing selectable history periods or signed-axis rendering")
    check.require('.slice(-12)' not in html,
                  "statistics UI still discards retained history before period selection")
    check.require(all(token in native_app for token in (
                      'for (std::size_t sample = 0U; sample < series.size(); ++sample)',
                      'for (std::size_t sample = 0U; sample < history_count; ++sample)')),
                  "native WebView snapshot still truncates retained history before period selection")
    check.require(re.search(r'append_asset_mesh\([^;]*authored_building_mesh', native_app) is None and
                  'renderer.set_authored_building_mesh(authored_building_mesh)' in native_app and
                  'void Dx12Renderer::set_authored_building_mesh' in native_renderer and
                  'growable_building_mesh_revision(' in native_app,
                  "authored city buildings have regressed into transient preview uploads")
    check.require(all(token in native_app for token in (
                      '"zoningResidentialTotal"', '"zoningOfficeProperties"',
                      '"jobsCommercialAvailable"', '"jobsOfficeFilled"')),
                  "native history snapshot is missing zoning or R/C/I/O employment series")
    check.require(all(token in native_app for token in (
                      '"unemploymentRate"', '"laborForce"', '"unemployedCount"',
                      '"jobsAvailableTotal"', '"jobVacancies"',
                      '"housingCapacity"', '"vacancyResidential"', '"vacancyOffice"',
                      '"demandResidential"', '"demandOffice"', '"rejectionPressure"',
                      '"rejectionFreight"', '"revenue"', '"expenses"')),
                  "native history snapshot is missing labor, housing, demand, or finance series")

    forbidden = sorted(
        path for path in web_root.rglob("*")
        if path.is_file() and path.suffix.lower() in {".svg", ".xml"}
    )
    check.require(not forbidden,
                  "source vector/XML files entered the runtime tree: " + ", ".join(map(str, forbidden)))

    if check.errors:
        for error in check.errors:
            print(f"ERROR: {error}", file=sys.stderr)
        return 1

    print(
        "Web UI verification passed: "
        f"{len(actual_icons)} semantic icons, {len(referenced_icons)} referenced, "
        f"atlas {width}x{height}, no SVG/XML runtime files"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
