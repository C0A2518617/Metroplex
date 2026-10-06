#pragma once

#include "engine/graphics/rail_render.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace metroplex::station_geometry_test {
using Point=std::array<double,3>;
constexpr double epsilon=.002;
inline std::string context;
inline void require(bool condition,const std::string& message) {
    if(!condition) throw std::runtime_error(context+": "+message);
}
inline Point minus(const Point&a,const Point&b){return {a[0]-b[0],a[1]-b[1],a[2]-b[2]};}
inline Point cross(const Point&a,const Point&b){return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
inline double dot(const Point&a,const Point&b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
struct Box {
    Point low{1e9,1e9,1e9},high{-1e9,-1e9,-1e9};
    void add(const Point&p){for(unsigned a=0;a<3;++a){low[a]=std::min(low[a],p[a]);high[a]=std::max(high[a],p[a]);}}
    bool overlaps(const Box&b)const{for(unsigned a=0;a<3;++a)if(high[a]<b.low[a]+epsilon||low[a]>b.high[a]-epsilon)return false;return true;}
};
struct Triangle {
    std::array<Point,3> p;
    Box bounds;
    std::uint32_t markers=0;
    unsigned code=0;
    std::array<float,4> color{};
    // Separating-axis intersection on the actual triangle, not its enclosing
    // box. Sloping handrails and thin mesh wires must not become solid walls.
    bool intersects(const Box&box)const {
        if(!bounds.overlaps(box))return false;
        Point middle{},half{};for(unsigned a=0;a<3;++a){middle[a]=(box.high[a]+box.low[a])*.5;half[a]=(box.high[a]-box.low[a])*.5;}
        std::array<Point,3> v{minus(p[0],middle),minus(p[1],middle),minus(p[2],middle)};
        const auto separated=[&](const Point&axis){
            if(dot(axis,axis)<1e-16)return false;
            const double r=half[0]*std::abs(axis[0])+half[1]*std::abs(axis[1])+half[2]*std::abs(axis[2]);
            const double a=dot(axis,v[0]),b=dot(axis,v[1]),c=dot(axis,v[2]);
            return std::min({a,b,c})>r+epsilon||std::max({a,b,c})<-r-epsilon;
        };
        const std::array<Point,3> axes{{{1,0,0},{0,1,0},{0,0,1}}};
        const std::array<Point,3> edges{minus(v[1],v[0]),minus(v[2],v[1]),minus(v[0],v[2])};
        if(separated(cross(edges[0],edges[1])))return false;
        for(const auto&e:edges)for(const auto&a:axes)if(separated(cross(e,a)))return false;
        return true;
    }
    // Two-sided Moller-Trumbore segment test. The complete source triangle
    // is tested, so the empty part of a diagonal brace's AABB is not opaque.
    bool blocks_segment(const Point& from,const Point& to)const {
        const Point direction=minus(to,from);
        const Point edge_a=minus(p[1],p[0]),edge_b=minus(p[2],p[0]);
        const Point perpendicular=cross(direction,edge_b);
        const double determinant=dot(edge_a,perpendicular);
        if(std::abs(determinant)<1.e-10)return false;
        const double inverse=1./determinant;
        const Point origin=minus(from,p[0]);
        const double u=dot(origin,perpendicular)*inverse;
        if(u<-1.e-8||u>1.+1.e-8)return false;
        const Point q=cross(origin,edge_a);
        const double v=dot(direction,q)*inverse;
        if(v<-1.e-8||u+v>1.+1.e-8)return false;
        const double t=dot(edge_b,q)*inverse;
        return t>1.e-6&&t<1.-1.e-6;
    }
    double surface(double u,double v,double expected)const {
        const auto&a=p[0];const auto&b=p[1];const auto&c=p[2];
        const double denominator=(b[2]-c[2])*(a[0]-c[0])+(c[0]-b[0])*(a[2]-c[2]);
        if(std::abs(denominator)<1e-8)return -1e9;
        const double x=((b[2]-c[2])*(u-c[0])+(c[0]-b[0])*(v-c[2]))/denominator;
        const double y=((c[2]-a[2])*(u-c[0])+(a[0]-c[0])*(v-c[2]))/denominator;
        if(x<-.0001||y<-.0001||x+y>1.0001)return -1e9;
        const double height=x*a[1]+y*b[1]+(1-x-y)*c[1];
        return height<=expected+.025?height:-1e9;
    }
};
struct MeshProbe {
    std::vector<Triangle> triangles;
    std::map<std::pair<int,int>,std::vector<unsigned>> cells;
    explicit MeshProbe(const graphics::RoadRenderMesh&mesh,const rail::RailStation&station,double angle){
        require(mesh.structural_values.size()==mesh.vertices.size(),"semantic count mismatch");
        require(mesh.indices.size()%3==0,"incomplete triangle");
        std::vector<Point> points;points.reserve(mesh.vertices.size());
        for(const auto&vertex:mesh.vertices){
            for(float p:vertex.position)require(std::isfinite(p),"nonfinite vertex");
            const double x=vertex.position[0]-station.x,z=vertex.position[2]-station.z;
            points.push_back({x*std::cos(angle)+z*std::sin(angle),vertex.position[1]-station.elevation,-x*std::sin(angle)+z*std::cos(angle)});
        }
        for(std::size_t t=0;t<mesh.indices.size();t+=3){
            const auto first=mesh.indices[t];require(first<points.size(),"invalid triangle index");
            if(mesh.structural_values[first]!=graphics::rail_station_visual_code&&mesh.structural_values[first]!=graphics::rail_track_visual_code)continue;
            Triangle triangle{};triangle.markers=mesh.vertices[first].asset_material;triangle.code=mesh.structural_values[first];std::copy(std::begin(mesh.vertices[first].color),std::end(mesh.vertices[first].color),triangle.color.begin());
            for(unsigned c=0;c<3;++c){const auto index=mesh.indices[t+c];require(index<points.size(),"invalid triangle index");triangle.p[c]=points[index];triangle.bounds.add(points[index]);}
            const unsigned index=static_cast<unsigned>(triangles.size());triangles.push_back(triangle);
            for(int u=static_cast<int>(std::floor(triangle.bounds.low[0]));u<=static_cast<int>(std::floor(triangle.bounds.high[0]));++u)
                for(int v=static_cast<int>(std::floor(triangle.bounds.low[2]));v<=static_cast<int>(std::floor(triangle.bounds.high[2]));++v)
                    cells[{u,v}].push_back(index);
        }
    }
    std::vector<unsigned> candidates(const Box&box)const{
        std::vector<unsigned> result;
        for(int u=static_cast<int>(std::floor(box.low[0]));u<=static_cast<int>(std::floor(box.high[0]));++u)
            for(int v=static_cast<int>(std::floor(box.low[2]));v<=static_cast<int>(std::floor(box.high[2]));++v)
                if(auto cell=cells.find({u,v});cell!=cells.end())result.insert(result.end(),cell->second.begin(),cell->second.end());
        std::sort(result.begin(),result.end());result.erase(std::unique(result.begin(),result.end()),result.end());return result;
    }
    bool obstructed(const Box&box,std::uint32_t marker=0)const{
        for(auto id:candidates(box)) {
            if((!marker||(triangles[id].markers&marker))&&triangles[id].intersects(box))return true;
        }
        return false;
    }
    void clear(const Box&box,const std::string&label)const{
        for(auto id:candidates(box))if(triangles[id].intersects(box)){
            const auto&b=triangles[id].bounds;
            throw std::runtime_error(context+": "+label+" blocked by triangle="+std::to_string(id)+" marker="+std::to_string(triangles[id].markers)+
                " bounds="+std::to_string(b.low[0])+","+std::to_string(b.low[1])+","+std::to_string(b.low[2])+".."+
                std::to_string(b.high[0])+","+std::to_string(b.high[1])+","+std::to_string(b.high[2]));
        }
    }
    void clear_sightline(const Point& from,const Point& to,const std::string& label)const {
        Box segment;segment.add(from);segment.add(to);
        for(auto id:candidates(segment))if(triangles[id].blocks_segment(from,to)) {
            const auto& triangle=triangles[id];
            throw std::runtime_error(context+": "+label+" occluded by triangle="+std::to_string(id)+
                " marker="+std::to_string(triangle.markers)+
                " eye="+std::to_string(from[0])+","+std::to_string(from[1])+","+std::to_string(from[2])+
                " target="+std::to_string(to[0])+","+std::to_string(to[1])+","+std::to_string(to[2])+
                " bounds="+std::to_string(triangle.bounds.low[0])+","+std::to_string(triangle.bounds.low[1])+","+
                std::to_string(triangle.bounds.low[2])+".."+std::to_string(triangle.bounds.high[0])+","+
                std::to_string(triangle.bounds.high[1])+","+std::to_string(triangle.bounds.high[2]));
        }
    }
    double floor(double u,double v,double expected,std::uint32_t excluded_marker=0)const {
        const Box box{{u-.001,expected-.3,v-.001},{u+.001,expected+.03,v+.001}};
        double result=-1e9;for(auto id:candidates(box))if(triangles[id].code==graphics::rail_station_visual_code&&!(triangles[id].markers&excluded_marker))
            result=std::max(result,triangles[id].surface(u,v,expected));
        return result;
    }
    void walk(double u,double v,double y,const std::string&label,double half_u=.26,double half_v=.26)const {
        for(double du:{-half_u,0.,half_u})for(double dv:{-half_v,0.,half_v})
            require(std::abs(floor(u+du,v+dv,y)-y)<.026,label+" lacks continuous supporting surface at "+std::to_string(u+du)+","+std::to_string(v+dv)+", expected "+std::to_string(y));
        clear({{u-half_u,y+.045,v-half_v},{u+half_u,y+2.10,v+half_v}},label+" head/body clearance");
    }
    // Far retains closed flight proxies with the same endpoints and landings.
    // Its sloped support must remain continuous, but is not a set of physical
    // treads. Near/Medium below still require every individual tread.
    void incline_walk(double u,double v,double y,double dy_du,double lower,double upper,
        const std::string&label,double half_u=.115,double half_v=.60)const {
        double high=lower;
        for(double du:{-half_u,0.,half_u})for(double dv:{-half_v,0.,half_v}) {
            const double expected=std::clamp(y+du*dy_du,lower,upper);
            high=std::max(high,expected);
            require(std::abs(floor(u+du,v+dv,expected)-expected)<.026,
                label+" lacks continuous sloped support");
        }
        clear({{u-half_u,high+.045,v-half_v},{u+half_u,high+2.10,v+half_v}},
            label+" head/body clearance");
    }
    void path(Point a,Point b,const std::string&label,double half_u=.26,double half_v=.26)const {
        const unsigned count=std::max(1U,static_cast<unsigned>(std::ceil(std::hypot(b[0]-a[0],b[2]-a[2])/.12)));
        require(std::abs(b[1]-a[1])<.026,"path must be a flat surface; stairs need tread checks");
        for(unsigned i=0;i<=count;++i){double f=double(i)/count;walk(std::lerp(a[0],b[0],f),std::lerp(a[2],b[2],f),a[1],label,half_u,half_v);}
    }
};

} // namespace metroplex::station_geometry_test
