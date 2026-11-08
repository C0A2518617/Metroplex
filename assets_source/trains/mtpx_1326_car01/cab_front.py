"""Reference-authored cab nose. Uses the main builder's units and LOD helpers."""
from math import sin, cos, pi, sqrt
import bpy, bmesh


def surface(name, levels, material, bias=.025, cols=None, coupler_recess=False):
    cols=cols or (32 if LOD==0 else 14 if LOD==1 else 6)
    vs=[]
    for z,w in levels:
        for i in range(cols+1):
            x=w*(2*i/cols-1);vs.append((x,front_y(x,z)-bias,z))
    fs=[]
    for j in range(len(levels)-1):
        for i in range(cols):
            a=j*(cols+1)+i;face=(a,a+1,a+cols+2,a+cols+1)
            if coupler_recess and sum(vs[k][2] for k in face)/4<1.115 and abs(sum(vs[k][0] for k in face)/4)<.58:continue
            fs.append(face)
    return mesh(name,vs,fs,material,True)


def ribbon(name, side, rows, material, bias=.03, across=4):
    # Rows are z, inside x, outside x. Follow the bowed face at every vertex.
    vs=[]
    for z,inside,outside in rows:
        for i in range(across+1):
            x=side*(inside+(outside-inside)*i/across)
            vs.append((x,front_y(x,z)-bias,z))
    fs=[(j*(across+1)+i,j*(across+1)+i+1,(j+1)*(across+1)+i+1,(j+1)*(across+1)+i)
        for j in range(len(rows)-1) for i in range(across)]
    if side<0:fs=[tuple(reversed(f)) for f in fs]
    return mesh(name,vs,fs,material,True)


def arch(name, material, low, high, edge_drop, width, bias, rounded=False):
    cols=40 if LOD==0 else 20 if LOD==1 else 8
    vs=[]
    for t in (0,.125,.25,.5,.75,.875,1) if rounded and LOD<2 else (0,.25,.5,.75,1) if LOD<2 else (0,1):
        for i in range(cols+1):
            w=width-(.035*(1-sin(pi*t)) if rounded else 0)
            x=w*(2*i/cols-1);z=low+(high-low)*t-edge_drop*(x/width)**2
            vs.append((x,front_y(x,z)-bias-(.055*sin(pi*t) if rounded else 0),z))
    rows=(6 if rounded else 4) if LOD<2 else 1
    fs=[(j*(cols+1)+i,j*(cols+1)+i+1,(j+1)*(cols+1)+i+1,(j+1)*(cols+1)+i)
        for j in range(rows) for i in range(cols)]
    return mesh(name,vs,fs,material,True)


def face_polygon(name,points,material,bias=.07,side=1):
    vs=[(side*x,front_y(side*x,z)-bias,z) for x,z in points]
    return mesh(name,vs,[tuple(range(len(vs)))],material)


