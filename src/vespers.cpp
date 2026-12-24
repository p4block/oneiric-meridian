#include "geometry.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace worlds {
namespace {
static_assert(Menhir==53 && Silt==58); // Material IDs in shaders/vespers.glsl.

vec2 compass(float a){ return {cosf(a),sinf(a)}; }
vec3 at(vec2 p,float h){ return {p.x,h,p.y}; }

// A signed, continuous relief field. Use the same values on both sides
// of a corner, even though its two faces have different texture axes.
float grit(vec3 p,uint32_t seed) {
    glm::ivec3 cell(glm::floor(p));
    vec3 t=glm::smoothstep(vec3(0),vec3(1),glm::fract(p));
    auto layer=[&](int k){
        auto n=[&](int i,int j){
            return random01(seed^uint32_t(cell.x+i)*0x7d279debu^uint32_t(cell.y+j)*0xd132e35du^
                            uint32_t(cell.z+k)*0xe3bc117du);
        };
        return glm::mix(glm::mix(n(0,0),n(1,0),t.x),glm::mix(n(0,1),n(1,1),t.x),t.y);
    };
    return glm::mix(layer(0),layer(1),t.z)*2.f-1.f;
}

} // namespace

// Both the walker and the tessellated crown use this height. Keep the
// broken rim rough, but leave a broad enough saddle on which to land.
float StandingStone::crown(vec2 local) const {
    vec2 halfTop=sizeAt(1.f);
    vec2 q=glm::clamp(local/halfTop,vec2(-1),vec2(1));
    float edge=glm::smoothstep(.59f,.99f,std::max(std::abs(q.x),std::abs(q.y)));
    float corner=glm::smoothstep(.59f,1.f,std::min(std::abs(q.x),std::abs(q.y)));
    vec3 p=at(q*halfTop,height);
    float rock=grit(p*.73f,seed)+.51f*grit(p*2.39f,seed+8);
    float slope=fracture*(.74f*q.x+.91f*q.y);
    float relief=.45f*grit(p*.28f,seed+3)+(.126f+.296f*edge)*rock;
    float loss=corner*(.47f+1.06f*glm::smoothstep(-.1f,.42f,grit(p*.43f,seed+17)));
    return bottom+height+slope+relief-loss-.08f*edge;
}

