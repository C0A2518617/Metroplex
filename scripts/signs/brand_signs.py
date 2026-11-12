"""Typeset fictional brand signs v2 (flat designed logos, one distinct layout per brand).

Fonts: assets_source/fonts/signs (OFL, see fetch_fonts.py). Each brand = one logo/colour/typeface,
reused across sign shapes:
  <brand>_wall_v02.png      1024x256 (4:1)
  <brand>_vertical_v02.png   256x1024 (1:4)
Drawn at 2x and reduced uniformly (no stretching). Usage: python3 scripts/signs/brand_signs.py [outdir]
"""
import math
import random
import sys
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[2]
FD = ROOT / "assets_source/fonts/signs"
S = 2


def F(name, size, wght=None):
    d = name.lower().replace(" ", "")
    for p in (FD / d).glob("*.ttf"):
        f = ImageFont.truetype(str(p), size)
        if wght is not None:
            try:
                f.set_variation_by_axes([wght])
            except Exception:
                pass
        return f
    raise FileNotFoundError(name)


def bbox(text, f, stroke=0):
    im = ImageDraw.Draw(Image.new("L", (4, 4)))
    return im.textbbox((0, 0), text, font=f, stroke_width=stroke)


def fit_font(text, name, max_w, max_h, wght=None, stroke=0):
    lo, hi, best = 8, 1200, 8
    while lo <= hi:
        m = (lo + hi) // 2
        l, t, r, b = bbox(text, F(name, m, wght), stroke)
        if r - l <= max_w and b - t <= max_h:
            best, lo = m, m + 1
        else:
            hi = m - 1
    return F(name, best, wght)


def put(img, text, f, cx, cy, fill, stroke=0, stroke_fill=None, shear=0.0):
    """Draw text centred at cx,cy on a layer; optional shear (italic slant)."""
    l, t, r, b = bbox(text, f, stroke)
    w, h = r - l + 8, b - t + 8
    pad = int(abs(shear) * h) + 8
    layer = Image.new("RGBA", (w + pad * 2, h), (0, 0, 0, 0))
    ImageDraw.Draw(layer).text((pad + 4 - l, 4 - t), text, font=f, fill=fill,
                               stroke_width=stroke, stroke_fill=stroke_fill)
    if shear:
        layer = layer.transform(layer.size, Image.AFFINE, (1, shear, -shear * h / 2, 0, 1, 0), Image.BICUBIC)
    img.alpha_composite(layer, (int(cx - layer.width / 2), int(cy - layer.height / 2)))


def vstack(img, text, name, cx, top, bottom, max_w, fill, wght=None, stroke=0):
    text = text.replace("ー", "丨")
    n = len(text)
    step = (bottom - top) / n
    f = F(name, int(min(step * 0.94, max_w)), wght)
    for i, ch in enumerate(text):
        put(img, ch, f, cx, top + step * (i + .5), fill, stroke, fill if stroke else None)


def new(W, H, bg, rim, rw=7):
    img = Image.new("RGBA", (W, H), bg + (255,))
    ImageDraw.Draw(img).rectangle([0, 0, W - 1, H - 1], outline=rim, width=rw * S)
    return img, ImageDraw.Draw(img)


def flower(d, cx, cy, r, petal, centre):
    for k in range(5):
        a = -math.pi / 2 + k * 2 * math.pi / 5
        px, py = cx + math.cos(a) * r * .52, cy + math.sin(a) * r * .52
        d.ellipse([px - r * .44, py - r * .44, px + r * .44, py + r * .44], fill=petal)
    d.ellipse([cx - r * .22, cy - r * .22, cx + r * .22, cy + r * .22], fill=centre)


# ------------------------------------------------------------------ brands
YEL = (255, 214, 0)
RED = (214, 32, 31)
CREAM = (246, 238, 214)


def hikari_wall(W, H):
    img, d = new(W, H, RED, (120, 14, 14))
    f = fit_font("ヒカリ電機", "Dela Gothic One", W * .84, H * .66)
    put(img, "ヒカリ電機", f, W * .52 + 6 * S, H * .46 + 6 * S, (110, 12, 12), shear=-.16)
    put(img, "ヒカリ電機", f, W * .52, H * .46, YEL, shear=-.16)
    for k in range(3):
        x = 38 * S + k * 20 * S
        d.polygon([(x, H - 36 * S), (x + 12 * S, H - 36 * S), (x + 28 * S, H - 14 * S), (x + 16 * S, H - 14 * S)], fill=YEL)
    return img


def hikari_vert(W, H):
    img, d = new(W, H, RED, (120, 14, 14))
    vstack(img, "ヒカリ電機", "Dela Gothic One", W / 2, H * .06, H * .80, W * .74, YEL)
    for k in range(3):
        y = H * .86 + k * 22 * S
        d.polygon([(W * .28, y + 14 * S), (W * .28 + 14 * S, y), (W * .72 + 14 * S, y), (W * .72, y + 14 * S)], fill=YEL)
    return img


