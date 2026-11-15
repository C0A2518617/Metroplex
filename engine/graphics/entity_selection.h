#pragma once

#include "engine/graphics/road_activity.h"
#include "engine/graphics/fallback_building_mesh.h"
#include "engine/graphics/individual_visual.h"
#include "engine/graphics/train_selection.h"
#include "engine/graphics/vegetation_render_data.h"
#include "shaders/vegetation_lod.h"
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <new>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace metroplex::graphics {

inline std::uint64_t selection_cell_key(int x, int z) noexcept {
    return (std::uint64_t(std::uint32_t(x)) << 32U) | std::uint32_t(z);
}

struct SelectionLocalBounds { double minx=0,miny=0,minz=0,maxx=0,maxy=0,maxz=0; };
inline SelectionLocalBounds selection_local_bounds(const RoadRenderMesh& mesh) {
    SelectionLocalBounds b;
    if(mesh.vertices.empty()) return b;
    b.minx=b.maxx=mesh.vertices.front().position[0];
    b.miny=b.maxy=mesh.vertices.front().position[1];
    b.minz=b.maxz=mesh.vertices.front().position[2];
    for(const auto& v:mesh.vertices) {
        b.minx=std::min(b.minx,double(v.position[0]));b.maxx=std::max(b.maxx,double(v.position[0]));
        b.miny=std::min(b.miny,double(v.position[1]));b.maxy=std::max(b.maxy,double(v.position[1]));
        b.minz=std::min(b.minz,double(v.position[2]));b.maxz=std::max(b.maxz,double(v.position[2]));
    }
    return b;
}
inline const RoadRenderMesh& selection_tree_prototype(unsigned variant,unsigned lod) {
    static std::array<std::array<std::optional<RoadRenderMesh>,3U>,forest_species.size()> cache;
    variant=std::min<unsigned>(variant,static_cast<unsigned>(forest_species.size()-1U));lod=std::min(lod,2U);
    auto& mesh=cache[variant][lod];
    if(!mesh) mesh=lod==0U ? build_terrain_tree_prototype(variant) :
        build_terrain_forest_lod_prototype(static_cast<TerrainVegetationLod>(lod),variant);
    return *mesh;
}
inline SelectionLocalBounds selection_tree_bounds(unsigned variant,unsigned lod) {
    static std::array<std::array<std::optional<SelectionLocalBounds>,3U>,forest_species.size()> cache;
    variant=std::min<unsigned>(variant,static_cast<unsigned>(forest_species.size()-1U));lod=std::min(lod,2U);
    auto& bounds=cache[variant][lod];
    if(!bounds) bounds=selection_local_bounds(selection_tree_prototype(variant,lod));
    return *bounds;
}

// Match the fallback instancing shader, including its separate foundation
// height rule, while extracting only the selected instance's prototype.
inline RoadRenderMesh selection_fallback_building_mesh(const FallbackBuildingMeshAtlas& atlas,
    const BuildingArchetype& asset,const BuildingInstance& instance) {
    RoadRenderMesh result;
    const auto* prototype=atlas.find(asset.id);
    if(!prototype) return result;
    const auto range=prototype->lods[std::min<std::uint8_t>(instance.lod,2U)];
    if(range.first_index>atlas.indices.size() || range.index_count>atlas.indices.size()-range.first_index) return result;
    result.vertices.reserve(range.index_count);result.indices.reserve(range.index_count);
    result.structural_values.reserve(range.index_count);
    const double c=std::cos(instance.rotation),s=std::sin(instance.rotation);
    for(std::uint32_t n=0;n<range.index_count;++n) {
        const auto index=atlas.indices[range.first_index+n];
        if(index>=atlas.vertices.size()) return {};
        const auto& source=atlas.vertices[index];
        const double x=source.position[0]*asset.footprint_width*instance.scale;
        const double z=source.position[2]*asset.footprint_depth*instance.scale;
        const double y=source.position[1]*(source.surface==static_cast<std::uint32_t>(FallbackBuildingSurface::Foundation) ?
            std::max(.18F,instance.foundation_depth) : asset.height*instance.scale);
        RoadRenderVertex vertex{};
        vertex.position[0]=float(instance.position_x+x*c-z*s);
        vertex.position[1]=float(instance.position_y+y);
        vertex.position[2]=float(instance.position_z+x*s+z*c);
        result.indices.push_back(static_cast<std::uint32_t>(result.vertices.size()));
        result.vertices.push_back(vertex);result.structural_values.push_back(0U);
    }
    return result;
}
// Exact triangles after a cheap OBB test. A tree's nonuniform crown growth is
// applied per vertex just as in the instanced vegetation vertex shader.
inline std::optional<double> selection_mesh_ray(const RoadRenderMesh& mesh,
    const double o[3],const double d[3],double limit,std::uint32_t vegetation_cover=0U) {
    std::optional<double> best;
    const auto position=[&](std::uint32_t i) {
        const auto& v=mesh.vertices[i];
        const double grow=vegetation_broaden_crown(vegetation_cover,v.asset_material)?1.25:1.0;
        return std::array<double,3>{v.position[0]*grow,v.position[1],v.position[2]*grow};
    };
    for(std::size_t i=0;i+2<mesh.indices.size();i+=3) {
        const auto a=mesh.indices[i],b=mesh.indices[i+1],c=mesh.indices[i+2];
        if(a>=mesh.vertices.size() || b>=mesh.vertices.size() || c>=mesh.vertices.size())continue;
        const auto p=position(a),q=position(b),r=position(c);
        const std::array<double,3> e1{q[0]-p[0],q[1]-p[1],q[2]-p[2]};
        const std::array<double,3> e2{r[0]-p[0],r[1]-p[1],r[2]-p[2]};
        const std::array<double,3> cross{d[1]*e2[2]-d[2]*e2[1],d[2]*e2[0]-d[0]*e2[2],d[0]*e2[1]-d[1]*e2[0]};
        const double determinant=e1[0]*cross[0]+e1[1]*cross[1]+e1[2]*cross[2];
        if(std::abs(determinant)<1e-12)continue;
        const double inv=1.0/determinant;
        const std::array<double,3> v{o[0]-p[0],o[1]-p[1],o[2]-p[2]};
        const double u=(v[0]*cross[0]+v[1]*cross[1]+v[2]*cross[2])*inv;
        if(u<0.0 || u>1.0)continue;
        const std::array<double,3> normal{v[1]*e1[2]-v[2]*e1[1],v[2]*e1[0]-v[0]*e1[2],v[0]*e1[1]-v[1]*e1[0]};
        const double w=(d[0]*normal[0]+d[1]*normal[1]+d[2]*normal[2])*inv;
        if(w<0.0 || u+w>1.0)continue;
        const double t=(e2[0]*normal[0]+e2[1]*normal[1]+e2[2]*normal[2])*inv;
        if(t>=0.0 && t<limit){limit=t;best=t;}
    }
    return best;
}

struct SelectionNearRayHit { double distance=0.0, separation=0.0; };
// Small-pixel picking aid: measure the pointer ray against the actual triangle
// edges. The result is still the object's real mesh and its depth, never a
// replacement box; an exact intersection always takes precedence.
inline std::optional<SelectionNearRayHit> selection_mesh_near_ray(const RoadRenderMesh& mesh,
    const double o[3],const double d[3],double limit,double radius) {
    const double dd=d[0]*d[0]+d[1]*d[1]+d[2]*d[2];
    if(dd<1e-12 || !(radius>0.0))return {};
    double best_sq=radius*radius;std::optional<SelectionNearRayHit> best;
    for(std::size_t i=0;i+2U<mesh.indices.size();i+=3U) for(unsigned edge=0;edge<3U;++edge) {
        const auto a=mesh.indices[i+edge],b=mesh.indices[i+(edge+1U)%3U];
        if(a>=mesh.vertices.size() || b>=mesh.vertices.size())continue;
        const auto& p=mesh.vertices[a].position;const auto& q=mesh.vertices[b].position;
        const double e[]{double(q[0])-p[0],double(q[1])-p[1],double(q[2])-p[2]};
        const double w[]{o[0]-p[0],o[1]-p[1],o[2]-p[2]};
        const double ee=e[0]*e[0]+e[1]*e[1]+e[2]*e[2];if(ee<1e-12)continue;
        const double de=d[0]*e[0]+d[1]*e[1]+d[2]*e[2];
        const double dw=d[0]*w[0]+d[1]*w[1]+d[2]*w[2];
        const double ew=e[0]*w[0]+e[1]*w[1]+e[2]*w[2];
        const double det=dd*ee-de*de;
        double u=std::clamp(det>1e-12 ? (dd*ew-de*dw)/det : ew/ee,0.0,1.0);
        double t=(de*u-dw)/dd;
        if(t<0.0){t=0.0;u=std::clamp(ew/ee,0.0,1.0);}
        if(t>=limit)continue;
        const double x=w[0]+t*d[0]-u*e[0],y=w[1]+t*d[1]-u*e[1],z=w[2]+t*d[2]-u*e[2];
        const double distance_sq=x*x+y*y+z*z;
        if(distance_sq<best_sq) {best_sq=distance_sq;best=SelectionNearRayHit{t,std::sqrt(distance_sq)};}
    }
    return best;
}

class IndividualPickIndex {
public:
    struct Hit { IndividualVisualRange visual; double distance=0.0; };
    struct NearHit { Hit hit; double separation=0.0; };
    void update(const RoadRenderMesh* mesh,std::vector<IndividualVisualRange> ranges) {
        clear();add(mesh,ranges);
    }
    void clear() { entries_.clear();cells_.clear();by_id_.clear(); }
    [[nodiscard]] std::size_t size() const noexcept { return entries_.size(); }
    template<class Visitor> void visit(Visitor&& visitor) const {
        for(const auto& entry:entries_)visitor(entry.visual,*entry.mesh);
    }
    void add(const RoadRenderMesh* mesh,std::span<const IndividualVisualRange> ranges) {
        if(!mesh)return;
        for(const auto& r:ranges) {
            if(!r.id || !r.vertex_count || !r.index_count)continue;
            const auto i=entries_.size();entries_.push_back({r,mesh});
            by_id_.emplace(r.id,i);
            const int x0=cell(r.minimum[0]),x1=cell(r.maximum[0]);
            const int z0=cell(r.minimum[2]),z1=cell(r.maximum[2]);
            if(x1-x0>16 || z1-z0>16)continue;
            for(int x=x0;x<=x1;++x)for(int z=z0;z<=z1;++z)
                cells_[selection_cell_key(x,z)].push_back(i);
        }
    }
    [[nodiscard]] const IndividualVisualRange* find(std::uint64_t id,std::uint32_t source) const {
        const auto [first,last]=by_id_.equal_range(id);
        for(auto it=first;it!=last;++it)if(entries_[it->second].visual.source==source)return &entries_[it->second].visual;
        return nullptr;
    }
    [[nodiscard]] RoadRenderMesh mesh(const IndividualVisualRange& range) const {
        const auto [first,last]=by_id_.equal_range(range.id);
        for(auto it=first;it!=last;++it) {
            const auto& entry=entries_[it->second];
            if(entry.visual.source==range.source)return individual_visual_mesh(*entry.mesh,entry.visual);
        }
        return {};
    }
    [[nodiscard]] std::optional<Hit> pick(const double o[3],const double d[3],double limit) const {
        if(entries_.empty() || !std::isfinite(limit) || limit<=0.0)return {};
        std::optional<Hit> result;
        int x=cell(o[0]),z=cell(o[2]);
        const int endx=cell(o[0]+d[0]*limit),endz=cell(o[2]+d[2]*limit);
        const int sx=d[0]>0?1:-1,sz=d[2]>0?1:-1;
        const double inf=std::numeric_limits<double>::infinity();
        const double stepx=std::abs(d[0])<1e-9?inf:32.0/std::abs(d[0]);
        const double stepz=std::abs(d[2])<1e-9?inf:32.0/std::abs(d[2]);
        double tx=std::abs(d[0])<1e-9?inf:((x+(sx>0?1:0))*32.0-o[0])/d[0];
        double tz=std::abs(d[2])<1e-9?inf:((z+(sz>0?1:0))*32.0-o[2])/d[2];
        std::unordered_set<std::size_t> visited;
        for(unsigned n=0;n<8192;++n) {
            const auto cell_entry=cells_.find(selection_cell_key(x,z));
            if(cell_entry!=cells_.end()) for(const auto index:cell_entry->second) {
                if(!visited.insert(index).second)continue;
                const auto& entry=entries_[index];const auto& r=entry.visual;double enter=0.0,leave=limit;
                for(unsigned axis=0;axis<3 && enter<=leave;++axis) {
                    if(std::abs(d[axis])<1e-9) {
                        if(o[axis]<r.minimum[axis] || o[axis]>r.maximum[axis])leave=-1.0;
                    } else {
                        double a=(r.minimum[axis]-o[axis])/d[axis],b=(r.maximum[axis]-o[axis])/d[axis];
                        if(a>b)std::swap(a,b);enter=std::max(enter,a);leave=std::min(leave,b);
                    }
                }
                if(enter>leave)continue;
                const auto part=individual_visual_mesh(*entry.mesh,r);
                if(const auto hit=selection_mesh_ray(part,o,d,limit)) {limit=*hit;result=Hit{r,*hit};}
            }
            if(x==endx && z==endz)break;
            if(tx<tz){x+=sx;tx+=stepx;}else{z+=sz;tz+=stepz;}
        }
        return result;
    }
    [[nodiscard]] std::optional<NearHit> pick_near(const double o[3],const double d[3],double limit,double radius) const {
        if(entries_.empty() || !std::isfinite(limit) || limit<=0.0 || !(radius>0.0))return {};
        std::optional<NearHit> result;std::unordered_set<std::size_t> visited;
        int x=cell(o[0]),z=cell(o[2]);const int endx=cell(o[0]+d[0]*limit),endz=cell(o[2]+d[2]*limit);
        const int sx=d[0]>0?1:-1,sz=d[2]>0?1:-1;const double inf=std::numeric_limits<double>::infinity();
        const double stepx=std::abs(d[0])<1e-9?inf:32.0/std::abs(d[0]);
        const double stepz=std::abs(d[2])<1e-9?inf:32.0/std::abs(d[2]);
        double tx=std::abs(d[0])<1e-9?inf:((x+(sx>0?1:0))*32.0-o[0])/d[0];
        double tz=std::abs(d[2])<1e-9?inf:((z+(sz>0?1:0))*32.0-o[2])/d[2];
        for(unsigned n=0;n<8192;++n) {
            for(int dx=-1;dx<=1;++dx)for(int dz=-1;dz<=1;++dz) {
                const auto found=cells_.find(selection_cell_key(x+dx,z+dz));if(found==cells_.end())continue;
                for(const auto slot:found->second) {
                    if(!visited.insert(slot).second)continue;
                    const auto& entry=entries_[slot];const auto& r=entry.visual;double enter=0.0,leave=limit;
                    for(unsigned axis=0;axis<3 && enter<=leave;++axis) {
                        const double lo=r.minimum[axis]-radius,hi=r.maximum[axis]+radius;
                        if(std::abs(d[axis])<1e-9) {if(o[axis]<lo || o[axis]>hi)leave=-1.0;}
                        else {double a=(lo-o[axis])/d[axis],b=(hi-o[axis])/d[axis];if(a>b)std::swap(a,b);
                            enter=std::max(enter,a);leave=std::min(leave,b);}
                    }
                    if(enter>leave)continue;
                    const auto part=individual_visual_mesh(*entry.mesh,r);
                    if(const auto hit=selection_mesh_near_ray(part,o,d,limit,result?result->separation:radius))
                        result=NearHit{{r,hit->distance},hit->separation};
                }
            }
            if(x==endx && z==endz)break;
            if(tx<tz){x+=sx;tx+=stepx;}else{z+=sz;tz+=stepz;}
        }
        return result;
    }
private:
    static int cell(double value) {return static_cast<int>(std::floor(value/32.0));}
    struct Entry { IndividualVisualRange visual; const RoadRenderMesh* mesh; };
    std::vector<Entry> entries_;
    std::unordered_map<std::uint64_t,std::vector<std::size_t>> cells_;
    std::unordered_multimap<std::uint64_t,std::size_t> by_id_;
};

// These indices refer only to the latest published render packets. Moving
// traffic is re-indexed when its worker publishes, never by walking city state
// on every cursor move. Foliage keeps the worker's spatially ordered chunks.
class EntityPickIndex {
public:
    struct ActorHit { const RoadActorInstanceGroup* group; const RoadActorInstance* actor; double distance; };
    struct ActorNearHit { ActorHit hit; double separation; };
    struct TreeHit { TerrainVegetationInstance tree; unsigned variant; unsigned lod; double distance; };
    void set_actor_bounds_cache(bool enabled) {
        if (actor_bounds_cache_enabled_ != enabled) {
            actor_bounds_cache_enabled_ = enabled;
            actor_bounds_.clear();
        }
    }
    void set_actor_index_reuse(bool enabled) { actor_index_reuse_enabled_ = enabled; }
    void set_lazy_actors(bool enabled) {
        if (lazy_actors_ == enabled) return;
        lazy_actors_ = enabled;
        if (!lazy_actors_) ensure_actors_indexed();
    }
    // Diagnostic: sum of retained ActorRef slots in the current cell index.
    [[nodiscard]] std::size_t actor_cell_retained_capacity() const noexcept {
        ensure_actors_indexed();
        std::size_t actor_retention_total=0U;
        for (const auto& actor_retention_cell : actor_cells_)
            actor_retention_total+=actor_retention_cell.second.refs.capacity();
        return actor_retention_total;
    }
    void actors(const RoadActorInstanceScene& scene) {
        deferred_actor_scene_ = &scene;
        if (lazy_actors_) {
            actors_dirty_ = true;
            return;
        }
        actors_dirty_ = false;
        rebuild_actors_index(scene);
    }
    void rebuild_actors_index(const RoadActorInstanceScene& scene) const {
        if (!actor_index_reuse_enabled_) { actor_cells_.clear(); actor_by_id_.clear(); }
        if (++actor_bounds_generation_ == 0U) {
            actor_bounds_.clear(); actor_cells_.clear(); actor_by_id_.clear();
            ++actor_bounds_generation_;
        }
        for (const auto& group : scene.groups) {
          if(!group.geometry) continue;
          SelectionLocalBounds bounds;
          double margin;
          if (actor_bounds_cache_enabled_) {
              auto& cached=actor_bounds_[group.geometry.get()];
              const auto owner=cached.owner.lock();
              if(!owner || owner.get()!=group.geometry.get() ||
                  owner.owner_before(group.geometry) || group.geometry.owner_before(owner)) {
                  cached.owner=group.geometry;
                  cached.bounds=selection_local_bounds(*group.geometry);
                  const auto& b=cached.bounds;
                  cached.margin=std::hypot(std::max(std::abs(b.minx),std::abs(b.maxx)),
                      std::max(std::abs(b.minz),std::abs(b.maxz)))+0.1;
              }
              cached.generation=actor_bounds_generation_;
              bounds=cached.bounds;
              margin=cached.margin;
          } else {
              bounds=selection_local_bounds(*group.geometry);
              margin=std::hypot(std::max(std::abs(bounds.minx),std::abs(bounds.maxx)),
                  std::max(std::abs(bounds.minz),std::abs(bounds.maxz)))+0.1;
          }
          for (const auto& actor : group.instances) {
            if (!actor.stable_id || !group.geometry) continue;
            const ActorRef ref{&group, &actor, bounds};
            actor_by_id_[actor.stable_id] = {ref,actor_bounds_generation_};
            // Include the entire interpolation path and a full vehicle margin.
            const double minx=std::min(actor.position[0],actor.previous_position[0])-margin;
            const double maxx=std::max(actor.position[0],actor.previous_position[0])+margin;
            const double minz=std::min(actor.position[2],actor.previous_position[2])-margin;
            const double maxz=std::max(actor.position[2],actor.previous_position[2])+margin;
            for (int x=cell(minx);x<=cell(maxx);++x) for (int z=cell(minz);z<=cell(maxz);++z) {
                auto& bucket=actor_cells_[selection_cell_key(x,z)];
                if(bucket.generation!=actor_bounds_generation_) {
                    bucket.refs.clear(); bucket.generation=actor_bounds_generation_;
                }
                bucket.refs.push_back(ref);
            }
          }
        }
        // Drop every inactive entry before exposing the new publication. Never
        // dereference refs from the previous scene while rebuilding or pruning.
        for(auto it=actor_cells_.begin();it!=actor_cells_.end();) {
            if(it->second.generation!=actor_bounds_generation_) it=actor_cells_.erase(it);
            else {
                auto& actor_retention_refs=it->second.refs;
                if (actor_retention_refs.capacity()>64U &&
                    actor_retention_refs.capacity()/4U>actor_retention_refs.size()) {
                    // Copy only current refs in order. The copy may briefly require
                    // memory for the live refs; a failed allocation leaves them intact.
                    try {
                        std::vector<ActorRef> actor_retention_compact(
                            actor_retention_refs.begin(),actor_retention_refs.end());
                        actor_retention_refs.swap(actor_retention_compact);
                    } catch (const std::bad_alloc&) {
                        // Keep the valid publication and retry on a later rebuild.
                    }
                }
                ++it;
            }
        }
        for(auto it=actor_by_id_.begin();it!=actor_by_id_.end();) {
            if(it->second.generation!=actor_bounds_generation_) it=actor_by_id_.erase(it);
            else ++it;
        }
        for(auto it=actor_bounds_.begin();it!=actor_bounds_.end();) {
            if(it->second.generation!=actor_bounds_generation_) it=actor_bounds_.erase(it);
            else ++it;
        }
    }
    void ensure_actors_indexed() const {
        if (!actors_dirty_) return;
        actors_dirty_ = false;
        if (deferred_actor_scene_) rebuild_actors_index(*deferred_actor_scene_);
    }
    mutable bool actors_dirty_ = false;
    bool lazy_actors_ = false;
    const RoadActorInstanceScene* deferred_actor_scene_ = nullptr;
    void vegetation(std::shared_ptr<const PreparedVegetationScene> scene) {
        vegetation_=std::move(scene); tree_tiles_.clear();
        if (vegetation_) for (const auto& tile : vegetation_->tiles)
            tree_tiles_[selection_cell_key(tile->id.x,tile->id.z)].push_back(tile.get());
    }
    [[nodiscard]] std::optional<ActorHit> actor(std::uint64_t id) const {
        if (actors_dirty_ && deferred_actor_scene_) {
            for (const auto& group : deferred_actor_scene_->groups) {
                if (!group.geometry) continue;
                for (const auto& instance : group.instances)
                    if (instance.stable_id == id) return ActorHit{&group, &instance, 0.0};
            }
            return {};
        }
        const auto found=actor_by_id_.find(id);
        if(found==actor_by_id_.end()) return {};
        return ActorHit{found->second.ref.group,found->second.ref.actor,0.0};
    }
    [[nodiscard]] std::optional<TreeHit> tree(std::uint64_t id, int tx, int tz) const {
        const auto found=tree_tiles_.find(selection_cell_key(tx,tz));
        if(found==tree_tiles_.end()) return {};
        for (const auto* tile:found->second) for (unsigned variant=0;variant<forest_species.size();++variant)
            for (const auto& tree:tile->instances[variant])
                if(tree.stable_id==id && !(tree.land_cover & vegetation_stand_proxy_bit))
                    return TreeHit{tree,variant,tile->lod,0.0};
        return {};
    }
    [[nodiscard]] std::optional<ActorHit> pick_actor(const double o[3],const double d[3],
        double limit, double interpolation) const {
        ensure_actors_indexed();
        std::optional<ActorHit> result;
        visit_cells(o,d,limit,32.0,[&](int x,int z) {
            const auto found=actor_cells_.find(selection_cell_key(x,z));
            if(found==actor_cells_.end()) return;
            for(const auto& ref:found->second.refs) {
                const auto& a=*ref.actor;
                const double t=std::clamp(interpolation,0.0,1.0);
                const double x0=std::lerp(double(a.previous_position[0]),double(a.position[0]),t);
                const double y0=std::lerp(double(a.previous_position[1]),double(a.position[1]),t);
                const double z0=std::lerp(double(a.previous_position[2]),double(a.position[2]),t);
                const double delta=std::remainder(double(a.yaw)-double(a.previous_yaw),2.0*3.141592653589793);
                const double yaw=double(a.previous_yaw)+delta*t,c=std::cos(yaw),s=std::sin(yaw);
                const auto& b=ref.bounds;
                const double cx=(b.minx+b.maxx)*.5,cz=(b.minz+b.maxz)*.5;
                const TrainCarBox box{x0+cx*c-cz*s,z0+cx*s+cz*c,y0+b.miny-.05,yaw,
                    b.maxx-b.minx+.1,b.maxz-b.minz+.1,b.maxy-b.miny+.1};
                if(intersect_train_box(box,o,d,limit)) {
                    const double dx=o[0]-x0,dz=o[2]-z0;
                    const double local_o[]{dx*c+dz*s,o[1]-y0,-dx*s+dz*c};
                    const double local_d[]{d[0]*c+d[2]*s,d[1],-d[0]*s+d[2]*c};
                    if(const auto hit=selection_mesh_ray(*ref.group->geometry,local_o,local_d,limit)) {
                        limit=*hit;result=ActorHit{ref.group,ref.actor,*hit};
                    }
                }
            }
        });
        return result;
    }
    [[nodiscard]] std::optional<ActorNearHit> pick_pedestrian_near(const double o[3],const double d[3],
        double limit,double interpolation,double radius) const {
        ensure_actors_indexed();
        std::optional<ActorNearHit> result;std::unordered_set<std::uint64_t> visited;
        visit_cells(o,d,limit,32.0,[&](int x,int z) {
            for(int dx=-1;dx<=1;++dx)for(int dz=-1;dz<=1;++dz) {
                const auto found=actor_cells_.find(selection_cell_key(x+dx,z+dz));
                if(found==actor_cells_.end())continue;
                for(const auto& ref:found->second.refs) {
                    const auto& a=*ref.actor;
                    if(road_actor_instance_template_is_vehicle(ref.group->template_key) || !visited.insert(a.stable_id).second)continue;
                    const double t=std::clamp(interpolation,0.0,1.0);
                    const double px=std::lerp(double(a.previous_position[0]),double(a.position[0]),t);
                    const double py=std::lerp(double(a.previous_position[1]),double(a.position[1]),t);
                    const double pz=std::lerp(double(a.previous_position[2]),double(a.position[2]),t);
                    const double yaw=double(a.previous_yaw)+std::remainder(double(a.yaw)-double(a.previous_yaw),
                        2.0*3.141592653589793)*t,c=std::cos(yaw),s=std::sin(yaw);
                    const auto& b=ref.bounds;const double cx=(b.minx+b.maxx)*.5,cz=(b.minz+b.maxz)*.5;
                    const TrainCarBox box{px+cx*c-cz*s,pz+cx*s+cz*c,py+b.miny-radius,yaw,
                        b.maxx-b.minx+2*radius,b.maxz-b.minz+2*radius,b.maxy-b.miny+2*radius};
                    if(!intersect_train_box(box,o,d,limit))continue;
                    const double ox=o[0]-px,oz=o[2]-pz;
                    const double local_o[]{ox*c+oz*s,o[1]-py,-ox*s+oz*c};
                    const double local_d[]{d[0]*c+d[2]*s,d[1],-d[0]*s+d[2]*c};
                    if(const auto hit=selection_mesh_near_ray(*ref.group->geometry,local_o,local_d,limit,
                            result?result->separation:radius))
                        result=ActorNearHit{{ref.group,ref.actor,hit->distance},hit->separation};
                }
            }
        });
        return result;
    }
    template<class IsReady> [[nodiscard]] std::optional<TreeHit> pick_tree(const double o[3],const double d[3],
        double limit, double camera_x,double camera_z,IsReady&& is_ready) const {
        std::optional<TreeHit> result;
        std::unordered_set<std::uint64_t> visited;
        visit_cells(o,d,limit,512.0,[&](int ray_x,int ray_z) {
          for(int neighbor_x=-1;neighbor_x<=1;++neighbor_x) for(int neighbor_z=-1;neighbor_z<=1;++neighbor_z) {
            const int x=ray_x+neighbor_x,z=ray_z+neighbor_z;
            if(!visited.insert(selection_cell_key(x,z)).second) continue;
            const auto found=tree_tiles_.find(selection_cell_key(x,z));
            if(found==tree_tiles_.end()) continue;
            for(const auto* tile:found->second) {
              if(!is_ready(tile))continue;
              for(unsigned variant=0;variant<forest_species.size();++variant) {
                const auto instances=tile->instances[variant];
                for(const auto& chunk:tile->chunks[variant]) {
                    const auto& chunk_bounds=chunk.bounds;
                    if(!ray_bounds(o,d,chunk_bounds.minimum.data(),chunk_bounds.maximum.data(),limit)) continue;
                    for(std::size_t i=chunk.first;i<chunk.first+chunk.count && i<instances.size();++i) {
                        const auto& tree=instances[i];
                        if(!tree.stable_id || (tree.land_cover & (vegetation_stand_proxy_bit|vegetation_stand_member_bit))) continue;
                        const double distance=std::hypot(tree.position[0]-camera_x,tree.position[2]-camera_z);
                        const auto mask=std::uint8_t((tree.land_cover>>terrain_vegetation_ready_mask_shift)&7U);
                        if(!(terrain_vegetation_ready_draw_mask(distance,mask)&(1U<<tile->lod))) continue;
                        const double scale=std::abs(double(tree.scale));
                        const auto tree_bounds=selection_tree_bounds(variant,tile->lod);
                        const double width_scale=scale*1.25,height_scale=scale*vegetation_height_scale(tree.land_cover);
                        const double cx=(tree_bounds.minx+tree_bounds.maxx)*.5*width_scale,cz=(tree_bounds.minz+tree_bounds.maxz)*.5*width_scale;
                        const double c=std::cos(tree.yaw),s=std::sin(tree.yaw);
                        const TrainCarBox box{tree.position[0]+cx*c-cz*s,tree.position[2]+cx*s+cz*c,
                            tree.position[1]+tree_bounds.miny*height_scale-.05,tree.yaw,
                            (tree_bounds.maxx-tree_bounds.minx)*width_scale+.1,(tree_bounds.maxz-tree_bounds.minz)*width_scale+.1,
                            (tree_bounds.maxy-tree_bounds.miny)*height_scale+.1};
                        if(scale>1e-6 && intersect_train_box(box,o,d,limit)) {
                            const double dx=o[0]-tree.position[0],dz=o[2]-tree.position[2];
                            const double local_o[]{(dx*c+dz*s)/scale,(o[1]-tree.position[1])/height_scale,(-dx*s+dz*c)/scale};
                            const double local_d[]{(d[0]*c+d[2]*s)/scale,d[1]/height_scale,(-d[0]*s+d[2]*c)/scale};
                            if(const auto hit=selection_mesh_ray(selection_tree_prototype(variant,tile->lod),
                                    local_o,local_d,limit,tree.land_cover)) {
                                limit=*hit;result=TreeHit{tree,variant,tile->lod,*hit};
                            }
                        }
                    }
                }
              }
            }
          }
        });
        return result;
    }
private:
    struct ActorRef { const RoadActorInstanceGroup* group=nullptr; const RoadActorInstance* actor=nullptr; SelectionLocalBounds bounds{}; };
    struct CellBucket { std::vector<ActorRef> refs; std::uint64_t generation=0U; };
    struct ActorIdEntry { ActorRef ref; std::uint64_t generation=0U; };
    struct ActorBounds {
        std::weak_ptr<const RoadRenderMesh> owner;
        SelectionLocalBounds bounds{};
        double margin=0.0;
        std::uint64_t generation=0U;
    };
    static int cell(double v) { return int(std::floor(v/32.0)); }
    static bool ray_bounds(const double o[3],const double d[3],const float lo[3],const float hi[3],double limit) {
        double enter=0.0,exit=limit;
        for(unsigned i=0;i<3;++i) {
            if(std::abs(d[i])<1e-9) { if(o[i]<lo[i] || o[i]>hi[i]) return false; }
            else { double a=(lo[i]-o[i])/d[i],b=(hi[i]-o[i])/d[i];if(a>b)std::swap(a,b);
                enter=std::max(enter,a);exit=std::min(exit,b);if(enter>exit)return false; }
        }
        return true;
    }
    template<class F> static void visit_cells(const double o[3],const double d[3],double limit,double size,F&& f) {
        if(!std::isfinite(limit) || limit<=0.0) return;
        int x=int(std::floor(o[0]/size)),z=int(std::floor(o[2]/size));
        const int endx=int(std::floor((o[0]+d[0]*limit)/size));
        const int endz=int(std::floor((o[2]+d[2]*limit)/size));
        const int sx=d[0]>0?1:-1,sz=d[2]>0?1:-1;
        const double infinity=std::numeric_limits<double>::infinity();
        const double dx=std::abs(d[0])<1e-9?infinity:size/std::abs(d[0]);
        const double dz=std::abs(d[2])<1e-9?infinity:size/std::abs(d[2]);
        double tx=std::abs(d[0])<1e-9?infinity:((x+(sx>0?1:0))*size-o[0])/d[0];
        double tz=std::abs(d[2])<1e-9?infinity:((z+(sz>0?1:0))*size-o[2])/d[2];
        for(unsigned n=0;n<8192;++n) { f(x,z);if(x==endx && z==endz)break;
            if(tx<tz){x+=sx;tx+=dx;}else{z+=sz;tz+=dz;} }
    }
    bool actor_bounds_cache_enabled_=true;
    bool actor_index_reuse_enabled_=true;
    mutable std::unordered_map<const RoadRenderMesh*,ActorBounds> actor_bounds_;
    mutable std::uint64_t actor_bounds_generation_=0U;
    mutable std::unordered_map<std::uint64_t,CellBucket> actor_cells_;
    mutable std::unordered_map<std::uint64_t,ActorIdEntry> actor_by_id_;
    std::shared_ptr<const PreparedVegetationScene> vegetation_;
    std::unordered_map<std::uint64_t,std::vector<const PreparedVegetationTile*>> tree_tiles_;
};

// Transform a single instanced prototype into the same world placement used
// for colour rendering. The overlay is built only for the target entity.
inline RoadRenderMesh selection_actor_mesh(const EntityPickIndex::ActorHit& hit,double interpolation) {
    RoadRenderMesh result=*hit.group->geometry;
    const auto& a=*hit.actor;const double t=std::clamp(interpolation,0.0,1.0);
    const double yaw=double(a.previous_yaw)+std::remainder(double(a.yaw)-double(a.previous_yaw),2.0*3.141592653589793)*t;
    const double c=std::cos(yaw),s=std::sin(yaw);
    for(auto& v:result.vertices) {const double x=v.position[0],z=v.position[2];
        v.position[0]=float(x*c-z*s+std::lerp(double(a.previous_position[0]),double(a.position[0]),t));
        v.position[1]+=float(std::lerp(double(a.previous_position[1]),double(a.position[1]),t));
        v.position[2]=float(x*s+z*c+std::lerp(double(a.previous_position[2]),double(a.position[2]),t)); }
    return result;
}
inline RoadRenderMesh selection_tree_mesh(const EntityPickIndex::TreeHit& hit) {
    auto result=selection_tree_prototype(hit.variant,hit.lod);
    const auto& t=hit.tree;const double c=std::cos(t.yaw),s=std::sin(t.yaw);
    for(auto& v:result.vertices) {
        const double width=vegetation_broaden_crown(t.land_cover,v.asset_material)?1.25:1.0;
        const double x=v.position[0]*t.scale*width,z=v.position[2]*t.scale*width;
        v.position[0]=float(x*c-z*s+t.position[0]);v.position[2]=float(x*s+z*c+t.position[2]);
        v.position[1]=float(v.position[1]*t.scale*vegetation_height_scale(t.land_cover)+t.position[1]);
    }
    return result;
}

} // namespace metroplex::graphics

