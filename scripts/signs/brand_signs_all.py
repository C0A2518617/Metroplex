"""All fictional brands for the night sign atlas (typeset, flat, OFL fonts).

28 brands -> wall_h (28), vertical (28); top_logo (12 big brands, dark ground); station_big (4).
The first 5 brands have hand-made layouts in brand_signs.py; the rest use one of six layouts below,
each with its own typeface/colours/emblem. Output replaces assets_source/textures/signs/{wall_h,vertical,top_logo,station_big}.
Usage: python3 scripts/signs/brand_signs_all.py [--out DIR]
"""
import math
import sys
from pathlib import Path
from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).parent))
import brand_signs as B  # noqa: E402
from brand_signs import F, S, fit_font, put, vstack, new, flower, weather  # noqa: E402

ROOT = B.ROOT
W_, H_ = 1024 * S, 256 * S


def col(h):
    h = h.lstrip("#")
    return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))


def emblem(d, kind, cx, cy, r, fg, bg):
    if kind == "star":
        pts = []
        for k in range(10):
            a = -math.pi / 2 + k * math.pi / 5
            rr = r if k % 2 == 0 else r * .45
            pts.append((cx + math.cos(a) * rr, cy + math.sin(a) * rr))
        d.polygon(pts, fill=fg)
    elif kind == "leaf":
        d.ellipse([cx - r, cy - r * .55, cx + r, cy + r * .55], fill=fg)
        d.line([(cx - r, cy + r * .55), (cx + r * .7, cy - r * .35)], fill=bg, width=max(3, int(r * .12)))
    elif kind == "diamond":
        d.polygon([(cx, cy - r), (cx + r * .8, cy), (cx, cy + r), (cx - r * .8, cy)], fill=fg)
    elif kind == "ring":
        d.ellipse([cx - r, cy - r, cx + r, cy + r], outline=fg, width=max(4, int(r * .22)))
        d.ellipse([cx - r * .3, cy - r * .3, cx + r * .3, cy + r * .3], fill=fg)
    elif kind == "wave":
        d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=fg)
        for k in (-1, 0, 1):
            d.arc([cx - r * .7, cy + k * r * .38 - r * .2, cx + r * .7, cy + k * r * .38 + r * .5], 200, 340, fill=bg, width=max(3, int(r * .1)))
    elif kind == "flower":
        flower(d, cx, cy, r, fg, bg)
    else:  # disc
        d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=fg)


