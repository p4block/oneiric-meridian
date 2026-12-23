#include "world.hpp"
#include <glm/gtc/packing.hpp>

#include <algorithm>
#include <cmath>
#include <thread>

namespace worlds {
namespace {
// One texel per half metre. Powder is authored as overlapping clouds of
// colour, then baked once in world space. The shader advects this field
// through the finer turbulent volume, rather than moving the streets.
constexpr vec3 low(-64,-4,-44);
constexpr float resolution=2;
constexpr int width=256,height=160,depth=320;
struct Puff {
    vec3 center,invRadius;
    vec3 color;
    float density;
};
std::vector<Puff> powderBanks(uint32_t seed) {
    std::vector<Puff> puffs;
    Random rng{seed};
    auto bank=[&](vec3 at,vec3 radius,vec3 color,float strength) {
        auto puff=[&](vec3 p,vec3 r,vec3 rgb,float density) {
            puffs.push_back({(p-low)*resolution,1.f/(r*resolution),rgb,density});
        };
        puff(at,radius,color,strength);
        for(int i=0;i<34;++i) {
            float yaw=rng.next()*tau,h=rng.range(-1.f,1.f);
            float length=sqrtf(1.f-h*h);
            vec3 dir(cosf(yaw)*length,h,sinf(yaw)*length);
            vec3 position=at+dir*radius*rng.range(.5f,.95f);
            float scale=rng.range(.18f,.61f);
            vec3 variation(rng.range(-.043f,.037f),rng.range(-.047f,.075f),rng.range(-.029f,.056f));
            vec3 pigment=color*rng.range(.83f,1.14f)+variation;
            vec3 r=radius*scale;
            puff(position,r,pigment,strength*rng.range(.29f,.92f));
            for(int j=0;j<3;++j) {
                vec3 q=position+r*vec3(rng.range(-1,1),rng.range(-1,1),rng.range(-1,1));
                puff(q,r*rng.range(.19f,.56f),pigment*rng.range(.86f,1.19f),strength*rng.range(.24f,.89f));
            }
        }
    };
    constexpr vec3 ruby(1.09f,.008f,.213f),rose(.78f,.006f,.316f),purple(.346f,.052f,.421f);
    constexpr vec3 blue(.036f,.16f,.53f),cyan(.005f,.861f,.802f),jade(.01f,.643f,.38f);
    constexpr vec3 lemon(1.08f,.949f,.205f),apricot(1.038f,.528f,.089f),red(1.08f,.163f,.016f);
    // Sources along the paving. Leave channels between these columns for
    // short views of the market, even near the heart of the festival.
    bank({-3.6f,2.29f,15.4f},{3.92f,3.8f,4.7f},red,.92f);
    bank({.37f,1.08f,20.f},{4.32f,2.97f,3.7f},{.88f,.074f,.046f},.84f);
    bank({-2.24f,3.8f,23.5f},{4.57f,3.75f,5.7f},apricot,.66f);
    bank({-5.8f,6.6f,21.5f},{3.33f,3.74f,4.6f},red,.79f);
    bank({3.28f,4.01f,23.3f},{6.48f,3.33f,5.72f},lemon,1.03f);
    bank({1.37f,5.45f,26.8f},{5.f,2.08f,6.11f},{1.09f,1.01f,.57f},.81f);
    bank({9,6.63f,21.9f},{5.4f,3.1f,6.2f},{.61f,.85f,.18f},.96f);
    bank({6.52f,8.52f,24.f},{5.43f,3.08f,4.31f},jade,.87f);
    bank({10.3f,10.31f,26.7f},{6.74f,3.48f,6.41f},{.012f,.51f,.57f},1.08f);
    // Plumes climb up the east wall in a diagonal from teal to vermilion.
    bank({6.37f,11.69f,27.7f},{5.17f,4.49f,6.31f},{.007f,.236f,.493f},.85f);
    bank({9.64f,14.4f,30.05f},{7.6f,4.3f,6.53f},blue,1.04f);
    bank({9.9f,16.4f,31.4f},{6.47f,5.41f,5.84f},purple,1.02f);
    bank({10.8f,21.4f,33.3f},{7.25f,6.91f,7.2f},rose,1.09f);
    bank({11.27f,26.2f,34.4f},{5.97f,6.8f,6.4f},{.97f,.024f,.253f},.94f);
    bank({13.16f,31.4f,34.5f},{4.8f,6.12f,5.23f},ruby,1.26f);
    bank({13.7f,30.45f,37.7f},{6.12f,7,5.61f},red,.61f);
    bank({8.68f,30.12f,43.3f},{3.13f,5.4f,6.91f},{1.03f,.216f,.093f},.91f);
    // Cool countercurrent behind the near wall, sunlit dust beyond the bells.
    bank({-6.2f,16.6f,32.2f},{3.67f,6.19f,5.32f},{.009f,.41f,.59f},.67f);
    bank({-5.77f,21.76f,34.7f},{2.81f,4.31f,4.06f},cyan,.93f);
    bank({-4.28f,25.9f,40.5f},{2.91f,4.51f,5.51f},{.71f,.89f,.21f},.63f);
    bank({-2.9f,30.4f,44.9f},{4.86f,4.17f,5.7f},lemon,.75f);
    bank({-.19f,44.65f,68.65f},{10.81f,9.3f,7.42f},{1.14f,.719f,.07f},.65f);
    bank({-3.4f,49.8f,73.75f},{13.6f,12.7f,11.3f},{1.05f,.836f,.37f},.52f);
    bank({1.84f,57.43f,66.8f},{10.4f,11.2f,6.12f},{1.09f,.69f,.49f},.28f);
    bank({8.34f,54.f,65.41f},{3.1f,6.23f,4.1f},{.98f,.122f,.177f},.51f);
    bank({-5.3f,53.8f,61.1f},{1.31f,1.87f,2.78f},cyan,.16f);
    bank({-1.f,13.f,64.f},{14.f,15.f,12.f},{.45f,.34f,.45f},.25f);
    // The other courts have their own sources, visible through the arches
    // and over the skyline. Colour stays local as the player flies around.
    bank({-19,4,9},{7,8,7},cyan,.79f);
    bank({-26,15,12},{7,13,9},blue,.85f);
    bank({-27,24,17},{8,10,7},purple,.82f);
    bank({25,4,18},{7,6,9},red,.91f);
    bank({26,12,23},{9,9,9},apricot,.77f);
    bank({28,23,26},{6,11,8},lemon,.65f);
    bank({36,33,38},{9,8,9},{1.03f,.38f,.37f},.57f);
    bank({-22,8,50},{9,6,12},ruby,.87f);
    bank({-29,20,45},{12,10,9},red,.89f);
    bank({-35,31,42},{8,11,9},apricot,.9f);
    bank({12,8,70},{9,11,12},jade,.71f);
    bank({16,21,74},{8,13,13},cyan,.83f);
    bank({22,34,72},{11,12,11},blue,.56f);
    bank({-13,5,-18},{10,8,9},rose,.85f);
    bank({-18,18,-16},{8,13,8},purple,.75f);
    bank({-19,25,-12},{6,9,9},ruby,.79f);
    bank({25,5,-15},{10,8,8},lemon,.86f);
    bank({22,13,-21},{11,9,9},apricot,.71f);
    bank({-1.6f,23.6f,58.4f},{6.61f,11.44f,7.1f},{.73f,.462f,.386f},.127f);
    bank({-3.1f,19.1f,51.f},{4.01f,7.18f,4.14f},{.34f,.364f,.516f},.09f);
    bank({-2.1f,9.34f,35.8f},{5.91f,5.34f,6.87f},{.372f,.32f,.446f},.21f);
    bank({6.f,32.4f,39.f},{1.7f,2.79f,2.73f},{1.09f,.237f,.128f},.43f);
    bank({7.48f,14.f,28.31f},{4.13f,3.63f,4.61f},{.194f,.079f,.499f},.77f);
    bank({-10.62f,4.5f,6.37f},{4.1f,4.29f,3.67f},rose,.47f);
    bank({-8.67f,2.83f,7.41f},{3.87f,2.97f,3.07f},red,.39f);
    bank({15.44f,3.68f,10.74f},{4.27f,4.91f,4.61f},blue,.94f);
    bank({19.48f,7.97f,12.89f},{5.84f,4.43f,4.17f},cyan,.84f);
    bank({-.37f,4.36f,-11.19f},{1.19f,1.67f,1.31f},apricot,.64f);
    bank({.82f,5.82f,-12.56f},{2.54f,2.25f,2.07f},rose,.81f);
    bank({-.15f,8.36f,-13.95f},{4.21f,4.61f,3.14f},purple,.82f);
    bank({-3.63f,12.64f,-14.5f},{4.14f,4.55f,3.06f},blue,.85f);
    bank({-5.31f,16.58f,-14.8f},{5.41f,4.12f,3.03f},cyan,.82f);
    return puffs;
}

// Chebyshev distance to a nonempty one-metre cell, in metres. A pair of
// raster sweeps visits the 13 preceding neighbours in either direction.
// The distance gives a conservative bound for a ray of any orientation.
Texels clearance(const Texels& map) {
    constexpr int w=width/2,h=height/2,d=depth/2;
    constexpr int row=w+2,slice=row*(h+2);
    std::vector<uint8_t> cells(slice*(d+2),255);
    auto address=[](int x,int y,int z){return (z+1)*slice+(y+1)*row+x+1;};
    for(int z=0;z<depth;++z) for(int y=0;y<height;++y) for(int x=0;x<width;++x) {
        if(map.data[(z*height+y)*width+x]>>24)
            cells[address(x/2,y/2,z/2)]=0;
    }
    for(int step:{1,-1}) {
        for(int z=step==1?0:d-1;z>=0&&z<d;z+=step)
        for(int y=step==1?0:h-1;y>=0&&y<h;y+=step)
        for(int x=step==1?0:w-1;x>=0&&x<w;x+=step) {
            int i=address(x,y,z);
            if(!cells[i]) continue;
            int next=cells[i-step];
            for(int j=-1;j<=1;++j) {
                next=std::min(next,int(cells[i-row*step+j]));
                for(int k=-1;k<=1;++k)
                    next=std::min(next,int(cells[i-slice*step+k*row+j]));
            }
            cells[i]=uint8_t(std::min<int>(cells[i],next+1));
        }
    }
    Texels steps(w,h,d);
    for(int z=0;z<d;++z) for(int y=0;y<h;++y) for(int x=0;x<w;++x)
        steps.at(x,y,z)=cells[address(x,y,z)];
    return steps;
}

// Use two spare channels of the clearance map for spill from the lanterns
// and the solid fraction of each voxel. The surface shader interpolates
// these values to darken corners and pick up light from nearby lamps.
void lightStreets(Texels& volume,const World& world) {
    auto visit=[&](vec3 center,vec3 half,auto paint) {
        vec3 local=center-low;
        glm::ivec3 size(volume.width,volume.height,volume.depth);
        glm::ivec3 a=glm::max(glm::ivec3(glm::floor(local-half)),glm::ivec3(0));
        glm::ivec3 b=glm::min(glm::ivec3(glm::ceil(local+half)),size);
        for(int z=a.z;z<b.z;++z) for(int y=a.y;y<b.y;++y) for(int x=a.x;x<b.x;++x)
            paint(volume.at(x,y,z),vec3(x,y,z)+.5f-local);
    };
    for(auto& lamp:world.mesh.sparks) {
        if(lamp.size<=0) continue;
        visit(lamp.position,vec3(6),[&](uint32_t& cell,vec3 delta){
            float r2=dot(delta,delta);
            float intensity=2.3f*lamp.size*saturate(1.f-r2/36.f)/(1.f+.51f*r2);
            uint32_t current=(cell>>8)&255;
            uint32_t add=std::min(uint32_t(intensity*255),255-current);
            cell+=add<<8;
        });
    }
    for(auto& box:world.collision) {
        // All buildings and galleries here are aligned to the street grid.
        vec3 half=.5f*(glm::abs(box.right())*box.dimensions.x+vec3(0,box.dimensions.y,0)
                      +glm::abs(box.forward())*box.dimensions.z);
        visit(box.center,half,[&](uint32_t& cell,vec3 delta) {
            vec3 cover=glm::max(vec3(0),glm::min(vec3(.5f),half-delta)-glm::max(vec3(-.5f),-half-delta));
            uint32_t current=(cell>>16)&255;
            uint32_t add=std::min(uint32_t(cover.x*cover.y*cover.z*255),255-current);
            cell+=add<<16;
        });
    }
}
} // namespace

PowderField makePigments(const World& world) {
    Texels map(width,height,depth);
    const auto puffs=powderBanks(world.seed+621);
    int threads=std::clamp(int(std::thread::hardware_concurrency()/2),1,8);
    {
        std::vector<std::jthread> pool;
        for(int i=0;i<threads;++i) pool.emplace_back([&,i]{
            std::vector<vec4> slice(width*height);
            for(int z=i;z<depth;z+=threads){
                std::fill(slice.begin(),slice.end(),vec4(0));
                for(auto& cloud:puffs) {
                    const auto c=cloud.center,r=cloud.invRadius;
                    float zFalloff=1.f-square((z+.5f-c.z)*r.z);
                    if(zFalloff<=0) continue;
                    int x0=std::max(0,int(c.x-1.f/r.x)),x1=std::min(width,int(c.x+1.f/r.x+1));
                    int y0=std::max(0,int(c.y-1.f/r.y)),y1=std::min(height,int(c.y+1.f/r.y+1));
                    for(int y=y0;y<y1;++y) {
                        float h=(y+.5f-c.y)*r.y;
                        float falloff=zFalloff-h*h;
                        if(falloff<=0) continue;
                        vec4 pigment(cloud.color*(1.f+.17f*h),1);
                        for(int x=x0;x<x1;++x) {
                            float density=falloff-square((x+.5f-c.x)*r.x);
                            if(density>0) slice[y*width+x]+=pigment*(density*density*cloud.density);
                        }
                    }
                }
                for(int y=0;y<height;++y) for(int x=0;x<width;++x) {
                    auto f=slice[y*width+x];
                    if(f.w<.001f) continue;
                    // Store saturated colour independently of extinction so
                    // that a thin edge retains the local pigment hue.
                    map.at(x,y,z)=glm::packUnorm4x8(vec4(vec3(f)/f.w,1.f-expf(-f.w)));
                }
            }
        });
    }
    auto steps=clearance(map);
    lightStreets(steps,world);
    return {std::move(map),std::move(steps)};
}

// Drag tufts of bristles over a tile. RG is the local displacement, B is
// the relief of the paint and A the amount of pigment in a stroke.
Texels makeOilMap(uint32_t seed) {
    // Load a flat brush. Adjacent bristles carry related but unequal
    // amounts of paint. Dragging them deposits ridges, skips and dry ends.
    // RG encodes direction, B is relief, A is the value of the pigment.
    constexpr int n=1024;
    Texels map(n,n);
    Random rng{seed};
    for(auto& colour:map.data)
        colour=glm::packUnorm4x8(vec4(.5f,.5f,rng.range(.41f,.59f),.5f));
    for(int pass=0;pass<4;++pass) {
        float size=1.f/float(1<<pass);
        for(int i=0;i<580*(1<<pass);++i) {
            vec2 start(rng.range(0,n),rng.range(0,n));
            float angle=rng.range(-1.26f,1.26f)+(rng.chance(.5f)?0.f:.5f*tau);
            float length=rng.range(38,171)*size;
            float width=rng.range(5,27)*size;
            float load=rng.range(.45f,1.f);
            float curl=rng.range(-.69f,.69f);
            float paint=rng.range(.03f,.97f);
            float ridge=rng.range(-.24f,.24f);
            vec2 tangent(cosf(angle),sinf(angle)),normal(-tangent.y,tangent.x);
            int hairs=int(3.21f*width+2.f);
            for(int j=0;j<hairs;++j) {
                float u=2.f*(j+rng.next())/hairs-1.f;
                float run=length*(1.f-.26f*u*u)*rng.range(.78f,1.13f);
                float offset=rng.range(-.028f,.12f);
                float pressure=load*rng.range(.45f,1.04f);
                float value=paint+rng.range(-.073f,.073f);
                float relief=.5f+ridge*u+rng.range(-.173f,.17f);
                for(float a=0;a<run;a+=.824f) {
                    float t=a/run;
                    float bend=width*u*(1.f-.46f*square(2.f*t-1.f))+curl*t*(1.f-t)*length;
                    vec2 p=start+(a+offset*length)*tangent+bend*normal;
                    auto& texel=map.at(int(p.x+n)&(n-1),int(p.y+n)&(n-1));
                    float dry=rng.next();
                    float grip=pressure*saturate(t*21.f)*saturate((1.f-t)*5.f);
                    grip*=dry<.051f+t*t*.27f?.117f:1.f;
                    vec2 d=tangent+normal*(curl*(1-2*t));
                    vec4 stroke(.5f+.31f*d,relief+.153f*(dry-.5f)+.12f*(.5f-t),value);
                    texel=glm::packUnorm4x8(glm::mix(glm::unpackUnorm4x8(texel),stroke,grip));
                }
            }
        }
    }
    return map;
}

Texels makeBrushMap(uint32_t seed) {
    constexpr int n=1024;
    Texels map(n,n);
    Random rng{seed};
    for(auto& texel:map.data)
        texel=glm::packUnorm4x8(vec4(.5f,.5f,rng.range(.34f,.66f),rng.range(.31f,.69f)));
    for(int layer=0;layer<4;++layer) {
        float size=1.f/float(1<<layer);
        int count=1280*(1<<layer);
        for(int k=0;k<count;++k) {
            vec2 start(rng.range(0,n),rng.range(0,n));
            float angle=rng.range(0,tau),pressure=rng.range(.44f,1.f);
            vec2 d(cosf(angle),sinf(angle)),normal(-d.y,d.x);
            float extent=size*rng.range(23,94),breadth=size*rng.range(4,21);
            float bend=rng.range(-.24f,.24f)*extent;
            float intensity=rng.range(.13f,.87f);
            for(int j=0;j<int(3*breadth)+2;++j) {
                float offset=rng.range(-1,1),level=pressure*rng.range(.34f,.96f);
                float hue=intensity+rng.range(-.13f,.13f);
                float edge=rng.range(.15f,.78f)+.22f*offset;
                float length=extent*(1.f-.21f*offset*offset)*rng.range(.67f,1.09f);
                for(float a=0;a<length;a+=.84f) {
                    float t=a/length;
                    vec2 p=start+a*d+normal*(offset*breadth*(.68f+t*(1-t)) + bend*t*(1-t));
                    uint32_t& texel=map.at(int(p.x)&(n-1),int(p.y)&(n-1));
                    float dry=rng.next();
                    vec4 old=glm::unpackUnorm4x8(texel);
                    vec4 ink=vec4(.5f+.41f*d,edge+.31f*t+.27f*(dry-.5f),hue+.12f*(dry-.5f));
                    float strength=level*std::min(1.f,19*t*(1-t))*(dry>.12f?1.f:.14f);
                    texel=glm::packUnorm4x8(glm::mix(old,ink,strength));
                }
            }
        }
    }
    return map;
}
} // namespace worlds
