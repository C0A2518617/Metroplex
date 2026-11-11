"""Typeset fictional brand signs (flat, designed logos; no AI image generation).

One brand = one logo, 2-3 colours, one typeface, reused across sign shapes:
  <brand>_wall_v01.png      1024x256 (4:1)  horizontal wall/roof sign
  <brand>_vertical_v01.png   256x1024 (1:4)  projecting vertical sign
Everything is drawn at 2x and reduced uniformly (no stretching).
Usage: python3 scripts/signs/brand_signs.py [outdir]
"""
import math
import sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

FONTS = Path("C:/Windows/Fonts")
ROOT = Path(__file__).resolve().parents[2]
NOTO_SANS = ROOT / "workplace/fonts/NotoSansJP-Variable.ttf"
NOTO_SERIF = FONTS / "NotoSerifJP-VF.ttf"
KYOKASHO = (FONTS / "UDDigiKyokashoN-B.ttc", 0)
BIZ_GOTHIC_B = (FONTS / "BIZ-UDGothicB.ttc", 0)
S = 2  # supersample


def font(spec, size, weight=None):
    if isinstance(spec, tuple):
        return ImageFont.truetype(str(spec[0]), size, index=spec[1])
    f = ImageFont.truetype(str(spec), size)
    if weight is not None:
        try:
            f.set_variation_by_axes([weight])
        except Exception:
            pass
    return f


def fit(draw, text, spec, weight, max_w, max_h, lo=8, hi=900):
    best = lo
    while lo <= hi:
        mid = (lo + hi) // 2
        f = font(spec, mid, weight)
        l, t, r, b = draw.textbbox((0, 0), text, font=f)
        if r - l <= max_w and b - t <= max_h:
            best, lo = mid, mid + 1
        else:
            hi = mid - 1
    return font(spec, best, weight)


def text_center(draw, cx, cy, text, f, fill):
    l, t, r, b = draw.textbbox((0, 0), text, font=f)
    draw.text((cx - (l + r) / 2, cy - (t + b) / 2), text, font=f, fill=fill)


def vertical_text(draw, cx, top, bottom, text, spec, weight, fill, max_w):
    text = text.replace("ー", "丨")
    n = len(text)
    step = (bottom - top) / n
    size = int(min(step * 0.92, max_w))
    f = font(spec, size, weight)
    for i, ch in enumerate(text):
        text_center(draw, cx, top + step * (i + .5), ch, f, fill)


def panel(img, fill, rim, rim_w=8, inner=None):
    d = ImageDraw.Draw(img)
    w, h = img.size
    d.rectangle([0, 0, w - 1, h - 1], fill=rim)
    d.rectangle([rim_w, rim_w, w - 1 - rim_w, h - 1 - rim_w], fill=fill)
    if inner:
        k = rim_w + 10
        d.rectangle([k, k, w - 1 - k, h - 1 - k], outline=inner, width=3)
    return d


# ---- marks (simple flat shapes) ------------------------------------------------
def mark_bolt(d, cx, cy, r, fg, bg):
    d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=fg)
    p = [(-.18, -.78), (.42, -.78), (.08, -.1), (.46, -.1), (-.34, .8), (-.02, .12), (-.4, .12)]
    d.polygon([(cx + x * r, cy + y * r) for x, y in p], fill=bg)


def mark_flower(d, cx, cy, r, fg, bg):
    for k in range(5):
        a = -math.pi / 2 + k * 2 * math.pi / 5
        px, py = cx + math.cos(a) * r * .52, cy + math.sin(a) * r * .52
        d.ellipse([px - r * .42, py - r * .42, px + r * .42, py + r * .42], fill=fg)
    d.ellipse([cx - r * .24, cy - r * .24, cx + r * .24, cy + r * .24], fill=bg)


def mark_moon(d, cx, cy, r, fg, bg):
    d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=fg)
    d.ellipse([cx - r * .45, cy - r * 1.05, cx + r * 1.4, cy + r * .8], fill=bg)


def mark_bowl(d, cx, cy, r, fg, bg):
    cy -= r * .30
    d.pieslice([cx - r, cy - r * .55, cx + r, cy + r * .95], 0, 180, fill=fg)
    d.rectangle([cx - r * .5, cy + r * .85, cx + r * .5, cy + r * .98], fill=fg)
    for k in (-1, 0, 1):
        x = cx + k * r * .45
        d.arc([x - r * .22, cy - r * 1.15, x + r * .22, cy - r * .20], 270, 90, fill=fg, width=max(3, int(r * .09)))


def mark_arc(d, cx, cy, r, fg, bg):
    d.ellipse([cx - r, cy - r, cx + r, cy + r], fill=fg)
    d.arc([cx - r * .7, cy - r * .3, cx + r * .7, cy + r * 1.1], 200, 340, fill=bg, width=max(4, int(r * .16)))
    d.ellipse([cx + r * .12, cy - r * .62, cx + r * .5, cy - r * .24], fill=bg)


