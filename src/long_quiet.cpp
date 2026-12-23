#include "geometry.hpp"

#include <algorithm>
#include <cmath>

namespace worlds {
namespace {
class Builder : public Geometry {
    void glint(vec3 p, float size=.22f, bool warm=false) {
        vec3 color=warm ? vec3(1.f,.49f,.135f) : vec3(1.f,.91f,.64f);
        mesh.sparks.push_back({p,size,color,rng.range(0,tau)});
    }
    void light(vec3 p, vec3 a, vec3 n, float w, float h, bool warm) {
        face(p-up*h*.5f-a*w*.5f,a*w,up*h,n,{Light,1,warm ? 1.f : 0.f});
        glint(p+n*.1f,.42f*glm::max(w,h),warm);
    }

    // Secondary structure at the foot of the shaft. Gaps between blades are
    // real, so the sky, distant piers and falling cables show through.
    void collar(const Box& column, int quality) {
        float floor=column.center.y-column.dimensions.y*.5f;
        vec3 origin=column.center;
        origin.y=floor;
        vec3 d=column.dimensions;
        vec3 a=column.right(), b=column.forward();
        for(int i=0;i<5;++i){
            float scale=(i==3 ? 1.06f : rng.range(.77f,.99f));
            float y=-(3.f+i*2.52f);
            float thick=(i==0 ? 2.4f : rng.range(.32f,.92f));
            box({origin+up*y,vec3(d.x*scale,thick,d.z*scale),column.angle},
                {Metal,rng.range(.73f,1.3f),rng.next()},true);
            for (int j=0;j<quality*6+5;++j) {
                float x=rng.range(-.51f,.51f)*d.x;
                float z=rng.range(-.52f,.52f)*d.z;
                float sx=rng.range(.08f,.36f)*d.x;
                float sz=rng.range(.2f,2.4f);
                if (rng.chance(.5f)) std::swap(sx,sz);
                vec3 p=origin+a*x+b*z+up*(y+rng.range(-.52f,.52f));
                vec3 delta=(sx>sz ? b : a)*-glm::min(sx,sz)*.54f;
                box({p,vec3(sx,rng.range(.06f,.31f),sz),column.angle},
                    {Metal,rng.range(.55f,1.85f),rng.next()});
                if(rng.chance(.18f)) glint(p+delta,rng.range(.055f,.19f),true);
            }
        }
        for(int side=0;side<4;++side) {
            vec3 tangent=side%2 ? b : a;
            vec3 normal=side%2 ? a : b;
            if(side>=2) normal*=-1.f;
            float w=side%2 ? d.z : d.x;
            float depth=side%2 ? d.x : d.z;
            for(int j=0;j<quality*4+2;++j) {
                float x=rng.range(-.59f,.59f);
                vec3 end=origin+tangent*(x*w) + normal*(depth*rng.range(.49f,.64f)) - up*rng.range(9.f,14.f);
                vec3 base=origin+tangent*((x*.56f+rng.range(-.05f,.05f))*w) +
                          normal*(depth*.303f) - up*rng.range(17.f,32.f);
                float width=rng.range(.044f,.122f);
                beam(base,end,width,width,{Cable,rng.range(.6f,1.3f)});
                beam(end,end-normal*(.43f*depth),.15f,.12f,{Metal,.76f,.61f});
            }
        }
    }

