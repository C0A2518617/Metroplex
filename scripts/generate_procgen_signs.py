"""Deterministic fictional shop signs. Run with python3; Pillow + numpy only.

The only font is workplace/fonts/NotoSansJP-Variable.ttf (SIL OFL).
48 designs / 96 PNGs reserve manifest IDs 1100..1195. No external images.
Styles are catalog IDs, not arbitrary runtime font/layout instructions.
"""
from functools import lru_cache
from pathlib import Path
import json
import math

import numpy as np
from PIL import Image, ImageDraw, ImageEnhance, ImageFont

ROOT = Path(__file__).resolve().parents[1]
FONT = ROOT / "workplace/fonts/NotoSansJP-Variable.ttf"
TEXTURES = ROOT / "assets_source/textures/buildings"
OUT = ROOT / "out/procgen_signs"
SCALE = 2

# text, small trade line, industry, style. All names are fictional combinations.
SHOPS = [
    ("汐庭たばこ店", "たばこ・日用品", "たばこ", "enamel"),
    ("榎坂酒店", "酒・調味料", "酒", "ink-white"),
    ("穂凪米穀店", "米・雑穀", "米", "green-white"),
    ("薬 はすの葉", "くすり・健康相談", "くすり", "red-white"),
    ("白帆クリーニング", "衣類のお手入れ", "クリーニング", "navy-white"),
    ("理容 こずえ", "ヘアーカット", "理容", "ink-white"),
    ("美容室 ひより庭", "カット・パーマ", "美容室", "outlined"),
    ("喫茶 こもれ路", "珈琲と軽食", "喫茶", "tent"),
    ("夕凪坂食堂", "定食・丼もの", "食堂", "ink-white"),
    ("麺処 小波坂", "ラーメン・餃子", "ラーメン", "red-white"),
    ("鮨 しお枝", "寿司・お持ち帰り", "寿司", "navy-white"),
    ("居酒屋 つき穂", "旬の小皿・地酒", "居酒屋", "navy-white"),
    ("精肉 やなぎ庭", "精肉・おそうざい", "精肉", "red-white"),
    ("魚処 みな瀬", "鮮魚・干物", "鮮魚", "navy-white"),
    ("青果 あお枝", "野菜・くだもの", "青果", "green-white"),
    ("文具 はる庭", "文具・事務用品", "文具", "ink-white"),
    ("電器 こがね坂", "家電・修理相談", "電器", "backlit"),
    ("書房 なぎの木", "本・雑誌", "書店", "ink-white"),
    ("ひさぎ台不動産", "住まいのご相談", "不動産", "navy-white"),
    ("しら穂歯科", "歯科・予約受付", "歯科", "backlit"),
    ("若葉径学習塾", "小学生・中学生", "学習塾", "green-white"),
    ("あわ庭ランドリー", "コインランドリー", "コインランドリー", "backlit"),
    ("パン工房 ほの枝", "焼きたてのパン", "パン", "tent"),
    ("菓子処 月の畔", "和菓子・進物", "和菓子", "ink-white"),
    ("花店 さきの庭", "季節の花・花束", "花", "green-white"),
    ("時計眼鏡 かすみ坂", "時計・眼鏡・修理", "時計・眼鏡", "ink-white"),
    ("自転車 ささ径", "販売・修理", "自転車", "navy-white"),
    ("金物 くすの畔", "道具・家庭金物", "金物", "enamel"),
    ("テナント募集", "店舗・事務所", "テナント募集", "red-white"),
    ("そば処 みつ穂", "そば・うどん", "そば", "navy-white"),
    ("弁当 ひだまり径", "手づくりのお弁当", "弁当", "red-white"),
    ("中華 こはく庭", "中華料理", "中華", "shadow"),
    ("茶舗 いおり坂", "お茶・のり", "茶", "green-white"),
    ("仕立処 ぬい葉", "洋服のお直し", "洋服", "ink-white"),
    ("靴かばん まき径", "修理・お手入れ", "靴", "enamel"),
    ("寝具 ふた穂", "ふとん・寝具", "寝具", "backlit"),
    ("豆腐 きぬの庭", "手づくり豆腐", "豆腐", "ink-white"),
    ("写真室 とき葉", "証明写真・記念撮影", "写真", "shadow"),
    ("まちの店", "暮らしのお店", "汎用", "ink-white"),
    ("ご案内", "受付・お問い合わせ", "案内", "backlit"),
]
# Reuse words, never stretch a horizontal bitmap into a vertical sign.
EXTRA = [(3, "vertical"), (11, "vertical"), (28, "vertical"), (38, "vertical"),
         (0, "square"), (27, "square"), (28, "square"), (38, "square")]
