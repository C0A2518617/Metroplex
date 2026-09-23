"""Check delivered utility assembly geometry, arrays, footprints and load paths."""
from __future__ import annotations

import itertools
import math

from generate_utility_asset_projects import models


FOOTPRINTS = {
    "coal_power_plant": (50,42), "oil_power_plant": (40,34),
    "nuclear_power_plant": (60,54), "wind_turbine": (24,70),
    "large_wind_turbine": (72,70), "water_tower": (26,24),
    "water_pump_station": (42,36), "sewage_pump_station": (36,30),
    "sewage_treatment_plant": (48,44), "landfill": (48,40),
    "waste_incinerator": (40,34),
}


def points(part):
    w,h,d=part["dimensions"]
    if part["kind"]=="cylinder":
        local=[(math.cos(i*math.tau/part["segments"])*w/2,y,
                math.sin(i*math.tau/part["segments"])*d/2)
               for i in range(part["segments"]) for y in [-h/2,h/2]]
    else:
        local=list(itertools.product([-w/2,w/2],[-h/2,h/2],[-d/2,d/2]))
    rx,ry,rz=[math.radians(v) for v in part["rotation"]]
    cx,sx=math.cos(rx),math.sin(rx)
    cy,sy=math.cos(ry),math.sin(ry)
    cz,sz=math.cos(rz),math.sin(rz)
    count=part.get("array_count",[1,1,1]); spacing=part.get("array_spacing",[0,0,0])
    for ids in itertools.product(*[range(n) for n in count]):
        pos=[part["position"][i]+ids[i]*spacing[i] for i in range(3)]
        for x,y,z in local:
            x,y,z=x,y*cx-z*sx,y*sx+z*cx
            x,y,z=x*cy+z*sy,y,-x*sy+z*cy
            x,y,z=x*cz-y*sz,x*sz+y*cz,z
            yield x+pos[0],y+pos[1],z+pos[2]


def main():
    all_models=models()
    errors=set()
    for slug,_,objects in all_models:
        if slug not in FOOTPRINTS: continue
        w,d=FOOTPRINTS[slug]
        low=[math.inf]*3; high=[-math.inf]*3
        instances=0
        for obj in objects:
            instances+=math.prod(obj.get("array_count",[1,1,1]))
            for p in points(obj):
                assert all(math.isfinite(n) for n in p), (slug,obj["name"])
                if abs(p[0])>w/2+.011 or abs(p[2])>d/2+.011:
                    errors.add((slug,obj["name"],"outside footprint"))
                if p[1]<-.001:
                    errors.add((slug,obj["name"],"below ground"))
                low=[min(low[i],p[i]) for i in range(3)]
                high=[max(high[i],p[i]) for i in range(3)]
        assert len(objects)<=512 and instances>=150
        assert len({p["name"] for p in objects})==len(objects)
        print(f"{slug}: {len(objects)} objects / {instances} physical parts; bounds {low} -> {high}")
        if slug=="water_tower":
            columns=[p for p in objects if "Tower load column" in p["name"]]
            ring=next(p for p in objects if "Load distribution ring" in p["name"])
            for column in columns:
                pts=list(points(column))
                assert max(p[1] for p in pts)>=ring["position"][1], "unconnected load column"
                assert all(math.hypot(p[0],p[2])<ring["dimensions"][0]/2 for p in pts), "column outside tank support ring"
            assert any("Full-height access" in p["name"] for p in objects)
        if "wind_turbine" in slug:
            assert sum("Airfoil" in p["name"] for p in objects)==60
            assert high[1]>120 if slug=="large_wind_turbine" else high[1]>40
    assert not errors, sorted(errors)
    print("All eleven rejected utility project assemblies passed.")


if __name__=="__main__":
    main()
