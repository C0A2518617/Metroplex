#!/usr/bin/env python3
"""Build Metroplex's compact national Japan terrain dataset from GSI DEM tiles.

The output is an offline runtime asset. The game never downloads geographic
data, which keeps captures deterministic and avoids network access in builds.
"""

from __future__ import annotations

import argparse
import io
import math
import pathlib
import struct
import time
import urllib.error
import urllib.request

from PIL import Image


MAGIC = b"MJPDEM1\0"
INVALID_HEIGHT = -32768
DEFAULT_BOUNDS = (112.0, 20.0, 160.0, 49.0)  # East-Asia guard band for 16:9 capture
TILE_SIZE = 256
LAYERS = ("dem_png", "demgm_png")


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--output",
        type=pathlib.Path,
        default=pathlib.Path("assets_source/geodata/japan_national.mjp"),
    )
    parser.add_argument(
        "--cache", type=pathlib.Path, default=pathlib.Path("out/gsi_dem_cache")
    )
    parser.add_argument("--zoom", type=int, default=7)
    parser.add_argument("--resolution", type=int, default=1025)
    parser.add_argument(
        "--bounds",
        nargs=4,
        type=float,
        metavar=("WEST", "SOUTH", "EAST", "NORTH"),
        default=DEFAULT_BOUNDS,
    )
    return parser.parse_args()


def world_pixel(lon: float, lat: float, zoom: int) -> tuple[float, float]:
    scale = float((1 << zoom) * TILE_SIZE)
    clipped_lat = max(-85.05112878, min(85.05112878, lat))
    x = (lon + 180.0) / 360.0 * scale
    radians = math.radians(clipped_lat)
    y = (1.0 - math.asinh(math.tan(radians)) / math.pi) * 0.5 * scale
    return x, y


def decode_height(rgb: tuple[int, int, int]) -> int | None:
    red, green, blue = rgb
    encoded = red * 65536 + green * 256 + blue
    if encoded == 1 << 23:
        return None
    signed = encoded if encoded < 1 << 23 else encoded - (1 << 24)
    metres = signed * 0.01
    return max(-32767, min(32767, int(round(metres))))


def download_tile(layer: str, zoom: int, x: int, y: int, cache: pathlib.Path) -> Image.Image | None:
    path = cache / layer / str(zoom) / str(x) / f"{y}.png"
    if path.exists():
        try:
            return Image.open(path).convert("RGB")
        except OSError:
            path.unlink(missing_ok=True)
    url = f"https://cyberjapandata.gsi.go.jp/xyz/{layer}/{zoom}/{x}/{y}.png"
    request = urllib.request.Request(
        url, headers={"User-Agent": "Metroplex-GSI-offline-importer/1.0"}
    )
    for attempt in range(3):
        try:
            with urllib.request.urlopen(request, timeout=30) as response:
                payload = response.read()
            image = Image.open(io.BytesIO(payload)).convert("RGB")
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(payload)
            return image
        except urllib.error.HTTPError as error:
            if error.code == 404:
                return None
            if attempt == 2:
                raise
        except (urllib.error.URLError, TimeoutError, OSError):
            if attempt == 2:
                raise
        time.sleep(0.4 * (attempt + 1))
    return None


def main() -> int:
    args = parse_args()
    if not 0 <= args.zoom <= 18:
        raise SystemExit("zoom must be between 0 and 18")
    if not 65 <= args.resolution <= 2049:
        raise SystemExit("resolution must be between 65 and 2049")
    west, south, east, north = args.bounds
    if not west < east or not south < north:
        raise SystemExit("bounds must be WEST SOUTH EAST NORTH")

    tile_cache: dict[tuple[str, int, int], Image.Image | None] = {}

    def sample(lon: float, lat: float) -> int:
        pixel_x, pixel_y = world_pixel(lon, lat, args.zoom)
        tile_x = int(math.floor(pixel_x / TILE_SIZE))
        tile_y = int(math.floor(pixel_y / TILE_SIZE))
        local_x = min(TILE_SIZE - 1, max(0, int(pixel_x) % TILE_SIZE))
        local_y = min(TILE_SIZE - 1, max(0, int(pixel_y) % TILE_SIZE))
        for layer in LAYERS:
            key = (layer, tile_x, tile_y)
            if key not in tile_cache:
                tile_cache[key] = download_tile(
                    layer, args.zoom, tile_x, tile_y, args.cache
                )
            image = tile_cache[key]
            if image is None:
                continue
            height = decode_height(image.getpixel((local_x, local_y)))
            if height is not None:
                return height
        return INVALID_HEIGHT

    resolution = args.resolution
    heights: list[int] = []
    land_samples = 0
    for row in range(resolution):
        latitude = north + (south - north) * row / (resolution - 1)
        for column in range(resolution):
            longitude = west + (east - west) * column / (resolution - 1)
            height = sample(longitude, latitude)
            heights.append(height)
            land_samples += height != INVALID_HEIGHT
        if row % 32 == 0 or row + 1 == resolution:
            print(f"sampled {row + 1}/{resolution} rows")

    args.output.parent.mkdir(parents=True, exist_ok=True)
    with args.output.open("wb") as output:
        output.write(MAGIC)
        output.write(struct.pack("<II", resolution, resolution))
        output.write(struct.pack("<dddd", west, south, east, north))
        output.write(struct.pack("<II", args.zoom, 0))
        output.write(struct.pack(f"<{len(heights)}h", *heights))

    print(
        f"wrote {args.output} ({resolution}x{resolution}, "
        f"{land_samples} land samples, {args.output.stat().st_size} bytes)"
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