PALETTES = {
    "ink-white": ("#f1eee3", "#17232f", 820),
    "navy-white": ("#18334c", "#f6f2e5", 760),
    "red-white": ("#af302c", "#fff6e7", 900),
    "green-white": ("#255647", "#f5f1dc", 760),
    "enamel": ("#ece8d6", "#183d50", 800),
    "tent": ("#39574b", "#f7eedb", 680),
    "backlit": ("#f8efd7", "#284653", 700),
    "outlined": ("#ece6d8", "#633e42", 100),
    "shadow": ("#e6dfca", "#3b3f44", 800),
}


@lru_cache(maxsize=256)
def font(size, weight=700):
    face = ImageFont.truetype(str(FONT), max(1, int(size * SCALE)))
    face.set_variation_by_axes([weight])
    return face


def tracked_size(text, face, tracking):
    return sum(face.getlength(c) for c in text) + max(0, len(text)-1)*tracking*SCALE


def lettering(draw, text, rect, weight=700, tracking=1.0, color="#fff", align="left",
              outline=False, shadow=False, max_size=80):
    x, y, w, h = [v*SCALE for v in rect]
    for size in range(max_size, 3, -1):
        face = font(size, weight)
        bounds = face.getbbox(text)
        tw = tracked_size(text, face, tracking)
        th = bounds[3]-bounds[1]
        if tw <= w-4*SCALE and th <= h-4*SCALE:
            break
    if align == "center":
        x += (w-tw)/2
    elif align == "right":
        x += w-tw
    y += (h-th)/2-bounds[1]
    for char in text:
        if shadow:
            draw.text((x+2*SCALE, y+2*SCALE), char, font=face, fill="#a19680")
        draw.text((x, y), char, font=face, fill=color,
                  stroke_width=2*SCALE if outline else 0,
                  stroke_fill="#fff8eb")
        x += face.getlength(char)+tracking*SCALE


def vertical(draw, text, rect, color, weight):
    x, y, w, h = rect
    size = min(w*.72, h/(len(text)+.65))
    step = min(size*1.12, h/(len(text)+.15))
    start = y+(h-step*len(text))/2
    for n, char in enumerate(text):
        # Japanese prolonged sound marks are vertical rules; middle dots are
        # centred. The vertical designs deliberately contain no parentheses.
        if char in "ー－―":
            draw.line(((x+w/2)*SCALE, (start+n*step+size*.14)*SCALE,
                       (x+w/2)*SCALE, (start+n*step+size*.86)*SCALE),
                      fill=color, width=max(2, int(size*.06*SCALE)))
        else:
            lettering(draw, char, (x, start+n*step, w, size), weight, 0,
                      color, "center", max_size=int(size))


