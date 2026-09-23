#!/usr/bin/env python3
"""Generate the bundled Phase-1 low-poly utility projects through Asset Commands."""

from __future__ import annotations

import argparse
import json
import subprocess
from pathlib import Path

from utility_detail_models import detailed_models, export_runtime_header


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
AVIATION_BEACON = material("AviationBeacon", "window01_light",
                           roughness=0.24, reflectivity=0.30)
AVIATION_BEACON["emission"] = 3.0
AVIATION_BEACON["color"] = [1.0, 0.08, 0.03, 1.0]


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
        obj("Site Apron", "box", [0, 0.12, 0], [46, 0.24, 38], "Asphalt"),
        obj("Turbine Hall", "box", [-7, 5, -1], [20, 10, 16], "IronPlate"),
        obj("Turbine Hall Roof", "box", [-7, 10.4, -1], [21, 0.8, 17], "Roof"),
        obj("Turbine Window Ribbon", "plane", [-7, 5.3, 7.05], [14, 1, 4.2],
            "Window", rotation=[90, 0, 0]),
        obj("Boiler House", "box", [10, 8, -1], [11, 16, 14], "Concrete"),
        obj("Boiler House Roof", "box", [10, 16.4, -1], [12, 0.8, 15], "Roof"),
        obj("Coal Bunker", "box", [-11, 2.2, 13], [18, 4.4, 8], "Asphalt"),
        obj("Coal Conveyor Gallery", "box", [0, 9, 8], [23, 1.5, 2.2], "IronPlate"),
        obj("Conveyor Supports", "cylinder", [-8, 4.5, 8], [0.6, 9, 0.6],
            "IronPlate", count=[4, 1, 1], spacing=[5.3, 0, 0], segments=8),
        obj("Flue Stack", "cylinder", [18, 15, 7], [3.2, 30, 3.2],
            "IronPlate", segments=16),
        obj("Flue Stack Cap", "cylinder", [18, 30.4, 7], [4.0, 0.8, 4.0],
            "Roof", segments=16),
        obj("Flue Stack Bands", "cylinder", [18, 7, 7], [3.55, 0.65, 3.55],
            "Roof", count=[1, 3, 1], spacing=[0, 7, 0], segments=16),
        obj("Cooling Fan Casings", "cylinder", [-16, 2.0, -14], [3.5, 4, 3.5],
            "Concrete", count=[3, 1, 1], spacing=[5, 0, 0], segments=12),
        obj("Transformer Yard", "box", [8, 1.3, -14], [3.0, 2.6, 2.5],
            "IronPlate", count=[3, 1, 1], spacing=[4.0, 0, 0]),
        obj("Steam Header", "cylinder", [0, 11.5, -7], [0.9, 25, 0.9],
            "IronPlate", rotation=[0, 0, 90], segments=10),
        obj("Control Room", "box", [-18, 2.6, -5], [6, 5.2, 7], "Window"),
    ] + fenced(50, 42)
    oil = [
        obj("Tank Farm", "cylinder", [-8, 4, -7], [8, 8, 8], "IronPlate",
            count=[2, 1, 2], spacing=[11, 0, 11], segments=16),
        # A concrete bund and a simple raised transfer header make the tank
        # farm read as an operating fuel yard instead of four loose drums.
        obj("Tank Farm Bund", "box", [-8, 0.3, -7], [25, 0.6, 24], "Concrete"),
        obj("Fuel Transfer Header", "cylinder", [0, 7.0, -7], [0.8, 13, 0.8],
            "IronPlate", rotation=[0, 0, 90], segments=10),
        obj("Pipe Rack Posts", "cylinder", [-1, 2.7, -7], [0.45, 5.4, 0.45],
            "IronPlate", count=[2, 1, 1], spacing=[5, 0, 0], segments=8),
        obj("Generator Hall", "box", [10, 4, 5], [12, 8, 15], "Roof"),
        obj("Control Room", "box", [10, 2.8, 11], [5, 5.6, 4], "Window"),
        obj("Transformer Yard", "box", [3, 1.2, 12], [3, 2.4, 2.4], "IronPlate",
            count=[2, 1, 1], spacing=[4.5, 0, 0]),
        obj("Exhaust Stack", "cylinder", [14, 12, -7], [2.4, 24, 2.4], "IronPlate", segments=12),
        obj("Exhaust Stack Cap", "cylinder", [14, 24.5, -7], [3.0, 0.8, 3.0],
            "IronPlate", segments=12),
    ] + fenced(40, 34)
    nuclear = [
        obj("Security Apron", "box", [0, 0.12, -18], [48, 0.24, 10], "Asphalt"),
        obj("Reactor Base", "cylinder", [-13, 0.7, 0], [19, 1.4, 19],
            "Concrete", segments=24),
        obj("Reactor Containment", "cylinder", [-13, 9.5, 0], [15, 19, 15],
            "Concrete", segments=24),
        obj("Containment Cap", "cylinder", [-13, 20.0, 0], [10.5, 2.0, 10.5],
            "IronPlate", segments=24),
        obj("Containment Service Ring", "cylinder", [-13, 12.5, 0], [16.8, 0.8, 16.8],
            "Roof", segments=24),
        obj("Turbine Hall", "box", [8, 5, -3], [22, 10, 14], "IronPlate"),
        obj("Turbine Hall Roof", "box", [8, 10.4, -3], [23, 0.8, 15], "Roof"),
        obj("Turbine Window Ribbon", "plane", [8, 5.2, 4.05], [15, 1, 4],
            "Window", rotation=[90, 0, 0]),
        obj("Cooling Towers", "cylinder", [-9, 12, 18], [11, 24, 11], "Concrete",
            count=[2, 1, 1], spacing=[18, 0, 0], segments=24),
        obj("Cooling Tower Collars", "cylinder", [-9, 18, 18], [11.8, 1.0, 11.8],
            "Roof", count=[2, 1, 1], spacing=[18, 0, 0], segments=24),
        obj("Cooling Water Header", "cylinder", [0, 3.0, 12], [0.9, 18, 0.9],
            "IronPlate", rotation=[0, 0, 90], segments=10),
        obj("Auxiliary Building", "box", [19, 3, 11], [8, 6, 10], "Concrete"),
        obj("Auxiliary Building Roof", "box", [19, 6.35, 11], [8.6, 0.7, 10.6], "Roof"),
        obj("Transformer Yard", "box", [10, 1.3, -19], [3, 2.6, 2.6],
            "IronPlate", count=[3, 1, 1], spacing=[4.2, 0, 0]),
        obj("Emergency Generators", "box", [-24, 1.5, -17], [3.2, 3, 5],
            "IronPlate", count=[2, 1, 1], spacing=[4.5, 0, 0]),
        obj("Security Checkpoint", "box", [0, 1.6, -23], [6, 3.2, 4], "Window"),
    ] + fenced(60, 54)
    solar = [
        obj("Service Lane", "box", [24, 0.10, 1], [7, 0.20, 42], "Asphalt"),
        obj("North Panel Tables", "plane", [-19, 2.5, -17], [5.2, 1, 3.4], "Window",
            rotation=[-14, 0, 0], count=[7, 1, 4], spacing=[5.7, 0, 5.0]),
        obj("South Panel Tables", "plane", [-19, 2.5, 4], [5.2, 1, 3.4], "Window",
            rotation=[-14, 0, 0], count=[7, 1, 4], spacing=[5.7, 0, 5.0]),
        obj("North Tracker Posts", "cylinder", [-19, 1.15, -17], [0.28, 2.3, 0.28],
            "IronPlate", count=[7, 1, 4], spacing=[5.7, 0, 5.0], segments=8),
        obj("South Tracker Posts", "cylinder", [-19, 1.15, 4], [0.28, 2.3, 0.28],
            "IronPlate", count=[7, 1, 4], spacing=[5.7, 0, 5.0], segments=8),
        obj("Combiner Boxes", "box", [-19, 0.8, 1], [0.7, 1.6, 0.6],
            "IronPlate", count=[7, 1, 1], spacing=[5.7, 0, 0]),
        obj("Inverter Skids", "box", [23, 1.2, -13], [4.5, 2.4, 3.2],
            "IronPlate", count=[1, 1, 4], spacing=[0, 0, 8.0]),
        obj("Inverter Sunshades", "box", [23, 2.65, -13], [5.0, 0.5, 3.7],
            "Roof", count=[1, 1, 4], spacing=[0, 0, 8.0]),
        obj("Main Transformer", "box", [18, 1.6, 20], [5.0, 3.2, 4.5], "Concrete"),
        obj("Switchgear", "box", [8, 1.2, 20], [3.0, 2.4, 2.4],
            "IronPlate", count=[2, 1, 1], spacing=[4.0, 0, 0]),
        obj("Substation Posts", "cylinder", [-4, 2.5, 20], [0.35, 5.0, 0.35],
            "IronPlate", count=[3, 1, 1], spacing=[3.5, 0, 0], segments=8),
        obj("Substation Bus", "cylinder", [-0.5, 5.1, 20], [0.32, 7.0, 0.32],
            "IronPlate", rotation=[0, 0, 90], segments=8),
        obj("Control Hut", "box", [-25, 2.0, 19], [6, 4, 6], "Concrete"),
        obj("Control Hut Roof", "box", [-25, 4.35, 19], [6.6, 0.7, 6.6], "Roof"),
    ] + fenced(62, 50)
    wind = [
        obj("Foundation Pad", "cylinder", [0, 0.35, 0], [8, 0.7, 8],
            "Concrete", segments=20),
        obj("Tower Lower", "cylinder", [0, 8.5, 0], [2.8, 17, 2.8],
            "IronPlate", segments=16),
        obj("Tower Upper", "cylinder", [0, 23.5, 0], [1.9, 13, 1.9],
            "IronPlate", segments=16),
        obj("Tower Access Door", "box", [0, 1.8, 1.45], [1.1, 2.4, 0.18], "Window"),
        obj("Nacelle", "box", [0, 30.5, 0], [5.5, 2.4, 2.3], "IronPlate"),
        obj("Rotor Hub", "cylinder", [0, 30.5, 1.8], [2.2, 2.8, 2.2],
            "IronPlate", rotation=[90, 0, 0], segments=16),
        obj("Blade A", "box", [0, 37.0, 3.1], [0.7, 13, 0.35], "IronPlate"),
        obj("Blade B", "box", [-5.63, 27.25, 3.1], [0.7, 13, 0.35],
            "IronPlate", rotation=[0, 0, 120]),
        obj("Blade C", "box", [5.63, 27.25, 3.1], [0.7, 13, 0.35],
            "IronPlate", rotation=[0, 0, -120]),
        obj("Blade A Tip", "box", [0, 42.2, 3.15], [0.85, 2.6, 0.45], "Roof"),
        obj("Blade B Tip", "box", [-10.13, 24.65, 3.15], [0.85, 2.6, 0.45],
            "Roof", rotation=[0, 0, 120]),
        obj("Blade C Tip", "box", [10.13, 24.65, 3.15], [0.85, 2.6, 0.45],
            "Roof", rotation=[0, 0, -120]),
        obj("Aviation Beacon", "cylinder", [0, 32.15, -0.4], [0.45, 0.7, 0.45],
            "AviationBeacon", segments=10),
        obj("Transformer Plinth", "box", [7, 0.3, 2], [5, 0.6, 4], "Concrete"),
        obj("Pad Transformer", "box", [7, 1.5, 2], [3.5, 2.4, 2.8], "IronPlate"),
        obj("Crane Hardstand", "box", [0, 0.10, -10], [18, 0.20, 12], "Asphalt"),
        obj("Access Track", "box", [0, 0.08, -24], [5, 0.16, 22], "Asphalt"),
        obj("Cable Marker Posts", "cylinder", [4, 0.7, -18], [0.25, 1.4, 0.25],
            "Roof", count=[1, 1, 4], spacing=[0, 0, 4], segments=8),
    ]
    large_wind = [
        obj("Foundation Pad", "cylinder", [0, 0.7, 0], [13, 1.4, 13],
            "Concrete", segments=24),
        obj("Tower Lower", "cylinder", [0, 15, 0], [5.4, 30, 5.4],
            "IronPlate", segments=20),
        obj("Tower Middle", "cylinder", [0, 45, 0], [4.0, 30, 4.0],
            "IronPlate", segments=20),
        obj("Tower Upper", "cylinder", [0, 71, 0], [2.7, 22, 2.7],
            "IronPlate", segments=20),
        obj("Tower Access Door", "box", [0, 2.2, 2.75], [1.5, 3.0, 0.22],
            "Window"),
        obj("Yaw Deck Collar", "cylinder", [0, 82.25, 0], [3.4, 0.7, 3.4],
            "Roof", segments=20),
        obj("Nacelle", "box", [0, 84.0, -0.6], [11.0, 4.0, 4.2],
            "IronPlate"),
        obj("Nacelle Cooling Grille", "plane", [0, 84.0, -2.72], [6.0, 1, 1.8],
            "Window", rotation=[90, 0, 0]),
        obj("Rotor Hub", "cylinder", [0, 84.0, 3.2], [3.8, 5.0, 3.8],
            "IronPlate", rotation=[90, 0, 0], segments=20),
        obj("Blade A", "box", [0, 104.0, 5.8], [1.4, 40, 0.55],
            "IronPlate"),
        obj("Blade B", "box", [-17.32, 74.0, 5.8], [1.4, 40, 0.55],
            "IronPlate", rotation=[0, 0, 120]),
        obj("Blade C", "box", [17.32, 74.0, 5.8], [1.4, 40, 0.55],
            "IronPlate", rotation=[0, 0, -120]),
        obj("Blade A Tip", "box", [0, 120.0, 5.82], [0.85, 8.0, 0.42],
            "Roof"),
        obj("Blade B Tip", "box", [-31.18, 66.0, 5.82], [0.85, 8.0, 0.42],
            "Roof", rotation=[0, 0, 120]),
        obj("Blade C Tip", "box", [31.18, 66.0, 5.82], [0.85, 8.0, 0.42],
            "Roof", rotation=[0, 0, -120]),
        obj("Aviation Beacon", "cylinder", [0, 86.35, -1.2], [0.65, 0.7, 0.65],
            "AviationBeacon", segments=10),
        obj("Transformer Plinth", "box", [11, 0.4, 4], [7.5, 0.8, 5.5],
            "Concrete"),
        obj("Pad Transformer", "box", [11, 2.0, 4], [5.2, 3.2, 3.8],
            "IronPlate"),
        obj("Switchgear Cabinets", "box", [-10, 1.6, 5], [2.4, 3.2, 1.8],
            "IronPlate", count=[3, 1, 1], spacing=[3.1, 0, 0]),
        obj("Crane Hardstand", "box", [0, 0.12, -14], [30, 0.24, 20],
            "Asphalt"),
        obj("Access Track", "box", [0, 0.10, -26], [6, 0.20, 18],
            "Asphalt"),
        obj("Cable Marker Posts", "cylinder", [4.5, 0.8, -30], [0.28, 1.6, 0.28],
            "Roof", count=[1, 1, 5], spacing=[0, 0, 4], segments=8),
    ]
    water_tower = [
        obj("Tank", "cylinder", [0, 17, 0], [11, 7, 11], "IronPlate", segments=16),
        obj("Tank Collar", "cylinder", [0, 13.6, 0], [11.6, 0.6, 11.6],
            "IronPlate", segments=16),
        obj("Tank Roof", "cylinder", [0, 21.0, 0], [9.8, 1.2, 9.8],
            "IronPlate", segments=16),
        obj("Legs", "cylinder", [-3.2, 7, -3.2], [0.75, 14, 0.75], "IronPlate",
            count=[2, 1, 2], spacing=[6.4, 0, 6.4], segments=8),
        obj("Leg Braces", "box", [0, 7.0, -3.2], [0.35, 8.8, 0.35], "IronPlate",
            rotation=[0, 0, 28], count=[2, 1, 1], spacing=[0, 0, 6.4]),
        obj("Tank Ladder", "box", [5.1, 7.8, 0], [0.35, 12, 0.25], "IronPlate"),
        obj("Outlet Pipe", "cylinder", [3.5, 1.1, 0], [0.55, 7, 0.55],
            "IronPlate", rotation=[0, 0, 90], segments=8),
        obj("Service Hut", "box", [8, 2, 0], [6, 4, 7], "Concrete"),
        obj("Service Hut Roof", "box", [8, 4.35, 0], [6.5, 0.7, 7.5], "Roof"),
    ] + fenced(26, 24)
    water_pump = [
        obj("Site Apron", "box", [0, 0.10, 0], [38, 0.20, 32], "Asphalt"),
        obj("Pump Hall", "box", [4, 3.5, 0], [16, 7, 12], "IronPlate"),
        obj("Pump Hall Roof", "box", [4, 7.35, 0], [17, 0.7, 13], "Roof"),
        obj("Pump Hall Window Ribbon", "plane", [4, 4.0, 6.05], [10, 1, 2.8],
            "Window", rotation=[90, 0, 0]),
        obj("Intake Basin", "box", [-11, 0.65, 8], [12, 1.3, 10], "Concrete"),
        obj("Intake Basin Water", "plane", [-11, 1.32, 8], [10.5, 1, 8.5], "Window"),
        obj("Intake Pump Casings", "cylinder", [-14, 2.1, 8], [3, 3, 3],
            "IronPlate", count=[3, 1, 1], spacing=[3.2, 0, 0], segments=12),
        obj("Suction Header", "cylinder", [-11, 3.7, 4], [0.75, 9, 0.75],
            "IronPlate", rotation=[0, 0, 90], segments=10),
        obj("Discharge Header", "cylinder", [-3, 5.2, -6.5], [0.85, 22, 0.85],
            "IronPlate", rotation=[0, 0, 90], segments=10),
        obj("Pump Risers", "cylinder", [-14, 3.7, 5.2], [0.6, 5.0, 0.6],
            "IronPlate", count=[3, 1, 1], spacing=[3.2, 0, 0], segments=8),
        obj("Valve Actuators", "cylinder", [-14, 5.7, -6.5], [1.25, 1.0, 1.25],
            "Roof", count=[3, 1, 1], spacing=[3.2, 0, 0], segments=10),
        obj("Control Room", "box", [14, 2.5, -8], [7, 5, 7], "Concrete"),
        obj("Control Room Roof", "box", [14, 5.35, -8], [7.6, 0.7, 7.6], "Roof"),
        obj("Transformer", "box", [-15, 1.4, -10], [3.5, 2.8, 3], "IronPlate"),
        obj("Gate Apron", "box", [0, 0.13, -15], [10, 0.26, 5], "Concrete"),
    ] + fenced(42, 36)
    sewage_pump = [
        obj("Site Apron", "box", [0, 0.10, 0], [32, 0.20, 26], "Asphalt"),
        obj("Wet Well", "cylinder", [-7, 2.0, 2], [9, 4, 9], "Concrete", segments=20),
        obj("Wet Well Rim", "cylinder", [-7, 4.15, 2], [9.8, 0.5, 9.8],
            "IronPlate", segments=20),
        obj("Access Covers", "cylinder", [-8.5, 4.45, 2], [2.1, 0.25, 2.1],
            "Asphalt", count=[2, 1, 1], spacing=[3, 0, 0], segments=16),
        obj("Pump House", "box", [7, 3.2, 1], [11, 6.4, 10], "IronPlate"),
        obj("Pump House Roof", "box", [7, 6.75, 1], [11.8, 0.7, 10.8], "Roof"),
        obj("Service Door", "plane", [7, 3.1, 6.05], [3.2, 1, 4.5],
            "Window", rotation=[90, 0, 0]),
        obj("Inlet Sewer", "cylinder", [-13, 1.4, 2], [1.2, 10, 1.2],
            "IronPlate", rotation=[0, 0, 90], segments=12),
        obj("Force Main", "cylinder", [4, 4.8, -6], [0.8, 19, 0.8],
            "IronPlate", rotation=[0, 0, 90], segments=10),
        obj("Pump Risers", "cylinder", [-9, 4.5, -1], [0.55, 5, 0.55],
            "IronPlate", count=[3, 1, 1], spacing=[2.0, 0, 0], segments=8),
        obj("Valve Chamber", "box", [-5, 1.2, -8], [10, 2.4, 5], "Concrete"),
        obj("Valve Actuators", "cylinder", [-8, 2.9, -8], [1.2, 1.0, 1.2],
            "Roof", count=[3, 1, 1], spacing=[3, 0, 0], segments=10),
        obj("Odor Control Tank", "cylinder", [13, 3.0, -7], [4.5, 6, 4.5],
            "IronPlate", segments=16),
        obj("Odor Control Skid", "box", [8, 1.2, -8], [4, 2.4, 3], "Concrete"),
        obj("Vent Stack", "cylinder", [12, 8.0, 4], [1.2, 12, 1.2],
            "IronPlate", segments=10),
        obj("Control Cabinet", "box", [13, 1.5, 8], [2.5, 3, 1.8], "Window"),
    ] + fenced(36, 30)
    treatment = [
        obj("Settling Basins", "cylinder", [-8, 1.5, -6], [10, 3, 10], "Concrete",
            count=[2, 1, 2], spacing=[13, 0, 13], segments=20),
        obj("Basin Water", "cylinder", [-8, 3.08, -6], [8.7, 0.12, 8.7], "Window",
            count=[2, 1, 2], spacing=[13, 0, 13], segments=20),
        obj("Basin Service Bridges", "box", [-8, 3.35, -6], [9.4, 0.35, 0.45],
            "IronPlate", count=[2, 1, 2], spacing=[13, 0, 13]),
        obj("Treatment Hall", "box", [14, 4, 0], [12, 8, 20], "IronPlate"),
        obj("Treatment Hall Roof", "box", [14, 8.25, 0], [12.5, 0.5, 8.5], "Roof"),
        obj("Treatment Vent", "cylinder", [14, 12.5, 0], [1.0, 5, 1.0],
            "IronPlate", segments=8),
        obj("Digesters", "cylinder", [-1.5, 4, 16], [7, 8, 7], "IronPlate",
            count=[2, 1, 1], spacing=[10, 0, 0], segments=16),
        obj("Digester Collars", "cylinder", [-1.5, 8.25, 16], [7.6, 0.5, 7.6],
            "IronPlate", count=[2, 1, 1], spacing=[10, 0, 0], segments=16),
        obj("Digester Header", "cylinder", [3.5, 8.8, 16], [0.55, 9, 0.55],
            "IronPlate", rotation=[0, 0, 90], segments=10),
        obj("Service Yard", "box", [8, 0.15, -15], [24, 0.3, 8], "Asphalt"),
    ] + fenced(48, 44)
    landfill = [
        obj("Waste Cells", "box", [-10, 1.5, -7], [16, 3, 12], "Asphalt",
            count=[2, 1, 2], spacing=[18, 0, 14]),
        obj("Waste Cell Berms", "box", [-10, 3.9, -7], [12, 1.8, 9], "Asphalt",
            count=[2, 1, 2], spacing=[18, 0, 14]),
        obj("Gate House", "box", [13, 2, 14], [7, 4, 5], "IronPlate"),
        obj("Gate House Roof", "box", [13, 4.3, 14], [7.5, 0.6, 5.5], "Roof"),
        obj("Leachate Tank", "cylinder", [14, 2.5, -13], [5, 5, 5], "IronPlate", segments=12),
        obj("Leachate Pond", "cylinder", [6, 0.12, -13], [8, 0.24, 5], "Window", segments=12),
        obj("Leachate Header", "cylinder", [10, 5.0, -13], [0.4, 8, 0.4],
            "IronPlate", rotation=[0, 0, 90], segments=8),
        obj("Truck Apron", "box", [10, 0.15, 10], [15, 0.3, 7], "Asphalt"),
    ] + fenced(48, 40)
    incinerator = [
        obj("Tipping Hall", "box", [-6, 5, 0], [20, 10, 16], "IronPlate"),
        obj("Tipping Hall Canopy", "box", [-6, 10.5, 0], [20.5, 0.7, 16.5], "Roof"),
        obj("Receiving Opening", "box", [-6, 4.8, -8.1], [14, 7, 0.3], "Window"),
        obj("Boiler Hall", "box", [9, 7, 0], [10, 14, 13], "Roof"),
        obj("Boiler Hall Roof", "box", [9, 14.3, 0], [10.5, 0.6, 13.5], "IronPlate"),
        obj("Flue Stack", "cylinder", [14, 17, 7], [3, 34, 3], "IronPlate", segments=12),
        obj("Flue Stack Cap", "cylinder", [14, 34.5, 7], [3.6, 0.8, 3.6],
            "IronPlate", segments=12),
        obj("Ash Bunker", "box", [-7, 2.5, 12], [14, 5, 6], "Concrete"),
        obj("Ash Transfer", "box", [0, 7.2, 8], [8, 0.8, 1.0], "IronPlate"),
        obj("Truck Apron", "box", [-5, 0.15, 12], [22, 0.3, 8], "Asphalt"),
    ] + fenced(40, 34)
    original_models = [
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
        ("large_wind_turbine", "Large Wind Turbine", large_wind),
    ]
    rebuilt = detailed_models(obj)
    return [(slug, title, rebuilt.get(slug, objects))
            for slug, title, objects in original_models]