namespace metroplex::graphics {
// Reuse the visible object's triangles for the translucent fill. Silhouette
// edges are shared edges whose adjacent triangles face opposite directions,
// plus open boundaries. Offset only toward the camera so depth still rejects
// foreground objects. This is not a footprint or bounding-box substitute.
inline RoadRenderMesh entity_hover_overlay(const RoadRenderMesh& source,
    const std::array<double,3>& eye, double stroke,
    const std::array<float,4>& fill,const std::array<float,4>& accent) {
    RoadRenderMesh out;
    if(source.vertices.empty() || source.indices.empty()) return out;
    struct Point { std::int64_t x,y,z; bool operator==(const Point&) const = default; };
    struct EdgeSample { Point a,b; std::uint32_t ia=0,ib=0; bool front=false; };
    const auto point=[&](std::uint32_t i) noexcept {const auto& p=source.vertices[i].position;
        return Point{std::llround(double(p[0])*1000.0),std::llround(double(p[1])*1000.0),std::llround(double(p[2])*1000.0)};};
    const auto less=[](const Point& a,const Point& b) noexcept {
        return a.x!=b.x ? a.x<b.x : (a.y!=b.y ? a.y<b.y : a.z<b.z);};
    std::vector<EdgeSample> edge_samples;
    edge_samples.reserve(source.indices.size());
    for(std::size_t i=0;i+2<source.indices.size();i+=3) {
        const auto ia=source.indices[i],ib=source.indices[i+1],ic=source.indices[i+2];
        if(ia>=source.vertices.size() || ib>=source.vertices.size() || ic>=source.vertices.size()) continue;
        // Leaf cards use a cutout mask, so their rectangular mesh edges are
        // not visible edges. Their masked accent is expanded separately below.
        if ((source.vertices[ia].asset_material & 0x0c000000U) == 0x0c000000U) continue;
        const auto* a=source.vertices[ia].position;const auto* b=source.vertices[ib].position;const auto* c=source.vertices[ic].position;
        const double ux=b[0]-a[0],uy=b[1]-a[1],uz=b[2]-a[2];
        const double vx=c[0]-a[0],vy=c[1]-a[1],vz=c[2]-a[2];
        const double nx=uy*vz-uz*vy,ny=uz*vx-ux*vz,nz=ux*vy-uy*vx;
        if(nx*nx+ny*ny+nz*nz<1e-16) continue;
        const bool front=nx*(eye[0]-a[0])+ny*(eye[1]-a[1])+nz*(eye[2]-a[2])>=0.0;
        for(auto pair:{std::array{ia,ib},std::array{ib,ic},std::array{ic,ia}}) {
            auto p=point(pair[0]),q=point(pair[1]); if(p==q)continue;
            if(less(q,p)){std::swap(p,q);std::swap(pair[0],pair[1]);}
            edge_samples.push_back(EdgeSample{p,q,pair[0],pair[1],front});
        }
    }
    std::sort(edge_samples.begin(), edge_samples.end(), [&](const EdgeSample& l, const EdgeSample& r) noexcept {
        if(!(l.a==r.a)) return less(l.a, r.a);
        return less(l.b, r.b);
    });
    const auto offset=[&](RoadRenderVertex& v,double amount) {
        const double dx=eye[0]-v.position[0],dy=eye[1]-v.position[1],dz=eye[2]-v.position[2];
        const double len=std::max(1e-9,std::sqrt(dx*dx+dy*dy+dz*dz));
        v.position[0]+=float(dx/len*amount);v.position[1]+=float(dy/len*amount);v.position[2]+=float(dz/len*amount);
    };
    out.vertices=source.vertices;out.indices=source.indices;
    out.structural_values.assign(out.vertices.size(),0U);
    for(std::size_t i=0;i<out.vertices.size();++i) {
        auto& v=out.vertices[i];offset(v,std::max(0.015,stroke*0.25));std::copy(fill.begin(),fill.end(),v.color);
        const bool leaf=(v.asset_material & 0x0c000000U)==0x0c000000U;
        v.asset_material=leaf ? (v.asset_material | data_overlay_material_marker) : data_overlay_material_marker;
        v.authored_texture_id=0U;v.road_profile=0U;v.road_flags=0U;
        out.structural_values[i]=leaf ? 254U : 0U;
    }
    // Each foliage spray is a four-vertex alpha-tested card. Expand its
    // geometry around the card centre while retaining the original mask UVs;
    // the depth-tested fill hides its interior, leaving the real leaf shape.
    std::vector<std::uint32_t> leaf_map(source.vertices.size(),~0U);
    for(std::size_t i=0;i+3<source.vertices.size();) {
        if ((source.vertices[i].asset_material & 0x0c000000U)!=0x0c000000U ||
            (source.vertices[i+1].asset_material & 0x0c000000U)!=0x0c000000U ||
            (source.vertices[i+2].asset_material & 0x0c000000U)!=0x0c000000U ||
            (source.vertices[i+3].asset_material & 0x0c000000U)!=0x0c000000U) { ++i;continue; }
        double centre[3]{};
        for(unsigned j=0;j<4;++j) for(unsigned k=0;k<3;++k) centre[k]+=source.vertices[i+j].position[k]*.25;
        double radius=0.0;
        for(unsigned j=0;j<4;++j) { const auto& v=source.vertices[i+j];
            radius=std::max(radius,std::sqrt(std::pow(v.position[0]-centre[0],2)+
                std::pow(v.position[1]-centre[1],2)+std::pow(v.position[2]-centre[2],2))); }
        const double factor=1.0+std::min(.35,stroke/std::max(radius,.01));
        for(unsigned j=0;j<4;++j) {
            auto v=source.vertices[i+j];
            for(unsigned k=0;k<3;++k)v.position[k]=float(centre[k]+(v.position[k]-centre[k])*factor);
            offset(v,std::max(.01,stroke*.12));std::copy(accent.begin(),accent.end(),v.color);
            v.asset_material|=data_overlay_material_marker;v.authored_texture_id=0U;v.road_profile=0U;v.road_flags=0U;
            leaf_map[i+j]=static_cast<std::uint32_t>(out.vertices.size());out.vertices.push_back(v);
            out.structural_values.push_back(254U);
        }
        i+=4U;
    }
    for(std::size_t i=0;i+2<source.indices.size();i+=3) {
        const auto a=source.indices[i],b=source.indices[i+1],c=source.indices[i+2];
        if(a<leaf_map.size() && b<leaf_map.size() && c<leaf_map.size() &&
            leaf_map[a]!=~0U && leaf_map[b]!=~0U && leaf_map[c]!=~0U)
            out.indices.insert(out.indices.end(),{leaf_map[a],leaf_map[b],leaf_map[c]});
    }
    for(std::size_t idx=0;idx<edge_samples.size();) {
        const auto& head=edge_samples[idx];
        bool front=head.front,back=!head.front;
        unsigned count=1U;
        std::uint32_t edge_a=head.ia,edge_b=head.ib;
        std::size_t next=idx+1U;
        for(;next<edge_samples.size() && edge_samples[next].a==head.a && edge_samples[next].b==head.b;++next) {
            edge_a=edge_samples[next].ia;edge_b=edge_samples[next].ib;
            front|=edge_samples[next].front;back|=!edge_samples[next].front;++count;
        }
        idx=next;
        if(!(count==1U || (front && back)))continue;
        auto a=source.vertices[edge_a],b=source.vertices[edge_b];
        const double ex=b.position[0]-a.position[0],ey=b.position[1]-a.position[1],ez=b.position[2]-a.position[2];
        const double vx=eye[0]-(a.position[0]+b.position[0])*.5,vy=eye[1]-(a.position[1]+b.position[1])*.5,vz=eye[2]-(a.position[2]+b.position[2])*.5;
        double nx=ey*vz-ez*vy,ny=ez*vx-ex*vz,nz=ex*vy-ey*vx;
        const double len=std::sqrt(nx*nx+ny*ny+nz*nz);if(len<1e-9)continue;
        nx*=stroke/len;ny*=stroke/len;nz*=stroke/len;
        offset(a,std::max(.025,stroke*.25));offset(b,std::max(.025,stroke*.25));
        for(auto* v:{&a,&b}) {std::copy(accent.begin(),accent.end(),v->color);v->asset_material=data_overlay_material_marker;
            v->authored_texture_id=0U;v->road_profile=0U;v->road_flags=0U;}
        auto a2=a,b2=b;a.position[0]+=float(nx);a.position[1]+=float(ny);a.position[2]+=float(nz);
        b.position[0]+=float(nx);b.position[1]+=float(ny);b.position[2]+=float(nz);
        a2.position[0]-=float(nx);a2.position[1]-=float(ny);a2.position[2]-=float(nz);
        b2.position[0]-=float(nx);b2.position[1]-=float(ny);b2.position[2]-=float(nz);
        const auto base=std::uint32_t(out.vertices.size());out.vertices.insert(out.vertices.end(),{a,a2,b,b2});
        out.indices.insert(out.indices.end(),{base,base+1,base+2,base+2,base+1,base+3});
        out.structural_values.insert(out.structural_values.end(),4U,0U);
    }
    return out;
}
} // namespace metroplex::graphics


namespace metroplex::graphics {
inline std::optional<std::array<float,4>> parse_theme_color(std::string_view text) noexcept {
    if(text.size()!=7U || text[0]!='#') return {};
    const auto digit=[](char c)->int {return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:-1;};
    std::array<float,4> result{0,0,0,1};
    for(unsigned i=0;i<3;++i) {const int hi=digit(text[1+i*2]),lo=digit(text[2+i*2]);
        if(hi<0 || lo<0)return {};result[i]=float(hi*16+lo)/255.0F;}
    return result;
}
}