    // Maintenance decks, cable anchors and small service lights concentrate
    // around the break in the shaft. Thin catwalks bridge the exposed ends.
    void trim(const Box& column,int quality) {
        Random keep=rng;
        rng={hash(uint32_t(column.dimensions.y*713.f)+quality*4183u)};
        vec3 origin=column.center-up*column.dimensions.y*.5f;
        vec3 a=column.right(),b=column.forward();
        for(int side=0;side<4;++side){
            vec3 tangent=side%2 ? b : a;
            vec3 normal=(side%2 ? a : b)*(side>=2 ? 1.f : -1.f);
            float width=side%2 ? column.dimensions.z : column.dimensions.x;
            float depth=side%2 ? column.dimensions.x : column.dimensions.z;
            vec3 edge=origin+normal*(depth*.5f);
            auto plate=[&](vec3 p,float w,float h,float d,float shade) {
                block(p,tangent*w,up*h,normal*d,{Metal,shade,rng.next(),normal.x>0 ? .8f : .23f});
            };
            for(int i=0;i<quality*10+12;++i){
                float x=rng.range(-.51f,.51f)*width;
                float y=rng.range(-5.4f,5.6f);
                float proud=rng.range(.1f,3.8f);
                vec3 p=edge+tangent*x+up*y;
                float w=rng.range(1.4f,9.5f);
                plate(p-normal*.56f,w,rng.range(.11f,.43f),proud*2.f+1.12f,rng.range(.52f,1.43f));
                vec3 tip=p+normal*proud;
                if(rng.chance(.62f)) {
                    plate(tip+up*.48f,w,.053f,.07f,.76f);
                    for(int j=0;j<4;++j)
                        plate(tip+tangent*(w*(j/3.f-.5f))+up*.25f,.057f,.5f,.063f,.6f);
                }
                if(rng.chance(.61f)){
                    int count=1+rng.index(4);
                    bool warm=rng.chance(.73f);
                    for(int j=0;j<count;++j) {
                        vec3 v=tip+up*.092f+tangent*((j-count*.5f)*.38f)+normal*.067f;
                        light(v,tangent,normal,rng.range(.073f,.24f),.087f,warm);
                    }
                }
            }
            for(int i=0;i<quality*7+11;++i){
                float x=rng.range(-.5f,.5f)*width;
                float y=rng.range(-15.7f,-8.f);
                float length=rng.range(4.5f,17.1f);
                vec3 p=edge+tangent*x+up*y;
                vec3 inner=p-normal*(depth*.28f);
                float d=rng.range(1.f,4.35f);
                vec3 tip=p+normal*d;
                beam(inner,tip,.24f,rng.range(.06f,.34f),{Metal,.75f,rng.next()});
                plate(tip,tau*length*.097f,.17f,.42f,rng.range(.42f,1.33f));
                if(rng.chance(.65f)){
                    beam(tip,inner+tangent*length*.31f,.077f,.095f,{Cable,.8f});
                    beam(tip,inner-up*2.7f,.085f,.097f,{Cable,.74f});
                }
                if(rng.chance(.21f)) glint(tip+normal*.42f,.14f,true);
            }
            for(int i=0;i<quality*18;++i) {
                float y=rng.range(.03f,.96f)*column.dimensions.y;
                float x=rng.range(-.5f,.5f)*width;
                if(rng.chance(.4f)) x=width*(rng.chance(.5f) ? .5f : -.5f);
                vec3 p=edge+tangent*x+up*y;
                float h=rng.range(.075f,.47f),d=rng.range(.42f,2.52f);
                plate(p+normal*(d*.5f),rng.range(.11f,1.1f),h,d,rng.range(.5f,.91f));
                if(rng.chance(.31f)) glint(p+normal*(d+.074f),rng.range(.1f,.26f),rng.chance(.36f));
            }
        }
        mesh.finishBatch();
        rng=keep;
    }

