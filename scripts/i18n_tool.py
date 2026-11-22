#!/usr/bin/env python3
"""Metroplex multi-language localization pipeline (extract / compile / check)."""

from __future__ import annotations

import argparse
import json
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
WORKPLACE = ROOT / "workplace"
LOCALES_DIR = WORKPLACE / "locales"
CATALOG_JSON = LOCALES_DIR / "_catalog.json"
BUNDLE_JS = WORKPLACE / "locales_bundle.js"
LOCALIZATION_JS = WORKPLACE / "localization.js"
FINAL_HTML = WORKPLACE / "final.html"
LOCALE_CATALOG_H = ROOT / "engine" / "ui" / "locale_catalog.h"

# 29 Steam languages (excluding Arabic per project localization scope).
SUPPORTED_LOCALES: list[tuple[str, str, str]] = [
    ("ja", "ja-JP", "日本語"),
    ("en", "en-US", "English"),
    ("zh-CN", "zh-CN", "简体中文"),
    ("zh-TW", "zh-TW", "繁體中文"),
    ("ko", "ko-KR", "한국어"),
    ("de", "de-DE", "Deutsch"),
    ("fr", "fr-FR", "Français"),
    ("es", "es-ES", "Español (España)"),
    ("es-419", "es-419", "Español (Latinoamérica)"),
    ("pt-BR", "pt-BR", "Português (Brasil)"),
    ("pt", "pt-PT", "Português"),
    ("ru", "ru-RU", "Русский"),
    ("pl", "pl-PL", "Polski"),
    ("it", "it-IT", "Italiano"),
    ("nl", "nl-NL", "Nederlands"),
    ("tr", "tr-TR", "Türkçe"),
    ("uk", "uk-UA", "Українська"),
    ("cs", "cs-CZ", "Čeština"),
    ("hu", "hu-HU", "Magyar"),
    ("ro", "ro-RO", "Română"),
    ("bg", "bg-BG", "Български"),
    ("el", "el-GR", "Ελληνικά"),
    ("sv", "sv-SE", "Svenska"),
    ("da", "da-DK", "Dansk"),
    ("fi", "fi-FI", "Suomi"),
    ("no", "nb-NO", "Norsk"),
    ("th", "th-TH", "ไทย"),
    ("vi", "vi-VN", "Tiếng Việt"),
    ("id", "id-ID", "Bahasa Indonesia"),
]

PACK_LOCALES = [bcp47 for code, bcp47, _ in SUPPORTED_LOCALES if code not in ("ja", "en")]
ENDONYMS = {bcp47: name for _, bcp47, name in SUPPORTED_LOCALES}

UNIT_DESCRIPTORS = {
    "buildings": "$1 buildings",
    "people": "$1 people",
    "stations": "$1 stations",
    "roads": "$1 roads",
    "points": "$1 points",
    "cells": "$1 cells",
    "parcels": "$1 parcels",
    "perMonth": "/month",
    "perHour": "/hr",
    "cars": "$1 cars",
    "stops": "$1 stops",
    "services": "$1 lines",
    "yen": "$1 yen",
    "years": "$1y",
    "yearsLater": "$1y",
    "items": "$1",
    "minutes": "$1 min",
}


def _scan_js_string_literal(text: str, pos: int) -> tuple[str, int]:
    """Parse a JS single-, double-, or backtick-quoted string at `pos`."""
    quote = text[pos]
    pos += 1
    chars: list[str] = []
    while pos < len(text):
        ch = text[pos]
        if ch == "\\":
            pos += 1
            if pos >= len(text):
                break
            esc = text[pos]
            pos += 1
            if esc == "n":
                chars.append("\n")
            elif esc == "r":
                chars.append("\r")
            elif esc == "t":
                chars.append("\t")
            elif esc == "u" and pos + 4 <= len(text) and re.fullmatch(r"[0-9a-fA-F]{4}", text[pos : pos + 4]):
                chars.append(chr(int(text[pos : pos + 4], 16)))
                pos += 4
            elif esc == "x" and pos + 2 <= len(text) and re.fullmatch(r"[0-9a-fA-F]{2}", text[pos : pos + 2]):
                chars.append(chr(int(text[pos : pos + 2], 16)))
                pos += 2
            else:
                chars.append(esc)
            continue
        if ch == quote:
            return "".join(chars), pos + 1
        chars.append(ch)
        pos += 1
    raise ValueError("Unterminated string literal")


