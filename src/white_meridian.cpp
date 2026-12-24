#include "geometry.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>
#include <vector>

namespace worlds {
namespace {
constexpr vec3 east(1,0,0),north(0,0,1);
constexpr float deck=296.f,foothill=112.f,observatory=1470.f,crown=1796.f;
constexpr float avenue=-64.f;
constexpr Lift throat{{0,-264},foothill,deck,6.6f};
constexpr Lift express{{avenue,-61},deck,observatory,18.f,-1};
using Plan=std::vector<vec2>;
vec2 radial(float angle) { return {cosf(angle),sinf(angle)}; }
vec3 at(vec2 p,float y) { return {p.x,y,p.y}; }

// Counterclockwise footprints in the XZ plane. Verticals and horizontal
// setbacks use the very same plans for silhouettes and collision.
Plan cutStone(vec2 center,vec2 size,float cut,float angle=0.f) {
    vec2 h=size*.5f;
    float c=std::min(cut,.94f*std::min(h.x,h.y));
    Plan p{{-h.x+c,-h.y},{h.x-c,-h.y},{h.x,-h.y+c},{h.x,h.y-c},
           {h.x-c,h.y},{-h.x+c,h.y},{-h.x,h.y-c},{-h.x,-h.y+c}};
    vec2 u=radial(angle),v(-u.y,u.x);
    for(auto& q:p) q=center+q.x*u+q.y*v;
    return p;
}
Plan circle(vec2 center,float r,int segments,float turn=0.f) {
    Plan p;
    for(int i=0;i<segments;++i) p.push_back(center+r*radial((i+.5f)*tau/segments+turn));
    return p;
}
Plan clipped(const Plan& source,vec2 axis,float offset) {
    Plan p;
    vec2 a=source.back();
    float previous=dot(a,axis)-offset;
    for(vec2 b:source) {
        float side=dot(b,axis)-offset;
        if((previous<0 && side>0)||(previous>0 && side<0))
            p.push_back(glm::mix(a,b,previous/(previous-side)));
        if(side<=0) p.push_back(b);
        previous=side;
        a=b;
    }
    return p;
}

class Meridian : public Geometry {
    void collide(const Plan& plan,float bottom,float top) {
        vec2 lo=plan.front(),hi=lo;
        Prism shape{};
        shape.bottom=bottom;
        shape.top=top;
        vec2 a=plan.back();
        for(vec2 b:plan) {
            lo=glm::min(lo,b);
            hi=glm::max(hi,b);
            vec2 n=normalize(vec2(b.y-a.y,a.x-b.x));
            shape.planes.emplace_back(n,dot(n,a));
            a=b;
        }
        shape.center=(hi+lo)*.5f;
        shape.half=(hi-lo)*.5f;
        world.prisms.push_back(std::move(shape));
    }
    Finish paint(Material mat,float tint=1.f,float detail=0.f) {
        return {mat,tint,rng.next(),detail};
    }
    void cube(vec3 p,vec3 size,Finish f,bool hard=false,float angle=0) {
        box({p,size,angle},f,hard);
    }
    void polygon(const Plan& p,float height,vec3 n,Finish f) {
        uint32_t first=uint32_t(mesh.vertices.size());
        for(auto q:p) point(at(q,height),n,q,f);
        for(uint32_t i=2;i<p.size();++i)
            mesh.indices.insert(mesh.indices.end(),{first,first+i-1,first+i});
    }
    void quad(vec3 a,vec3 b,vec3 c,vec3 d,vec3 n,Finish f,vec2 offset={}) {
        float w=glm::length(a-b),h=glm::length(a-d);
        auto k=point(a,n,offset,f);
        point(b,n,offset+vec2(w,0),f);
        point(c,n,offset+vec2(w,h),f);
        point(d,n,offset+vec2(0,h),f);
        mesh.indices.insert(mesh.indices.end(),{k,k+1,k+2,k,k+2,k+3});
    }
    void prism(const Plan& p,float bottom,float top,Finish f,bool hard=true,
               Material roof=MaterialCount,float slope=0) {
        if(p.size()<3) return;
        if(hard) collide(p,bottom,top);
        auto cap=f;
        if(roof!=MaterialCount) cap.kind=roof;
        polygon(p,top,up,cap);
        polygon(p,bottom,-up,f);
        vec2 a=p.back();
        float s=0;
        for(auto b:p) {
            vec3 normal=normalize(vec3(b.y-a.y,0,a.x-b.x));
            face(at(a,bottom),horizontal(b-a),up*(top-bottom),normal,f,{s,bottom+slope});
            s+=glm::length(a-b);
            a=b;
        }
    }
    // A pitched transition between two bevelled footprints. Short stacked
    // sections let the walker land on either side of the slope.
    void taper(const Plan& a,float bottom,const Plan& b,float top,Finish f,int steps=0) {
        size_t j=a.size()-1;
        for(size_t i=0;i<a.size();j=i++) {
            vec3 s=at(a[j],bottom),t=at(a[i],bottom);
            vec3 u=at(b[i],top),v=at(b[j],top);
            vec3 n=normalize(cross(v-s,t-s));
            quad(s,t,u,v,n,f,{0,bottom});
        }
        if(steps>0) {
            Plan slice(a.size());
            for(int i=0;i<steps;++i) {
                for(size_t k=0;k<a.size();++k) slice[k]=glm::mix(a[k],b[k],(i+.5f)/steps);
                collide(slice,glm::mix(bottom,top,float(i)/steps),glm::mix(bottom,top,float(i+1)/steps));
            }
        }
        polygon(b,top,up,f);
    }
    void signal(vec3 p,float size,float intensity=.71f) {
        mesh.sparks.push_back({p,size,vec3(.64f,.944f,1.f)*intensity,rng.next()*tau});
    }
    // Paired luminous chevrons repeat on the lift towers and in the floor.
    void arrow(vec3 p,vec3 axis,vec3 direction,float w) {
        for(int i=0;i<2;++i){
            for(float side:{-1.f,1.f}){
                vec3 end=p-direction*(w*.72f)+axis*(side*w);
                beam(end,p,.083f*w,.19f*w,{GuideLight});
            }
            p-=direction*(.68f*w);
        }
    }
    void beacon(vec3 p,float h,bool lift) {
        vec2 q=xz(p);
        float w=lift?2.16f:.77f;
        auto body=cutStone(q,{w,w*.72f},w*.132f);
        prism(body,p.y,p.y+h,paint(Cobalt,.94f));
        auto cap=cutStone(q,{w*.85f,w*.61f},w*.13f);
        prism(cap,p.y+h,p.y+h+.29f,paint(GuideLight),false);
        taper(body,p.y+h+.29f,cutStone(q+vec2(-.21f*w,0),{.51f*w,.34f*w},w*.097f),
              p.y+h+w*.78f,paint(WhiteTrim));
        for(float side:{-1.f,1.f}){
            vec3 c=p+up*(h*.54f)+north*(side*w*.362f);
            if(lift) {
                cube(c,{w*.699f,h*.73f,.072f},paint(Reveal));
                arrow(c+north*(side*.059f)+up*1.24f,east,up,w*.261f);
                cube(c+north*(side*.05f)-up*.81f,{.127f,1.77f,.072f},paint(GuideLight));
            } else {
                cube(c,{w*.31f,h*.73f,.073f},paint(Inlay));
                cube(c+north*(side*.045f),{w*.124f,h*.67f,.017f},paint(GuideLight));
            }
        }
        signal(p+up*(h+.16f),w*1.38f);
    }

