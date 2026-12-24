#include "geometry.hpp"

#include <algorithm>
#include <cmath>

namespace worlds {
namespace {
// The south corner of the relay is the origin of its structural grid. U
// recedes towards the sunlit flank, V along the dark bank of lift shafts.
constexpr vec3 corner(-1.6f,0,96);
constexpr float bearing=-.813f;
constexpr float gallery=16.2f;
constexpr vec3 east(1,0,0),north(0,0,1);

class Relay : public Geometry {
    const vec3 u=Box{{},{},bearing}.right(),v=Box{{},{},bearing}.forward();

    vec3 at(float x,float y,float z) const { return corner+x*u+y*up+z*v; }
    Finish paint(Material kind,float shade=1.f,float tone=0.f) {
        return {kind,shade,rng.next(),tone};
    }
    void part(float x,float y,float z,float w,float h,float d,Finish f,bool solid=false) {
        box({at(x,y,z),{w,h,d},bearing},f,solid);
    }
    void spark(vec3 point,float size,float warmth=1.f,float power=1.f) {
        vec3 color=glm::mix(vec3(1,.018f,.16f),vec3(1,.52f,.21f),warmth);
        mesh.sparks.push_back({point,size,color*power,rng.range(0,tau)});
    }
    void wire(vec3 a,vec3 b,float sag,float thickness,Finish f,int n=12) {
        vec3 last=a;
        for(int i=1;i<=n;++i) {
            float t=float(i)/n;
            vec3 p=glm::mix(a,b,t)-up*(4*t*(1-t)*sag);
            beam(last,p,thickness,thickness,f);
            last=p;
        }
    }
    // Extrude a circular sector, including the cut ends. Angle zero is a.
    void arc(vec3 center,vec3 a,vec3 b,float r,float width,float height,
             float start,float sweep,Finish f,bool solid=false) {
        float inner=r-width*.5f,outer=r+width*.5f;
        int n=std::max(3,int(std::ceil(std::abs(sweep)*std::max(8.f,r*1.6f))));
        vec3 axis=normalize(cross(a,b)),lift=axis*height;
        auto radial=[&](float t){ return a*cosf(t)+b*sinf(t); };
        vec3 o=center-lift*.5f;
        for(int j=0;j<n;++j) {
            float t=start+sweep*j/n;
            vec3 x=radial(t),y=radial(t+sweep/n),normal=normalize(x+y);
            vec3 dir=y-x;
            face(o+x*outer,dir*outer,lift,normal,f,{j*glm::length(dir)*outer,0});
            face(o+x*inner,dir*inner,lift,-normal,f,{j*glm::length(dir)*inner,0});
            for(int side=0;side<2;++side) {
                vec3 p=o+float(side)*lift,norm=side ? axis : -axis;
                float lo=t*r,hi=(t+sweep/n)*r;
                auto idx=point(p+x*inner,norm,{lo,0},f);
                point(p+x*outer,norm,{lo,width},f);
                point(p+y*outer,norm,{hi,width},f);
                point(p+y*inner,norm,{hi,0},f);
                mesh.indices.insert(mesh.indices.end(),{idx,idx+1,idx+2,idx,idx+2,idx+3});
            }
            if(j==0) face(o+x*inner,x*width,lift,-normalize(dir),f);
            if(j==n-1) face(o+y*inner,y*width,lift,normalize(dir),f);
            if(solid) {
                vec3 tangent=normalize(dir);
                world.collision.push_back({center+(x+y)*(.5f*r),{glm::length(dir)*outer,height,width},
                                           atan2f(-tangent.z,tangent.x)});
            }
        }
    }
    void railing(vec3 a,vec3 b,float h,float warmth,bool lit=true) {
        int count=int(ceilf(glm::distance(a,b)/2.45f));
        Finish rail=paint(Copper,.68f);
        beam(a+up*h,b+up*h,.071f,.063f,rail);
        beam(a+up*(h*.35f),b+up*(h*.35f),.038f,.032f,paint(Charcoal));
        if(lit) beam(a+up*(h+.034f),b+up*(h+.034f),.04f,.011f,paint(Signal,.83f,warmth));
        for(int i=0;i<=count;++i) {
            vec3 p=glm::mix(a,b,float(i)/count);
            beam(p,p+up*h,.063f,.056f,rail);
        }
        if(a.y==b.y) {
            vec3 d=b-a;
            world.collision.push_back({(a+b+up*h)*.5f,{glm::length(d),h,.066f},atan2f(-d.z,d.x)});
        }
    }
    void aerial(vec3 p,float h,float r,int quality=1) {
        Finish f=paint(Charcoal,.91f);
        beam(p,p+up*h,r,r,f);
        beam(p,p+up*(h*.28f),r*2.7f,r*2.7f,f);
        for(int i=0;i<quality;++i) {
            vec3 base=p+up*(rng.range(.31f,.78f)*h);
            vec3 axis=rng.chance(.5f)?u:v;
            float w=r*rng.range(5.f,19.f);
            beam(base-axis*w,base+axis*w,r,r,f);
            if(rng.chance(.59f)) {
                vec3 end=base+axis*w;
                beam(end,end+up*(h*.19f),r*.41f,r*.41f,paint(Copper));
                wire(end,base-up*(h*.18f),.33f,r*.14f,f,5);
            }
        }
        if(rng.chance(.52f)) {
            beam(p+up*(h-r*2),p+up*h,r*1.2f,r*1.2f,paint(Signal,1,.24f));
            spark(p+up*h,r*2.1f,.19f,.8f);
        }
    }

    // Deep piers leave a full-height slot for the relay spindle. Each
    // shaft has its own vertical rhythm of fins, gaps and inspection doors.
    void shaft(float x,float z,float w,float d,float base,float top,Material mat,float value) {
        float h=top-base;
        vec3 p=at(x,base,z);
        part(x,base+h*.5f,z,w,h,d,paint(mat,value),true);
        for(int side=0;side<4;++side) {
            vec3 along=side%2?v:u;
            vec3 normal=(side%2?u:v)*(side<2?-1.f:1.f);
            float width=side%2?d:w;
            vec3 origin=p+normal*((side%2?w:d)*.5f);
            auto plate=[&](float a,float y,float out,float dw,float dh,float depth,Finish f){
                block(origin+along*a+up*y+normal*out,along*dw,up*dh,normal*depth,f);
            };
            for(float q=-.5f*width;q<.5f*width-.15f;) {
                float bay=std::min(width*.5f-q,rng.range(.72f,4.1f));
                float a=q+bay*.5f;
                q+=bay;
                float span=rng.range(.39f,1.f)*h;
                float y=rng.range(0.f,h-span)+.5f*span;
                float out=rng.range(.08f,.48f);
                Material finish=rng.chance(.29f)?Glass:mat;
                plate(a,y,out*.46f,bay*.96f,span,out,paint(finish,value*rng.range(.56f,1.3f)));
                plate(a-bay*.45f,y,out,.066f,span,.09f,paint(Copper,value*.72f));
                if(rng.chance(.52f))
                    plate(a+bay*.38f,y,out,.028f,span,.12f,paint(Charcoal));
                for(int j=0;j<int(span/7.f);++j) {
                    float high=y+rng.range(-.46f,.46f)*span;
                    plate(a,high,out+.075f,bay*.83f,rng.range(.049f,.37f),.19f,paint(Charcoal));
                    if(rng.chance(.19f)) {
                        float len=std::min(bay*.66f,rng.range(.13f,1.5f));
                        plate(a,high,out+.177f,len,.055f,.041f,paint(Signal,rng.range(.29f,.87f),.12f));
                    }
                }
            }
        }
        for(int i=0;i<int(w*d/33.f);++i) {
            vec3 q=at(x+rng.range(-.37f,.37f)*w,top,z+rng.range(-.36f,.36f)*d);
            aerial(q,rng.range(1.7f,9.1f),rng.range(.036f,.105f),rng.index(3));
        }
        mesh.finishBatch();
    }