def render(shop, layout, index):
    text, trade, industry, style = shop
    w, h = {"horizontal": (512, 128), "vertical": (128, 512), "square": (256, 256)}[layout]
    bg, ink, weight = PALETTES[style]
    image = Image.new("RGB", (w*SCALE, h*SCALE), bg)
    draw = ImageDraw.Draw(image)
    def box(bounds, **kw):
        draw.rectangle(tuple(int(v*SCALE) for v in bounds), **kw)
    # Narrow edge bands, inset live area, small screws: manufactured graphics.
    edge = 6 if style == "enamel" else 3
    if style == "enamel":
        draw.rounded_rectangle((3*SCALE, 3*SCALE, (w-3)*SCALE, (h-3)*SCALE),
                               radius=12*SCALE, outline=ink, width=4*SCALE)
    else:
        box((0, 0, w, edge), fill=ink)
        box((0, h-edge, w, h), fill=ink)
    if layout == "horizontal":
        left = 28 if index % 3 else 39
        # Offset trade line and name to establish a typographic hierarchy.
        lettering(draw, trade, (left, 12, 450-left, 23), 400, 2, ink, max_size=19)
        lettering(draw, text, (left, 39, 466-left, 65), weight,
                  .4 if len(text)>8 else 2.3, ink,
                  "left" if index % 3 else "right",
                  style == "outlined", style == "shadow", 66)
        box((left, 113, w-31, 114), fill=ink)
        if style == "enamel":
            lettering(draw, "TEL 000-000-00"+f"{index:02d}", (w-190, 5, 158, 16),
                      450, .2, ink, max_size=10)
    elif layout == "vertical":
        vertical(draw, text.replace(" ", ""), (13, 42, 102, 416), ink, weight)
        lettering(draw, "商い", (16, 12, 96, 23), 350, 3, ink, "center", max_size=18)
        lettering(draw, "営業案内", (14, 475, 100, 22), 400, 1, ink, "center", max_size=15)
    else:
        lettering(draw, trade, (23, 22, 210, 29), 400, 1, ink, max_size=21)
        if industry == "テナント募集":
            lines = ["テナント", "募 集"]
        elif industry == "汎用":
            lines = ["まちの店"]
        else:
            lines = [industry, text.split(" ")[-1].replace(industry, "")]
        for row, line in enumerate(lines):
            lettering(draw, line, (23, 67+row*65, 210, 60), weight, 2, ink,
                      "left", max_size=47)
        lettering(draw, "TEL 000-000-00"+f"{index:02d}", (23, 218, 210, 21),
                  400, .5, ink, max_size=14)
    for x in (11, w-11):
        for y in (11, h-11):
            draw.ellipse(((x-1)*SCALE, (y-1)*SCALE, (x+1)*SCALE, (y+1)*SCALE), fill=ink)
    image = image.resize((w, h), Image.Resampling.LANCZOS)
    # Subtle printed surface / fabric weave; letter positions are unchanged.
    rng = np.random.default_rng(82173+index)
    pixels = np.asarray(image).astype(np.float32)
    noise = rng.normal(0, .48, (h, w, 1))
    if style == "tent":
        noise += (np.arange(h)[:, None, None] % 3 == 0)*.65
    image = Image.fromarray(np.clip(pixels+noise, 0, 255).astype(np.uint8))
    return image


def weather(image, index):
    rng = np.random.default_rng(291003+index)
    faded = ImageEnhance.Color(image).enhance(.68)
    faded = ImageEnhance.Contrast(faded).enhance(.85)
    p = np.asarray(faded).astype(np.float32)
    h, w = p.shape[:2]
    yy, xx = np.mgrid[:h, :w]
    edge = np.minimum.reduce([xx, w-1-xx, yy, h-1-yy])
    # Dirt is concentrated at seams; most of the sign remains readable.
    dirt = np.exp(-edge/4.0)*.14 + (yy/h)**5*.025
    p *= 1-dirt[..., None]
    rust = np.zeros((h, w), np.float32)
    for _ in range(7):
        x = rng.uniform(5, w-5)
        start = rng.choice([4, h*.84])
        length = rng.uniform(h*.07, h*.32)
        trail = np.exp(-((xx-x)/(rng.uniform(.7, 1.7)))**2)
        trail *= np.clip(1-(yy-start)/length, 0, 1)*(yy>=start)
        rust = np.maximum(rust, trail*rng.uniform(.16, .38))
    p = p*(1-rust[..., None])+np.array([121, 71, 39])*rust[..., None]
    chips = ((xx<9)|(xx>w-10)) & ((yy<10)|(yy>h-11)) & (rng.random((h,w))>.80)
    p[chips] = [117, 111, 96]
    return Image.fromarray(np.clip(p, 0, 255).astype(np.uint8))