    void facade(vec3 foot, float height, float width, vec3 axis,vec3 normal, int quality) {
        auto panel = [&](float x,float y,float inset,float w,float h,float depth,Finish f) {
            if (normal.x>0.f && f.kind==Metal) f.wind=.84f;
            block(foot+axis*x+up*y+normal*(inset-depth*.5f),axis*w,up*h,normal*depth,f);
        };
        bool west=quality==3 && normal.x<0 && normal.z<0;
        constexpr float bays[]={10.6f,2.4f,7.1f,10.4f,11.9f,3.8f,18.6f,4.7f};
        int bay=0;
        float x=-width*.5f;
        while(x<width*.5f-.03f) {
            float w=std::min(width*.5f-x,rng.range(2.4f,11.5f));
            if(west && bay<8) w=std::min(width*.5f-x,bays[bay]);
            float mid=x+w*.5f;
            float start=rng.range(-.95f,5.6f);
            float h=height-start;
            float outset=rng.range(.35f,2.95f);
            float shade=rng.range(.84f,1.15f);
            bool slot=rng.chance(.2f);
            if(west){
                slot=bay==1 || bay==3;
                outset=bay==0 ? 3.12f : 1.65f+.25f*(bay%3);
                shade=bay<2 ? 1.12f : .99f;
            }
            if(slot) {outset=.21f; shade*=.19f;}
            if(w>1.f) {
                float angle=atan2f(-axis.z,axis.x);
                world.collision.push_back({foot+axis*mid+up*(start+h*.5f)+normal*outset*.5f,
                                           {w,h,outset+.38f},angle});
            }
            float gap=glm::min(.21f,w*.09f);
            panel(mid,start+h*.5f,outset,w-gap,h,outset+.08f,{Metal,shade,rng.next()});
            if(w>1.3f && !slot) {
                panel(x+w-.25f,start+h*.5f,outset+.21f,.19f,h,.24f,{Metal,shade*1.28f,rng.next()});
            }
            int details=quality*2+1;
            for(int j=0;j<details && w>.3f;++j) {
                float u=x+rng.range(.07f,.93f)*w;
                float w1=rng.range(.052f,.58f);
                float bottom=j==0 ? rng.range(-2.2f,.25f) : rng.range(.04f, .8f)*height;
                float h1=std::min(height-bottom,rng.range(.08f,.82f)*height);
                float depth=rng.range(.09f,.47f);
                panel(u,bottom+.5f*h1,outset+depth,w1,h1,depth+.06f,
                     {Metal,rng.range(.42f,1.48f)*shade,rng.next()});
                if (rng.chance(.16f)) {
                    int count=1+rng.index(5);
                    float v=bottom+rng.range(.08f,.89f)*h1;
                    for (int k=0;k<count;++k)
                        light(foot+axis*u+up*(v+.78f*k)+normal*(outset+depth+.04f),
                              axis,normal,.22f,.44f,rng.chance(.17f));
                }
            }
            for(int k=0;k<quality+1;++k) {
                float v=rng.range(.15f,8.f);
                float w1=rng.range(.56f,4.7f);
                float d=rng.range(.5f,2.2f);
                panel(mid,v,outset+d,w1,rng.range(.16f,.69f),d+.4f,{Metal,rng.range(.61f,1.33f),rng.next()});
                if(rng.chance(.4f))
                    glint(foot+axis*mid+up*v+normal*(outset+d+.035f),rng.range(.08f,.29f),rng.chance(.6f));
            }
            if(west && bay==5) {
                Random keep=rng;
                for(int j=0;j<29;++j){
                    float y=11.f+8.41f*j+rng.range(-3.f,3.f);
                    vec3 p=foot+axis*mid+up*y+normal*(outset+.4f);
                    panel(mid,y,outset+.36f,1.18f,rng.range(.84f,4.8f),.52f,{Metal,.36f,rng.next()});
                    if (rng.chance(.61f)) {
                        int count=2+rng.index(7);
                        for (int k=0;k<count;++k)
                            light(p+up*(float(k/2)*.49f)+axis*(.42f*(k%2)),axis,normal,.28f,.235f,rng.chance(.08f));
                    }
                }
                rng=keep;
            }
            x+=w;
            ++bay;
        }
    }
    void tower(vec2 center, float bottom, float top, vec2 size, float angle, int detail) {
        Box b{horizontal(center)+up*(.5f*(top+bottom)),vec3(size.x,top-bottom,size.y),angle};
        vec3 a=b.right(), f=b.forward();
        vec3 foot=horizontal(center)+up*bottom;
        world.resonators.push_back(foot);
        box(b,{Metal,.31f,rng.next()},true);
        vec3 axis=a, n=-f;
        for(int side=0;side<4;++side) {
            float width=side%2 ? size.y : size.x;
            float depth=side%2 ? size.x : size.y;
            facade(foot+n*(.5f*depth-.054f),top-bottom,width,axis,n,detail);
            vec3 last=n;
            n=axis;
            axis=-last;
        }
        mesh.finishBatch();
        trim(b,detail);
        collar(b,detail);
        float end=bottom-7.f;
        box({horizontal(center)+up*((end-45.f)*.5f),vec3(size.x*.57f,45.f+end,size.y*.63f),angle},
            {Metal,.83f,rng.next()},true);
        for(int i=0;i<22+detail*10;++i) {
            vec3 p=foot+a*rng.range(-.29f,.29f)*size.x+f*rng.range(-.32f,.32f)*size.y;
            vec3 d(rng.range(.32f,3.8f),bottom+32.f,rng.range(.27f,3.8f));
            box({p-up*d.y*.5f,d,angle},{Metal,rng.range(.57f,1.25f),rng.next()});
        }
        mesh.finishBatch();
    }

