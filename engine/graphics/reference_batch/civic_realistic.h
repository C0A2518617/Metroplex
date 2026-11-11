#pragma once
namespace batch_civic_realistic {
inline bool append(RoadRenderMesh& mesh, const civic::CivicFacility& f, double ground, bool preview, bool valid) {
    using S = civic::CivicServiceType;
    using A = civic::CivicFacilityArchetype;
    if (f.archetype == A::Small && (f.service == S::Police || f.service == S::Healthcare)) return false;
    const bool major = f.archetype == A::Major, small = f.archetype == A::Small;
    const auto wall=tint({.75F,.75F,.71F,1},preview,valid), roof=tint({.60F,.61F,.62F,1},preview,valid);
    const auto glass=tint({.25F,.36F,.40F,1},preview,valid), blue=tint({.13F,.22F,.38F,1},preview,valid);
    const auto red=tint({.57F,.09F,.08F,1},preview,valid), white=tint({.85F,.85F,.82F,1},preview,valid);
    const auto earth=tint({.55F,.46F,.34F,1},preview,valid), green=tint({.26F,.43F,.24F,1},preview,valid);
    const auto box=[&](double x,double z,double w,double d,double y,double h,Color col) {
        append_box(mesh,f.x,f.z,f.rotation,x,z,w,d,ground+y,h,col);
    };
    const auto building=[&](double x,double z,double w,double d,int floors) {
        const double h=floors*3.4;
        box(x,z,w,d,.2,h,wall); box(x,z,w+.2,d+.2,h+.2,.18,roof);
        for(int i=0;i<floors;++i) {
            box(x,z-d/2-.05,w-.8,.12,1.25+i*3.4,1.3,glass);
            box(x,z+d/2+.05,w-.8,.12,1.25+i*3.4,1.3,glass);
            box(x,z-d/2-.12,w,.15,2.7+i*3.4,.15,wall);
        }
    };
    const auto tree=[&](double x,double z,unsigned seed) {
        const double c=std::cos(f.rotation),s=std::sin(f.rotation);
        append_broadleaf_tree(mesh,f.x+x*c-z*s,ground+.2,f.z+x*s+z*c,5.0,2.3,seed,0,green,green);
    };
    if(f.service==S::Education) {
        if(small) {
            building(0,7,25,10,2); box(0,7,25.5,10.5,7.0,.35,red);
            box(0,-6,34,15,.19,.03,earth);
            box(-8,-7,5,5,.23,.15,white); box(-8,-7,4.5,4.5,.39,.05,earth);
            box(5,-7,.2,4,.25,2.2,blue); box(8,-7,.2,4,.25,2.2,red); box(6.5,-7,3,.2,2.35,.2,white);
        } else {
            const double fieldw=major?100:70, fieldd=major?70:50;
            const double fieldz=major?-23:-16;
            box(0,fieldz,fieldw,fieldd,.19,.03,earth);
            for(double z:{fieldz-fieldd/2+1,fieldz+fieldd/2-1}) box(0,z,fieldw-2,.15,.23,.025,white);
            for(double x:{-fieldw/2+1,fieldw/2-1}) box(x,fieldz,.15,fieldd-2,.23,.025,white);
            building(-18,major?45:34,60,12,4);
            if(major) building(48,45,40,12,4);
            building(major?-58:42,major?35:29,35,20,2);
            box(major?60:48,major?-42:-30,22,12,.21,.15,blue);
            for(double x:{-54.0,54.0}) tree(x,major?-55:-38,static_cast<unsigned>(x+60));
        }
        const auto [w,d]=dimensions(f.service,f.archetype);
        for(double x:{-w/2+.2,w/2-.2}) box(x,0,.18,d,.2,1.2,white);
        box(0,d/2-.2,w,.18,.2,1.2,white);
        box(-w*.3,-d/2+.2,w*.38,.18,.2,1.2,white); box(w*.3,-d/2+.2,w*.38,.18,.2,1.2,white);
        return true;
    }
    if(f.service==S::Fire) {
        const double w=small?14:major?45:30, d=small?10:major?22:18;
        building(-2,3,w,d,small?2:major?6:4);
        const int bays=small?2:major?4:3;
        for(int i=0;i<bays;++i) box(-2-w/2+3+i*(w-6)/(bays-1),3-d/2-.14,3.1,.18,.25,3.5,red);
        const double tx=small?8:major?27:17, th=small?9:major?22:15;
        box(tx,6,3.5,3.5,.2,th,wall); box(tx,6,4,4,th+.2,.2,roof); box(tx,6,.12,.12,th+.4,2,blue);
    } else if(f.service==S::Police) {
        building(0,5,major?60:30,major?22:16,major?9:4);
        box(0,major?-6.2:-3.2,major?59:29,.2,4,1,blue);
        box(-8,major?-6.3:-3.3,4,.2,.3,3,glass); box(9,major?-6.3:-3.3,5,.2,.3,3,blue);
        box(-16,-10,.12,.12,.2,8,white);
    } else {
        building(0,major?20:10,60,22,major?9:6);
        if(major) { building(-43,18,24,30,8); building(43,18,24,30,8); }
        const double y=major?31:21;
        box(0,10,12,12,y,.08,roof); box(0,10,.5,7,y+.09,.04,white); box(-2.5,10,.5,7,y+.09,.04,white); box(-1.25,10,3,.5,y+.09,.04,white);
        box(0,major?7:-2,14,5,3,.25,roof);
    }
    const int count=f.service==S::Healthcare?20:6;
    const auto [w,d]=dimensions(f.service,f.archetype);
    for(int i=0;i<count;++i) {
        const double x=-w/2+3+(i%(count/2))*3.0, z=-d/2+4+(i/(count/2))*6.0;
        box(x,z,.1,5,.2,.02,white);
    }
    return true;
}
}
