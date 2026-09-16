#!/usr/bin/env python3
"""Generate registration references and code-native achievement badges.

No Steam credentials, network calls or dashboard writes. The C++ catalog is
the authority for API names, titles and population thresholds. Requires Pillow.
"""
from pathlib import Path
import html
import json
import re
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[1]
OUTPUT = ROOT / "docs" / "steam_achievements"
PATTERN = re.compile(r'AchievementDefinition\{"([^"]+)","([^"]+)","([^"]+)",(\d+),"([^"]+)"\}')
PROGRAMMES = {
    "MP_SERVICE_PROGRAM": ("公共サービス充足率80%以上", "public service coverage of at least 80%", "CARE"),
    "MP_RAIL_PROGRAM": ("鉄道利用指標500以上", "a rail ridership metric of at least 500", "RAIL"),
    "MP_TRAFFIC_PROGRAM": ("最大道路V/C比0.70以下", "a maximum road volume/capacity ratio of at most 0.70", "FLOW"),
}


class Badge:
    """The same geometry produces editable SVG and supersampled RGB PNG."""
    def __init__(self, locked):
        self.scale = 4
        self.image = Image.new("RGB", (1024, 1024), "#13232e" if not locked else "#282d33")
        self.draw = ImageDraw.Draw(self.image)
        self.svg = ['<svg xmlns="http://www.w3.org/2000/svg" width="256" height="256" viewBox="0 0 256 256">']
        self.rect((0, 0, 256, 256), "#13232e" if not locked else "#282d33")

    def box(self, bounds):
        return tuple(round(v*self.scale) for v in bounds)

    def rect(self, box, fill):
        self.draw.rectangle(self.box(box), fill=fill)
        x, y, r, b = box
        self.svg.append(f'<rect x="{x}" y="{y}" width="{r-x}" height="{b-y}" fill="{fill}"/>')

    def line(self, points, color, width=2):
        self.draw.line([(round(x*self.scale), round(y*self.scale)) for x, y in points], fill=color, width=round(width*self.scale), joint="curve")
        coords = " ".join(f"{x},{y}" for x, y in points)
        self.svg.append(f'<polyline points="{coords}" fill="none" stroke="{color}" stroke-width="{width}" stroke-linejoin="round"/>')

    def ellipse(self, box, color):
        self.draw.ellipse(self.box(box), fill=color)
        x, y, r, b = box
        self.svg.append(f'<ellipse cx="{(x+r)/2}" cy="{(y+b)/2}" rx="{(r-x)/2}" ry="{(b-y)/2}" fill="{color}"/>')

    def text(self, center, value, size, color):
        font_path = Path("C:/Windows/Fonts/segoeuib.ttf")
        font = ImageFont.truetype(str(font_path) if font_path.exists() else "DejaVuSans-Bold.ttf", size*self.scale)
        self.draw.text((center[0]*self.scale, center[1]*self.scale), value, font=font, fill=color, anchor="mm")
        self.svg.append(f'<text x="{center[0]}" y="{center[1]}" text-anchor="middle" dominant-baseline="central" font-family="Segoe UI, sans-serif" font-size="{size}" font-weight="700" fill="{color}">{html.escape(value)}</text>')

    def save(self, stem):
        self.image.resize((256, 256), Image.Resampling.LANCZOS).save(stem.with_suffix(".png"))
        stem.with_suffix(".svg").write_text("\n".join(self.svg+['</svg>']), encoding="utf-8")


def badge(index, api, label, locked):
    canvas = Badge(locked)
    accent = "#8a969d" if locked else ("#edc77a" if index >= 4 and index <= 6 else "#64dae4")
    ink = "#aeb7bb" if locked else "#eff9fc"
    dim = "#343f47" if locked else "#254551"
    for value in range(16, 256, 24):
        canvas.line([(value, 14), (value, 242)], dim, 0.5)
        canvas.line([(14, value), (242, value)], dim, 0.5)
    canvas.line([(14, 42), (14, 14), (242, 14), (242, 42)], accent, 2)
    canvas.line([(14, 214), (14, 242), (242, 242), (242, 214)], accent, 2)
    canvas.text((128, 32), "METROPLEX", 13, accent)
    if index < 7:
        heights = [49, 79, 61, 108, 72, 87, 52]
        count = min(index+1, 7)
        width = 148/count
        for n in range(count):
            left = 54+n*width
            top = 157-heights[(n+3) % 7]*(0.65+index*0.055)
            canvas.rect((left, top, left+width-5, 157), accent)
            for y in range(int(top)+8, 152, 12):
                for x in range(int(left)+6, int(left+width-7), 10):
                    canvas.rect((x, y, x+3, y+4), "#13232e" if not locked else "#282d33")
        canvas.line([(45, 162), (211, 162)], ink, 3)
    elif api == "MP_SERVICE_PROGRAM":
        canvas.line([(128, 61), (180, 80), (174, 130), (151, 153), (128, 165), (105, 153), (82, 130), (76, 80), (128, 61)], accent, 5)
        canvas.rect((119, 87, 137, 140), ink)
        canvas.rect((102, 104, 154, 122), ink)
    elif api == "MP_RAIL_PROGRAM":
        canvas.line([(86, 164), (111, 138), (145, 138), (170, 164)], accent, 5)
        canvas.rect((90, 66, 166, 143), accent)
        canvas.rect((99, 78, 157, 112), "#13232e" if not locked else "#282d33")
        canvas.ellipse((100, 123, 110, 133), ink)
        canvas.ellipse((146, 123, 156, 133), ink)
        canvas.line([(115, 60), (141, 60)], ink, 4)
    else:
        canvas.line([(72, 165), (81, 111), (90, 62)], accent, 6)
        canvas.line([(184, 165), (175, 111), (166, 62)], accent, 6)
        for y in (69, 100, 131):
            canvas.line([(128, y), (128, y+17)], ink, 5)
        canvas.line([(148, 119), (158, 107), (169, 119)], ink, 3)
    canvas.text((128, 197), label, 32 if len(label)<5 else 26, ink)
    canvas.text((128, 226), "LOCKED" if locked else "ACHIEVEMENT", 10, accent)
    return canvas


