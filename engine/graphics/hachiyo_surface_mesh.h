#pragma once
#include "engine/graphics/terrain_render.h"
#include "engine/terrain/hachiyo_region.h"
#include "engine/terrain/terrain_material.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <functional>
#include <utility>
#include <unordered_map>

namespace metroplex::graphics {
// One edited-height/water predicate and one intersection rule for every V5
// representation. The water surface belongs to the terrain mesh at all LODs.
class HachiyoSurfaceMesh {
public:
    static constexpr double water_level=terrain::hachiyo_water_level+0.02;
    HachiyoSurfaceMesh(TerrainRenderMesh& mesh,std::vector<std::uint8_t>& visual,
        const terrain::TerrainHeightfield& field, std::function<void()> check_stop = {})
        :mesh_(mesh),visual_(visual),field_(field),check_stop_(std::move(check_stop)) {}
    void set_height(std::uint32_t index,double height) {
        if(fields_.size()<=index)fields_.resize(index+1U,std::numeric_limits<float>::quiet_NaN());
        auto& v=mesh_.vertices[index];
        const bool is_water=water_at(v.position[0],v.position[2],height);
        fields_[index]=is_water ? std::min(static_cast<float>(height-water_level),-0.001F) :
            std::max(static_cast<float>(height-water_level),0.001F);
        v.position[1]=static_cast<float>(is_water ? water_level : height);
        if(is_water) {
            v.normal[0]=0;v.normal[1]=1;v.normal[2]=0;
            v.water_depth=static_cast<float>(water_level-height);
            v.shore_distance=-1.0F;
            visual_[index]=terrain::pack_terrain_visual(true,terrain::WaterBodyType::River,0.0F,.5F);
        } else {
            v.water_depth=-1.0F;
            const auto surface=field_.sample_authored_surface(v.position[0],v.position[2]);
            // Old V5 saves retain their original height-based shoreline
            // material; V8 uses its explicit geographic bank distance.
            if(field_.config().generator_version==terrain::terrain_generator_landform_hachiyo_version ||
                field_.config().generator_version==terrain::terrain_generator_alpine_hachiyo_version)
                v.shore_distance=static_cast<float>(std::max(0.0,surface.river_bank_distance));
            visual_[index]=terrain::pack_terrain_visual_land_cover(surface.land_cover,.5F);
        }
    }
    bool wet(std::uint32_t index) {prepare(index);return fields_[index]<=0.0F;}
    std::array<std::uint32_t,2> intersection(std::uint32_t ia,std::uint32_t ib) {
        if (check_stop_) check_stop_();
        if(ib<ia)std::swap(ia,ib);
        const auto key=(static_cast<std::uint64_t>(ia)<<32U)|ib;
        if(const auto found=intersections_.find(key);found!=intersections_.end())return found->second;
        const bool a_wet=wet(ia);prepare(ib);
        const auto a=mesh_.vertices[ia],b=mesh_.vertices[ib];
        double low=0.0,high=1.0;
        for(unsigned iteration=0;iteration<18U;++iteration) {
            const double t=(low+high)*.5;
            const double x=std::lerp(double(a.position[0]),double(b.position[0]),t);
            const double z=std::lerp(double(a.position[2]),double(b.position[2]),t);
            if(water_at(x,z,field_.sample_render_height(x,z))==a_wet)low=t;else high=t;
        }
        const double t=(low+high)*.5;
        float x=static_cast<float>(std::lerp(double(a.position[0]),double(b.position[0]),t));
        float z=static_cast<float>(std::lerp(double(a.position[2]),double(b.position[2]),t));
        const auto ulp=[](float value) {
            return std::abs(std::nextafter(value,std::numeric_limits<float>::infinity())-value);
        };
        // A diagonal intersection can round onto an adjacent horizontal edge
        // before it rounds onto the endpoint itself. Collapse that sub-ULP
        // sliver consistently, rather than dropping only its zero-area face.
        const float snap=2.0F*std::max({ulp(a.position[0]),ulp(a.position[2]),
            ulp(b.position[0]),ulp(b.position[2])});
        for(const auto endpoint:{ia,ib}) {
            const auto& position=mesh_.vertices[endpoint].position;
            if(std::abs(position[0]-x)<=snap && std::abs(position[2]-z)<=snap) {
                x=position[0];z=position[2];break;
            }
        }
        // At distant world coordinates the float intersection can coincide
        // with an original dry endpoint. Keep that endpoint on the same water
        // plane too: otherwise discarding the zero-area clipped sliver leaves
        // neighboring triangles with identical XZ but different edge heights.
        // Classification remains based on the authoritative, unsnapped field.
        const double ground=field_.sample_render_height(x,z);
        const float dry_height=static_cast<float>(ground < water_level-.05 ? ground : water_level);
        for(const auto endpoint:{ia,ib}) {
            auto& position=mesh_.vertices[endpoint].position;
            if(position[0]==x && position[2]==z &&
                (wet(endpoint) || dry_height==static_cast<float>(water_level)))
                position[1]=static_cast<float>(water_level);
        }
        const auto dry_source=a_wet?ib:ia;
        const auto base=static_cast<std::uint32_t>(mesh_.vertices.size());
        TerrainRenderVertex dry=mesh_.vertices[dry_source];
        dry.position[0]=x;dry.position[1]=dry_height;dry.position[2]=z;
        dry.water_depth=-1.0F;
        if(field_.config().generator_version==terrain::terrain_generator_landform_hachiyo_version ||
            field_.config().generator_version==terrain::terrain_generator_alpine_hachiyo_version)
            dry.shore_distance=0.0F;
        const double dx=(field_.sample_render_height(double(x)+8.0,z)-field_.sample_render_height(double(x)-8.0,z))/16.0;
        const double dz=(field_.sample_render_height(x,double(z)+8.0)-field_.sample_render_height(x,double(z)-8.0))/16.0;
        const double inv=1.0/std::sqrt(1.0+dx*dx+dz*dz);
        dry.normal[0]=static_cast<float>(-dx*inv);dry.normal[1]=static_cast<float>(inv);dry.normal[2]=static_cast<float>(-dz*inv);
        mesh_.vertices.push_back(dry);visual_.push_back(visual_[dry_source]);
        dry.position[1]=static_cast<float>(water_level);
        dry.normal[0]=0;dry.normal[1]=1;dry.normal[2]=0;dry.water_depth=0;
        dry.shore_distance=-1.0F;
        mesh_.vertices.push_back(dry);
        visual_.push_back(terrain::pack_terrain_visual(true,terrain::WaterBodyType::River,0.0F,.5F));
        if(fields_.size()<mesh_.vertices.size())fields_.resize(mesh_.vertices.size(),std::numeric_limits<float>::quiet_NaN());
        fields_[base]=0.001F;fields_[base+1U]=0;
        const std::array<std::uint32_t,2> pair{base,base+1U};intersections_.emplace(key,pair);return pair;
    }
    void append_triangle(std::array<std::uint32_t,3> triangle) {
        if (check_stop_) check_stop_();
        for(auto index:triangle)prepare(index);
        for(const bool water:{false,true}) {
            std::array<std::uint32_t,6> polygon{};std::size_t count=0;
            for(std::size_t i=0;i<3;++i) {
                const auto a=triangle[i],b=triangle[(i+1U)%3U];
                const bool aw=wet(a),bw=wet(b);
                if(aw==water)polygon[count++]=a;
                if(aw!=bw)polygon[count++]=intersection(a,b)[water?1U:0U];
            }
            const auto same_position=[&](auto ia,auto ib) {
                const auto& a=mesh_.vertices[ia].position;const auto& b=mesh_.vertices[ib].position;
                return a[0]==b[0] && a[1]==b[1] && a[2]==b[2];
            };
            std::size_t unique=0;
            for(std::size_t i=0;i<count;++i)
                if(unique==0 || !same_position(polygon[unique-1U],polygon[i]))polygon[unique++]=polygon[i];
            if(unique>1U && same_position(polygon[0],polygon[unique-1U]))--unique;
            count=unique;
            if(count<3U)continue;
            const auto area=[&](auto ia,auto ib,auto ic) {
                const auto& a=mesh_.vertices[ia].position;const auto& b=mesh_.vertices[ib].position;
                const auto& c=mesh_.vertices[ic].position;
                return (double(b[0])-a[0])*(double(c[2])-a[2])-(double(c[0])-a[0])*(double(b[2])-a[2]);
            };
            // Float rounding may leave three collinear boundary points in a
            // clipped quad. Choose its other diagonal so the middle point is
            // retained by both neighboring polygons, rather than dropping a
            // zero-area fan triangle and creating a T junction.
            std::size_t anchor=0;
            for(std::size_t candidate=0;candidate<count;++candidate) {
                bool valid=true;
                for(std::size_t i=1;i+1<count;++i)
                    valid&=area(polygon[candidate],polygon[(candidate+i)%count],polygon[(candidate+i+1U)%count])<0.0;
                if(valid){anchor=candidate;break;}
            }
            for(std::size_t i=1;i+1<count;++i) {
                const auto a=polygon[anchor],b=polygon[(anchor+i)%count],c=polygon[(anchor+i+1U)%count];
                if(area(a,b,c)<0.0)mesh_.indices.insert(mesh_.indices.end(),{a,b,c});
            }
        }
    }
private:
    bool water_at(double x,double z,double height) const noexcept {
        if(height>water_level)return false;
        // Unedited V5 land preserves its legacy shoreline exactly. Edited
        // below-water cuts only fill when connected to the authored water.
        return !field_.has_edited_surface(x,z) || field_.sample_authored_surface(x,z).water;
    }
    void prepare(std::uint32_t index) {
        if(index<fields_.size()&&std::isfinite(fields_[index]))return;
        const auto v=mesh_.vertices[index];
        set_height(index,field_.sample_render_height(v.position[0],v.position[2]));
    }
    TerrainRenderMesh& mesh_;
    std::vector<std::uint8_t>& visual_;
    const terrain::TerrainHeightfield& field_;
    std::function<void()> check_stop_;
    std::vector<float> fields_;
    std::unordered_map<std::uint64_t,std::array<std::uint32_t,2>> intersections_;
};
}
