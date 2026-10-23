#include "engine/assets/photo_building_sites.h"
#include "engine/assets/high_office_rebuilds.h"
#include "engine/assets/metropolitan_buildings.h"
#include "engine/graphics/asset_preview.h"
#include "engine/app/population_city_fixture.h"
#include "engine/assets/growable_buildings.h"
#include "engine/assets/japan_large_facilities.h"
#include "engine/assets/business_identity.h"
#include "engine/building/zoned_parcel_bridge.h"
#include "engine/land_use/zoning_placement.h"
#include "engine/transport/road_corridor.h"
#include "engine/ui/inspection.h"
#include <iostream>
#include <stdexcept>

namespace {
void check(bool condition,const std::string& message) {
    if(!condition)throw std::runtime_error(message);
}
bool letter(const metroplex::assets::AssetObject& o) {
    return o.name=="Raised sidewall metal letter" || o.name=="Extruded channel letter body" ||
        o.name=="Pin mounted entrance letter";
}
bool contains(const metroplex::assets::AssetObject& o,const std::array<float,3>& p) {
    if(o.kind!=metroplex::assets::AssetObjectKind::Box || o.rotation_degrees!=std::array<float,3>{})return false;
    for(unsigned axis=0;axis<3;++axis)
        if(std::abs(o.position[axis]-p[axis])>o.dimensions[axis]*.5F+.012F)return false;
    return true;
}
// Measure the actual occupied cross-section, including repeated balconies and
// facade relief, so a decorative cap cannot masquerade as a tower setback.
std::array<float,2> skyline_section(const metroplex::assets::AssetDocument& doc,float height) {
    std::array<float,2> low{{10000.F,10000.F}},high{{-10000.F,-10000.F}};
    for(const auto& o:doc.objects) {
        if(o.kind!=metroplex::assets::AssetObjectKind::Box || o.rotation_degrees!=std::array<float,3>{})continue;
        for(unsigned iy=0;iy<o.array_count[1];++iy) {
            const float y=o.position[1]+iy*o.array_spacing[1];
            if(height<y-o.dimensions[1]*.5F || height>y+o.dimensions[1]*.5F)continue;
            for(unsigned axis=0;axis<2;++axis) {
                const unsigned component=axis==0?0:2;
                const float end=(o.array_count[component]-1U)*o.array_spacing[component];
                low[axis]=std::min(low[axis],o.position[component]+std::min(0.F,end)-o.dimensions[component]*.5F);
                high[axis]=std::max(high[axis],o.position[component]+std::max(0.F,end)+o.dimensions[component]*.5F);
            }
        }
    }
    return {std::max(0.F,high[0]-low[0]),std::max(0.F,high[1]-low[1])};
}
}
int main() {
    try {
        using namespace metroplex;
        const auto asset_root=std::filesystem::current_path()/"bin/assets";
        // Use the real game's camera projection on compiled vertices. Object
        // order alone misses mirrored glyph shapes (E/L) and mirrored words.
        for(bool side:{false,true})for(const auto treatment:{assets::raised_lettering::Treatment::Metal,
            assets::raised_lettering::Treatment::Channel,assets::raised_lettering::Treatment::PinMounted}) {
            auto sample=assets::make_metropolitan_building(73);
            assets::kansa_buildings::Author author(sample);
            assets::raised_lettering::word(author,"EL",side?std::array<float,3>{3,3,0}:
                std::array<float,3>{0,3,3},1.F,treatment,side);
            graphics::RoadCamera camera;camera.projection=graphics::CameraProjection::Orthographic;
            camera.yaw=side?-1.5707963267948966:3.141592653589793;
            const auto rows=camera.clip_rows(1.0);
            std::vector<float> projected;
            for(const auto& object:sample.objects)if(letter(object)) {
                auto isolated=sample;isolated.objects={object};
                graphics::RoadRenderMesh mesh;std::string error;
                check(graphics::build_asset_preview_mesh(asset_root,isolated,mesh,&error),error);
                float screen_x=0;
                for(const auto& vertex:mesh.vertices)screen_x+=rows[0]*vertex.position[0]+
                    rows[1]*vertex.position[1]+rows[2]*vertex.position[2]+rows[3];
                projected.push_back(screen_x/static_cast<float>(mesh.vertices.size()));
            }
            check(projected.size()==6U,"EL orientation fixture stroke count");
            check(projected[0]<projected[1],"E spine must appear left of its arms from outside wall");
            check(projected[4]<projected[5],"L spine must appear left of its foot from outside wall");
            check(projected[0]<projected[4],"outside camera reads E before L on front and side");
        }
        auto city_config=app::population_city_config_for_target(200000U);
        city_config.enable_metropolitan_redevelopment=true;
        city_config.maximum_frontage=36.0;
        const auto city=app::make_population_city_blueprint(city_config);
        std::string city_error;
        check(app::validate_population_city_blueprint(city,&city_error),city_error);
        assets::GrowableBuildingCatalog catalog;catalog.reset_to_builtins(metroplex::assets::BuiltinBuildingRevisions::BeforeReferenceBatch);
        std::size_t large_sites=0,metropolitan_choices=0;
        for(const auto& parcel:city.parcels) {
            const auto& footprint=parcel.formation.footprint;
            if(footprint.width<22.0 || footprint.depth<20.0)continue;
            ++large_sites;
            const auto use=parcel.formation.land_use==building::BuildingUse::Office?
                assets::GrowableBuildingUse::Office:parcel.formation.land_use==building::BuildingUse::Commercial?
                assets::GrowableBuildingUse::Commercial:assets::GrowableBuildingUse::Residential;
            for(std::uint64_t seed=0;seed<32;++seed) {
                const auto selected=catalog.select(use,assets::GrowableBuildingDensity::High,3,
                    static_cast<float>(footprint.width),static_cast<float>(footprint.depth),seed,
                    static_cast<float>(footprint.center_x),static_cast<float>(footprint.center_z));
                if(selected && (catalog.resolve(selected->revision)->provenance.starts_with("Metroplex metropolitan architecture") ||
                    assets::photo_building_sites::owns_lot(*catalog.resolve(selected->revision))))
                    ++metropolitan_choices;
            }
        }
        check(large_sites>0 && metropolitan_choices>0,"metropolitan assets reachable in real collision-checked city parcels");
        std::cout<<large_sites<<" large city sites, "<<metropolitan_choices<<" metropolitan selections\n";
        // The facility geometry and painted-lot assertions below describe the
        // saved revision 1 skyline. Keep its full selection competition intact;
        // current high offices are exercised by high_office_review.
        const auto legacy_root=std::filesystem::temp_directory_path()/"metroplex_metropolitan_legacy";
        std::filesystem::remove_all(legacy_root);
        assets::PublishedAssetCatalog legacy_documents;
        for(const auto& current:catalog.assets()) {
            const auto* source=catalog.resolve({current.revision.id,1U});
            check(source!=nullptr,"saved metropolitan document resolves");
            assets::AssetRevision published;std::string error;
            check(legacy_documents.publish(*source,legacy_root,published,&error),error);
        }
        assets::GrowableBuildingCatalog legacy_catalog;
        legacy_catalog.append(legacy_documents);
        std::filesystem::remove_all(legacy_root);
        for (const std::size_t index : {28U, 33U}) {
            const auto& selection_catalog=legacy_catalog;
            const auto& asset = catalog.assets()[index];
            const assets::AssetRevision legacy_revision{asset.revision.id,1U};
            const auto* archived=catalog.resolve(legacy_revision);
            check(archived!=nullptr,"legacy large facility resolves");
            const auto& doc = *archived;
            const bool office = index == 28U;
            check(doc.id == assets::make_test_asset_uuid(0x47524F5741424C45ULL + index) &&
                selection_catalog.resolve(legacy_revision) != nullptr, "large facility retains saved asset identity");
            check(doc.name == (office ? "Metroplex Tower" : "Civic Market Tower"), "large facility name");
            check(doc.growable.footprint_width == (office ? 30.F : 36.F) &&
                doc.growable.footprint_depth == (office ? 26.F : 28.F), "large facility site contract");
            std::string error;
            check(assets::validate(doc, &error), doc.name + ": " + error);
            check(doc.objects.size() < 450U, doc.name + ": object budget");
            // Test actual cross-sections and traversable public space, not
            // just presence of decorative objects with expected names.
            const auto podium = skyline_section(doc, 8.F);
            const auto upper = skyline_section(doc, office ? 73.F : 48.F);
            check(podium[0] > upper[0] * 1.35F && podium[1] > upper[1] * 1.35F,
                doc.name + ": real broad podium and occupied upper setback");
            for (const auto& object : doc.objects) {
                const std::array<float,3> approach{0.F, 1.8F, office ? 7.6F : 10.4F};
                check(!contains(object, approach), doc.name + ": public entrance route blocked");
                if (!office)
                    check(!contains(object, {0.F, 1.8F, 6.7F}), "department store vestibule route blocked");
            }
            bool selected_on_large_site = false, selected_in_city = false;
            for (std::uint64_t seed = 0; seed < 512; ++seed) {
                const auto small = selection_catalog.select(doc.growable.use, assets::GrowableBuildingDensity::High,
                    3, 16.F, 11.F, seed);
                check(!small || small->revision.id != doc.id, "large facility fits an undersized parcel");
                const auto large = selection_catalog.select(doc.growable.use, assets::GrowableBuildingDensity::High,
                    3, 36.F, 28.F, seed);
                selected_on_large_site |= large && large->revision.id == doc.id;
            }
            // Exercise the player's painted high-density frontage path. The
            // fixed 200K map need not contain both uses at these site sizes.
            world::ChunkWorld zoning_world({0U, 4U, 0xB81D63U});
            transport::RoadNetworkSource roads;
            check(roads.add_node({1U, {10.0, 20.0}, {}}), "facility road start");
            check(roads.add_node({2U, {82.0, 20.0}, {}}), "facility road end");
            check(roads.add_segment({1U, 1U, 2U, transport::RoadProfile::Local,
                transport::RoadDirectionality::TwoWay, 128.0, 1.0, {}}), "facility road");
            land_use::ZoningSystem zoning(zoning_world, {.chunk_world_size = 128.0});
            const auto cells = land_use::build_roadside_zoning_grid(roads, 46.0, 20.0,
                {.cell_size=1.0, .frontage_depth=4.0, .query_radius=45.0, .maximum_cells=4096U});
            check(!zoning.create_rectangles(cells, office ? land_use::ZoningDesignationType::Office :
                land_use::ZoningDesignationType::Commercial, 3).empty(), "facility frontage zoning cells");
            const double street_edge = 20.0 + transport::road_corridor_type(transport::RoadProfile::Local).total_width * .5;
            check(zoning.create_rectangle({10.0, street_edge, 82.0, street_edge + 30.0},
                office ? land_use::ZoningDesignationType::Office : land_use::ZoningDesignationType::Commercial, 3) != 0U,
                "facility high-density zoning paint");
            const auto formation = building::build_zoned_parcel_formation(zoning_world, zoning, roads,
                {.chunk_world_size=128.0, .frontage_cell_size=1.0, .minimum_frontage=4.0,
                    .maximum_frontage=36.0, .low_density_maximum_frontage=10.0,
                    .medium_density_maximum_frontage=12.0, .parcel_depth=11.0, .high_density_maximum_depth=28.0});
            for (const auto& chunk : formation) for (const auto& parcel : chunk.candidates) {
                const auto& f = parcel.footprint;
                for (std::uint64_t seed = 0; seed < 512 && !selected_in_city; ++seed) {
                    const auto selected = selection_catalog.select(doc.growable.use, assets::GrowableBuildingDensity::High,
                        3, static_cast<float>(f.width), static_cast<float>(f.depth), seed,
                        static_cast<float>(f.center_x), static_cast<float>(f.center_z));
                    selected_in_city = selected && selected->revision.id == doc.id;
                }
            }
            check(selected_on_large_site && selected_in_city, doc.name + ": unreachable through player zoning");
            graphics::RoadRenderMesh full, compact, detail;
            check(graphics::build_asset_preview_mesh(asset_root, doc, full, &error), error);
            graphics::AssetPreviewLimits limits; limits.compact_facade_panels = true;
            check(graphics::build_asset_preview_mesh(asset_root, doc, compact, &error, limits), error);
            limits.compact_facade_panels = false; limits.facade_detail_only = true;
            check(graphics::build_asset_preview_mesh(asset_root, doc, detail, &error, limits), error);
            check(!detail.vertices.empty() && full.vertices.size() < 36000U &&
                full.indices.size() == compact.indices.size() + detail.indices.size(), doc.name + ": full/compact/detail contract");
            float top = 0;
            for (const auto& v : full.vertices) {
                check(std::isfinite(v.position[0]) && std::isfinite(v.position[1]) && std::isfinite(v.position[2]), "finite facility vertices");
                check(std::abs(v.position[0]) <= doc.growable.footprint_width * .5F + .025F &&
                    std::abs(v.position[2]) <= doc.growable.footprint_depth * .5F + .025F && v.position[1] >= -.025F,
                    doc.name + ": compiled mesh exceeds parcel");
                top = std::max(top, v.position[1]);
            }
            check(top >= (office ? 83.F : 57.F) && top <= (office ? 84.1F : 58.1F), doc.name + ": authored height");
            check(assets::signed_building_name(doc) == doc.name, "tenant sign cannot rename whole facility");
            std::cout << index << ' ' << doc.name << ": " << doc.objects.size() << " objects, "
                << full.vertices.size() << " vertices, height=" << top << '\n';
        }
        for(std::size_t index=73;index<81;++index) {
            const auto doc=assets::make_metropolitan_building(index);
            const auto& spec=assets::metropolitan_buildings::definitions[index-73];
            std::string error;
            check(assets::validate(doc,&error),doc.name+": "+error);
            check(doc.name==spec.name,"stable business/model identity");
            check(doc.objects.size()<450,doc.name+": object budget");
            if(index==76 || index==78 || index==80) {
                const float lower=index==80?24.F:35.F;
                const float upper=index==76?70.F:index==78?90.F:57.F;
                const auto shoulder=skyline_section(doc,lower),crown=skyline_section(doc,upper);
                check(crown[0]>3.F && crown[1]>3.F,doc.name+": occupied upper silhouette");
                check(crown[0]<shoulder[0]*.80F && crown[1]<shoulder[1]*.80F,
                    doc.name+": visible volumetric setbacks on both axes");
            }
            if(index==77 || index==79) {
                const auto paired=skyline_section(doc,35.F);
                const auto upper=skyline_section(doc,index==77?56.F:73.F);
                check(upper[0]<paired[0]*.72F,doc.name+": unequal wing heights cut skyline notch");
            }
            if(index==76 || index==79) {
                check(std::any_of(doc.objects.begin(),doc.objects.end(),[](const auto& o) {
                    return o.name=="Stone podium projecting fins";
                }),"department/redevelopment podium has stone fin relief");
                const float podium_top=index==76?15.F:18.F;
                check(std::none_of(doc.objects.begin(),doc.objects.end(),[&](const auto& o) {
                    return o.name.starts_with("Metropolitan glazing") && o.position[1]<podium_top;
                }),"stone podium cannot inherit continuous tower curtain wall");
            }
            std::size_t bodies=0,pins=0,channel=0,faces=0,entrance=0;
            std::size_t instances=0;
            for(std::size_t j=0;j<doc.objects.size();++j) {
                const auto& o=doc.objects[j];
                instances+=static_cast<std::size_t>(o.array_count[0])*o.array_count[1]*o.array_count[2];
                if(letter(o)) {
                    ++bodies;
                    check(o.kind==assets::AssetObjectKind::Box,"letters have solid mesh volume");
                    const bool side=o.name=="Raised sidewall metal letter";
                    check(o.dimensions[side?0U:2U]>=.119F,"letter extrusion remains measurable");
                    check(doc.materials[o.face_materials[0]].texture.empty(),"letters cannot be textured signboards");
                    if(o.name=="Extruded channel letter body")++channel;
                    if(o.name=="Pin mounted entrance letter")++entrance;
                    assets::AssetDocument isolated=doc;isolated.objects={o};
                    graphics::RoadRenderMesh full,compact;
                    check(graphics::build_asset_preview_mesh(asset_root,isolated,full,&error),error);
                    graphics::AssetPreviewLimits limits;limits.compact_facade_panels=true;
                    check(graphics::build_asset_preview_mesh(asset_root,isolated,compact,&error,limits),error);
                    check(full.indices.size()==36 && compact.indices.size()==36,
                        "solid letter sides survive compact runtime mesh");
                }
                if(o.name=="Channel letter face") {
                    ++faces;check(doc.materials[o.face_materials[0]].emission>0,"channel luminous face");
                }
                if(o.name=="Letter mounting pin") {
                    ++pins;check(j+1<doc.objects.size() && letter(doc.objects[j+1]),"each pin has a letter stroke");
                    const bool side=doc.objects[j+1].name=="Raised sidewall metal letter";
                    auto point=o.position;point[side?0U:2U]-=o.dimensions[side?0U:2U]*.5F;
                    const bool mounted=std::any_of(doc.objects.begin(),doc.objects.end(),[&](const auto& support) {
                        return !letter(support) && support.name!="Letter mounting pin" &&
                            support.name!="Channel letter face" && contains(support,point);
                    });
                    check(mounted,doc.name+": letter pin meets physical wall/lintel");
                }
            }
            check(bodies>20 && bodies==pins && channel==faces,"complete typography and fixing counts");
            check(index<76 || entrance>0,"tower has spaced pin-mounted entrance letters");
            check(instances<1500,doc.name+": repeated-object budget");
            graphics::RoadRenderMesh full,compact,detail;
            check(graphics::build_asset_preview_mesh(asset_root,doc,full,&error),error);
            graphics::AssetPreviewLimits limits;limits.compact_facade_panels=true;
            check(graphics::build_asset_preview_mesh(asset_root,doc,compact,&error,limits),error);
            limits.compact_facade_panels=false;limits.facade_detail_only=true;
            check(graphics::build_asset_preview_mesh(asset_root,doc,detail,&error,limits),error);
            check(full.indices.size()==compact.indices.size()+detail.indices.size(),"compact/detail exact partition");
            check(full.vertices.size()<36000,doc.name+": mesh vertex budget");
            for(const auto& v:full.vertices) {
                check(std::abs(v.position[0])<=spec.width*.5F+.025F,doc.name+": width bounds");
                check(std::abs(v.position[2])<=spec.depth*.5F+.025F,doc.name+": depth bounds");
                check(v.position[1]>=-.025F && v.position[1]<=spec.height+5.F,doc.name+": grounded height bounds");
            }
            // Upper tenant boards cannot touch the independent top lettering.
            for(const auto& sign:doc.objects)if(sign.name=="Business sign housing")
                check(sign.position[1]+sign.dimensions[1]*.5F<spec.height-2.2F,
                    doc.name+": tenant fascia clear of upper identity lettering");
            std::cout<<index<<" "<<doc.name<<": "<<doc.objects.size()<<" objects, "
                <<full.vertices.size()<<" vertices, "<<bodies<<" solid letter strokes\n";
        }
        return 0;
    } catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
}
