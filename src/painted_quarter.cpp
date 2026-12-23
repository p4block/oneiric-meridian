#include "geometry.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace worlds {
namespace {
constexpr vec3 east(1,0,0),north(0,0,1);

class Quarter : public Geometry {
    Finish dye(Material material,float value=1.f,float hue=0.f) {
        return {material,value,rng.next(),hue};
    }
    void cube(vec3 p,vec3 size,Finish f,bool solid=false,float angle=0.f) {
        box({p,size,angle},f,solid);
    }
    void glimmer(vec3 pos,float size,float intensity) {
        mesh.sparks.push_back({pos,size,vec3(1,.58f,.194f)*intensity,rng.next()*tau});
    }
    void triangle(vec3 a,vec3 b,vec3 c,vec3 n,Finish f) {
        uint32_t i=point(a,n,{0,0},f);
        point(b,n,{glm::distance(a,b),0},f);
        point(c,n,{0,glm::distance(a,c)},f);
        mesh.indices.insert(mesh.indices.end(),{i,i+1,i+2});
    }
    void quad(vec3 a,vec3 b,vec3 c,vec3 d,vec3 n,Finish f,vec2 offset={}) {
        vec2 st(glm::distance(a,b),glm::distance(a,d));
        uint32_t i=point(a,n,offset,f);
        point(b,n,offset+vec2(st.x,0),f);
        point(c,n,offset+st,f);
        point(d,n,offset+vec2(0,st.y),f);
        mesh.indices.insert(mesh.indices.end(),{i,i+1,i+2,i,i+2,i+3});
    }
    void cable(vec3 a,vec3 b,float sag,float thickness,int n=13) {
        vec3 last=a;
        for(int i=1;i<=n;++i) {
            float t=float(i)/n;
            vec3 p=glm::mix(a,b,t)-up*(4*t*(1-t)*sag);
            beam(last,p,thickness,thickness,{Iron,.65f});
            last=p;
        }
    }

    // Turn a profile around the vertical axis. Profiles are given bottom
    // to top as (height, radius). Leave the facets visible on the cupolas.
    void lathe(vec3 p,float scale,std::initializer_list<vec2> profile,Finish f,int sides) {
        auto radial=[&](int i) {
            float angle=(i+.5f)*tau/sides;
            return vec3(cosf(angle),0,sinf(angle));
        };
        vec2 lower=*profile.begin()*scale;
        for(auto ring=profile.begin()+1;ring!=profile.end();++ring) {
            vec2 upper=*ring*scale;
            vec2 tangent=upper-lower;
            float w=tau*std::max(lower.y,upper.y)/sides;
            for(int i=0;i<sides;++i) {
                vec3 a=radial(i),b=radial(i+1);
                vec3 n=normalize(normalize(a+b)*tangent.x-up*tangent.y);
                vec3 x=p+up*lower.x,y=p+up*upper.x;
                quad(x+a*lower.y,x+b*lower.y,y+b*upper.y,y+a*upper.y,n,f,{w*i,lower.x});
            }
            lower=upper;
        }
    }
    void post(vec3 foot,float h,float r,bool ornate) {
        auto stone=dye(Limestone,.89f);
        lathe(foot,r,{{0,1.43f},{1.4f,1.43f},{1.91f,1.07f},{h/r-1.6f,.87f},
                      {h/r-.6f,1.4f},{h/r,1.45f}},stone,ornate?12:7);
        cube(foot+up*(h*.5f),{2*r,h,2*r},stone,false); // square engaged core
        if(ornate) {
            lathe(foot,r,{{1.89f,1.04f},{2.f,1.38f},{2.31f,1.37f},{2.48f,1.08f}},dye(Mosaic),10);
            cube(foot+up*(h-.26f*r),{3.4f*r,.52f*r,3.4f*r},stone);
        }
        world.collision.push_back({foot+up*(h*.5f),vec3(r*2,h,r*2)});
    }
    void roof(vec3 origin,float w,float d,float rise,Finish material,int quality) {
        // Hipped tiled roof with projecting eaves and individual ridge caps.
        float a=w*.5f+.31f,b=d*.5f+.31f;
        vec3 nw=origin-east*a+north*b,ne=origin+east*a+north*b;
        vec3 sw=origin-east*a-north*b,se=origin+east*a-north*b;
        float ridge=std::max(.08f,(a-b*.66f));
        vec3 l=origin-east*ridge+up*rise,r=origin+east*ridge+up*rise;
        quad(nw,ne,r,l,normalize(up*b+north*rise),material);
        quad(sw,se,r,l,normalize(up*b-north*rise),material);
        triangle(sw,nw,l,normalize(up*(a-ridge)-east*rise),material);
        triangle(se,ne,r,normalize(up*(a-ridge)+east*rise),material);
        cube(origin-up*.12f,{2*a,.24f,2*b},dye(Timber,.76f));
        if(quality>0) {
            for(auto q:{nw,sw}) beam(q,l,.13f,.13f,material);
            for(auto q:{ne,se}) beam(q,r,.13f,.13f,material);
            beam(l,r,.19f,.17f,material);
        }
        int layers=quality?6:3;
        for(int i=0;i<layers;++i){
            float t=(i+.5f)/layers;
            world.collision.push_back({origin+up*rise*t,
                {2*glm::mix(a,ridge,t),rise/layers,2*b*(1.f-t)}});
        }
        int count=quality>1?2:1;
        for(int i=0;i<count;++i) {
            vec3 p=origin+east*rng.range(-a*.67f,a*.67f)+north*rng.range(-b*.74f,b*.74f);
            float h=rise+rng.range(.1f,1.3f);
            cube(p+up*h*.5f,{.59f,h,.72f},dye(Masonry,.93f),quality>0);
            cube(p+up*h,{.73f,.16f,.86f},dye(Tiles,.71f));
            if(quality>0) {
                lathe(p+up*h,.2f,{{0,.8f},{1.91f,.8f},{2.14f,1.14f},{2.5f,1.14f},{2.5f,0}},dye(Timber),7);
            }
        }
        if(quality>0&&rng.chance(.81f)) vane(rng.chance(.5f)?l:r,rng.range(1.16f,2.73f));
    }

