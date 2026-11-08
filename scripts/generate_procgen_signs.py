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
from PIL import Image, ImageDraw, ImageFilter, ImageFont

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
    "outlined": ("#eee4cf", "#fff6d9", 760),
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
              outline=False, shadow=False, max_size=80, alternate=None):
    x, y, w, h = [v*SCALE for v in rect]
    stroke = 3*SCALE if outline else 0
    for size in range(max_size, 3, -1):
        face = font(size, weight)
        bounds = face.getbbox(text)
        tw = tracked_size(text, face, tracking)
        th = bounds[3]-bounds[1]
        if tw+2*stroke <= w-4*SCALE and th+2*stroke <= h-4*SCALE:
            break
    if align == "center":
        x += (w-tw)/2
    elif align == "right":
        x += w-tw
    y += (h-th)/2-bounds[1]
    selected = text.find(alternate[0]) if alternate else -1
    for i, char in enumerate(text):
        if shadow:
            draw.text((x+2*SCALE, y+2*SCALE), char, font=face, fill="#a19680")
        ink = alternate[1] if selected>=0 and selected<=i<selected+len(alternate[0]) else color
        draw.text((x, y), char, font=face, fill=ink,
                  stroke_width=stroke, stroke_fill="#54223b")
        x += face.getlength(char)+tracking*SCALE


def vertical(draw, text, rect, color, weight):
    x, y, w, h = rect
    size = min(w*.72, h/(len(text)+.65))
    step = min(size*1.12, h/(len(text)+.15))
    start = y+(h-step*len(text))/2
    for n, char in enumerate(text):
        # Rotate the actual font glyph clockwise, including corner/round
        # brackets and wave/prolonged sound marks. Do not rotate kana/kanji.
        if char in "ー－―〜～（）()［］[]｛｝{}「」『』〈〉《》【】":
            cell = max(4, int(size*SCALE))
            glyph = Image.new("L", (cell, cell))
            face = font(size*.84, weight)
            left, top, right, bottom = face.getbbox(char)
            ImageDraw.Draw(glyph).text(((cell-right+left)/2-left, (cell-bottom+top)/2-top),
                                      char, font=face, fill=255)
            glyph = glyph.rotate(-90, resample=Image.Resampling.BICUBIC)
            draw.bitmap(((x+(w-size)/2)*SCALE, (start+n*step)*SCALE), glyph, fill=color)
        else:
            lettering(draw, char, (x, start+n*step, w, size), weight, 0,
                      color, "center", max_size=int(size))


BADGES = {"たばこ": "煙", "くすり": "薬", "クリーニング": "洗", "コインランドリー": "洗",
          "居酒屋": "酒", "鮮魚": "魚", "精肉": "肉", "青果": "青", "不動産": "住",
          "学習塾": "学", "時計・眼鏡": "時", "自転車": "輪", "テナント募集": "貸", "汎用": "店"}
TEMPLATES = ("crest", "name-only", "two-colour", "trade-right", "dotted",
             "stacked", "fine-rule", "corner-tab")


def template_for(layout, index):
    if layout == "horizontal":
        # Explicit 酒 / 薬 shop emblems, without adjacent identical templates.
        return {0: "fine-rule", 1: "crest", 3: "crest"}.get(index,TEMPLATES[index % len(TEMPLATES)])
    if layout == "square":
        return ("roundel-shop","enamel-stack","letting-roundel","single-name")[index%4]
    return "roundel-top" if layout == "vertical" and index % 2 == 0 else layout