    void piers() {
        // Four stacks, some rooted in the flood and others cantilevered
        // over the open ground floor.
        shaft(5.1f,6.6f,8.1f,8.9f,12.7f,81.1f,Charcoal,1.06f);
        shaft(6.7f,17.4f,11.7f,11.3f,0,104.7f,Charcoal,1.14f);
        shaft(5.4f,33.6f,11.1f,19.5f,0,105.6f,Concrete,.82f);
        shaft(9.4f,44.2f,11.3f,5.7f,8,90.1f,Charcoal,1.15f);
        shaft(18.9f,41.7f,6.7f,9.4f,0,76.8f,Glass,.77f);
        shaft(30.8f,37.7f,12.5f,12.3f,0,86.4f,Concrete,.64f);
        shaft(40.9f,28.5f,7.1f,16.9f,0,73.7f,Charcoal,1.1f);
        shaft(39.1f,10.5f,6.4f,15.2f,18.3f,93.f,Charcoal,.89f);
        for(auto column:{14.8f,28.2f,41.f}) {
            for(auto z:{2.f,12.f}) {
                float x=(column<15.f && z==12.f)?18.8f:column;
                part(x,8.1f,z,2.24f,16.2f,3.8f,paint(Charcoal,1.2f),true);
                part(x,10.1f,z-1.96f,.32f,11.6f,.14f,paint(Copper,.79f));
                part(x+.73f,5,z-1.947f,.041f,8,.086f,paint(Signal,.55f,.08f));
            }
        }
        for(auto z:{6.5f,42.4f}) {
            part(2.6f,7.5f,z,3.8f,15.f,4.2f,paint(Charcoal),true);
            part(2.8f,4.f,z-2.15f,3.2f,8,.13f,paint(Glass,.84f));
        }
        mesh.finishBatch();
    }

    // The porcelain panels face the low sun. Broad unbroken areas here
    // hold the brightest pigment in the whole structure.
    void crown() {
        part(9.2f,91.25f,1.8f,18.2f,21.5f,3.2f,paint(Charcoal),true);
        float start=0;
        for(float width:{.65f,3.52f,10.15f,2.95f,1.63f}) {
            float inset=rng.range(-.24f,.09f);
            float x=start+width*.5f;
            float high=102.05f+rng.range(-.18f,.18f);
            part(x,(80.55f+high)*.5f,inset,width-.041f,high-80.55f,.62f,
                 paint(Enamel,rng.range(.975f,1.065f)),true);
            part(start+.066f,91.1f,inset-.32f,.048f,21,.055f,paint(Charcoal));
            if(width>2.f) {
                part(start+.67f,99.f,inset-.35f,width*.14f,3.3f,.14f,paint(Copper,.93f));
                part(start+.48f,98.78f,inset-.45f,.13f,2.16f,.12f,paint(Copper));
            }
            start+=width;
        }
        part(.21f,93.4f,-.5f,.11f,27.7f,.42f,paint(Charcoal));
        part(.22f,100.3f,-.73f,.053f,13.3f,.05f,paint(Signal,1,1));
        part(9.4f,80.14f,-.3f,19.4f,.84f,1.24f,paint(Charcoal),true);
        part(9.4f,79.7f,-.97f,19.4f,.082f,.08f,paint(Signal,.92f,.45f));
        part(8.7f,94.f,11.7f,17.1f,15.6f,16.7f,paint(Charcoal,1.31f),true);
        // Secondary crowning blade and the comb of fins between the blades.
        part(39.65f,82.6f,1.15f,6.22f,24.3f,2.38f,paint(Enamel,1.08f),true);
        part(36.8f,88.7f,-.13f,.61f,16.4f,.3f,paint(Copper,.92f));
        part(43.f,81.8f,.9f,.38f,25.2f,2.06f,paint(Charcoal),true);
        for(int i=0;i<11;++i) {
            float x=19.4f+i*1.54f, top=89.2f+1.6f*sinf(i*.64f);
            float offset=rng.range(.13f,1.54f);
            part(x,top-11.5f,offset+2.7f,1.46f,23,5.2f,paint(Copper,rng.range(.63f,1.09f)),true);
            part(x+.67f,top-10.4f,offset,.12f,24.3f,.55f,paint(Charcoal,.61f));
            part(x,top+2.3f,offset+1.7f,.091f,rng.range(4.6f,12.f),.1f,paint(Copper));
        }
        for(int i=0;i<7;++i) {
            float w=8.5f+i*1.37f;
            part(18.86f+w*.5f,90.8f-i*2.7f,-.54f,w,.29f,1.5f,paint(Charcoal),true);
            part(18.86f+w*.5f,90.95f-i*2.7f,-1.34f,w,.11f,.17f,paint(Enamel));
        }
        // Exposed plate returns on the dark side of the crown.
        for(int i=0;i<8;++i) {
            float z=10.f+float(i)*4.41f,h=106.f+4.f*cosf(i*1.21f);
            if(i>=4) h+=5.8f;
            part(.42f,h-12.4f,z,1.44f,24.8f,4.27f,paint(Concrete,rng.range(.67f,1.4f)),true);
            part(-.33f,h-7.5f,z-1.8f,.52f,16.f,.2f,paint(Charcoal));
            if(i%3==0)
                part(.92f,h,z,2.9f,.05f,4.34f,paint(Signal,.76f,.42f));
        }
        part(6,106.5f,22.5f,9.6f,1.8f,12.1f,paint(Copper,.93f),true);
        part(6,107.5f,22.5f,9.8f,.22f,12.6f,paint(Enamel,1.13f),true);
        for(float x:{3.f,8.f,14.f})
            wire(at(x,102.2f,1),at(x*.66f,108.f,20),rng.range(2,7),.043f,paint(Charcoal));
        // A shorter chamfer catches a second wedge of light above the
        // western profile. Leave a slit of night between the two caps.
        part(4.44f,109.5f,21.8f,10.7f,17.1f,3.9f,{Concrete,1.22f,.81f},true);
        part(3.63f,114.3f,19.7f,9.12f,7.41f,.4f,{Enamel,1.1f,.12f},true);
        part(1.29f,114.58f,19.41f,.11f,8.61f,.26f,{Charcoal,1.05f,.52f});
        part(-1.07f,116.3f,20.18f,.16f,5.73f,1.04f,{Copper,.89f,.6f});
        part(8.f,105.5f,24.f,6.1f,13.4f,1.7f,{Charcoal,1.2f,.66f},true);
        for(int i=0;i<5;++i){
            float z=30.f+i*3.1f;
            part(-.52f,102.2f-i*.98f,z,1.2f,22.7f,3.04f,{Concrete,1.34f,.78f},true);
            part(-1.26f,104.1f,z-1.21f,.31f,16.9f,.21f,{Charcoal});
        }
        mesh.finishBatch();
    }