PW = (248, 248, 244)
PG = (24, 130, 74)
PP = (238, 120, 160)


def sakura_wall(W, H):
    img, d = new(W, H, PW, (150, 150, 146))
    d.rectangle([12 * S, H - 46 * S, W - 12 * S, H - 14 * S], fill=(28, 150, 84))
    flower(d, int(H * .40), int(H * .38), int(H * .24), PP, PW)
    f = fit_font("さくら薬局", "Zen Maru Gothic", W * .60, H * .48, stroke=5 * S)
    put(img, "さくら薬局", f, W * .30 + (W * .62) / 2, H * .36, PG, stroke=5 * S, stroke_fill=PG)
    f2 = fit_font("処方せん受付　お薬相談", "Zen Maru Gothic", W * .6, H * .10, wght=700)
    put(img, "処方せん受付　お薬相談", f2, W * .5, H - 30 * S, (255, 255, 255))
    return img


def sakura_vert(W, H):
    img, d = new(W, H, PW, (150, 150, 146))
    flower(d, W // 2, int(W * .56), int(W * .26), PP, PW)
    d.rectangle([14 * S, H * .80, W - 14 * S, H - 14 * S], fill=(28, 150, 84))
    vstack(img, "さくら", "Zen Maru Gothic", W / 2, H * .22, H * .52, W * .62, PG, stroke=4 * S)
    vstack(img, "薬局", "Zen Maru Gothic", W / 2, H * .53, H * .76, W * .62, PG, stroke=4 * S)
    vstack(img, "処方せん", "Zen Maru Gothic", W / 2, H * .815, H * .975, W * .30, (255, 255, 255), stroke=1 * S)
    return img


NAVY = (30, 36, 70)
PAPER = (246, 240, 224)


def tsuki_wall(W, H):
    img, d = new(W, H, NAVY, (14, 16, 34))
    lx, ly, lw, lh = int(W * .90), int(H * .50), int(H * .30), int(H * .46)
    d.rectangle([lx - lw // 4, ly - lh // 2 - 8 * S, lx + lw // 4, ly - lh // 2], fill=(20, 20, 20))
    d.ellipse([lx - lw // 2, ly - lh // 2, lx + lw // 2, ly + lh // 2], fill=(206, 40, 36))
    for k in (-1, 0, 1):
        d.line([(lx - lw // 2 + 6 * S, ly + k * lh // 5), (lx + lw // 2 - 6 * S, ly + k * lh // 5)], fill=(150, 24, 22), width=3 * S)
    d.rectangle([lx - lw // 4, ly + lh // 2, lx + lw // 4, ly + lh // 2 + 8 * S], fill=(20, 20, 20))
    f = fit_font("月あかり", "Yuji Syuku", W * .56, H * .66)
    put(img, "月あかり", f, W * .45, H * .46, PAPER)
    f1 = fit_font("居酒屋", "Shippori Mincho", W * .16, H * .20, wght=700)
    put(img, "居酒屋", f1, W * .10, H * .22, (230, 190, 90))
    f2 = fit_font("旬の小皿　地酒", "Shippori Mincho", W * .40, H * .12, wght=600)
    put(img, "旬の小皿　地酒", f2, W * .45, H * .86, (200, 196, 180))
    return img


def tsuki_vert(W, H):
    img, d = new(W, H, NAVY, (14, 16, 34))
    sx, sy, s = W // 2, int(H * .12), int(W * .46)
    d.rounded_rectangle([sx - s // 2, sy - s // 2, sx + s // 2, sy + s // 2], 10, fill=(206, 40, 36))
    put(img, "酒", F("Yuji Boku", int(s * .78)), sx, sy, PAPER)
    vstack(img, "月あかり", "Yuji Syuku", W / 2, H * .24, H * .78, W * .70, PAPER)
    vstack(img, "旬の小皿", "Shippori Mincho", W / 2, H * .80, H * .97, W * .30, (200, 196, 180), wght=600)
    return img


INK = (24, 22, 22)
TRED = (200, 28, 28)


def tenku_wall(W, H):
    img, d = new(W, H, CREAM, INK, rw=9)
    band = 56 * S
    d.rectangle([9 * S, H - band, W - 9 * S, H - 9 * S], fill=TRED)
    d.rectangle([9 * S, 9 * S, int(W * .20), H - band], fill=TRED)
    put(img, "麺", F("Reggae One", int(H * .50)), int(W * .10), (H - band) * .5 + 4 * S, CREAM)
    f = fit_font("屋天空", "Reggae One", W * .66, H * .60)
    put(img, "屋天空", f, W * .24 + (W * .66) / 2, (H - band) * .5, INK)
    f2 = fit_font("らあめん　餃子　半チャーハン", "Zen Kaku Gothic New", W * .70, H * .13, wght=700)
    put(img, "らあめん　餃子　半チャーハン", f2, W * .5, H - 32 * S, CREAM)
    return img


def tenku_vert(W, H):
    img, d = new(W, H, CREAM, INK, rw=9)
    d.rectangle([9 * S, 9 * S, W - 9 * S, int(H * .17)], fill=TRED)
    put(img, "麺", F("Reggae One", int(W * .56)), W / 2, int(H * .09), CREAM)
    vstack(img, "屋天空", "Reggae One", W / 2, H * .19, H * .80, W * .74, INK)
    d.rectangle([9 * S, int(H * .83), W - 9 * S, H - 9 * S], fill=TRED)
    vstack(img, "らあめん", "Zen Kaku Gothic New", W / 2, H * .845, H * .975, W * .34, CREAM, wght=700)
    return img


SKY = (0, 160, 224)


def sora_wall(W, H):
    img, d = new(W, H, SKY, (0, 96, 150))
    f = fit_font("ソラモバイル", "Mochiy Pop P One", W * .86, H * .44)
    put(img, "ソラモバイル", f, W * .5, H * .50, (255, 255, 255))
    d.arc([int(W * .07), int(H * .00), int(W * .47), int(H * .46)], 205, 335, fill=(255, 255, 255), width=int(H * .045))
    d.ellipse([int(W * .40), int(H * .13), int(W * .40) + int(H * .09), int(H * .13) + int(H * .09)], fill=(255, 226, 60))
    f2 = fit_font("スマホ・格安SIM　申込受付中", "Zen Maru Gothic", W * .5, H * .10, wght=700)
    put(img, "スマホ・格安SIM　申込受付中", f2, W * .5, H * .88, (214, 240, 252))
    return img


def sora_vert(W, H):
    img, d = new(W, H, SKY, (0, 96, 150))
    d.arc([int(W * .14), int(H * .03), int(W * .86), int(H * .17)], 200, 340, fill=(255, 255, 255), width=int(W * .05))
    d.ellipse([int(W * .70), int(H * .045), int(W * .70) + int(W * .12), int(H * .045) + int(W * .12)], fill=(255, 226, 60))
    vstack(img, "ソラモバイル", "Mochiy Pop P One", W / 2, H * .20, H * .90, W * .74, (255, 255, 255))
    return img


BRANDS = [("hikari_denki", hikari_wall, hikari_vert), ("sakura_yakkyoku", sakura_wall, sakura_vert),
          ("tsukiakari", tsuki_wall, tsuki_vert), ("men_tenku", tenku_wall, tenku_vert),
          ("sora_mobile", sora_wall, sora_vert)]


def weather(img, seed):
    """Subtle real-sign wear: mottling, edge grime, lower-edge dirt, faint rain streaks. Deterministic."""
    rnd = random.Random(seed)
    w, h = img.size
    noise = Image.effect_noise((w, h), 38).convert("L").resize((w // 3 + 1, h // 3 + 1), Image.BILINEAR).resize((w, h), Image.BILINEAR)
    px = img.load(); nz = noise.load()
    for y in range(h):
        dirt = max(0.0, (y / h - 0.62)) * 0.20
        for x in range(w):
            edge = min(x, w - 1 - x, y, h - 1 - y) / max(w, h)
            k = 1.0 + (nz[x, y] - 128) / 128.0 * 0.05 - dirt - max(0.0, 0.012 - edge) * 6.0
            r, g, b = px[x, y][:3]
            px[x, y] = (max(0, min(255, int(r * k))), max(0, min(255, int(g * k))), max(0, min(255, int(b * k))))
    dr = ImageDraw.Draw(img, "RGBA")
    for _ in range(max(2, w // 220)):
        x = rnd.randrange(w); y0 = rnd.randrange(0, h // 2); L = rnd.randrange(h // 4, h // 2)
        dr.line([(x, y0), (x + rnd.randrange(-2, 3), y0 + L)], fill=(0, 0, 0, 14), width=max(1, w // 300))
    return img


def render(fn, size, seed):
    big = fn(size[0] * S, size[1] * S)
    small = big.resize(size, Image.LANCZOS).convert("RGB")
    return weather(small, seed)


def main():
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "assets_source/textures/signs/brand_pilot"
    out.mkdir(parents=True, exist_ok=True)
    sheet = Image.new("RGB", (1024 + 256 * 5 + 60, 1340), (200, 200, 200))
    for i, (bid, wf, vf) in enumerate(BRANDS):
        w = render(wf, (1024, 256), 11 + i)
        v = render(vf, (256, 1024), 31 + i)
        w.save(out / f"{bid}_wall_v02.png")
        v.save(out / f"{bid}_vertical_v02.png")
        sheet.paste(w, (10, 10 + i * 266))
        sheet.paste(v, (1024 + 30 + i * 266, 10))
    sheet.save(out / "brand_sheet_v02.png")
    print("wrote", out)


if __name__ == "__main__":
    main()