def detail_materials() -> list[dict]:
    # Restrained physical materials: painted tanks do not inherit the old
    # corrugated/rusted roof texture and flat metal is not pure white.
    palette = [
        ("Steel", "iron_plate", [.60,.64,.65,1], .56, .34),
        ("Dark", "", [.11,.15,.16,1], .70, .15),
        ("Glass", "window03_dark", [.28,.42,.48,1], .25, .48),
        ("Cladding", "wall_corrugated_zinc_bluegrey_02", [.73,.75,.72,1], .75, .12),
        ("Pipe", "", [.29,.43,.43,1], .54, .28),
        ("White", "", [.77,.79,.77,1], .50, .20),
        ("Yard", "", [.36,.37,.34,1], .97, .02),
        ("Water", "", [.15,.28,.29,1], .24, .35),
        ("Earth", "", [.35,.29,.21,1], .98, .01),
        ("SoilCap", "", [.37,.40,.26,1], .98, .01),
        ("Coal", "", [.10,.11,.11,1], .96, .02),
        ("Ceramic", "", [.39,.27,.19,1], .36, .18),
        ("Safety", "", [.77,.60,.18,1], .68, .12),
    ]
    items = []
    for name, texture, color, rough, refl in palette:
        m = material(name, texture, roughness=rough, reflectivity=refl)
        m["color"] = color
        items.append(m)
    return items


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--cli", type=Path, required=True)
    parser.add_argument("--asset-root", type=Path, required=True)
    parser.add_argument("--output-root", type=Path, required=True)
    parser.add_argument("--command-root", type=Path)
    parser.add_argument("--runtime-header", type=Path,
                        help="also export matching runtime fallback assemblies")
    parser.add_argument("--only", action="append", default=[], metavar="SLUG",
                        help="generate only the named model; may be repeated")
    args = parser.parse_args()
    args.output_root.mkdir(parents=True, exist_ok=True)
    command_root = args.command_root or args.output_root
    command_root.mkdir(parents=True, exist_ok=True)
    available_models = models()
    if args.runtime_header:
        export_runtime_header(args.runtime_header,available_models)
    selected = set(args.only)
    unknown = selected.difference(slug for slug, _, _ in available_models)
    if unknown:
        parser.error("unknown utility slug(s): " + ", ".join(sorted(unknown)))
    for index, (slug, display_name, objects) in enumerate(available_models, start=1):
        if selected and slug not in selected:
            continue
        uuid = f"a551{index:04x}-7500{index:04x}-b100{index:04x}-c000{index:04x}"
        commands = [{
            "op": "new", "name": display_name, "asset_type": "infrastructure",
            "id": uuid,
            "provenance": "Metroplex procedural low-poly utility set",
        }, {
            "op": "set_asset", "preview_camera":
                "orbit:140,100,165" if slug == "large_wind_turbine" else
                "orbit:42,28,55",
            "thumbnail": f"bundled/utilities/{slug}",
        }, *MATERIALS, *(detail_materials() if slug != "mega_solar" else []),
            *([AVIATION_BEACON] if slug in {"wind_turbine", "large_wind_turbine"}
              else []), *objects]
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