    void vane(float from,float to,float y,float h,float z,Material kind,float tint) {
        float w=to-from,center=from+.5f*w;
        float depth=rng.range(1.7f,4.7f);
        part(center,y,z+depth*.5f,w,h,depth,paint(kind,tint),true);
        part(center,y-.5f*h-.18f,z+1.5f,w+.44f,.34f,3.8f,paint(Charcoal),true);
        part(center,y+.5f*h-.04f,z-.071f,w+.21f,.09f,.16f,paint(Enamel,1.08f));
        part(center,y-.5f*h,z-.026f,w,.077f,.11f,paint(Copper));
        for(float x=from+rng.range(1,5);x<to-.5f;x+=rng.range(3.2f,15.f)) {
            part(x,y,z-.067f,.044f,h,.11f,paint(Charcoal));
            if(rng.chance(.36f)) {
                part(x+.17f,y,z-.086f,.11f,h,.17f,paint(Copper,.93f));
                part(x+.17f,y-.4f*h,z-.18f,.077f,.068f,.048f,paint(Signal,1,.8f));
            }
        }
        // Thin mechanical ties in the openings behind the suspended vanes.
        for(int i=0;i<5;++i) {
            float x=from+w*(i+.33f)/5.f;
            part(x,y-.07f,z+3.94f,.26f,.42f,7.6f,paint(Charcoal));
            part(x,y-.29f,z+.86f,.38f,.06f,1.57f,paint(Charcoal));
        }
        if(rng.chance(.47f)) {
            float len=rng.range(.18f,.7f)*w;
            part(to-.5f*len+.75f,y-.5f*h-.37f,z-.35f,len,.053f,.13f,paint(Signal,.77f,.56f));
        }
    }

    void blinds() {
        // Deliberately unequal thickness, length, and spacing. There are
        // clear spans between groups for approaching the atrium in flight.
        vane(3.5f,18.9f,74.9f,5.f,-.62f,Enamel,.98f);
        vane(5,32,70.1f,.53f,-1.23f,Copper,.9f);
        vane(3.3f,45.3f,67.1f,2.1f,-1.2f,Enamel,.98f);
        vane(3.4f,45.6f,64.9f,.38f,-1.54f,Enamel,1.f);
        vane(3.3f,45.4f,61.25f,3.1f,-1.2f,Enamel,1.04f);
        vane(3.4f,44.6f,57.4f,1.67f,-1.52f,Enamel,.97f);
        vane(4.5f,40.5f,55.58f,.39f,-1.53f,Copper,1.f);
        vane(29.f,46.f,52.8f,.44f,-2.14f,Copper,1.f);
        vane(1.f,44.f,49.05f,2.39f,-.41f,Enamel,1.04f);
        vane(8.f,45.f,46.6f,.63f,-1.24f,Enamel,.82f);
        vane(1.f,48.5f,43.16f,1.73f,-.51f,Copper,1.11f);
        vane(22.f,50.2f,41.72f,.28f,-.62f,Enamel,1.f);
        vane(16.f,45.f,38.5f,1.f,-1.32f,Copper,1.18f);
        vane(23.f,47.f,36.57f,.65f,-1.84f,Enamel,.95f);
        vane(1.4f,47.5f,34.4f,1.16f,-.66f,Enamel,1.f);
        vane(15.f,46.f,31.2f,.86f,-1.3f,Copper,1.05f);
        vane(12.9f,44.8f,28.34f,.74f,-1.68f,Enamel,.78f);
        vane(7.7f,46.5f,25.89f,.44f,-1.43f,Copper,1.16f);
        vane(4.8f,43.f,24.6f,.63f,-1.34f,Enamel,.87f);
        // Vertical service cores set back from the ribbons.
        for(auto x:{12.5f,15.f,27.f,32.f,34.f}) {
            float bottom=rng.range(17.5f,33.f),w=rng.range(.77f,2.4f);
            part(x,(bottom+82)*.5f,4.96f,w,82-bottom,2.7f,paint(Glass,.86f),true);
            part(x-w*.4f,(bottom+82)*.5f,3.4f,.19f,82-bottom,.59f,paint(Copper,.8f));
            if(rng.chance(.5f))
                part(x-w*.4f,bottom+9.f,3.07f,.033f,18,.056f,paint(Signal,1,.15f));
        }
        for(float x:{8.21f,19.f,20.f,35.8f,39.4f}) {
            float y=rng.range(48.f,74.f),h=rng.range(12,40);
            part(x,y,-1.86f,.04f,h,.067f,paint(Charcoal));
            part(x,y-h*.46f,-1.9f,.09f,h*.08f,.1f,paint(Signal,.87f,.7f));
        }
        for(float high:{23.f,33.2f,42.1f,56.f,63.9f,72.5f}) {
            part(23.5f,high,7.9f,28.f,.38f,8.5f,paint(Charcoal,1.4f),true);
            for(float z:{3.98f,11.92f}) railing(at(9.8f,high+.19f,z),at(37.9f,high+.19f,z),.94f,.13f,z>8);
            for(int j=0;j<4;++j) {
                float x=rng.range(11.f,31.f);
                part(x,high-.48f,11.89f,rng.range(.4f,4.3f),.085f,.14f,paint(Signal,.88f,.28f));
            }
        }
        for(int i=0;i<8;++i) {
            float z=rng.range(-2.2f,2.6f);
            wire(at(2,70,z),at(19.5f,rng.range(67,74),z),rng.range(2,17),rng.range(.025f,.077f),paint(Charcoal));
        }
        mesh.finishBatch();
    }