    // Voussoirs around a dark opening. The same arch can be extruded
    // through an entire arcade, with a solid spandrel above the curve.
    void arch(vec3 spring,vec3 axis,vec3 normal,float r,float band,float z,
              Finish f,int count,float fill=0.f) {
        for(int i=0;i<count;++i) {
            float t0=tau*.5f*i/count,t1=tau*.5f*(i+1)/count;
            vec3 u=cosf(t0)*axis+sinf(t0)*up,v=cosf(t1)*axis+sinf(t1)*up;
            vec3 a=spring+u*r,b=spring+v*r,c=spring+v*(r+band),d=spring+u*(r+band);
            auto stone=f;
            stone.shade*=i==count/2?1.13f:1.f-.07f*(i%3);
            quad(a,b,c,d,normal,stone);
            if(z>.01f) {
                face(a,b-a,-normal*z,-normalize(u+v),stone);
                face(d,c-d,-normal*z,normalize(u+v),stone);
                quad(a-normal*z,b-normal*z,c-normal*z,d-normal*z,-normal,stone);
            }
            if(fill>r+band) {
                vec3 h=up*(fill-sinf(t0)*(r+band)),k=up*(fill-sinf(t1)*(r+band));
                quad(d,c,c+k,d+h,normal,{Plaster,.93f,.83f});
                quad(d-normal*z,c-normal*z,c+k-normal*z,d+h-normal*z,-normal,{Plaster,.89f,.81f});
                float y=(sinf(t0)+sinf(t1))*r*.5f;
                vec3 p=spring+axis*((cosf(t0)+cosf(t1))*.5f*r)+up*((y+fill)*.5f)-normal*(.5f*z);
                world.collision.push_back({p,{(cosf(t0)-cosf(t1))*r,fill-y,z},atan2f(-axis.z,axis.x)});
            }
        }
    }

    void arcade(vec3 p,vec3 axis,vec3 normal,float span,int count,float spring,float depth) {
        float r=.5f*span-.31f;
        float h=spring+r+.95f;
        for(int i=0;i<=count;++i) {
            vec3 q=p+axis*(i*span);
            for(float extent:{.33f,depth-.33f}) post(q-normal*extent,spring,.29f,true);
            block(q+up*((spring+h)*.5f)-normal*(depth*.5f),axis*.62f,up*(h-spring),normal*depth,dye(Plaster));
            if(i<count)
                arch(q+axis*(span*.5f)+up*spring,axis,normal,r,.29f,depth,dye(Limestone,1.16f),15,h-spring);
        }
        vec3 center=p+axis*(count*span*.5f)-normal*(depth*.5f);
        float len=count*span+.85f;
        box({center+up*(h+.2f),{len,.4f,depth+.56f},atan2f(-axis.z,axis.x)},dye(Limestone),true);
        block(center+up*(h-.04f),axis*(len+.28f),up*.19f,normal*(depth+.87f),dye(Tiles));
    }

    void balcony(vec3 p,vec3 axis,vec3 normal,float w,float d,bool rich) {
        auto rail=dye(Iron,.86f);
        float angle=atan2f(-axis.z,axis.x);
        box({p+normal*d*.5f-up*.11f,{w,.22f,d},angle},dye(Limestone,.94f),true);
        vec3 front=p+normal*(d-.09f);
        auto piece=[&](vec3 at,float width,float height,float depth,Finish f){
            block(at,axis*width,up*height,normal*depth,f);
        };
        piece(front-up*.16f,w+.077f,.064f,.24f,dye(Mosaic,.92f));
        piece(front+up*.96f,w,.077f,.083f,rail);
        piece(front+up*.17f,w,.044f,.054f,rail);
        int n=int(w/(rich?.19f:.32f));
        for(int i=0;i<=n;++i) {
            vec3 q=front+axis*(w*(float(i)/n-.5f));
            piece(q+up*.49f,.035f,.98f,.035f,rail);
            if(rich&&i%2==0) piece(q+up*.54f,.091f,.091f,.074f,rail);
        }
        for(float side:{-1.f,1.f}) {
            vec3 end=front+axis*(side*w*.5f);
            piece(end+up*.95f-normal*(.45f*d),.066f,.07f,d,rail);
            beam(end-up*.13f,end-normal*(.91f*d)-up*.81f,.15f,.12f,dye(Timber));
            if(rich) {
                for(int k=0;k<5;++k)
                    piece(end+up*.46f-normal*(k*d*.19f),.041f,.92f,.045f,rail);
            }
        }
    }

    void vane(vec3 foot,float h) {
        auto dark=dye(Iron,.66f);
        beam(foot,foot+up*h,.023f*h,.023f*h,dark);
        vec3 p=foot+up*h*.76f;
        lathe(p,h,{{-.18f,.008f},{-.13f,.043f},{-.09f,.033f},{-.05f,.06f},{.06f,.032f},
                  {.09f,.049f},{.116f,.016f},{.196f,.002f}},dark,6);
        float a=rng.next()*tau;
        vec3 dir(cosf(a),0,sinf(a));
        beam(p-dir*.24f*h,p+dir*.24f*h,.025f,.023f,dark);
        triangle(p-dir*.11f*h,p-dir*.27f*h+up*.083f*h,p-dir*.25f*h-up*.053f*h,cross(dir,up),dark);
    }

    // Coloured glass, a little wrought-iron bracket, and a bronze cap.
    void lantern(vec3 top,float s) {
        lathe(top,s,{{-.78f,.02f},{-.69f,.159f},{-.59f,.121f},{-.59f,.188f}},dye(Iron),6);
        lathe(top,s,{{-.59f,.119f},{-.29f,.19f}},dye(Lamp,1.14f),6);
        lathe(top,s,{{-.29f,.23f},{-.19f,.113f},{-.15f,.028f},{.02f,.028f}},dye(Iron),6);
        for(int i=0;i<6;++i) {
            float a=(i+.5f)*tau/6.f;
            vec3 dir(cosf(a),0,sinf(a));
            beam(top+(dir*.119f-up*.59f)*s,top+(dir*.19f-up*.29f)*s,
                 .018f*s,.017f*s,{Iron,.91f});
        }
        lathe(top,s,{{-.554f,.142f},{-.536f,.146f}}, {Bell,.78f},6);
        glimmer(top-up*(.43f*s),.49f*s,.65f);
    }