    // Subdivide the disc around the paired shaft. The car can be seen
    // travelling through every level from both above and below.
    void platter(float r,float y,float h,Finish f,Material cap) {
        auto disc=circle({0,0},r,160);
        const vec2 lo=throat.first-6.f,hi=throat.first+vec2(18,6);
        prism(clipped(disc,{1,0},lo.x),y,y+h,f,true,cap);
        prism(clipped(disc,{-1,0},-hi.x),y,y+h,f,true,cap);
        auto strip=clipped(clipped(disc,{1,0},hi.x),{-1,0},-lo.x);
        prism(clipped(strip,{0,1},lo.y),y,y+h,f,true,cap);
        prism(clipped(strip,{0,-1},-hi.y),y,y+h,f,true,cap);
    }
    void plate() {
        // The underside steps inwards like the back of a great timepiece.
        platter(766.f,285,11,paint(Cobalt,.96f),Concourse);
        platter(768.f,282,3,paint(Inlay),Cobalt);
        platter(764.f,274,8,paint(Cobalt,.89f),Cobalt);
        platter(739.f,268,6,paint(Cobalt,.83f),Cobalt);
        platter(694.f,263,5,paint(Reveal,1.3f),Cobalt);
        platter(603.f,257,6,paint(Cobalt,.84f),Cobalt);
        platter(447.f,246,11,paint(Cobalt,.72f),Cobalt);
        platter(357.f,232,14,paint(Cobalt,.71f),Cobalt);
        platter(314.f,210,22,paint(Cobalt,.73f),Cobalt);
        platter(286.f,191,19,paint(Glazing,.91f),Cobalt);
        mesh.finishBatch();
        for(int i=0;i<160;++i) {
            float a=i*tau/160;
            vec2 dir=radial(a);
            float w=2.f*766*tanf(tau/320);
            auto ring=[&](float r,float h,float y,float width,Finish f) {
                cube(at(dir*r,y),{width,h,2.1f},f,false,-a+tau*.25f);
            };
            ring(766.19f,9.1f,290.1f,w-.68f,paint(Cobalt,rng.range(.88f,1.07f)));
            ring(765.72f,6.9f,278.6f,w-1.11f,paint(Cobalt,rng.range(.76f,.93f)));
            if(i%4==0) {
                ring(766.89f,18.f,285.2f,2.93f,paint(Glazing));
                ring(766.39f,1.1f,291.7f,w*.69f,paint(Inlay));
                signal(at(dir*768.7f,291.81f),.73f);
            }
            if(i%8==7) mesh.finishBatch();
        }
        for(int i=0;i<72;++i) {
            float a=(i+.5f)*tau/72;
            vec2 n=radial(a);
            float size=rng.range(109,233);
            float y=rng.range(246.4f,256.f);
            if(std::abs(n.x)<.11f && n.y<0) continue;
            cube(at(n*(447.f+size*.5f),(y+268)*.5f),
                 {rng.range(8.f,29.f),268-y,size},paint(Cobalt,.78f),true,tau*.25f-a);
            cube(at(n*(490.f+size*.36f),y-.64f),{.97f,1.28f,size*.53f},
                 paint(i%4?Reveal:Inlay,.81f),false,tau*.25f-a);
            if(i%8==7) mesh.finishBatch();
        }
        mesh.finishBatch();
    }

    void pier() {
        prism(circle({0,0},151,28),-.7f,198,paint(Cobalt,.77f));
        prism(circle({0,0},196,24),0,29,paint(Cobalt,.84f));
        prism(circle({0,0},224,28),0,9,paint(Glazing,.9f));
        prism(circle({0,0},210,32),159,191,paint(Cobalt,.75f));
        for(int i=0;i<44;++i) {
            float a=(i+.5f)*tau/44;
            vec2 n=radial(a);
            float w=rng.range(17.68f,32.88f);
            float h=rng.range(94,149);
            auto base=cutStone(n*rng.range(151,168),{w,43},4,a+tau*.25f);
            prism(base,7,h,paint(Cobalt,rng.range(.69f,.89f)));
            auto upper=cutStone(n*rng.range(173,190),{w,49},4,a+tau*.25f);
            taper(base,h,upper,171,paint(Cobalt,.81f),5);
            if(i%3==0)
                prism(cutStone(n*207.f,{28,56},6,a+tau*.25f),rng.range(113,153),192,paint(Cobalt,.74f));
            cube(at(n*188.f,62),{1.4f,91,1.7f},paint(i%7?Glazing:GuideLight,.94f),false,tau*.25f-a);
            if(i%8==7) mesh.finishBatch();
        }
        for(float sign:{-1.f,1.f}) {
            for(int i=0;i<5;++i){
                float x=(38.f+31.f*i)*sign;
                prism(cutStone({x,-207.f+i*7.f},{27,58},3),18,rng.range(137,186),paint(Cobalt,.84f));
            }
        }
        world.resonators.push_back({0,117,-210});
        mesh.finishBatch();
    }


