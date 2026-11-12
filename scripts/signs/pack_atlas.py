"""Pack the night-signage contract without resampling (stdlib + Pillow only).

python3 scripts/signs/pack_atlas.py --placeholders
python3 scripts/signs/pack_atlas.py             # require all final artwork
python3 scripts/signs/pack_atlas.py --check      # verify committed pages/table
"""
import argparse
import hashlib
import json
from io import BytesIO
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFont, ImageStat

ROOT = Path(__file__).resolve().parents[2]
PAGE = 2048
# Order and page reservations are stable even while artwork is being delivered.
KINDS = (
    ("wall_h", 1024, 256, 28),
    ("top_logo", 1024, 256, 12),
    ("vertical", 256, 1024, 28),
    ("billboard", 1024, 576, 14),
    ("station_big", 1024, 256, 4),
    ("window_room", 512, 512, 10),
    ("banner", 256, 1024, 16),
)


def write_changed(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    if not path.exists() or path.read_bytes() != data:
        path.write_bytes(data)


def placeholder(kind, index, size):
    path = ROOT / "out/signs_placeholder" / kind / f"{index + 1:02d}_v01.png"
    colors = ("#ef263c", "#1488ed", "#f1b920", "#853ce0", "#13ad87", "#e742b0")
    im = Image.new("RGB", size, colors[index % len(colors)])
    draw = ImageDraw.Draw(im)
    # This is intentionally just numbered flat color, never substitute artwork.
    try:
        font = ImageFont.truetype("C:/Windows/Fonts/arialbd.ttf", min(size) // 3)
    except OSError:
        font = ImageFont.load_default(size=min(size) // 3)
    draw.text((size[0] / 2, size[1] / 2), str(index + 1), font=font,
              fill="white", anchor="mm")
    # Periodic edge pixels make placeholder window-room cells tile exactly.
    if kind == "window_room":
        draw.rectangle((0, 0, size[0] - 1, size[1] - 1), outline=colors[index % len(colors)], width=4)
    path.parent.mkdir(parents=True, exist_ok=True)
    im.save(path)
    return path


def seam_error(im):
    w, h = im.size
    horizontal = ImageChops.difference(im.crop((0, 0, 1, h)), im.crop((w - 1, 0, w, h)))
    vertical = ImageChops.difference(im.crop((0, 0, w, 1)), im.crop((0, h - 1, w, h)))
    return round(max(*ImageStat.Stat(horizontal).mean, *ImageStat.Stat(vertical).mean), 3)


def build(allow_placeholders, seam_tolerance):
    output = ROOT / "assets_source/textures/buildings/signs_atlas"
    pages, cells, rows, cpp = [], [], [], []
    texture_id = 1442
    placeholder_count = 0
    for kind_index, (kind, width, height, count) in enumerate(KINDS):
        source_dir = ROOT / "assets_source/textures/signs" / kind
        sources = sorted(source_dir.glob("*_v01.png"))
        if len(sources) > count or (len(sources) != count and not allow_placeholders):
            raise ValueError(f"{kind}: expected {count} sources, found {len(sources)}")
        cols, lines = PAGE // width, PAGE // height
        capacity = cols * lines
        for first in range(0, count, capacity):
            page_index = first // capacity
            name = f"night_signs_{kind}_{page_index:02d}"
            relative = f"signs_atlas/{name}.png"
            page = Image.new("RGB", (PAGE, PAGE), (8, 10, 16))
            for index in range(first, min(first + capacity, count)):
                temporary = index >= len(sources)
                source = placeholder(kind, index, (width, height)) if temporary else sources[index]
                placeholder_count += int(temporary)
                if not temporary and not source.with_suffix(".prompt.txt").is_file():
                    raise ValueError(f"Missing provenance prompt: {source}")
                with Image.open(source) as opened:
                    if opened.size != (width, height):
                        raise ValueError(f"{source}: {opened.size}, expected {(width, height)}; crop/resize upstream")
                    im = opened.convert("RGB")
                seam = seam_error(im) if kind == "window_room" else None
                if seam is not None and seam > seam_tolerance:
                    raise ValueError(f"{source}: window edge discontinuity {seam} > {seam_tolerance}")
                slot = index - first
                x, y = (slot % cols) * width, (slot // cols) * height
                page.paste(im, (x, y))  # Never resize, crop or add gutters here.
                # Sample endpoints are texel centers; raw cell rectangle also recorded.
                uv = [(x + .5) / PAGE, (y + .5) / PAGE,
                      (x + width - .5) / PAGE, (y + height - .5) / PAGE]
                cells.append(dict(kind=kind, index=index, texture_id=texture_id,
                                  source=source.relative_to(ROOT).as_posix(), placeholder=temporary,
                                  pixel_rect=[x, y, width, height], uv=uv, seam_error=seam))
                cpp.append("    {%dU, %dU, {%s}}," %
                           (kind_index, texture_id, ", ".join(f"{v:.10f}F" for v in uv)))
            output.mkdir(parents=True, exist_ok=True)
            path = output / f"{name}.png"
            encoded = BytesIO()
            page.save(encoded, format="PNG", optimize=True)
            write_changed(path, encoded.getvalue())
            pages.append(dict(kind=kind, texture_id=texture_id, file=relative,
                              sha256=hashlib.sha256(path.read_bytes()).hexdigest(), size=[PAGE, PAGE],
                              grid=[cols, lines], unused_bottom=PAGE - lines * height))
            rows.append(f"texture|{texture_id}|{name}|{relative}|BaseColor|Metroplex|"
                        "Night-signage contract 2026-11-12; see signs_atlas/catalog.json|project-generated|2048")
            texture_id += 1
    if len(pages) > 14:
        raise ValueError("Signage exceeds fourteen texture IDs")
    catalog = dict(version=1, page_size=PAGE, placeholder_count=placeholder_count, pages=pages, cells=cells)
    write_changed(output / "catalog.json", (json.dumps(catalog, ensure_ascii=False, indent=2) + "\n").encode())
    write_changed(ROOT / "engine/assets/procgen/night_sign_atlas.inc",
                  ("// Generated by scripts/signs/pack_atlas.py. Do not edit.\n" + "\n".join(cpp) + "\n").encode())
    manifest = ROOT / "assets_source/textures/buildings/textures.manifest"
    existing = [line for line in manifest.read_text(encoding="utf-8-sig").splitlines()
                if not (line.startswith("texture|") and line.split("|")[2].startswith("night_signs_"))]
    reserved = set(range(1442, texture_id))
    for line in existing:
        if line.startswith("texture|") and int(line.split("|")[1]) in reserved:
            raise ValueError(f"Reserved night-signage ID already occupied: {line}")
    write_changed(manifest, ("\n".join(existing + rows) + "\n").encode())
    print(f"Packed {len(cells)} cells / {len(pages)} pages, IDs 1442..{texture_id-1}; placeholders={placeholder_count}")


def check():
    directory = ROOT / "assets_source/textures/buildings/signs_atlas"
    catalog = json.loads((directory / "catalog.json").read_text(encoding="utf-8"))
    manifest = (ROOT / "assets_source/textures/buildings/textures.manifest").read_text(encoding="utf-8-sig")
    cpp = (ROOT / "engine/assets/procgen/night_sign_atlas.inc").read_text()
    expected_cpp = []
    for page in catalog["pages"]:
        path = directory.parent / page["file"]
        assert hashlib.sha256(path.read_bytes()).hexdigest() == page["sha256"], path
        with Image.open(path) as im:
            assert im.size == (PAGE, PAGE), path
        assert f"texture|{page['texture_id']}|" in manifest and f"|{page['file']}|" in manifest
    assert len(catalog["pages"]) <= 14
    assert cpp.count("U, {") == len(catalog["cells"])
    next_texture_id = 1442
    for kind_index, (kind, w, h, count) in enumerate(KINDS):
        capacity = (PAGE // w) * (PAGE // h)
        page_count = (count + capacity - 1) // capacity
        pages = [p for p in catalog["pages"] if p["kind"] == kind]
        assert [p["texture_id"] for p in pages] == list(range(next_texture_id, next_texture_id + page_count))
        assert all(p["grid"] == [PAGE // w, PAGE // h] for p in pages)
        next_texture_id += page_count
        selected = [c for c in catalog["cells"] if c["kind"] == kind]
        assert len(selected) == count
        occupied = set()
        for cell in selected:
            x, y, cw, ch = cell["pixel_rect"]
            assert (cw, ch) == (w, h) and x % w == y % h == 0
            assert x + w <= PAGE and y + h <= PAGE
            expected_uv = [(x + .5) / PAGE, (y + .5) / PAGE,
                           (x + w - .5) / PAGE, (y + h - .5) / PAGE]
            assert cell["uv"] == expected_uv
            expected_cpp.append("    {%dU, %dU, {%s}}," %
                                (kind_index, cell["texture_id"], ", ".join(f"{v:.10f}F" for v in expected_uv)))
            key = (cell["texture_id"], x, y)
            assert cell["texture_id"] in [p["texture_id"] for p in pages]
            assert key not in occupied
            occupied.add(key)
    assert len(catalog["pages"]) == next_texture_id - 1442
    assert cpp == "// Generated by scripts/signs/pack_atlas.py. Do not edit.\n" + "\n".join(expected_cpp) + "\n"
    print(f"Verified dimensions, packing, hashes, UV inventory and manifest: {len(catalog['pages'])} pages; "
          f"placeholders={catalog['placeholder_count']}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--placeholders", action="store_true")
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--seam-tolerance", type=float, default=32.0,
                        help="maximum mean RGB edge difference for tileable rooms (0..255)")
    args = parser.parse_args()
    if args.check:
        check()
    else:
        build(args.placeholders, args.seam_tolerance)