    void opening(vec3 p,vec3 u,vec3 n,float w,float h,bool door,bool fancy) {
        // p is the centre of the sill. The shutters have separate hinged leaves.
        float a=w*.5f;
        p+=n*.025f;
        auto wood=dye(Timber,rng.range(.63f,1.12f)),trim=dye(Limestone,.94f);
        bool lit=rng.chance(door?.068f:.19f);
        auto glass=lit?dye(Lamp,rng.range(.55f,1.13f)):dye(Shutter,.41f);
        bool curved=(fancy||door)&&rng.chance(.62f);
        float j=h-(curved?a:0.f);
        face(p-u*a,u*w,up*j,n,glass);
        if(curved) {
            vec3 spring=p+up*j;
            arch(spring+n*.09f,u,n,a,.128f,.122f,trim,9);
            for(int i=0;i<9;++i) {
                auto ring=[&](int k){return spring+(u*cosf(tau*k/18)+up*sinf(tau*k/18))*a;};
                triangle(spring,ring(i),ring(i+1),n,glass);
            }
        } else {
            block(p+up*h,u*(w+.36f),up*.135f,n*.25f,trim);
        }
        if(fancy||door) {
            for(float side:{-1.f,1.f})
                block(p+u*(side*(a+.06f))+up*(j*.5f),u*.12f,up*j,n*.156f,trim);
            if(!lit&&rng.chance(.49f)) {
                auto leaf=dye(Shutter,rng.range(.55f,.96f));
                block(p+up*j*.5f+n*.04f,u*(w-.036f),up*j,n*.072f,leaf);
                if(door) {
                    block(p+up*.18f+n*.09f,u*w,up*.1f,n*.067f,wood);
                    block(p+up*.94f+n*.097f,u*.157f,up*.24f,n*.064f,dye(Bell));
                }
            } else if(!door&&rng.chance(.52f)) {
                for(float side:{-1.f,1.f}) {
                    vec3 wing=(u*side-n*.34f)*a;
                    block(p+up*(.5f*j)+u*(side*a)+wing*.5f+n*.32f,wing,up*j,
                          (n+u*.34f*side)*.071f,dye(Shutter));
                }
            }
        }
        block(p+up*j*.5f+n*.088f,u*.061f,up*j,n*.059f,wood);
        block(p+up*j*.71f+n*.079f,u*w,up*.064f,n*.069f,wood);
        block(p,u*(w+.29f),up*.101f,n*.37f,trim);
        if(door&&fancy) {
            vec3 hook=p+u*(a+.35f)+up*2.35f;
            beam(hook,hook+n*.52f,.064f,.067f,dye(Iron));
            lantern(hook+n*.49f,.81f);
        }
    }

    void canopy(vec3 top,vec3 u,vec3 n,float w,float depth,float drop) {
        Finish cloth=dye(Awning,.93f,rng.next());
        vec3 edge=top+n*depth-up*drop;
        for(float side:{-1.f,1.f})
            beam(top+u*side*w*.49f-up*(drop+.37f),edge+u*side*w*.49f,.09f,.09f,dye(Timber));
        vec3 prev=top-u*w*.5f;
        for(int k=1;k<=5;++k) {
            float t=k*.2f;
            vec3 next=glm::mix(top,edge,t)-u*w*.5f-up*(depth*.27f*t*(1-t));
            face(prev,u*w,next-prev,normalize(up*depth+n*drop),cloth,{0,depth*(t-.2f)});
            prev=next;
        }
        int count=int(w/.21f);
        float width=w/count;
        for(int i=0;i<count;++i) {
            vec3 p=prev+u*(i*width);
            face(p,u*width,-up*.156f,n,cloth,{i*width,depth});
            triangle(p-up*.156f,p+u*width-up*.156f,p+u*width*.5f-up*.23f,n,cloth);
        }
    }

    // Each facade is divided into tall bays. The space in the middle of
    // the painting is kept open by putting the galleries on the side streets.
    void facade(vec3 base,vec3 u,vec3 n,float span,float height,int level) {
        int stories=std::max(1,int(roundf(height/3.48f)));
        int bays=std::max(1,int(span/2.29f));
        float dx=span/bays,dy=height/stories;
        int shop=rng.index(bays);
        for(int j=0;j<stories;++j) {
            vec3 row=base+up*(dy*j);
            if(j==0 || (j+1==stories&&level==2) || rng.chance(.22f)) {
                block(row+up*.32f,u*(span+.16f),up*(j==0?.58f:.154f),n*.23f,
                      dye(j==0?Masonry:Limestone,.79f));
            }
            if(rng.chance(.18f)&&j!=0&&j+1!=stories) continue;
            bool gallery=level==2&&j>0&&rng.chance(.29f);
            int corner=rng.index(bays);
            if(gallery) balcony(row+up*.41f,u,n,span*.928f,rng.range(.88f,1.47f),true);
            for(int i=0;i<bays;++i) {
                vec3 at=row+u*((i+.5f)*dx-span*.5f);
                bool door=j==0&&i==shop;
                bool porch=!gallery&&j>0&&corner==i&&level==2&&rng.chance(.53f);
                if(porch) balcony(at+up*.42f,u,n,dx*.79f,1.13f,true);
                float y=door?.058f:porch||gallery?.48f:.91f;
                float h=std::min(dy-y-.36f,door?2.54f:gallery||porch?2.39f:1.89f);
                float w=door||porch?1.32f:1.028f;
                if(level>1 || j==0 || i==corner) {
                    opening(at+up*y,u,n,w,h,door,level==2);
                } else {
                    face(at+up*y-u*w*.5f+n*.03f,u*w,up*h,n,dye(rng.chance(.1f)?Lamp:Shutter,.64f));
                }
                if(door&&level>=2&&rng.chance(.45f))
                    canopy(at+up*2.93f,u,n,dx*.98f,1.13f,.39f);
            }
        }
        if(level>1) {
            vec3 pipe=base+u*(span*.5f-.29f)+n*.16f;
            beam(pipe,pipe+up*height,.099f,.102f,dye(Iron));
            if(rng.chance(.44f)){
                float h=height-.88f;
                vec3 a=base+up*h-u*(span*.43f),b=base+up*(h-1.11f)+u*(span*.38f);
                cable(a+n*.23f,b+n*.21f,rng.range(.47f,1.63f),.027f);
            }
        }
    }

