"""Physical process assemblies for the rejected utility specimens.

Dimensions are metres. Every elevated walkway/pipe has a load path, tanks have
access, and each campus retains the original project id and site envelope.
The approved solar project is deliberately outside this module.
"""
from __future__ import annotations

import math
import json


def detailed_models(obj):
    result = {}
    parts = []

    def box(name, x, y, z, w, h, d, mat="Concrete", **kw):
        parts.append(obj(name, "box", [x, y, z], [w, h, d], mat, **kw))

    def cyl(name, x, y, z, r, h, mat="Steel", **kw):
        parts.append(obj(name, "cylinder", [x, y, z], [2*r, h, 2*r], mat,
                         segments=8 if r<.5 else 16 if r<2 else 32, **kw))

    def beam(name, a, b, r=.09, mat="Steel"):
        dx, dy, dz = [b[i]-a[i] for i in range(3)]
        length = math.sqrt(dx*dx+dy*dy+dz*dz)
        # Euler rotation maps a vertical cylinder onto the requested segment.
        pitch = math.degrees(math.atan2(math.hypot(dx,dz),dy))
        yaw = math.degrees(math.atan2(dx,dz))
        cyl(name, *[(a[i]+b[i])/2 for i in range(3)], r, length, mat,
            rotation=[pitch, yaw, 0])

    def ladder(name, x, z, base, top):
        for side in [-.34, .34]:
            beam(name+" rail", [x+side, base, z], [x+side, top+.8, z], .045)
        for i in range(int((top-base)/.30)+1):
            beam(name+f" rung {i}", [x-.34, base+i*.30, z],
                 [x+.34, base+i*.30, z], .035)

    def rail(name, x, z, y, length, along_x=True):
        for h in [.52, 1.05]:
            a = [x-length/2 if along_x else x, y+h,
                 z if along_x else z-length/2]
            b = [x+length/2 if along_x else x, y+h,
                 z if along_x else z+length/2]
            beam(name+" handrail", a, b, .045)
        n = max(1, math.ceil(length/1.8))
        for i in range(n+1):
            px = x-length/2+length*i/n if along_x else x
            pz = z if along_x else z-length/2+length*i/n
            cyl(name+" stanchion", px, y+.52, pz, .045, 1.05)

    def site(w, d):
        box("Service yard", 0, .09, 0, w-.4, .18, d-.4, "Yard")
        # A vehicular gate is a real opening in the rail/mesh perimeter.
        for z in [-d/2+.1, d/2-.1]:
            if z < 0:
                for x in [-(w/4+1.55), w/4+1.55]:
                    rail("Gate fence", x,z,.1,w/2-3.3)
            else:
                rail("Rear fence",0,z,.1,w-.2)
        for x in [-w/2+.1,w/2-.1]:
            rail("Side fence",x,0,.1,d-.2,False)
        box("Entrance road",0,.195,-d/2+3.1,5.6,.03,6,"Asphalt")

    def hall(name, x,z,w,d,h,mat="Concrete"):
        box(name+" foundation",x,.25,z,w+.3,.5,d+.3)
        box(name+" walls",x,(h+.4)/2,z,w,h-.4,d,mat)
        box(name+" roof membrane",x,h+.08,z,w,.16,d,"Roof")
        for sz in [-1,1]:
            box(name+" parapet",x,h+.23,z+sz*(d/2-.1),w,.46,.2,"Concrete")
        for sx in [-1,1]:
            box(name+" parapet end",x+sx*(w/2-.1),h+.23,z,.2,.46,d,"Concrete")
        n = max(2,int(w/3))
        for i in range(n):
            wx=x-w/2+(i+.5)*w/n
            for sz in [-1,1]:
                wz=z+sz*(d/2+.04)
                box(name+" recessed window",wx,h*.60,wz,w/n*.65,1.3,.08,"Glass")
                box(name+" window mullion",wx,h*.60,wz+sz*.05,.07,1.38,.06,"Steel")
                box(name+" sill",wx,h*.60-.72,wz,w/n*.73,.12,.25,"Concrete")
            box(name+" column bay",x-w/2+i*w/n,.4+(h-.4)/2,z-d/2-.08,
                .22,h-.4,.17,"Concrete")
        for i in range(2):
            vx=x-w*.23+i*w*.46
            box(name+" AHU plinth",vx,h+.23,z,2.1,.3,1.8)
            box(name+" AHU",vx,h+.85,z,1.8,1.1,1.5,"Steel")
            for j in range(5):
                box(name+" AHU louvre",vx,h+.49+j*.17,z-.78,1.5,.065,.08,"Dark")
        box(name+" service door",x,1.75,z-d/2-.10,2.3,3,.12,"Dark")
        for i in range(12):
            box(name+" shutter slat",x,.4+i*.24,z-d/2-.18,2.25,.04,.05,"Steel")
        box(name+" door hood",x,3.4,z-d/2-.55,2.8,.16,1.1,"Steel")
        for sx in [-1,1]:
            cyl(name+" rainwater pipe",x+sx*(w/2-.2),h/2,z+d/2+.12,.08,h)

    def tank(name,x,z,r,h,base=.3):
        cyl(name+" ring foundation",x,base/2,z,r+.28,base,"Concrete")
        cyl(name+" shell",x,base+h/2,z,r,h)
        # Shallow conical plate roof: close annular courses, no rust UV pinwheel.
        for i in range(12):
            cyl(name+f" roof course {i}",x,base+h+.035+i*.04,z,
                r*(1-i/12),.045,"Steel")
        for y in [base+.2,base+h*.33,base+h*.66,base+h-.12]:
            cyl(name+" circumferential seam",x,y,z,r+.035,.045,"Dark")
        for a in range(0,360,30):
            rad=math.radians(a)
            cyl(name+" shell weld",x+(r+.01)*math.cos(rad),base+h/2,
                z+(r+.01)*math.sin(rad),.018,h,"Dark")
        ladder(name+" ladder",x,z-r-.22,base,base+h)
        cyl(name+" roof vent",x,base+h+.65,z,.16,.42)
        cyl(name+" access hatch",x+.5,base+h+.35,z-.4,.38,.12,"Dark")
        beam(name+" outlet",[x,base+.55,z-r],[x,base+.55,z-r-1],.2,"Pipe")

    def rack(name,x,z,length,y):
        for px in [x-length/2,x,x+length/2]:
            for pz in [z-.9,z+.9]:
                box(name+" footing",px,.25,pz,.8,.5,.8)
                beam(name+" column",[px,.5,pz],[px,y,pz],.11)
            beam(name+" crosshead",[px,y,z-1.15],[px,y,z+1.15],.12)
        for pz in [z-.65,z,z+.65]:
            beam(name+" header",[x-length/2,y+.18,pz],[x+length/2,y+.18,pz],.15,"Pipe")

    def transformer(name,x,z):
        box(name+" plinth",x,.25,z,3.4,.5,3)
        box(name+" core",x,1.35,z,2.1,2.2,1.5,"Steel")
        for side in [-1,1]:
            for i in range(8):
                box(name+" cooling fin",x+side*1.16,1.4,z-.72+i*.2,.4,1.6,.07,"Dark")
        for px in [x-.65,x,x+.65]:
            cyl(name+" bushing",px,2.9,z,.12,1,"Ceramic")
            for j in range(4):
                cyl(name+" insulator skirt",px,2.55+j*.22,z,.19,.07,"Ceramic")

    def stack(name,x,z,h,r):
        cyl(name+" footing",x,.4,z,r+.55,.8,"Concrete")
        cyl(name+" shaft",x,h/2,z,r,h,"Concrete")
        cyl(name+" open dark flue",x,h+.015,z,r*.80,.03,"Dark")
        for i in range(24):
            a=i*math.tau/24
            cyl(name+" rim",x+r*.94*math.cos(a),h+.15,z+r*.94*math.sin(a),r*.14,.3)
        ladder(name+" ladder",x,z-r-.18,.4,h-.6)

    def basin(name,x,z,r):
        cyl(name+" foundation",x,.3,z,r,.6,"Concrete")
        cyl(name+" process water",x,.67,z,r-.25,.05,"Water")
        for i in range(40):
            a=i*math.tau/40
            box(name+" rim",x+(r-.1)*math.cos(a),.8,z+(r-.1)*math.sin(a),
                .23,.45,math.tau*r/40*1.04,"Concrete",rotation=[0,-math.degrees(a),0])
        box(name+" scraper bridge",x,1.12,z,2*r,.18,.7,"Steel")
        rail(name+" bridge guard",x,z-.4,1.22,2*r)
        cyl(name+" scraper drive",x,1.5,z,.45,.65)
        ladder(name+" bridge access",x-r-.2,z,.2,1.2)

    # Coal: separated bunker, supported transfer gallery, boiler and turbine
    # buildings, flue cleaning train, cooling equipment and switchyard.
    parts=[]; site(50,42)
    hall("Turbine hall",-9,-1,18,15,10,"Cladding")
    hall("Boiler house",10,-1,10,13,17,"Cladding")
    for i in range(3):
        bx=-14+i*5.8
        box("Coal cell floor",bx,.4,13,5.5,.5,8,"Dark")
        box("Coal cell divider",bx-2.7,1.6,13,.25,3,8)
        for j in range(5):
            box("Coal heap course",bx,.8+j*.35,13,5-j*.65,.4,7-j*.9,"Coal")
    box("Enclosed conveyor",0,8.9,8,23,1.3,2,"Cladding")
    rack("Conveyor truss",0,8,23,8.2)
    rail("Conveyor maintenance",0,9.2,9,23)
    for px in [-9,-3,3,9]:
        beam("Conveyor diagonal",[px-2,1,8],[px+2,8.2,8],.11)
    stack("Flue stack",19,7,30,1.3)
    for z in [-7,-2,3]:
        tank("Flue scrubber",19,z,1.7,7)
    rack("Steam main",0,-9,30,5)
    for x in [-16,-11,-6]:
        box("Cooling bank base",x,.6,-15,4,1.2,5)
        box("Cooling bank housing",x,2,-15,3.6,2,4.6,"Steel")
        cyl("Cooling fan aperture",x,3.05,-15,1.4,.12,"Dark")
        for a in [0,45,90,135]:
            box("Fan guard",x,3.14,-15,2.8,.04,.06,"Steel",rotation=[0,a,0])
    for x in [4,9,14]: transformer("Generator transformer",x,-16)
    result["coal_power_plant"]=parts

    parts=[]; site(40,34)
    for x in [-12,-3]:
        for z in [-7,2]: tank("Fuel storage",x,z,3.7,7.8)
    for z in [-12,7]: box("Fuel bund",-7.5,.7,z,19,.9,.3)
    for x in [-17,2]: box("Fuel bund side",x,.7,-2.5,.3,.9,19)
    hall("Diesel turbine house",11,5,11,14,8,"Cladding")
    rack("Fuel transfer",-7,-2.5,18,3.4)
    stack("Exhaust",14,-8,24,1)
    transformer("Grid transformer",2,12)
    for z in [0,4,8]:
        box("Radiator bank",17,2,z,1.4,3,2.5,"Dark")
        for j in range(7): box("Radiator fin",17,1+j*.32,z,1.5,.06,2.55,"Steel")
    result["oil_power_plant"]=parts

    parts=[]; site(60,54)
    # Japanese coastal generating station: containment plus low mechanical
    # cooling banks, not unrelated oversized cooling-tower cylinders.
    tank("Reactor containment",-13,0,7.5,19)
    for i in range(14):
        y=i*.35
        r=7.5*math.sqrt(max(.01,1-(y/5)**2))
        cyl("Containment dome course",-13,19.4+y,0,r,.36,"Concrete")
    hall("Turbine building",10,-3,22,14,11,"Cladding")
    hall("Auxiliary building",18,11,9,9,7)
    for x in [-16,-9,-2,5]:
        box("Seawater cooling cell",x,2,18,6,4,7,"Concrete")
        cyl("Cooling cell fan",x,4.10,18,2.3,.15,"Dark")
        for j in range(7): box("Cooling cell louvre",x,.6+j*.42,14.45,5.5,.12,.16,"Steel")
    rack("Cooling water manifold",-5,11,28,2.8)
    for x in [6,12,18]: transformer("Switchyard",x,-19)
    hall("Emergency diesel",-22,-18,8,7,4)
    hall("Security gate",0,-22,5,4,3)
    result["nuclear_power_plant"]=parts

    parts=[]; site(26,24)
    # Four legs attach INSIDE the bottom support ring; each has a footing,
    # ring beam and diagonal bracing, unlike the former floating tank legs.
    for x in [-2.6,2.6]:
        for z in [-2.6,2.6]:
            box("Leg concrete footing",x,.35,z,1.7,.7,1.7)
            beam("Tower load column",[x,.7,z],[x,14,z],.34)
    for z in [-2.6,2.6]:
        for y in [1,5,9]:
            beam("Tower cross brace",[-2.6,y,z],[2.6,y+4,z],.095)
            beam("Tower cross brace",[2.6,y,z],[-2.6,y+4,z],.095)
    for x in [-2.6,2.6]:
        for y in [1,5,9]:
            beam("Tower side brace",[x,y,-2.6],[x,y+4,2.6],.095)
            beam("Tower side brace",[x,y,2.6],[x,y+4,-2.6],.095)
    cyl("Load distribution ring",0,13.6,0,4.4,.8)
    tank("Elevated reservoir",0,0,5.2,6.3,14)
    # Replace the tank helper's ground plinth by a thin supported bearing plate.
    parts=[p for p in parts if p["name"]!="Elevated reservoir ring foundation"]
    cyl("Reservoir bearing plate",0,13.9,0,5.3,.3)
    beam("Water riser",[0,.3,0],[0,14.3,0],.4,"Pipe")
    beam("Discharge to pump house",[0,1,0],[8,1,0],.3,"Pipe")
    ladder("Full-height access",0,-5.65,.2,20.7)
    for y in [4.8,9.6,14]:
        box("Ladder landing",0,y,-4.8,2,.15,2)
        beam("Landing bracket",[0,y-1.5,-2.6],[0,y,-5.6],.09)
        rail("Landing guard",0,-5.85,y,2)
    hall("Pump control hut",8,1,6,6,4)
    result["water_tower"]=parts

    parts=[]; site(42,36)
    hall("Water pump hall",5,0,16,12,7,"Cladding")
    box("Intake channel",-12,.5,6,12,1,12)
    box("Intake water",-12,1.02,6,10.8,.04,10.8,"Water")
    for x in [-16,-12,-8]:
        box("Pump service bridge",x,1.7,6,1.7,.3,12,"Steel")
        rail("Bridge guard",x-.9,6,1.85,11,False)
        cyl("Vertical intake pump",x,2.6,4,1,1.8)
        cyl("Pump motor",x,3.95,4,.72,.9,"Pipe")
        beam("Suction pipe",[x,.5,4],[x,2.6,4],.35,"Pipe")
        beam("Discharge elbow",[x,2.6,4],[x,2.6,-2],.35,"Pipe")
        cyl("Handwheel valve stem",x,3.05,-2,.06,.65)
        cyl("Handwheel",x,3.4,-2,.34,.08,"Safety")
        ladder("Pump bridge ladder",x,11.8,.2,1.9)
    rack("Pump discharge rack",-5,-5,24,2.6)
    for j in range(12): box("Intake trash screen",-17+j*.9,1.1,9.8,.08,.08,2.4,"Steel")
    hall("Control room",14,-10,7,6,4)
    transformer("Pump supply",-15,-12)
    result["water_pump_station"]=parts

    parts=[]; site(36,30)
    tank("Sealed wet well",-8,2,4.5,2)
    for x in [-9.5,-6.5]: cyl("Wet well removable cover",x,2.88,2,.8,.1,"Dark")
    hall("Sewage pump building",7,1,10,10,6.4)
    tank("Odour scrubber",13,-8,1.65,5.7)
    box("Carbon filter skid",8,1,-8,4,2,3,"Steel")
    beam("Odour extraction duct",[-8,2.8,2],[-8,2.8,-5],.22,"Pipe")
    beam("Odour extraction duct",[-8,2.8,-5],[13,2.8,-5],.22,"Pipe")
    beam("Odour scrubber inlet",[13,2.8,-5],[13,2.8,-8],.22,"Pipe")
    rack("Force main",-2,-5,20,1.8)
    for x in [-10,-7,-4]:
        cyl("Pump isolation valve",x,2.2,-5,.4,.45,"Pipe")
        cyl("Valve actuator",x,2.7,-5,.22,.5,"Safety")
    stack("Ventilation stack",12,6,10,.35)
    box("Maintenance lifting beam",-8,5,2,9,.35,.35,"Safety")
    for x in [-12,-4]: beam("Crane support",[x,.2,2],[x,5,2],.15)
    result["sewage_pump_station"]=parts

    parts=[]; site(48,44)
    for x in [-16,-6]:
        for z in [-11,0]: basin("Clarifier",x,z,4.5)
    for x in [3,10]:
        box("Aeration channel",x,.55,-9,5.7,1.1,15)
        box("Aeration water",x,1.13,-9,5.1,.06,14.4,"Water")
        for z in [-14,-9,-4]:
            box("Aeration service deck",x,1.35,z,5.8,.2,.7,"Steel")
            rail("Aeration guard",x,z-.4,1.45,5.8)
    hall("Blower and dewatering hall",17,5,9,12,7)
    for x in [-2,7]: tank("Sludge digester",x,16,3.2,7.5)
    rack("Digester gas line",2.5,12,9,2.5)
    box("Sludge loading canopy",-14,4,14,13,.3,7,"Steel")
    for x in [-19,-9]:
        for z in [11,17]: beam("Loading canopy column",[x,.2,z],[x,4,z],.13)
    for x in [-17,-12]: box("Sludge skip",x,1.1,14,3.7,1.8,5,"Pipe")
    result["sewage_treatment_plant"]=parts

    parts=[]; site(48,40)
    for x,z,w,d,h in [(-11,-7,19,15,4.2),(-10,10,19,11,2.6),(10,-3,14,12,2.8)]:
        for i in range(9):
            box("Compacted landfill terrace",x,.2+h/18+i*h/9,z,w-i*.8,h/9+.02,d-i*.65,
                "Earth" if i<7 else "SoilCap")
        for dx in [-w*.23,w*.23]:
            beam("Landfill gas well",[x+dx,h*.8,z],[x+dx,h+1.2,z],.1,"Pipe")
            beam("Gas well elbow",[x+dx,h+1.2,z],[x+dx+.6,h+1.2,z],.1,"Pipe")
    box("Leachate pond liner",14,.35,-14,11,.7,6,"Dark")
    box("Leachate pond water",14,.73,-14,9.7,.06,4.7,"Water")
    tank("Leachate collection",21,-9,1.5,3.7)
    hall("Weighbridge office",14,13,6,5,3.5)
    box("Weighbridge deck",7,.4,13,3.4,.45,11,"Steel")
    for z in [8,18]: box("Weighbridge ramp",7,.22,z,3.6,.3,1.4)
    for x in [-3,1]: box("Sorting skip",x,1.1,14,3,1.7,5,"Pipe")
    result["landfill"]=parts

    parts=[]; site(40,34)
    hall("Waste receiving hall",-7,0,20,14,10,"Cladding")
    hall("Boiler building",9,1,10,13,15,"Cladding")
    for x in [-13,-7,-1]:
        box("Tipping bay recess",x,3.2,-7.1,4.5,5.8,.2,"Dark")
        for j in range(18): box("Tipping shutter slat",x,.55+j*.3,-7.23,4.3,.08,.08,"Steel")
        box("Tipping guide kerb",x, .28,-10.5, .18,.26,6,"Safety")
    box("Vehicle canopy",-7,6.5,-9,20,.25,4,"Steel")
    for x in [-16,2]: beam("Canopy column",[x,.2,-10],[x,6.5,-10],.15)
    tank("Flue gas scrubber",15,-8,2,8)
    stack("Incinerator stack",15,9,34,1.25)
    rack("Flue treatment piping",10,-7,10,5)
    hall("Ash treatment building",-8,12,13,6,5)
    for x in [-11,-5]: box("Sealed ash skip",x,1.5,12,4,2.2,4,"Pipe")
    result["waste_incinerator"]=parts

    for slug,hub,radius,w,d in [("wind_turbine",30.5,13,24,70),
                               ("large_wind_turbine",84,40,72,70)]:
        parts=[]
        cyl("Reinforced foundation",0,.35,0,4 if hub<40 else 6.5,.7,"Concrete")
        lower=1.4 if hub<40 else 2.7
        # Short tapered courses give the steel tower a continuous silhouette.
        for i in range(40):
            r=lower*(1-.50*i/40)
            cyl("Tapered tubular tower",0,.35+(i+.5)*(hub-.35)/40,0,r,
                (hub-.35)/40+.003,"White")
        box("Nacelle main shell",0,hub,-.7,2.8 if hub<40 else 4.8,
            2.2 if hub<40 else 4,5.5 if hub<40 else 10,"White")
        box("Nacelle rear cooling",0,hub,-3.5 if hub<40 else -5.8,
            2,.9,.13,"Dark")
        for j in range(9): box("Cooling grille louvre",-.9+j*.225,hub,-3.6 if hub<40 else -5.9,.06,1,.08,"Steel")
        hz=3 if hub<40 else 5.2
        cyl("Rotor hub",0,hub,hz,1 if hub<40 else 1.8,2,"White",rotation=[90,0,0])
        # Three airfoils: broaden at the root, sweep and taper to a fine tip;
        # shared pitch axis and distinct 120-degree rotation are explicit.
        for blade in range(3):
            angle=blade*math.tau/3
            for i in range(20):
                t=(i+.5)/20
                chord=radius*(.075*(1-t)+.008)
                length=radius/20+.025
                sweep=radius*.045*math.sin(t*math.pi)
                px=-math.sin(angle)*radius*t+math.cos(angle)*sweep
                py=hub+math.cos(angle)*radius*t+math.sin(angle)*sweep
                box(f"Airfoil {blade} section {i}",px,py,hz+1.1,chord,length,
                    max(.055,chord*.17),"White",rotation=[0,0,blade*120])
        box("Tower door recess",0,1.55,lower+.03,.85,2.5,.09,"Dark")
        box("Tower door leaf",0,1.55,lower+.10,.74,2.35,.08,"White")
        box("Entry step",0,.25,lower+.65,1.2,.5,1.1)
        box("Crane hardstand",0,.08,-15,18 if hub<40 else 29,.16,19,"Yard")
        box("Access track",0,.06,-27,5,.12,16,"Yard")
        transformer("Turbine transformer",7 if hub<40 else 11,4)
        cyl("Aviation beacon",0,hub+2.5,-1,.22,.4,"AviationBeacon")
        result[slug]=parts

    # Object names are stable, unique and human-readable in the asset editor.
    for slug, objects in result.items():
        # The editor stores at most 512 objects. Native arrays preserve every
        # physical repeated part without truncating the finished geometry.
        for axis in [0, 2, 1]:
            groups = {}
            for part in objects:
                if "array_count" in part:
                    key = "single:" + str(id(part))
                else:
                    shape = {k:v for k,v in part.items() if k not in {"name","position"}}
                    shape["fixed"] = [round(v,5) for i,v in enumerate(part["position"]) if i!=axis]
                    key = json.dumps(shape,sort_keys=True)
                groups.setdefault(key,[]).append(part)
            objects = []
            for group in groups.values():
                group.sort(key=lambda p:p["position"][axis])
                while group:
                    first = group.pop(0)
                    if not group:
                        objects.append(first); continue
                    step=group[0]["position"][axis]-first["position"][axis]
                    count=1
                    if step>.001:
                        while group and count<64 and abs(group[0]["position"][axis]-first["position"][axis]-count*step)<.0001:
                            group.pop(0); count+=1
                    if count>1:
                        first["array_count"]=[1,1,1]; first["array_count"][axis]=count
                        first["array_spacing"]=[0,0,0]; first["array_spacing"][axis]=step
                    objects.append(first)
        result[slug]=objects
        for i, part in enumerate(objects):
            part["name"] = f"{i:04d} {part['name']}"
        assert 50<len(objects)<=512, (slug,len(objects))
        assert all(all(math.isfinite(v) for v in p["position"]+p["dimensions"])
                   and min(p["dimensions"])>0 for p in objects), slug
    return result