# name, sub, bg, text, accent, font, layout, emblem, emblem char
G = [
    ("カフェ こもれび", "コーヒー・手作りケーキ", "f3e9d8", "5a3a22", "b86a2e", "Kiwi Maru", "emblem", "leaf", ""),
    ("ミライ書店", "本・雑誌・文具", "1d3a6e", "ffffff", "f2c230", "Zen Antique", "plate", "diamond", ""),
    ("ナガレ楽器", "ギター・ピアノ・音楽教室", "5a2a8c", "ffe45c", "ff6a9a", "RocknRoll One", "slant", "star", ""),
    ("なごみ整体", "肩こり・腰痛・骨盤矯正", "eef4e4", "2e6b3a", "8ab86a", "Klee One", "tab", "leaf", "和"),
    ("虹色マート", "毎日がお買い得", "ff8a1e", "ffffff", "ffe14a", "Mochiy Pop One", "stripe", "wave", ""),
    ("おとく市場", "食品・日用品 激安", "ffd400", "d6201f", "d6201f", "Dela Gothic One", "slant", "star", ""),
    ("スマイル不動産", "賃貸・売買・管理", "ff7a1a", "ffffff", "ffffff", "Zen Maru Gothic", "plate", "disc", "笑"),
    ("つばさスポーツ", "ランニング・サッカー・テニス", "0b4fb3", "ffffff", "ff7a1a", "Reggae One", "slant", "wave", ""),
    ("銀河パチンコ", "新台入替 本日", "15131a", "ffd266", "d6201f", "Rampart One", "neon", "star", ""),
    ("ゲームタワー", "アーケード・プライズ", "1b1140", "5ef2ff", "ff4fd8", "DotGothic16", "neon", "diamond", ""),
    ("星の学習塾", "小・中・高 個別指導", "164a9c", "ffffff", "ffd84a", "Zen Maru Gothic", "tab", "star", "星"),
    ("海風すし", "回転寿司・持ち帰り", "10294d", "ffffff", "e8472f", "Yuji Boku", "tab", "wave", "寿"),
    ("焼肉ほむら", "和牛・ホルモン", "1a1414", "ff5a3a", "ffd266", "Shippori Mincho B1", "neon", "ring", ""),
    ("みどりの花店", "花束・アレンジ・観葉植物", "f6fbf2", "2f8f4a", "f06292", "Hachi Maru Pop", "emblem", "flower", ""),
    ("モモカラ", "カラオケ・パーティルーム", "ff4f9a", "ffffff", "ffe14a", "Mochiy Pop One", "stripe", "star", ""),
    ("ホテル月灯", "ご休憩・ご宿泊", "14110f", "e8c872", "e8c872", "Shippori Mincho", "plate", "ring", ""),
    ("あさひ未来銀行", "ATM・住宅ローン", "0e7a4e", "ffffff", "ffd84a", "Zen Kaku Gothic New", "plate", "disc", "朝"),
    ("たこ焼きまつり", "焼きたて・ふわとろ", "d6201f", "ffe14a", "ffffff", "Potta One", "stripe", "disc", "祭"),
    ("夢色グッズ", "アニメ・ゲームグッズ", "7c5cff", "ffffff", "5ef2ff", "New Tegomin", "stripe", "star", ""),
    ("そば処 雪見", "手打ちそば・天ぷら", "1f2a4a", "f3efe2", "e8c872", "Yuji Syuku", "tab", "ring", "蕎"),
    ("ひだまり動物病院", "犬・猫・小動物", "e8f5e4", "2f7d46", "ff9a3c", "Kiwi Maru", "emblem", "ring", ""),
    ("クリーニング ましろ", "ワイシャツ・当日仕上げ", "f4f9ff", "1d6fb8", "1d6fb8", "Zen Maru Gothic", "plate", "wave", ""),
    ("ネットカフェ ルーム7", "個室・シャワー・漫画", "101418", "b6ff3c", "b6ff3c", "Train One", "neon", "diamond", ""),
]
GEN = G


def ink_on(c):
    lum = 0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2]
    return (34, 26, 26) if lum > 150 else (255, 255, 255)


def style(b):
    name, sub, bg, tx, ac, font, lay, emb, ch = b
    return name, sub, col(bg), col(tx), col(ac), font, lay, emb, ch