namespace {
struct Pillar {
    vec2 center;
    float height,width,depth,angle;
    float taper=.37f;
    vec2 lean{};
    float fracture=.0f;
};

class Vespers : public Geometry {
    vec3 floor(vec2 p) const {return world.ground.surface(p);}
    void triangles(uint32_t a,uint32_t b,uint32_t c,uint32_t d) {
        mesh.indices.insert(mesh.indices.end(),{a,b,c,a,c,d});
    }
    // Strata, spalled corners and a ragged top edge are built into the
    // geometry. A separate, denser relief lives on the surface in the shader.
    void monolith(Pillar s,int cuts) {
        if(mobileGraphics) cuts=std::max(10,cuts/2);
        const vec2 u=compass(-s.angle),v(-u.y,u.x);
        vec2 half=.5f*vec2(s.width,s.depth);
        float start=floor(s.center).y-2.7f;
        float h=s.height+2.7f,baseShade=rng.range(.92f,1.08f);
        uint32_t seed=hash(++rng.state);
        float age=rng.next();
        auto offset=[&](vec2 p){return p.x*u+p.y*v;};
        StandingStone stone{s.center,u,half,s.lean,start,h,s.taper,s.fracture,seed};
        world.stones.push_back(stone);
        auto center=[&](float t) { return s.center+s.lean*t; };
        auto profile=[&](vec2 q,float t,float& weather) {
            vec2 size=stone.sizeAt(t);
            vec2 r=q*size;
            // Distance along a face from the nearest vertical corner.
            float corner=std::max((1.f-std::abs(q.x))*size.x,(1.f-std::abs(q.y))*size.y);
            float y=h*t;
            vec3 local(r.x,y,r.y);
            float rock=grit(local*.73f,seed)+.51f*grit(local*2.39f,seed+8);
            float low=grit(local*.28f,seed+3);
            float erosion=1.f-glm::smoothstep(.0f,1.27f,corner);
            float cap=glm::smoothstep(.94f,1.f,t);
            float skirt=1.f-glm::smoothstep(.05f,.27f,t);
            float splitMass=glm::smoothstep(-.35f,.48f,low+rock*.23f);
            float damage=std::max(0.f,(.25f+.53f*splitMass)*erosion+.86f*cap+.49f*skirt+.19f*low);
            float loss=glm::smoothstep(.07f,.54f,low+.31f*rock);
            float cut=std::min(.56f*std::min(size.x,size.y),
                         .16f+damage*(.49f+.24f*low+.32f*rock+.83f*loss));
            vec2 bevel=glm::max(vec2(0),glm::abs(r)-size+cut);
            float scar=grit(local*vec3(.69f,.051f,.69f),seed+19);
            float split=std::abs(y-std::floor(y/6.13f+.5f)*6.13f+.31f*low);
            float crack=.156f*(1.f-glm::smoothstep(.004f,.17f,split))*(.74f+.54f*rock);
            float splitEdge=grit(local*vec3(1.71f,1.22f,1.71f),seed+33);
            float flake=erosion*(.228f*splitEdge+.096f*rock)*(.15f+.85f*splitMass);
            float variation=.059f*rock+.17f*damage*rock+.079f*low+.082f*scar-crack+flake;
            r-=glm::sign(r)*bevel*(.38f-.09f*cap);
            r+=q*variation*(1.f-.79f*cap);
            float breakage=s.fracture*(.74f*q.x+.91f*q.y);
            y+=t*t*(breakage+.48f*low*t*t);
            if(t>.94f) y=glm::mix(y,h*t+stone.crown(r)-start-h,cap);
            weather=saturate(.51f+.38f*rock+.22f*damage+.3f*low-crack);
            return at(center(t)+offset(r),start+y);
        };
        int rows=std::max(16,int(cuts*h/s.width));
        rows=std::min(rows,cuts*4);
        std::array<vec2,4> corners{{{-1,-1},{1,-1},{1,1},{-1,1}}};
        float along=0;
        int depthCuts=std::max(9,int(cuts*s.depth/s.width));
        for(int k=0;k<4;++k){
            vec2 a=corners[k],b=corners[(k+1)%4];
            float width=(k%2)?s.depth:s.width;
            int n=k%2?depthCuts:cuts;
            std::vector<vec3> grid((n+1)*(rows+1));
            std::vector<float> coverage(grid.size());
            auto idx=[&](int i,int j){return std::clamp(i,0,n)+std::clamp(j,0,rows)*(n+1);};
            for(int j=0;j<=rows;++j) for(int i=0;i<=n;++i){
                auto m=idx(i,j);
                grid[m]=profile(glm::mix(a,b,float(i)/n),float(j)/rows,coverage[m]);
            }
            vec3 outward=horizontal(normalize(offset(a+b)));
            for(int j=0;j<=rows;++j) for(int i=0;i<=n;++i){
                vec3 tangent=grid[idx(i+1,j)]-grid[idx(i-1,j)];
                vec3 rise=grid[idx(i,j+1)]-grid[idx(i,j-1)];
                vec3 norm=cross(rise,tangent);
                norm=dot(norm,outward)>.00001f?normalize(norm):outward;
                int m=idx(i,j);
                vec3 p=grid[m];
                vec2 uv(along+width*i/n,p.y);
                auto q=point(p,norm,uv,{Menhir,baseShade,age,coverage[m]});
                if(i && j) triangles(q-n-2,q-n-1,q,q-1);
            }
            along+=width;
        }
        // Use the same perimeter samples as the walls. The crown has
        // its own projection and normals, so its grain runs across the top.
        auto index=[&](int i,int j) {
            return std::clamp(i,0,cuts)+std::clamp(j,0,depthCuts)*(cuts+1);
        };
        std::vector<vec3> roof((cuts+1)*(depthCuts+1));
        for(int j=0;j<=depthCuts;++j) for(int i=0;i<=cuts;++i) {
            vec2 q=vec2(2.f*i/cuts-1.f,2.f*j/depthCuts-1.f);
            float weather;
            roof[index(i,j)]=profile(q,1.f,weather);
        }
        for(int j=0;j<=depthCuts;++j) for(int i=0;i<=cuts;++i) {
            vec3 p=roof[index(i,j)];
            vec3 dx=roof[index(i+1,j)]-roof[index(i-1,j)];
            vec3 dz=roof[index(i,j+1)]-roof[index(i,j-1)];
            vec3 n=cross(dz,dx);
            n=n.y>.00001f?normalize(n):up;
            auto id=point(p,n,xz(p),{Shale,.97f*baseShade,.83f,1});
            if(i && j) triangles(id-cuts-2,id-cuts-1,id,id-1);
        }
        // The edges split first. Leave a few scales attached where a
        // fluted face meets its neighbour, so they throw little shadows.
        auto saved=rng;
        rng=Random{seed+63};
        for(int k=0;k<4;++k) {
            for(int i=0;i<cuts*3;++i){
                float t=rng.range(.04f,1.f);
                float a=square(rng.next())*.27f;
                vec2 q=glm::mix(corners[k],corners[(k+(i%2?1:3))%4],a);
                float damage=0;
                vec3 p=profile(q,t,damage);
                if(damage<.51f || rng.chance(.18f)) continue;
                float w=rng.range(.037f,.26f);
                shard(p-up*.13f,w,w*rng.range(.63f,2.38f),w*rng.range(.44f,1.36f),rng.range(-.47f,.33f));
                if(damage>.66f && rng.chance(.42f)){
                    float lip=rng.range(.18f,.54f);
                    shard(p-up*lip*.21f,lip,.37f*lip,.78f*lip,-s.angle);
                }
            }
        }
        rng=saved;
        mesh.finishBatch();
        world.resonators.push_back(at(s.center,start+.36f*h));
    }