def export_runtime_header(path, models):
    """Emit the same assemblies for runtime placement when no project is loaded."""
    from pathlib import Path
    material_names = ["Concrete", "Steel", "Dark", "Glass", "Cladding", "Pipe",
                      "White", "Yard", "Water", "Earth", "SoilCap", "Coal",
                      "Ceramic", "Safety", "Roof", "Asphalt", "AviationBeacon"]
    lines = ["// Generated by tools/utility_detail_models.py; edit the source assemblies.",
             "#pragma once", "#include <array>",
             "namespace metroplex::graphics::utility_detail {",
             "enum MaterialSlot { " + ", ".join(material_names) + " };",
             "struct Part { int kind; std::array<double,3> p, d, r; int material; int segments; std::array<int,3> count; std::array<double,3> spacing; };"
             ]
    selected = {"water_tower", "oil_power_plant", "sewage_treatment_plant",
                "landfill", "waste_incinerator", "wind_turbine", "large_wind_turbine"}
    def values(v):
        return "{"+",".join(f"{n:.7g}" for n in v)+"}"
    for slug, _, objects in models:
        if slug not in selected: continue
        lines.append(f"inline constexpr std::array<Part,{len(objects)}> {slug} = {{{{")
        for part in objects:
            lines.append("{" + ",".join([
                "1" if part["kind"]=="cylinder" else "0",
                values(part["position"]),values(part["dimensions"]),values(part["rotation"]),
                part["materials"],str(part.get("segments",8)),
                values(part.get("array_count",[1,1,1])),values(part.get("array_spacing",[0,0,0]))
            ])+"},")
        lines.append("}};")
    lines.append("} // namespace metroplex::graphics::utility_detail")
    Path(path).write_text("\n".join(lines)+"\n",encoding="utf-8")