    void westFace() {
        // Dark return. Selected red fissures separate the staggered plates.
        for(int i=0;i<20;++i) {
            float z=1.5f+2.18f*i;
            float w=rng.range(.32f,2.17f),top=rng.range(66.f,107.f),base=rng.range(6.f,39.f);
            float x=rng.range(-1.28f,.72f);
            part(x,(top+base)*.5f,z,.77f,top-base,w,paint(i>0 && i%6==0?Concrete:Charcoal,rng.range(.34f,1.4f)),true);
            part(x-.39f,(base+top)*.5f,z-.4f*w,.24f,top-base,.081f,paint(Charcoal));
            if(i%4==0) {
                float length=rng.range(4,17);
                part(x-.51f,base+length*.5f,z-.4f*w,.087f,length,.053f,paint(Signal,.7f,.06f));
            }
        }
        for(int i=0;i<27;++i) {
            float y=rng.range(26.f,94.f),x=rng.range(-1.9f,-.76f),w=rng.range(3,19);
            float start=rng.range(.1f,44.f-w);
            float h=rng.chance(.8f)?rng.range(.1f,.8f):rng.range(1.6f,4.1f);
            part(x,y,start+.5f*w,1.16f,h,w,paint(i%5==1?Copper:Charcoal,rng.range(.6f,1.27f)),h>.75f);
            if(rng.chance(.42f))
                part(x-.58f,y+h*.49f,start+w*.31f,.1f,.067f,w*.62f,paint(Signal,.51f,.04f));
        }
        for(int j=0;j<3;++j) {
            float y=17.f+j*5.7f;
            vec3 c=at(1.2f,y,39);
            arc(c,v,-u,6.21f,3.3f,.6f,-.16f,3.49f,paint(Charcoal,1.45f),true);
            arc(c+up*.17f,v,-u,7.9f,.19f,.15f,-.16f,3.5f,paint(Copper,.64f));
            arc(c+up*.95f,v,-u,7.78f,.048f,.054f,-.12f,3.45f,paint(Charcoal));
            for(int i=0;i<14;++i) {
                float t=3.4f*i/13-.11f;
                vec3 p=c+7.78f*(v*cosf(t)-u*sinf(t));
                beam(p,p+up*.95f,.046f,.06f,paint(Charcoal));
            }
        }
        for(int i=0;i<9;++i) {
            float z=rng.range(2.f,44.f);
            vec3 a=at(-2.28f,rng.range(41,81),z),b=at(-2.65f,rng.range(12.f,51.f),z+8.f);
            wire(a,b,rng.range(3,11),.056f,paint(Charcoal));
        }
        for(int i=0;i<6;++i) {
            float h=61.1f+float(i%3)*1.3f;
            part(-2.01f,h,6.1f+i*1.38f,.64f,3.6f,1.23f,{Copper,1.24f,.83f});
        }
        for(int i=0;i<9;++i) {
            float h=91.4f+i*1.08f;
            part(-1.1f,h,9.f,.51f,.28f,9.4f-i*.67f,{Copper,.76f,.86f});
        }
        mesh.finishBatch();
    }

    void northFace() {
        // A stack of broken skyways on the far elevation. The two tallest
        // ones project past the towers as observation platforms.
        for(int i=0;i<7;++i) {
            float y=12.f+i*10.8f;
            float length=rng.range(34,54);
            float z=i==6?49.6f:46.f;
            part(23.1f,y,z,length,.76f,8.4f,paint(Concrete,.85f),true);
            part(23.1f,y-.53f,z+4.12f,length+.12f,.56f,.31f,paint(Copper),true);
            part(23.1f,y-.25f,z+4.31f,length,.081f,.062f,paint(Signal,.68f,i%2?.15f:.48f));
            railing(at(23.1f-length*.5f,y+.38f,z+3.86f),at(23.1f+length*.5f,y+.38f,z+3.86f),1.04f,.6f,false);
            for(int j=0;j<11;++j) {
                float x=23.1f+length*(j-5)/11;
                part(x,y-1.11f,z,1.13f,1.61f,6.93f,paint(Charcoal));
                if(rng.chance(.53f))
                    part(x,y-.45f,z+3.6f,.56f,.14f,.22f,paint(Signal,.83f,.11f));
            }
            if(i%2==1) {
                part(43.f,y,26,6,.6f,42,paint(Concrete),true);
                railing(at(45.8f,y+.3f,5),at(45.8f,y+.3f,46.3f),1.f,.7f);
            }
            mesh.finishBatch();
        }
        for(int i=0;i<11;++i) {
            float x=rng.range(11,38);
            wire(at(x,76.8f,52),at(rng.range(13,40),rng.range(23,39),51),
                 rng.range(3,12),rng.range(.032f,.13f),paint(Charcoal));
        }
        for(int i=0;i<25;++i) {
            float y=rng.range(14,79),x=rng.range(44.f,45.1f);
            float d=rng.range(4,28),z=rng.range(8,41-d*.5f);
            part(x,y,z,1.7f,rng.range(.17f,1.2f),d,paint(i%4?Copper:Enamel,rng.range(.77f,1.1f)),true);
        }
        mesh.finishBatch();
    }

    void terrace() {
        // Three flights of thirty risers. The treads are the collision
        // geometry, so there is also a traversable space under the stairs.
        float x=9.6f,y=0;
        for(int flight=0;flight<3;++flight) {
            for(float z:{4.67f,8.43f}) {
                vec3 start=at(x,y,z),end=at(x+9.3f,y+5.4f,z);
                beam(start-up*.21f,end-up*.21f,.31f,.52f,paint(Charcoal));
                railing(start,end,1.04f,.63f);
            }
            for(int i=0;i<30;++i) {
                y+=.18f;
                box({at(x+.155f,y-.14f,6.55f),{.31f,.28f,4.14f},bearing,true},paint(Concrete,1.31f),true);
                part(x+.012f,y-.043f,6.55f,.038f,.04f,3.8f,paint(Signal,i%5==4?.78f:.25f,.37f));
                x+=.31f;
            }
            if(flight!=2) {
                box({at(x+.76f,y-.32f,6.55f),{1.52f,.64f,4.14f},bearing,true},paint(Concrete),true);
                for(float z:{4.67f,8.43f}) railing(at(x,y,z),at(x+1.52f,y,z),1.04f,.63f);
                part(x+.83f,y*.5f,6.55f,.53f,y,1.92f,paint(Charcoal),true);
                x+=1.52f;
            }
        }
        part((46+x)*.5f,gallery-.63f,7,46-x,1.26f,6,paint(Concrete),true);
        part(27.5f,gallery-.63f,-1.99f,37,1.26f,11.98f,paint(Concrete,1.27f),true);
        part(27.5f,gallery-1.42f,-7.2f,37.57f,.44f,2.1f,paint(Charcoal));
        part(27.5f,gallery-.4f,-8.13f,37.14f,.59f,.42f,paint(Enamel,1.09f));
        part(27.5f,gallery-.048f,-8.34f,37.21f,.071f,.086f,paint(Signal,1,1));
        railing(at(9.04f,gallery,-7.91f),at(45.96f,gallery,-7.91f),1.19f,.8f);
        railing(at(45.96f,gallery,-7.91f),at(45.96f,gallery,9.9f),1.19f,.89f);
        railing(at(9.04f,gallery,-7.91f),at(9.04f,gallery,3.84f),1.19f,.23f);
        for(int i=0;i<7;++i) {
            float x0=10.8f+5.6f*i;
            part(x0,14.31f,-1.78f,.36f,1.68f,10.45f,paint(Charcoal));
            beam(at(x0,14.36f,-6.85f),at(x0,10.3f,1.87f),.31f,.49f,paint(Charcoal));
            part(x0,14.18f,-6.96f,.15f,.14f,.25f,paint(Signal,.84f,.47f));
            part(x0,19.82f,1.12f,.29f,7.24f,.27f,paint(Copper),true);
            part(x0,19.8f,.94f,.054f,6.91f,.08f,paint(Signal,.93f,.73f));
        }
        // Tall light boxes on the landward edge of the gallery.
        for(int i=0;i<6;++i) {
            float x0=13.6f+i*5.6f;
            part(x0,19.55f,1.39f,5.27f,6.7f,.28f,paint(i==0?Enamel:i%3?Glass:Copper,1.1f),true);
            for(int j=0;j<7;++j) {
                float y0=16.48f+j*.97f;
                part(x0,y0,1.19f,5.39f,.055f,.24f,paint(Charcoal));
            }
            if(i%2==0) {
                part(x0,16.7f,-3.5f,2.52f,1.f,.72f,paint(Charcoal),true);
                part(x0,17.22f,-3.5f,2.6f,.054f,.85f,paint(Copper));
                part(x0-.84f,17.25f,-3.5f,.69f,.015f,.37f,paint(Signal,.86f,.1f));
            }
        }
        for(int i=0;i<4;++i) {
            float x0=8.99f+i*.55f;
            part(x0,22.72f,-4.f,.065f,5.68f,.058f,paint(Copper));
            wire(at(x0,20.f,-4.f),at(x0,23.f,1),2,.046f,paint(Charcoal));
        }
        mesh.finishBatch();
    }

