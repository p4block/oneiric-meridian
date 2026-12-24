#include "world.hpp"
#include "workers.hpp"
#include "../shaders/cloud_grid.h"

#include <glm/gtc/packing.hpp>
#include <algorithm>
#include <cmath>

namespace worlds {
namespace {

template<class Row> void rows(int count, Row run) {
    parallelSlices([&](int i,int workers){
        for(int y=i;y<count;y+=workers) run(y);
    });
}
float sCurve(float v) { return v*v*(3.f - 2.f*v); }
uint32_t key(int x, int y, uint32_t seed) {
    return uint32_t(x) * 0x5f356495u ^ uint32_t(y) * 0x9e3779b9u ^ seed;
}

// Tileable, signed value noise. Scale and period are chosen together so that
// the rock, vegetation and cloud maps can repeat without a seam.
float noise(vec2 p, int period, uint32_t seed, int yPeriod=0) {
    int x = int(floorf(p.x)), y = int(floorf(p.y));
    vec2 w(sCurve(p.x-x), sCurve(p.y-y));
    auto v = [&](int a, int b) {
        return random01(key(a & (period-1), b & ((yPeriod?yPeriod:period)-1), seed));
    };
    float n = glm::mix(glm::mix(v(x,y), v(x+1,y), w.x),
                       glm::mix(v(x,y+1), v(x+1,y+1), w.x), w.y);
    return 2.f*n - 1.f;
}
float fbm(vec2 uv, int cells, int layers, uint32_t seed, float decay=.51f) {
    float n = 0, amp = 1;
    for (int i=0; i<layers; ++i) {
        n += amp * noise(uv * float(cells), cells, seed+i);
        cells *= 2;
        amp *= decay;
    }
    return n;
}
float mound(vec2 p, vec2 center, vec2 radius) {
    vec2 r = (p-center)/radius;
    return expf(-dot(r,r));
}

float landscape(vec2 p, uint32_t seed) {
    vec2 uv = p/float(Terrain::extent);
    float h = fbm(uv, 4, 7, seed);
    float r = fbm(uv, 16, 5, seed+22);
    float ridge = 1.f - glm::abs(fbm(uv + vec2(.011f,.023f)*r, 8, 6, seed+48));
    float interior = 10.f*h + r*6.f - 7.f;
    float highlands = glm::smoothstep(260.f, 890.f, glm::length(p));
    float hills = interior + highlands * (32.f*h + 57.f*ridge + 14.f*r + 29.f);
    float grit = .46f*fbm(uv, 128, 5, seed+9) + .11f*fbm(uv, 512, 3, seed+11);
    hills += grit * (2.f+highlands*3.f);

    // An apron, a shallow saddle, then a drop into the cloud basin. Keep the
    // horizon at the traveller's feet clear from the starting point.
    vec2 distanceFromRidge = (p-vec2(0,23)) / vec2(87,57);
    float blend = glm::smoothstep(.58f, 1.24f, glm::length(distanceFromRidge));
    float apron = 1.47f * glm::smoothstep(-2.f, 39.f, p.y)
                + 1.15f * mound(p, {5.4f,17}, {4.7f,6})
                + .65f * mound(p, {-10,23}, {6,9})
                - .48f * mound(p, {0,13}, {12,5})
                + .16f * mound(p, {-4,8}, {2,3})
                + .36f * sinf(p.x*.17f)*sinf(.12f*p.y);
    apron += grit * (.34f+.55f*glm::smoothstep(3.f,18.f,std::abs(p.x)));
    apron-=.46f*mound(p,{-5.f,43.f},{4.f,22.f});
    apron+=.17f*mound(p,{-.52f,38.4f},{1.6f,1.7f});
    float lookout=1.f-glm::smoothstep(.19f,1.f,glm::length((p-vec2(-14.4f,120))/vec2(23,31)));
    float lip=.12f*mound(p,{-14.f,117.f},{4.f,2.f});
    return glm::mix(glm::mix(apron,hills,blend),.85f+.18f*grit+lip,lookout);
}

template<class T> float sample(vec2 p, int size, T read) {
    int x = int(floorf(p.x)), y = int(floorf(p.y));
    auto point = [=](int a, int b) {
        return read((a & (size-1)) + (b & (size-1))*size);
    };
    return glm::mix(glm::mix(point(x,y),point(x+1,y),p.x-x),
                    glm::mix(point(x,y+1),point(x+1,y+1),p.x-x), p.y-y);
}

float cloud(vec3 p, int n, uint32_t seed) {
    glm::ivec3 cell(glm::floor(p));
    vec3 f = glm::fract(p);
    f = f*f*(3.f-2.f*f);
    auto slice = [&](int z) {
        auto v = [&](int x, int y) {
            return random01(key((cell.x+x)&(n-1), (cell.y+y)&(n-1),
                                seed ^ (uint32_t((cell.z+z)&(n-1)) * 0x81201c97u)));
        };
        return glm::mix(glm::mix(v(0,0), v(1,0), f.x), glm::mix(v(0,1),v(1,1),f.x), f.y);
    };
    return glm::mix(slice(0), slice(1), f.z);
}
} // namespace

float Terrain::Island::height(vec2 p) const {
    vec2 q=(p-origin)/pitch;
    if(q.x<0 || q.y<0 || q.x>=width-1 || q.y>=depth-1) return 0;
    int index=int(q.y)*width+int(q.x);
    vec2 f=glm::fract(q);
    float a=heights[index], b=heights[index+1];
    float c=heights[index+width], d=heights[index+width+1];
    return f.x+f.y<=1.f ? a+(b-a)*f.x+(c-a)*f.y : d+(c-d)*(1-f.x)+(b-d)*(1-f.y);
}
float Terrain::baseHeight(vec2 p) const {
    if(elevation.empty()) {
        float top=0.f;
        for(auto& island:islands) top=std::max(top,island.height(p));
        return top;
    }
    return sample(p/spacing,extent,[this](int i) { return elevation[i]; });
}
float Terrain::height(vec2 p) const {
    if(relief.data.empty()) return baseHeight(p);
    float fine = sample(p * (tile/tileMeters),tile,[this](int i){ return float(relief.data[i] & 255); });
    return baseHeight(p) + (fine * (1.f/255.f)-.5f)*.38f;
}
float Terrain::cover(vec2 p) const {
    if(relief.data.empty()) return 0.f;
    return sample(p * (tile/tileMeters),tile,[this](int i){ return float((relief.data[i]>>8) & 255); })/255.f;
}

Terrain makeTerrain(uint32_t seed) {
    Terrain t;
    int n = Terrain::extent;
    t.elevation.resize(n*n);
    rows(n,[&](int y){
        for (int x=0; x<n; ++x) {
            vec2 p(x < n/2 ? x : x-n, y < n/2 ? y : y-n);
            t.elevation[y*n+x] = landscape(p * Terrain::spacing, seed);
        }
    });
    n = Terrain::tile;
    t.relief = Texels(n,n);
    rows(n,[&](int y) {
        for (int x=0; x<n; ++x) {
            vec2 uv = vec2(x,y)/float(n);
            float a = fbm(uv,8,6,seed+20,.59f);
            float b = fbm(uv,16,5,seed+67,.63f);
            vec2 q = uv + vec2(a,b)*.012f;
            float cleft = 1.f - glm::abs(fbm(q,32,5,seed+86,.57f));
            float low = fbm(q,4,5,seed+541);
            float rock = .5f + a*.23f + .13f * b + .24f * (cleft-.5f);
            float cover = .54f + .19f*low + .24f*fbm(q,16,6,seed+100,.63f) - .095f*a;
            t.relief.at(x,y) = glm::packUnorm4x8(vec4(rock,cover,.5f+b*.35f,.5f+low*.3f));
        }
    });
    return t;
}

Terrain makeVesperTerrain(uint32_t seed) {
    Terrain t;
    constexpr int n=Terrain::extent;
    t.elevation.resize(n*n);
    rows(n,[&](int y){
        for(int x=0;x<n;++x){
            vec2 p(x<n/2?x:x-n,y<n/2?y:y-n);
            vec2 q=p/float(n);
            // Sand carried down the axis builds long, low dunes. The
            // darker, stonier ground of the procession breaks through.
            float warp=fbm(q,16,5,seed+20,.52f);
            float mass=fbm(q+vec2(.014f,.004f)*warp,8,6,seed,.54f);
            float stripe=fbm(q*vec2(1.f,4.f)+warp*.006f,32,5,seed+75,.56f);
            float grit=fbm(q,128,5,seed+187,.67f);
            float dunes=6.f*mass+1.33f*stripe+.51f*grit-2.f;
            float spine=p.x-.54f*(p.y-104.f);
            float ridge=1.f-glm::smoothstep(20.f,98.f,std::abs(spine+6.f*warp));
            dunes+=ridge*8.6f*glm::smoothstep(10.f,125.f,p.y)*(1.f-glm::smoothstep(476.f,765.f,p.y));
            float s=p.y;
            float xline=p.x-.22f*std::max(0.f,s-50.f);
            float shelf=1.f-glm::smoothstep(13.f,49.f,xline+5.f+3.f*warp);
            // A cut bank with tongues of loose sand slumping at the foot.
            // The shallower end at the right runs out onto the salt flat.
            float lip=s+.17f*p.x+.52f*grit+.44f*stripe+.29f*sinf(p.x*2.7f);
            float bank=glm::smoothstep(7.46f,9.63f,lip);
            float plateau=glm::smoothstep(6.f,16.f,s+.34f*p.x);
            float near=shelf*(glm::mix(plateau,bank,mound(p,{-5,9},{12,10}))+
                       1.65f*glm::smoothstep(11.f,29.f,s)+3.09f*glm::smoothstep(25.f,77.f,s));
            near+=.196f*mound(p,{-13,30},{8,10})+.02f*mound(p,{1,17},{4,3});
            near+=mound(p,{-4,9},{11,3})*(.097f*grit+.086f*stripe+.071f*bank+.12f*sinf(.4f*s+2.67f*p.x));
            near+=.29f*mound(p,{-9.7f,11},{4,3})-.32f*mound(p,{6.2f,9.3f},{4.5f,3.8f});
            near+=.092f*mound(p,{4.2f,6.6f},{3.1f,2.1f});
            float away=glm::smoothstep(0.f,12.f,glm::length(p));
            near+=away*(.17f*warp+.118f*grit+.151f*stripe+.054f*mass);
            near+=glm::smoothstep(26.f,69.f,std::abs(p.x))*(.54f*mass+.23f*stripe);
            near+=glm::smoothstep(62.f,132.f,s)*(1.f+.51f*grit+.76f*stripe);
            float range=glm::length((p-vec2(-9,55))/vec2(103,99));
            float salt=glm::smoothstep(14.f,58.f,p.x)*(1.f-glm::smoothstep(21.f,104.f,std::abs(s-12.f)));
            salt*=1.f-glm::smoothstep(110.f,292.f,p.x);
            float h=glm::mix(near,dunes,glm::smoothstep(.77f,1.49f,range));
            t.elevation[y*n+x]=glm::mix(h,-2.81f+.38f*stripe+.31f*mass+.067f*grit,salt);
        }
    });
    t.relief=Texels(Terrain::tile,Terrain::tile);
    rows(Terrain::tile,[&](int y){
        for(int x=0;x<Terrain::tile;++x) {
            vec2 q=vec2(x,y)/float(Terrain::tile);
            float stain=fbm(q,4,6,seed+97,.65f);
            float dust=fbm(q,16,5,seed+38,.59f);
            float scratch=fbm(q*vec2(1,2)+.003f*stain,32,4,seed+43,.66f);
            float patch=fbm(q+vec2(.027f,.009f)*dust,8,5,seed+17,.63f);
            vec2 shift=vec2(4,1)*vec2(q.x-q.y*.37f,q.y)+vec2(.055f,.036f)*scratch;
            float channels=fbm(shift,16,4,seed+64,.56f);
            float cut=glm::smoothstep(.2f,.81f,dust+.61f*patch);
            float height=.5f+.071f*dust+.042f*scratch+.04f*patch;
            height+=.174f*cut*channels+.031f*cut;
            t.relief.at(x,y)=glm::packUnorm4x8(vec4(height,.51f+.236f*patch,.49f+.213f*scratch,.5f+.27f*stain));
        }
    });
    return t;
}

Texels makeCloudMap(uint32_t seed,bool pairSlices) {
    constexpr int n=mobileGraphics ? CLOUD_SIDE : 128;
    Texels tex(n,n,n);
    rows(n,[&](int z){
        for (int y=0; y<n; ++y) for (int x=0; x<n; ++x) {
            vec3 p = vec3(x,y,z)/float(n);
            float a = cloud(p*4.f,4,seed), b = cloud(p*8.f,8,seed+17);
            float c = cloud(p*16.f,16,seed+31), d = cloud(p*32.f,32,seed+85);
            float e = cloud(p*64.f,64,seed+171);
            float density = .5f + (a-.5f)*.64f + (b-.5f)*.4f + (c-.5f)*.22f +
                            (d-.5f)*.13f + (e-.5f)*.08f;
            tex.at(x,y,z) = glm::packUnorm4x8(vec4(density, b*.42f+c*.33f+d*.17f+e*.08f, a,e));
        }
    });
    if constexpr(!mobileGraphics) return tex;

    // Keep the 3D field, but tile its slices in one cache-friendly 2D
    // image. The one-pixel gutters wrap XY independently of adjacent tiles.
    constexpr int pitch=CLOUD_SIDE+2;
    static_assert(CLOUD_SIDE%CLOUD_COLUMNS==0);
    Texels atlas(pitch*CLOUD_COLUMNS,pitch*(CLOUD_SIDE/CLOUD_COLUMNS));
    for(int z=0;z<n;++z) {
        int left=z%CLOUD_COLUMNS*pitch,top=z/CLOUD_COLUMNS*pitch;
        for(int y=0;y<pitch;++y) for(int x=0;x<pitch;++x) {
            int u=(x+n-1)%n,v=(y+n-1)%n;
            uint32_t value=tex.at(u,v,z);
            // The meadow only needs R and G. Store the next slice in BA
            // so one filtered read supplies all eight trilinear samples.
            if(pairSlices) value=(value&0xffffu)|(tex.at(u,v,(z+1)%n)<<16);
            atlas.at(left+x,top+y)=value;
        }
    }
    return atlas;
}

// A warped cellular stone, crevices and growing clumps. Bake gradient and
// cavity information once instead of evaluating noise in every fragment.
Texels makeRockMap(uint32_t seed) {
    constexpr int n=mobileGraphics ? 512 : 1024;
    Texels tex(n,n);
    std::vector<vec2> field(n*n);
    rows(n,[&](int y){
        for (int x=0; x<n; ++x) {
            vec2 p = vec2(x,y)/float(n);
            float a=fbm(p,8,7,seed,.61f), b=fbm(p,16,6,seed+29,.63f);
            float c=fbm(p,64,5,seed+45,.67f);
            vec2 q = p*16.f + vec2(a,b)*.43f;
            glm::ivec2 cell(glm::floor(q));
            float first=10.f, second=10.f;
            for(int j=-1;j<=1;++j) for(int i=-1;i<=1;++i) {
                int xx=cell.x+i, yy=cell.y+j;
                uint32_t k = key(xx&15,yy&15,seed);
                vec2 d = vec2(xx,yy) + vec2(random01(k),random01(k+637)) - q;
                float dist=dot(d,d);
                if (dist<first) { second=first; first=dist; }
                else second=glm::min(second,dist);
            }
            float gaps = glm::smoothstep(.0f,.115f,second-first);
            float coarse = fbm(p,4,6,seed+700,.68f);
            float slab = .32f + .21f*a + .09f*b + .065f*c + .16f*gaps + .085f*coarse;
            float clumps = .53f + .18f*b + .21f*c + .12f*coarse +
                           .14f*fbm(p,128,4,seed+176,.72f);
            field[y*n+x] = vec2(slab,clumps);
        }
    });
    rows(n,[&](int y){
        for(int x=0;x<n;++x) {
            auto h = [&](int i,int j) { return field[((y+j)&(n-1))*n+((x+i)&(n-1))].x; };
            vec2 gradient = vec2(h(-1,0)-h(1,0), h(0,-1)-h(0,1));
            gradient += .33f*vec2(h(-4,0)-h(4,0), h(0,-4)-h(0,4));
            tex.at(x,y) = glm::packUnorm4x8(vec4(gradient*2.7f+.5f,field[y*n+x]));
        }
    });
    return tex;
}

Texels makeStrata(uint32_t seed) {
    // A tile of rain-cut, fluted stone. Undercut the soft beds, leaving
    // patches where only the harder veins survive the passage of water.
    constexpr int n=1024;
    Texels tex(n,n);
    std::vector<vec2> field(n*n);
    rows(n,[&](int y) {
        for(int x=0;x<n;++x) {
            vec2 p=vec2(x,y)/float(n);
            float mass=fbm(p,4,7,seed,.57f);
            float water=noise(p*vec2(64,8),64,seed+11,8)+.57f*noise(p*vec2(128,16),128,seed+12,16);
            float chalk=fbm(p+vec2(.024f,.019f)*mass,16,6,seed+31,.72f);
            float worn=glm::smoothstep(-.4f,.55f,.5f*mass+.63f*chalk+.34f*water);
            vec2 q=p+vec2(.00067f*chalk+.00084f*mass,.024f*mass+.007f*chalk);
            float flutes=noise(q*vec2(128,4),128,seed+52,4)+
                         .71f*noise(q*vec2(256,8),256,seed+53,8)+
                         .56f*noise(q*vec2(512,32),512,seed+54,32);
            float layers=fbm(q*vec2(1,4),8,4,seed+84,.57f);
            float seam=1.f-glm::smoothstep(.0f,.073f,std::abs(layers-.18f));
            float deep=glm::smoothstep(-1.04f,-.21f,layers-.34f*chalk);
            float striae=.52f+mass*.073f+flutes*.154f+water*.092f;
            float pits=.31f+.163f*chalk+.12f*water+.18f*deep-.27f*seam;
            field[y*n+x]={glm::mix(pits,striae,worn*.83f),worn};
        }
    });
    rows(n,[&](int y){
        for(int x=0;x<n;++x) {
            auto h=[&](int a,int b){return field[((y+b)&(n-1))*n+((x+a)&(n-1))].x;};
            vec2 grad(h(-1,0)-h(1,0),h(0,-1)-h(0,1));
            grad+=.42f*vec2(h(-3,0)-h(3,0),h(0,-3)-h(0,3));
            tex.at(x,y)=glm::packUnorm4x8(vec4(.5f+grad*1.53f,field[y*n+x]));
        }
    });
    return tex;
}

Texels makeFissures(uint32_t seed) {
    // Break the stone along its bedding. Thick faults shed short, thinner
    // branches at an angle. Each cut has a deep core and two crumbling lips.
    constexpr int n=1024;
    Texels tex(n,n);
    std::vector<float> depth(n*n);
    Random rng{seed};
    auto index=[](int x,int y){return (x&(n-1))+n*(y&(n-1));};
    auto split=[&](auto&& self,vec2 p,float angle,float length,float width,int level)->void {
        float heading=angle,travel=0;
        while(travel<length) {
            float t=travel/length;
            heading=glm::mix(heading,angle,.27f)+rng.range(-.47f,.47f);
            float span=std::min(length-travel,rng.range(1.7f,9.3f)*(width+1.f));
            vec2 dir(cosf(heading),sinf(heading));
            float aperture=width*(.39f+.61f*sinf(t*tau*.5f))*rng.range(.65f,1.4f);
            float pressure=std::min(1.f,.37f+width*.3f)*rng.range(.64f,1.f);
            int reach=int(aperture*2.7f+1);
            for(float j=0;j<span;j+=.81f) {
                vec2 at=p+dir*j;
                for(int y=int(at.y)-reach;y<=int(at.y)+reach;++y)
                    for(int x=int(at.x)-reach;x<=int(at.x)+reach;++x) {
                        vec2 d=vec2(x,y)-at;
                        float radius=dot(d,d)/(aperture*aperture+.29f);
                        float core=1.f-glm::smoothstep(.0f,1.f,radius);
                        float lip=1.f-glm::smoothstep(.41f,6.8f,radius);
                        auto& h=depth[index(x,y)];
                        h=std::max(h,pressure*(.74f*core+.26f*lip));
                    }
            }
            p+=span*dir;
            travel+=span;
            if(level && rng.chance(.21f))
                self(self,p,heading+(rng.chance(.5f)?-1:1)*rng.range(.64f,1.4f),
                     length*rng.range(.09f,.47f),width*.54f,level-1);
        }
    };
    for(int i=0;i<164;++i) {
        vec2 p(rng.range(0,n),rng.range(0,n));
        float angle=rng.range(-.31f,.31f)+(i%3==0?1.57f:0.f);
        float size=square(rng.next());
        split(split,p,angle,9.f+288.f*size,.52f+2.56f*size,2);
    }
    rows(n,[&](int y){
        for(int x=0;x<n;++x) {
            auto cut=[&](int a,int b){return depth[index(x+a,y+b)];};
            vec2 grad(cut(1,0)-cut(-1,0),cut(0,1)-cut(0,-1));
            float stain=fbm(vec2(x,y)/float(n),8,6,seed+231,.58f);
            tex.at(x,y)=glm::packUnorm4x8(vec4(.5f+.81f*grad,cut(0,0),.5f+.31f*stain));
        }
    });
    return tex;
}

Texels makePanelMap(uint32_t seed) {
    constexpr int n=2048;
    Texels map(n,n);
    Random rng{seed};
    // Each channel holds a different scale of relief. Hairline seams and
    // ochre joints in the blue channel survive minification as pale flecks.
    auto rect = [&](int x,int y,int w,int h, float value, float emission=0.f) {
        uint32_t rgba=glm::packUnorm4x8(vec4(value,.5f,emission,1));
        for (int j=0; j<h; ++j) for(int i=0;i<w;++i)
            map.at((x+i)&(n-1),(y+j)&(n-1))=rgba;
    };
    for(int x=0; x<n;) {
        int w=std::min(n-x, 18+rng.index(168));
        int bottom=0, start=rng.index(n);
        float lane=rng.range(.36f,.61f);
        while(bottom<n) {
            int h = std::min(n-bottom,55+rng.index(495));
            int y = bottom+start;
            float shade=lane+rng.range(-.055f,.065f);
            rect(x,y,w,h,shade);
            rect(x,y,2,h,.125f);
            rect(x+2,y,1,h,.86f);
            rect(x,y,w,1,.18f);
            if(w>12 && h>22){
                if(rng.chance(.38f)) {
                    int u=x+3+rng.index(w-10);
                    rect(u,y,3,h,.16f);
                    rect(u+3,y,1,h,.62f);
                    if (rng.chance(.42f))
                        for(int i=10;i<h;i+=8+rng.index(70)) rect(u,y+i,2,4,.9f,.63f);
                }
                for(int i=0; i<w*h/2400; ++i) {
                    int u=x+3+rng.index(w-8), v=y+1+rng.index(h-6);
                    int dw=1+rng.index(std::min(12,x+w-u));
                    int dh=1+rng.index(std::min(48,y+h-v));
                    rect(u,v,dw,dh,rng.range(.16f,.65f));
                    rect(u,v+dh,dw,1,rng.range(.58f,.92f));
                }
            }
            bottom+=h;
        }
        x+=w;
    }
    for(int i=0; i<18000; ++i) {
        int x=rng.index(n), y=rng.index(n);
        int h=rng.chance(.96f) ? rng.index(42)+1 : rng.index(340)+1;
        rect(x,y,1,h,rng.range(.12f,.72f));
    }
    rows(n,[&](int y){
        for(int x=0;x<n;++x){
            vec2 uv=vec2(x,y)/float(n);
            float streaks = noise(uv*vec2(1024,16),1024,seed+21) * .22f
                          + noise(uv*vec2(256,16),256,seed+20) * .18f;
            float grain=random01(key(x,y,seed+2))-.5f;
            float wear = fbm(uv,32,6,seed+221,.67f);
            vec4 value=glm::unpackUnorm4x8(map.at(x,y));
            value.y=.5f+streaks+.1f*wear+.19f*grain;
            value.w=.5f+.28f*wear+.37f*grain;
            map.at(x,y)=glm::packUnorm4x8(value);
        }
    });
    return map;
}

// Plate wear, scored lines, dry pigment and a continuous wash. The same
// paper grain breaks up the water, the facades and the edge of the sky.
Texels makeEtching(uint32_t seed) {
    constexpr int n=1024;
    Texels map(n,n);
    rows(n,[&](int y){
        for(int x=0;x<n;++x) {
            vec2 uv=vec2(x,y)/float(n);
            float wash=fbm(uv,4,7,seed,.62f);
            float tooth=fbm(uv,64,5,seed+7,.74f);
            float grit=random01(key(x,y,seed+172));
            float scale=fbm(uv+vec2(.007f,.001f)*wash,16,6,seed+32,.7f);
            float dry=.16f*wash+.19f*tooth+.15f*scale+grit*.64f;
            float worn=.5f+.25f*scale+.085f*tooth;
            map.at(x,y)=glm::packUnorm4x8(vec4(worn,0,dry,.5f+wash*.27f));
        }
    });
    Random rng{seed+712};
    auto score=[&](vec2 p,vec2 d,float length,float bend,float strength) {
        vec2 side(-d.y,d.x);
        for(int i=0;i<length;++i) {
            float t=i/length;
            vec2 q=p+d*float(i)+side*(bend*t*(1.f-t)+rng.range(-.36f,.36f));
            auto& texel=map.at(int(floorf(q.x))&(n-1),int(floorf(q.y))&(n-1));
            float alpha=std::min(1.f,12.f*t*(1.f-t))*strength*rng.range(.54f,1.f);
            texel|=uint32_t(255*alpha)<<8;
        }
    };
    for(int i=0;i<96;++i) {
        float angle=rng.range(0,tau);
        vec2 d(cosf(angle),sinf(angle)), start(rng.range(0,n),rng.range(0,n));
        float length=rng.range(38,525), bend=rng.range(-120,120);
        int count=1+rng.index(8);
        for(int j=0;j<count;++j) {
            score(start,d,length*rng.range(.62f,1.3f),bend+rng.range(-9,9),rng.range(.12f,.86f));
            start+=d*rng.range(-30,30)+vec2(-d.y,d.x)*rng.range(1,6);
        }
    }
    return map;
}

// Generate a small atlas of different inflorescences. A stalk is curved in
// its own local space, with separate sunlit caps and recessed ochre centres.
// Transparent pixels are zero, so filtered samples are premultiplied.
Texels makeFlowers(uint32_t seed) {
    constexpr int n=256, variants=4;
    Texels tex(n*variants,n*variants);
    for(int id=0;id<variants*variants;++id){
        Random random{seed+hash(id)};
        int u=(id%variants)*n,v=(id/variants)*n;
        auto ellipse=[&](vec2 center,vec2 size,float angle,vec3 color) {
            float s=sinf(angle),c=cosf(angle),r=glm::max(size.x,size.y)+1.f;
            uint32_t rgba=glm::packUnorm4x8(vec4(color,1));
            for(int y=std::max(3,int(center.y-r)); y<=std::min(n-4,int(center.y+r)); ++y)
                for(int x=std::max(3,int(center.x-r)); x<=std::min(n-4,int(center.x+r)); ++x) {
                    vec2 p=vec2(x,y)-center;
                    vec2 t=vec2(p.x*c+p.y*s,p.y*c-p.x*s)/size;
                    if(dot(t,t)<1.f) tex.at(u+x,v+y)=rgba;
                }
        };
        int count=22+random.index(27);
        float extent=random.range(.65f,1.f);
        for(int i=0;i<count;++i) {
            float a=random.range(-1.f,1.f);
            vec2 tip(128.f+107.f*a,random.range(42.f,211.f)*(1.f-.52f*a*a)*extent+21.f);
            vec2 root(128.f+random.range(-72.f,72.f),4.f);
            float curve=random.range(-22.f,22.f);
            float value=random.range(.64f,1.31f);
            vec3 leaf=vec3(.183f,.193f,.061f)*value;
            for(int k=0;k<95;++k) {
                float f=float(k)/94.f;
                vec2 p=glm::mix(root,tip,f)+vec2(4.f*f*(1.f-f)*curve,0);
                ellipse(p,{1.14f,1.94f},0,leaf*(.61f+.53f*f));
                if(k==21 || k==46)
                    ellipse(p+vec2(1,4),{2.1f,9.f},random.range(-1.f,1.f),leaf*1.22f);
            }
            float radius=random.range(3.1f,9.f);
            auto burst=vec3(.92f,.785f,.043f)*value;
            ellipse(tip,{radius,radius*.68f},.12f,burst*.55f);
            for(int petal=0;petal<7;++petal) {
                float t=petal*tau/7;
                vec2 p=tip+vec2(cosf(t),sinf(t)*.77f)*(radius*.59f);
                ellipse(p,{radius*.6f,radius*.37f},t,burst*random.range(.86f,1.24f));
            }
            ellipse(tip,{radius*.42f,radius*.28f},0,burst*vec3(.88f,.58f,.39f));
            ellipse(tip+vec2(-.26f,.35f)*radius,{radius*.43f,radius*.17f},.16f,{1.f,.94f,.49f});
        }
    }
    return tex;
}
} // namespace worlds