    void tower() {
        // Two porcelain blades with a deep central reveal. A long flat
        // face looks down the valley. Across the strait only the thin
        // section is visible. The final fifth recedes in angular shoulders.
        auto blade=[&](Plan trunk,Plan shoulder,Plan upper,Plan tip,float lastFloor,float summit) {
            prism(trunk,deck,1378,paint(Alabaster));
            taper(trunk,1378,shoulder,1469,paint(Alabaster),30);
            prism(shoulder,1469,lastFloor,paint(Alabaster));
            taper(shoulder,lastFloor,upper,lastFloor+38,paint(Alabaster),24);
            prism(upper,lastFloor+38,summit-40,paint(Alabaster));
            taper(upper,summit-40,tip,summit,paint(Alabaster),28);
        };
        blade({{-148,-44},{-78,-53},{-72,-47},{-72,39},{-96,45},{-163,35},{-178,19},{-178,-16}},
              {{-149,-28},{-78,-37},{-72,-34},{-72,31},{-96,34},{-163,31},{-178,17},{-178,-8}},
              {{-128,-18},{-78,-26},{-72,-26},{-72,31},{-96,34},{-128,33},{-135,27},{-135,-10}},
              {{-92,1},{-78,-6},{-72,-6},{-72,31},{-81,32},{-95,32},{-98,29},{-98,8}},
              1640,1734);
        blade({{-66,-51},{-44,-48},{28,-36},{46,-17},{46,22},{28,39},{-37,48},{-66,44}},
              {{-66,-36},{-44,-34},{28,-28},{46,-15},{46,23},{28,30},{-38,35},{-66,32}},
              {{-66,-36},{-44,-34},{2,-30},{7,-25},{7,12},{-1,18},{-43,23},{-66,19}},
              {{-66,-36},{-50,-34},{-38,-33},{-36,-31},{-36,-14},{-39,-11},{-58,-3},{-66,-3}},
              1689,crown);
        // A pair of dark, angled abutments visually anchor the porcelain
        // to the city when seen edge-on from either shore.
        for(float side:{-1.f,1.f}){
            float x=side<0?-174.f:42.f;
            for(float b:{-1.f,1.f}){
                auto base=cutStone({x,20*b},{22.7f,39.96f},1.6f);
                float high=b<0?643:685;
                prism(base,deck,high,paint(Cobalt));
                taper(base,high,cutStone({x,3*b},{22.7f,5.97f},1.11f),high+36,paint(Cobalt),19);
                cube({x+side*11.42f,476,10*b},{.38f,339,.71f},paint(Glazing));
            }
        }
        // Long, very thin buttresses in the central joint. Bridges cross
        // the slot at irregular levels, leaving bright slits of sky between.
        cube({-69,852,-45.1f},{2.1f,1112,2.5f},paint(Glazing),true);
        cube({-69.4f,849,-46.61f},{.79f,1106,.56f},paint(WhiteTrim));
        for(int i=0;i<17;++i) {
            float y=deck+33.f+i*76.5f;
            cube({-69,y,-2},{6.04f,19.f,49.f},paint(Inlay),true);
            cube({-69,y+11,-2},{6.09f,3.8f,52.f},paint(Alabaster),true);
        }
        // Each veil of mullions starts and ends at a different shoulder.
        for(int i=0;i<6;++i) {
            float h=rng.range(976,1114);
            cube({-78.4f-2.27f*i,deck+h*.5f,-53.2f+.294f*i},{.87f,h,.89f},
                 paint(i==3?WhiteTrim:Inlay,.9f));
        }
        for(float side:{-1.f,1.f}) {
            float x=side<0?-178.f:46.f;
            for(int j=0;j<3;++j) {
                float h=1047.f+66.f*sinf(j*3.71f);
                cube({x+.31f*side,deck+h*.5f,-2.f+j*3.4f},{1.15f,h,j==0?1.13f:.61f},paint(Inlay));
            }
        }
        for(float y:{432.f,819.f,1163.f}) {
            // Recessed galleries set into the spine on its seaward face.
            cube({-69,y,45.f},{22.8f,1.58f,5.7f},paint(WhiteTrim),true);
            cube({-69,y+5.7f,44.1f},{21.61f,10.1f,3.89f},paint(Glazing),true);
            cube({-69,y+10.98f,45.1f},{27.6f,.87f,5.84f},paint(Alabaster),true);
            for(int i=-4;i<=4;++i)
                cube({-69+i*2.47f,y+5.62f,46.19f},{.093f,10.77f,.18f},paint(WhiteTrim));
        }
        mesh.finishBatch();
        // Observation terrace at the first deep setback. The twin lift
        // tracks leave the long face clear of projecting balconies.
        auto terrace=[&](vec2 center,vec2 size) {
            cube(at(center,observatory-1.11f),{size.x,2.22f,size.y},paint(Alabaster),true);
        };
        terrace({-58,-41.41f},{63,27.18f});
        terrace({-79.75f,-64.f},{19.5f,18});
        terrace({-36.25f,-64.f},{19.5f,18});
        terrace({-58,-70.f},{24,6});
        for(float x:{-74.f,-42.f}){
            auto spine=cutStone({x,-38},{7,8},1.f);
            taper(spine,1364,cutStone({x,-52},{7,42},1.76f),observatory-2,paint(Alabaster),27);
        }
        for(int i=0;i<6;++i) {
            vec3 p(-89.f+12.4f*i,observatory,-72.6f);
            cube(p+up*.48f,{.16f,.96f,.16f},paint(Inlay));
            if(i<5) {
                cube(p+vec3(6.2f,1,0),{12.4f,.065f,.13f},paint(WhiteTrim));
                cube(p+vec3(6.2f,.36f,0),{12.4f,.036f,.039f},paint(Inlay));
            }
        }
        // A thin beacon is flush with the chamfered head of the tower.
        cube({-47,crown+.04f,-22},{.53f,.08f,23},paint(GuideLight));
        signal({-47,crown+.3f,-22},1.53f);
        for(float y:{deck+21.f,608.f,949.f,1242.f,observatory,crown})
            world.resonators.push_back({avenue,y,-42});
        mesh.finishBatch();
    }

    void elevators() {
        for(auto lift : {throat,express}) {
            int index=int(world.lifts.size());
            world.lifts.push_back(lift);
            float run=lift.high-lift.low;
            // The open side faces the gatehouse. The parapet on the
            // boulevard forks so that a straight run slides past the shaft.
            if(index==0){
                Plan nose{{-6.2f,-272.3f},{4.35f,-282.7f},{18.23f,-272.3f},
                          {18.23f,-270.12f},{-6.2f,-270.12f}};
                prism(nose,deck,deck+1.12f,paint(Cobalt),true,Inlay);
                prism(nose,deck+1.12f,deck+1.19f,paint(GuideLight),false);
                prism(nose,deck+1.19f,deck+1.28f,paint(Cobalt),false,Garden);
            }
            for(float side:{-1.f,1.f}){
                vec2 p=lift.first+vec2(6+side*15.3f,-8.7f);
                beacon(at(p,lift.low),7.1f,true);
                if(index==0) beacon(at(p+vec2(0,17.4f),lift.high),7.1f,true);
            }
            for(int i=0;i<3;++i) {
                vec2 rail=lift.first+vec2(-6.f+i*12.f,6.37f);
                vec3 ledge=at(rail,lift.high+.59f)-north*6.37f;
                cube(ledge,{.27f,1.18f,12.49f},paint(Cobalt),true);
                cube(ledge+up*.58f,{.31f,.096f,12.61f},paint(Inlay));
                cube(at(rail,lift.low+run*.5f),{.66f,run+1.6f,.67f},paint(Inlay),true);
                cube(at(rail-vec2(0,.35f),lift.low+run*.5f),{.105f,run,.073f},paint(GuideLight));
                for(float h=11.8f;h<run;h+=12.f) {
                    cube(at(rail,lift.low+h),{.81f,.23f,.84f},paint(Glazing));
                    if(i<2)
                        cube(at(rail+vec2(6,.78f),lift.low+h),{12,.18f,.24f},paint(Inlay));
                }
            }
            for(float floor:{lift.low,lift.high}) {
                for(int lane=0;lane<2;++lane) {
                    vec3 p=at(lift.center(lane),floor);
                    for(float side:{-1.f,1.f}) {
                        vec3 end=p+east*(side*5.61f)-north*6.37f;
                        cube(end+up*.69f,{.29f,1.38f,.34f},paint(Cobalt),true);
                        cube(end+up*1.22f,{.302f,.071f,.35f},paint(GuideLight));
                        signal(end+up*1.47f,.33f);
                    }
                    cube(p-up*.01f-north*6.4f,{11.96f,.056f,.54f},paint(WhiteTrim));
                }
            }
            mesh.finishBatch();
            for(int lane=0;lane<2;++lane) {
                float id=(2*index+lane)/3.f;
                Box barrier=lift.gate(lane);
                box(barrier,{LiftGate,1,0,id});
                cube(barrier.center+up*.49f,{11.83f,.096f,.28f},{LiftGate,1,1,id});
                mesh.finishBatch();
                mesh.batches.back().radius+=1.24f;
                vec3 p=horizontal(lift.center(lane));
                cube(p-up*.41f,{11.82f,.82f,11.82f},{Carriage,.96f,0,id});
                for(float side:{-1.f,1.f}) {
                    cube(p+east*side*5.8f+up*.36f,{.127f,.72f,11.65f},{Carriage,1.f,.8f,id});
                    cube(p+east*side*5.8f+up*.797f,{.13f,.154f,11.71f},{Carriage,1.f,.53f,id});
                }
                mesh.finishBatch();
                auto& b=mesh.batches.back();
                b.center.y+=lift.low+run*.5f;
                b.radius+=run*.5f;
            }
        }
    }