    void canopy(vec2 farCorner, vec2 size,float altitude,float angle) {
        Box roof{{0,altitude+14,0},vec3(size.x,28,size.y),angle};
        vec3 a=roof.right(),f=roof.forward();
        roof.center+=horizontal(farCorner)-a*.5f*size.x-f*.5f*size.y;
        box(roof,{Underside,.86f,.2f},true);
        for(int i=0;i<950;++i){
            vec3 p=roof.world(vec3(rng.range(-.5f,.5f)*size.x,-14.5f,rng.range(-.5f,.5f)*size.y));
            vec3 d(rng.range(2.f,44.f),rng.range(1.3f,4.8f),rng.range(1.f,16.f));
            box({p,d,angle},{Underside,rng.range(.62f,1.4f),rng.next()});
            if(rng.chance(.32f)) {
                int count=rng.chance(.24f) ? 2+rng.index(5) : 1;
                for(int j=0;j<count;++j)
                    glint(p+a*(1.4f*j)-up*(d.y*.5f+.2f),rng.range(.21f,.61f),rng.chance(.3f));
            }
        }
        mesh.finishBatch();

        city(roof);
        ribs(roof);
    }

    // The top deck is laid out around a straight avenue, so it can also be
    // crossed on foot. Service buildings cluster up against its flanks.
    void city(const Box& roof) {
        const vec3 a=roof.right(), b=roof.forward();
        auto level=[&](float x,float z){return roof.world({x,14.f,z});};
        float angle=roof.angle;
        for(float side : {-1.f,1.f}) {
            for(int j=0;j<5;++j) {
                for(int i=-8;i<=8;++i) {
                    if(rng.chance(.12f)) continue;
                    float x=48.f*i+rng.range(-5.f,5.f);
                    float z=side*(59.f+45.f*j+rng.range(-6.f,6.f));
                    if(std::abs(x)<80.f && j==0) continue;
                    float w=rng.range(14.f,44.f), d=rng.range(9.f,36.f);
                    float rise=5.f+square(rng.next())*rng.range(38.f,128.f);
                    if(j==0 || x>285.f) rise*=.66f;
                    vec3 origin=level(x,z);
                    box({origin+up*(rise*.5f),{w,rise,d},angle},{Metal,rng.range(.71f,1.26f),rng.next()},true);
                    // Thin recessed galleries and one raised side wall.
                    float sideWidth=rng.range(1.3f,4.7f);
                    vec3 rib=origin+a*((w-sideWidth)*.5f);
                    float h=rise+rng.range(1.f,9.f);
                    box({rib+up*(h*.5f),{sideWidth,h,d+.97f},angle},{Metal,.74f,rng.next()},true);
                    for(int k=0;k<6;++k) {
                        float y=rise*(1.f-.028f*k);
                        float flange=rng.range(.57f,2.1f);
                        box({origin+up*y,{w+flange,.24f,d+flange},angle},{Metal,rng.range(.54f,1.37f),rng.next()});
                    }
                    vec3 edge=origin+a*(w*.5f+.21f)+up*rise*.84f;
                    for(int k=0;k<4;++k)
                        if(rng.chance(.55f)) light(edge+b*((k-1.5f)*1.6f),b,a,.98f,.15f,true);
                    for(int k=0;k<5;++k){
                        float ht=rise+rng.range(-2.f,8.f);
                        vec3 p=origin+a*(w*rng.range(-.39f,.39f))+b*(d*rng.range(-.4f,.4f));
                        box({p+up*(ht*.5f),vec3(w*.11f,ht,d*.13f),angle},{Metal,rng.range(.48f,1.1f),rng.next()});
                    }
                    if(rng.chance(.62f)) {
                        int spines=1+rng.index(4);
                        for(int k=0;k<spines;++k) {
                            vec3 p=rib+b*(d*rng.range(-.4f,.4f));
                            float height=rng.range(3.f,38.f);
                            box({p+up*(h+height*.5f),vec3(.18f,height,.18f),angle},{Metal,.95f,rng.next()});
                            if(k==0) glint(p+up*(h+height),.34f,true);
                        }
                    }
                }
                mesh.finishBatch();
            }
            // Guide rails disappear below the gate.
            for(int j=-10;j<=10;++j) {
                vec3 p=level(40.9f*j,side*19.f);
                box({p+up*.455f,{40.f,.91f,2.f},angle},{Metal,.62f,rng.next()},true);
                box({p+up*.938f,{39.5f,.074f,.17f},angle},{Brass,.97f});
                for(int i=0;i<3;++i) {
                    vec3 q=p+a*(13.4f*(i-1));
                    box({q+up*1.1f,vec3(.42f,2.2f,.42f),angle},{Metal,.95f,rng.next()});
                    glint(q+up*2.35f,.254f,true);
                }
            }
        }
        mesh.finishBatch();

        // A series of deep, nested arches framing a single suspended needle.
        vec3 origin=level(-23,0);
        world.resonators.push_back(origin+up*67.f);
        for(int i=-3;i<=3;++i) {
            float inset=std::abs(i)*4.7f;
            float radius=39.f+inset, height=134.f+inset*1.65f;
            vec3 c=origin+a*(float(i)*7.f);
            for(float side : {-1.f,1.f}) {
                vec3 p=c+b*(side*radius);
                box({p+up*(height*.5f),{5.82f,height,9.3f},angle},{Metal,1.f,rng.next()},true);
                for(int j=0;j<5;++j) {
                    float reach=height+rng.range(6.f,34.f);
                    vec3 blade=p+b*((3.85f-j*1.64f)*side);
                    box({blade+up*(reach*.5f),{6.5f,reach,.53f},angle},{Metal,.81f,rng.next()});
                    if(j==0) glint(blade+up*reach,.38f);
                }
                vec3 q=p-b*(side*4.74f);
                box({q+up*(height*.5f),{.36f,height,.16f},angle},{Brass,1.18f});
                for(int j=0;j<6;++j) glint(q+up*(j*17.f+7.f),.24f,true);
                if(i==3) {
                    for(int k=0;k<9;++k) {
                        vec3 anchor=level(77.f+k*7.f,side*(36.f+3.f*k));
                        beam(p+up*(height-4.f*k),anchor,.28f,.28f,{Cable,.86f});
                    }
                }
            }
            box({c+up*height,vec3(5.82f,5.f,2*radius+8.f),angle},{Metal,.71f,rng.next()},true);
        }
        box({origin+up*104.f,{5.f,76.f,5.f},angle},{Brass,.86f},true);
        for(int i=0;i<30;++i) {
            float y=66.f+2.f*i;
            float size=5.1f+2.7f*sinf(i*.19f)+rng.next()*1.7f;
            box({origin+up*y,{size,.52f,size},angle},{Metal,.93f,rng.next()});
        }
        glint(origin+up*65.f,1.37f,true);
        for(int i=0;i<18;++i) glint(origin+up*(3.f+3.46f*i),rng.range(.1f,.26f),true);
        mesh.finishBatch();
    }

