#!/usr/bin/env python3
"""Regenerate fixed grocery glyph ink; no runtime font or bitmap is installed.
Requires Pillow and a C++20 compiler. Pass the unmodified OFL Noto font explicitly.
Source: https://raw.githubusercontent.com/notofonts/noto-cjk/main/Sans/OTF/Japanese/NotoSansCJKjp-Regular.otf
License: grocery_market_lettering.LICENSE. Formal game build needs neither Pillow nor font.
"""
import argparse
import hashlib
from pathlib import Path
import subprocess
import tempfile
from PIL import Image, ImageFont, ImageDraw

parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument("font",type=Path)
parser.add_argument("--output",type=Path,default=Path(__file__).with_name("grocery_market_lettering_data.h"))
args=parser.parse_args()
expected="68a3fc98800b2a27b371f2fb79991daf3633bd89309d4ffaa6946fd587f375b5"
if hashlib.sha256(args.font.read_bytes()).hexdigest()!=expected:
    raise SystemExit("Source font SHA256 mismatch; refusing different glyph source")
font=ImageFont.truetype(str(args.font),32)
# Fixed display strings; character order is stable for reproducible data.
texts=['小松菜','にんじん','キャベツ','トマト','みかん','じゃがいも','120円','180円','250円','198円','298円','199円','旬の野菜','青葉青果']
chars=list(dict.fromkeys(''.join(texts)))
repo=Path(__file__).resolve().parents[2]
cpp='#include "engine/ui/world_text.h"\n#include <fstream>\n#include <iostream>\nint main(int argc,char**argv){std::ifstream in(argv[1]);unsigned n;in>>n;for(unsigned k=0;k<n;++k){metroplex::ui::UiFontAtlas a;metroplex::ui::UiFontGlyph g;in>>g.codepoint>>a.width>>a.height>>g.bearing_x>>g.bearing_y>>g.advance;g.width=float(a.width);g.height=float(a.height);g.drawable=true;a.pixels.resize(a.width*a.height);for(auto&v:a.pixels){unsigned p;in>>p;v=static_cast<unsigned char>(p);}auto s=metroplex::ui::world_text_glyph_shape(a,g,metroplex::ui::WorldTextDetail::Fine);std::cout<<g.codepoint<<\' \'<<s.width<<\' \'<<s.runs.size()<<\'\\n\';for(auto r:s.runs)std::cout<<r.x<<\' \'<<r.y<<\' \'<<r.width<<\' \'<<r.height<<\'\\n\';}}\n'
with tempfile.TemporaryDirectory(prefix="grocery-lettering-") as tmp:
    tmp=Path(tmp)
    with (tmp/'glyphs.txt').open('w') as out:
        out.write(str(len(chars))+'\n')
        for ch in chars:
            x0,y0,x1,y1=font.getbbox(ch,anchor='ls');w,h=x1-x0,y1-y0
            im=Image.new('L',(w,h))
            ImageDraw.Draw(im).text((-x0,-y0),ch,font=font,anchor='ls',fill=255)
            out.write(f'{ord(ch)} {w} {h} {x0} {y0} {font.getlength(ch)}\n')
            out.write(' '.join(map(str,im.tobytes()))+'\n')
    (tmp/'runs.cpp').write_text(cpp)
    subprocess.run(['g++','-std=c++20','-I'+str(repo),str(tmp/'runs.cpp'),'-o',str(tmp/'runs')],check=True)
    lines=iter(subprocess.check_output([str(tmp/'runs'),str(tmp/'glyphs.txt')],text=True).splitlines())
    glyphs=[];runs=[]
    for line in lines:
        c,w,n=line.split();glyphs.append((int(c),float(w),len(runs),int(n)))
        for _ in range(int(n)):runs.append(tuple(map(int,map(float,next(lines).split()))))
s='''#pragma once
// Fixed Aoba display lettering: source NotoSansCJKjp-Regular.otf, 32px em.
// Copyright (c) 2014-2021 Adobe; SIL OFL1.1, see grocery_market_lettering.LICENSE.
// Source: https://raw.githubusercontent.com/notofonts/noto-cjk/main/Sans/OTF/Japanese/NotoSansCJKjp-Regular.otf
// Source SHA256:68a3fc98800b2a27b371f2fb79991daf3633bd89309d4ffaa6946fd587f375b5
// Pillow grayscale coverage passed to existing ui::world_text_glyph_shape
// (WorldTextDetail::Fine, coverage>=128, vertical equal-span merging).
// Required character subset only; no runtime font backend or texture dependency.
#include <array>
#include <cstdint>
namespace metroplex::assets::grocery_market_lettering {
struct GlyphRun { std::int8_t x,y;std::uint8_t width,height; };
struct Glyph { char32_t codepoint;float advance;std::uint16_t first,count; };
'''
s+=f'inline constexpr std::array<GlyphRun,{len(runs)}> glyph_runs{{{{\n'
s+='\n'.join('{'+','.join(map(str,r))+'},' for r in runs)+'\n}};\n'
s+=f'inline constexpr std::array<Glyph,{len(glyphs)}> glyphs{{{{\n'
s+='\n'.join("{U'"+chr(c)+"',"+str(w)+'F,'+str(first)+','+str(n)+'},' for c,w,first,n in glyphs)+'\n}};\n}\n'
args.output.write_text(s)
print(f"Generated {len(glyphs)} glyphs, {len(runs)} runs: {args.output}")