def render(shop, layout, index):
    text, trade, industry, style = shop
    w, h = {"horizontal": (512, 128), "vertical": (128, 512), "square": (256, 256)}[layout]
    bg, ink, weight = PALETTES[style]
    image = Image.new("RGB", (w*SCALE, h*SCALE), bg)
    draw = ImageDraw.Draw(image)
    text_layer = Image.new("RGBA", image.size)
    text_draw = ImageDraw.Draw(text_layer)
    dark_ground = style in ("navy-white", "red-white", "green-white", "tent")
    accent = "#f5ce83" if dark_ground else "#a24735"
    badge = BADGES.get(industry, industry[0])
    template = template_for(layout, index)
    def box(bounds, **kw):
        draw.rectangle(tuple(int(v*SCALE) for v in bounds), **kw)
    def line(points, fill=ink, width=1):
        draw.line(tuple((int(x*SCALE),int(y*SCALE)) for x,y in points), fill=fill, width=width*SCALE)
    def label(text, rect, weight=weight, tracking=1, color=ink, align="left", max_size=66, alternate=None):
        if style=="outlined" and max_size<=30:
            color="#54223b"
        lettering(text_draw, text, rect, weight, tracking, color, align,
                  style=="outlined" and max_size>30, style=="shadow", max_size, alternate)
    def roundel(x, y, diameter, glyph):
        draw.ellipse((x*SCALE,y*SCALE,(x+diameter)*SCALE,(y+diameter)*SCALE), fill=ink)
        draw.ellipse(((x+3)*SCALE,(y+3)*SCALE,(x+diameter-3)*SCALE,(y+diameter-3)*SCALE),
                     outline=bg, width=SCALE)
        lettering(text_draw,glyph,(x+7,y+5,diameter-14,diameter-10),850,0,bg,"center",max_size=int(diameter*.7))
    # Narrow edge bands, inset live area, small screws: manufactured graphics.
    edge = 6 if style == "enamel" else 3
    if style == "enamel":
        draw.rounded_rectangle((3*SCALE, 3*SCALE, (w-3)*SCALE, (h-3)*SCALE),
                               radius=12*SCALE, outline=ink, width=4*SCALE)
        draw.rounded_rectangle((9*SCALE,9*SCALE,(w-9)*SCALE,(h-9)*SCALE),
                               radius=8*SCALE, outline=ink, width=SCALE)
    elif style == "backlit":
        box((0,0,w,10),fill="#32675f")
        box((0,h-11,w,h),fill="#d79a3a")
    else:
        box((0, 0, w, edge), fill=ink)
        box((0, h-edge, w, h), fill=ink)
    if layout == "horizontal":
        if template == "crest":
            roundel(25,27,70,badge)
            label(text,(113,26,371,63),tracking=.8)
            label(trade,(114,93,364,19),400,1.5,max_size=16)
        elif template == "name-only":
            label(text,(27,27,458,74),tracking=3.1,align="center",max_size=72)
        elif template == "two-colour":
            token = industry if industry in text else badge if badge in text else text.split(" ")[0]
            label(text,(25,23,463,65),tracking=1.3,align="center",alternate=(token,accent))
            label(trade,(167,94,317,20),350,1.8,align="right",max_size=17)
        elif template == "trade-right":
            label(text,(31,21,452,66),tracking=2.5)
            line(((292,94),(481,94)),accent)
            label(trade,(207,98,274,19),450,1.2,align="right",max_size=16)
        elif template == "dotted":
            label(text,(27,28,458,65),tracking=1.4,align="center")
            for dot in range(35,482,9):
                draw.ellipse((dot*SCALE,106*SCALE,(dot+2)*SCALE,108*SCALE),fill=accent)
            label(trade,(28,10,450,18),350,2,align="center",max_size=15)
        elif template == "stacked":
            label(trade,(28,15,452,22),400,3,max_size=19)
            label(text,(28,42,452,64),tracking=2.0,align="right")
        elif template == "fine-rule":
            label(text,(30,23,452,68),tracking=2.1,align="center")
            line(((33,100),(165,100)),accent)
            line(((348,100),(479,100)),accent)
            label(trade,(173,93,167,22),450,1,align="center",max_size=15)
        else:
            box((25,18,91,43),fill=ink)
            lettering(text_draw,badge,(29,19,58,23),700,2,bg,"center",max_size=20)
            label(text,(28,47,456,62),tracking=1.4,align="right")
            label(trade,(106,18,378,23),350,1.7,max_size=18)
        if style == "enamel":
            label("TEL 000-000-00"+f"{index:02d}",(w-176,11,148,13),400,.2,align="right",max_size=9)
    elif layout == "vertical":
        if template == "roundel-top":
            roundel(35,20,58,badge)
            vertical(text_draw,text.replace(" ",""),(13,92,102,361),ink,weight)
        else:
            label(industry,(13,17,102,29),400,2,align="center",max_size=18)
            line(((25,54),(103,54)),accent)
            vertical(text_draw,text.replace(" ",""),(13,68,102,386),ink,weight)
        label("営業案内",(14,476,100,22),400,1,align="center",max_size=15)
    else:
        if template == "roundel-shop":
            label(trade,(23,22,210,28),400,1,align="center",max_size=20)
            roundel(97,65,62,badge)
            label(text,(23,145,210,46),tracking=1.0,align="center",max_size=35)
        elif template == "letting-roundel":
            label(trade,(23,19,210,25),400,1,align="center",max_size=20)
            roundel(102,52,52,badge)
            label("テナント",(23,115,210,43),tracking=3,align="center",max_size=38)
            label("募 集",(23,165,210,42),tracking=3,align="center",max_size=38)
        elif template == "single-name":
            line(((38,69),(218,69)),accent)
            label(text,(23,90,210,59),tracking=2,align="center",max_size=43)
            label(trade,(23,171,210,25),400,1,align="center",max_size=18)
        else:
            label(trade,(23,22,210,29),400,1,max_size=21)
            lines = [industry, text.split(" ")[-1].replace(industry, "")]
            for row, text_line in enumerate(lines):
                label(text_line,(23,67+row*65,210,60),tracking=2,align="center",max_size=47)
        label("TEL 000-000-00"+f"{index:02d}",(23,218,210,21),400,.5,max_size=14)
    for x in (11, w-11):
        for y in (11, h-11):
            draw.ellipse(((x-1)*SCALE, (y-1)*SCALE, (x+1)*SCALE, (y+1)*SCALE), fill=ink)
    substrate = image.resize((w,h),Image.Resampling.LANCZOS)
    image.paste(text_layer,(0,0),text_layer)
    text_mask = text_layer.getchannel("A").resize((w,h),Image.Resampling.LANCZOS)
    image = image.resize((w, h), Image.Resampling.LANCZOS)
    # Subtle printed surface / fabric weave; letter positions are unchanged.
    rng = np.random.default_rng(82173+index)
    pixels = np.asarray(image).astype(np.float32)
    noise = rng.normal(0, .48, (h, w, 1))
    if style == "tent":
        noise += (np.arange(h)[:, None, None] % 3 == 0)*.65
    image = Image.fromarray(np.clip(pixels+noise, 0, 255).astype(np.uint8))
    return image, substrate, text_mask