    // Break the broad faces of larger rocks into smaller planes. Sampling
    // the same midpoint on either side keeps the fracture watertight.
    void flake(uint32_t a,uint32_t b,uint32_t c,int splits,Finish material) {
        if(!splits) {
            mesh.indices.insert(mesh.indices.end(),{a,b,c});
            return;
        }
        auto middle=[&](uint32_t i,uint32_t j){
            const auto& l=mesh.vertices[i];
            const auto& r=mesh.vertices[j];
            vec3 p=.5f*(l.position+r.position);
            vec3 normal=normalize(vec3(glm::unpackSnorm4x8(l.normal)+glm::unpackSnorm4x8(r.normal)));
            float span=glm::length(l.position-r.position);
            float offset=.063f+.184f*grit(p*4.8f,world.seed+79);
            p+=normal*offset*span;
            return point(p,normal,xz(p),material);
        };
        auto ab=middle(a,b),bc=middle(b,c),ca=middle(c,a);
        flake(a,ab,ca,splits-1,material);
        flake(ab,b,bc,splits-1,material);
        flake(ca,bc,c,splits-1,material);
        flake(ab,bc,ca,splits-1,material);
    }

    // Split shale. Larger stones use broken upper rings, while the
    // smaller ones are little five-sided shards with a common crest.
    void shard(vec3 p,float w,float h,float depth,float angle,bool loose=false) {
        int count=w>.41f?8:5;
        float age=rng.next(),value=rng.range(.63f,1.15f);
        Finish f{loose?Chaff:Shale,value,age,loose?rng.next():0.f};
        vec3 u=horizontal(compass(angle)),v=cross(u,up);
        vec3 e=u*rng.range(-.51f,.51f)*w+v*rng.range(-.36f,.36f)*depth;
        vec3 top=p+e+up*h;
        uint32_t cap=point(top,up,xz(top),f);
        int splits=w>.67f?2:w>.302f?1:0;
        if(mobileGraphics) splits=std::max(0,splits-1);
        for(int i=0;i<count;++i){
            float a=(i+rng.range(-.16f,.16f))*tau/count;
            vec3 axis=u*cosf(a)+v*sinf(a);
            vec3 r=(u*(w*cosf(a))+v*(depth*sinf(a)))*rng.range(.71f,1.17f);
            point(p+r-up*(h*rng.range(.23f,.58f)),normalize(axis+.02f*up),xz(p+r),f);
            vec3 rim=p+r*rng.range(.45f,.79f)+up*h*rng.range(.19f,.89f)+.23f*e;
            point(rim,normalize(axis+up*.64f),xz(rim),f);
        }
        for(int i=0;i<count;++i){
            uint32_t a=cap+1+2*i,b=cap+1+2*((i+1)%count);
            flake(a,a+1,b+1,splits,f);
            flake(a,b+1,b,splits,f);
            flake(a+1,cap,b+1,splits,f);
            if(loose && i>0 && i+1<count) mesh.indices.insert(mesh.indices.end(),{cap+1,a,b});
        }
        if(!loose && w>.42f && h>.32f)
            world.collision.push_back({p+up*h*.245f,{1.44f*w,1.19f*h,1.41f*depth},-angle});
    }