def lower_assemblies():
    # Inclined flush light packs follow the tapered shield instead of standing
    # vertically as separate rectangular boxes.
    for side in (-1,1):
        outline=[(1.105,1.425),(1.205,1.39),(1.445,1.965),(1.285,2.035)]
        face_polygon('Slanted lamp aluminium bezel',outline,trim,.073,side)
        face_polygon('Slanted lamp black inset',[(1.126,1.44),(1.197,1.423),(1.419,1.951),(1.292,2.001)],rubber,.083,side)
        if LOD<2:
            for k in range(7):
                z=1.475+k*.080;x=1.166+(z-1.475)*.39
                face_polygon('Individual inclined LED',[(x-.026,z-.022),(x+.021,z-.037),(x+.041,z+.019),(x-.006,z+.033)],light,.097,side)
        else:
            face_polygon('Far slanted LED strip',[(1.15,1.46),(1.19,1.45),(1.38,1.94),(1.34,1.96)],light,.15,side)
        path_tube('Upper inset running light',[(side*x,front_y(side*x,z)-.087,z)
                  for x,z in [(1.345,2.83),(1.37,3.07),(1.377,3.39)]],.013,light,8 if LOD==0 else 5)

        # Swept solid skirt shell: broad, rounded outer corners, rising inner
        # cutout, and a continuous bottom return around the central apron.
        profiles=[(.235,.50,1.27),(.255,.50,1.36),(.30,.52,1.425),(.39,.59,1.46),(.58,.72,1.475),(.78,.865,1.47)]
        n=16 if LOD==0 else 8 if LOD==1 else 3
        vs=[]
        for back in (False,True):
            for z,inner,outer in profiles:
                for i in range(n+1):
                    x=side*(inner+(outer-inner)*i/n)
                    y=-9.93+.24*(abs(x)/1.475)**2+.08*((z-.46)/.32)**2
                    vs.append((x,y+(.23 if back else 0),z))
        N=len(profiles)*(n+1);fs=[]
        for j in range(len(profiles)-1):
            for i in range(n):
                a=j*(n+1)+i;fs.append((a,a+1,a+n+2,a+n+1));fs.append((a+N,a+n+1+N,a+n+2+N,a+1+N))
        edge=list(range(n+1))+[j*(n+1)+n for j in range(1,len(profiles))]+list(range(N-2,N-n-2,-1))+[j*(n+1) for j in range(len(profiles)-2,0,-1)]
        for a,b in zip(edge,edge[1:]+edge[:1]):fs.append((a,b,b+N,a+N))
        ob=mesh('Swept lower skirt shell',vs,fs,ivory,True)
        box('Skirt mounting shoe',(side*1.20,-9.47,.83),(.25,.27,.14),steel,.022)
    # Central dark apron fills the diagonal gap without covering the coupler.
    mesh('Central lower apron',[(-.50,-9.91,.235),(.50,-9.91,.235),(.72,-9.85,.55),(-.72,-9.85,.55)],[(0,1,2,3)],steel)
    box('Lower apron folded lip',(0,-9.86,.233),(1.02,.13,.045),steel,.012)
    box('Coupler crossmember',(0,-9.56,.79),(1.40,.25,.18),steel,.035)
    box('Coupler rubber mounting',(0,-9.69,.86),(.60,.28,.39),rubber,.035)
    box('Coupler shank',(0,-9.87,.86),(.21,.37,.17),steel,.025)
    if LOD==2:
        box('Far coupler casting',(0,-10.0,.86),(.37,.11,.32),brass)
    else:
        # Eight-sided casting with a real through-opening and internal knuckle.
        outer=[(-.20,-.16),(.20,-.16),(.235,-.10),(.235,.11),(.13,.18),(-.13,.18),(-.235,.11),(-.235,-.10)]
        inner=[(-.08,-.095),(.09,-.095),(.12,-.05),(.10,.075),(.04,.105),(-.065,.105),(-.11,.055),(-.105,-.05)]
        vs=[(x,y,.86+z) for y in (-10.045,-9.90) for loop in (outer,inner) for x,z in loop]
        fs=[]
        for i in range(8):
            k=(i+1)%8;fs.extend([(i,k,k+8,i+8),(16+i,24+i,24+k,16+k),(i,16+i,16+k,k),(8+i,8+k,24+k,24+i)])
        mesh('Hollow automatic coupler casting',vs,fs,brass)
        tube('Coupler jaw pin',(-.07,-9.977,.78),(-.07,-9.977,.95),.037,trim,16 if LOD==0 else 8)
        box('Coupler knuckle',(0.055,-10.012,.86),(.06,.045,.14),brass,.018)
        for sx in (-.16,.16):
            for z in (.735,.995):tube('Coupler fixing',(sx,-10.049,z),(sx,-10.06,z),.016,steel,8)
        for sx in (-.72,.72):
            box('Anti-climber buffer',(sx,-9.63,.96),(.18,.22,.19),steel,.028)
            tube('Buffer guide',(sx,-9.70,.80),(sx,-9.70,1.02),.027,trim,12)
        for side in (-1,1):
            path_tube('Flexible brake hose',[(side*.48,-9.67,1.01),(side*.57,-9.86,.83),(side*.60,-9.83,.63),
                                           (side*.48,-9.77,.58),(side*.39,-9.72,.68)],.022,rubber,10 if LOD==0 else 6)
            tube('Hose metal coupling',(side*.48,-9.67,.97),(side*.48,-9.67,1.06),.034,trim,12)


