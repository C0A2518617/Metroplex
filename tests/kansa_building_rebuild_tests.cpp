#include "engine/assets/daily_shops.h"
#include "engine/assets/medium_commercial.h"
#include "engine/assets/high_commercial.h"
#include "engine/assets/high_office_rebuilds.h"
#include "builtin_catalog_fixture.h"
#include "engine/assets/low_office_rebuilds.h"
#include "engine/assets/medium_office_rebuilds.h"
#include "engine/assets/growable_buildings.h"
#include "engine/assets/residential_rebuilds.h"
#include "engine/assets/industrial_rebuilds.h"
#include "engine/assets/kansa_building_rebuild.h"
#include "engine/assets/urban_architectural_expression.h"
#include "engine/graphics/asset_preview.h"
#include <array>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool v,const std::string& message) { if(!v) throw std::runtime_error(message); }
bool has(const metroplex::assets::AssetDocument& d,std::string_view name) {
    return std::any_of(d.objects.begin(),d.objects.end(),[&](const auto& o){return o.name==name;});
}
void sign_clear_of_rafters(const metroplex::assets::AssetDocument& d,std::string_view rafter_name) {
    for(const auto& sign:d.objects)if(sign.name=="Business sign housing")
        for(const auto& rafter:d.objects)if(rafter.name==rafter_name) {
            // Both are unrotated; the repeated rafters run along depth only.
            const float separation=std::abs(sign.position[0]-rafter.position[0]);
            require(separation>(sign.dimensions[0]+rafter.dimensions[0])*.5F,
                d.name+": eaves rafter pierces sign face");
        }
}
std::array<float,3> rotate(std::array<float,3> p,const std::array<float,3>& degrees) {
    for(unsigned axis=0;axis<3;++axis) {
        const float c=std::cos(degrees[axis]*.01745329252F),s=std::sin(degrees[axis]*.01745329252F);
        const unsigned j=(axis+1)%3,k=(axis+2)%3;const float a=p[j],b=p[k];
        p[j]=a*c-b*s;p[k]=a*s+b*c;
    }
    return p;
}
void footprint(const metroplex::assets::AssetDocument& d) {
    for(const auto& o:d.objects) {
        std::vector<std::array<float,3>> corners;
        if(o.kind==metroplex::assets::AssetObjectKind::Cylinder) {
            for(unsigned n=0;n<o.segments;++n)for(float y:{-.5F,.5F}) {
                const float angle=6.28318530718F*n/o.segments;
                corners.push_back({std::sin(angle)*o.dimensions[0]*.5F,y*o.dimensions[1],std::cos(angle)*o.dimensions[2]*.5F});
            }
        } else for(float x:{-.5F,.5F})for(float y:{-.5F,.5F})for(float z:{-.5F,.5F})
            corners.push_back({x*o.dimensions[0],y*o.dimensions[1],z*o.dimensions[2]});
        for(auto p:corners) {
            p=rotate(p,o.rotation_degrees);
            for(unsigned axis:{0U,2U}) {
                const float start=p[axis]+o.position[axis],end=start+(o.array_count[axis]-1)*o.array_spacing[axis];
                const float bound=(axis==0?d.growable.footprint_width:d.growable.footprint_depth)*.5F;
                require(std::max(std::abs(start),std::abs(end))<=bound+.025F,d.name+": footprint escaped by "+o.name);
            }
        }
    }
}
}
int main() {
    try {
        using namespace metroplex;
        auto catalog=assets::make_builtin_growable_buildings(metroplex::assets::BuiltinBuildingRevisions::BeforeReferenceBatch);
        require(catalog.size()==94,"catalog remains append-only");
        assets::GrowableBuildingCatalog revisions;revisions.reset_to_builtins(metroplex::assets::BuiltinBuildingRevisions::BeforeReferenceBatch);
        std::size_t wall_condensers=0,street_sleeves=0,header_tanks=0;
        for (const auto& asset:catalog) {
            // The exact generic fittings are an immutable revision1 contract.
            const auto& d=*revisions.resolve({asset.revision.id,1U});
            unsigned condensers=0,sleeves=0,tanks=0,divisions=0;
            for (const auto& part:d.objects) {
                const bool street_service = part.name.starts_with("Japanese wall condenser") ||
                    part.name=="Japanese projecting tenant sleeve" ||
                    part.name=="Japanese sleeve wall bracket" ||
                    part.name.starts_with("Japanese roof tank") ||
                    part.name=="Japanese roof header tank" ||
                    part.name=="Japanese narrow tenant division";
                if (!street_service) continue;
                require(d.growable.density!=assets::GrowableBuildingDensity::Low,
                    d.name+": dense street fittings changed approved detached homes");
                std::array<float,3> extent{};
                for(float x:{-.5F,.5F})for(float y:{-.5F,.5F})for(float z:{-.5F,.5F}) {
                    const auto corner=rotate({x*part.dimensions[0],y*part.dimensions[1],
                        z*part.dimensions[2]},part.rotation_degrees);
                    for(unsigned axis=0;axis<3;++axis) extent[axis]=std::max(extent[axis],std::abs(corner[axis]));
                }
                for (unsigned axis:{0U,2U})
                    require(std::abs(part.position[axis])+extent[axis] <=
                        (axis==0?d.growable.footprint_width:d.growable.footprint_depth)*.5F,
                        d.name+": "+part.name+" crossed the parcel boundary");
                if (part.name=="Japanese wall condenser cabinet") {
                    ++condensers;
                    // Condensers must be attached to a real side wall, including
                    // offset/stepped wings; a nominal parcel envelope is insufficient.
                    require(std::any_of(d.objects.begin(),d.objects.end(),[&](const auto& wall) {
                        if (wall.kind!=assets::AssetObjectKind::Box || wall.dimensions[1]<5.F ||
                            wall.dimensions[0]<2.F || wall.dimensions[2]<2.F) return false;
                        const float dx=std::abs(part.position[0]-wall.position[0]);
                        return std::abs(dx-wall.dimensions[0]*.5F-.17F)<.002F &&
                            std::abs(part.position[2]-wall.position[2])+part.dimensions[2]*.5F<wall.dimensions[2]*.5F &&
                            part.position[1]-part.dimensions[1]*.5F>=wall.position[1]-wall.dimensions[1]*.5F &&
                            part.position[1]+part.dimensions[1]*.5F<=wall.position[1]+wall.dimensions[1]*.5F;
                    }),d.name+": condenser has no structural wall support");
                } else if (part.name=="Japanese projecting tenant sleeve") {
                    ++sleeves;
                    require(d.materials[part.face_materials[2]].texture.starts_with("sign_") &&
                        part.face_materials[2]==part.face_materials[3],
                        d.name+": sleeve lacks matching Japanese business faces");
                } else if (part.name=="Japanese roof header tank") {
                    ++tanks;
                    const float support_y=part.position[1]-.95F;
                    require(std::any_of(d.objects.begin(),d.objects.end(),[&](const auto& roof) {
                        return roof.kind==assets::AssetObjectKind::Box && roof.dimensions[1]>=5.F &&
                            std::abs(roof.position[1]+roof.dimensions[1]*.5F-support_y)<.002F &&
                            std::abs(part.position[0]-roof.position[0])+.60F<=roof.dimensions[0]*.5F &&
                            std::abs(part.position[2]-roof.position[2])+.54F<=roof.dimensions[2]*.5F;
                    }),d.name+": header tank floats outside its supporting roof tier");
                } else if (part.name=="Japanese narrow tenant division") ++divisions;
            }
            require(condensers<=4 && sleeves<=1 && tanks<=1 && divisions<=2,
                d.name+": Japanese service details exceeded the per-property budget");
            wall_condensers+=condensers;street_sleeves+=sleeves;header_tanks+=tanks;
        }
        require(wall_condensers>0 && street_sleeves>0 && header_tanks>0,
            "production catalogue lost Japanese street-service silhouettes");
        std::cout<<"Japanese building details: AC="<<wall_condensers
            <<" sleeves="<<street_sleeves<<" tanks="<<header_tanks<<'\n';
        {
            assets::AssetDocument sparse;
            sparse.id=assets::make_test_asset_uuid(0x535041525345ULL);
            sparse.name="Sparse authored apartment fixture";
            sparse.asset_type=assets::AssetBuilderType::Building;
            sparse.growable={true,assets::GrowableBuildingUse::Residential,
                assets::GrowableBuildingDensity::Medium,2U,8.F,10.F,8.F,.75F,1.25F,"japan"};
            sparse.materials.push_back({"Original facade",""});
            assets::AssetObject principal;
            principal.id=101U;principal.name="Apartment wing";
            principal.position={0,6,0};principal.dimensions={5,12,6};
            sparse.objects.push_back(principal);
            const auto original_count=sparse.objects.size();
            std::uint32_t highest=1U;
            for(const auto& object:sparse.objects)highest=std::max(highest,object.id);
            sparse.objects.back().id=highest+100U;
            assets::detail_urban_expression(sparse,3U);
            require(sparse.objects.size()>original_count,"sparse identity fixture appended no architecture");
            for(auto i=original_count;i<sparse.objects.size();++i)
                require(sparse.objects[i].id>highest+100U,"architectural detail reused a sparse identity");
            std::string error;
            const bool valid=assets::validate(sparse,&error);
            require(valid,"sparse object identity fixture: "+error);
        }
        constexpr std::array<std::size_t,23> targets{6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,56,58,59,60};
        constexpr std::array<std::array<float,2>,23> footprints{{{13,10},{15.5F,10},{4.5F,6},{5,6.5F},{5.5F,7},{6.5F,8},{7,8.5F},{14,10},{16,10},
            {8,12},{9,13.5F},{10,15},{9.5F,13.5F},{11,15.5F},{14.5F,10},{16,10},{4.5F,6.5F},{5,7},{5.5F,7.5F},{12,9},{14,10},{12,10},{13,10}}};
        for(std::size_t i=0;i<catalog.size();++i) {
            const auto& d=catalog[i].document;
            std::string validation_error;
            const bool valid=assets::validate(d,&validation_error);
            require(valid,d.name+": "+validation_error);
            require(catalog[i].revision.id==assets::make_test_asset_uuid(0x47524F5741424C45ULL+i),"stable asset ID");
            const bool replaced_house=i==1U || i==37U || i==38U || i==43U;
            const bool photo_v2_house=i==0U || i==2U || i==36U;
            const bool revised_estate=i==3U || i==4U;
            const bool industrial=assets::industrial_rebuilds::owns_lot(d);
            if(industrial && i>=84) {require(catalog[i].revision.revision==2,"photographic industrial revision 2");continue;}
            const bool revised_residence=assets::residential_rebuilds::owns_lot(d) || industrial ||
                assets::low_office_rebuilds::owns_lot(d) || assets::medium_office_rebuilds::owns_lot(d) ||
                assets::high_office_rebuilds::owns_lot(d);
            const auto expected_revision=assets::daily_shops::contains(i)?assets::daily_shops::revision(i):
                assets::medium_commercial::contains(i)?assets::medium_commercial::revision(i):
                assets::high_commercial::contains(i)?assets::high_commercial::revision(i):
                i==0U?4U:i==8U?9U:i==9U?3U:i==15U?6U:industrial?3U:
                photo_v2_house || revised_residence?2U:replaced_house || revised_estate?3U:1U;
            require(catalog[i].revision.revision==expected_revision,"expected immutable published revision");
            if(catalog[i].revision.revision>1U) {
                // Exact Kansa parts/footprints below describe the saved rev1,
                // while current complete sites have dedicated model reviews.
                const auto* original=revisions.resolve({d.id,1U});
                require(original!=nullptr,"immutable Kansa revision1 resolves");
                catalog[i]={{original->id,1U},*original};continue;
            }
            if(revised_residence) {
                const auto* previous=revisions.resolve({d.id,1});
                require(previous!=nullptr,"residential replacement retains original archive");
                // The tests below assert the original Kansa/urban-block parts;
                // preserve that saved-geometry coverage. New plans are checked
                // by the residential and low/medium/high-office production reviews.
                catalog[i]={{previous->id,1},*previous};
                continue;
            }
            if(revised_estate)for(const std::uint64_t revision:{1U,2U})
                require(revisions.resolve({d.id,revision})!=nullptr,"estate retains both historical revisions");
            if(photo_v2_house) {
                const auto* previous=revisions.resolve({d.id,1});
                require(previous!=nullptr,"photo replacement retains original archive");
                if(i==0) require(previous->name=="Maple Detached" && d.provenance.starts_with("Metroplex photo kawara v2"),"kawara replacement retains original archive");
                if(i==2) require(previous->name=="Canal Row House" && d.provenance.starts_with("Metroplex photo colonnade v2"),"colonnade replacement retains original archive");
                if(i==36) require(previous->name=="Machiya Shop House" && d.provenance.starts_with("Metroplex photo ochre louver v2"),"ochre louver replacement retains original archive");
            }
            if(replaced_house) {
                require(d.provenance.find("photo detached v2")!=std::string::npos,
                    "palette revision retains the completed photo-house geometry contract");
                for(const std::uint64_t revision:{1U,2U}) {
                    const auto* previous=revisions.resolve({catalog[i].revision.id,revision});
                    require(previous!=nullptr && previous->id==d.id,"replaced house retains both saved revisions");
                    require((previous->provenance.find("photo detached v2")!=std::string::npos)==(revision==2U),
                        "original legacy and first photo-house revisions remain distinct");
                    auto original=*previous;assets::rebuild_kansa_building(original,i);
                    require(assets::deterministic_hash(original)==assets::deterministic_hash(*previous),
                        "archived approved model remains an exact Kansa no-op");
                }
            }
            if(i==8U || i==9U) {
                // Exact crate geometry and 4.5 x 6 m footprint below are rev1.
                const auto* previous=revisions.resolve({d.id,1U});
                require(previous!=nullptr,"original grocery revision remains resolvable");
                catalog[i]={{previous->id,1U},*previous};
                continue;
            }
            const bool dedicated_shop=i==8U || i==9U;
            require(d.provenance.starts_with("Metroplex kansa architecture rebuild ")==
                (assets::is_kansa_building(i) && !dedicated_shop),
                "only non-dedicated rejected entries retain Kansa geometry");
            if(!assets::is_kansa_building(i)) {
                auto original=d;assets::rebuild_kansa_building(original,i);
                require(assets::deterministic_hash(original)==assets::deterministic_hash(d),"approved model is an exact no-op");
            }
        }
        for(std::size_t t=0;t<targets.size();++t) {
            const auto i=targets[t];const auto& d=catalog[i].document;std::string error;
            require(assets::validate(d,&error),d.name+": "+error);
            require(d.growable.footprint_width==footprints[t][0] && d.growable.footprint_depth==footprints[t][1],d.name+": selection footprint changed");
            footprint(d);
            if(i==8U || i==9U) {
                require(has(d,i==8U?"Street crate open base":"Cafe chair timber leg"),
                    d.name+": dedicated small-shop trade furniture absent");
                graphics::RoadRenderMesh shop_mesh;
                require(graphics::build_asset_preview_mesh(std::filesystem::current_path()/"bin/assets",
                    d,shop_mesh,&error),d.name+": "+error);
                require(!shop_mesh.vertices.empty() && shop_mesh.vertices.size()<20000U,
                    d.name+": dedicated small-shop geometry budget");
                for(const auto& v:shop_mesh.vertices) for(float c:v.position)
                    require(std::isfinite(c),d.name+": finite dedicated shop mesh");
                continue;
            }
            require(has(d,"Rainwater downpipe"),d.name+": missing rainwater handling");
            require(has(d,"Urban window glazing") || has(d,"Factory side wall base"),d.name+": missing actual facade construction");
            std::size_t instances=0;
            for(const auto& o:d.objects)instances+=o.array_count[0]*o.array_count[1]*o.array_count[2];
            require(instances<1600,d.name+": bounded geometry budget");
            graphics::RoadRenderMesh mesh;
            require(graphics::build_asset_preview_mesh(std::filesystem::current_path()/"bin/assets",d,mesh,&error),d.name+": "+error);
            require(!mesh.vertices.empty() && !mesh.indices.empty(),d.name+": actual production mesh");
            for(const auto& v:mesh.vertices) for(float c:v.position)require(std::isfinite(c),d.name+": finite mesh");
            std::cout<<i<<' '<<d.name<<" objects="<<d.objects.size()<<" instances="<<instances<<" vertices="<<mesh.vertices.size()<<'\n';
        }
        require(has(catalog[6].document,"Rear access walkway slabs"),"apartment rear circulation");
        for(std::size_t i=61;i<73;++i) {
            const auto& d=catalog[i].document;std::string error;
            require(assets::validate(d,&error),d.name+": "+error);
            footprint(d);
            graphics::RoadRenderMesh mesh;
            require(graphics::build_asset_preview_mesh(std::filesystem::current_path()/"bin/assets",d,mesh,&error),d.name+": "+error);
            require(!mesh.vertices.empty(),d.name+": authored geometry missing");
            graphics::RoadRenderMesh compact;
            graphics::AssetPreviewLimits compact_limits;compact_limits.compact_facade_panels=true;
            require(graphics::build_asset_preview_mesh(std::filesystem::current_path()/"bin/assets",d,compact,&error,compact_limits),d.name+": compact geometry missing");
            auto body=d;
            std::erase_if(body.objects,[](const auto& o){return graphics::is_authored_life_detail_part(o.name);});
            graphics::RoadRenderMesh body_mesh;
            require(graphics::build_asset_preview_mesh(std::filesystem::current_path()/"bin/assets",body,body_mesh,&error),d.name+": body geometry missing");
            const auto extent=[](const auto& mesh,unsigned axis,bool maximum) {
                float result=maximum?-1.e20F:1.e20F;
                for(const auto& vertex:mesh.vertices)
                    result=maximum?std::max(result,vertex.position[axis]):std::min(result,vertex.position[axis]);
                return result;
            };
            for(unsigned axis=0;axis<3;++axis)for(bool maximum:{false,true}) {
                require(std::abs(extent(body_mesh,axis,maximum)-extent(compact,axis,maximum))<.001F,
                    d.name+": compact silhouette bounds changed on axis "+std::to_string(axis)+
                    (maximum?" max ":" min ")+std::to_string(extent(body_mesh,axis,maximum))+" vs "+
                    std::to_string(extent(compact,axis,maximum)));
                require(maximum?extent(mesh,axis,true)>=extent(compact,axis,true)-.001F:
                    extent(mesh,axis,false)<=extent(compact,axis,false)+.001F,
                    d.name+": compact body extends beyond the detailed building");
            }
            std::size_t instances=0;
            for(const auto& o:d.objects) instances+=o.array_count[0]*o.array_count[1]*o.array_count[2];
            require(instances<1100,d.name+": urban block geometry budget");
            const bool court=i==62 || i==63 || i==65 || i==68 || i==69 || i==71 || i==72;
            if(court) {
                unsigned wings=0;
                for(const auto& o:d.objects) if(o.name=="Urban block main wing" || o.name=="Urban block court wing") {
                    ++wings;
                    // A point 1m behind the frontage must remain outside all
                    // storey masses: no invisible bounding-box fill of the court.
                    const float z=d.growable.footprint_depth*.5F-3.0F;
                    require(std::abs(o.position[0])>o.dimensions[0]*.5F ||
                        std::abs(z-o.position[2])>o.dimensions[2]*.5F,d.name+": courtyard filled");
                }
                require(wings>=2 && wings<=3,d.name+": real court wings missing");
                for(const auto& fitting:d.objects)
                    if(fitting.name=="Continuous retail awning" || fitting.name=="Business sign housing")
                        for(const auto& wing:d.objects)if(wing.name=="Urban block court wing") {
                            const bool overlap_x=std::abs(fitting.position[0]-wing.position[0])<
                                (fitting.dimensions[0]+wing.dimensions[0])*.5F;
                            const bool overlap_z=std::abs(fitting.position[2]-wing.position[2])<
                                (fitting.dimensions[2]+wing.dimensions[2])*.5F;
                            require(!overlap_x || !overlap_z,d.name+": retail fitting intersects court wing");
                        }
            }
            require(has(d,"Street entrance threshold"),d.name+": street access missing");
            require(has(d,"Urban roof service plinth"),d.name+": supported roof equipment missing");
        }
        require(has(catalog[7].document,"Corner winter garden sill"),"different apartment silhouette");
        // Ordinary narrow, frequently selected buildings receive architectural
        // relief too; broad append-only models must not be the sole improvement.
        for(const auto i:{25U,26U,27U,47U,49U,51U}) {
            const auto& d=catalog[i].document;
            require(std::any_of(d.objects.begin(),d.objects.end(),[](const auto& o) {
                return o.name=="Office paired vertical shade blade" || o.name=="Office deep horizontal sunshade" ||
                    o.name=="Commercial projecting ceramic bay";
            }),d.name+": narrow urban architectural relief absent");
        }
        for(std::size_t i=15;i<=19;++i) {
            const auto& d=catalog[i].document;
            const auto wing=std::find_if(d.objects.begin(),d.objects.end(),[](const auto& o) {
                return o.name=="Workshop reception side wing" || o.name=="Warehouse dispatch side wing" ||
                    o.name=="Freight operations side wing" || o.name=="Fabrication office side wing";
            });
            require(wing!=d.objects.end(),d.name+": functional service wing absent");
            require(std::abs(wing->position[1]-wing->dimensions[1]*.5F)<.001F,d.name+": service wing not grounded");
            require(wing->dimensions[2]<d.growable.footprint_depth*.75F,d.name+": service wing lost stepped plan");
        }
        require(has(catalog[8].document,"Street crate open base"),"grocery trading frontage");
        require(has(catalog[9].document,"Cafe chair timber leg"),"cafe furniture supports");
        require(has(catalog[10].document,"Arcade paved passage"),"arcade through passage");
        require(has(catalog[11].document,"Emergency stair tread"),"tenant rear stair circulation");
        require(has(catalog[12].document,"Mall atrium glazed side"),"mall atrium elevation");
        require(has(catalog[13].document,"Plaza terrace pergola columns"),"plaza terrace supports");
        for(const auto& o:catalog[13].document.objects)if(o.name=="Rainwater downpipe")
            require(o.position[1]+o.dimensions[1]*.5F<=7.3F,"plaza podium pipe is supported by podium wall");
        require(has(catalog[14].document,"Department fluted stone pilasters"),"department-store architecture");
        for(std::size_t i=15;i<=21;++i) {
            require(has(catalog[i].document,"Loading bay recessed interior"),"factory loading depth");
            require(has(catalog[i].document,"Factory rear service door"),"factory rear service access");
        }
        require(has(catalog[15].document,"Workshop lifting arms"),"both runtime industrial variants share rebuilt workshop");
        require(has(catalog[16].document,"Sawtooth roof northlight"),"fabrication northlight roof");
        require(has(catalog[17].document,"Warehouse raised pallet stacks"),"warehouse handling detail");
        require(has(catalog[18].document,"Assembly gantry crane beam"),"assembly crane structure");
        require(has(catalog[19].document,"Freight dispatch office"),"freight operations room");
        require(has(catalog[20].document,"Dust collector support frame"),"foundry process supports");
        require(has(catalog[21].document,"Automated plant cleanroom tower"),"automated plant massing");
        require(has(catalog[22].document,"Studio roof skylight"),"startup loft daylight");
        require(has(catalog[23].document,"Accountants brick pilasters"),"accountant masonry frontage");
        require(has(catalog[24].document,"Design studio roof lantern"),"design studio daylight");
        require(has(catalog[56].document,"Hall rear goods shutters"),"hall tenant servicing");
        require(has(catalog[58].document,"Department pilaster capitals"),"department facade depth");
        require(has(catalog[59].document,"Restaurant projecting vestibule floor"),"restaurant entry depth");
        sign_clear_of_rafters(catalog[59].document,"Restaurant rafter ends");
        require(has(catalog[60].document,"Electronics sun screen ribs"),"electronics facade depth");
        // Exercise production selection, not just isolated preview documents.
        const auto selector=test::revision_one_catalog(revisions);
        std::size_t rebuilt_selected=0;
        for(const auto use:{assets::GrowableBuildingUse::Residential,assets::GrowableBuildingUse::Commercial,
            assets::GrowableBuildingUse::Office,assets::GrowableBuildingUse::Industrial})
            for(const auto density:{assets::GrowableBuildingDensity::Low,assets::GrowableBuildingDensity::Medium,
                assets::GrowableBuildingDensity::High}) {
                const auto level=density==assets::GrowableBuildingDensity::Low ? 1U :
                    density==assets::GrowableBuildingDensity::Medium ? 2U : 3U;
                for(unsigned seed=0;seed<64;++seed) {
                    // Completed apartment sites retain their authored metre scale
                    // and require a parcel large enough for the entire site.
                    const bool apartment=use==assets::GrowableBuildingUse::Residential &&
                        density!=assets::GrowableBuildingDensity::Low;
                    const bool industrial=use==assets::GrowableBuildingUse::Industrial;
                    const bool low_office=use==assets::GrowableBuildingUse::Office &&
                        density==assets::GrowableBuildingDensity::Low;
                    const bool medium_office=use==assets::GrowableBuildingUse::Office &&
                        density==assets::GrowableBuildingDensity::Medium;
                    const bool high_office=use==assets::GrowableBuildingUse::Office &&
                        density==assets::GrowableBuildingDensity::High;
                    const auto binding=selector.select(use,density,static_cast<std::uint8_t>(level),
                        high_office?32.F:industrial?32.F:apartment?28.F:16.F,high_office?32.F:industrial?28.F:apartment?24.F:medium_office?18.F:low_office?16.F:12.F,seed);
                    require(binding.has_value(),"city lot selects an asset");
                    const auto* d=selector.resolve(binding->revision);
                    require(d!=nullptr,"selected published revision resolves");
                    if(d->provenance.starts_with("Metroplex kansa architecture rebuild ")) ++rebuilt_selected;
                }
            }
        require(rebuilt_selected>0,"rebuilt architecture reachable in production selector");
        std::cout<<"Production selections using rebuilt architecture: "<<rebuilt_selected<<" / 768\n";
        for(const auto i:{3U,4U,5U,25U,26U,27U,53U,54U,55U}) {
            const auto& d=catalog[i].document;
            require(!has(d,"Roof plant connecting duct"),"ordinary roof avoids disconnected process duct");
            graphics::RoadRenderMesh mesh;std::string error;
            require(graphics::build_asset_preview_mesh(std::filesystem::current_path()/"bin/assets",d,mesh,&error),error);
            std::cout<<i<<' '<<d.name<<" city roof vertices="<<mesh.vertices.size()<<'\n';
        }
        return 0;
    } catch(const std::exception& e) {std::cerr<<e.what()<<'\n';return 1;}
}