def main():
    if not FONT.is_file():
        raise SystemExit(f"Required OFL font missing: {FONT}")
    TEXTURES.mkdir(parents=True, exist_ok=True)
    OUT.mkdir(parents=True, exist_ok=True)
    designs = [(shop, "horizontal") for shop in SHOPS]
    designs += [(SHOPS[i], layout) for i, layout in EXTRA]
    assert len(designs)*2 <= 100
    rows, manifest, tiles = [], [], []
    table = []
    for i, (shop, layout) in enumerate(designs):
        clean = render(shop, layout, i)
        aged = weather(clean, i)
        names = [f"pg_sign_{i:02d}_{suffix}" for suffix in ("clean", "worn")]
        for variant, (name, picture) in enumerate(zip(names, (clean, aged))):
            picture.save(TEXTURES / (name+".png"), optimize=False, compress_level=9)
            manifest.append(f"texture|{1100+2*i+variant}|{name}|{name}.png|BaseColor|Metroplex|"
                            "scripts/generate_procgen_signs.py; Noto Sans JP (SIL OFL)|project-generated")
        kinds = {"horizontal": ["Fascia", "Rooftop", "Noren", "Awning", "WallLettering", "LitBox"],
                 "vertical": ["Projecting"], "square": ["Standing", "Enamel"]}[layout]
        def quote(value):
            return json.dumps(value, ensure_ascii=False)
        for kind in kinds:
            fields = [quote(shop[0]), quote(shop[2]), quote(shop[3]), "SignKind::"+kind,
                      quote(names[0]), quote(names[1]), f"{clean.width/clean.height:.2f}F"]
            rows.append("    {"+", ".join(fields)+"},")
        table.append(dict(text=shop[0], industry=shop[2], style=shop[3], layout=layout,
                          kinds=kinds, clean=names[0], worn=names[1]))
        tile = Image.new("RGB", (540, 180), "#d8d6d0")
        label = ImageDraw.Draw(tile)
        label.text((8, 2), f"{i:02d}  {shop[0]}  / {shop[3]}", font=font(7, 500), fill="#222")
        for n, picture in enumerate((clean, aged)):
            copy = picture.copy()
            copy.thumbnail((255, 138), Image.Resampling.LANCZOS)
            tile.paste(copy, (8+n*268+(255-copy.width)//2, 33+(138-copy.height)//2))
        tiles.append(tile)
    catalog = "// Generated by scripts/generate_procgen_signs.py; UTF-8. Do not edit.\n"+"\n".join(rows)+"\n"
    (ROOT / "engine/assets/procgen/sign_catalog.inc").write_text(catalog, encoding="utf-8", newline="\n")
    # Preserve all other owners' manifest bytes/lines, including newline style.
    path = TEXTURES / "textures.manifest"
    original = path.read_bytes()
    newline = b"\r\n" if b"\r\n" in original else b"\n"
    kept = []
    for line in original.splitlines(keepends=True):
        fields = line.split(b"|")
        owned = len(fields)>2 and fields[0]==b"texture" and fields[1].isdigit() and 1100<=int(fields[1])<=1199
        if not owned:
            kept.append(line)
    content = b"".join(kept)
    if content and not content.endswith((b"\n", b"\r")):
        content += newline
    path.write_bytes(content+newline.join(line.encode("utf-8") for line in manifest)+newline)
    sheet = Image.new("RGB", (4*540, math.ceil(len(tiles)/4)*180), "#d8d6d0")
    for i, tile in enumerate(tiles):
        sheet.paste(tile, ((i%4)*540, (i//4)*180))
    sheet.save(OUT / "sheet.png")
    (OUT / "catalog.json").write_text(json.dumps(table, ensure_ascii=False, indent=2)+"\n", encoding="utf-8")
    print(f"Generated {len(designs)} pairs ({len(designs)*2} PNGs), IDs 1100..{1099+len(designs)*2}")
    print(OUT / "sheet.png")


if __name__ == "__main__":
    main()