    void spindle() {
        // Thin, concentric electrodes over an open pool, seen from below
        // through a second set of broken annuli at the roof.
        vec3 c=at(23,0,21.8f);
        for(int k=0;k<4;++k) {
            float h=k==0?.02f:k==1?11.f:k==2?38.f:81.f;
            vec3 p=c+up*h;
            float radius=k==0?6.48f:8.1f;
            if(k) {
                arc(p,u,v,radius,2.39f,.68f,.28f,tau-.61f,paint(Copper,.93f),true);
                arc(p-up*.38f,u,v,radius+.67f,.18f,.18f,.28f,tau-.61f,paint(Signal,1,.6f));
                arc(p-up*.38f,u,v,radius-.38f,1.61f,.13f,.29f,tau-.64f,paint(Charcoal));
                arc(p+up*.58f,u,v,radius+1.14f,.05f,.43f,.28f,tau-.64f,paint(Enamel));
                for(int j=0;j<16;++j) {
                    float t=(j+.5f)*tau/16;
                    vec3 dir=u*cosf(t)+v*sinf(t);
                    float len=rng.range(.8f,3.2f);
                    beam(p+dir*radius,p+dir*radius-up*len,.13f,.11f,paint(Charcoal));
                    beam(p+dir*radius-up*len,p+dir*radius-up*(len+.32f),.13f,.11f,paint(Signal,1,.88f));
                    spark(p+dir*radius-up*(len+.19f),.21f,.6f);
                }
            }
            for(int i=0;i<4;++i) {
                float start=rng.range(0,tau);
                float y=k?rng.range(.75f,3.8f):.035f;
                arc(p+up*y,u,v,radius-.41f*i,.075f,.037f,start,rng.range(2.4f,5.95f),paint(Signal,.87f,.1f*i));
            }
        }
        for(int j=0;j<40;++j) {
            float t=j*tau/40;
            vec3 dir=u*cosf(t)+v*sinf(t);
            float r=rng.range(.61f,2.88f);
            float y0=rng.range(.42f,9.f),y1=rng.range(63.f,98.f),width=rng.range(.021f,.18f);
            vec3 q=c+dir*r;
            auto f=paint(j%5==0?Signal:Filament,rng.range(.57f,1.13f),rng.range(.16f,1.f));
#ifdef WORLDS_MOBILE
            if(f.kind==Filament) ribbon(q+up*y0,y1-y0,width,width,f);
            else beam(q+up*y0,q+up*y1,width,width,f);
#else
            beam(q+up*y0,q+up*y1,width,width,f);
#endif
            spark(q+up*y0,.24f,.47f);
        }
        for(int j=0;j<6;++j) {
            vec3 p=c+up*(4.f+15.2f*j);
            arc(p,u,v,3.46f,.62f,.34f,0,tau,paint(Charcoal),true);
            arc(p+up*.18f,u,v,3.45f,.69f,.089f,0,tau,paint(Signal,1,.94f));
            arc(p-up*.34f,u,v,3.01f,.041f,.12f,0,tau,paint(Signal,.83f,.19f));
            for(int i=0;i<8;++i) {
                float t=i*tau/8;
                vec3 q=p+(u*cosf(t)+v*sinf(t))*3.19f;
                beam(q-up*.34f,q+up*.08f,.23f,.23f,paint(Enamel));
            }
        }
        part(23,49.f,21.8f,.39f,98,.39f,paint(Signal,1,1));
        for(auto z:{14.f,29.8f})
            for(auto x:{15.f,31.f}) {
                part(x,45.f,z,.26f,90,.26f,paint(Charcoal),true);
                part(x,46.f,z-.17f,.033f,88,.08f,paint(Signal,.71f,.21f));
            }
        for(float h:{1.2f,7.1f,19.2f,44.7f,75.2f})
            spark(c+up*h,1.9f,.38f,.43f);
        world.resonators={c+up*2.f,c+up*78.f,at(28,18,-2)};
        mesh.finishBatch();
    }

#ifdef WORLDS_MOBILE
    std::vector<uint32_t> lights;
    // Signed lateral distances let the vertex shader face the strip
    // toward each eye and cover the pixels either side of its centre.
    void ribbon(vec3 foot,float length,float bottom,float top,Finish f) {
        auto tip=foot+up*length;
        auto idx=point(foot-east*(bottom*.5f),east,{-bottom*.5f,0},f);
        point(foot+east*(bottom*.5f),east,{bottom*.5f,0},f);
        point(tip+east*(top*.5f),east,{top*.5f,1},f);
        point(tip-east*(top*.5f),east,{-top*.5f,1},f);
        lights.insert(lights.end(),{idx,idx+1,idx+2,idx,idx+2,idx+3});
    }
#endif
    void streak(vec3 foot,float length,float width,float hue,float power=1.f) {
        Finish f=paint(Filament,power,hue);
#ifdef WORLDS_MOBILE
        ribbon(foot,length,width,width*.26f,f);
#else
        // Two crossing, tapering strips keep a visible edge at every azimuth.
        for(auto dir:{east,north}) {
            auto idx=point(foot-dir*width*.5f,dir,{0,0},f);
            point(foot+dir*width*.5f,dir,{1,0},f);
            point(foot+dir*width*.13f+up*length,dir,{1,1},f);
            point(foot-dir*width*.13f+up*length,dir,{0,1},f);
            mesh.indices.insert(mesh.indices.end(),{idx,idx+1,idx+2,idx,idx+2,idx+3});
        }
#endif
    }

    void pennant(vec3 top,float length,float angle,float tint) {
        Finish f=paint(Pennant,tint,rng.range(.3f,1.f));
        vec3 axis(cosf(angle),0,sinf(angle)),normal=cross(axis,up);
        uint32_t first=uint32_t(mesh.vertices.size());
        for(int i=0;i<=9;++i) {
            float t=i/9.f,w=length*(1-t)*(.56f-.22f*t);
            vec3 tip=top+length*(normal*(.071f*sinf(t*8))-.88f*up*t-.33f*axis*t*t);
            point(tip,normal,{0,t},f);
            point(tip+w*(axis+.27f*up),normal,{1-t,t},f);
            if(i) {
                uint32_t q=first+2*i;
                mesh.indices.insert(mesh.indices.end(),{q-2,q-1,q,q-1,q+1,q});
            }
        }
    }