    void ribs(const Box& roof) {
        // Kilometre-scale coffers carry the thin bright lines on the ceiling.
        vec3 a=roof.right(),b=roof.forward();
        for(int i=-42;i<43;++i) {
            float x=i*10.15f;
            vec3 p=roof.world({x,-15.86f,0});
            float h=i%5==0 ? 2.85f : .45f;
            box({p,{i%5==0 ? 1.53f : .36f,h,roof.dimensions.z},roof.angle},{Underside,.36f,rng.next()});
            box({p+a*.79f-up*(h*.51f),{.12f,.09f,roof.dimensions.z},roof.angle},{Brass,.49f});
            for(int j=0;j<14;++j) {
                float z=rng.range(-.49f,.49f)*roof.dimensions.z;
                vec3 q=p+b*z-up*h*.63f;
                box({q,{rng.range(.28f,2.9f),.36f,rng.range(.77f,12.f)},roof.angle},{Underside,rng.range(.42f,1.66f),rng.next()});
                if(rng.chance(.57f)) glint(q-up*.33f,rng.range(.21f,.54f),rng.chance(.2f));
            }
        }
        for(int i=-23;i<=23;++i) {
            vec3 p=roof.world({0,-15.9f,i*12.f});
            box({p,{roof.dimensions.x,.6f,.46f},roof.angle},{Underside,.45f,rng.next()});
        }
        // Split mechanical lip along each edge.
        for(int i=0;i<4;++i) {
            float side=i<2 ? 1.f : -1.f;
            vec3 tangent=i%2 ? b : a, normal=(i%2 ? a : b)*side;
            float width=i%2 ? roof.dimensions.z : roof.dimensions.x;
            float depth=i%2 ? roof.dimensions.x : roof.dimensions.z;
            vec3 start=roof.center+normal*(depth*.5f)-tangent*width*.5f;
            for(float x=0;x<width;) {
                float w=rng.range(1.7f,9.1f);
                float y=rng.range(-14.f,3.f);
                float proud=rng.range(.8f,5.4f);
                vec3 p=start+tangent*(x+w*.5f)+up*y;
                block(p,tangent*(w-.2f),up*rng.range(1.5f,12.f),normal*proud,{Metal,.86f,rng.next()});
                if(rng.chance(.29f)) glint(p+normal*(proud*.5f+.13f),.37f,true);
                x+=w;
            }
        }
        mesh.finishBatch();
    }