    // Big calligraphic shapes lead the skyline. The dark tower directly
    // in front of the white blades straddles the avenue on two piers.
    void gatehouse() {
        prism(cutStone({-41,-162},{59,66},5),deck,369,paint(Cobalt,.97f));
        prism(cutStone({19,-162},{17,62},3),deck,369,paint(Cobalt,.91f));
        prism(cutStone({-23,-162},{103,69},7),351,614,paint(Cobalt,.99f));
        prism(cutStone({-26,-161},{96,67},6),614,814,paint(Cobalt,.98f));
        auto lower=cutStone({-32,-161},{83,64},5.71f);
        prism(lower,814,872,paint(Cobalt,1.013f));
        taper(lower,872,cutStone({-34,-162},{77,61},5),883,paint(Cobalt),6);
        for(float sign:{-1.f,1.f}) {
            float x=sign<0?-68.f:15.5f;
            cube({x,492,-197},{1.46f,282,3.2f},paint(Glazing));
            cube({x,492,-198.77f},{.161f,282,.43f},paint(Inlay));
        }
        for(int i=0;i<9;++i) {
            float z=-190.f+i*7.f;
            cube({0,350,z},{26.f,1.8f,.44f},paint(Inlay));
            cube({0,349,z},{16.49f,.31f,.29f},paint(GuideLight));
            for(float sign:{-1.f,1.f}){
                cube({sign*10.08f,322,z},{.78f,52.f,.72f},paint(Glazing),true);
                cube({sign*9.67f,310,z},{.083f,25.9f,.19f},paint(GuideLight));
                beam({sign*10.f,333.f,z},{sign*3.71f,349.f,z},1.23f,1.06f,paint(Cobalt));
            }
        }
        mesh.finishBatch();
    }


    void districtTower(vec2 p,float w,float d,float h,bool landmark=false,bool white=false) {
        float a=rng.chance(.69f)?0.f:rng.range(-.133f,.133f);
        float cut=rng.range(.069f,.221f)*std::min(w,d);
        vec2 size(w,d);
        Material stone=white?Alabaster:Cobalt;
        float value=rng.range(.91f,1.08f);
        auto mass=paint(stone,value);
        float base=deck;
        if(h>26) {
            // A shadow-line at the base, behind projecting chamfered eaves.
            prism(cutStone(p,size*.88f,cut,a),base,base+6.03f,paint(Glazing,.81f));
            prism(cutStone(p,size+1.49f,cut,a),base+6,base+7.13f,paint(Cobalt,.96f));
            base+=7.12f;
        }
        int levels=landmark?3:h>94?2:1;
        float y=base;
        for(int j=0;j<levels;++j) {
            float end=j+1==levels?deck+h:deck+h*rng.range(.29f,.51f)+(j==1?.32f*h:0);
            end=std::max(y+.5f,end);
            auto plan=cutStone(p,size,cut,a);
            float slope=std::min(h*.132f,std::min(w,d)*rng.range(.084f,.29f));
            bool bevel=(j+1==levels) && rng.chance(.56f) && end-y>slope*2.f;
            prism(plan,y,end-(bevel?slope:0),mass);
            if(bevel) {
                vec2 scale(rng.range(.68f,.89f),rng.range(.71f,.91f));
                Plan summit=cutStone(p,size*scale,cut*.72f,a);
                taper(plan,end-slope,summit,end,mass,3);
            }
            if(landmark || (j+1==levels && h>48 && rng.chance(.61f))) {
                vec2 u=radial(a),v(-u.y,u.x);
                float side=rng.chance(.5f)?-1.f:1.f;
                float high=(end-y)*rng.range(.56f,.92f);
                vec2 q=p+u*side*(size.x*.5f-cut-1.6f)-v*size.y*.5f;
                cube(at(q,y+high*.5f),{.82f,high,1.08f},paint(Glazing,.87f),false,-a);
                cube(at(q-v*.613f,y+high*.41f),{.15f,high*.82f,.187f},paint(Inlay),false,-a);
            }
            if(j==0 && h>32) {
                // Distinct ribs in unequal lengths, carried down to the
                // arcade. Keep them within the street setback.
                vec2 u=radial(a),v(-u.y,u.x);
                for(int k=0;k<(landmark?5:2);++k) {
                    float side=k%2?-1.f:1.f;
                    vec2 q=p+u*side*(size.x*.5f+.45f)+v*rng.range(-.29f,.29f)*size.y;
                    float high=rng.range(.32f,.91f)*h;
                    float w=rng.range(1.63f,4.7f);
                    prism(cutStone(q,{w,w*1.41f},.41f*w,a),deck,deck+high,
                          paint(k%3==1?Glazing:Cobalt,value),true,k==0?Inlay:Cobalt);
                    cube(at(q+u*(side*w*.5f),deck+.42f*high),{.22f,high*.83f,.47f},paint(Inlay),false,-a);
                }
            }
            if(!white && j==levels-1 && h>43 && rng.chance(.81f)){
                vec2 q=p+size*vec2(rng.range(-.15f,.15f),rng.range(-.19f,.19f));
                vec2 roof=size*vec2(rng.range(.26f,.56f),rng.range(.17f,.49f));
                float high=rng.range(1.37f,landmark?12.4f:7.8f);
                prism(cutStone(q,roof,cut*.29f,a),end-.13f,end+high,paint(Cobalt,value*.93f));
                cube(at(q,end+high+.18f),{roof.x*.89f,.41f,roof.y*.74f},paint(Glazing),false,-a);
                if(rng.chance(.241f)) {
                    cube(at(q,end+high+3),{.28f,5.98f,.3f},paint(Inlay),false);
                    signal(at(q,end+high+6.03f),.31f);
                }
            }
            vec2 shrink(size.x*rng.range(.025f,.167f),size.y*rng.range(.021f,.177f));
            p+=shrink*vec2(rng.range(-.39f,.39f),rng.range(-.39f,.39f));
            size-=shrink;
            cut*=.79f;
            y=end;
        }
        if(!white && h>24 && (landmark || rng.chance(.61f))) {
            float lean=rng.chance(.5f)?1.f:-1.f;
            vec2 q=p+vec2(lean*size.x*.46f,size.y*.36f);
            prism(cutStone(q,size*.47f,cut*.66f,a),deck,deck+h*rng.range(.23f,.69f),paint(Cobalt,value*.93f));
        }
    }