    void watcher(vec2 p,float yaw,float scale=1.f) {
        vec3 base=floor(p);
        vec3 x=horizontal(compass(-yaw)),z=cross(x,up);
        const float phase=rng.next();
        struct Ring {float y,w,d,z;};
        enum Layer { Robe, Cape, Hood };
        auto mantle=[&](Layer layer,std::initializer_list<Ring> rings,float folds,float value){
            int n=layer==Hood?96:72;
            std::span<const Ring> cloth(rings.begin(),rings.size());
            // Fold the cloth into a recess around the face. Keep the
            // inside of the hood dark even when it turns towards the sun.
            auto recess=[&](float a,float y) {
                if(layer!=Hood || sinf(a)<=0.f) return 0.f;
                float t=(y-1.665f)/.131f;
                float u=(cosf(a)+.045f*sinf(t*3.f+phase*tau))*(1.49f-.16f*t);
                return 1.f-glm::smoothstep(.62f,1.1f,t*t+u*u);
            };
            auto sample=[&](int j,float a){
                auto r=cloth[std::clamp(j,0,int(cloth.size())-1)];
                float b=a+.089f*sinf(3*a+phase*tau-2.53f*r.y)+.11f*sinf(r.y*3.48f+phase*tau);
                float f=folds*(sinf(14*b+r.y*1.52f)+.67f*sinf(9*b+r.y*1.37f)+.48f*sinf(23*b-r.y));
                f*=saturate(r.w*13.f);
                float wind=saturate(1.f-r.y*.87f);
                float forward=r.z+sinf(a)*(r.d+f)-.061f*wind*wind;
                float side=cosf(a)*(r.w+f)+.026f*wind*sinf(r.y+a);
                float y=r.y+.043f*wind*sinf(5*a+.6f);
                if(layer==Cape) {
                    float drape=saturate((1.45f-r.y)*1.8f);
                    y+=drape*(.069f*sinf(3*a+phase*tau)-.099f*sinf(a));
                    forward+=.017f*sinf(2*a+.29f)*drape;
                }else if(layer==Hood) {
                    float depth=recess(a,r.y);
                    float peak=glm::smoothstep(1.49f,1.78f,r.y)*saturate(9.f*r.w);
                    forward+=.044f*std::max(0.f,sinf(a))*peak-.109f*depth;
                    y-=.084f*saturate((1.53f-y)*8.f)*square(std::max(0.f,sinf(a)));
                    side+=.013f*sinf(tau*phase)*saturate(3.f*(r.y-1.53f));
                }
                vec3 position=base+scale*(up*y+x*side+z*forward);
                if(r.y<.46f) {
                    float grade=floor(xz(position)).y-base.y;
                    position.y+=grade*(1.f-glm::smoothstep(.0f,.46f,r.y));
                }
                return position;
            };
            for(int j=0;j<int(cloth.size());++j) for(int i=0;i<=n;++i){
                float a=i*tau/n;
                vec3 normal=cross(sample(j+1,a)-sample(j-1,a),sample(j,a+.012f)-sample(j,a-.012f));
                if(dot(normal,normal)<1.e-16f) normal=up;
                float y=cloth[j].y;
                float rim=recess(a,y);
                float shade=value*(1.f-.946f*rim+.774f*rim*(1.f-rim));
                auto q=point(sample(j,a),normalize(normal),{a,y},{Cowl,shade,phase,saturate(1.37f-y)});
                if(j && i) {
                    if(cloth[j].w==0) mesh.indices.insert(mesh.indices.end(),{q-n-2,q,q-n-1});
                    else triangles(q-n-2,q-1,q,q-n-1);
                }
            }
        };
        // Full-length mourning cloth, a shorter shoulder cape, and a
        // narrow hood. The hood projects forward over a nearly black face.
        mantle(Robe,{{-.09f,.407f,.331f,-.044f},{.047f,.407f,.32f,-.04f},
                {.23f,.391f,.303f,-.018f},{.51f,.369f,.265f,-.012f},
                {.82f,.345f,.238f,.003f},{1.07f,.319f,.211f,.019f},
                {1.36f,.274f,.17f,.019f},{1.466f,.23f,.147f,.019f},
                {1.543f,.118f,.119f,.023f},{1.551f,0,0,.02f}},.016f,.84f);
        mantle(Cape,{{.86f,.354f,.239f,.024f},{.877f,.361f,.241f,.021f},
                {1.051f,.351f,.231f,.012f},
                {1.206f,.321f,.207f,0},{1.393f,.294f,.178f,-.012f},
                {1.462f,.246f,.166f,-.003f},{1.522f,.161f,.139f,.008f},
                {1.562f,.119f,.117f,.023f}},.0113f,1.08f);
        mantle(Hood,{{1.372f,.196f,.179f,.001f},{1.459f,.162f,.165f,.011f},{1.519f,.148f,.162f,.013f},
                {1.54f,.146f,.163f,.015f},{1.559f,.144f,.161f,.018f},
                {1.58f,.135f,.16f,.019f},{1.614f,.129f,.162f,.019f},
                {1.651f,.128f,.161f,.018f},{1.683f,.123f,.16f,.017f},
                {1.722f,.119f,.154f,.018f},{1.748f,.115f,.151f,.018f},
                {1.764f,.109f,.149f,.016f},{1.779f,.106f,.143f,.015f},
                {1.791f,.101f,.135f,.014f},{1.807f,.091f,.123f,.018f},
                {1.828f,.079f,.104f,.019f},{1.853f,.041f,.062f,.023f},
                {1.864f,0,0,.026f}},.0051f,1.07f);
        world.collision.push_back({base+up*.9f*scale,vec3(.497f,1.85f,.37f)*scale,yaw});
        mesh.finishBatch();
    }