def main():
    definitions = PATTERN.findall((ROOT/"engine/game/achievement_catalog.h").read_text(encoding="utf-8"))
    assert len(definitions)==10 and len({row[0] for row in definitions})==10
    OUTPUT.mkdir(parents=True, exist_ok=True)
    icons = OUTPUT/"icons"
    icons.mkdir(exist_ok=True)
    entries = []
    for index, (api, ja, en, population, _) in enumerate(definitions):
        population = int(population)
        if population:
            desc_ja = f"通常プレイで人口{population:,}人に到達する。"
            desc_en = f"Reach a population of {population:,} in Standard play."
            label = f"{population//1000000}M" if population>=1000000 else f"{population//1000}K" if population>=1000 else str(population)
        else:
            condition_ja, condition_en, label = PROGRAMMES[api]
            desc_ja = f"通常プレイでCity到達後、健全な財政と{condition_ja}をゲーム内3か月連続で維持する。"
            desc_en = f"After reaching City in Standard play, maintain sustainable finances and {condition_en} for 3 consecutive game months."
        for locked in (False, True):
            badge(index, api, label, locked).save(icons/(api+("_locked" if locked else "_unlocked")))
        entries.append({"api_name": api, "hidden": False, "set_by": "Client", "bit_index": index,
                        "name": {"japanese": ja, "english": en},
                        "description": {"japanese": desc_ja, "english": desc_en},
                        "icon_unlocked": f"icons/{api}_unlocked.png", "icon_locked": f"icons/{api}_locked.png"})
    manifest = {"app_id":5143900, "schema_version":1,
                "purpose":"Registration reference, not a Steamworks bulk-import format. Not uploaded or published.",
                "eligibility":"New Standard cities only. Legacy saves, Demo, Sandbox, generated cities and diagnostic launches excluded.",
                "sustainable_finances":"cash >= 0; fiscal_stress < 0.65; unfunded_expenditure <= 0",
                "achievements": entries}
    (OUTPUT/"registration.json").write_text(json.dumps(manifest, ensure_ascii=False, indent=2)+"\n", encoding="utf-8")
    cards = []
    for entry in entries:
        cards.append(f'<article><div class="icons"><img src="{entry["icon_unlocked"]}"><img src="{entry["icon_locked"]}"></div><h2>{html.escape(entry["name"]["japanese"])}</h2><code>{entry["api_name"]}</code><p>{html.escape(entry["description"]["japanese"])}</p><h3>{html.escape(entry["name"]["english"])}</h3><p>{html.escape(entry["description"]["english"])}</p></article>')
    page = '<!doctype html><html lang="ja"><meta charset="utf-8"><title>Metroplex Steam achievements</title><style>body{background:#11212b;color:#e5f4f8;font:16px system-ui;margin:40px}h1{color:#64dae4}main{display:grid;grid-template-columns:repeat(auto-fit,minmax(350px,1fr));gap:24px}article{background:#1e3541;padding:24px;border:1px solid #385462;border-radius:12px}img{width:45%;max-width:200px}.icons{display:flex;gap:12px}code{color:#64dae4}p{line-height:1.7}h3{font-size:16px}</style><h1>METROPLEX / 10 ACHIEVEMENTS</h1><p>App ID 5143900 · 登録用原稿。Steamworksへの登録・公開は未実施。左：解除済み / 右：未解除</p><main>' + "\n".join(cards) + '</main></html>'
    (OUTPUT/"index.html").write_text(page, encoding="utf-8")
    # Contact sheet for local visual verification.
    sheet=Image.new("RGB",(5*256,4*256),"#13232e")
    for i, entry in enumerate(entries):
        for row, key in enumerate(("icon_unlocked", "icon_locked")):
            with Image.open(OUTPUT/entry[key]) as icon:
                assert icon.size==(256,256) and icon.mode=="RGB"
                sheet.paste(icon,((i%5)*256,((i//5)*2+row)*256))
    sheet.save(OUTPUT/"preview.png")
    print(f"Generated {len(entries)} definitions, 20 RGB PNG + 20 editable SVG badges: {OUTPUT}")


if __name__ == "__main__":
    main()