    void city() {
        rng=Random{world.seed+849};
        // Positions of major skyline landmarks. Offsets in depth matter
        // just as much as height when the player crosses the platform.
        struct Site {float x,z,w,d,h; bool white=false;};
        constexpr Site sites[]={
            {-431,-82,35,41,194},{-285,-96,62,54,324},{-208,4,43,49,286},
            {-176,-161,58,50,279},{-329,-219,32,31,97},{-118,-165,37,44,85},
            {65,-114,43,57,195},{119,-42,39,41,158},{155,-178,54,50,172},
            {205,-129,57,61,392},{267,-69,47,45,272},{352,-183,39,43,209},
            {306,-34,53,51,258},{497,-97,75,56,289},
            {-278,191,41,44,241},{-255,249,57,61,127},{83,147,35,32,228},
            {-141,303,33,49,158},{36,277,49,51,153},{215,172,46,54,184},
            {117,252,31,31,131},{-81,172,19,23,263,true},{-51,155,11,14,219,true},
            {-240,-277,24,16,203},{-253,-287,13,17,116},
            {-136,229,29,39,281},{-194,242,24,34,214},{19,173,29,39,195},
            {99,-211,32,28,183},{153,118,22,32,268},{225,-233,21,24,157},
            {-147,-241,36,31,158},{-98,-278,31,22,124},{-336,-144,31,28,172},
            {-31,134,19,21,159},{242,208,27,43,243},{89,232,31,37,206},
            {36,348,34,23,186},{-188,356,23,23,166},{-98,325,21,11,232},
            {-418,161,22,30,162},{390,-77,59,39,146},{446,-133,41,33,138},
            {206,124,17,14,353,true},{196,139,14,11,312,true},
            {-300,117,16,12,298,true},{-296,102,19,10,224,true},
            {222,49,32,32,237},{280,116,43,35,196},{-340,75,31,44,145}
        };
        gatehouse();
        for(auto site:sites) {
            districtTower({site.x,site.z},site.w,site.d,site.h,true,site.white);
            mesh.finishBatch();
        }
        // Keep generous promenades through the dense inner city. Lower
        // wards become broken terraces with increasingly large gardens.
        for(int j=-12;j<=12;++j) {
            for(int i=-12;i<=12;++i) {
                vec2 p(52.f*i+rng.range(-4.f,4.f),52.f*j+rng.range(-4,4));
                float r=glm::length(p);
                if(r>625 || std::abs(p.y)<34.f) continue;
                if(p.y<0 && std::abs(p.x)<43) continue;
                if(p.y>0 && std::abs(p.x+57)<46) continue;
                if(p.x>-237 && p.x<94 && p.y>-130 && p.y<133) continue;
                if(p.x>-104 && p.x<53 && p.y>-235 && p.y<-115) continue;
                if(r>423&&rng.chance(.26f)) continue;
                bool free=true;
                for(auto& site:sites) {
                    if(std::abs(p.x-site.x)<site.w*.5f+21 && std::abs(p.y-site.z)<site.d*.5f+21)
                        free=false;
                }
                if(!free) continue;
                float density=1.f-glm::smoothstep(102.f,653.f,r);
                float height=9+rng.range(5,41)+density*rng.range(91,233);
                if(p.y < -150) height*=.83f;
                if(r>492 && std::abs(p.x)<333) height*=.72f;
                float w=rng.range(22.7f,38),d=rng.range(23,39);
                districtTower(p,w,d,height);
                if(rng.chance(.46f) && height>26) {
                    vec2 wing=p+vec2(-.46f*w,.44f*d);
                    prism(cutStone(wing,{12.43f,13.21f},2.1f),deck,deck+height*.397f,paint(Glazing,1.34f));
                }
                if(i%4==0) mesh.finishBatch();
            }
            mesh.finishBatch();
        }
        // Raised footbridges between the outer districts.
        for(float side:{-1.f,1.f}) for(int i=0;i<5;++i) {
            float x=side*(166.f+i*96.4f);
            float y=deck+14.2f+(i%3)*7.3f;
            cube({x,y,0},{9,.98f,91},paint(Cobalt),true);
            for(float q:{-1.f,1.f}) {
                cube({x+q*4.4f,y+.94f,0},{.21f,.971f,91},paint(Inlay));
                cube({x,y*.5f+deck*.5f,q*29.f},{4,y-deck,2.1f},paint(Glazing),true);
            }
        }
        mesh.finishBatch();
    }

    // Small-scale colonnades, kiosks and bands of glass occupy the two
    // main routes through the city. Facade markings recede into flat ink.
    void streets() {
        rng=Random{world.seed+572};
        for(float side:{-1.f,1.f}) {
            for(int j=0;j<11;++j) {
                float z=-690.f+39.f*j;
                float x=side*(21.6f+std::abs(z+311.f)*.043f)+5;
                vec2 center(x,z);
                float h=deck+7.73f;
                if(j%4!=3){
                    prism(cutStone(center,{9.3f,36.7f},1.47f),h-.91f,h,paint(Cobalt),true,Garden);
                    for(float end:{-1.f,1.f}) {
                        vec2 foot=center+vec2(0,end*13.9f);
                        prism(cutStone(foot,{4.38f,2.25f},.41f),deck,h-.84f,paint(Glazing));
                        cube(at(foot-vec2(side*2.23f,0),deck+3.9f),{.17f,5.66f,.44f},paint(Inlay));
                    }
                }
                if(j%3==0) {
                    vec2 c(x-side*9.38f,z-4.1f);
                    prism(cutStone(c,{1.9f,2.1f},.38f),deck,deck+9.9f,paint(Cobalt));
                    cube(at(c,deck+9.42f),{2.07f,.31f,2.2f},paint(GuideLight));
                    signal(at(c,deck+9.52f),.46f);
                }
            }
            for(int i=0;i<10;++i) {
                float x=side*(245.f+36.2f*i);
                for(float s:{-1.f,1.f}) {
                    vec2 p(x,20.86f*s);
                    prism(cutStone(p,{28.1f,6.53f},1.12f),deck,deck+.71f,paint(Cobalt),true,Garden);
                    for(float end:{-1.f,1.f}) {
                        vec2 pillar=p+vec2(end*10.8f,0);
                        prism(cutStone(pillar,{1.17f,1.47f},.15f),deck+.62f,deck+6.24f,paint(Inlay));
                    }
                    prism(cutStone(p,{29.6f,7.53f},1.63f),deck+5.73f,deck+6.39f,paint(Cobalt));
                }
            }
            mesh.finishBatch();
        }
        // Long, shallow reflecting pools below the white faces.
        for(float x:{-145.f,61.f}) {
            vec2 p(x,-71);
            prism(cutStone(p,{57.4f,29.3f},6),deck,deck+.13f,paint(WhiteTrim),true,Tidepool);
        }
        mesh.finishBatch();
    }