    void detritus(Pillar s,int count) {
        if(mobileGraphics) count/=4;
        vec2 u=compass(-s.angle),v(-u.y,u.x),h=vec2(s.width,s.depth)*.5f;
        for(int i=0;i<count;++i) {
            vec2 q(rng.range(-1,1),rng.range(-1,1));
            if(i%2) q.x=i%4==1?1:-1; else q.y=i%4==2?1:-1;
            float w=.018f+.12f*square(rng.next())+1.23f*powf(rng.next(),13.f);
            vec2 r=h*q+q*(rng.range(-.39f,2.1f)+square(rng.next())*6.f);
            vec2 a=s.center+u*r.x+v*r.y;
            shard(floor(a),w,w*rng.range(.31f,1.39f),w*rng.range(.37f,.97f),rng.range(0,tau));
        }
        mesh.finishBatch(225.f);
    }

    void procession() {
        rng=Random{world.seed+411};
        std::vector<Pillar> stones={
            {{-17.82f,70.4f},32.74f,14.61f,12.41f,.317f,.379f,{-1.22f,-.42f},.311f},
            {{-.33f,102.2f},34.29f,14.81f,13.61f,.378f,.353f,{.02f,.41f},.069f},
            {{19.1f,135.2f},29.81f,15.2f,13.21f,.31f,.409f,{-.51f,-.84f},1.13f},
            {{37.7f,169.8f},29.18f,13.83f,11.91f,.213f,.39f,{.27f,.1f},.19f},
            {{-143,244},41.4f,14.67f,12.12f,.145f,.51f,{1.9f,-.96f},.89f},
        };
        for(int i=4;i<22;++i) {
            float j=float(i);
            vec2 p(-18.2f+18.74f*j,70.4f+33.12f*j);
            if(i==10 || i==16) continue;
            float height=(i==8 || i==13)?rng.range(7,12):rng.range(26,35);
            stones.push_back({p,height,rng.range(12,16),rng.range(11.13f,14.27f),
                rng.range(.35f,.62f),rng.range(.31f,.56f),
                {rng.range(-1.6f,1.6f),rng.range(-2.2f,1.4f)},rng.range(-1.83f,2.1f)});
        }
        // Beyond the first procession a return line is half buried.
        // On the far side of the ridge the broken uprights form a passage.
        for(int i=0;i<9;++i){
            vec2 p(-122.f+i*24.71f,284.f+i*38.11f);
            stones.push_back({p,rng.range(8,28),12.8f,10.6f,-.48f,.33f,
                              {rng.range(-3,4),rng.range(-3,4)},rng.range(-1.6f,2.1f)});
        }
        stones.push_back({{-48.f,-167.f},27,11.f,12.f,-.29f,.33f,{.7f,.45f},.31f});
        stones.push_back({{-36.f,-161.f},20,5.6f,11.f,-.29f,.49f,{1.7f,.21f},1.2f});
        stones.push_back({{-64.f,-179.f},14,7.f,12.f,-.29f,.44f,{-.31f,.57f},1.43f});
        stones.push_back({{328.f,-216.f},43,17.f,14.f,.17f,.4f,{-.62f,-.71f},.35f});
        for(size_t i=0;i<stones.size();++i){
            monolith(stones[i],i<3?67:i<9?43:23);
            detritus(stones[i],i<3?961:i<9?512:258);
        }
        watcher({1.57f,16.76f},-.43f,1.01f);
        watcher({-13.58f,29.37f},-.17f,1.03f);
        watcher({-8.82f,34.21f},.13f,.982f);
        watcher({15.57f,54.91f},-.15f,.99f);
        watcher({-12.31f,102.4f},.47f);
        watcher({50.19f,173.79f},.53f);
        watcher({55.44f,174.8f},.067f,.946f);
        watcher({-79.43f,213.9f},-.168f,1.09f);
        watcher({-38.6f,-142.8f},2.89f,.97f);
        watcher({-46.9f,-131.6f},2.8f,1.032f);
    }

