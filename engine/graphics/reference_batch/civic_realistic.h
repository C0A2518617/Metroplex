#pragma once
namespace batch_civic_realistic {
inline bool append(RoadRenderMesh& mesh, const civic::CivicFacility& f, double ground, bool preview, bool valid) {
    using S = civic::CivicServiceType;
    using A = civic::CivicFacilityArchetype;
    if (f.archetype == A::Small && (f.service == S::Police || f.service == S::Healthcare)) return false;
    const bool major=f.archetype==A::Major, small=f.archetype==A::Small;
    const auto color=[&](Color c){ return tint(c,preview,valid); };
    const auto wall=color({.75F,.75F,.71F,1}), roof=color({.73F,.74F,.73F,1});
    const auto glass=color({.25F,.36F,.40F,1}), blue=color({.13F,.22F,.38F,1});
    const auto red=color({.65F,.10F,.09F,1}), white=color({.88F,.88F,.85F,1});
    const auto earth=color({.59F,.48F,.35F,1}), green=color({.25F,.43F,.23F,1});
    const auto paving=color({.73F,.74F,.73F,1}), asphalt=color({.40F,.41F,.42F,1});
    const auto dark=color({.17F,.19F,.20F,1}), water=color({.20F,.56F,.70F,1});
    const auto box=[&](double x,double z,double w,double d,double y,double h,Color col) {
        std::uint32_t id=0U; float scale=1.0F/3.0F;
        if (col==wall) id=f.service==S::Healthcare ? 1382U :
            (f.service==S::Fire && small) || (f.service==S::Education && small) ? 1380U : 1383U;
        else if(col==roof) { id=1377U; scale=.25F; }
        else if(col==earth) { id=1384U; scale=.25F; }
        else if(col==green) id=1385U;
        else if(col==paving) { id=1376U; scale=1.0F/2.4F; }
        else if(col==asphalt) { id=1375U; scale=.25F; }
        if (!id) { append_box(mesh,f.x,f.z,f.rotation,x,z,w,d,ground+y,h,col); return; }
        const auto first=mesh.vertices.size();
        const auto light=tint({.95F,.95F,.95F,1},preview,valid);
        append_authored_box(mesh,f.x,f.z,f.rotation,x,z,w,d,ground+y,h,light,
            authored_material_flags(.03F,.9F),0U,scale);
        for(auto i=first;i<mesh.vertices.size();++i) mesh.vertices[i].authored_texture_id=id;
    };
    const auto [sitew,sited]=dimensions(f.service,f.archetype);
    box(0,0,sitew-.2,sited-.2,.181,.025,paving);
    const auto building=[&](double x,double z,double w,double d,int floors,bool paired=false) {
        const double h=floors*3.4;
        box(x,z,w,d,.21,h,wall); box(x,z,w+.2,d+.2,h+.21,.18,roof);
        for(int i=0;i<floors;++i) for(double side:{-1.0,1.0}) {
            const double face=z+side*(d/2+.06);
            if(paired) {
                const int n=static_cast<int>(w/5);
                for(int j=0;j<n;++j) for(double offset:{-.68,.68})
                    box(x-w/2+2.5+j*5+offset,face,1.05,.12,1.05+i*3.4,1.8,glass);
            } else {
                box(x,face,w-.8,.12,1.05+i*3.4,1.65,glass);
                box(x,face+side*.07,w-.8,.08,1.84+i*3.4,.08,wall);
                for(double dx=-w/2+3;dx<w/2-1;dx+=4)
                    box(x+dx,face+side*.08,.10,.10,1.05+i*3.4,1.65,wall);
            }
        }
    };
    const auto tree=[&](double x,double z,unsigned seed) {
        const double c=std::cos(f.rotation),s=std::sin(f.rotation);
        mesh.structural_values.resize(mesh.vertices.size(),0U);
        const auto foliage=f.service==S::Education ? color({.74F,.48F,.53F,1}) : green;
        append_broadleaf_tree(mesh,f.x+x*c-z*s,ground+.22,f.z+x*s+z*c,5.0,2.3,seed,0,foliage,foliage);
    };
    const auto car=[&](double x,double z,Color body,bool beacon) {
        box(x,z,1.8,4,.24,.65,body); box(x,z+.1,1.55,2,.89,.65,glass);
        box(x,z+.1,1.58,2,1.49,.12,body);
        for(double dx:{-.88,.88}) for(double dz:{-1.3,1.3}) box(x+dx,z+dz,.22,.65,.25,.42,dark);
        if(beacon) box(x,z,1,.35,1.61,.18,red);
    };
    const auto entrance=[&](double x,double z) {
        box(x,z,4,.15,.23,2.8,glass); box(x,z-1.2,6,2.5,3.05,.22,roof);
        box(x,z-1.2,5,2.2,.22,.18,white); box(x,z-2.1,5.5,.7,.20,.10,white);
    };
    const auto rooftop=[&](double x,double z,double w,double d,double y) {
        for(double side:{-1.0,1.0}) {
            box(x,z+side*(d/2-.15),w,.3,y,.6,wall);
            box(x+side*(w/2-.15),z,.3,d,y,.6,wall);
        }
        box(x+w*.25,z,3,2,y,.9,wall); box(x+w*.25,z,2.5,1.6,y+.9,.12,dark);
        box(x-w*.3,z,.15,.15,y,4,white); box(x-w*.3,z,2,.12,y+3,.1,white);
    };
    if(f.service==S::Education) {
        if(small) {
            box(0,-6,34,15,.22,.04,earth); building(0,7,25,10,2);
            { const auto first=mesh.vertices.size(); append_gabled_roof(mesh,f.x,f.z,f.rotation,0,7,25.5,10.5,ground+7.2,ground+9.0,red,0U);
                for(auto i=first;i<mesh.vertices.size();++i) { auto& v=mesh.vertices[i]; v.road_flags=authored_material_flags(.03F,.9F); v.authored_texture_id=1379U; v.road_coordinates[0]*=(1.0F/3.0F)/.36F; v.road_coordinates[1]*=(1.0F/3.0F)/.36F; const auto c=tint({.95F,.95F,.95F,1},preview,valid); std::copy(c.begin(),c.end(),v.color); } }
            entrance(0,1.9); box(-8,-7,5,5,.27,.15,white); box(-8,-7,4.5,4.5,.43,.05,earth);
            box(5,-7,.2,4,.27,2.2,blue); box(8,-7,.2,4,.27,2.2,red); box(6.5,-7,3,.2,2.37,.2,white);
            for(double x:{-17.0,17.0}) tree(x,-10,static_cast<unsigned>(x+20));
        } else {
            const double fw=major?100:70, fd=major?70:50, fz=major?-23:-16;
            box(0,fz,fw,fd,.22,.04,earth);
            for(double z:{fz-fd/2+1,fz+fd/2-1}) box(0,z,fw-2,.15,.27,.025,white);
            for(double x:{-fw/2+1,fw/2-1}) box(x,fz,.15,fd-2,.27,.025,white);
            for(double x:{-fw/2+3,fw/2-3}) {
                box(x,fz,.15,7,.28,2.3,white); box(x,fz-3.5,2,.15,.28,2.3,white);
                box(x,fz+3.5,2,.15,.28,2.3,white); box(x,fz,2,7,2.55,.12,white);
            }
            const double bz=major?45:34;
            building(-18,bz,60,12,4); entrance(-18,bz-6.1);
            box(8,bz-6.15,4,.2,.25,12.8,glass);
            if(major) { building(48,45,40,12,4); entrance(48,38.9); }
            const double gx=major?-58:42,gz=major?35:29;
            box(gx,gz,35,20,.21,6.8,wall);
            { const auto first=mesh.vertices.size(); append_gabled_roof(mesh,f.x,f.z,f.rotation,gx,gz,35.4,20.4,ground+7.01,ground+10.5,roof,0U);
                for(auto i=first;i<mesh.vertices.size();++i) { auto& v=mesh.vertices[i]; v.road_flags=authored_material_flags(.03F,.9F); v.authored_texture_id=1379U; v.road_coordinates[0]*=(1.0F/3.0F)/.36F; v.road_coordinates[1]*=(1.0F/3.0F)/.36F; const auto c=tint({.95F,.95F,.95F,1},preview,valid); std::copy(c.begin(),c.end(),v.color); } }
            box(gx,gz-10.1,8,.15,1.1,2.4,glass);
            const double px=major?60:48,pz=major?-42:-30;
            box(px,pz,23,13,.23,.3,white); box(px,pz,22,12,.54,.06,water);
            for(int i=-2;i<=2;++i) box(px,pz+i*2,21,.08,.61,.025,white);
            for(int i=0;i<6;++i) tree(-sitew/2+5+i*(sitew-10)/5, -sited/2+4,static_cast<unsigned>(i+21));
            for(double x:{-8.0,-4.0,0.0}) box(x,fz+fd/2-4,.15,.15,.27,2.2,blue);
            box(-4,fz+fd/2-4,8,.15,2.4,.15,blue);
        }
        for(double x:{-sitew/2+.2,sitew/2-.2}) box(x,0,.18,sited,.22,1.2,white);
        box(0,sited/2-.2,sitew,.18,.22,1.2,white);
        for(double x:{-sitew*.3,sitew*.3}) box(x,-sited/2+.2,sitew*.38,.18,.22,1.2,white);
        for(double x:{-sitew*.1,sitew*.1}) box(x,-sited/2+.3,.5,.5,.22,1.7,wall);
        return true;
    }
    if(f.service==S::Fire) {
        const double w=small?14:major?45:30,d=small?10:major?22:18;
        const int floors=small?2:major?6:4,bays=small?2:major?4:3;
        building(-2,3,w,d,floors); rooftop(-2,3,w,d,floors*3.4+.4);
        box(0,-sited*.30,sitew-2,sited*.35,.22,.035,asphalt);
        for(int i=0;i<bays;++i) {
            const double x=-2-w/2+3+i*(w-6)/(bays-1),z=3-d/2-.15;
            box(x,z,3.3,.2,.25,3.5,red); box(x,z-.11,2.8,.08,2.8,.55,glass);
            for(int j=1;j<6;++j) box(x,z-.12,3,.06,.35+j*.4,.05,white);
            box(x,-sited/2+3,.1,4,.27,.025,white);
        }
        const double tx=small?8:major?27:17,th=small?9:major?22:15;
        box(tx,6,3.5,3.5,.22,th,wall); box(tx,6,4,4,th+.22,.2,roof);
        for(double y=3;y<th-1;y+=3) { box(tx,4.18,2.6,.12,y,1.8,glass); box(tx,4.10,.12,.1,y,1.8,white); box(tx,4.09,2.6,.1,y+.85,.1,white); }
        for(double y=.5;y<th;y+=.6) box(tx+1.85,6,1.1,.18,y,.12,white);
        box(tx,6,.12,.12,th+.42,2,blue);
        car(small?8:major?19:12,-sited/2+3,red,true);
    } else if(f.service==S::Police) {
        const double w=major?60:30,d=major?22:16,z=5; const int floors=major?9:4;
        building(0,z,w,d,floors); rooftop(0,z,w,d,floors*3.4+.4);
        const double front=z-d/2-.2;
        box(0,front,w-.5,.2,3.3,1,blue); box(8,front-.12,5,.12,3.5,.55,white);
        entrance(-5,front-.2); box(-sitew/2+2,-sited/2+3,.14,.14,.23,8,white);
        box(5,-sited/2+3,sitew-16,5,.22,.035,asphalt);
        for(int i=0;i<3;++i) car(-3+i*4,-sited/2+3,white,true);
    } else {
        const int floors=major?9:6; const double z=major?20:10;
        building(0,z,60,22,floors,true); rooftop(0,z,60,22,floors*3.4+.4);
        if(major) { building(-43,18,24,30,8,true); building(43,18,24,30,8,true); }
        const double y=floors*3.4+.43;
        box(0,z,14,14,y,.05,asphalt);
        for(int i=0;i<24;++i) {
            const double a=6.283185307179586*i/24;
            box(6*std::cos(a),z+6*std::sin(a),.55,.55,y+.06,.04,white);
        }
        box(-2,z,.5,6,y+.06,.04,white); box(2,z,.5,6,y+.06,.04,white); box(0,z,4,.5,y+.06,.04,white);
        box(18,z,7,5,y,2.8,wall); box(18,z,7.2,5.2,y+2.8,.18,roof);
        const double front=z-11.2;
        entrance(0,front); box(18,front-3,14,6,3.1,.3,roof); box(18,front,5,.15,.23,2.8,glass);
        car(18,front-4,white,true);
        box(0,-sited/2+7,sitew-8,12,.22,.035,asphalt);
        for(int i=0;i<12;++i) { const double x=-sitew/2+5+i*3.4; box(x-1.5,-sited/2+7,.08,5,.27,.025,white); car(x,-sited/2+7,i%3==0?blue:white,false); }
    }
    for(double x:{-sitew/2+2,sitew/2-2}) {
        box(x,0,3,sited-2,.22,.04,green); tree(x, sited/2-4,static_cast<unsigned>(x+sitew));
    }
    return true;
}
}