    void house(vec3 p,float w,float d,float h,int quality,float hue,bool tiled=true) {
        cube(p+up*h*.5f,{w,h,d},dye(Plaster,rng.range(.83f,1.1f),quality?hue:1.f),true);
        cube(p+up*(h-.17f),{w+.26f,.26f,d+.26f},dye(Limestone,.79f));
        if(quality>0) {
            for(float side:{-1.f,1.f}) {
                int q=quality==2&&(p.z*side<0||std::abs(p.x)<4.f)?2:1;
                facade(p+north*(side*d*.5f),east,north*side,w,h,q);
                q=quality==2&&p.x*side<0?2:1;
                facade(p+east*(side*w*.5f),north,east*side,d,h,q);
            }
        }
        if(tiled) {
            roof(p+up*h,w,d,rng.range(1.14f,2.38f),dye(Tiles,.94f),quality);
        } else {
            for(float side:{-1.f,1.f}) {
                cube(p+up*(h+.31f)+east*side*(w*.5f-.11f),{.22f,.65f,d},dye(Limestone));
                cube(p+up*(h+.31f)+north*side*(d*.5f-.11f),{w,.65f,.22f},dye(Limestone));
            }
        }
        mesh.finishBatch();
    }


    void cupola(vec3 p,float r,bool grand) {
        auto dark=dye(Dome,.82f,rng.next());
        lathe(p,r,{{0,1.02f},{.16f,1.08f},{.22f,1.02f},{.38f,1.04f},{.37f,1.09f},
                   {.51f,1.09f},{.56f,.92f}},dark,grand?20:12);
        lathe(p,r,{{.55f,.89f},{.68f,1.009f},{.89f,1.067f},{1.08f,1.047f},
                   {1.26f,.96f},{1.43f,.81f},{1.62f,.51f},{1.86f,.18f},{2.f,.073f}},dark,grand?26:14);
        lathe(p,r,{{1.82f,.24f},{1.96f,.15f},{2.07f,.15f},{2.16f,.076f},
                   {2.32f,.107f},{2.42f,.069f},{2.51f,.354f},{2.56f,.36f},{2.57f,.23f},
                   {2.81f,.18f},{3.29f,.028f}},dye(Bell,.75f),10);
        if(grand) {
            for(int i=0;i<13;++i) {
                vec3 dir(cosf(tau*i/13),0,sinf(tau*i/13));
                vec3 q=p+dir*r*1.08f+up*.96f*r;
                beam(p+dir*r*.925f+up*.53f*r,q,.034f,.037f,dark);
                beam(q,p+dir*r*.85f+up*1.41f*r,.035f,.043f,dark);
                beam(p+dir*r*.85f+up*1.41f*r,p+dir*r*.17f+up*1.88f*r,.027f,.037f,dark);
            }
            glimmer(p+up*r*2.26f,.26f,.46f);
        }
        vane(p+up*3.1f*r,1.66f*r);
        for(int i=0;i<3;++i)
            world.collision.push_back({p+up*(r*(.73f+.57f*i)),vec3(1.71f,.64f,1.71f)*r*(i==2?.4f:1.f)});
        world.collision.push_back({p+up*r*.245f,vec3(1.87f,.49f,1.87f)*r});
    }

    // An open lantern: stone corner columns, a bell with a cast lip, timber
    // headstock, hanging clapper and a gallery all the way around the tower.
    void belfry(vec3 base,float r,bool grand=true) {
        auto stone=dye(Limestone,.94f);
        auto trim=[&](float h,float breadth,float thickness,Finish f,bool solid=false){
            cube(base+up*h*r,vec3(breadth,thickness,breadth)*r,f,solid);
        };
        trim(1.37f,1.72f,2.74f,dye(Masonry,.95f),true);
        trim(.18f,2.25f,.36f,stone);
        trim(2.07f,1.98f,.15f,dye(Mosaic));
        trim(2.45f,2.12f,.09f,stone);
        trim(2.64f,2.32f,.18f,dye(Tiles));
        trim(2.78f,2.24f,.14f,stone,true);
        for(int i=0;i<4;++i) {
            vec3 normal=std::array{east,north,-east,-north}[i];
            vec3 axis=cross(up,normal);
            if(grand) {
                vec3 front=base+normal*(.86f*r);
                opening(front+up*.49f*r,axis,normal,.76f*r,1.46f*r,false,true);
                balcony(front+up*.53f*r,axis,normal,1.72f*r,.454f*r,false);
            }
            vec3 center=base+up*2.85f*r;
            vec3 column=center+normal*(.729f*r)+axis*(.729f*r);
            post(column,r*1.48f,r*.123f,grand);
            arch(center+up*1.48f*r+normal*(.882f*r),axis,normal,
                 .61f*r,.16f*r,.28f*r,stone,9,.85f*r);
            if(grand) {
                vec3 outer=center+normal*(1.053f*r)+axis*(1.053f*r);
                vane(outer,1.09f*r);
                beam(outer+up*.39f*r,outer+up*.39f*r-axis*2.106f*r,.058f,.056f,dye(Iron));
            }
        }
        vec3 bell=base+up*r*3.5f;
        cube(bell+up*(1.31f*r),vec3(.183f,.29f,1.57f)*r,dye(Timber));
        lathe(bell,r,{{0,.47f},{.12f,.47f},{.23f,.38f},{.59f,.292f},{.83f,.26f},
                      {.94f,.18f},{.96f,.055f},{1.24f,.056f}},dye(Bell,1.37f),17);
        lathe(bell,r,{{-.18f,.024f},{-.13f,.073f},{-.03f,.083f},{0,.029f},{.95f,.032f}},dye(Iron),8);
        world.collision.push_back({bell+up*.565f*r,vec3(.698f,1.178f,.698f)*r});
        world.resonators.push_back(bell);
        trim(5.231f,1.89f,.147f,stone,true);
        trim(5.32f,2.08f,.118f,dye(Mosaic));
        cupola(base+up*r*5.36f,r,grand);
        mesh.finishBatch();
    }