    // Habitable scale at the feet of the towers. The cross-street and
    // ceremonial avenue are kept clear to their full walking width.
    void galleries() {
        rng=Random{world.seed+5231};
        for(float side:{-1.f,1.f}){
            for(int j=0;j<16;++j){
                float z=-665.f+j*24.f;
                float x=2.f+side*10.64f;
                vec2 p(x,z);
                beacon(at(p,deck),3.12f,false);
                vec2 planter=p+vec2(side*2.9f,2.4f);
                prism(cutStone(planter,{4.48f,11.01f},1.21f),deck,deck+.48f,paint(Cobalt),true,Garden);
                // White stone seats with a thin strip of light below.
                for(float s:{-1.f,1.f}){
                    vec2 seat=p+vec2(side*.54f,5.3f*s);
                    cube(at(seat,deck+.21f),{.52f,.42f,3.54f},paint(Glazing),true);
                    cube(at(seat,deck+.38f),{.537f,.072f,3.56f},paint(GuideLight));
                    cube(at(seat,deck+.489f),{.74f,.143f,3.71f},paint(WhiteTrim),true);
                }
            }
            // Slender canopies frame the great blue gate and shelter the
            // walk to the pools. The two sides open onto different courts.
            for(int k=0;k<8;++k){
                vec2 p(side*16.f,-115.f+14.f*k);
                if(k<2) p=vec2(side*18.f,-236.f+21.f*k);
                else p=vec2(-22.f-(k-2)*18.5f,-109.f);
                if(k>1 && side<0) p=vec2(18.f+(k-2)*14.4f,-112.f);
                float h=deck+7.61f;
                float width=k<2?6.28f:12.81f;
                auto roof=cutStone(p,{width,6.21f},1.6f);
                prism(roof,h-.54f,h,paint(Cobalt),true,Garden);
                for(float edge:{-1.f,1.f}){
                    vec2 leg=p+vec2(edge*(width*.5f-1.6f),0);
                    prism(cutStone(leg,{.91f,1.31f},.33f),deck,h,paint(Glazing));
                    cube(at(leg+vec2(0,.66f),deck+3.45f),{.098f,6.31f,.066f},paint(GuideLight));
                    beam(at(leg,h-2.37f),at(leg+vec2(-edge*1.43f,2.33f),h-.51f),
                         .27f,.47f,paint(WhiteTrim));
                }
                for(int i=-2;i<=2;++i)
                    cube(at(p+vec2(i*width*.151f,0),h-.59f),{.137f,.15f,5.95f},paint(Inlay));
                cube(at(p+vec2(0,3.1f),h-.35f),{width-3.1f,.12f,.081f},paint(GuideLight));
            }
            mesh.finishBatch();
        }
        for(auto p:{vec2(-9,-98),vec2(-32,-98),vec2(-70,-97),vec2(-47,-81),vec2(-69,-81)})
            beacon(at(p,deck),4.f,false);
        // A tracery of illuminated silver leads out of the colonnade.
        auto path=[&](vec2 a,vec2 b){
            vec2 dir=normalize(b-a);
            for(float side:{-1.f,1.f}){
                vec2 q=vec2(-dir.y,dir.x)*(.31f*side);
                beam(at(a+q,deck+.018f),at(b+q,deck+.018f),.034f,.101f,paint(GuideLight));
            }
        };
        path({0,-255},{0,-97});
        path({0,-97},{-5,-92});
        path({-5,-92},{-59,-92});
        path({-59,-92},{-64,-87});
        path({-64,-87},{-64,-68});
        for(float z:{-239.f,-208.f,-172.f,-131.f,-110.f})
            arrow({0,deck+.06f,z},east,north,1.01f);
        for(float x:{-9.f,-27.f,-49.f}) arrow({x,deck+.06f,-92},north,-east,1.01f);
        arrow({-64,deck+.06f,-78},east,north,1.01f);
        // Only a handrail and a pair of white markers punctuate the view
        // across the ocean from the outer promenade.
        for(int i=0;i<160;++i){
            float a=tau*i/160;
            vec2 p=radial(a-.5f*tau/160)*764.7f;
            vec2 q=radial(a+.5f*tau/160)*764.7f;
            for(int j=0;j<4;++j){
                vec2 r=glm::mix(p,q,j*.25f);
                cube(at(r,deck+.5f),{.126f,1,.126f},paint(Inlay));
            }
            beam(at(p,deck+.975f),at(q,deck+.975f),.09f,.114f,paint(WhiteTrim));
            beam(at(p,deck+.49f),at(q,deck+.49f),.057f,.044f,paint(Glazing));
            if(i%8==0) beacon(at(radial(a)*761.f,deck),3.16f,false);
            if(i%16==15) mesh.finishBatch();
        }
    }

    static float noise(vec2 p,uint32_t seed) {
        glm::ivec2 cell=glm::ivec2(glm::floor(p));
        vec2 t=glm::smoothstep(vec2(0),vec2(1),glm::fract(p));
        auto n=[&](int i,int j){
            return random01(seed^uint32_t(cell.x+i)*0x4f12232bu^uint32_t(cell.y+j)*0x8c1f3a5du);
        };
        return glm::mix(glm::mix(n(0,0),n(1,0),t.x),glm::mix(n(0,1),n(1,1),t.x),t.y)*2-1;
    }
    static float outcrop(vec2 p) {
        return noise(p*.0049f,711)+.5f*noise(p*.0133f,98)+.27f*noise(p*.0399f,34)
               +.14f*noise(p*.084f,160)+.069f*noise(p*.156f,76);
    }
    template<class Height> void island(vec2 origin,int columns,int rows,float pitch,Height sample,float region) {
        // Coarsen the same grid used by walking and rendering. Leave the
        // footprint and its lift landings at their original coordinates.
        if(mobileGraphics && columns%2==0 && rows%2==0) {
            columns/=2;
            rows/=2;
            pitch*=2;
        }
        Terrain::Island island{origin,columns+1,rows+1,pitch,{}};
        auto& grid=island.heights;
        grid.resize(size_t(columns+1)*(rows+1));
        auto index=[&](int x,int z) { return z*(columns+1)+x; };
        for(int z=0;z<=rows;++z) for(int x=0;x<=columns;++x) {
            vec2 p=origin+vec2(x,z)*pitch;
            grid[index(x,z)]=std::max(0.f,sample(p));
        }
        auto h=[&](int x,int z) {return grid[index(std::clamp(x,0,columns),std::clamp(z,0,rows))];};
        int tile=32;
        for(int j=0;j<rows;j+=tile) for(int i=0;i<columns;i+=tile) {
            int w=std::min(tile,columns-i),d=std::min(tile,rows-j);
            std::array<uint32_t,33*33> vertices{};
            auto vertex=[&](int a,int b) {
                uint32_t& k=vertices[a+b*33];
                if(k) return k-1;
                int x=i+a,z=j+b;
                vec2 p=origin+vec2(x,z)*pitch;
                vec3 n=normalize(vec3(h(x-1,z)-h(x+1,z),2*pitch,h(x,z-1)-h(x,z+1)));
                k=1+point(at(p,h(x,z)),n,p,{Grassland,1.f,region});
                return k-1;
            };
            for(int z=0;z<d;++z) for(int x=0;x<w;++x) {
                int k=index(x+i,z+j);
                if(grid[k]+grid[k+1]+grid[k+columns+1]+grid[k+columns+2]<=0) continue;
                auto a=vertex(x,z),b=vertex(x+1,z),c=vertex(x,z+1),e=vertex(x+1,z+1);
                mesh.indices.insert(mesh.indices.end(),{a,c,b,c,e,b});
            }
            mesh.finishBatch();
        }
        world.ground.islands.push_back(std::move(island));
    }
    void land() {
        // The meadow is a long, elevated headland descending into the
        // pedestal. The white track is level across its width at both stops.
        island({-1072,-2240},536,560,4,[&](vec2 p) {
            float s=p.y+1540;
            float shelf=1.f-glm::smoothstep(-986.f,-229.f,p.y);
            float width=154.f+654.f*shelf;
            float edges=std::min({(width-std::abs(p.x))*.0073f,(p.y+2086)*.005f,(-p.y-76)*.009f});
            float n=outcrop(p);
            float shore=glm::smoothstep(.0f,1.f,edges+.26f*n);
            float road=glm::smoothstep(8.f,136.f,std::abs(p.x));
            float horizon=foothill+132.f*saturate(1.f-s/1226.f);
            horizon-=3.1f*(1.f-expf(std::min(0.f,-s/63.f)))*(1.f-glm::smoothstep(200.f,1140.f,s));
            float hill=road*(6.43f*n+.023f*std::abs(p.x)*shelf);
            float foot=glm::smoothstep(19.f,71.f,std::abs(p.y-throat.first.y));
            float rough=glm::mix(.48f,1.79f,glm::smoothstep(24.f,210.f,std::abs(s)));
            float y=std::max(0.f,(horizon+hill+rough*n*foot)*shore-1.42f*(1.f-shore));
            float apron=glm::smoothstep(24.f,59.f,glm::length(p-throat.first-vec2(6,0)));
            return glm::mix(foothill,y,apron);
        },0.f);
        // Two separate lookouts. Seen end-on from here the broad white
        // blades overlap and the whole crown clears the frame.
        for(float sign:{-1.f,1.f}) {
            float x=sign>0?2424.f:-2496.f;
            island({x-217.f,-237.f},434,474,1.f,[=](vec2 p) {
                vec2 local((p.x-x)*sign,p.y);
                vec2 q=local-vec2(53,0);
                float t=1.f-glm::length(q/vec2(145,162));
                float a=glm::smoothstep(-.037f,.52f,t+outcrop(p)*.131f);
                a=glm::mix(1.f,a,glm::smoothstep(15.f,62.f,glm::length(local)));
                float crest=glm::smoothstep(-21.f,-11.9f,local.x+outcrop(p)*.47f);
                float height=12.4f+local.x*(sign>0?.052f:.092f)+local.y*(sign>0?-.058f:.029f);
                float field=std::min(a,crest);
                float bank=glm::smoothstep(3.f,34.f,std::abs(local.y))+
                           .41f*glm::smoothstep(31.f,124.f,local.x);
                return field*(height+bank*(4.17f+2.7f*outcrop(p)))-.28f*(1.f-field);
            },sign>0?.5f:1.f);
        }
        // A broken chain of reefs. The long axes follow the same current,
        // but the windward cliffs and tidal flats are different on each.
        rng=Random{world.seed+8178};
        for(int i=0;i<10;++i) {
            float a=.673f+.19f*i;
            vec2 center=radial(a)*rng.range(1310,2460);
            float size=rng.range(102,212),height=rng.range(26,81);
            float extent=std::ceil(size*2.08f/8.f)*8.f;
            float slender=rng.range(1.7f,3.8f);
            vec2 u=radial(rng.range(.17f,.91f)),v(-u.y,u.x);
            island(center-extent,int(extent/4),int(extent/4),8,[=](vec2 p) {
                vec2 q(dot(p-center,u)/size,dot(p-center,v)*slender/size);
                float bend=sin(q.x*4.67f)*.23f;
                float t=glm::length(vec2(q.x,q.y+bend));
                float coast=1.f-t+outcrop(p)*.48f+noise(p*.034f,19)*.158f;
                float bank=glm::smoothstep(.0f,1.f,coast);
                return height*bank*(.6f+.31f*noise(p*.018f,103))-.87f;
            },.8f);
        }
    }