def build_front(ctx):
    names=('LOD','mesh','box','tube','path_tube','face_panel','front_y','halfwidth','material',
           'ivory','silver','trim','black','rubber','steel','equipment','frontglass','light',
           'brass','seat','teal','destination','service','run','logo','MATS','lcd')
    globals().update({key:ctx[key] for key in names})
    crown=MATS.get('Cab crown | midnight petrol') or material('Cab crown | midnight petrol',(.004,.023,.031),.5,.23)
    cabteal=MATS.get('Cab side | deep turquoise') or material('Cab side | deep turquoise',(.003,.115,.102),.4,.28)
    far_glass=MATS.get('Windscreen | opaque far proxy') or material('Windscreen | opaque far proxy',(.013,.043,.052),.25,.14)

    # The steel shell has an actual windscreen aperture: no opaque silver or
    # black panel is placed directly behind the future transparent glass.
    outer=[(.93,1.36),(1.02,1.42),(1.12,1.46),(1.30,1.475),(1.72,1.475),(2.13,1.475)]
    # Explicit curved aperture edges avoid the staircase made by deleting
    # complete grid cells around the coupler opening in the preceding pass.
    surface('Cab lower stainless cowl',[(1.115,1.46)]+outer[3:5],silver,.005)
    surface('Cab upper pearl cowl',[(1.72,1.475),(2.13,1.475)],ivory,.005)
    for side in (-1,1):
        ribbon('Coupler recess smooth shoulder',side,[(.93,.625,1.36),(1.02,.62,1.42),
               (1.065,.605,1.445),(1.095,.58,1.458),(1.115,.55,1.46)],silver,.005)
    surface('Cab upper silver cowl',[(3.10,1.475),(3.40,1.465),(3.53,1.42),(3.58,1.39)],ivory,.005)
    for side in (-1,1):
        ribbon('Cab silver side of aperture',side,[(2.13,1.27,1.475),(2.45,1.27,1.475),(2.80,1.27,1.475),(3.10,1.27,1.475)],ivory,.005)
        # Wrap to the existing shell, including the crown's shoulder.
        rows=outer+[(2.50,1.475),(3.10,1.475),(3.40,1.465),(3.53,1.42),(3.58,1.39)]
        n=8 if LOD==0 else 4 if LOD==1 else 1;vs=[]
        for z,w in rows:
            for i in range(n+1):
                t=i/n
                xx=side*(w*(1-t)+halfwidth(max(1.03,z))*t+.016*sin(pi*t))
                yy=(front_y(side*w,z)+.005)*(1-t)-9.225*t
                vs.append((xx,yy,z))
        fs=[(j*(n+1)+i,j*(n+1)+i+1,(j+1)*(n+1)+i+1,(j+1)*(n+1)+i) for j in range(len(rows)-1) for i in range(n)]
        ob=mesh('Cab rounded side return',vs,fs,ivory,True)
        ob.data.materials.append(silver)
        for p in ob.data.polygons:
            if sum(ob.data.vertices[i].co.z for i in p.vertices)/len(p.vertices)<1.72:p.material_index=1

    # A broad arched canopy replaces the previous bright polygonal tube.
    arch('Cab dark arched canopy',crown,3.60,3.78,.17,1.39,.035,rounded=True)
    cols=32 if LOD==0 else 16 if LOD==1 else 8
    vs=[]
    for t in (0,.33,.66,1):
        for i in range(cols+1):
            x=1.39*(2*i/cols-1);zf=3.78-.17*(x/1.39)**2
            zb=3.30+.43*sqrt(max(0,1-(x/1.475)**2))
            vs.append((x,(front_y(x,zf)-.025)*(1-t)-9.225*t,zf*(1-t)+zb*t))
    fs=[(j*(cols+1)+i,j*(cols+1)+i+1,(j+1)*(cols+1)+i+1,(j+1)*(cols+1)+i) for j in range(3) for i in range(cols)]
    mesh('Closed swept cab crown',vs,fs,crown,True)

    # Long lower shield, tapered to a narrow chin; shorter horizontal glass.
    lower=[(1.13,.94),(1.17,.97),(1.28,1.025),(1.43,1.10),(1.65,1.20),(1.88,1.26),(2.14,1.295),(2.18,1.30)]
    surface('Black tapered lower shield',lower,black,.03)
    from display_mounts import front as integrated_front_display
    integrated_front_display(ctx)
    for side in (-1,1):
        ribbon('Black windscreen surround',side,[(2.14,1.05,1.295),(2.18,1.08,1.30),(2.60,1.16,1.325),(3.08,1.23,1.35),(3.12,1.23,1.35)],black,.033)
        ribbon('Broad turquoise cab cheek',side,[(1.96,1.27,1.36),(2.22,1.30,1.43),(2.70,1.335,1.455),(3.10,1.35,1.44),(3.43,1.35,1.40)],cabteal,.047)
        path_tube('Silver chin edging',[(side*w,front_y(side*w,z)-.043,z) for z,w in lower[:6]],.008,trim,6 if LOD<2 else 4)
    glazing=face_panel('Panoramic windscreen',0,2.63,2.46,.90,frontglass if LOD<2 else far_glass,.046,.055,taper=.25)
    # LCD pixels are assigned to the continuous cab band above, with no layer offset.
    face_panel('MTPX direct white lettering',.88,2.075,.40,.10,logo,.043,.001,6,1)
    face_panel('Lower service panel joint',0,1.39,1.97,.006,rubber,.049,.001,12,1)
    face_panel('Windscreen lower joint',0,2.145,2.43,.009,rubber,.056,.001,12,1)
    if LOD<2:
        face_panel('Windscreen centre seal',-.30,2.63,.014,.90,rubber,.062,.001,1,1)
        for pivot in (-.16,.86):
            pts=[(pivot,front_y(pivot,2.02)-.08,2.02),
                 (pivot-.50,front_y(pivot-.50,2.23)-.08,2.23)]
            path_tube('Wiper arm',pts,.010,steel,6)
            tube('Wiper blade',(pivot-.82,front_y(pivot-.82,2.39)-.09,2.39),
                 (pivot-.18,front_y(pivot-.18,2.07)-.09,2.07),.013,rubber,6)
            tube('Wiper spindle',(pivot,front_y(pivot,2.02)-.045,2.02),
                 (pivot,front_y(pivot,2.02)-.085,2.02),.020,steel,10)
        for sx in (-.94,.94):
            for zz in (1.46,1.95):
                tube('Service cover screw',(sx,front_y(sx,zz)-.058,zz),(sx,front_y(sx,zz)-.065,zz),.009,steel,8)

    lower_assemblies()
    from appearance import cab_interior
    cab_interior(ctx)
    if LOD<2:
        interior=MATS.get('Cab interior | warm grey') or material('Cab interior | warm grey',(.17,.19,.18),.05,.65)
        console=MATS.get('Cab controls | dark grey') or material('Cab controls | dark grey',(.065,.083,.083),.12,.42)
        box('Cab rear bulkhead',(0,-8.29,2.27),(2.62,.08,2.28),interior,.035)
        box('Cab rear door',(0,-8.345,2.13),(.65,.035,1.90),equipment,.025)
        box('Cab rear door window',(0,-8.368,2.51),(.40,.015,.61),seat,.025)
        box('Cab floor',(0,-8.94,1.25),(2.55,1.35,.08),equipment)
        box('Wide cab instrument desk',(0,-9.04,2.12),(2.30,.37,.12),console,.045)
        for sx in (-.62,.63):
            box('Cab seat back',(sx,-8.63,2.12),(.43,.16,.58),seat,.075)
            box('Cab head restraint',(sx,-8.62,2.49),(.30,.16,.17),seat,.05)
            box('Instrument housing rear',(sx,-9.09,2.30),(.37,.12,.25),console,.025)
            tube('Seat support',(sx,-8.64,1.34),(sx,-8.64,1.95),.042,steel,12 if LOD==0 else 8)
        tube('Desk centre support',(0,-9.04,1.30),(0,-9.04,2.08),.055,steel,12)
        box('Cab equipment console',(-.99,-8.61,1.67),(.36,.51,.64),interior,.04)
        tube('Driving controller',(-.64,-9.12,2.18),(-.64,-9.12,2.37),.018,steel,10)
        box('Controller grip',(-.64,-9.12,2.38),(.13,.05,.035),rubber,.015)