    void stair(vec3 start,float height,float run,float width,int count) {
        float step=run/count;
        for(int i=0;i<count;++i) {
            float h=height*(i+1)/count;
            vec3 p=start+north*((i+.5f)*step);
            box({p+up*(h*.5f),{width,h,step},0,true},dye(Limestone,rng.range(.83f,1.07f)),true);
            cube(p+up*(h-.039f),{width+.062f,.068f,step+.07f},dye(Mosaic,.98f));
            if(i%4==0) for(float side:{-1.f,1.f})
                cube(p+up*(h+.51f)+east*side*(width*.5f),{.088f,1.05f,.093f},dye(Iron));
        }
        for(float side:{-1.f,1.f}){
            vec3 p=start+up*1.14f+east*(side*width*.5f);
            beam(p,p+up*height+north*run,.068f,.087f,dye(Iron));
        }
    }

    void landmarks() {
        // The campanile is offset to the right of the processional street.
        house({6.21f,0,60},9.14f,10,33,1,.6f,false);
        belfry({3.66f,33,60},1.45f);
        belfry({9.09f,33,61.73f},.84f,false);
        house({-7.7f,0,85},10,12,32,1,.33f,false);
        belfry({-6.35f,32,85},1.36f);
        house({-12.4f,0,61.7f},10,10,21.8f,1,.31f,false);
        cupola({-12.4f,21.8f,61.7f},3.45f,true);

        // A covered way through the middle of town, with three open vaults.
        arcade({-10.5f,0,39},east,-north,7.f,3,3.27f,4.23f);
        house({.82f,7.81f,41.1f},4.41f,4.08f,8.52f,2,.61f,false);
        belfry({.82f,16.33f,41.11f},.74f);
        house({6.34f,7.81f,41.03f},6.24f,4.03f,13.43f,2,.41f);
        house({-7.36f,7.81f,41.26f},5.8f,4.04f,6.91f,1,.13f);
        balcony({.58f,10.64f,38.94f},east,-north,5.63f,1.29f,true);
        for(float x:{-7.f,0.f,7.f}) lantern({x,6.51f,40.5f},1.36f);
        mesh.finishBatch();

        // The upper walk of the loggia joins the market via 35 tiled steps.
        arcade({14,0,13},north,-east,4.5f,6,3.1f,4.6f);
        stair({16.3f,0,.47f},6.39f,12.25f,3.7f,35);
        house({21.7f,0,23.1f},6.19f,11.3f,19.f,1,.72f,false);
        cupola({21.7f,19,23.1f},2.44f,true);
        house({22.23f,0,35.86f},6.68f,9.37f,15.77f,2,.49f);
        for(int i=0;i<6;++i) {
            vec3 at(14.26f,6.39f,13+i*4.5f);
            vane(at,1.98f);
            beam(at+up*.83f,at+north*4.5f+up*.83f,.071f,.081f,dye(Iron));
            beam(at+up*.155f,at+north*4.5f+up*.155f,.051f,.057f,{Iron});
            for(int j=1;j<16;++j) {
                vec3 start=at+north*(4.5f*j/16.f);
                beam(start+up*.151f,start+up*.83f,.027f,.036f,{Iron,.69f});
                if(j%2) {
                    vec3 a=start+up*.49f;
                    for(float sign:{-1.f,1.f}) {
                        vec3 b=a+sign*north*.127f;
                        beam(a-up*.215f,b,.022f,.027f,{Iron});
                        beam(a+up*.215f,b,.022f,.027f,{Iron});
                    }
                }
            }
            world.collision.push_back({at+north*2.25f+up*.424f,{.073f,.848f,4.5f}});
            lantern({16.22f,4.6f,at.z+2.25f},1.03f);
        }
        vane({14.26f,6.39f,40.f},1.98f);
        mesh.finishBatch();
    }

    void houses() {
        // In the near field the street opens into four connected courts.
        // Leave irregular gaps between houses for the cross streets.
        struct Plot { float x,z,w,d,h,hue; int detail; };
        static constexpr Plot plots[]={
            {-13.36f,-2.14f,6.43f,9.3f,10.23f,.03f,2},
            {-9.96f,12.58f,7.27f,8.96f,16.3f,.21f,2},
            {-9.68f,23.33f,9.03f,7.83f,21.13f,.08f,2},
            {-8.91f,31.99f,8.4f,8.87f,18.3f,.18f,2},
            {-14.89f,40.5f,7.89f,9.17f,19.5f,.7f,1},
            {-5.98f,50.9f,8.16f,8.41f,17.4f,.55f,1},
            {6.93f,50.3f,9.6f,8.29f,20.56f,.31f,2},
            {14.91f,46.6f,5.57f,10.9f,11.67f,.8f,1},
            {-5.49f,69.21f,6.2f,9.57f,19.13f,.61f,1},
            {11.6f,82.76f,8.3f,12.1f,15.1f,.2f,1},
            {10.81f,-1.7f,6.12f,11.05f,12.58f,.78f,2},
            {10.32f,-7.72f,10.43f,7.39f,19.76f,.58f,1},
            {-9.57f,-11.88f,9.27f,8.89f,12.56f,.59f,2},
            {-.59f,-21.76f,22.4f,7.93f,17.9f,.26f,1},
            {-22.83f,-1.7f,11,8.06f,9.75f,.49f,1},
            {-25.21f,23.36f,11.72f,11.5f,13.07f,.16f,1},
            {-23.26f,36,8.11f,8.32f,8.1f,.37f,1},
            {-25.44f,61.77f,11.82f,10.9f,12.72f,.24f,1},
            {-22.02f,76.4f,8.2f,11.81f,17.78f,.51f,1},
            {25.12f,62.64f,8.86f,11.51f,15.75f,.37f,1},
            {24.31f,-4.73f,10.9f,13.19f,9.9f,.59f,1},
            {32.51f,10.4f,10.11f,10.32f,12.19f,.43f,1},
            {31.72f,49.29f,11.19f,9.24f,21.98f,.15f,1}
        };
        for(auto plot:plots) house({plot.x,0,plot.z},plot.w,plot.d,plot.h,plot.detail,plot.hue);
        house({-35.84f,0,8.48f},8.38f,8.74f,23.8f,1,.48f,false);
        belfry({-35.84f,23.8f,8.48f},1.59f);
        house({-35.43f,0,42.1f},9.17f,10.66f,19,1,.71f,false);
        cupola({-35.43f,19,42.1f},3.73f,true);
        arcade({-16.5f,0,17.66f},north,east,4.7f,4,3.8f,2.78f);
        arcade({-31,0,67.43f},east,-north,5.36f,9,3.8f,3.45f);
        house({34,0,31},8.05f,9.16f,21.f,1,.13f,false);
        belfry({34,21,31},1.38f);
        house({-24,0,-13},8.05f,8.53f,19.3f,1,.43f,false);
        belfry({-24,19.3f,-13},1.06f);
        mesh.finishBatch();

        // Build a skyline in every direction. Distant buildings use the
        // stucco shader for their openings to keep the solid pass light.
        for(int j=-8;j<=8;++j) for(int i=-8;i<=8;++i) {
            vec3 p(15.f*i+rng.range(-1,1),0,15.f*j+26.f+rng.range(-1,1));
            if(std::abs(i)<3&&std::abs(j)<5) continue;
            if(rng.chance(.16f)) continue;
            float w=rng.range(7.5f,13.15f),d=rng.range(7.41f,13.07f);
            float h=rng.range(7.4f,23.74f);
            bool tower=rng.chance(.147f);
            house(p,w,d,h,0,.62f,!tower);
            if(tower) {
                if(rng.chance(.46f)) cupola(p+up*h,rng.range(1.7f,3.43f),false);
                else belfry(p+up*h,rng.range(.86f,1.62f),false);
            }
        }
        mesh.finishBatch();
    }