    // Dry grasses grow in the lees of the wind-scoured mounds. Keep
    // individual stems thin, with an occasional heavy, nodding seed head.
    void tussock(vec2 p,float h,int stems) {
        float phase=rng.next();
        for(int i=0;i<stems;++i) {
            vec3 axis=horizontal(compass(rng.range(0,tau)));
            vec3 n=cross(axis,up);
            float length=h*rng.range(.42f,1.26f);
            float width=rng.range(.0028f,.008f)+h*.009f;
            vec3 base=floor(p+.17f*length*xz(axis))-up*.018f;
            vec3 bend=length*(axis*rng.range(.04f,.59f)+vec3(-.21f,0,.13f));
            vec3 tip=base+up*length+bend;
            vec3 mid=base+up*length*.53f+.29f*bend;
            Finish f{Rush,rng.range(.57f,1.17f),phase,length};
            auto a=point(base-axis*width,n,{0,0},f);
            point(base+axis*width,n,{1,0},f);
            point(mid+axis*width*.55f,n,{1,.5f},f);
            point(mid-axis*width*.55f,n,{0,.5f},f);
            point(tip,n,{.5f,1},f);
            triangles(a,a+1,a+2,a+3);
            mesh.indices.insert(mesh.indices.end(),{a+3,a+2,a+4});
            if(i%5==1 && h>.26f) {
                f.shade*=1.24f;
                auto b=point(tip+axis*width*1.83f,n,{0,1},f);
                point(tip-axis*width*1.83f,n,{1,1},f);
                point(tip-.137f*length*up-.1f*bend,n,{.5f,.865f},f);
                mesh.indices.insert(mesh.indices.end(),{b,b+1,b+2});
            }
        }
    }