    void satellites() {
        // High white shards stand in the shallows beyond the central disc.
        auto shard=[&](vec2 p,float h,float w) {
            auto f=paint(Alabaster);
            auto lower=cutStone(p,{w,w*.7f},w*.12f,.29f);
            prism(lower,-.3f,h*.89f,f);
            taper(lower,h*.89f,cutStone(p+vec2(0,w*.04f),{w*.72f,w*.34f},w*.07f,.29f),h,f,6);
            prism(cutStone(p,{w*1.67f,w*.87f},w*.15f,.29f),0,h*.17f,paint(Cobalt));
            for(int i=0;i<12;++i) {
                vec2 q=p+radial(i*2.39f)*rng.range(.82f,2.4f)*w;
                prism(cutStone(q,vec2(w*rng.range(.11f,.41f)),1.63f),-.4f,h*rng.range(.019f,.377f),
                       paint(i%4==0?Alabaster:Cobalt));
            }
            mesh.finishBatch();
        };
        shard({723,-417},239,28);
        shard({615,-481},114,13);
        shard({-1561,826},345,34);
        shard({-921,1293},112,18);
        shard({1756,1641},265,21);
        shard({-2822,-1420},436,26);
    }


    // Irregular nested volumes supply billows, leafy crowns and the dark
    // shrubs on the ridge. Silhouette detail is part of the actual mesh.
    void billow(vec3 center,vec3 radii,Finish f,int slices,float roughness) {
        if(mobileGraphics) slices=std::max(5,slices/2);
        int latitudes=slices/2;
        uint32_t first=uint32_t(mesh.vertices.size());
        vec2 shift=rng.next()*vec2(211.7f,307.4f);
        for(int j=0;j<=latitudes;++j) {
            float phi=tau*(float(j)/latitudes-.5f)*.5f;
            // The cloud and foliage materials use world coordinates. Join
            // the coincident vertices at each pole and draw a triangle fan.
            int count=mobileGraphics && (j==0 || j==latitudes) ? 1 : slices;
            uint32_t row=uint32_t(mesh.vertices.size());
            for(int i=0;i<count;++i) {
                float a=tau*i/slices;
                vec3 normal(cosf(a)*cosf(phi),sinf(phi),sinf(a)*cosf(phi));
                vec2 basis=vec2(normal.x+normal.y*.53f,normal.z-normal.y*.73f);
                float bump=noise(shift+basis*3.1f,901)+.58f*noise(shift+basis*8.83f,225);
                vec3 q=center+radii*normal*(1.f+bump*roughness);
                point(q,normalize(normal/radii),{a,phi},f);
            }
            if(j) for(int i=0;i<slices;++i) {
                uint32_t next=(i+1)%slices;
                if(mobileGraphics && j==1)
                    mesh.indices.insert(mesh.indices.end(),{first,row+i,row+next});
                else if(count==1)
                    mesh.indices.insert(mesh.indices.end(),{first+i,row,first+next});
                else mesh.indices.insert(mesh.indices.end(),{first+i,row+i,first+next,first+next,row+i,row+next});
            }
            first=row;
        }
    }

