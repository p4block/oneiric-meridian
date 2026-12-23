#pragma once

#include "world.hpp"
#include <glm/gtc/packing.hpp>

namespace worlds {
struct Finish {
    Material kind;
    float shade=1.f;
    float patina=0.f;
    float wind=0.f;
};

// Shared metric primitives. UV units are metres, even on rotated faces.
class Geometry {
protected:
    static constexpr vec3 up{0,1,0};
    Geometry(World& w, uint32_t seed):world(w),mesh(w.mesh),rng{seed} {}

    World& world;
    Mesh& mesh;
    Random rng;

    uint32_t point(vec3 position,vec3 normal,vec2 uv, Finish f) {
        uint32_t i=uint32_t(mesh.vertices.size());
        mesh.vertices.push_back({position, glm::packSnorm4x8(vec4(normal,1)),uv,
                glm::packUnorm4x8(vec4(f.shade*.5f, f.patina, f.wind,1)), f.kind});
        return i;
    }
    void face(vec3 p, vec3 u, vec3 v, vec3 n, Finish f, vec2 offset={}) {
        vec2 st(glm::length(u),glm::length(v));
        auto i=point(p,n,offset,f);
        point(p+u,n,offset+vec2(st.x,0),f);
        point(p+u+v,n,offset+st,f);
        point(p+v,n,offset+vec2(0,st.y),f);
        mesh.indices.insert(mesh.indices.end(),{i,i+1,i+2,i,i+2,i+3});
    }
    void block(vec3 p,vec3 x,vec3 y,vec3 z,Finish f) {
        vec3 a=glm::normalize(x), b=glm::normalize(y), c=glm::normalize(z);
        vec2 off(f.patina*241.f,f.patina*57.f);
        vec3 q=p-(x+y+z)*.5f;
        face(q+x,-x,y,-c,f,off);
        face(q+z,x,y,c,f,off);
        face(q,z,y,-a,f,off);
        face(q+x+z,-z,y,a,f,off);
        auto bottom=f;
        if(f.kind==Metal) bottom.kind=Underside;
        face(q,x,z,-b,bottom,off);
        face(q+y+z,x,-z,b,f,off);
    }
    void box(const Box& b, Finish f, bool solid=false) {
        block(b.center,b.right()*b.dimensions.x,up*b.dimensions.y,b.forward()*b.dimensions.z,f);
        if(solid) world.collision.push_back(b);
    }
    void beam(vec3 a,vec3 b,float w,float h, Finish f) {
        vec3 d=b-a;
        vec3 v=glm::normalize(cross(d,std::abs(d.y)>.98f*glm::length(d) ? vec3(1,0,0) : up));
        block((a+b)*.5f,d,glm::normalize(cross(v,d))*h,v*w,f);
    }
};
} // namespace worlds