    void transmission() {
        for(auto x:{.39f,4.7f,18.3f}) {
            streak(at(x,99.f,-.62f),rng.range(13,43),.12f,.96f);
            streak(at(x+.23f,88.f,1.f),rng.range(24,46),.04f,.93f);
        }
        for(int i=0;i<18;++i) {
            float z=rng.range(7,33);
            streak(at(rng.range(0,7),rng.range(91,106),z),rng.range(15,54),
                   rng.range(.032f,.13f),rng.range(.57f,1.f));
        }
        streak({30,30,108},71,.56f,.54f);
        streak({30.45f,38,108},42,.055f,.57f);
        streak({34,17,109},68,.32f,.39f);
        streak({31,69,111},38,.16f,.75f);
        streak({36,68,124},48,.085f,.93f);
        streak({-30,55,107},37,.24f,.6f);
        streak({-31,61,108},14,.068f,.95f);
        for(int i=0;i<36;++i) {
            vec3 p={rng.range(-37,36),rng.range(22,87),rng.range(87,151)};
            streak(p,rng.range(4,29),rng.range(.03f,.14f),rng.range(.05f,.91f),rng.range(.52f,1.f));
        }
        pennant({34,68,103},3.5f,-2.36f,.91f);
        pennant({35,43,105},3.8f,-2.49f,1.f);
        pennant({39,36.5f,104},2.f,-2.73f,.78f);
        for(int i=0;i<22;++i) {
            vec3 p=at(rng.range(-16,66),rng.range(21,101),rng.range(16,54));
            pennant(p,rng.range(.69f,5.1f),rng.range(0,tau),rng.range(.47f,1.12f));
        }
        for(int i=0;i<390;++i) {
            vec3 p=at(rng.range(-12.f,56.f),rng.range(10.f,125.f),rng.range(-18.f,52.f));
            spark(p,rng.range(.029f,.16f),rng.range(.56f,1.f),rng.range(.44f,1.24f));
        }
        for(int i=0;i<480;++i) {
            vec3 p(rng.range(-68,68),rng.range(-68,68),rng.range(-68,68));
            spark(p,-rng.range(.012f,.056f),rng.range(.14f,.93f),rng.range(.34f,.93f));
        }
        mesh.finishBatch();
    }

    void approach() {
        // A fractured maintenance road emerges a few centimetres above
        // the water. Light bleeds through the exposed left seam.
        auto curb=[&](vec3 a,vec3 b,float width,Finish surface) {
            vec3 along=b-a;
            vec3 axis=normalize(cross(up,along));
            block((a+b)*.5f,axis*width,up*.052f,along,surface);
        };
        const vec2 knots[]={{-4.1f,-36},{-3.1f,9.3f},{-3.3f,12.4f},{-3.62f,15.1f},
                            {-3.51f,27.8f},{-3.6f,37},{-2.4f,66},{-1.6f,78},{-1.55f,107}};
        for(size_t i=1;i<std::size(knots);++i) {
            vec3 a=horizontal(knots[i-1]),b=horizontal(knots[i]),along=normalize(b-a);
            vec3 axis=normalize(cross(up,along));
            float length=glm::length(b-a);
            world.pavement.push_back({(a+b)*.5f,{11.83f,.1f,length},atan2f(along.x,along.z)});
            for(float q=0;q<length-.05f;) {
                float span=std::min(length-q,rng.range(1.7f,4.8f));
                vec3 mid=a+along*(q+.5f*span);
                float y=rng.range(.029f,.043f);
                block(mid+axis*2.9f+up*y,axis*5.61f,up*.05f,along*(span-.034f),paint(Pavement,.82f));
                block(mid-axis*3.1f+up*y,axis*5.84f,up*.055f,along*(span-.061f),paint(Pavement,.73f));
                q+=span;
            }
            curb(a+up*.032f,b+up*.032f,.24f,paint(Signal,i%3==1?.69f:.91f,.01f));
            curb(a-axis*.34f+up*.072f,b-axis*.34f+up*.072f,.46f,paint(Charcoal));
            curb(a+axis*5.77f+up*.052f,b+axis*5.77f+up*.052f,.13f,paint(Copper,.49f));
            if(i>2)
                curb(a-axis*.59f+up*.103f,b-axis*.59f+up*.103f,.032f,paint(Signal,.61f,.22f));
        }
        for(int i=0;i<26;++i) {
            float z=rng.range(6.6f,30.f);
            vec3 a(-2.8f+.9f*sinf(z*1.7f),rng.range(.075f,.125f),z);
            vec3 b=a+vec3(rng.range(-.9f,1.3f),rng.range(0,.08f),rng.range(-.8f,.9f));
            beam(a,b,.021f,.017f,paint(Signal,rng.range(.29f,.95f),.11f));
        }
        for(int i=0;i<350;++i) {
            float side=i%2?1.f:-1.f;
            float x=side*rng.range(7.f,61.f),z=rng.range(-27,93);
            float s=rng.range(.2f,1.32f);
            box({{x,.04f*s,z},{rng.range(1.5f,4.2f)*s,.079f*s,s},rng.range(-.8f,.8f)},paint(Pavement));
        }
        for(int j=0;j<2;++j) {
            float side=j==0?-1.f:1.f;
            for(int i=0;i<10;++i) {
                float x=(j==0?7.f:5.7f)*side;
                vec3 base(x,0,29.f+7.13f*i);
                float h=rng.range(.56f,1.3f);
                box({base+up*.5f*h,{.28f,h,.43f}},paint(Charcoal),true);
                box({base+up*(h*.87f),{.29f,.067f,.44f}},paint(Signal,.48f,.16f));
                if(i%4==0) spark(base+up*(h*.87f)-north*.23f,.077f,.13f,.61f);
            }
        }
        mesh.finishBatch();
    }

    void substation(vec3 origin,float angle,float size) {
        vec3 x(cosf(angle),0,-sinf(angle)),z=cross(x,up);
        auto pier=[&](vec3 p,vec3 dim,Finish f,bool solid=true){
            box({origin+size*(x*p.x+up*p.y+z*p.z),dim*size,angle},f,solid);
        };
        // Isolated switching stations and their unlit signage.
        pier({0,1.45f,0},{9,2.9f,6},paint(Charcoal));
        pier({-1.2f,4,0},{4.8f,2.2f,4.3f},paint(Concrete,.69f));
        pier({0,5.16f,0},{9.5f,.17f,5.78f},paint(Charcoal));
        pier({.7f,4.99f,-2.74f},{6.6f,.096f,.32f},paint(Signal,.61f,.16f),false);
        for(float side:{-1.f,1.f})
            pier({side*4,5.7f,1.9f},{.46f,11.4f,.42f},paint(Charcoal));
        pier({0,8.52f,1.96f},{8.9f,3.8f,.23f},paint(Glass,.64f));
        aerial(origin+x*2.7f*size+up*5.3f*size,rng.range(4,15)*size,.1f*size,3);
        for(int i=0;i<10;++i) {
            float y=rng.range(1,6),side=rng.chance(.5f)?-1.f:1.f;
            pier({rng.range(4.3f,11.7f)*side,.5f*y,rng.range(-4.f,5.f)},
                 {rng.range(.1f,1.2f),y,.41f},paint(Charcoal),false);
        }
        mesh.finishBatch();
    }