BRANDS = [
    # id, name, sub, mark, spec(font), weight, colours
    dict(id="hikari_denki", name="ヒカリ電機", sub="家電・パソコン・携帯", mark=mark_bolt, spec=NOTO_SANS, wt=900,
         bg=(214, 32, 31), fg=(255, 214, 0), text=(255, 214, 0), rim=(120, 14, 14), inner=(255, 255, 255)),
    dict(id="sakura_yakkyoku", name="さくら薬局", sub="処方せん受付", mark=mark_flower, spec=NOTO_SANS, wt=800,
         bg=(28, 150, 84), fg=(255, 255, 255), text=(255, 255, 255), rim=(14, 90, 50), inner=(255, 255, 255)),
    dict(id="tsukiakari", name="居酒屋 月あかり", sub="旬の小皿・地酒", mark=mark_moon, spec=KYOKASHO, wt=None,
         bg=(26, 32, 64), fg=(255, 220, 110), text=(246, 240, 224), rim=(12, 14, 30), inner=(255, 220, 110)),
    dict(id="men_tenku", name="麺屋 天空", sub="らあめん・餃子", mark=mark_bowl, spec=BIZ_GOTHIC_B, wt=None,
         bg=(24, 22, 22), fg=(255, 200, 0), text=(255, 200, 0), rim=(200, 28, 28), inner=(200, 28, 28)),
    dict(id="sora_mobile", name="ソラモバイル", sub="スマホ・格安SIM", mark=mark_arc, spec=NOTO_SANS, wt=800,
         bg=(0, 160, 224), fg=(255, 255, 255), text=(255, 255, 255), rim=(0, 96, 150), inner=(255, 255, 255)),
]


def weather(img, seed):
    """Subtle real-sign wear: paint mottling, edge grime, lower-edge dirt. Deterministic."""
    import random
    rnd = random.Random(seed)
    w, h = img.size
    noise = Image.effect_noise((w, h), 38).convert("L")
    noise = noise.resize((w // 3 + 1, h // 3 + 1), Image.BILINEAR).resize((w, h), Image.BILINEAR)
    mott = Image.merge("RGB", (noise, noise, noise))
    out = Image.blend(img, Image.composite(img, mott, Image.new("L", (w, h), 255)), 0.0)
    px = out.load(); nz = noise.load()
    for y in range(h):
        dirt = max(0.0, (y / h - 0.62)) * 0.22 + max(0.0, 0.06 - y / h) * 0.2
        for x in range(w):
            edge = min(x, w - 1 - x, y, h - 1 - y) / max(w, h)
            e = max(0.0, 0.012 - edge) * 6.0
            k = 1.0 + (nz[x, y] - 128) / 128.0 * 0.05 - dirt - e
            r, g, bl = px[x, y]
            px[x, y] = (max(0, min(255, int(r * k))), max(0, min(255, int(g * k))), max(0, min(255, int(bl * k))))
    for _ in range(max(2, w // 220)):   # a few faint rain streaks
        x = rnd.randrange(w); y0 = rnd.randrange(0, h // 2); L = rnd.randrange(h // 4, h // 2)
        ImageDraw.Draw(out, "RGBA").line([(x, y0), (x + rnd.randrange(-2, 3), y0 + L)], fill=(0, 0, 0, 14), width=max(1, w // 300))
    return out


def wall(b):
    W, H = 1024 * S, 256 * S
    img = Image.new("RGB", (W, H))
    d = panel(img, b["bg"], b["rim"], rim_w=7 * S, inner=b["inner"])
    r = int(H * .30)
    cx_mark = int(H * .50)
    b["mark"](d, cx_mark, H // 2, r, b["fg"], b["bg"])
    left = cx_mark + r + 28 * S
    right = W - 34 * S
    f = fit(d, b["name"], b["spec"], b["wt"], right - left, int(H * .50))
    l, t, rr, bb = d.textbbox((0, 0), b["name"], font=f)
    d.text((left - l, int(H * .42) - (t + bb) / 2), b["name"], font=f, fill=b["text"])
    fs = fit(d, b["sub"], NOTO_SANS, 600, right - left, int(H * .17))
    l, t, rr, bb = d.textbbox((0, 0), b["sub"], font=fs)
    d.text((left - l, int(H * .80) - (t + bb) / 2), b["sub"], font=fs, fill=b["text"])
    return weather(img.resize((1024, 256), Image.LANCZOS), hash(b["id"]) & 0xFFFF)


def vertical(b):
    W, H = 256 * S, 1024 * S
    img = Image.new("RGB", (W, H))
    d = panel(img, b["bg"], b["rim"], rim_w=7 * S, inner=b["inner"])
    r = int(W * .30)
    b["mark"](d, W // 2, int(W * .50) + 14 * S, r, b["fg"], b["bg"])
    name = b["name"].replace(" ", "")
    vertical_text(d, W // 2, int(W * .98), int(H * .86), name, b["spec"], b["wt"], b["text"], W * .62)
    fs = fit(d, b["sub"].split("・")[0], NOTO_SANS, 600, W * .70, int(H * .05))
    text_center(d, W // 2, int(H * .93), b["sub"].split("・")[0], fs, b["text"])
    return weather(img.resize((256, 1024), Image.LANCZOS), (hash(b["id"]) >> 3) & 0xFFFF)


def main():
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "assets_source/textures/signs/brand_pilot"
    out.mkdir(parents=True, exist_ok=True)
    sheet = Image.new("RGB", (1024 + 256 * 5 + 60, 1340), (200, 200, 200))
    for i, b in enumerate(BRANDS):
        w, v = wall(b), vertical(b)
        w.save(out / f"{b['id']}_wall_v01.png")
        v.save(out / f"{b['id']}_vertical_v01.png")
        sheet.paste(w, (10, 10 + i * 266))
        sheet.paste(v, (1024 + 30 + i * 266, 10))
    sheet.save(out / "brand_sheet.png")
    print("wrote", out)


if __name__ == "__main__":
    main()