    void gardens() {
        auto cluster=[&](vec3 ground,float h,bool dark) {
            float r=h*.74f;
            auto leaf=paint(Brake,rng.range(.74f,1.08f),dark?1.f:0.f);
            if(!dark) {
                cube(ground+up*h*.3f,{.32f,.6f*h,.33f},paint(Reveal),true);
                ground.y+=.36f*h;
                h*=.67f;
            }
            billow(ground+up*(.44f*h),{r,.53f*h,.91f*r},leaf,14,.174f);
            for(int j=0;j<(dark?49:12);++j) {
                vec2 q=radial(j*2.39f)*rng.range(.42f,1.14f)*r;
                float s=h*rng.range(.084f,.273f);
                vec3 bud=ground+horizontal(q)+up*(h*rng.range(.21f,.74f));
                billow(bud,{s,s*1.13f,s},leaf,8,.164f);
                if(dark) for(int k=0;k<8;++k){
                    vec3 axis=normalize(vec3(rng.range(-1,1),rng.range(.1f,1.f),rng.range(-1,1)));
                    float w=rng.range(.013f,.047f)*h;
                    vec3 u(w,0,.25f*w),v=axis*w*2.51f;
                    vec3 p=bud+axis*(s*1.07f);
                    quad(p-v,p+u,p+v,p-u,axis,leaf);
                }
            }
        };
        rng=Random{world.seed+776};
        for(int i=0;i<57;++i) {
            float z=rng.range(8.7f,27),x=(i%2?-1.f:1.f)*z*rng.range(i%2?1.04f:.22f,2.4f);
            cluster(world.ground.surface({x,z-1540}),rng.range(.34f,1.28f),true);
        }
        for(int i=0;i<88;++i) {
            float x=rng.range(i%4?1.9f:-20.f,i%4?23.7f:-7.9f);
            float z=-1540.f+rng.range(3.2f,11.3f);
            float h=rng.range(.54f,1.42f)*glm::smoothstep(1.45f,9.3f,std::abs(x));
            cluster(world.ground.surface({x,z}),h,true);
        }
        // Thin moving stems catch light above the dark masses.
        for(int i=0;i<4700;++i) {
            float z=rng.range(-1546,-1483);
            float x=rng.range(-59,59);
            if(std::abs(x)<3.37f) continue;
            vec3 p=world.ground.surface({x,z});
            float h=rng.range(.047f,.34f),w=h*rng.range(.046f,.16f);
            Finish f=paint(Brake,rng.range(.64f,1.19f),.67f);
            uint32_t base=point(p-east*w,up,{0,0},f);
            point(p+east*w,up,{1,0},f);
            point(p+up*h+east*.57f*h+north*w,up,{.51f,h},f);
            mesh.indices.insert(mesh.indices.end(),{base,base+1,base+2});
        }
        // The small bushes along each shore are subpixel from the other
        // islands. Preserve the much taller gardens on the city deck.
        mesh.finishBatch(960.f);
        for(float x:{2424.f,-2496.f}) {
            float sign=glm::sign(x);
            for(int i=0;i<134;++i) {
                vec3 p=world.ground.surface({x+sign*rng.range(-13.f,-4.7f),rng.range(-16,16)});
                if(std::abs(p.z)<1.9f) continue;
                cluster(p,rng.range(.07f,.73f)*glm::smoothstep(1.7f,6.f,std::abs(p.z)),true);
            }
            mesh.finishBatch(960.f);
        }
        for(int i=0;i<173;++i) {
            vec2 p=radial(i*2.4f)*rng.range(614,738);
            if(std::abs(p.x)<52 || std::abs(p.y)<34) continue;
            cluster(at(p,deck),rng.range(3.21f,9.23f),false);
            if(i%18==0) mesh.finishBatch();
        }
        for(float side:{-1.f,1.f})for(int i=0;i<16;++i) {
            vec2 p{side*16.f+4,-301.f-i*23.f};
            cluster(at(p,deck),rng.range(2.4f,5.4f),false);
        }
        mesh.finishBatch();
    }

    void cloudbank(vec3 center,vec3 r,int count,bool far=false) {
        float phase=rng.next();
        auto f=[&](){return Finish{Stratus,rng.range(.965f,1.06f),phase,rng.next()};};
        billow(center,r*vec3(.99f,.72f,.89f),f(),far?20:52,.101f);
        for(int i=0;i<count;++i) {
            float a=rng.next()*tau;
            float t=rng.range(.17f,1.08f);
            vec3 q=center+r*vec3(cosf(a)*t,.66f*(1.f-t*t)+rng.range(-.36f,.18f),sinf(a)*t);
            float w=rng.range(.27f,.62f);
            vec3 radius=r*w*vec3(.79f,rng.range(.82f,1.4f),.82f);
            billow(q,radius,f(),far?12:32,.092f);
            if(!far) {
                vec3 tuft=q+radius*vec3(.72f*cosf(a),.62f,.72f*sinf(a));
                billow(tuft,radius*.48f,f(),22,.091f);
                for(int j=0;j<4;++j) {
                    float turn=rng.next()*tau;
                    vec3 offset(cosf(turn),rng.range(.32f,.92f),sinf(turn));
                    billow(tuft+radius*offset*.391f,radius*rng.range(.083f,.216f),f(),10,.138f);
                }
            }
        }
        mesh.finishBatch();
        mesh.batches.back().stratus=true;
        mesh.batches.back().radius+=19;
    }

    void sky() {
        rng=Random{world.seed+10939};
        cloudbank({-942,91,-832},{267,154,136},21);
        cloudbank({-1181,102,-642},{266,183,117},24);
        cloudbank({1132,122,-871},{342,177,143},19);
        cloudbank({1456,97,-741},{416,137,156},11);
        cloudbank({1005,73,-659},{173,194,81},16);
        cloudbank({-846,130,-578},{183,156,98},17);
        cloudbank({-1161,51,819},{366,199,193},14);
        cloudbank({-1874,16,1367},{335,163,233},15);
        cloudbank({-1561,43,-1369},{314,264,298},12);
        cloudbank({1089,41,1088},{546,171,248},16);
        cloudbank({1597,28,597},{256,118,154},14);
        cloudbank({-1711,36,-452},{242,81,61},12);
        cloudbank({-1666,24,459},{248,71,91},12);
        cloudbank({-2327,1,-57},{42,3.1f,38},13);
        cloudbank({-2341,2,43},{22,2.4f,29},14);
        cloudbank({-1122,106,-1274},{273,199,164},18);
        cloudbank({1061,162,-787},{152,207,125},17);
        cloudbank({1570,141,-1261},{188,196,230},11);
        for(float side:{-1.f,1.f}) {
            cloudbank({side*541.f,39,-408},{103,93,187},19);
            cloudbank({side*612.f,34,-239},{102,56,94},15);
            cloudbank({side*660.f,72,-579},{83,118,123},19);
            cloudbank({side*896.f,31,441},{163,94,179},24);
        }
        for(int i=0;i<46;++i) {
            float a=i*2.399f;
            vec2 center=radial(a)*rng.range(3220,6500);
            cloudbank(at(center,rng.range(-82,37)),{rng.range(437,1057),rng.range(82,248),
                      rng.range(491,993)},9,true);
        }
        for(int i=0;i<113;++i) {
            vec3 center=at(radial(rng.next()*tau)*rng.range(347,1067),rng.range(154,450));
            auto f=paint(Swift,rng.range(.71f,1.15f));
            float w=rng.range(.43f,1.26f);
            for(float side:{-1.f,1.f}) {
                auto k=point(center-east*.27f*w,up,{0,0},f);
                point(center+east*.46f*w,up,{0,0},f);
                point(center+north*.54f*side*w+up*.13f*w,up,{.52f*w,side},f);
                point(center+north*side*w-east*.21f*w,up,{w,side},f);
                mesh.indices.insert(mesh.indices.end(),{k,k+1,k+2,k,k+2,k+3});
            }
        }
        mesh.finishBatch();
    }

public:
    Meridian(World& w,uint32_t seed):Geometry(w,seed) {}
    void build() {
        world.environment=Environment::Meridian;
        world.maxLensShift=.61f;
        world.flightSpeed=34.f;
        world.sunDirection={-.51f,.69f,.62f};
        world.shadowCenter={0,515,-141};
        plate();
        pier();
        tower();
        city();
        streets();
        land();
        satellites();
        galleries();
        gardens();
        placeTraveller(world,{2415.4f,0},-tau*.25f,Attire::Guard);
        placeTraveller(world,{-2485.65f,-.61f},tau*.25f,Attire::Wanderer);
        world.mesh.shadowIndexCount=uint32_t(mesh.indices.size());
        elevators();
        sky();
        world.views={
            {"The green approach",{0,0,-1540},0,17.47f,false},
            {"The turquoise strait",{2424,0,0},-90.f,15.87f,false},
            {"The cloud shore",{-2496,0,0},90.f,15.87f,false},
            {"The upper city",{0,deck,-556},0,19.f,false},
            {"The crown",{315,2071,-446},-39.f,-46.f,true}
        };
        for(auto& v:world.views) if(!v.flying && v.position.y>0)
            v.position.y-=world.ground.height(xz(v.position));
    }
};
} // namespace

void buildWhiteMeridian(World& world,uint32_t seed) {
    Meridian(world,seed).build();
}
} // namespace worlds