    void spires(vec2 pos,float h,float w,float angle,int count) {
        Box main{horizontal(pos),{},angle};
        for(int i=0;i<count;++i) {
            vec3 p=main.world({rng.range(-w,w),0,rng.range(-.46f,.46f)*w});
            float rise=h*rng.range(.62f,1.03f);
            vec3 d(w*rng.range(.12f,.56f),rise+40.f,w*rng.range(.25f,.6f));
            box({p+up*(rise-.5f*d.y),d,angle},{Metal,rng.range(.65f,1.1f),rng.next()},true);
            if(rng.chance(.45f)) {
                float tip=rng.range(1.f,8.f);
                box({p+up*(rise+tip*.5f),vec3(.22f,tip,.22f),angle},{Brass,.86f});
                glint(p+up*(rise+tip),.17f,true);
            }
        }
        mesh.finishBatch();
    }
    void boulder(vec3 p, vec3 dims, float yaw) {
        constexpr int edges=7;
        float shade=rng.range(.57f,1.06f);
        uint32_t start=uint32_t(mesh.vertices.size());
        for(int ring=0;ring<3;++ring) for(int j=0;j<edges;++j){
            float alpha=tau*(j+.16f*ring)/edges+yaw;
            float y=ring==0 ? -.66f : (ring==1 ? .35f : .85f);
            float radius=(ring==0 ? 1.f : ring==1 ? .9f : .5f) * rng.range(.72f,1.22f);
            vec3 v(sinf(alpha)*radius,y+rng.range(-.22f,.22f),cosf(alpha)*radius);
            point(p+v*dims,glm::normalize(v/dims),{}, {Rock,shade,rng.next()});
            if(ring>0){
                uint32_t a=start+edges*(ring-1)+j, b=start+edges*(ring-1)+(j+1)%edges;
                mesh.indices.insert(mesh.indices.end(),{a,b,b+edges,a,b+edges,a+edges});
            }
        }
        uint32_t tip=point(p+up*dims.y,up,{}, {Rock,shade,.5f});
        for(int j=0;j<edges;++j)
            mesh.indices.insert(mesh.indices.end(),{tip,start+edges*2+j,start+edges*2+(j+1)%edges});
    }
    void outcrops() {
        for(int i=0;i<170;++i) {
            float r=i<64 ? rng.range(4.f,47.f) : rng.range(30.f,330.f);
            float angle=rng.range(-1.3f,1.3f);
            if(i>=64) angle=rng.next()*tau;
            vec2 mid=vec2(sinf(angle),cosf(angle))*r;
            float height=rng.range(.045f,.48f)*(i<64 ? .39f : 2.8f);
            if (i==0) { mid={6.6f,16}; height=.42f; }
            int fragments=mobileGraphics ? (i<64 ? 10 : 4) : 20;
            for(int j=0;j<fragments;++j) {
                vec2 p=mid+vec2(rng.range(-5.f,5.f),rng.range(-2.f,2.f))*height;
                if(std::abs(p.x)<.17f*p.y && p.y>0 && p.y<55) continue;
                float h=height*rng.range(.13f,1.17f);
                if (p.y>25.f && p.y<55.f && std::abs(p.x)<12.f) h*=.28f;
                vec3 v=world.ground.surface(p)-up*.32f*h;
                boulder(v,vec3(rng.range(.95f,2.5f),1,rng.range(.7f,2.2f))*h,rng.range(0,tau));
            }
            mesh.finishBatch();
        }
    }

