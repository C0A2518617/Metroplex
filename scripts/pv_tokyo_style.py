"""Tokyo PV typology and small, footprint-contained landmark supplements.

These are stylized massing aids, not measured architectural models. Positions
come exclusively from the cached OSM footprints. Image references were searched
and visually reviewed on 2026-09-25; no reference photograph is redistributed.
"""

from __future__ import annotations

import math


REFERENCES = [
    {"title": "Shinjuku skyline / Mode Gakuen Cocoon Tower (Shimizu)",
     "url": "https://www.shimz.co.jp/mokkou/works/detail/index.html?id=35",
     "image": "https://www.shimz.co.jp/mokkou/works/images/img_35-02.jpg",
     "observed": "Widely spaced office slabs, government twin crowns, pale facades, rounded Cocoon, dense low roofs."},
    {"title": "Shibuya aerial (Morimoto; January 2019 photograph with image processing)",
     "url": "https://www.morimoto-real.co.jp/shinchiku/pa-shibuyashinsen/shibuya/index.html",
     "image": "https://www.morimoto-real.co.jp/shinchiku/pa-shibuyashinsen/shibuya/img/shibuya_i01.jpg",
     "observed": "Station-centered glass towers and deep retail podiums surrounded by fine-grained mid-rise commercial blocks."},
    {"title": "Tokyo Metropolitan Government official building guide",
     "url": "https://www.yokoso.metro.tokyo.lg.jp/kengaku/pdf/190423_tokyo-info_JP_web.pdf",
     "observed": "Main Building 1 approximately 243 m; Main Building 2 approximately 163 m."},
    {"title": "Council on Vertical Urbanism / Cocoon Tower",
     "url": "https://www.skyscrapercenter.com/building/id/1596",
     "observed": "Architectural height 203.7 m, 50 floors."},
]

# Identifiers identify existing source footprints, never substitute coordinates.
GOVERNMENT_MAIN = 89877471
GOVERNMENT_SECOND = 89877420
COCOON = 145495557
OFFICE_LANDMARKS = {
    GOVERNMENT_MAIN, GOVERNMENT_SECOND, COCOON,
    137626285, 137626356, 145495565, 312900232,
    153148303, 230341831, 230341832,
}


def classify(tags: dict, height: float, lon: float, lat: float,
             area: float, feature_id: int) -> str | None:
    """Choose visual R/C/O typology while respecting explicit OSM uses.

    Unlabelled small buildings around railway stations read as narrow commercial
    streets, western Shinjuku large slabs read as offices, and the lower fabric
    beyond those districts reads as residential. This is visual inference only.
    """
    kind = tags.get("building", "")
    if kind in {"apartments", "residential", "house", "detached", "terrace",
                "semidetached_house", "bungalow", "dormitory"}:
        return "R"
    if tags.get("office") or kind in {"office", "government"} or feature_id in OFFICE_LANDMARKS:
        return "O"
    if tags.get("shop") or tags.get("tourism") == "hotel" or kind in {
            "retail", "commercial", "hotel", "supermarket", "kiosk"}:
        return "C"
    if kind in {"industrial", "warehouse", "factory", "manufacture",
                "church", "temple", "shrine", "school", "hospital",
                "train_station", "transportation", "stadium", "sports_hall"}:
        return None
    # Nishi-Shinjuku office core: west of the rail corridor, not Kabukicho.
    if 139.6855 <= lon <= 139.6981 and 35.6845 <= lat <= 35.6985:
        if height >= 45.0 or area >= 1600.0:
            return "O"
    shinjuku = ((lon - 139.7007) * 90_400.0) ** 2 + ((lat - 35.6917) * 110_540.0) ** 2
    shibuya = ((lon - 139.7016) * 90_400.0) ** 2 + ((lat - 35.6588) * 110_540.0) ** 2
    if min(shinjuku, shibuya) < 680.0 ** 2:
        return "O" if height >= 65.0 and area >= 500.0 else "C"
    # Office corridors east of Shibuya / Aoyama; retain the dense low-rise belt.
    if height >= 45.0 and area >= 650.0:
        return "O"
    if height <= 19.0 and area <= 450.0:
        return "R"
    return None


def height_override(tags: dict, feature_id: int) -> float | None:
    """Correct the one famous tower whose cache supplies floors but no height."""
    if feature_id == COCOON and not tags.get("height"):
        return 203.7
    return None


def landmark_parts(feature_id: int, record: tuple) -> list[tuple]:
    """Return a few ground-rooted solids inside an existing footprint rectangle.

    Government OSM ways describe the low connecting body. Two inset crowns
    recover the visible north/south split without expanding the footprint.
    Nested volumes provide stepped shoulders without a new binary format.
    """
    if feature_id not in {GOVERNMENT_MAIN, GOVERNMENT_SECOND}:
        return []
    x, z, width, depth, angle, base_height, _use = record
    cosine, sine = math.cos(angle), math.sin(angle)

    def part(u: float, v: float, w: float, d: float, h: float) -> tuple:
        return (x + u * cosine - v * sine,
                z + u * sine + v * cosine, w, d, angle, h, 68)

    # Select the axis most aligned with north, independent of rectangle winding.
    along_width = abs(sine) >= abs(cosine)
    result = []
    if feature_id == GOVERNMENT_MAIN and base_height < 210.0:
        for sign in (-1.0, 1.0):
            for span, cross, h in ((.30, .65, 211.0), (.24, .52, 233.0), (.18, .43, 243.0)):
                if along_width:
                    result.append(part(sign * width * .25, 0.0, width * span, depth * cross, h))
                else:
                    result.append(part(0.0, sign * depth * .25, width * cross, depth * span, h))
    elif feature_id == GOVERNMENT_SECOND and base_height < 145.0:
        result.extend((part(0.0, 0.0, width * .70, depth * .70, 127.0),
                       part(0.0, 0.0, width * .50, depth * .50, 149.0),
                       part(0.0, 0.0, width * .34, depth * .34, 163.0)))
    return result


def landmarks(project) -> list[tuple]:
    """All focal Tokyo landmarks already exist in OSM: add no duplicate lots."""
    return []
