"""Convert cached OpenStreetMap extracts into compact, offline PV scene data.

Fetch only when --download is requested. The distributed .mpvp assets are an
ODbL derivative; the game does not call Overpass at runtime.
"""

from __future__ import annotations

import argparse
import hashlib
import importlib
import json
import math
import random
import re
import struct
from pathlib import Path

import requests
from shapely.geometry import LineString, Point, Polygon
from shapely.ops import unary_union
from shapely.prepared import prep


ROOT = Path(__file__).resolve().parents[1]
CACHE = ROOT / "out" / "pv_osm_cache"
DEST = ROOT / "assets_source" / "geodata"
SPECS = {
    "tokyo": {
        "bbox": (35.651, 139.667, 35.708, 139.740),
        "origin": (139.7035, 35.6800),
        "centers": [(139.695, 35.693), (139.702, 35.658)],
    },
    "new_york": {
        "bbox": (40.696, -74.055, 40.773, -73.970),
        "origin": (-74.012, 40.734),
        "centers": [(-74.006, 40.713), (-73.985, 40.757)],
    },
}
MAGIC = b"MPXPV01\0"
HEADER = struct.Struct("<8sI4fIII")
BUILDING = struct.Struct("<6fB")  # centre x/z, width/depth, angle, height, use
LINE = struct.Struct("<5fB")  # endpoints x/z, width, class


def download(name: str, spec: dict) -> None:
    CACHE.mkdir(parents=True, exist_ok=True)
    bbox = "(" + ",".join(str(value) for value in spec["bbox"]) + ")"
    query = (
        "[out:json][timeout:180][maxsize:536870912];("
        f'way["building"]{bbox};'
        f'way["highway"~"^(motorway|trunk|primary|secondary|tertiary|residential|service)$"]{bbox};'
        f'way["railway"~"^(rail|light_rail|subway)$"]{bbox};'
        f'way["natural"="water"]{bbox};'
        f'way["waterway"="riverbank"]{bbox};'
        ");out geom;"
    )
    response = requests.post(
        "https://overpass-api.de/api/interpreter",
        data={"data": query},
        headers={"User-Agent": "Metroplex-PV-map-import/1.0 (offline asset build)"},
        timeout=240,
    )
    response.raise_for_status()
    payload = response.json()
    if not payload.get("elements"):
        raise RuntimeError(f"empty Overpass result for {name}")
    (CACHE / f"{name}.json").write_bytes(response.content)


def download_park(name: str) -> None:
    query = "Shinjuku Central Park Tokyo" if name == "tokyo" else "Central Park Manhattan New York City"
    response = requests.get(
        "https://nominatim.openstreetmap.org/search",
        params={"q": query, "format": "json", "polygon_geojson": 1},
        headers={"User-Agent": "Metroplex-PV-map-import/1.0 (offline asset build)"},
        timeout=30,
    )
    response.raise_for_status()
    result = response.json()
    if not result or result[0].get("geojson", {}).get("type") not in {"Polygon", "MultiPolygon"}:
        raise RuntimeError(f"park boundary unavailable for {name}")
    (CACHE / f"{name}_park.json").write_bytes(response.content)
    if name == "tokyo":
        meiji = requests.get(
            "https://nominatim.openstreetmap.org/search",
            params={"q": "Meiji Jingu Tokyo", "format": "json", "polygon_geojson": 1, "limit": 1},
            headers={"User-Agent": "Metroplex-PV-map-import/1.0 (offline asset build)"},
            timeout=30,
        )
        meiji.raise_for_status()
        if not meiji.json() or meiji.json()[0].get("geojson", {}).get("type") not in {"Polygon", "MultiPolygon"}:
            raise RuntimeError("Meiji Jingu boundary unavailable")
        (CACHE / "tokyo_meiji.json").write_bytes(meiji.content)


def projector(spec: dict):
    lon0, lat0 = spec["origin"]
    east = 111_320.0 * math.cos(math.radians(lat0))

    def project(lon: float, lat: float) -> tuple[float, float]:
        return ((lon - lon0) * east, (lat - lat0) * 110_540.0)

    return project


def numeric_height(value: str | None) -> float | None:
    if not value:
        return None
    match = re.match(r"^\s*(\d+(?:\.\d+)?)\s*(?:m|meters?)?\s*$", value)
    return float(match.group(1)) if match else None