    void booth(vec3 p,vec3 u,vec3 n,float w,bool shade) {
        auto dark=dye(Timber,.67f);
        float angle=atan2f(-u.z,u.x);
        box({p+up*.49f,{w,.98f,1.23f},angle},dark,true);
        box({p+up*.96f,{w+.13f,.13f,1.33f},angle},dye(Timber,1.21f));
        for(float s:{-1.f,1.f}) {
            vec3 foot=p+u*s*(w*.5f-.072f)-n*.57f;
            float h=shade?2.91f:rng.range(1.1f,1.92f);
            beam(foot,foot+up*h,.113f,.119f,dark);
            if(shade) {
                vane(foot+up*h,.88f);
                vec3 top=foot+n*1.16f+up*2.58f;
                beam(top,top-up*2.58f,.065f,.087f,dark);
                beam(top,foot+up*h,.113f,.119f,dark);
                lantern(top-n*.14f,.67f);
            }
        }
        if(shade) {
            vec3 beamAt=p+up*2.92f-n*.58f;
            block(beamAt,u*(w+.15f),up*.157f,n*.17f,dark);
            canopy(beamAt,u,n,w+.49f,1.65f,.43f);
        }
        // Open bowls filled with the same pigments as the airborne powder.
        int count=int(w/.58f);
        for(int i=0;i<count;++i) {
            vec3 q=p+u*w*((i+.5f)/count-.5f)+up*1.02f+n*rng.range(-.17f,.17f);
            float r=rng.range(.21f,.31f);
            lathe(q,r,{{0,.47f},{.16f,.56f},{.23f,.54f},{.71f,.96f},{.79f,1.f},{.83f,.91f}},dye(Mosaic),11);
            lathe(q,r,{{.78f,.94f},{1.08f,.48f},{1.23f,.07f},{1.23f,0}},dye(Petal,1.f,rng.next()),11);
        }
    }

    void streetLamp(vec3 base,float s,vec3 axis) {
        auto metal=dye(Iron,.8f);
        lathe(base,s,{{0,.141f},{.24f,.121f},{.36f,.076f},{1.04f,.072f},{1.23f,.045f},
                     {2.89f,.035f},{2.96f,.078f},{3.11f,.039f}},metal,8);
        vec3 cap=base+up*3.1f*s;
        beam(cap-axis*.12f,cap+axis*.86f*s,.049f,.048f,metal);
        beam(cap-up*.54f*s,cap+axis*.51f*s,.044f,.054f,metal);
        vane(cap,.38f*s);
        lantern(cap+axis*.74f*s,1.15f*s);
        world.collision.push_back({base+up*(1.55f*s),vec3(.113f,3.1f,.113f)*s});
    }

    void market() {
        booth({-3.63f,0,7.8f},east,-north,3.2f,true);
        booth({3.31f,0,8.45f},east,-north,2.72f,false);
        streetLamp({-2.74f,0,11.f},.96f,east);
        streetLamp({3.99f,0,13.2f},.86f,-east);
        for(float z:{16.f,21.77f,32.74f,50.16f}) {
            booth({-3.81f,0,z},north,east,rng.range(2.94f,4.36f),rng.chance(.7f));
        }
        for(float z:{16.f,21.43f,33.13f,37.31f})
            booth({10.88f,0,z},north,-east,3.49f,rng.chance(.84f));
        booth({-8.6f,0,-5.f},east,north,5.29f,true);
        for(float x:{-21.f,-16.f,5.8f,13.37f,21.45f}) {
            booth({x,0,-13.8f},east,north,3.75f,true);
            streetLamp({x+2.17f,0,-12.92f},1.26f,north);
        }
        for(float z:{24.3f,34.8f,46.45f,65.27f}) {
            streetLamp({-1.82f,0,z},rng.range(1.18f,1.73f),east);
            streetLamp({1.93f,0,z+1.81f},1.17f,-east);
        }
        mesh.finishBatch();
    }

