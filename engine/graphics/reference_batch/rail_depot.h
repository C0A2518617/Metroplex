#pragma once
namespace batch_rail_depot {
inline void append_shed_roof(RoadRenderMesh& mesh, const rail::RailDepot& depot,
    double heading, double elevation, double rear, double front) {
    if (mesh.vertices.empty() || mesh.structural_values.empty()) return;
    const auto roof_vertex = mesh.vertices.back();
    const auto structural = mesh.structural_values.back();
    const double c = std::cos(heading), s = std::sin(heading);
    const float metal[]{.66F, .71F, .72F};
    const float shaded_metal[]{.57F, .63F, .65F};
    const float skylight[]{.28F, .39F, .43F};
    const float trim[]{.38F, .48F, .51F};
    const float wall[]{.82F, .82F, .77F};
    const auto vertex = [&](double along, double height, double lateral, const float* color) {
        auto v = roof_vertex;
        v.position[0] = static_cast<float>(depot.x + along * c - lateral * s);
        v.position[1] = static_cast<float>(elevation + height);
        v.position[2] = static_cast<float>(depot.z + along * s + lateral * c);
        std::copy_n(color, 3, v.color);
        mesh.vertices.push_back(v);
        mesh.structural_values.push_back(structural);
    };
    const auto height = [](double lateral) { return 7.73 - std::abs(lateral) * (.80 / 5.20); };
    const auto panel = [&](double a, double b, double left, double right,
                           const float* color, double offset = 0.0) {
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        vertex(a, height(left) + offset, left, color);
        vertex(b, height(left) + offset, left, color);
        vertex(b, height(right) + offset, right, color);
        vertex(a, height(right) + offset, right, color);
        mesh.indices.insert(mesh.indices.end(), {base, base + 2U, base + 1U,
            base, base + 3U, base + 2U});
    };
    panel(rear, front, -5.2, 0.0, shaded_metal);
    panel(rear, front, 0.0, 5.2, metal);
    for (double along = rear + 1.15; along + .06 < front; along += 1.15) {
        panel(along, along + .06, -5.2, 0.0, trim, .015);
        panel(along, along + .06, 0.0, 5.2, trim, .015);
    }
    for (double along = rear + 2.6; along + 2.8 < front - 1.0; along += 4.6) {
        panel(along, along + 2.8, -2.7, -1.95, skylight, .03);
        panel(along, along + 2.8, 1.95, 2.7, skylight, .03);
    }
    for (const double along : {rear, front}) {
        const auto base = static_cast<std::uint32_t>(mesh.vertices.size());
        vertex(along, 6.93, -5.2, wall);
        vertex(along, 6.93, 5.2, wall);
        vertex(along, 7.73, 0.0, wall);
        if (along == rear) mesh.indices.insert(mesh.indices.end(), {base, base + 1U, base + 2U});
        else mesh.indices.insert(mesh.indices.end(), {base, base + 2U, base + 1U});
    }
}

inline void apply(RoadRenderMesh& mesh,std::size_t first,std::size_t end,
    const rail::RailDepot& depot,double heading,double elevation) {
    if(first>=end || end>mesh.vertices.size())return;
    const double c=std::cos(heading),s=std::sin(heading);
    const auto local=[&](const RoadRenderVertex& v){
        const double dx=v.position[0]-depot.x,dz=v.position[2]-depot.z;
        return std::array<double,3>{dx*c+dz*s,v.position[1]-elevation,-dx*s+dz*c};
    };
    const auto matches=[](const RoadRenderVertex& v,float r,float g,float b){
        return std::abs(v.color[0]-r)<.0001F && std::abs(v.color[1]-g)<.0001F && std::abs(v.color[2]-b)<.0001F;
    };
    RoadRenderVertex roof_template{};bool have_roof=false;
    std::uint8_t structural=rail_depot_visual_code;
    for(auto i=first;i<end;++i){
        auto& v=mesh.vertices[i];const auto p=local(v);
        if(p[0]<-38.01 || p[0]>-26.99 || p[2]<9.14 || p[2]>13.86 || p[1]<.17 || p[1]>5.06)continue;
        if(matches(v,.66F,.68F,.65F)){
            v.color[0]=.77F;v.color[1]=.76F;v.color[2]=.67F;
        }else if(matches(v,.23F,.29F,.30F) && p[1]>=4.72){
            v.color[0]=.30F;v.color[1]=.38F;v.color[2]=.37F;
            roof_template=v;have_roof=true;
            if(i<mesh.structural_values.size())structural=mesh.structural_values[i];
        }
    }
    if(!have_roof)return;
    // Operations-office roof only. The protected inspection shed, train roads,
    // glass/sign night surfaces and the previous full train-envelope fix remain.
    // Two shallow pitched top planes plus two gable closures: 14 added vertices.
    const auto vertex=[&](double a,double h,double lateral,bool gable){
        auto v=roof_template;
        v.position[0]=static_cast<float>(depot.x+a*c-lateral*s);
        v.position[1]=static_cast<float>(elevation+h);
        v.position[2]=static_cast<float>(depot.z+a*s+lateral*c);
        if(gable){v.color[0]=.77F;v.color[1]=.76F;v.color[2]=.67F;}
        mesh.vertices.push_back(v);mesh.structural_values.push_back(structural);
    };
    const auto face=[&](std::array<std::array<double,3>,4> p){
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        for(const auto& q:p)vertex(q[0],q[1],q[2],false);
        mesh.indices.insert(mesh.indices.end(),{base,base+2U,base+1U,base,base+3U,base+2U});
    };
    face({{{-38.,5.065,9.175},{-27.,5.065,9.175},{-27.,5.665,11.5},{-38.,5.665,11.5}}});
    face({{{-38.,5.665,11.5},{-27.,5.665,11.5},{-27.,5.065,13.825},{-38.,5.065,13.825}}});
    for(double along:{-38.,-27.}){
        const auto base=static_cast<std::uint32_t>(mesh.vertices.size());
        vertex(along,5.065,9.175,true);vertex(along,5.065,13.825,true);vertex(along,5.665,11.5,true);
        if(along< -30.)mesh.indices.insert(mesh.indices.end(),{base,base+1U,base+2U});
        else mesh.indices.insert(mesh.indices.end(),{base,base+2U,base+1U});
    }
    // The owned office mesh is small: preserve its original 14v roof group
    // and add only a 4v ridge strip if the whole 18v group fits 20 percent.
    if((end-first)/5U<18U)return;
    const auto start=mesh.vertices.size();
    face({{{-37.99,5.681,11.46},{-27.01,5.681,11.46},
        {-27.01,5.681,11.54},{-37.99,5.681,11.54}}});
    for(auto i=start;i<mesh.vertices.size();++i){
        mesh.vertices[i].color[0]=.25F;mesh.vertices[i].color[1]=.31F;mesh.vertices[i].color[2]=.30F;
    }
}
}