def inferred_height(name: str, tags: dict, x: float, z: float, area: float, feature_id: int,
                    centers: list[tuple[float, float]]) -> tuple[float, bool]:
    height = numeric_height(tags.get("height"))
    if height is None:
        floors = numeric_height(tags.get("building:levels"))
        if floors is not None:
            height = floors * 3.35 + (numeric_height(tags.get("roof:height")) or 0.0)
    if height is not None:
        return min(550.0, max(2.8, height)), False
    noise = (feature_id * 2654435761 & 0xFFFFFFFF) / 0xFFFFFFFF
    nearest = min(math.hypot(x - cx, z - cz) for cx, cz in centers)
    if name == "tokyo":
        urban = max(0.0, 1.0 - nearest / 900.0)
        height = 8.0 + noise * 11.0 + (urban ** 2) * (18.0 + noise * 37.0) * min(1.0, area / 230.0)
    else:
        manhattan = x > -1000.0 and x < 3600.0
        urban = max(0.0, 1.0 - nearest / 1900.0) if manhattan else 0.0
        waterfront = max(0.0, 1.0 - abs(x + 2200.0) / 1350.0) * \
            max(0.0, 1.0 - abs(z + 1600.0) / 4200.0)
        height = 10.0 + noise * 18.0 + (urban ** 2) * (22.0 + noise * 75.0) * min(1.0, area / 260.0)
        height += (waterfront ** 2) * (35.0 + noise * 85.0) * min(1.0, area / 280.0)
    return height, True


def building_category(tags: dict, height: float, area: float, feature_id: int) -> str:
    kind = tags.get("building", "")
    if kind in {"apartments", "residential", "house", "detached", "terrace", "bungalow", "dormitory"}:
        return "R"
    if kind in {"office", "civic", "government"} or tags.get("office"):
        return "O"
    if kind in {"commercial", "retail", "hotel", "industrial", "warehouse", "factory", "manufacture", "supermarket"} or tags.get("shop"):
        return "C"
    if height >= 55.0 and area >= 250.0:
        return "O"
    # OSM often records only building=yes. Give those an urban mix, while
    # keeping every source footprint's measured width and depth unchanged.
    roll = (feature_id * 2654435761 & 0xFFFFFFFF) / 0xFFFFFFFF
    if height < 20.0:
        return "R" if roll < .64 else "C" if roll < .83 else "O"
    return "R" if roll < .38 else "C" if roll < .60 else "O"


def model_code(category: str, height: float) -> int:
    tier = 0 if height < 18.0 else 1 if height < 55.0 else 2
    return {"R": 60, "C": 63, "O": 66}[category] + tier


def line_width(tags: dict) -> tuple[float, int] | None:
    if "railway" in tags:
        if tags.get("railway") == "subway" or tags.get("tunnel") == "yes":
            return None
        return (3.0, 48)
    kind = tags.get("highway")
    widths = {"motorway": 19.0, "trunk": 15.0, "primary": 12.0,
              "secondary": 10.0, "tertiary": 8.0, "residential": 5.5, "service": 3.8}
    if kind not in widths:
        return None
    if tags.get("tunnel") == "yes":
        return None
    return (widths[kind], 47)