    void bunting(vec3 a,vec3 b,float sag) {
        cable(a,b,sag,.023f,24);
        int count=int(glm::distance(a,b)/.794f);
        auto line=[&](float t){return glm::mix(a,b,t)-up*(4*t*(1-t)*sag);};
        auto n=normalize(cross(up,b-a));
        for(int i=1;i<count-1;++i) {
            if(rng.chance(.12f)) continue;
            vec3 start=line(float(i)/count),end=line((i+.67f)/count);
            triangle(start,end,(start+end)*.5f-up*rng.range(.55f,1.26f),n,dye(Banner,1,rng.next()));
        }
    }

    void kite(vec3 p,float size,float hue) {
        float a=rng.range(-.73f,.86f);
        vec3 u=vec3(cosf(a),sinf(a),.28f)*size;
        vec3 v=vec3(-sinf(a),cosf(a),.37f)*size;
        vec3 n=normalize(cross(v,u));
        auto silk=dye(Kite,rng.range(.85f,1.33f),hue);
        Finish rim{Kite,.41f,silk.patina,.98f};
        vec3 foot=p-v*.87f;
        for(float side:{-1.f,1.f}) {
            vec3 corner=p+u*side*.57f,spine=p+n*.17f*size;
            triangle(corner,p+v*.54f,spine,n,silk);
            auto lower=silk;
            if(side>0) lower.shade=.62f;
            triangle(spine,corner,foot,n,lower);
            beam(corner,spine,.029f,.034f,rim);
            beam(corner,foot,.022f,.023f,rim);
        }
        // Sweep short lengths of ribbon along a loose, twisting line.
        vec3 prev=foot,width=east*.031f*size;
        for(int i=1;i<=29;++i) {
            float t=i/29.f;
            vec3 q=foot+size*vec3(.39f*sinf(t*8)+.53f*sinf(t*3.f),-t*3.94f,
                                   t*1.72f+.47f*sinf(t*11.f));
            vec3 across=vec3(cosf(t*17),.16f,sinf(t*17))*(size*(.032f+.034f*t));
            quad(prev-width,prev+width,q+across,q-across,n,i%8<3?rim:silk);
            if(i%6==0)
                triangle(q,q+u*.181f-v*.16f,q+u*.22f+v*.045f,n,rim);
            prev=q;
            width=across;
        }
    }

    void swallow(vec3 p,float size) {
        float theta=rng.range(-1.6f,1.6f);
        vec3 x=size*vec3(cosf(theta),rng.range(-.62f,.62f),sinf(theta));
        vec3 z=size*vec3(-sinf(theta),0,cosf(theta));
        Finish bird=dye(Swallow);
        for(float side:{-1.f,1.f}) {
            uint32_t i=point(p+z*.44f,up,{0,0},bird);
            point(p-z*.36f,up,{0,0},bird);
            point(p+x*side*.55f+z*.24f,up,{.51f*size,side},bird);
            point(p+x*side-z*.32f,up,{size,side},bird);
            point(p+x*side*.29f-z*.73f,up,{0,0},bird);
            point(p+x*side*.19f,up,{0,0},bird);
            mesh.indices.insert(mesh.indices.end(),{i,i+1,i+2,i+1,i+2,i+3,i,i+4,i+5});
        }
    }

    void skyLife() {
        cable({-5.01f,12.77f,24.6f},{-4.34f,10.15f,32.4f},1.6f,.027f);
        cable({-5.01f,16.17f,24.6f},{-4.35f,15.1f,32.4f},1.17f,.024f);
        bunting({-7.81f,8.64f,-5.f},{6.41f,9.91f,-4.f},2.12f);
        bunting({-12.14f,9.8f,2.42f},{-20.4f,11.23f,19.f},1.71f);
        bunting({-4.39f,10.04f,51.3f},{4.63f,12.46f,46.6f},2.31f);
        bunting({14.27f,8.36f,13.f},{7.8f,10.4f,3.63f},1.13f);
        bunting({14.25f,8.38f,40.f},{6.31f,16.2f,39.f},3.1f);
        bunting({-21.7f,9.37f,23.24f},{-32.13f,19.f,12.f},2.93f);
        bunting({33.6f,17.42f,28.75f},{21.67f,9.13f,20.44f},2.35f);
        bunting({-7.f,13.2f,70.63f},{7.9f,10.72f,80.74f},3.1f);
        mesh.finishBatch();
        kite({-3.57f,53.42f,51.6f},.59f,.95f);
        kite({-6.4f,34.9f,41.91f},.39f,.97f);
        kite({-2.57f,16.2f,29.3f},.374f,.055f);
        for(int i=0;i<42;++i) {
            float x=rng.range(14.7f,74.f)*(i%2?-1.f:1.f);
            kite({x,rng.range(26.f,63.f),rng.range(-34.f,91.f)},rng.range(.65f,2.1f),rng.next());
        }
        for(int i=0;i<87;++i)
            swallow({rng.range(-58.f,59.f),rng.range(17.2f,50.f),rng.range(-24.f,83.f)},rng.range(.13f,.365f));
        swallow({-2.48f,27.7f,32.f},.249f);
        swallow({-2.3f,9.54f,29.5f},.168f);
        // Curling slivers of paper among the particles of powder.
        for(int i=0;i<2600;++i) {
            vec3 p(rng.range(-34.f,34.f),rng.range(1.41f,39.f),rng.range(-16,77));
            float a=rng.next()*tau,s=rng.range(.014f,.094f);
            vec3 x=vec3(cosf(a),.27f,sinf(a))*s;
            vec3 y=vec3(-sinf(a),rng.range(-1.f,1.f),cosf(a))*.63f*s;
            face(p,x,y,normalize(cross(x,y)),dye(Petal,rng.range(.95f,1.8f),rng.next()));
        }
        for(int i=0;i<2300;++i)
            mesh.sparks.push_back({{rng.range(-68,68),rng.range(-68,68),rng.range(-68,68)},
                -rng.range(.008f,.061f),{.997f,.61f,.31f},rng.next()*tau});
        mesh.finishBatch();
    }