def _extract_js_object_entries(block: str) -> dict[str, str]:
    """Parse `'key': 'value'` or `'key': \"value\"` pairs from a JS object body."""
    entries: dict[str, str] = {}
    i = 0
    n = len(block)
    while i < n:
        ch = block[i]
        if ch == "/" and i + 1 < n and block[i + 1] == "/":
            nl = block.find("\n", i)
            i = n if nl < 0 else nl + 1
            continue
        if ch in ("'", '"'):
            key, i = _scan_js_string_literal(block, i)
            while i < n and block[i] in " \t\r\n":
                i += 1
            if i < n and block[i] == ":":
                i += 1
                while i < n and block[i] in " \t\r\n":
                    i += 1
                if i < n and block[i] in ("'", '"'):
                    val, i = _scan_js_string_literal(block, i)
                    entries[key] = val
                    continue
        i += 1
    return entries


def parse_localization_js() -> tuple[dict[str, str], dict[str, str]]:
    """Extract canonical `english` and `fragments` dictionaries from localization.js."""
    src = LOCALIZATION_JS.read_text(encoding="utf-8")

    eng_start = src.index("const english = new Map(Object.entries({")
    eng_brace = src.index("{", eng_start)
    eng_end = src.index("}));", eng_brace)
    phrases = _extract_js_object_entries(src[eng_brace : eng_end + 1])

    frag_marker = "const fragments = new Map(Object.entries({"
    frag_start = src.index(frag_marker)
    frag_brace = src.index("{", frag_start)
    frag_end = src.index("}));", frag_brace)
    fragments = _extract_js_object_entries(src[frag_brace : frag_end + 1])

    # Include `english.set('ja', 'en')` statements between eng_end and frag_start.
    tail_block = src[eng_end:frag_start]
    set_re = re.compile(r"""english\.set\(\s*(['"])((?:\\.|(?!\1).)*)\1\s*,\s*(['"])((?:\\.|(?!\3).)*)\3\s*\)""")
    for m in set_re.finditer(tail_block):
        k = m.group(2).encode("utf-8").decode("unicode_escape") if "\\" in m.group(2) else m.group(2)
        v = m.group(4).encode("utf-8").decode("unicode_escape") if "\\" in m.group(4) else m.group(4)
        phrases[k] = v

    return phrases, fragments


def _has_japanese(text: str) -> bool:
    return bool(re.search(r"[\u3040-\u309f\u30a0-\u30ff\u4e00-\u9fff]", text))


def extract_source_pairs() -> tuple[dict[str, str], dict[str, str]]:
    phrases, fragments = parse_localization_js()

    # Scan uiString / pair / pick / t / text literals across legacy & React source files for bonus pairs.
    call_re = re.compile(
        r"""\b(?:uiString|pick|t|text|pair)\(\s*(['"])((?:\\.|(?!\1)[^\\\n${}])*)\1\s*,\s*(['"])((?:\\.|(?!\3)[^\\\n${}])*)\3\s*\)"""
    )
    tern_re = re.compile(
        r"""\b(?:english|en)\s*\?\s*"([^"\\\n]*)"\s*:\s*"([^"\\\n]*)" """.strip()
    )
    for pattern_root in (WORKPLACE / "legacy", WORKPLACE / "runtime.js", WORKPLACE / "ui" / "src"):
        files = [pattern_root] if pattern_root.is_file() else [
            p for p in pattern_root.rglob("*")
            if p.suffix in (".js", ".ts", ".tsx") and ".test." not in p.name
        ]
        for path in files:
            content = path.read_text(encoding="utf-8")
            for m in call_re.finditer(content):
                ja, en = m.group(2), m.group(4)
                if _has_japanese(ja) and en and ja not in phrases and not _has_japanese(en):
                    phrases[ja] = en
            for m in tern_re.finditer(content):
                en, ja = m.group(1), m.group(2)
                if _has_japanese(ja) and en and ja not in phrases and not _has_japanese(en):
                    phrases[ja] = en

    return phrases, fragments