    void scree(){
        for(int i=0;i<72;++i){
            vec2 patch(rng.range(-10.f,10.f),rng.range(5.f,24.f));
            float size=rng.range(.047f,.23f);
            if(i%3==0) patch={rng.range(3.f,6.1f),rng.range(12.f,18.f)};
            if(std::abs(patch.x)<1.9f) size*=.51f;
            for(int j=0;j<(mobileGraphics?6:12);++j) {
                vec2 p=patch+vec2(rng.range(-1.6f,1.6f),rng.range(-.45f,.45f));
                float h=size*rng.range(.23f,1.f);
                vec3 v=world.ground.surface(p)-up*.54f*h;
                boulder(v,vec3(rng.range(1.05f,2.1f),1,rng.range(.5f,1.3f))*h,rng.range(0,tau));
            }
        }
        mesh.finishBatch();
    }

    void motes() {
        // Negative radius marks drifting pollen rather than a fixed lamp.
        for(int i=0;i<2304;++i){
            vec3 p(rng.range(-68.f,68.f),rng.range(-68.f,68.f),rng.range(-68.f,68.f));
            float r=.009f+.044f*square(rng.next());
            vec3 c=rng.chance(.18f) ? vec3(1,.48f,.16f) : vec3(.99f,.941f,.731f);
            mesh.sparks.push_back({p,-r,c,rng.range(0,tau)});
        }
    }

public:
    Builder(World& w,uint32_t seed):Geometry(w,seed) {}
    void build() {
        mesh.vertices.reserve(600000);
        mesh.indices.reserve(1200000);
        canopy({69,667},{880,568},385,-.78f);
        rng=Random{world.seed+30588};
        tower({-29.8f,281},53,385,{68.5f,47},.68f,3);
        tower({66,508},159,385,{38,62},.63f,2);
        tower({-260,180},91,385,{49,36},.46f,2);
        tower({211,220},113,385,{48,66},-.49f,2);
        tower({-201,-65},53,385,{66,41},.52f,1);
        tower({37,-47},82,385,{25,27},-.14f,1);
        spires({125,422},41,11,.12f,12);
        spires({-175,538},78,24,.42f,16);
        spires({-396,550},167,57,.41f,17);
        spires({444,545},119,63,.07f,16);
        spires({-393,172},119,45,.29f,13);
        spires({166,-255},114,45,.47f,15);
        spires({-232,-333},185,25,.16f,13);
        spires({-256,-501},237,74,.15f,21);
        spires({350,62},42,11,.04f,8);

        rng=Random{world.seed+12861};
        outcrops();
        scree();
        motes();
        placeTraveller(world,{-.52f,38.4f},-.22f);
        placeTraveller(world,{-14.4f,120.f},-.45f);
        placeTraveller(world,{40,-7},1.42f);
        placeTraveller(world,{-101,129},.37f);
        world.views={
            {"The threshold", {0,0,0},0,18.1f,false},
            {"The pilgrim", {-3.2f,0,34.f},13.f,10.f,false},
            {"Suspension", {-101,65,194},32.f,6.f,true},
            {"The choir", {-212,134,442},137.f,0.f,true},
            {"Above the vault", {225,492,419},-134.7f,-3.5f,true}
        };
    }
};
} // namespace

void buildLongQuiet(World& world, uint32_t seed) {
    world.ground=makeTerrain(seed);
    Builder(world,seed).build();
}
} // namespace worlds