    void littoral() {
        rng=Random{world.seed+1876};
        // A few very broad shards cut through the lip of the terrace.
        for(auto rock:std::array<vec4,11>{{
            {-31.67f,20.56f,1.71f,.846f}, {-30.8f,20.13f,.92f,.37f},
            {-7.91f,5.63f,.19f,.113f},{-4.77f,5.61f,.83f,.189f},
            {-4.63f,7.62f,.331f,.129f},{-12.5f,13.2f,.21f,.164f},
            {4.94f,6.7f,.493f,.241f},{8.27f,6.22f,.33f,.175f},
            {1.88f,4.5f,.294f,.136f},{2.31f,8.48f,.41f,.17f},
            {.98f,11.43f,.152f,.111f}
        }}) shard(floor(vec2(rock)),rock.z,rock.w,rock.z*.58f,rng.range(-.46f,.19f));
        for(auto v:std::array<vec3,8>{{{-6.6f,11,.57f},{-2.51f,13,.4f},{3.68f,10.6f,.37f},
                {5.4f,7,.41f},{5.91f,8.22f,.39f},{3.42f,5.23f,.23f},{8.93f,6.3f,.33f},{-13.31f,11.6f,.46f}}})
            tussock(vec2(v),v.z,11);
        mesh.finishBatch();

        // Broken necklaces of shale and gravel accumulate in wind rows.
        for(int j=-7;j<=13;++j) for(int i=-7;i<=8;++i) {
            vec2 tile=vec2(i,j)*32.f;
            bool near=i>=-1 && i<1 && j>=-1 && j<2;
            bool ridge=std::abs(i-.54f*(j-3))<2.1f;
            int groups=near?86:ridge?18:5;
            if(mobileGraphics) groups=(groups+1)/2;
            for(int k=0;k<groups;++k) {
                vec2 p=tile+vec2(rng.range(0,32),rng.range(0,32));
                float sz=near?.023f+.3f*powf(rng.next(),7.f):.04f+.88f*powf(rng.next(),4.f);
                int count=mobileGraphics ? (near?10:3) : (near?21:8);
                if(glm::length(p)<1.86f) continue;
                for(int l=0;l<count;++l) {
                    vec2 d=compass(rng.range(0,tau))*vec2(1.7f,.61f)*square(rng.next());
                    vec2 q=p+d;
                    float w=l?.009f+sz*.77f*square(rng.next()):sz;
                    shard(floor(q),w,w*rng.range(.29f,.83f),w*rng.range(.41f,1.19f),rng.range(-.71f,.56f));
                }
                if(rng.chance(.28f)) {
                    float h=rng.range(.14f,.39f);
                    for(int l=0;l<4;++l)
                        tussock(p+compass(rng.range(0,tau))*rng.range(.12f,1.67f),h*rng.range(.44f,1.f),8);
                }
            }
            // The distant gravel beds disappear into the dust. Preserve
            // the close ridge, monoliths and figures at every distance.
            mesh.finishBatch(225.f);
        }
        // The lip is coming apart into scree. A few dark fragments and
        // seed heads cross its silhouette, picking out the contour.
        for(int i=0;i<127;++i){
            vec2 p(rng.range(-19,18),rng.range(8.42f,14.f));
            p.y-=.151f*p.x;
            if(i%4==0) tussock(p,rng.range(.16f,.48f),3+rng.index(5));
            float sz=rng.range(.036f,.141f);
            for(int j=0;j<14;++j){
                vec2 q=p+compass(rng.range(0,tau))*vec2(.84f,.47f)*rng.next();
                float w=.007f+sz*powf(rng.next(),3.4f);
                shard(floor(q),w,w*rng.range(.21f,.76f),w*.71f,rng.range(-.37f,.56f));
            }
        }
        mesh.finishBatch();
    }