def cmd_extract() -> int:
    LOCALES_DIR.mkdir(parents=True, exist_ok=True)
    phrases, fragments = extract_source_pairs()
    catalog = {
        "_meta": {
            "sourceLocale": "ja-JP",
            "referenceLocale": "en-US",
            "supportedCount": len(SUPPORTED_LOCALES),
            "packLocales": PACK_LOCALES,
            "phraseCount": len(phrases),
            "fragmentCount": len(fragments),
        },
        "phrases": dict(sorted(phrases.items(), key=lambda kv: kv[0])),
        "fragments": dict(sorted(fragments.items(), key=lambda kv: (-len(kv[0]), kv[0]))),
        "units": UNIT_DESCRIPTORS,
    }
    CATALOG_JSON.write_text(json.dumps(catalog, ensure_ascii=False, indent=2) + "\n", encoding="utf-8", newline="\n")
    print(f"Extracted {len(phrases)} phrases and {len(fragments)} fragments -> {CATALOG_JSON.relative_to(ROOT)}")
    return 0


def render_bundle() -> str:
    lines = [
        "// Generated by scripts/i18n_tool.py compile. Do not hand-edit.",
        "(() => {",
        "  'use strict';",
        "  const api = globalThis.MetroplexI18n;",
        "  if (!api?.registerLocale) return;",
    ]
    for bcp47 in PACK_LOCALES:
        pack_path = LOCALES_DIR / f"{bcp47}.json"
        if not pack_path.exists():
            raise FileNotFoundError(f"Missing locale pack: {pack_path.relative_to(ROOT)}")
        data = json.loads(pack_path.read_text(encoding="utf-8"))
        phrases = data.get("phrases", {})
        options: dict[str, object] = {}
        if data.get("fragments"):
            options["fragments"] = data["fragments"]
        if data.get("units"):
            options["units"] = data["units"]
        payload_phrases = json.dumps(phrases, ensure_ascii=False, separators=(",", ":"), sort_keys=True)
        payload_opts = json.dumps(options, ensure_ascii=False, separators=(",", ":"), sort_keys=True)
        lines.append(f"  api.registerLocale({json.dumps(bcp47)}, {payload_phrases}, {payload_opts});")
    lines.append("})();")
    lines.append("")
    return "\n".join(lines)


def cmd_compile() -> int:
    bundle_text = render_bundle()
    BUNDLE_JS.write_text(bundle_text, encoding="utf-8", newline="\n")
    print(f"Compiled {len(PACK_LOCALES)} locale packs -> {BUNDLE_JS.relative_to(ROOT)} ({len(bundle_text)} bytes)")
    return 0


