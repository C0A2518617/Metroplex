# UI typography foundation

## Backend and fallback

`engine/ui/font.cpp` owns one process-wide `UiFontSystem`. On Windows it uses the DirectWrite system font collection and the first usable face in these ordered families:

- Latin: Segoe UI Variable, Segoe UI, Arial
- Japanese: Yu Gothic UI, Yu Gothic, Meiryo UI, Meiryo, optional Noto Sans JP

Faces are inspected through DirectWrite and glyphs are selected by Unicode coverage. The game never copies a system font file. If a non-Windows build has no platform font service, the same UTF-8 and measurement API supplies deterministic metric-only glyphs for tools and tests.

## Metrics and atlas

The Player UI uses real glyph metrics (advance, bearing, raster bounds and line height) rather than character-count estimates. New code points are generated lazily into a 2048×2048 R8 atlas; the atlas generation changes only when a new glyph is added. The renderer uploads a new atlas once per generation and binds it at the existing UI texture slot, so colored surfaces and text remain one batched draw. Spaces retain advance metrics without allocating visible pixels.

Typography tokens at 1080p/100% DPI are Caption 12px, Body 14px, Label 14px, Value 16px, Heading 20px and Large KPI 26px. Existing legacy scale call sites are clamped to at least 12px; important values therefore no longer collapse into unreadable 5×7 marks. Measurement and centered alignment use DirectWrite-derived ascent, descent, line height and advance.

## UTF-8 and input

`utf8_to_codepoints` / `codepoints_to_utf8` are the central conversion helpers. `TextInputBuffer` keeps caret and selection at code-point boundaries and implements insertion, backspace, delete, arrows, Home/End and selection extension. The Win32 window collects `WM_CHAR` and committed IME result strings as UTF-8, allowing Japanese city names such as `蘇我` without splitting a UTF-16 surrogate or UTF-8 sequence.

## Diagnostics and audit

`PlayerUiBuildMetrics` and `UiFontDiagnostics` expose primary/Japanese family, glyph count, cache hits/misses, atlas pages, text draw count and missing glyph count. The required mixed-string check is covered by the test suite:

`Metroplex 蘇我線 快速 2030/10/21 18:43 ¥228,884 +3,341/月 21°C`

`tools/font_audit.py --json` lists installed Windows font files, recommended family matches, and the required Unicode sample for a build-machine audit. The helper is intentionally advisory; runtime coverage is determined by DirectWrite's actual system collection.
