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


def read_native_app(root) -> str:
    """main.cpp is split into textual parts; read it as one source."""
    text = (root / "engine/app/main.cpp").read_text(encoding="utf-8")
    pattern = re.compile(r'^#include "(engine/app/main_parts/\w+\.inc)"$', re.M)
    while pattern.search(text):
        text = pattern.sub(lambda part: (root / part.group(1)).read_text(encoding="utf-8"), text)
    return text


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
    title_background_path = web_root / "title-background.png"
    icon_runtime_path = web_root / "web_icons.js"
    legacy_app_path = web_root / "legacy" / "app.js"
    player_hud_path = web_root / "legacy" / "player-hud.js"
    adviser_portraits_path = web_root / "legacy" / "adviser-portraits.js"
    adviser_characters = ("ren-mori", "aoi-tachibana", "daichi-kuroda", "reina-saeki",
                          "takumi-arai", "naoto-hayakawa", "yui-fujimoto", "masato-kiryu")
    adviser_animation_paths = [web_root / "portraits" / character / (state + ext)
                              for character in adviser_characters
                              for state in ("calm", "concern", "urgent", "pleased")
                              for ext in (".png", ".webp")]
    adviser_atlas_path = web_root / "portraits" / "department-advisers.png"
    legacy_asset_builder_path = web_root / "legacy" / "asset-builder.js"
    legacy_css_path = web_root / "styles" / "legacy.css"
    menu_system_css_path = web_root / "styles" / "menu-system.css"
    asset_builder_css_path = web_root / "styles" / "asset-builder.css"
    modular_app_path = web_root / "app" / "metroplex-ui.js"
    modular_css_path = web_root / "app" / "metroplex-ui.css"
    react_license_path = web_root / "REACT-LICENSE.txt"
    native_atlas_path = build_dir / "bin" / "assets" / "ui" / "icons" / "metroplex_ui_icons.masset"

    check = Verification()
    required = (manifest, metadata_path, png_path, html_path, localization_path, title_background_path,
                icon_runtime_path, legacy_app_path, legacy_asset_builder_path,
                legacy_css_path, menu_system_css_path, asset_builder_css_path, modular_app_path,
                modular_css_path, react_license_path, native_atlas_path,
                player_hud_path, adviser_portraits_path, *adviser_animation_paths, adviser_atlas_path)
    for path in required:
        check.require(path.is_file(), f"required file is missing: {path}")
    for path in adviser_animation_paths:
        if not path.is_file():
            continue
        data = path.read_bytes()
        if path.suffix == ".webp":
            valid = len(data) > 12 and data[:4] == b"RIFF" and data[8:12] == b"WEBP" and int.from_bytes(data[4:8], "little") == len(data) - 8
        else:
            valid = data.startswith(b"\x89PNG\r\n\x1a\n") and len(data) > 32
        check.require(valid, f"adviser portrait is empty or invalid: {path}")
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
        legacy_app = legacy_app_path.read_text(encoding="utf-8")
        legacy_asset_builder = legacy_asset_builder_path.read_text(encoding="utf-8")
        legacy_css = legacy_css_path.read_text(encoding="utf-8")
        menu_system_css = menu_system_css_path.read_text(encoding="utf-8")
        asset_builder_css = asset_builder_css_path.read_text(encoding="utf-8")
        modular_app = modular_app_path.read_text(encoding="utf-8")
        modular_css = modular_css_path.read_text(encoding="utf-8")
        react_license = react_license_path.read_text(encoding="utf-8")
        ui_source = "\n".join((html, legacy_app, legacy_asset_builder,
                               legacy_css, menu_system_css, asset_builder_css, modular_app,
                               modular_css))
        native_app = read_native_app(root)
        native_ui_mapping = (root / "engine/app/web_ui_mapping.cpp").read_text(encoding="utf-8")
        save_library_snapshot = (root / "engine/app/save_library_snapshot.cpp").read_text(encoding="utf-8")
        finance_model = (root / "engine/finance/municipal_finance.cpp").read_text(encoding="utf-8")
        corridor_definition = (root / "engine/corridor/corridor_definition.h").read_text(encoding="utf-8")
        native_renderer = (root / "engine/graphics/dx12/dx12_renderer.cpp").read_text(encoding="utf-8")
        width, height, color_type = read_png_header(png_path)
    except (OSError, UnicodeError, ValueError) as error:
        print(f"ERROR: {error}", file=sys.stderr)
        return 1

    # A missing staged script fails silently in WebView2 (the Glass icon
    # artwork once shipped as a 404), so every local reference must resolve.
    local_references = re.findall(r'<(?:script|link)\b[^>]*\b(?:src|href)="([^"#?:]+)"', html)
    missing_staged = sorted(reference for reference in local_references
                            if not (web_root / reference).is_file())
    check.require(not missing_staged,
                  f"host document references files that were not staged: {missing_staged}")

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
    check.require(all(token in ui_source for token in (
                      'id="systemSettingsLayer"', 'id="systemLanguage"',
                      'id="settingsFullscreen"', 'data-system-control="SettingsFullscreen"',
                      'id="visualInspectorBtn"', 'id="visualPresetHigh"',
                      'id="uiScale"', 'id="weatherPanel"',
                      'id="settingsCinematicLens"', 'data-system-control="SettingsCinematicLens"',
                      '<script src="localization.js"></script>')),
                  "Web settings are missing language, graphics, UI scale, weather or display controls")
    check.require(all(token in ui_source for token in (
                      'data-ui-theme="civic95"',
                      'Complete Civic Desktop 95 surface migration',
                      '.modal-window,\n.article-window,\n.data-window,\n.menu-window,',
                      '.chart-box,\n.road-builder-section,\n.vbar-track',
                      '.chart-tip,\n.budget-tip,\n.tip,\n.status .slabel')),
                  "player-facing Web surfaces have regressed from the unified Civic Desktop 95 theme")
    check.require(html.index('src="localization.js"') < html.index('src="runtime.js"'),
                  "localization must load before the native WebView runtime")
    check.require(all(token in html for token in (
                      'href="styles/legacy.css"', 'href="app/metroplex-ui.css"',
                      'id="metroplexFeatureRoot"', 'src="legacy/app.js"',
                      'type="module" src="app/metroplex-ui.js"')),
                  "host document is missing modular or transitional UI assets")
    check.require(all(token not in html for token in (
                      'data-asset-action="generateStation"',
                      'data-asset-action="loadStation"',
                      'data-asset-action="clearStation"')),
                  "Station Builder actions are exposed in the Demo 1 host UI")
    check.require('../title-background.png' in legacy_css and 'url("title-background.png")' not in legacy_css,
                  "extracted legacy CSS no longer resolves the staged background")
    check.require(re.search(r'<script(?![^>]*\bsrc=)[^>]*>', html) is None and
                  '<style' not in html,
                  "host document has regained inline script or style ownership")
    check.require(all(token in modular_app for token in (
                      'rail.track.double', 'rail.track.quad', 'rail.station.local', 'rail.station.central',
                      'rail.service.local', 'road.local', 'zone.residential.2',
                      'ZoneClear', 'terrain.Raise', 'build.police', 'demolish.any',
                      'protocolVersion')) and 'data-add-type="Rapid"' in legacy_app and
                  all(token in modular_css for token in (
                      '.mp-feature-tray', '.mp-construction-tray',
                      '.mp-planned-list', '.modular-construction-open .tutorial-card')),
                  "modular construction features or typed bridge are missing from the bundle")
    hud_start = html.find('<div class="bottom" aria-label="都市操作と状態">')
    hud_end = html.find('<div class="article-layer"', hud_start)
    bottom_hud = html[hud_start:hud_end] if hud_start >= 0 and hud_end > hud_start else ""
    hud_category_tokens = tuple(
        f'data-construction-group="{group}"'
        for group in ('roads', 'zoning', 'supply', 'emergency', 'landValue', 'terrain', 'area', 'demolish')
    )
    hud_category_positions = [bottom_hud.find(token) for token in hud_category_tokens]
    check.require(bool(bottom_hud) and
                  all(token in bottom_hud for token in (
                      'class="bottom-primary"', 'id="hudControlStaging" hidden',
                      'class="tools construction-tools"',
                      'class="tools management-tools"',
                      'id="cameraBtn"', 'id="photoModeBtn" aria-label="ProCamera"')) and
                  # Time, city figures, demand and news live in the React HUD,
                  # which opens the legacy feed, graphs and budget panels.
                  'id="metroplexHudRoot"' in html and 'class="bottom-secondary"' not in html and
                  'id="feedBtn"' in html and
                  "window.MetroplexPanels = { toggleCityFeed, openStatsChart, openServiceBudget };" in legacy_app and
                  all(token in modular_app for token in ("showList", "openStatsChart", "openServiceBudget")) and
                  all(token in html for token in (
                      'data-ui-density="compact"', 'data-ui-density="standard"',
                      'data-ui-density="accessible"')) and
                  all(position >= 0 for position in hud_category_positions) and
                  hud_category_positions == sorted(hud_category_positions) and
                  'data-ui-icon="Bulldozer"' in bottom_hud and
                  'class="tool legacy-demolish-tool"' not in bottom_hud and
                  all(token in legacy_app for token in (
                      'metroplex.ui.density', 'applyUiDensity')) and
                  all(token in modular_app for token in ('city-name-change', 'isComposing')) and
                  all(token in legacy_css for token in (
                      '.bottom {', 'grid-template-rows:50px minmax(38px,1fr);',
                      'align-items:stretch;',
                      '.bottom .construction-tools', '.bottom .management-tools',
                      '@media (max-width:1280px)',
                      'grid-template-columns:var(--bottom-side-width) minmax(0,1fr) var(--bottom-side-width);',
                      'padding-inline:6px;',
                      'justify-self:center;',
                      'overflow-x:auto;\n  overflow-y:hidden;',
                      'scrollbar-width:none;',
                      '.bottom .construction-tools::-webkit-scrollbar { width:0; height:0; }',
                      'max-width:100%; justify-content:flex-start;',
                      '@media (max-width:900px)',
                      'body[data-ui-density] .bottom .construction-tools .icon-btn')) and
                  re.search(
                      r'\.bottom \.icon-btn\.selected,.*?\{[^}]*transform:none;',
                      legacy_css, flags=re.DOTALL) is not None and
                  '.mp-placement-hint' in modular_css and
                  'mp-placement-hint' in modular_app and
                  'id="constructionReadout"' not in html,
                  "HUD workspace, grouped construction categories, density modes, or cursor placement feedback are missing")
    workspace_css_path = web_root / "styles/hud-workspace.css"
    workspace_css = workspace_css_path.read_text(encoding="utf-8") if workspace_css_path.is_file() else ""
    check.require(all(token in html for token in (
                      'id="cityStatusMode"', 'id="heatBtn"', 'class="info-view-launch"',
                      'styles/hud-workspace.css', 'id="cityGuideBtn"', 'id="terrainVisualizationBtn"')) and
                  'class="corner-right"' not in html and
                  '[data-status-mode="critical"]' in workspace_css and
                  all(token in modular_css for token in ('.mp-hud-camera', '.mp-control-slot')),
                  "compact HUD launchers, camera controls, or staged workspace styles are missing")
    check.require('MIT License' in react_license and 'Meta Platforms' in react_license,
                  "bundled React runtime is missing its distribution notice")
    check.require('window.MetroplexUI?.openFeature(key)' in legacy_app and
                  'window.MetroplexUI?.closeFeature()' in legacy_app,
                  "legacy construction navigation is not routed through the feature registry")
    check.require('CloseContext' in modular_app and 'action: "back"' in modular_app and
                  'if (name == "CloseContext") return CloseContext;' in native_ui_mapping and
                  'if (name == "ZoneClear") return ZoneClear;' in native_ui_mapping and
                  'if (action == "back")' in native_app and
                  'if (control == CloseContext)' in native_app,
                  "construction cancel, zone erase, or rail stop undo is not connected to an authoritative native control")
    check.require(all(token in native_app for token in (
                      r'\"protocolVersion\":1', r'\"modularTransportUi\":true')),
                  "native snapshots do not advertise the versioned modular UI contract")
    runtime = (web_root / "runtime.js").read_text(encoding="utf-8")
    advisor_news = (root / "engine/ui/advisor_news.cpp").read_text(encoding="utf-8")
    check.require(all(token in runtime for token in (
                      'const unreadCityFeedIds = new Set()',
                      "tier === 'crucial'", 'linger: 8000',
                      'window.markCityFeedRead', 'unreadCityFeedIds.clear()')) and
                  'linger: tier === \'crucial\' ? false' not in runtime and
                  'window.markCityFeedRead?.()' in legacy_app,
                  "City Feed does not use dismissible critical alerts and an unread-only badge")
    satirical_feed_phrases = (
        'admire the city', 'optimistic about arithmetic',
        'fully funded to explain', "city's largest shared activity",
        'ゆっくり街を鑑賞', '行政は算数', '都市最大の共通行事',
    )
    check.require(not any(phrase.lower() in (runtime + advisor_news).lower()
                          for phrase in satirical_feed_phrases),
                  "player-facing City Feed still contains misleading satirical incident copy")
    check.require(all(token in ui_source for token in (
                      'window.syncPauseMenu', 'window.handlePauseMenuEscape',
                      "postMetroplexMessage({ type:'control', name:'PauseResume' })")) and
                  all(token in runtime for token in (
                      'Boolean(state.pauseMenuOpen)', "pauseAction === 'resume'")) and
                  all(token in native_app for token in (
                      'bool web_pause_menu_open = false;',
                      'pauseMenuOpen', 'if (web_ui_enabled)')),
                  "pause menu is not fully owned and synchronized by the WebView UI")
    check.require("setting: 'PauseSettings'" in runtime and "exit: 'PauseExit'" not in runtime,
                  "Web pause settings are not routed to the authoritative Web settings screen")
    check.require(all(token in ui_source for token in (
                      'id="newWorldLayer"', 'id="systemSettingsLayer"',
                      'id="newWorldTerrainPreview"',
                      'id="demoEndingLayer"', 'window.applySystemScreens',
                      'id="newWorldMapGrid"', 'id="newWorldSettingsStep"',
                      'id="newWorldName"', 'id="newWorldCreate"',
                      "type:'newWorldCreate'", "type:'newWorldPreset'",
                      'data-system-control="SettingsBack"',
                      'data-system-control="DemoContinueToFull"')) and
                  'window.applySystemScreens?.(state)' in runtime and
                  re.search(r'app::append_save_library_snapshot\(snapshot,\s*\{\s*\.screen\s*=\s*player_ui\.screen', native_app) is not None and
                  all(token in save_library_snapshot for token in (
                      r'\"uiScreen\":', 'screen_name(state.screen)',
                      'case NewGameSetup: return "NewGameSetup";',
                      'case Settings: return "Settings";',
                      'case DemoEnding: return "DemoEnding";')) and
                  all(token in native_app for token in (
                      r'\"newWorld\"', r'\"settings\"', r'\"demoEnding\"',
                      'MountainBasin', 'LakesideBasin',
                      'renderer.set_player_ui_mesh({})')) and
                  'build_player_ui_mesh' not in native_app and
                  'set_visible(false)' not in native_app,
                  "New World, settings, or demo-ending still depend on the legacy native UI")
    check.require("event.key === 'F11' || event.key === 'F2'" in runtime and
                  "if (!event.repeat) forwardedKeys.press(event.keyCode)" in runtime and
                  "send({ type:'key', phase, key })" in runtime and
                  all(token in native_app for token in (
                      'player_ui.toggle_hud_visibility()',
                      'web_ui.set_hud_hidden(player_ui.hud_hidden)',
                      'commercial_price_shortcut_pressed',
                      "world_input_allowed && window.key_down(shipping_settings.key_bindings.move_forward)",
                      'if (!world_input_allowed) cancel_native_world_input();',
                      'graphics::orbit_camera(camera, keyboard_rotation, keyboard_angle)')) and
                  'hit_test_player_ui' not in native_app,
                  "F2 HUD visibility or full-range interactive camera routing is missing")
    check.require('web_ui.set_visible(' not in native_app and
                  all(token in runtime for token in (
                      "state?.type === 'hudVisibility'",
                      "classList.toggle('hud-hidden', hidden)",
                      'hud-hidden #frame > *',
                      'hud-hidden body > :not(#frame)')),
                  "F2 must hide document HUD elements without hiding the WebView controller")
    check.require(all(token in legacy_app for token in (
                      "controls:['RoadLocal']", "terrainMode:'Raise'",
                      "utilityKind:'Power'", "zoneDensity:1",
                      "c.dataset.controls = (item.controls || []).join(',')")) and
                  all(token in runtime for token in (
                      'contextChip.dataset.terrainMode',
                      'contextChip.dataset.utilityKind',
                      'contextChip.dataset.controls',
                      'contextChip.dataset.zoneDensity')) and
                  'constructionItemCommand' not in ui_source,
                  "localized labels are still being used as gameplay command identifiers")
    check.require('id="tutorialCard"' in ui_source and 'updateTutorial' in runtime,
                  "Web UI is missing the native tutorial presentation bridge")
    check.require('https://metroplex.local/' in (root / "engine/platform/windows/webview2_host.cpp").read_text(encoding="utf-8"),
                  "WebView host is not using the same-origin virtual host")
    check.require('latestDevelopmentRejectionDelta = delta.some(value => value > 0) ? delta : current' not in ui_source,
                  "zoning status revives cumulative historical rejection reasons")
    check.require('まず住宅ゾーンが必要' in ui_source and 'powerService' in ui_source and 'developmentAttempts' in ui_source,
                  "zoning status is missing actionable empty-city or live utility diagnostics")
    check.require(all(token in native_app for token in (
                      "capacityRatio", "available_generation", "available_supply", "sewage_treatment_capacity")) and
                  all(token in runtime for token in (
                      "hasCapacity ? capacityRatio : quality", "Actually supplied", "No demand")),
                  "city status must show uncapped capacity ratios, actual service quality, and undefined zero-demand ratios")
    check.require('data-info-view' in modular_app and all(f'"{name}"' in modular_app for name in (
                      'DataDevelopment', 'DataLandValue', 'DataTransportation', 'DataRail',
                      'DataFreight', 'DataPower', 'DataWater', 'DataSewage',
                      'DataCivic', 'DataEconomy', 'DataAirPollution', 'DataNoise', 'DataWaterPollution')) and
                  all(f'if (name == "{name}")' in native_ui_mapping for name in (
                      'DataDevelopment', 'DataLandValue', 'DataTransportation', 'DataRail',
                      'DataFreight', 'DataPower', 'DataWater', 'DataSewage',
                      'DataCivic', 'DataEconomy', 'DataAirPollution', 'DataNoise', 'DataWaterPollution')) and
                  "document.createElement('button')" in runtime and 'statusViews' in runtime,
                  "info views or city-status shortcuts are not connected to authoritative controls")
    check.require(all(token in modular_app for token in (
                      'mp-info-legend', 'mp-info-ramp', 'activeDataView', 'infoOverlayOpacity')) and
                  'id="heatmapPanel"' not in html and
                  all(token in runtime for token in (
                      'state.activeDataView', "button.setAttribute('aria-pressed'")) and
                  all(token in native_app for token in (
                      'rail_ridership_overlay_mesh(', 'ui::DataMetric::RailRidership',
                      'player_ui.active_option == ui::UiControlId::DataRail',
                      'publish_information_colors(land_value_building_colors(',
                      'renderer.set_information_regions(',
                      'publish_road_utility_preview(network)', 'chunk_data_overlay_colors(',
                      'set_information_view_strength(information_view_active ?')),
                  "info views are missing their live legend, selected state, or rail overlay")
    check.require('id="dataHoverTooltip"' in html and 'state.dataHover' in runtime and
                  r'\"dataHover\":{\"visible\":' in native_app,
                  "information views are missing the cursor-local value readout")
    check.require(all(token in legacy_css for token in (
                      '--scroll-thumb:', '*::-webkit-scrollbar-thumb',
                      'scrollbar-color:var(--scroll-thumb) var(--scroll-track)',
                      'overflow-y:auto;',
                      '.system-window-body {', 'scrollbar-gutter:stable;')) and
                  all(token in menu_system_css for token in (
                      '#frame #loadLayer .menu-window {', 'overflow: hidden;',
                      '.load-slot-list {', 'overflow-y: auto;',
                      '.load-catalog-tools {')) and
                  '*::-webkit-scrollbar { width:0' not in legacy_css and
                  '.win-left::-webkit-scrollbar { width:0' not in legacy_css,
                  "bounded GUI surfaces can clip content or expose an unthemed HTML scrollbar")
    check.require('data-tool="select"' in html and "select: 'InspectTool'" in runtime and
                  'player_ui.tool = ui::PlayerTool::Inspect' in native_app,
                  "city interaction does not expose a stable select/inspect mode")
    check.require("value.className = 'svalue'" in runtime and
                  '.status .svalue' in legacy_css and
                  'const numberText = idle && !metricDetail ?' in runtime and
                  'if (value.textContent !== numberText) value.textContent = numberText' in runtime,
                  "top status values are still hidden until pointer hover")
    check.require(all(token in runtime for token in (
                      "#mapBtn, #overview", 'Boolean(state.overviewActive)')) and
                  all(token in native_app for token in (
                      r'\"overviewActive\":', 'camera_maximum_world_height()',
                      'overview_return_world_height = camera.world_height')) and
                  re.search(r'#overview\s*\{[^}]*\burl\(', legacy_css, re.DOTALL) is None,
                  "city overview has regressed to a presentation-only image")
    check.require(all(token in html for token in (
                      'id="cameraBtn"', 'id="hudControlStaging"', '中心へ')) and
                  all(token in runtime for token in (
                      "#cameraBtn", "name: 'CityCenter'")) and
                  'if (name == "CityCenter") return CityCenter;' in native_ui_mapping and
                  all(token in native_app for token in (
                      'if (control == CityCenter)', 'terrain_heightfield.suggested_start()',
                      'camera.target_height = static_cast<double>(terrain_heightfield.sample_render_height(')),
                  "return-to-city-center control is not wired to the terrain start location")
    check.require('road_construction_reference_length_metres = 20.0' in corridor_definition and
                  'road_construction_cost(' in corridor_definition and
                  'preview.distance, reference_cost' in native_app and
                  'construction_catalog <<' in native_app and
                  'corridor::road_construction_reference_length_metres' in native_app and
                  'constructionCatalog' in modular_app and 'road.local' in modular_app and
                  '$220 / segment' not in ui_source and
                  '$220 / \u533a\u9593' not in ui_source,
                  "road construction pricing is not consistently length-based")
    check.require(all(token in legacy_app for token in (
                      "uiString('\u5b9f\u52b9', 'Effective')",
                      "uiString('\u4f4f\u5b85\u7a0e', 'Residential Tax')",
                      "uiString('\u5229\u606f', 'Interest')")),
                  "live finance labels can still mix Japanese into the English UI")
    check.require('"speed"' in modular_app and '10倍速' in modular_app and
                  '20倍速' in modular_app and '2倍速' in modular_app,
                  "simulation speed controls do not expose the expected staged values")
    check.require('finance_config_for_difficulty(' in native_app and
                  'config.accounting_period_ticks = metroplex::game::realtime_ticks_per_city_month' in native_app and
                  'auto visual_finance_config = finance_config_for_difficulty(' in native_app and
                  'game_start.starting_cash_override = regional_city_fixture ? initial_city_cash : playable_city_fixture' in native_app and
                  'auto finance_config = finance_config_for_difficulty(' in native_app,
                  "playable-city finance cadence or construction cash is not aligned to the displayed calendar")
    check.require("type:'cityName'" in runtime and
                  'if (*type == "cityName")' in native_app and
                  'set_city_name(std::string name' in
                      (root / "engine/game/game_session.cpp").read_text(encoding="utf-8"),
                  "city rename is still presentation-only")
    check.require('data-tool="districts"' not in html and
                  "['rail'].forEach(key =>" in legacy_app and
                  'data-route-mode="tram"' not in ui_source,
                  "unavailable districts or tram routes still look actionable")
    check.require(all(token in ui_source for token in (
                      'data-chart="zoning"', 'id="zoningSubs"', 'id="jobSubs"',
                      'zoningResidentialTotal', 'zoningOfficeProperties',
                      'jobsCommercialAvailable', 'jobsOfficeFilled')),
                  "statistics UI is missing zoning or R/C/I/O employment series controls")
    check.require(all(token in ui_source for token in (
                      'data-chart="labour"', 'data-chart="unemployment"',
                      'id="housingSubs"', 'id="vacancySubs"', 'id="demandSubs"',
                      'id="rejectionSubs"', 'id="financeFlowSubs"',
                      'unemployedCount', 'jobVacancies', 'vacancyResidential',
                      'demandOffice', 'rejectionPressure', 'revenue', 'expenses')),
                  "statistics UI is missing labor, housing, demand, or finance history controls")
    check.require(all(token in ui_source for token in (
                      'id="statsPeriod"', '<option value="36">直近3年</option>',
                      '<option value="120">直近10年</option>', '<option value="0">全履歴</option>',
                      'min = min < 0 ? min - pad', 'const fillBase = min <= 0 && max >= 0 ? yAt(0) : y1')),
                  "statistics UI is missing selectable history periods or signed-axis rendering")
    check.require(all(token in ui_source for token in (
                      'id="chartCompare"', 'id="statsScaleLabel"',
                      'let chartComparisonMonth = null', 'function formatDelta(',
                      'id="chartCompareMarker"', 'comparisonIndex',
                      "statsChart.addEventListener('click'")),
                  "statistics UI is missing pinned before/after comparison or scale readout")
    check.require(all(token in ui_source for token in (
                      'function formatComparisonDetail(',
                      'function formatTooltipComparison(',
                      'function formatPolicyAnnotation(',
                      "'住宅税率','Residential tax rate'",
                      "'オフィス税率','Office tax rate'",
                      'changed from ${before} to ${after}',
                      '基準値 ${formatVal(baseline',
                      'Baseline ${formatVal(baseline')) and
                  '政策: ${annotation.label}' not in ui_source and
                  "return '±0'" not in ui_source,
                  "statistics copy has regressed to mixed-language fragments or ambiguous deltas")
    check.require(all(token in ui_source for token in (
                      'data-series="childPopulation"', 'data-series="workingAgePopulation"',
                      'data-series="seniorPopulation"', 'data-chart="gdp"',
                      'data-chart="landValue"', 'id="landValueSubs"',
                      'id="chartEmpty"', 'id="chartSummary"',
                      'function drawChart(key)', 'all.length === 0',
                      'nonnegativeHistory')) and
                  'GDP（未接続）' not in ui_source and '地価（未接続）' not in ui_source,
                  "statistics UI still has disconnected age, output, land-value, or fake empty-history graphs")
    check.require(all(token in ui_source for token in (
                      'id="statsTransform"', 'statsTransform.onchange',
                      'function transformChartValues(', 'chartFiniteRuns(s.values)',
                      'id="chartTransformNote"', 'originalUnit', 'rawValues')),
                  "statistics growth transforms or missing-value/original-value rendering are missing")
    check.require('.slice(-12)' not in ui_source,
                  "statistics UI still discards retained history before period selection")
    check.require(all(token in native_app for token in (
                      'for (std::size_t sample = 0U; sample < series.size(); ++sample)',
                      'for (std::size_t sample = 0U; sample < history_count; ++sample)')),
                  "native WebView snapshot still truncates retained history before period selection")
    check.require(re.search(r'append_asset_mesh\([^;]*authored_building_mesh', native_app) is None and
                  'renderer.set_authored_building_mesh(authored_building_mesh)' in native_app and
                  'void Dx12Renderer::set_authored_building_mesh' in native_renderer and
                  'growable_building_revisions(' in native_app and
                  'auto revision = building_revisions.scene;' in native_app and
                  'graphics::GrowableMeshLayer::CompactBase' in native_app and
                  re.search(r'renderer\.stage_building_detail\(ready(?:,\s*prewarm_initial_details)?\)', native_app) is not None and
                  'focus_revision' not in native_app,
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
    check.require(all(token in native_app for token in (
                      '"childPopulation"', '"workingAgePopulation"', '"seniorPopulation"',
                      '"economicOutput"', '"landValueResidential"',
                      '"landValueCommercial"', '"landValueIndustrial"',
                      '"landValueOffice"', '"landValueGeneral"')),
                  "native history snapshot is missing age, output, or land-value series")
    check.require(all(token in ui_source for token in (
                      'data-chart="policyTax"', 'data-chart="policyFunding"',
                      'data-funding-index="0"', 'type:\'financeFunding\'',
                      'id="chartAnnotations"', 'policyAnnotations',
                      'effectiveTaxRates', 'effectiveCivicFunding')) and
                  '維持費の個別設定はまだシミュレーションへ接続されていません' not in ui_source,
                  "city-management alpha is missing connected service budgets, effective policy values, or graph annotations")
    check.require(all(token in native_app for token in (
                      '"financeFunding"', 'SetFundingCommand',
                      '"taxRateResidentialTarget"', '"taxRateResidentialEffective"',
                      '"fundingEducationTarget"', '"fundingEducationEffective"',
                      'policyTransitionActive')),
                  "native city-management bridge is missing delayed policy history or service-budget commands")
    check.require(all(token in ui_source for token in (
                      'id="bondBody"', "type:'financeDebt'", "action:'issue'",
                      "action:'redeem'", "action:'refinance'")) and
                  all(token in native_app for token in (
                      '"financeDebt"', 'IssueMunicipalBondCommand',
                      'RedeemMunicipalBondCommand', 'RefinanceMunicipalBondCommand',
                      r'\"bonds\":[')) and
                  all(token in finance_model for token in (
                      'MunicipalFinanceSystem::issue_bond',
                      'MunicipalFinanceSystem::redeem_bond',
                      'MunicipalFinanceSystem::refinance_bond')) and
                  '[hidden] { display:none !important; }' in legacy_css and
                  all(fake not in html for fake in (
                      '蘇我 2026', '投資家需要', '年金 42% · 銀行 31% · 個人 27%')),
                  "municipal bonds are not fully connected or mock debt controls became visible")
    check.require(all(token in ui_source for token in (
                      'data-chart="policyOutcomes"', 'id="policyOutcomeSubs"',
                      'outcomePublicSafety', 'outcomeHealth', 'outcomeHumanCapital',
                      'outcomeFireService', 'outcomePoliceService')) and
                  all(token in native_app for token in (
                      '"outcomePublicSafety"', '"outcomeHealth"', '"outcomeHumanCapital"',
                      '"outcomeFireService"', '"outcomePoliceService"')) and
                  all(token in runtime for token in (
                      'civic.public_safety.outcome', 'civic.health.outcome',
                      'civic.education.outcome', 'quantitativeCause')),
                  "city-management beta is missing policy outcomes history or numeric advisor diagnosis")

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