def cmd_check() -> int:
    errors: list[str] = []

    if not LOCALE_CATALOG_H.exists():
        errors.append("Missing engine/ui/locale_catalog.h")
    else:
        hdr = LOCALE_CATALOG_H.read_text(encoding="utf-8")
        for code, bcp47, _ in SUPPORTED_LOCALES:
            if f'"{code}"' not in hdr or f'"{bcp47}"' not in hdr:
                errors.append(f"locale_catalog.h missing locale {code} / {bcp47}")
        if '{"ar"' in hdr:
            errors.append("locale_catalog.h must not include Arabic ('ar')")

    html = FINAL_HTML.read_text(encoding="utf-8")
    select_match = re.search(r'<select[^>]*id="systemLanguage"[^>]*>(.*?)</select>', html, re.DOTALL)
    if not select_match:
        errors.append("final.html missing #systemLanguage select")
    else:
        select_body = select_match.group(1)
        options = re.findall(r'<option value="([^"]+)">', select_body)
        expected_bcp47 = [b for _, b, _ in SUPPORTED_LOCALES]
        if options != expected_bcp47:
            errors.append(f"#systemLanguage options mismatch: got {options}, expected {expected_bcp47}")
    if '<script src="locales_bundle.js"></script>' not in html:
        errors.append("final.html missing <script src=\"locales_bundle.js\"></script>")

    loc_src = LOCALIZATION_JS.read_text(encoding="utf-8")
    for required in ("'metroplex.ui.locale'", "'ja-JP'", "'en-US'", "window.MetroplexI18n", "MutationObserver"):
        if required not in loc_src:
            errors.append(f"localization.js missing required token: {required}")
    for _, bcp47, _ in SUPPORTED_LOCALES:
        if f"'{bcp47}'" not in loc_src:
            errors.append(f"localization.js missing BCP-47 locale '{bcp47}'")

    catalog_phrases, catalog_fragments = parse_localization_js()
    if CATALOG_JSON.exists():
        saved_cat = json.loads(CATALOG_JSON.read_text(encoding="utf-8"))
        missing_in_packs_base = set(catalog_phrases.keys()) - set(saved_cat.get("phrases", {}).keys())
        if missing_in_packs_base:
            errors.append(f"_catalog.json is stale ({len(missing_in_packs_base)} phrases in localization.js not extracted)")

    kana_re = re.compile(r"[\u3040-\u309f\u30a0-\u30ff]")
    for bcp47 in PACK_LOCALES:
        pack_path = LOCALES_DIR / f"{bcp47}.json"
        if not pack_path.exists():
            errors.append(f"Missing locale file: {pack_path.relative_to(ROOT)}")
            continue
        try:
            data = json.loads(pack_path.read_text(encoding="utf-8"))
        except json.JSONDecodeError as exc:
            errors.append(f"Invalid JSON in {pack_path.name}: {exc}")
            continue
        if data.get("locale") != bcp47:
            errors.append(f"{pack_path.name}: 'locale' must be {bcp47}")
        allowed_top_keys = {"locale", "endonym", "phrases", "fragments", "units", "keys"}
        unexpected_top_keys = sorted(set(data.keys()) - allowed_top_keys)
        if unexpected_top_keys:
            errors.append(f"{pack_path.name}: unexpected top-level keys {unexpected_top_keys}")
        phrases = data.get("phrases")
        if not isinstance(phrases, dict) or not phrases:
            errors.append(f"{pack_path.name}: 'phrases' must be a non-empty object")
            continue
        required_phrases = saved_cat.get("phrases", catalog_phrases) if CATALOG_JSON.exists() else catalog_phrases
        missing_phrases = [k for k in required_phrases if k not in phrases]
        if missing_phrases:
            errors.append(f"{pack_path.name}: missing {len(missing_phrases)} phrases (e.g. {missing_phrases[0]!r})")
        for k, v in phrases.items():
            if not isinstance(v, str) or not v.strip():
                errors.append(f"{pack_path.name}: empty translation for {k!r}")
                break
            if kana_re.search(v) and "Metroplex" not in k and "VOICEVOX" not in v:
                errors.append(f"{pack_path.name}: untranslated kana in value for {k!r}: {v!r}")
                break
        frags = data.get("fragments", {})
        if not isinstance(frags, dict):
            errors.append(f"{pack_path.name}: 'fragments' must be an object")
        else:
            missing_frags = [k for k in catalog_fragments if k not in frags]
            if missing_frags:
                errors.append(f"{pack_path.name}: missing {len(missing_frags)} fragments (e.g. {missing_frags[0]!r})")
        units = data.get("units", {})
        if not isinstance(units, dict) or not all(u in units for u in UNIT_DESCRIPTORS):
            errors.append(f"{pack_path.name}: 'units' incomplete (needs {sorted(UNIT_DESCRIPTORS.keys())})")

    if not BUNDLE_JS.exists():
        errors.append("Missing workplace/locales_bundle.js (run compile)")
    else:
        try:
            expected_bundle = render_bundle()
            if BUNDLE_JS.read_text(encoding="utf-8") != expected_bundle:
                errors.append("workplace/locales_bundle.js is out of date (re-run i18n_tool.py compile)")
        except FileNotFoundError as exc:
            errors.append(str(exc))

    if errors:
        for err in errors:
            print(f"ERROR: {err}", file=sys.stderr)
        return 1
    print(f"i18n check OK: {len(SUPPORTED_LOCALES)} locales, {len(PACK_LOCALES)} compiled packs verified.")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description="Metroplex localization tooling")
    parser.add_argument("command", choices=("extract", "compile", "check"))
    args = parser.parse_args()
    if args.command == "extract":
        return cmd_extract()
    if args.command == "compile":
        return cmd_compile()
    return cmd_check()


if __name__ == "__main__":
    raise SystemExit(main())