def gwall(b, W, H):
    name, sub, bg, tx, ac, font, lay, emb, ch = style(b)
    img, d = new(W, H, bg, tuple(max(0, c - 60) for c in bg))
    short = name.replace(" ", "")
    if lay == "plate":
        d.rectangle([12 * S, 12 * S, W - 12 * S, H - 12 * S], outline=ac, width=3 * S)
        f = fit_font(short, font, W * .80, H * .48)
        put(img, short, f, W / 2, H * .42, tx)
        f2 = fit_font(sub, "Zen Kaku Gothic New", W * .6, H * .13, wght=700)
        put(img, sub, f2, W / 2, H * .80, tx)
    elif lay == "emblem":
        emblem(d, emb, int(H * .42), H // 2, int(H * .26), ac, bg)
        f = fit_font(short, font, W * .66, H * .46)
        put(img, short, f, W * .26 + W * .66 / 2 - 8 * S, H * .42, tx)
        f2 = fit_font(sub, "Zen Maru Gothic", W * .6, H * .12)
        put(img, sub, f2, W * .26 + W * .66 / 2 - 8 * S, H * .80, tx)
    elif lay == "tab":
        d.rectangle([9 * S, 9 * S, int(W * .20), H - 9 * S], fill=ac)
        put(img, ch or short[0], F("Reggae One" if not ch else font, int(H * .52)), int(W * .105), H // 2, bg)
        f = fit_font(short, font, W * .72, H * .50)
        put(img, short, f, W * .21 + W * .76 / 2, H * .42, tx)
        f2 = fit_font(sub, "Zen Kaku Gothic New", W * .66, H * .12, wght=700)
        put(img, sub, f2, W * .21 + W * .76 / 2, H * .80, tx)
    elif lay == "stripe":
        d.rectangle([9 * S, int(H * .70), W - 9 * S, H - 9 * S], fill=ac)
        f = fit_font(short, font, W * .86, H * .50)
        put(img, short, f, W / 2, H * .36, tx, stroke=2 * S, stroke_fill=tuple(max(0, c - 90) for c in bg))
        f2 = fit_font(sub, "Zen Maru Gothic", W * .6, H * .12)
        put(img, sub, f2, W / 2, H * .85, ink_on(ac))
    elif lay == "slant":
        f = fit_font(short, font, W * .84, H * .62)
        put(img, short, f, W * .52 + 5 * S, H * .44 + 5 * S, tuple(max(0, c - 110) for c in bg), shear=-.16)
        put(img, short, f, W * .52, H * .44, tx, shear=-.16)
        f2 = fit_font(sub, "Zen Maru Gothic", W * .6, H * .12)
        put(img, sub, f2, W / 2, H * .88, ink_on(bg))
    else:  # neon: dark ground, outlined glowing-style text (flat, no bloom baked in)
        f = fit_font(short, font, W * .84, H * .56, stroke=2 * S)
        put(img, short, f, W / 2, H * .44, tx, stroke=3 * S, stroke_fill=ac)
        d.line([(30 * S, H * .80), (W - 30 * S, H * .80)], fill=ac, width=3 * S)
        f2 = fit_font(sub, "Zen Kaku Gothic New", W * .6, H * .11, wght=700)
        put(img, sub, f2, W / 2, H * .90, tx)
    return img


def gvert(b, W, H):
    name, sub, bg, tx, ac, font, lay, emb, ch = style(b)
    img, d = new(W, H, bg, tuple(max(0, c - 60) for c in bg))
    short = name.replace(" ", "")
    top = 0.06
    if lay in ("emblem", "plate", "neon"):
        emblem(d, emb, W // 2, int(W * .56), int(W * .26), ac, bg)
        top = 0.22
    elif lay in ("tab", "stripe"):
        d.rectangle([9 * S, 9 * S, W - 9 * S, int(H * .15)], fill=ac)
        put(img, ch or short[0], F("Reggae One" if not ch else font, int(W * .52)), W / 2, int(H * .08), bg)
        top = 0.17
    vstack(img, short, font, W / 2, H * top, H * .86, W * .70, tx,
           stroke=(2 * S if lay == "neon" else 0))
    if lay != "slant":
        d.rectangle([9 * S, int(H * .88), W - 9 * S, H - 9 * S], fill=ac)
    vstack(img, sub.split("・")[0][:2], "Zen Kaku Gothic New", W / 2, H * .885, H * .975, W * .46,
           ink_on(ac), wght=700, stroke=1 * S)
    return img


def logo(b, W, H):
    """top_logo: big brand-colour wordmark on a near-black ground (night rooftop logo)."""
    name, sub, bg, tx, ac, font, lay, emb, ch = style(b)
    img, d = new(W, H, (14, 14, 18), (60, 60, 70), rw=5)
    short = name.replace(" ", "")
    bright = tx if sum(tx) > 330 else ac
    f = fit_font(short, font, W * .88, H * .68, stroke=1 * S)
    put(img, short, f, W / 2, H * .50, bright, stroke=1 * S, stroke_fill=bright)
    return img


STATIONS = [("みなと中央駅", "MINATO CHUO", "1b3d7a"), ("あかね百貨店", "AKANE DEPARTMENT", "9c1b2e"),
            ("さくら町駅", "SAKURAMACHI", "1f6b4a"), ("そらの森ビル", "SORA NO MORI", "30406a")]


def station(i, W, H):
    name, en, c = STATIONS[i]
    img, d = new(W, H, col(c), (255, 255, 255), rw=6)
    d.rectangle([0, 0, W, 14 * S], fill=(255, 255, 255))
    d.rectangle([0, H - 14 * S, W, H], fill=(255, 255, 255))
    f = fit_font(name, "Zen Kaku Gothic New", W * .70, H * .46, wght=900)
    put(img, name, f, W * .55, H * .44, (255, 255, 255), stroke=2 * S, stroke_fill=(255, 255, 255))
    f2 = fit_font(en, "Oswald", W * .5, H * .14, wght=500)
    put(img, en, f2, W * .55, H * .76, (230, 235, 245))
    d.ellipse([int(W * .07), int(H * .22), int(W * .07) + int(H * .56), int(H * .22) + int(H * .56)], fill=(255, 255, 255))
    put(img, name[0], F("Zen Kaku Gothic New", int(H * .40), 900), int(W * .07) + int(H * .28), H // 2, col(c))
    return img


def main():
    out = Path(sys.argv[sys.argv.index("--out") + 1]) if "--out" in sys.argv else ROOT / "assets_source/textures/signs"
    brands = []  # (id, wall_fn, vert_fn, logo_fn_or_None)
    for i, (bid, wf, vf) in enumerate(B.BRANDS):
        brands.append((bid, wf, vf, None))
    for j, g in enumerate(G):
        brands.append((f"g{j:02d}", (lambda W, H, g=g: gwall(g, W, H)), (lambda W, H, g=g: gvert(g, W, H)), g))
    assert len(brands) == 28, len(brands)
    for kind in ("wall_h", "vertical", "top_logo", "station_big"):
        d = out / kind
        d.mkdir(parents=True, exist_ok=True)
        for p in list(d.glob("*_v01.png")) + list(d.glob("*_v01.prompt.txt")):
            p.unlink()

    def save(kind, name, img, note):
        p = out / kind / f"{name}_v01.png"
        img.save(p)
        p.with_suffix("").with_suffix(".prompt.txt").write_text(note, encoding="utf-8")

    for i, (bid, wf, vf, g) in enumerate(brands):
        label = f"{i:02d}_{bid}"
        note = f"typeset by scripts/signs/brand_signs_all.py; brand {bid}; fictional; OFL fonts (assets_source/fonts/signs)\n"
        save("wall_h", label, B.render(wf, (1024, 256), 100 + i), note)
        save("vertical", label, B.render(vf, (256, 1024), 200 + i), note)
    # top_logo: 12 brands with a generic spec (dark ground logos)
    big = [b for b in brands if b[3] is not None][:12]
    for i, (bid, wf, vf, g) in enumerate(big):
        save("top_logo", f"{i:02d}_{bid}", B.render(lambda W, H, g=g: logo(g, W, H), (1024, 256), 300 + i),
             f"typeset top logo; brand {bid}; fictional\n")
    for i in range(4):
        save("station_big", f"{i:02d}_station{i}", B.render(lambda W, H, i=i: station(i, W, H), (1024, 256), 400 + i),
             "typeset station/department sign; fictional names\n")
    sheet = Image.new("RGB", (1024 * 2 + 30, 266 * 14 + 10), (200, 200, 200))
    for i, (bid, wf, vf, g) in enumerate(brands):
        im = Image.open(out / "wall_h" / f"{i:02d}_{bid}_v01.png")
        sheet.paste(im, (10 + (i % 2) * 1034, 10 + (i // 2) * 266))
    sheet.save(ROOT / "out/brand_wall_sheet.png")
    sv = Image.new("RGB", (266 * 14 + 10, 1034 * 2), (200, 200, 200))
    for i, (bid, wf, vf, g) in enumerate(brands):
        im = Image.open(out / "vertical" / f"{i:02d}_{bid}_v01.png")
        sv.paste(im, (10 + (i % 14) * 266, 10 + (i // 14) * 1034))
    sv.save(ROOT / "out/brand_vert_sheet.png")
    print("brands", len(brands))


if __name__ == "__main__":
    main()