    void sideStreets() {
        // Both wings of the square are visible from the street on wide screens.
        // Set the upper chambers back so the sun can pick out the arcades.
        arcade({-17.86f,0,9.61f},east,-north,4.27f,1,3.8f,4.2f);
        house({-15.67f,6.975f,11.71f},4.75f,4.21f,8.38f,2,.12f,false);
        belfry({-15.67f,15.355f,11.71f},1.48f);
        bunting({-11.21f,9.73f,2.39f},{-14.11f,14.f,9.77f},1.23f);
        bunting({-5.06f,14.4f,19.65f},{-14.8f,16.33f,10.f},2.1f);
        bunting({13.49f,11.37f,3.29f},{21.3f,16.07f,17.41f},1.38f);
        streetLamp({-9.16f,0,5.51f},1.43f,east);
        booth({-11.72f,0,3.58f},east,north,4.21f,true);
        streetLamp({9.41f,0,6.41f},1.27f,-east);
        booth({9.95f,0,4.86f},east,north,3.59f,true);
        mesh.finishBatch();
    }

    void pots(vec3 p,float s) {
        auto ochre=dye(Tiles,.93f);
        auto rim=dye(Bell,.97f);
        lathe(p,s,{{0,.24f},{.16f,.31f},{.54f,.39f},{.65f,.38f},{.82f,.24f},
                    {.93f,.22f},{.95f,.254f},{1,.257f},{1,.211f},{.79f,.206f}},ochre,13);
        lathe(p,s,{{.56f,.396f},{.664f,.387f}},dye(Mosaic),13);
        lathe(p,s,{{.89f,.232f},{.94f,.226f}},rim,13);
        lathe(p,s,{{.91f,.209f},{.92f,0}},dye(Timber,.37f),13);
        for(float side:{-1.f,1.f}) {
            vec3 q=p+east*(s*.38f*side)+up*(s*.69f);
            vec3 grip=q+up*(s*.17f)+east*s*.058f*side;
            beam(q,grip,s*.043f,s*.073f,ochre);
            beam(grip,p+up*s*.89f+east*s*.23f*side,s*.053f,s*.079f,ochre);
        }
        world.collision.push_back({p+up*(s*.48f),vec3(.62f,.96f,.62f)*s});
    }

    void dyeCourt() {
        // A stepped octagonal dye basin at the head of the street.
        vec3 p(-.54f,0,-10.51f);
        auto stone=dye(Limestone,.84f);
        lathe(p,1,{{0,2.38f},{.19f,2.38f},{.21f,2.04f},{.27f,2.04f},
                   {.38f,1.94f},{.71f,1.94f},{.76f,2.02f},{.88f,2.02f},
                   {.88f,1.77f},{.61f,1.77f}},stone,8);
        lathe(p,1,{{.41f,1.96f},{.666f,1.96f}},dye(Mosaic),8);
        lathe(p,1,{{.71f,1.79f},{.71f,.03f}},dye(Petal,.98f,.54f),8);
        for(float angle:{0.f,tau/8}) {
            world.collision.push_back({p+up*.103f,{4.38f,.206f,1.82f},angle,true});
            world.collision.push_back({p+up*.103f,{1.82f,.206f,4.38f},angle,true});
            world.collision.push_back({p+up*.44f,{3.69f,.88f,1.58f},angle});
            world.collision.push_back({p+up*.44f,{1.58f,.88f,3.69f},angle});
        }
        lathe(p,1,{{.71f,.45f},{.96f,.36f},{1.f,.42f},{1.17f,.19f},{1.63f,.16f},
                   {1.86f,.63f},{2.f,1.03f},{2.13f,1.13f},{2.17f,.11f},
                   {2.71f,.12f},{2.87f,.52f},{3.007f,.59f},{3.03f,.06f}},dye(Bell,1.16f),18);
        world.collision.push_back({p+up*1.94f,{1.72f,.42f,1.72f}});
        world.collision.push_back({p+up*1.7f,{.4f,2.61f,.4f}});
        lathe(p,1,{{3.f,.31f},{3.36f,.51f},{3.72f,.29f},{3.91f,.03f}},dye(Lamp),10);
        glimmer(p+up*3.47f,1.19f,.99f);
        for(int i=0;i<8;++i) {
            float a=tau*i/8.f;
            vec3 q=p+vec3(cosf(a),0,sinf(a))*1.76f;
            lathe(q,1,{{.86f,.15f},{.92f,.12f},{1.04f,.16f},{1.17f,.06f},{1.22f,0}},dye(Bell),8);
        }
        bunting({-5.01f,9.33f,-11.72f},{3.56f,10.36f,-17.71f},2.75f);
        bunting({-7.35f,14.f,-17.72f},{6.13f,18.86f,-8.44f},2.1f);
        for(float side:{-1.f,1.f}) {
            streetLamp({side*3.89f,0,-15.27f},1.42f,-east*side);
            canopy({side*3.7f,3.3f,-17.72f},east,north,4.73f,1.76f,.41f);
            for(int i=0;i<3;++i) {
                pots({side*(3.74f-i*.77f),0,-16.97f},rng.range(.64f,1.16f));
                pots({side*(1.9f+.71f*i),0,side>0?7.46f:6.83f},rng.range(.49f,1.02f));
            }
        }
        pots({-1.42f,0,6.11f},1.34f);
        pots({1.33f,0,7.23f},1.05f);
        mesh.finishBatch();
    }

public:
    Quarter(World& w,uint32_t seed):Geometry(w,seed) {}
    void build() {
        world.environment=Environment::Festival;
        world.maxLensShift=.82f;
        world.sunDirection={-.45f,.69f,.78f};
        world.shadowCenter={0,19,30};
        world.views={
            {"The procession",{0,0,0},0,27.5f,false},
            {"The loggia",{16.3f,6.39f,14.4f},-33.f,13.f,false},
            {"Lantern court",{-1.36f,0,29.3f},6.f,10.4f,false},
            {"The bells",{-5.88f,37.6f,49.57f},47.f,6.1f,true},
            {"Above the kites",{38.5f,57.5f,7.3f},-40.f,-28.f,true}
        };
        face({-800,0,-800},east*1600.f,north*1600.f,up,{Paving});
        mesh.finishBatch();
        landmarks();
        houses();
        market();
        skyLife();
        sideStreets();
        dyeCourt();
    }
};
} // namespace

void buildPaintedQuarter(World& world,uint32_t seed) {
    Quarter(world,seed).build();
}
} // namespace worlds
