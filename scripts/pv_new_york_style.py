"""Manhattan-specific PV hints without moving or resizing source footprints.

Photographic reference (image search and visual inspection, 2026-09-25):
https://www.aopa.org/news-and-media/all-news/2017/october/16/four-fabulous-flightseeing-tours
The aerial shows two separate skyline peaks, warm masonry street walls, and
glass office towers enclosed by the Hudson and East River waterfronts.
Street reference: https://viewing.nyc/media/7fe699774fd92c9c7ff200d074507274/

These are visual approximations, not cadastral land-use or shoreline data.
The source OSM footprint dimensions and street grid remain authoritative.
"""

from __future__ import annotations

import math


REFERENCES = [
    "https://www.aopa.org/news-and-media/all-news/2017/october/16/four-fabulous-flightseeing-tours",
    "https://viewing.nyc/media/7fe699774fd92c9c7ff200d074507274/",
    "https://www.esbnyc.com/about/facts-figures",
    "https://wtc.com/work-place/1wtc/",
    "https://www.skyscrapercenter.com/building/chrysler-building/422",
    "https://www.skyscrapercenter.com/building/wd/969",
]

# Heights include the architectural crown/spire. The renderer must fit its
# crown inside this envelope rather than add it above the requested height.
# These exact names are present in the cached OSM extract.
LANDMARK_HEIGHTS = {
    "Empire State Building": 443.2,
    "One World Trade Center": 541.3,
    "Chrysler Building": 318.9,
    "Woolworth Building": 241.4,
    "30 Hudson Yards": 395.0,
    "Flatiron Building": 86.0,
}


def landmark_height(tags: dict, lon: float = 0.0, lat: float = 0.0,
                    height: float = 0.0) -> float | None:
    """Repair missing/body-only heights while retaining the original footprint."""
    return LANDMARK_HEIGHTS.get(tags.get("name", ""))


def classify(tags: dict, height: float, lon: float, lat: float,
             area: float, feature_id: int) -> str | None:
    """Choose R/C/O, honouring explicit use before district-based fallbacks."""
    kind = tags.get("building", "")
    if tags.get("name") in LANDMARK_HEIGHTS or kind == "office" or tags.get("office"):
        return "O"
    if kind in {"apartments", "residential", "house", "detached", "terrace",
                "dormitory", "semidetached_house"}:
        return "R"
    if kind in {"retail", "hotel", "supermarket", "kiosk"} or tags.get("shop"):
        return "C"
    if kind == "commercial":
        return "O" if height >= 55.0 else "C"
    if kind in {"industrial", "warehouse", "factory", "manufacture",
                "church", "cathedral", "school", "university", "hospital",
                "train_station", "stadium", "parking", "garage", "garages"}:
        return None
    # Inference is deliberately confined to Manhattan: Jersey City and
    # Brooklyn retain the generator's general use mapping.
    midtown = 40.744 <= lat <= 40.767 and -74.005 <= lon <= -73.969
    downtown = 40.702 <= lat <= 40.717 and -74.019 <= lon <= -73.998
    if height >= 65.0 and area >= 350.0 and (midtown or downtown):
        return "O"
    village = 40.718 < lat < 40.744 and -74.011 < lon < -73.979
    if village and height <= 55.0:
        return "C" if feature_id % 7 == 0 and area > 180.0 else "R"
    if midtown and height <= 35.0:
        return "C" if area > 400.0 or feature_id % 4 == 0 else "R"
    return None


def landmarks(project) -> list[tuple]:
    """No duplicate landmarks: all six already have source OSM footprints."""
    return []


# Longitude, latitude, ribbon width in metres. Deliberately conservative
# widths avoid painting over the OSM waterfront buildings. These authored
# corridors supply a readable island silhouette, not survey-grade banks.
_HUDSON = [
    (-74.069, 40.660, 1550.0), (-74.048, 40.689, 1550.0),
    (-74.035, 40.703, 1250.0), (-74.030, 40.718, 1250.0),
    (-74.022, 40.738, 1250.0), (-74.012, 40.756, 1250.0),
    (-74.003, 40.780, 1250.0), (-73.973, 40.835, 1150.0),
]
_EAST = [
    (-74.025, 40.681, 1200.0), (-74.014, 40.697, 850.0),
    (-73.999, 40.706, 650.0), (-73.981, 40.711, 520.0),
    (-73.970, 40.721, 520.0), (-73.967, 40.735, 520.0),
    (-73.963, 40.746, 520.0), (-73.954, 40.762, 440.0),
    (-73.934, 40.785, 380.0), (-73.924, 40.805, 360.0),
]


def waterways(project) -> list[tuple]:
    """Return MPVP ribbons (class 20); replaces the old Hudson-only ribbons."""
    result = []
    for corridor in (_HUDSON, _EAST):
        for a, b in zip(corridor, corridor[1:]):
            result.append((*project(a[0], a[1]), *project(b[0], b[1]),
                           min(a[2], b[2]), 20))
    return result


def background_allowed(x: float, z: float, water_lines: list[tuple],
                       margin: float = 65.0) -> bool:
    """Keep synthetic lots clear of both river corridors, including lot edges."""
    for ax, az, bx, bz, width, _ in water_lines:
        dx, dz = bx - ax, bz - az
        length2 = dx * dx + dz * dz
        t = max(0.0, min(1.0, ((x - ax) * dx + (z - az) * dz) / length2))
        if math.hypot(x - ax - t * dx, z - az - t * dz) < width * .5 + margin:
            return False
    return True
