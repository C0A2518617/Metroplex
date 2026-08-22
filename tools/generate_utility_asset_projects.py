#!/usr/bin/env python3
"""Generate the bundled Phase-1 low-poly utility projects through Asset Commands."""

from __future__ import annotations

import argparse
import json
import subprocess
from pathlib import Path


def material(name: str, texture: str, *, roughness: float = 0.7,
             reflectivity: float = 0.05, alpha_mode: str = "opaque",
             alpha_cutoff: float = 0.5, double_sided: bool = False) -> dict:
    return {
        "op": "upsert_material", "name": name, "texture": texture,
        "reflectivity": reflectivity, "roughness": roughness, "emission": 0,
        "color": [1, 1, 1, 1], "texture_scale_m": 4,
        "alpha_mode": alpha_mode, "alpha_cutoff": alpha_cutoff,
        "double_sided": double_sided,
    }


MATERIALS = [
    material("Concrete", "concrete001", roughness=0.86, reflectivity=0.02),
    material("IronPlate", "iron_plate", roughness=0.52, reflectivity=0.18),
    material("Fence", "iron_fence", roughness=0.72, reflectivity=0.08,
             alpha_mode="mask", alpha_cutoff=0.42, double_sided=True),
    material("Roof", "totan", roughness=0.62, reflectivity=0.12),
    material("Asphalt", "asphalt001", roughness=0.92, reflectivity=0.01),
    material("Window", "window03_dark", roughness=0.38, reflectivity=0.24),
]


def obj(name: str, kind: str, position: list[float], dimensions: list[float],
        material_name: str, *, rotation: list[float] | None = None,
        count: list[int] | None = None, spacing: list[float] | None = None,
        segments: int | None = None) -> dict:
    value = {
        "op": "upsert_object", "name": name, "kind": kind,
        "position": position, "rotation": rotation or [0, 0, 0],
        "dimensions": dimensions, "materials": material_name,
    }
    if count is not None:
        value["array_count"] = count
    if spacing is not None:
        value["array_spacing"] = spacing
    if segments is not None:
        value["segments"] = segments
    return value


def fenced(width: float, depth: float) -> list[dict]:
    height = 2.2
    return [
        obj("Fence North", "plane", [0, height / 2, -depth / 2],
            [width, 1, height], "Fence", rotation=[90, 0, 0]),
        obj("Fence South", "plane", [0, height / 2, depth / 2],
            [width, 1, height], "Fence", rotation=[90, 0, 0]),
        obj("Fence West", "plane", [-width / 2, height / 2, 0],
            [depth, 1, height], "Fence", rotation=[90, 90, 0]),
        obj("Fence East", "plane", [width / 2, height / 2, 0],
            [depth, 1, height], "Fence", rotation=[90, 90, 0]),
    ]