    void viaduct(vec3 a,vec3 b,float height,int count) {
        vec3 axis=normalize(b-a),normal=cross(axis,up);
        float angle=atan2f(-axis.z,axis.x);
        float span=glm::distance(a,b)/count;
        vec3 last{};
        for(int i=0;i<=count;++i) {
            vec3 p=glm::mix(a,b,float(i)/count);
            float h=height+rng.range(2,7);
            box({p+up*height*.5f,{1.9f,height,3.2f},angle},paint(Charcoal),true);
            box({p+up*(height-.54f),{4.9f,1.04f,6.1f},angle},paint(Concrete),true);
            box({p+up*h*.5f+normal*1.96f,{.16f,h,.16f},angle},paint(Charcoal));
            vec3 pin=p+up*h+normal*1.96f;
            if(i>0) {
                wire(last,pin,rng.range(1.3f,5.8f),.059f,paint(Charcoal));
                wire(last-up*.71f,pin-up*.71f,3.f,.037f,paint(Charcoal));
                if(i!=3 && i!=9) {
                    vec3 mid=p-axis*(span*.5f)+up*height;
                    box({mid,{span,1.4f,5.99f},angle},paint(Concrete,.68f),true);
                    box({mid+up*.26f+normal*3.02f,{span,.21f,.19f},angle},paint(Copper));
                    box({mid+up*.43f+normal*3.05f,{span,.061f,.063f},angle},paint(Signal,.69f,.28f));
                    railing(mid-axis*(span*.5f)+up*.7f+normal*2.9f,
                            mid+axis*(span*.5f)+up*.7f+normal*2.9f,1.f,.32f,false);
                }
            }
            spark(pin,.14f,.29f);
            last=pin;
        }
        mesh.finishBatch();
    }

    void receiver(vec3 foot,float yaw,float size) {
        vec3 axis(cosf(yaw),0,-sinf(yaw)),normal=cross(axis,up);
        vec3 c=foot+up*(21.f*size);
        for(float side:{-1.f,1.f}) {
            vec3 p=c+axis*(size*side*15.3f);
            float h=side<0?45.f:34.f;
            box({p+up*((h*.5f-21)*size),vec3(3.1f,h,6.6f)*size,yaw},paint(Charcoal,1.3f),true);
            for(int j=0;j<12;++j) {
                vec3 q=p+up*((j*2.7f-20)*size);
                box({q+normal*3.43f*size,vec3(3.06f,1.48f,1.4f)*size,yaw},paint(Copper,.93f));
            }
            aerial(p+up*((h-21)*size),15*size,.13f*size,3);
            streak(p+up*((h-27)*size),size*47,.2f*size,.69f);
        }
        for(int i=0;i<5;++i){
            float r=(13.71f-1.3f*i)*size;
            float t=1.27f*i;
            vec3 p=c+normal*(.93f*i*size);
            arc(p,axis,up,r,(i==0?1.69f:.58f)*size,1.44f*size,t,5.63f,paint(i==1?Enamel:Charcoal,1.16f));
            arc(p+normal*(.73f*size),axis,up,r,.17f*size,.11f,t,5.63f,paint(Signal,.95f,.89f-.18f*i));
            // Follow the rim with short upright boxes, leaving the central
            // aperture and the gaps between broken sectors open to flight.
            int segments=int(ceilf(r*5.63f/1.1f));
            float chord=r*5.63f/segments;
            float w=(i==0?1.69f:.58f)*size;
            for(int j=0;j<segments;++j) {
                float a=t+5.63f*(j+.5f)/segments;
                float sn=sinf(a),cs=cosf(a);
                vec3 dims(std::abs(sn)*chord+std::abs(cs)*w,std::abs(cs)*chord+std::abs(sn)*w,1.44f*size);
                world.collision.push_back({p+r*(axis*cs+up*sn),dims,yaw});
            }
            for(int j=0;j<17;++j) {
                float t0=t+.31f*j;
                vec3 q=p+r*(axis*cosf(t0)+up*sinf(t0));
                beam(q-normal*size,q+normal*size,size*.18f,size*.18f,paint(Copper));
            }
        }
        box({c-up*(16.f*size),vec3(36,.9f,4)*size,yaw},paint(Concrete),true);
        streak(foot+up*2.f,39*size,.61f,.3f);
        spark(c,1.f*size,.63f);
        world.resonators.push_back(c);
        mesh.finishBatch();
    }

    void switchgear() {
        rng={world.seed+67142u};
        // A service cage protruding from the unlit corner. Its thin,
        // bright returns break the deep vertical shadow into short strokes.
        for(int i=0;i<17;++i) {
            float z=rng.range(3.f,15.f),h=rng.range(1.7f,9.1f);
            float y=rng.range(38,63);
            part(-2.01f,y,z,.61f,h,.24f,paint(Copper,.93f));
            part(-2.35f,y-.21f*h,z,.041f,h*rng.range(.19f,.61f),.08f,
                 paint(Signal,rng.range(.23f,.84f),i%4==0?.58f:.12f));
        }
        for(float y:{28.7f,52.4f,68.6f}) {
            float z=rng.range(7,14);
            part(-1.64f,y,z,4.76f,.52f,11.3f,paint(Charcoal),true);
            part(-2.61f,y+.31f,z-5.64f,2.4f,.078f,.098f,paint(Signal,.63f,.39f));
            railing(at(-3.92f,y+.26f,z-5.62f),at(-3.92f,y+.26f,z+5.62f),.97f,.11f,false);
            for(int i=0;i<6;++i) {
                float z0=z+rng.range(-5.41f,5.41f);
                wire(at(-.6f,y+rng.range(7,13),z0),at(-3.82f,y+.24f,z0),2.1f,.036f,paint(Charcoal));
            }
        }
        for(int i=0;i<9;++i) {
            float z=i*1.14f+30.f,h=110.f+rng.range(-.9f,2.1f);
            part(-1.11f,h-6.1f,z,.61f,12.2f,1.1f,{Concrete,1.12f,.8f});
            part(-1.45f,h-5.f,z-.41f,.08f,rng.range(5,14),.11f,paint(Charcoal));
            if(i%3==0)
                streak(at(-1.4f,h-1.6f,z),rng.range(5,15),.07f,.84f);
        }
        for(int i=0;i<3;++i) {
            float x=17.11f+i*.32f;
            wire(at(x,79.8f,-.89f),at(39.f+i,71.3f,-1.62f),7.f+i*.77f,.027f,paint(Charcoal),25);
        }
        for(int i=0;i<93;++i) {
            float x=rng.range(3.9f,44.f),h=rng.range(34,66),w=rng.range(.28f,4.9f);
            float z=rng.range(-.96f,1.2f);
            part(x,h,z,w,rng.range(.021f,.081f),.091f,paint(i%7?Charcoal:Copper));
        }
        mesh.finishBatch();
        // The machinery on the roof is visible from the rear and above.
        for(auto surface:{vec3(6,105.6f,34),vec3(30.8f,86.4f,37.7f),
                          vec3(40.9f,73.7f,28.5f),vec3(9.4f,90.1f,44.2f)}) {
            float x=surface.x,y=surface.y,z=surface.z;
            part(x,y+.13f,z,5.98f,.26f,5.65f,paint(Concrete),true);
            for(int i=0;i<11;++i)
                part(x-2.67f+i*.53f,y+.27f,z,.11f,.058f,5.45f,paint(Charcoal));
            for(float side:{-1.f,1.f}) {
                part(x,y+.32f,z+2.6f*side,5.96f,.07f,.09f,paint(Signal,.83f,.2f));
                vec3 root=at(x+2.7f*side,y+.28f,z+2.6f*side);
                aerial(root,4.1f,.047f,4);
                wire(root+up*2.9f,at(x-2.7f*side,y+.3f,z+1.86f*side),1.24f,.027f,paint(Charcoal));
            }
            vec3 c=at(x,y+.88f,z);
            arc(c,u,v,1.48f,.33f,1.13f,0,tau,paint(Charcoal),true);
            arc(c+.57f*up,u,v,1.47f,.25f,.046f,0,tau,paint(Signal,.93f,.73f));
            for(int i=0;i<9;++i) {
                float t=i*tau/9.f;
                vec3 dir=u*sinf(t)+v*cosf(t);
                beam(c+.43f*up,c+dir*1.32f+up*.53f,.12f,.067f,paint(Copper));
            }
        }
        // Broken necklace of markers and two suspended bridges on the rear.
        for(int i=0;i<7;++i) {
            float y=12.f+i*10.8f,z=i==6?53.99f:50.39f;
            for(int j=0;j<6;++j) {
                float x=rng.range(7.f,37.f);
                part(x,y,z,rng.range(.34f,1.22f),.18f,.18f,paint(Signal,.96f,.26f));
                spark(at(x,y,z+.12f),.14f,.22f);
            }
            if(i%3==0) {
                part(24,y-.18f,z-1.4f,9.f,.43f,4.6f,paint(Charcoal),true);
                part(24,y-.12f,z+.91f,9.f,.063f,.059f,paint(Signal,.89f,.48f));
            }
        }
        for(int i=0;i<9;++i) {
            float y=90.2f+i*1.19f;
            part(6.11f,y,43.86f,10.64f,.52f,1.39f,paint(Charcoal));
            part(6.11f,y+.25f,44.57f,10.75f,.043f,.068f,paint(Signal,.47f,.22f));
        }
        for(float x:{14.5f,32.f}) {
            part(x,71.64f,27.2f,2.28f,.47f,29.3f,paint(Concrete),true);
            for(float s:{x-1.08f,x+1.08f})
                railing(at(s,71.88f,12.6f),at(s,71.88f,41.8f),1.f,.31f);
        }
        mesh.finishBatch();
    }

