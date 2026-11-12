"""Hanging cloth banners (tarematsu): 16 images 256x1024, typeset, OFL fonts.

Cloth look: soft vertical folds, stitched hem, top rod and bottom weight bar, light wear.
Output: assets_source/textures/signs/banner/NN_<id>_v01.png (+ .prompt.txt)
Usage: python3 scripts/signs/brand_banners.py [outdir]
"""
import math
import sys
from pathlib import Path
from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).parent))
import brand_signs as B  # noqa: E402
from brand_signs import F, S, put, vstack, weather  # noqa: E402

ROOT = B.ROOT
W, H = 256 * S, 1024 * S


def col(h):
    return tuple(int(h[i:i + 2], 16) for i in (0, 2, 4))


# text, optional small tag, bg, text colour, accent, font
BANNERS = [
    ("新装開店", "祝", "d6201f", "ffffff", "ffd400", "Dela Gothic One"),
    ("大感謝祭", "", "d6201f", "ffe14a", "ffffff", "Reggae One"),
    ("入居者募集中", "", "1f8a4c", "ffffff", "ffe14a", "Zen Maru Gothic"),
    ("全品半額", "", "ffd400", "d6201f", "d6201f", "Dela Gothic One"),
    ("開店", "祝", "f6f2e8", "c4161c", "c4161c", "Shippori Mincho B1"),
    ("春の大売出し", "", "f08aa8", "ffffff", "fff2a8", "Mochiy Pop One"),
    ("本日限定", "", "16161a", "ffd400", "ffd400", "Rampart One"),
    ("創業五十年", "祝", "1c2a5a", "f0d58a", "f0d58a", "Yuji Syuku"),
    ("テナント募集", "", "1d5fb0", "ffffff", "ffd84a", "Zen Kaku Gothic New"),
    ("火気使用中", "", "d6201f", "ffffff", "ffffff", "Dela Gothic One"),
    ("営業中", "", "1d5fb0", "ffffff", "ffffff", "Reggae One"),
    ("空室あり", "", "f08a1e", "ffffff", "ffffff", "Zen Maru Gothic"),
    ("合格", "祝", "d6201f", "ffffff", "ffd400", "Yuji Boku"),
    ("夏の大セール", "", "10a4d8", "ffffff", "ffe14a", "Mochiy Pop One"),
    ("新メニュー", "", "8a1c24", "f4e8c8", "f0c870", "Shippori Mincho"),
    ("ご来店感謝", "", "6a3fb0", "ffffff", "ffe14a", "Hachi Maru Pop"),
]


def banner(item):
    text, tag, bg, tx, ac, font = item
    bg, tx, ac = col(bg), col(tx), col(ac)
    img = Image.new("RGBA", (W, H), bg + (255,))
    d = ImageDraw.Draw(img)
    # tapered margin + hem stitching
    m = 10 * S
    d.rectangle([m, m, W - m, H - m], outline=ac, width=3 * S)
    top = 0.075
    if tag:
        r = int(W * .24)
        cy = int(H * .105)
        d.ellipse([W // 2 - r, cy - r, W // 2 + r, cy + r], fill=ac)
        put(img, tag, F(font, int(r * 1.35)), W / 2, cy, bg)
        top = .105 + .06
    thin = font in ("Zen Maru Gothic", "Zen Kaku Gothic New", "Shippori Mincho", "Hachi Maru Pop")
    vstack(img, text, font, W / 2, H * (top + .04), H * .93, W * .66, tx, stroke=(3 * S if thin else 0))
    # rod at top, weight bar at bottom (drawn over cloth)
    d.rectangle([0, 0, W, int(H * .035)], fill=(54, 40, 28))
    d.rectangle([0, int(H * .02), W, int(H * .035)], fill=(86, 66, 48))
    d.rectangle([0, int(H * .965), W, H], fill=(54, 40, 28))
    return img


def cloth(img, seed):
    """Soft vertical folds and slight sag: multiply by a low-frequency stripe pattern."""
    w, h = img.size
    px = img.load()
    ph = (seed * 0.7) % 6.28
    for y in range(h):
        for x in range(w):
            f = 1.0 + 0.055 * math.sin(x / w * 6.28 * 3.0 + ph + y / h * 1.5) + 0.025 * math.sin(x / w * 6.28 * 7.0 - ph)
            sag = 1.0 - 0.10 * (y / h) ** 3
            r, g, b = px[x, y][:3]
            px[x, y] = (min(255, int(r * f * sag)), min(255, int(g * f * sag)), min(255, int(b * f * sag)))
    return img


def main():
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else ROOT / "assets_source/textures/signs/banner"
    out.mkdir(parents=True, exist_ok=True)
    for p in list(out.glob("*_v01.png")) + list(out.glob("*_v01.prompt.txt")):
        p.unlink()
    sheet = Image.new("RGB", (16 * 266 + 10, 1034), (200, 200, 200))
    for i, item in enumerate(BANNERS):
        big = banner(item)
        small = big.resize((256, 1024), Image.LANCZOS).convert("RGB")
        small = weather(cloth(small, i), 500 + i)
        p = out / f"{i:02d}_banner{i:02d}_v01.png"
        small.save(p)
        p.with_name(p.stem + ".prompt.txt").write_text(
            f"typeset hanging banner (tarematsu); text '{item[0]}'; font {item[5]}; OFL; fictional/generic wording\n", encoding="utf-8")
        sheet.paste(small, (10 + i * 266, 10))
    sheet.save(ROOT / "out/banner_sheet.png")
    print("banners", len(BANNERS))


if __name__ == "__main__":
    main()