def models() -> list[tuple[str, str, list[dict]]]:
    coal = [
        obj("Turbine Hall", "box", [-5, 5, 0], [20, 10, 14], "IronPlate"),
        obj("Boiler House", "box", [9, 8, 0], [8, 16, 12], "Roof"),
        obj("Coal Bunker", "box", [-7, 2, 11], [16, 4, 6], "Asphalt"),
        obj("Stack", "cylinder", [14, 15, 4], [3.2, 30, 3.2], "IronPlate", segments=12),
    ] + fenced(38, 30)
    oil = [
        obj("Tank Farm", "cylinder", [-8, 4, -7], [8, 8, 8], "IronPlate",
            count=[2, 1, 2], spacing=[11, 0, 11], segments=16),
        obj("Generator Hall", "box", [10, 4, 5], [12, 8, 15], "Roof"),
        obj("Exhaust Stack", "cylinder", [14, 12, -7], [2.4, 24, 2.4], "IronPlate", segments=12),
    ] + fenced(40, 34)
    nuclear = [
        obj("Reactor Containment", "cylinder", [-8, 8, 0], [15, 16, 15], "Concrete", segments=20),
        obj("Containment Cap", "cylinder", [-8, 17, 0], [10, 3, 10], "IronPlate", segments=20),
        obj("Turbine Hall", "box", [9, 5, 0], [18, 10, 13], "IronPlate"),
        obj("Cooling Towers", "cylinder", [-5, 10, 16], [11, 20, 11], "Concrete",
            count=[2, 1, 1], spacing=[15, 0, 0], segments=20),
    ] + fenced(48, 48)
    solar = [
        obj("Solar Panels", "plane", [-10, 2.4, -12], [5.5, 1, 3], "IronPlate",
            rotation=[-12, 0, 0], count=[5, 1, 7], spacing=[5, 0, 4],),
        obj("Inverter House", "box", [14, 2, 13], [8, 4, 6], "IronPlate"),
    ] + fenced(48, 38)
    wind = [
        obj("Tower", "cylinder", [0, 14, 0], [1.5, 28, 1.5], "IronPlate", segments=12),
        obj("Nacelle", "box", [0, 28.5, 0], [4.8, 2.0, 2.0], "IronPlate"),
        obj("Blade A", "box", [0, 34, 0.8], [0.55, 11, 0.28], "IronPlate"),
        obj("Blade B", "box", [-4.75, 25.75, 0.8], [0.55, 11, 0.28], "IronPlate", rotation=[0, 0, 60]),
        obj("Blade C", "box", [4.75, 25.75, 0.8], [0.55, 11, 0.28], "IronPlate", rotation=[0, 0, -60]),
    ]
    water_tower = [
        obj("Tank", "cylinder", [0, 17, 0], [11, 7, 11], "IronPlate", segments=16),
        obj("Legs", "cylinder", [-3.2, 7, -3.2], [0.75, 14, 0.75], "IronPlate",
            count=[2, 1, 2], spacing=[6.4, 0, 6.4], segments=8),
        obj("Service Hut", "box", [8, 2, 0], [6, 4, 7], "Concrete"),
    ] + fenced(26, 24)
    water_pump = [
        obj("Pump Hall", "box", [0, 3, 0], [14, 6, 10], "IronPlate"),
        obj("Intake Pumps", "cylinder", [-4, 1.5, 8], [3, 3, 3], "IronPlate",
            count=[3, 1, 1], spacing=[4, 0, 0], segments=12),
        obj("Control Room", "box", [8, 2.5, 0], [5, 5, 7], "Window"),
    ] + fenced(28, 25)
    sewage_pump = [
        obj("Wet Well", "cylinder", [-4, 2, 0], [8, 4, 8], "Concrete", segments=16),
        obj("Pump House", "box", [5, 3, 0], [10, 6, 9], "IronPlate"),
        obj("Vent", "cylinder", [8, 7, 2], [1.2, 8, 1.2], "IronPlate", segments=8),
    ] + fenced(25, 20)
    treatment = [
        obj("Settling Basins", "cylinder", [-8, 1.5, -6], [10, 3, 10], "Concrete",
            count=[2, 1, 2], spacing=[13, 0, 13], segments=20),
        obj("Treatment Hall", "box", [14, 4, 0], [12, 8, 20], "IronPlate"),
        obj("Digesters", "cylinder", [-1.5, 4, 16], [7, 8, 7], "IronPlate",
            count=[2, 1, 1], spacing=[10, 0, 0], segments=16),
    ] + fenced(48, 44)
    landfill = [
        obj("Waste Cells", "box", [-10, 1.5, -7], [16, 3, 12], "Asphalt",
            count=[2, 1, 2], spacing=[18, 0, 14]),
        obj("Gate House", "box", [13, 2, 14], [7, 4, 5], "IronPlate"),
        obj("Leachate Tank", "cylinder", [14, 2.5, -13], [5, 5, 5], "IronPlate", segments=12),
    ] + fenced(48, 40)
    incinerator = [
        obj("Tipping Hall", "box", [-6, 5, 0], [20, 10, 16], "IronPlate"),
        obj("Boiler Hall", "box", [9, 7, 0], [10, 14, 13], "Roof"),
        obj("Flue Stack", "cylinder", [14, 17, 7], [3, 34, 3], "IronPlate", segments=12),
        obj("Ash Bunker", "box", [-7, 2.5, 12], [14, 5, 6], "Concrete"),
    ] + fenced(40, 34)
    return [
        ("coal_power_plant", "Coal Power Plant", coal),
        ("oil_power_plant", "Oil Power Plant", oil),
        ("nuclear_power_plant", "Nuclear Power Plant", nuclear),
        ("mega_solar", "Mega Solar Farm", solar),
        ("wind_turbine", "Wind Turbine", wind),
        ("water_tower", "Water Tower", water_tower),
        ("water_pump_station", "Water Pump Station", water_pump),
        ("sewage_pump_station", "Sewage Pump Station", sewage_pump),
        ("sewage_treatment_plant", "Sewage Treatment Plant", treatment),
        ("landfill", "Landfill", landfill),
        ("waste_incinerator", "Waste Incinerator", incinerator),
    ]


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--cli", type=Path, required=True)
    parser.add_argument("--asset-root", type=Path, required=True)
    parser.add_argument("--output-root", type=Path, required=True)
    parser.add_argument("--command-root", type=Path)
    args = parser.parse_args()
    args.output_root.mkdir(parents=True, exist_ok=True)
    command_root = args.command_root or args.output_root
    command_root.mkdir(parents=True, exist_ok=True)
    for index, (slug, display_name, objects) in enumerate(models(), start=1):
        uuid = f"a551{index:04x}-7500{index:04x}-b100{index:04x}-c000{index:04x}"
        commands = [{
            "op": "new", "name": display_name, "asset_type": "infrastructure",
            "id": uuid,
            "provenance": "Metroplex procedural low-poly utility set",
        }, {
            "op": "set_asset", "preview_camera": "orbit:42,28,55",
            "thumbnail": f"bundled/utilities/{slug}",
        }, *MATERIALS, *objects]
        command_path = command_root / f"{slug}.commands.json"
        project_path = args.output_root / f"{slug}.massetproj"
        command_path.write_text(json.dumps({"version": 1, "commands": commands},
                                           ensure_ascii=False, indent=2) + "\n",
                                encoding="utf-8")
        subprocess.run([
            str(args.cli), "apply", str(command_path), str(project_path),
            "--asset-root", str(args.asset_root),
        ], check=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