    void district() {
        substation({-35,0,81},.31f,.92f);
        substation({48,0,102},-.6f,.87f);
        substation({-56,0,42},-.51f,1.23f);
        substation({79,0,43},1.42f,1.26f);
        substation({-80,0,143},.91f,1.58f);
        for(int i=0;i<20;++i) {
            float t=rng.range(.62f,tau-.62f);
            vec3 p=vec3(sinf(t),0,cosf(t))*rng.range(102,282);
            substation(p,t,rng.range(.61f,1.4f));
        }
        viaduct({-307,0,24},{-61,0,105},9.5f,11);
        viaduct({50,0,148},{242,0,65},7.1f,9);
        viaduct({171,0,-184},{-121,0,-140},6.2f,13);
        receiver({115,0,114},.7f,1.39f);
        receiver({-94,0,-124},-2.27f,.85f);
        for(int i=0;i<9;++i) {
            float h=rng.range(14,58);
            vec3 p={rng.range(-152,-103),0,rng.range(100,136)};
            box({p+up*h*.5f,{rng.range(3,8),h,rng.range(4,9)},.46f},paint(i%3?Charcoal:Copper,.77f),true);
            aerial(p+up*h,rng.range(5,16),.14f,3);
            streak(p+up*(h-5),rng.range(23,66),.12f,.4f);
        }
        mesh.finishBatch();
        // Clustered rooflines, with increasing bands of suspended dust
        // between the inner piers and the barely visible outer boroughs.
        for(int i=0;i<78;++i) {
            float theta=(i+rng.next())*tau/78;
            vec3 radial(sinf(theta),0,cosf(theta));
            vec3 tangent=cross(up,radial);
            float radius=rng.range(230.f,600.f);
            vec3 c=corner+radial*radius;
            float limit=rng.range(13,59);
            if(fabsf(theta)<.65f||theta>tau-.65f) limit*=.68f;
            if(i%11==4) limit*=2.02f;
            int volume=7+rng.index(12);
            for(int j=0;j<volume;++j) {
                float w=rng.range(2.4f,14.f),d=rng.range(4.f,18.f);
                float y=rng.range(.25f,1.f)*limit;
                vec3 p=c+tangent*rng.range(-44,44)+radial*rng.range(-27,27);
                float angle=theta+.38f;
                box({p+up*.5f*y,{w,y,d},angle},paint(Charcoal,rng.range(.41f,1.2f)),true);
                if(j%2==0) {
                    box({p+up*y,{w+.32f,.63f,d+.42f},angle},paint(Charcoal));
                    aerial(p+up*(y+.17f),rng.range(2,13),rng.range(.072f,.22f),j%3);
                }
                if(j%4==0) {
                    auto side=Box{{},{},angle}.forward();
                    vec3 q=p+up*(y*.81f)-side*(d*.5f);
                    box({q,{w*.81f,.18f,.18f},angle},paint(Signal,.77f,.31f));
                    spark(q-side*.2f,.21f,.31f);
                }
            }
            mesh.finishBatch();
        }
    }

    View look(std::string_view name,vec3 floorOrEye,vec3 target,bool flying) {
        vec3 d=target-floorOrEye;
        if(!flying) d.y-=eyeHeight;
        return {name,floorOrEye,glm::degrees(atan2f(d.x,d.z)),glm::degrees(atan2f(d.y,glm::length(xz(d)))),flying};
    }

public:
    Relay(World& w,uint32_t seed):Geometry(w,seed) {}
    void build() {
        mesh.vertices.reserve(470000);
        mesh.indices.reserve(790000);
        piers();
        crown();
        blinds();
        westFace();
        northFace();
        terrace();
        spindle();
        transmission();
        approach();
        district();
        switchgear();
#ifdef WORLDS_MOBILE
        // Blend partial coverage over the completed architecture.
        mesh.indices.insert(mesh.indices.end(),lights.begin(),lights.end());
        mesh.finishBatch();
        mesh.batches.back().coverage=true;
#endif
        world.views={
            {"The causeway",{0,0,0},0,25.2f,false},
            look("The spindle",at(14,0,16.9f),at(23,6,21.8f),false),
            look("Sundown",at(22,gallery,-5.7f),at(27,21,-40),false),
            look("Copper vanes",at(58,41,-21),at(14,46,-1),true),
            {"Above the signal",{-75,93,191},130.f,5.f,true}
        };
    }
};
} // namespace

void buildAfterimage(World& world,uint32_t seed) {
    world.environment=Environment::Floodplain;
    world.sunDirection={.844f,.235f,-.485f};
    world.shadowCenter={0,42,112};
    world.maxLensShift=.74f;
    Relay(world,seed).build();
}
} // namespace worlds
