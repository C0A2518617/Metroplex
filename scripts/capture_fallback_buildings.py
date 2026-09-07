#!/usr/bin/env python3
"""Capture and label the 23 procedural fallback building archetypes."""

from __future__ import annotations

import argparse
import subprocess
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont


JAPANESE_NAMES = {
    1: "戸建て",
    2: "連棟住宅",
    3: "低層集合住宅",
    4: "集合住宅タワー",
    5: "切妻低層住宅",
    6: "バルコニー中層住宅",
    7: "基壇付き高層住宅",
    10: "小規模店舗",
    11: "小規模オフィス",
    12: "商業ブロック",
    13: "オフィスタワー",
    14: "商住街区店舗",
    20: "工房",
    21: "倉庫",
    22: "工場シェッド",
    23: "物流施設",
    30: "商住店舗住宅",
    31: "商住中層",
    32: "商住基壇タワー",
    33: "公共市場ホール",
    40: "低層オフィス",
    41: "中層オフィス",
    42: "グリッド高層オフィス",
}


def load_font(size: int) -> ImageFont.FreeTypeFont | ImageFont.ImageFont:
    for path in (
        Path("C:/Windows/Fonts/meiryo.ttc"),
        Path("C:/Windows/Fonts/YuGothM.ttc"),
        Path("C:/Windows/Fonts/arial.ttf"),
    ):
        if path.exists():
            return ImageFont.truetype(str(path), size=size)
    return ImageFont.load_default()


def read_manifest(path: Path) -> tuple[dict[str, str], list[tuple[int, str]]]:
    values: dict[str, str] = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        if "=" in line:
            key, value = line.split("=", 1)
            values[key] = value
    archetypes: list[tuple[int, str]] = []
    for item in values.get("archetypes", "").split("|"):
        if not item:
            continue
        identifier, name = item.split(":", 1)
        archetypes.append((int(identifier), name))
    if len(archetypes) != 23:
        raise RuntimeError(f"expected 23 captured archetypes, found {len(archetypes)}")
    return values, archetypes


def label_capture(source: Path, destination: Path,
                  archetypes: list[tuple[int, str]], pixel_hash: str) -> None:
    image = Image.open(source).convert("RGB")
    title_height = 72
    row_height = 82
    footer_height = row_height * 4 + 26
    canvas = Image.new("RGB", (image.width, image.height + title_height + footer_height),
                       (18, 23, 31))
    canvas.paste(image, (0, title_height))
    draw = ImageDraw.Draw(canvas)
    title_font = load_font(31)
    label_font = load_font(18)
    small_font = load_font(15)
    draw.text((28, 15), "Metroplex Demo 1 — procedural fallback buildings (23)",
              font=title_font, fill=(239, 244, 250))
    hash_text = f"Actual DX12 instanced path / noon / deterministic hash {pixel_hash}"
    draw.text((image.width - 28, 26), hash_text, font=small_font,
              fill=(160, 178, 197), anchor="ra")

    legend_top = title_height + image.height + 13
    for row in range(4):
        row_items = archetypes[row * 6:(row + 1) * 6]
        cell_width = image.width / 6.0
        for column, (identifier, english_name) in enumerate(row_items):
            x0 = int(round(column * cell_width))
            x1 = int(round((column + 1) * cell_width))
            y0 = legend_top + row * row_height
            y1 = y0 + row_height - 7
            draw.rounded_rectangle((x0 + 8, y0, x1 - 8, y1), radius=8,
                                   fill=(30, 39, 51), outline=(67, 83, 101), width=1)
            draw.text((x0 + 18, y0 + 9), f"{identifier:02d}  {english_name}",
                      font=label_font, fill=(242, 197, 92))
            draw.text((x0 + 18, y0 + 40), JAPANESE_NAMES[identifier],
                      font=label_font, fill=(221, 229, 238))
    draw.text((image.width - 20, canvas.height - 10),
              "Legend is row-major: rendered front/bottom row first, left to right.",
              font=small_font, fill=(142, 158, 177), anchor="rb")
    destination.parent.mkdir(parents=True, exist_ok=True)
    canvas.save(destination, format="PNG", optimize=True)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument(
        "--executable",
        type=Path,
        default=Path("build/web-ui-release/bin/metroplex.exe"),
    )
    parser.add_argument(
        "--output",
        type=Path,
        default=Path("out/fallback_building_gallery"),
    )
    parser.add_argument("--skip-capture", action="store_true")
    args = parser.parse_args()

    executable = args.executable.resolve()
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    if not args.skip_capture:
        subprocess.run(
            [str(executable), f"--fallback-building-capture={output}"],
            cwd=Path(__file__).resolve().parent.parent,
            check=True,
        )
    manifest_path = output / "fallback_building_capture.txt"
    values, archetypes = read_manifest(manifest_path)
    source = output / values["file"]
    destination = output / "fallback_buildings_23_labeled.png"
    label_capture(source, destination, archetypes, values["pixel_hash"])
    print(f"wrote {destination}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