def build(name: str) -> None:
    spec = SPECS[name]
    style = importlib.import_module(f"pv_{name}_style")
    source_path = CACHE / f"{name}.json"
    source_bytes = source_path.read_bytes()
    raw = json.loads(source_bytes)
    project = projector(spec)
    park_source_path = CACHE / f"{name}_park.json"
    park_bytes = park_source_path.read_bytes()
    park_result = json.loads(park_bytes)[0]
    park_geojson = park_result["geojson"]
    if park_geojson["type"] not in {"Polygon", "MultiPolygon"}:
        raise ValueError(f"expected park polygons for {name}")
    def projected_polygons(geojson: dict) -> list[Polygon]:
        rings_list = geojson["coordinates"] if geojson["type"] == "MultiPolygon" else [geojson["coordinates"]]
        return [Polygon([project(*point) for point in rings[0]],
                        [[project(*point) for point in ring] for ring in rings[1:]])
                for rings in rings_list]

    green_polygons = projected_polygons(park_geojson)
    meiji_bytes = b""
    meiji_result = None
    if name == "tokyo":
        meiji_bytes = (CACHE / "tokyo_meiji.json").read_bytes()
        meiji_result = json.loads(meiji_bytes)[0]
        green_polygons.extend(projected_polygons(meiji_result["geojson"]))
    park = unary_union(green_polygons)
    park_mask = prep(park)
    centers = [project(*point) for point in spec["centers"]]
    buildings: list[tuple] = []
    lines: list[tuple] = []
    measured = inferred = 0
    landmark_part_count = 0
    for element in raw["elements"]:
        tags = element.get("tags", {})
        geometry = element.get("geometry", [])
        if len(geometry) < 2:
            continue
        points = [project(point["lon"], point["lat"]) for point in geometry]
        if "building" in tags and len(points) >= 4:
            polygon = Polygon(points)
            if not polygon.is_valid:
                polygon = polygon.buffer(0)
            if polygon.is_empty or polygon.geom_type != "Polygon" or polygon.area < 12.0:
                continue
            rectangle = polygon.minimum_rotated_rectangle
            corners = list(rectangle.exterior.coords)
            width = math.dist(corners[0], corners[1])
            depth = math.dist(corners[1], corners[2])
            if width < 2.0 or depth < 2.0:
                continue
            center = polygon.centroid
            angle = math.atan2(corners[1][1] - corners[0][1], corners[1][0] - corners[0][0])
            height, guessed = inferred_height(name, tags, center.x, center.y,
                                              polygon.area, element["id"], centers)
            lon = spec["origin"][0] + center.x / (111_320.0 * math.cos(math.radians(spec["origin"][1])))
            lat = spec["origin"][1] + center.y / 110_540.0
            if name == "tokyo":
                override = style.height_override(tags, element["id"])
            else:
                override = style.landmark_height(tags, lon, lat, height)
            if override is not None:
                height = min(550.0, max(2.8, override))
            inferred += guessed
            measured += not guessed
            category = style.classify(tags, height, lon, lat, polygon.area, element["id"])
            if category not in {"R", "C", "O"}:
                category = building_category(tags, height, polygon.area, element["id"])
            record = (center.x, center.y, width, depth, angle, height,
                      model_code(category, height))
            buildings.append(record)
            if name == "tokyo":
                parts = style.landmark_parts(element["id"], record)
                for part in parts:
                    if len(part) != 7 or part[6] not in range(60, 69):
                        raise ValueError(f"invalid Tokyo landmark part: {element['id']}")
                    buildings.append(part)
                landmark_part_count += len(parts)
        else:
            line = line_width(tags)
            if line is None:
                continue
            width, code = line
            for a, b in zip(points, points[1:]):
                if math.dist(a, b) >= 2.0:
                    lines.append((*a, *b, width, code))
    osm_building_count = len(buildings) - landmark_part_count
    # The source extracts cover the two hero locations at true local spacing.
    # Distant PV zooms need a continuous metropolitan edge beyond that crop.
    # These low-rise background lots are deliberately synthetic and are kept
    # outside the OSM rectangle so no source building is replaced.
    rng = random.Random(0x70C017 if name == "tokyo" else 0x4E59434A)
    south, west, north, east = spec["bbox"]
    core_a = project(west, south)
    core_b = project(east, north)
    outer_x, outer_z = (8500.0, 9000.0) if name == "tokyo" else (8000.0, 8500.0)
    cell = 90.0
    water_lines = style.waterways(project) if name == "new_york" else []
    park_line_count = 0
    park_min_x, park_min_z, park_max_x, park_max_z = park.bounds
    park_step = 8.0
    for row in range(math.ceil((park_max_z - park_min_z) / park_step) + 1):
        z = park_min_z + row * park_step
        cut = park.intersection(LineString([(park_min_x - 1.0, z), (park_max_x + 1.0, z)]))
        for segment in cut.geoms if hasattr(cut, "geoms") else [cut]:
            if segment.geom_type != "LineString" or segment.length < 2.0:
                continue
            a, b = segment.coords[0], segment.coords[-1]
            lines.append((a[0], a[1], b[0], b[1], park_step + .2, 69))
            park_line_count += 1

    def outside_core(x: float, z: float) -> bool:
        return x < core_a[0] - 80 or x > core_b[0] + 80 or z < core_a[1] - 80 or z > core_b[1] + 80

    nx = int(outer_x * 2 / cell)
    nz = int(outer_z * 2 / cell)
    for iz in range(nz):
        z = -outer_z + (iz + .5) * cell
        for ix in range(nx):
            x = -outer_x + (ix + .5) * cell
            if not outside_core(x, z):
                continue
            if name == "new_york" and not style.background_allowed(x, z, water_lines):
                continue
            if park_mask.contains(Point(x, z)):
                continue
            reach = max(abs(x / outer_x), abs(z / outer_z))
            density = .96 - .22 * reach
            if rng.random() > density:
                continue
            for _ in range(3):
                bx = x + rng.uniform(-28, 28)
                bz = z + rng.uniform(-28, 28)
                width = rng.uniform(22, 37)
                depth = rng.uniform(18, 33)
                angle = rng.choice((0, 0, 0, .16, -.16))
                height = rng.uniform(5, 15) + (1.0 - reach) * rng.uniform(0, 16)
                use = model_code("R" if rng.random() < .78 else "C", height)
                buildings.append((bx, bz, width, depth, angle, height, use))
            if ix % 6 == 0 and iz % 6 == 0:
                if outside_core(x + cell * 6, z):
                    lines.append((x, z, x + cell * 6, z, 7.0, 47))
                if outside_core(x, z + cell * 6):
                    lines.append((x, z, x, z + cell * 6, 7.0, 47))
    # One muted ground surface gives the far metropolis a coherent footprint.
    # It is scenery, not OSM land cover or a simulated zoning layer.
    lines.append((-outer_x, 0.0, outer_x, 0.0, outer_z * 2.0, 49))
    lines.extend(water_lines)
    if not buildings or not lines:
        raise RuntimeError(f"empty converted map: {name}")
    bounds = [min(b[0] for b in buildings), min(b[1] for b in buildings),
              max(b[0] for b in buildings), max(b[1] for b in buildings)]
    output = DEST / f"pv_{name}.mpvp"
    with output.open("wb") as stream:
        stream.write(HEADER.pack(MAGIC, 1, *bounds, len(buildings), len(lines),
                                 1 if name == "tokyo" else 2))
        for record in buildings:
            stream.write(BUILDING.pack(*record))
        for record in lines:
            stream.write(LINE.pack(*record))
    metadata = {
        "name": name, "source": "OpenStreetMap contributors", "license": "ODbL 1.0",
        "source_url": "https://www.openstreetmap.org/copyright",
        "query_bbox_south_west_north_east": spec["bbox"],
        "osm_snapshot": raw.get("osm3s", {}).get("timestamp_osm_base", "unknown"),
        "source_sha256": hashlib.sha256(source_bytes).hexdigest(),
        "asset_sha256": hashlib.sha256(output.read_bytes()).hexdigest(),
        "origin_lon_lat": spec["origin"], "centers_lon_lat": spec["centers"],
        "building_count": len(buildings), "osm_building_count": osm_building_count,
        "synthetic_background_building_count": len(buildings) - osm_building_count - landmark_part_count,
        "landmark_part_count": landmark_part_count,
        "building_model_codes": {"R": [60, 61, 62], "C": [63, 64, 65], "O": [66, 67, 68]},
        "building_model_tiers_m": {"low_max": 18.0, "mid_max": 55.0},
        "road_and_rail_segment_count": len(lines),
        "park_source_osm_id": park_result["osm_id"],
        "park_source_sha256": hashlib.sha256(park_bytes).hexdigest(),
        "park_segment_count": park_line_count,
        "meiji_source_osm_id": meiji_result["osm_id"] if meiji_result else None,
        "meiji_source_sha256": hashlib.sha256(meiji_bytes).hexdigest() if meiji_bytes else None,
        "measured_height_count": measured, "inferred_height_count": inferred,
        "geometry": "OSM footprints approximated as minimum-area rectangles; road and surface rail centerlines as ribbons",
    }
    (DEST / f"pv_{name}.json").write_text(json.dumps(metadata, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(f"{name}: {len(buildings)} buildings ({measured} tagged heights), {len(lines)} line segments, {output.stat().st_size} bytes")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--download", action="store_true", help="fetch new Overpass extracts before conversion")
    parser.add_argument("names", nargs="*")
    args = parser.parse_args()
    for name in args.names or list(SPECS):
        if name not in SPECS:
            parser.error(f"unknown map: {name}")
        if args.download:
            download(name, SPECS[name])
            download_park(name)
        build(name)


if __name__ == "__main__":
    main()
