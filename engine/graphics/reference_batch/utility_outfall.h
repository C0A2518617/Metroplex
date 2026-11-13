#pragma once
namespace batch_outfall_site {
inline void build(const batch_water_sites::Site& s, double frontage, double shoreline,
    double water_y, bool flowing) {
    using namespace batch_pump_sites;
    constexpr double tau=6.283185307179586;
    constexpr double inner=.80, outer=.88;
    const auto concrete=material(s,1371,{.74F,.73F,.66F,1});
    const auto pipe_metal=material(s,1390,{.37F,.32F,.26F,1});
    const auto interior=material(s,0,{.11F,.09F,.073F,1});
    const auto roof_cap=material(s,1377,{.55F,.55F,.50F,1});
    const auto door=material(s,1390,{.40F,.45F,.43F,1});
    const auto wet=material(s,1412,{.62F,.67F,.62F,1});
    const double y=water_y+1.15;
    const double head=shoreline-.85, mouth=shoreline+.85;
    const double house_face=std::min(head,frontage-.15);
    const double foundation=std::min(-.30,water_y-.40);
    const double roof = std::max(2.1,y+1.17);
    s.box(0,house_face-2.,6.,4.,foundation,roof-foundation,concrete);
    s.box(0,house_face-2.,6.2,4.15,roof,.18,roof_cap);
    s.box(0,house_face-2.55,1.10,.90,roof+.18,.07,s.m.steel);
    s.box(0,house_face-4.025,1.02,.08,.14,1.96,door);
    s.box(1.80,house_face-4.025,1.06,.09,1.44,.48,interior);
    for (unsigned slat=0; slat<4; ++slat)
        s.box(1.80,house_face-4.085,1.06,.05,1.48+slat*.11,.035,door);
    if (head-house_face>.12) {
        const double culvert_length=head-house_face;
        s.box(0,house_face+culvert_length*.5,2.6,culvert_length,foundation,
            y+.93-foundation,concrete);
        s.box(0,head-.22,2.8,.42,foundation,y+1.05-foundation,wet);
    }

    const double access_length=house_face-4.+frontage;
    s.box(0,-frontage+access_length*.5,2.15,access_length,.05,.14,s.pavement());
    for (const double x : {-2.18,2.18})
        s.box(x,shoreline-.07,.35,1.45,water_y-.47,1.30,wet);
    const auto p=[&](double r,unsigned i,double z) -> Point {
        const double angle=tau*i/32;
        return {r*std::cos(angle),y+r*std::sin(angle),z};
    };
    for (unsigned i=0;i<32;++i) {
        quad(s,{p(outer,i,head),p(outer,i+1,head),p(outer,i+1,mouth),p(outer,i,mouth)},pipe_metal,.17,mouth-head);
        quad(s,{p(inner,i+1,mouth),p(inner,i+1,head+.16),p(inner,i,head+.16),p(inner,i,mouth)},interior,.16,mouth-head-.16);
        quad(s,{p(outer,i,mouth),p(outer,i+1,mouth),p(inner,i+1,mouth),p(inner,i,mouth)},pipe_metal,.17,.08);
    }
    s.box(0,head+.17,1.78,.035,y-.87,1.74,interior);
    if (!flowing) return;
    // Narrow falling sheet and broken ribbons at the point where it hits water.
    auto flow=material(s,0,{.65F,.75F,.71F,1});
    flow.texture_id=surface_water;
    quad(s,{{{-.52,y-inner+.07,mouth-.03},{.52,y-inner+.07,mouth-.03},
        {.58,water_y+.046,mouth+.74},{-.58,water_y+.046,mouth+.74}}},flow,1.04,.82);
    for (int i=0;i<5;++i) {
        const double x=-.65+i*.32, z=mouth+.63+(i%2)*.18;
        quad(s,{{{x,water_y+.043,z},{x+.07,water_y+.043,z},{x+.12,water_y+.043,z+1.15},
            {x+.03,water_y+.043,z+1.25}}},flow,.07,1.2);
    }
}
}