def smooth_noise(rng, width, height, cells=9):
    noise = Image.fromarray(rng.integers(0,256,(cells,cells),dtype=np.uint8))
    return np.asarray(noise.resize((width,height),Image.Resampling.BICUBIC),dtype=np.float32)/255


def weather(image, substrate, text_mask, style, index):
    rng = np.random.default_rng(291003+index)
    targets = {"red-white": (215,156,157), "navy-white": (181,193,196),
               "green-white": (169,184,157), "tent": (177,184,142),
               "enamel": (202,184,143), "backlit": (205,190,142),
               "ink-white": (204,191,155), "outlined": (206,190,164),
               "shadow": (195,178,147)}
    target=np.array(targets[style],dtype=np.float32)
    def bleach(source):
        pixels=np.asarray(source,dtype=np.float32)
        grey=pixels@np.array([.2126,.7152,.0722],dtype=np.float32)
        return pixels*.30+grey[...,None]*.15+target*.55
    p, under = bleach(image), bleach(substrate)
    h, w = p.shape[:2]
    yy, xx = np.mgrid[:h, :w]
    edge = np.minimum.reduce([xx, w-1-xx, yy, h-1-yy])
    coarse=smooth_noise(rng,w,h,7)
    # Broad sun-bleached patches remain visible after thumbnail downsampling.
    sunlight=np.zeros((h,w),np.float32)
    for _ in range(4):
        cx,cy=rng.uniform(0,w),rng.uniform(0,h)
        rx,ry=rng.uniform(w*.12,w*.42),rng.uniform(h*.20,h*.75)
        sunlight+=np.exp(-((xx-cx)/rx)**2-((yy-cy)/ry)**2)*rng.uniform(.10,.22)
    sunlight=np.clip(sunlight+coarse*.12,0,.48)
    def blend(alpha, colour):
        nonlocal p,under
        alpha=np.asarray(alpha,dtype=np.float32)[...,None]
        colour=np.asarray(colour,dtype=np.float32)
        p=p*(1-alpha)+colour*alpha
        under=under*(1-alpha)+colour*alpha
    blend(sunlight,(237,222,193))
    # A continuous dusty top seam plus irregular clumps and a weaker lower lip.
    grime=np.exp(-yy/(h*.042+2))*(.30+coarse*.37)
    grime+=np.exp(-edge/2.7)*.14+(yy/h)**7*(.04+coarse*.07)
    blend(np.clip(grime,0,.72),(66,57,40))
    rust = np.zeros((h, w), np.float32)
    if style not in ("tent","backlit"):
        for i in range(6+index%4):
            x = (11 if i==0 else w-11 if i==1 else rng.uniform(10,w-10))
            start = rng.uniform(2,h*.055)
            length = rng.uniform(h*.28,h*.85)
            sigma = rng.uniform(1.1,3.0)*min(1.5,w/128)
            t=yy-start
            drift=x+np.sin(yy/max(11,h*.12)+i)*sigma*.35
            fall=np.clip(1-t/length,0,1)*(t>=0)
            trail=np.exp(-((xx-drift)/sigma)**2)*fall
            rust=np.maximum(rust,trail*rng.uniform(.65,.9))
            halo=np.exp(-((xx-drift)/(sigma*3))**2)*fall*.17
            rust=np.maximum(rust,halo)
        blend(rust,(132,73,37))
    # Actual loss of printed strokes, masked to lettering rather than random
    # dirt painted over the entire sign. Restore the faded coating underneath.
    flakes=smooth_noise(rng,w,h,19)
    fine=smooth_noise(rng,w,h,max(16,min(w,h)//3))
    peel=((flakes>.65)&(fine>.42)) | ((flakes>.48)&(fine>.71))
    loss=peel.astype(np.float32)*np.asarray(text_mask,dtype=np.float32)/255*.94
    p=p*(1-loss[...,None])+under*loss[...,None]
    if style=="enamel":
        chips=Image.new("L",(w,h))
        chip_draw=ImageDraw.Draw(chips)
        # Round clustered chips expose dark iron, with a rusty boundary.
        centres=[(2,3),(w-3,h-3)]
        centres += [(rng.uniform(w*.16,w*.84),rng.choice([1,h-1])) for _ in range(2)]
        centres += [(rng.choice([1,w-1]),rng.uniform(h*.15,h*.85))]
        for cx,cy in centres:
            radius=rng.uniform(3.3,7)*min(1.4,h/128)
            for _ in range(4):
                ox,oy=rng.uniform(-radius*.75,radius*.75,2)
                r=radius*rng.uniform(.40,.85)
                chip_draw.ellipse((cx+ox-r,cy+oy-r,cx+ox+r,cy+oy+r),fill=255)
        halo=np.asarray(chips.filter(ImageFilter.GaussianBlur(3)),dtype=np.float32)/255*.85
        blend(halo,(137,76,37))
        chip_alpha=np.asarray(chips,dtype=np.float32)/255
        p=p*(1-chip_alpha[...,None])+np.array([28,31,29])*chip_alpha[...,None]
    if style=="tent":
        # Cloth has bleached panels, dark fibre pockets and loose pale threads;
        # no metal rust and no deformation of the printed glyph positions.
        weave=np.sin(xx*math.pi)*.7+np.cos(yy*math.pi*.5)*.8
        p+=weave[...,None]
        blend(np.clip(coarse-.30,0,.45)*.42,(105,106,71))
    result=Image.fromarray(np.clip(p,0,255).astype(np.uint8))
    if style=="tent":
        draw=ImageDraw.Draw(result)
        for _ in range(95):
            x=int(rng.integers(1,w-1)); length=int(rng.integers(2,10))
            draw.line((x,h-1,x+int(rng.integers(-2,3)),h-length),fill=(194,183,139),width=1)
        for _ in range(16):
            x=int(rng.integers(4,w-4)); depth=int(rng.integers(3,10))
            draw.polygon(((x-2,h-1),(x,h-depth),(x+3,h-1)),fill=(72,72,47))
    return result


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
        clean, substrate, text_mask = render(shop, layout, i)
        aged = weather(clean, substrate, text_mask, shop[3], i)
        names = [f"pg_sign_{i:02d}_{suffix}" for suffix in ("clean", "worn")]
        for variant, (name, picture) in enumerate(zip(names, (clean, aged))):
            picture.save(TEXTURES / (name+".png"), optimize=False, compress_level=9)
            manifest.append(f"texture|{1100+2*i+variant}|{name}|{name}.png|BaseColor|Metroplex|"
                            "scripts/generate_procgen_signs.py; finish-v2; Noto Sans JP (SIL OFL)|project-generated")
        kinds = {"horizontal": ["Fascia", "Rooftop", "Noren", "Awning", "WallLettering", "LitBox"],
                 "vertical": ["Projecting"], "square": ["Standing", "Enamel"]}[layout]
        def quote(value):
            return json.dumps(value, ensure_ascii=False)
        for kind in kinds:
            fields = [quote(shop[0]), quote(shop[2]), quote(shop[3]), "SignKind::"+kind,
                      quote(names[0]), quote(names[1]), f"{clean.width/clean.height:.2f}F"]
            rows.append("    {"+", ".join(fields)+"},")
        table.append(dict(text=shop[0], industry=shop[2], style=shop[3], layout=layout,
                          template=template_for(layout,i), kinds=kinds, clean=names[0], worn=names[1]))
        tile = Image.new("RGB", (540, 200), "#d8d6d0")
        label = ImageDraw.Draw(tile)
        label.text((8, 2), f"{i:02d}  {shop[0]} / {template_for(layout,i)}", font=font(7, 500), fill="#222")
        label.text((8,23),"正常 / CLEAN",font=font(6,650),fill="#24523e")
        label.text((276,23),"劣化 / WORN",font=font(6,650),fill="#923b2e")
        for n, picture in enumerate((clean, aged)):
            copy = picture.copy()
            copy.thumbnail((255, 138), Image.Resampling.LANCZOS)
            tile.paste(copy, (8+n*268+(255-copy.width)//2, 52+(138-copy.height)//2))
        tiles.append(tile)
    catalog = "// Generated by scripts/generate_procgen_signs.py; UTF-8. Do not edit.\n"
    catalog += "// finish-v2: varied layouts and material-specific aging; stable names and IDs.\n"+"\n".join(rows)+"\n"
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
    grid_height=math.ceil(len(tiles)/4)*200
    sheet = Image.new("RGB", (4*540, 48+grid_height+264), "#d8d6d0")
    heading=ImageDraw.Draw(sheet)
    heading.text((16,7),"看板48組  |  各組 左: 正常 / 右: 劣化  |  縦書きの記号確認は最下段",font=font(10,650),fill="#222")
    for i, tile in enumerate(tiles):
        sheet.paste(tile, ((i%4)*540, 48+(i//4)*200))
    # Proof actual kana long vowels and several bracket families even though
    # the four shipped sleeve designs currently do not contain punctuation.
    proof=Image.new("RGB",(2160*SCALE,248*SCALE),"#eee9df")
    proof_draw=ImageDraw.Draw(proof)
    lettering(proof_draw,"縦書き確認：長音・波線・括弧は時計回り90度",(18,10,1500,24),600,1,"#243d49",max_size=20)
    for i, sample in enumerate(("クリーニング", "（受付）", "「ご案内」", "【営業中】", "〈相談〉", "『お店』", "〜案内〜")):
        vertical(proof_draw,sample,(32+i*210,47,104,184),"#243d49",700)
    sheet.paste(proof.resize((2160,248),Image.Resampling.LANCZOS),(0,48+grid_height+8))
    sheet.save(OUT / "sheet.png")
    (OUT / "catalog.json").write_text(json.dumps(table, ensure_ascii=False, indent=2)+"\n", encoding="utf-8")
    print(f"Generated {len(designs)} pairs ({len(designs)*2} PNGs), IDs 1100..{1099+len(designs)*2}")
    print(OUT / "sheet.png")


if __name__ == "__main__":
    main()