    void airborne() {
        rng=Random{world.seed+3292};
        for(vec3 stone:world.resonators) {
            float y=floor(xz(stone)).y;
            int count=length(xz(stone))<160?438:66;
            if(mobileGraphics) count/=3;
            for(int k=0;k<count;++k) {
                float a=rng.range(0,tau);
                float rise=powf(rng.next(),2.73f);
                float radius=rng.range(6.6f,9.3f)+4.8f*square(rng.next());
                vec3 p=at(xz(stone)+compass(a)*radius,y+rise*rng.range(9,24)+.52f);
                float sz=.012f+.072f*powf(rng.next(),4.f);
                shard(p,sz,sz*rng.range(.46f,1.13f),sz*.54f,a,true);
            }
            mesh.finishBatch(144.f);
            mesh.batches.back().radius+=3.8f;
        }
        // Dust close to the eye catches a little of the grazing light.
        for(int i=0;i<3730;++i){
            vec3 p(rng.range(-68,68),rng.range(-68,68),rng.range(-68,68));
            vec3 tone=glm::mix(vec3(.82f,.62f,.27f),vec3(.99f,.98f,.86f),rng.next());
            mesh.sparks.push_back({p,-rng.range(.012f,.056f),tone*rng.range(.05f,.47f),rng.range(0,tau)});
        }
    }

public:
    Vespers(World& w,uint32_t seed):Geometry(w,seed){}
    void build() {
        world.environment=Environment::Vespers;
        // Fifteen height tiles equal 640 fine relief tiles. Both fields
        // therefore meet at the back meridian without a change of height.
        world.cylinderRadius=Terrain::extent*15.f/tau;
        world.sunDirection={.91f,.38f,.37f};
        world.shadowCenter={164,8,194};
        world.ground=makeVesperTerrain(world.seed);
        procession();
        littoral();
        mesh.shadowIndexCount=uint32_t(mesh.indices.size());
        airborne();
        world.views={
            {"The procession",{0,0,0},0,12.65f,false},
            {"At the foot",{-8.6f,0,47.7f},-8.f,30.2f,false},
            {"The breach",{-54.f,0,-209.5f},12.f,16.3f,false},
            {"The mourners",{51.5f,0,182.f},-176.f,9.f,false},
            {"Long shadows",{149.f,127.f,30.f},-44.f,-27.f,true}
        };
    }
};
} // namespace

void buildVespers(World& w,uint32_t seed) { Vespers(w,seed).build(); }
} // namespace worlds
