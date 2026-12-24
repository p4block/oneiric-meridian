#include "world.hpp"
#include "frame_pacer.hpp"
#include "resolution.hpp"
#include "../shaders/cloud_grid.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace worlds;
namespace {
void require(bool condition,const char* why) {
    if(!condition) throw std::runtime_error(why);
}
bool close(float a,float b,float tolerance=1e-4f) { return std::abs(a-b)<tolerance; }
void checkCloudAtlas(){
    if constexpr(!mobileGraphics) return;
    constexpr int n=CLOUD_SIDE,pitch=n+2;
    auto rgba=makeCloudMap(671);
    auto paired=makeCloudMap(671,true);
    for(auto image:{&rgba,&paired}) {
        require(image->width==pitch*CLOUD_COLUMNS && image->height==pitch*(n/CLOUD_COLUMNS)
                && image->depth==1,"Invalid cloud atlas dimensions");
    }
    auto read=[](Texels& image,int x,int y,int z) {
        return image.at(z%CLOUD_COLUMNS*pitch+x+1,z/CLOUD_COLUMNS*pitch+y+1);
    };
    for(int z=0;z<n;z++) for(int y=-1;y<=n;y++) for(int x=-1;x<=n;x++) {
        uint32_t a=read(rgba,x,y,z),b=read(rgba,x,y,(z+1)%n);
        require(a==read(rgba,(x+n)%n,(y+n)%n,z),"Cloud atlas gutter does not wrap");
        require(read(paired,x,y,z)==((a&0xffffu)|(b<<16)),"Cloud slices out of order");
    }
}
void step(Pilot& p,const World& world,Input input,int frames,int rate){
    for(int i=0;i<frames;++i) {
        p.advance(world,input,1.f/rate);
        input.jump=false;
    }
}
void checkGeometry(const World& world){
    require(world.views.size()>=2,"Missing vantage points");
    require(!world.mesh.batches.empty(),"Empty world");
    uint32_t first=0;
    for(const auto& batch:world.mesh.batches){
        require(batch.firstIndex==first && batch.indexCount%3==0,"Invalid triangle batch");
        require(batch.radius>0,"Invalid batch bounds");
        for(size_t i=first;i<first+batch.indexCount;++i) {
            uint32_t index=world.mesh.indices.at(i);
            const auto v=world.mesh.vertices.at(index);
            require(batch.stratus==(v.material==Stratus),"Mixed cloud and opaque geometry");
#ifdef WORLDS_MOBILE
            require(batch.coverage==(v.material==Filament),"Mixed filament and opaque geometry");
            if(batch.coverage) {
                require(&batch==&world.mesh.batches.back(),"Filaments must draw after the architecture");
                require(v.uv.x!=0 && (v.uv.y==0 || v.uv.y==1),"Invalid filament dimensions");
            }
#endif
            if(batch.mobileRange>0)
                require(v.material==Brake || v.material==Shale || v.material==Rush || v.material==Chaff,
                        "A detail cutoff would remove a landmark");
            auto check=[&](vec3 p){
                require(glm::length(p-batch.center)<=batch.radius+.001f,"Unbounded or non-finite vertex");
            };
            if(v.material==Carriage){
                auto id=((v.color>>16)&255u)/85u;
                const Lift& pair=world.lifts.at(id/2);
                check(v.position+vec3(0,pair.low,0));
                check(v.position+vec3(0,pair.high,0));
            } else check(v.position);
            require(v.material<MaterialCount,"Unknown material");
        }
        first+=batch.indexCount;
    }
    require(first==world.mesh.indices.size(),"Unbatched geometry");
    for(const Box& box:world.collision) {
        require(glm::all(glm::greaterThan(box.dimensions,vec3(0))),"Invalid collision box");
        vec3 p(3.14f,-5.f,1.f);
        require(glm::length(p-box.local(box.world(p)))<.0002f,"Box transform mismatch");
    }
    for(int i=-1024;i<1024;i+=5) {
        vec2 p(i+.25f,i*.375f);
        if(world.ground.islands.empty())
            require(close(world.ground.height(p),world.ground.height(p+vec2(Terrain::extent*3)),.001f),
                    "Terrain seam");
        auto h=world.ground.baseHeight(p);
        require(h>-225 && h<270,"Unexpected altitude");
    }
}
void checkProjection(const World& w){
    Pilot p;
    require(!p.architectural,"Lens shift enabled on normal gameplay camera");
    for(int angle=-89;angle<=89;++angle) {
        p.pitch=glm::radians(float(angle));
        auto camera=p.camera(65);
        float tangent=tan(camera.fov*.5f);
        vec3 top=normalize(camera.forward+camera.up*(tangent*(camera.shift+1)));
        vec3 bottom=normalize(camera.forward+camera.up*(tangent*(camera.shift-1)));
        require(camera.shift==0 && close(camera.forward.y,sinf(p.pitch)),"Pitch changed the lens");
        require(close(glm::degrees(acosf(dot(top,bottom))),65.f),"Pitch changed vertical field of view");
    }
    for(size_t v=0;v<w.views.size();++v) for(bool lens:{false,true}){
        p.architectural=lens;
        p.reset(w,v);
        require(p.architectural==lens,"View change reset lens");
        vec3 initial=p.eye;
        p.advance(w,{},1.f/60);
        require(glm::length(p.eye-initial)<.0002f,"Spawn inside solid");
        for(float angle : {-89.f,-50.f,-20.f,0.f,18.1f,38.f,86.f}) {
            p.pitch=glm::radians(angle);
            for(float ratio : {.5f,1.f,16.f/9,32.f/9}) {
                auto c=p.camera();
                auto m=c.projection(ratio);
                auto dir=vec3(sinf(p.yaw)*cosf(p.pitch),sinf(p.pitch),cosf(p.yaw)*cosf(p.pitch));
                auto clip=m*vec4(c.eye+dir*7.f,1);
                require(clip.w>0 && clip.z/clip.w>0 && clip.z/clip.w<1,"Invalid depth");
                require(glm::length(vec2(clip)/clip.w)<.0002f,"Camera and flight diverged");
                require(dot(dir,c.direction())>.99999f,"Incorrect centre ray");
                require((m*vec4(c.eye+c.right+dir*5.f,1)).x>0,"View mirrored");
            }
        }
    }
    p.architectural=true;
    p.reset(w,0);
    require(close(p.camera().forward.y,0.f),"Opening verticals are no longer parallel");
    if(w.environment==Environment::Floodplain) {
        vec4 tip=p.camera().projection(960.f/1248)*vec4(-1.6f,102.f,96.f,1.f);
        require(close(tip.y/tip.w,-.902f,.025f),"Relay crown no longer framed");
        return;
    }
    if(w.environment==Environment::Festival) {
        vec4 tip=p.camera().projection(1024.f/2304)*vec4(3.66f,47.674f,60.f,1.f);
        require(close(tip.x/tip.w,.215f,.02f) && close(tip.y/tip.w,-.39f,.02f),
                "The campanile is out of frame");
        return;
    }
    if(w.environment==Environment::Meridian) {
        auto m=p.camera().projection(2.f);
        auto rim=m*vec4(0,296,-766,1),tip=m*vec4(-47,1796,0,1);
        require(close(rim.y/rim.w,.39f,.04f) && tip.y/tip.w<-1,"Meadow composition changed");
        for(int i:{1,2}) {
            p.reset(w,i);
            auto side=p.camera().projection(816.f/1456)*vec4(-47,1796,0,1);
            require(std::abs(side.x/side.w)<.06f && side.y/side.w>-.85f && side.y/side.w<-.5f,
                    "Crown out of frame from the strait");
        }
        return;
    }
    if(w.environment==Environment::Vespers) {
        p.architectural=false;
        auto m=p.camera().projection(32.f/9);
        const auto& first=w.stones.at(0);
        vec4 tip=m*vec4(horizontal(first.center+first.lean)+vec3(0,first.crown({}),0),1);
        vec4 feet=m*vec4(w.ground.surface({1.57f,16.76f}),1);
        require(close(tip.x/tip.w,-.111f,.013f) && close(tip.y/tip.w,-.424f,.037f),
                "The first stone is out of frame");
        require(close(feet.x/feet.w,.043f,.01f) && close(feet.y/feet.w,.374f,.018f),
                "Vespers ridge no longer framed");
        return;
    }
    auto m=p.camera().projection(.5f);
    vec3 foot=w.ground.surface({-.52f,38.4f});
    vec4 projected=m*vec4(foot,1);
    require(close(projected.y/projected.w,.52f,.025f),"Opening ridge no longer framed");
}
void checkAfterimage(const World& world){
    std::cout<<"Afterimage | "<<world.mesh.indices.size()/3<<" triangles | "
             <<world.collision.size()<<" solid shapes\n";
    require(world.environment==Environment::Floodplain,"Wrong environment for the relay");
    require(world.views.size()==5,"Missing relay viewpoints");
    Pilot p;
    Input forward;
    forward.move={0,1};
    forward.boost=true;
    p.reset(world,0);
    require(!world.inWater(p.eye),"Dry causeway makes splashes");
    require(world.inWater(p.eye+vec3(12,0,0)),"Missing water next to causeway");
    require(!world.inWater(p.eye+vec3(12,4,0)),"Dry balcony makes splashes");
    step(p,world,forward,60*14,60);
    std::cout<<"End of causeway | "<<p.eye.x<<", "<<p.eye.y<<", "<<p.eye.z<<"\n";
    require(p.eye.z>106.f,"Causeway entrance obstructed");
    auto corner=Box{{-1.6f,0,96.f},{},-.813f};
    for(int fps:{30,60,240}) for(bool sprint:{false,true}){
        p.reset(world,0);
        p.eye=corner.world({8,eyeHeight,6.55f});
        p.yaw=corner.angle+tau*.25f;
        forward.boost=sprint;
        int frames=int(fps*35.f/(forward.boost?7.9f:4.25f));
        auto traverse=[&](int count){
            for(int i=0;i<count;++i) {
                float height=p.camera().eye.y;
                p.advance(world,forward,1.f/fps);
                require(p.grounded,"Lost contact on stairs");
                require(std::abs(p.camera().eye.y-height)*fps<6.4f,"Abrupt camera step");
            }
        };
        traverse(frames);
        auto top=corner.local(p.eye);
        std::cout<<"Stairs at "<<fps<<" Hz | "<<top.x<<", "<<top.y<<", "<<top.z<<"\n";
        require(top.x>41 && close(top.y,16.2f+eyeHeight,.01f),"Blocked on stair ascent");
        p.yaw+=tau*.5f;
        traverse(frames);
        require(corner.local(p.eye).x<9.5f && close(p.eye.y,eyeHeight,.01f),"Blocked on stair descent");
    }
    // At full boost the flight path crosses all five staggered receiver
    // rings. Their rims must still stop a pilot aiming just above the gap.
    for(float side:{-1.f,1.f}) {
        Box receiver{{115,21.f*1.39f,114},{},.7f};
        p.reset(world,0);
        p.toggleFlight();
        p.pitch=0;
        p.yaw=receiver.angle+(side>0?0:tau*.5f);
        p.eye=receiver.world({0,0,-13.f*side});
        p.flightSpeed=80;
        forward.boost=true;
        step(p,world,forward,4,12);
        require(receiver.local(p.eye).z*side>13.f,"Flight blocked at receiver centre");
        p.eye=receiver.world({0,13.71f*1.39f,-12.f*side});
        p.velocity={};
        step(p,world,forward,4,12);
        require(receiver.local(p.eye).z*side<0.f,"Flight passed through the receiver rim");
    }
}
void checkQuarter(const World& world){
    std::cout<<"The Painted Quarter | "<<world.mesh.indices.size()/3<<" triangles | "
             <<world.collision.size()<<" solid shapes\n";
    require(world.environment==Environment::Festival && world.views.size()==5,
            "Missing festival viewpoints");
    require(!world.resonators.empty() && !world.mesh.sparks.empty(),"Empty bell towers or lanterns");
    Pilot p;
    Input forward;
    forward.move={0,1};
    forward.boost=true;
    p.reset(world,0);
    step(p,world,forward,60*10,60);
    require(p.eye.z>77 && close(p.eye.y,eyeHeight),"Obstruction in the processional street");
    require(!world.inWater(p.eye),"Wet paving in the quarter");
    for(int fps:{30,60,240}) for(bool sprint:{false,true}) for(bool ascending:{false,true}) {
        p.reset(world,ascending?0:1);
        p.eye.x=16.3f;
        p.eye.z=ascending?-1.f:14.4f;
        p.yaw=ascending?0.f:tau*.5f;
        forward.boost=sprint;
        for(int i=0;i<int(15.75f*fps/(sprint?7.9f:4.25f));++i) {
            float y=p.camera().eye.y;
            p.advance(world,forward,1.f/fps);
            require(p.grounded,"Lost contact on loggia stairs");
            require(std::abs(p.camera().eye.y-y)*fps<6.4f,"Abrupt loggia step");
        }
        require(close(p.eye.y,eyeHeight+(ascending?6.39f:0.f),.001f),"Blocked loggia stairs");
        require(ascending?p.eye.z>13.7f:p.eye.z<0.f,"Could not cross the loggia landing");
    }
    // At maximum flight speed, aim through the main arch and then at
    // the same point above it. The upper gallery must stop the second run.
    for(bool high:{false,true}) {
        p.reset(world,0);
        p.toggleFlight();
        p.pitch=0;
        p.eye={0,high?9.8f:4.7f,30};
        p.flightSpeed=80;
        forward.boost=true;
        step(p,world,forward,2,12);
        require(high?p.eye.z<39.f:p.eye.z>44.f,"Incorrect vault collision");
    }
    // The volume shader skips empty space using the red channel. Check
    // that packing nearby illumination never overwrites a nonempty cell.
    auto field=makePigments(world);
    auto& dye=field.pigments;
    auto& light=field.lighting;
    require(light.width==128 && light.height==80 && light.depth==160 &&
            dye.width==2*light.width && dye.height==2*light.height && dye.depth==2*light.depth,
            "Festival volume no longer matches the shader bounds");
    size_t occupied=0;
    for(int z=0;z<dye.depth;++z) for(int y=0;y<dye.height;++y) for(int x=0;x<dye.width;++x) {
        if(dye.at(x,y,z)>>24) {
            ++occupied;
            require((light.at(x/2,y/2,z/2)&255)==0,"Skipped a cell containing powder");
        }
    }
    require(occupied>10000 && (light.at(0,0,0)&255)>3,"Empty-space map is degenerate");
    require(std::any_of(light.data.begin(),light.data.end(),[](auto p){return (p&0xff00)!=0;}),
            "Missing lantern lights");
}
void checkControls(World& w) {
    // A flat test field separates controller integration from terrain changes.
    w.collision.clear();
    std::fill(w.ground.elevation.begin(),w.ground.elevation.end(),0.f);
    std::fill(w.ground.relief.data.begin(),w.ground.relief.data.end(),0x80808080u);
    const float ground=w.ground.height({0,0})+eyeHeight;
    Input forward;
    forward.move={0,1};
    Pilot p;
    float minDist=1e4f,maxDist=0;
    for(int rate:{30,60,144,240,480}) {
        p.reset(w,0);
        step(p,w,{},rate*2,rate);
        require(p.grounded && p.eye.z==0 && p.velocity.y==0,"Idle drift");
        step(p,w,forward,rate*2,rate);
        float travelled=p.eye.z;
        minDist=std::min(travelled,minDist);
        maxDist=std::max(travelled,maxDist);
        require(close(p.velocity.z,4.25f,.002f) && p.footsteps>4,"Walking did not reach speed");
        step(p,w,{},rate,rate);
        require(std::abs(p.velocity.z)<.001f && p.eye.z-travelled<.26f,"Sticky braking");
        auto stationary=p.eye;
        Input jump;
        jump.jump=true;
        float apex=ground;
        for(int i=0;i<rate;++i) {
            p.advance(w,jump,1.f/rate);
            jump.jump=false;
            apex=std::max(apex,p.eye.y);
        }
        require(apex-ground>.91f && apex-ground<1.01f,"Jump apex depends on framerate");
        require(p.grounded && close(p.eye.y,ground) && close(p.eye.z,stationary.z),"Landing drift");
        p.reset(w,0);
        Input diagonal=forward;
        diagonal.move.x=1;
        step(p,w,diagonal,rate*2,rate);
        require(close(glm::length(xz(p.eye)),travelled,.003f),"Diagonal speed boost");
        p.toggleFlight();
        vec3 start=p.eye;
        vec3 dir=p.camera().direction();
        step(p,w,forward,rate,rate);
        require(p.eye.y>ground+3.f && dot(dir,glm::normalize(p.eye-start))>.985f,"Flight direction");
        step(p,w,{},rate,rate);
        require(glm::length(p.velocity)<.01f,"Flight did not brake");
        p.toggleFlight();
        step(p,w,{},rate*2,rate);
        require(p.grounded && close(p.eye.y,ground),"Switching to walk did not land");
    }
    require(maxDist-minDist<.019f,"Movement varies with framerate");
    std::cout<<"Walk across 30 to 480 Hz | "<<minDist<<" to "<<maxDist<<" m in 2 s\n";

    // A very thin slab catches tunnelling when flying with full boost.
    w.collision={{{0,9,10},{18,18,.05f},0}};
    p.reset(w,0);
    p.toggleFlight();
    p.pitch=0;
    p.flightSpeed=80;
    forward.boost=true;
    step(p,w,forward,25,15);
    std::cout << "Braking at thin wall | " << p.eye.z << " m\n";
    require(p.eye.z<9.72f && p.eye.z>9.6f,"Tunnelling through wall");
    w.collision={{{0,12,0},{22,1,22},.45f}};
    p.reset(w,0);
    p.toggleFlight();
    p.flightSpeed=80;
    Input up;
    up.boost=true; up.lift=1;
    step(p,w,up,12,20);
    require(close(p.eye.y,11.37f,.01f),"Ceiling penetration");
    p.eye={0,15,0};
    p.toggleFlight();
    step(p,w,{},120,60);
    require(p.grounded && close(p.eye.y,12.5f+eyeHeight,.01f),"Cannot land on roof");
    step(p,w,forward,4*60,60);
    require(p.grounded && close(p.eye.y,ground,.01f),"Cannot walk off roof");
}
void checkMeridian(const World& world){
    std::cout<<"The White Meridian | "<<world.mesh.indices.size()/3<<" triangles | "
             <<world.prisms.size()<<" convex solids\n";
    require(world.environment==Environment::Meridian && world.lifts.size()==2,"Missing lift stops");
    require(world.views.size()==5 && !world.ground.islands.empty(),"Missing island views");
    for(auto& solid:world.prisms){
        require(solid.bottom<solid.top && solid.planes.size()>=3,"Invalid solid");
        for(auto plane:solid.planes) require(close(length(vec2(plane)),1.f),"Invalid prism plane");
    }
    require(world.inWater({2350,eyeHeight,0}),"Missing tidal shallows");
    require(!world.inWater({2350,12,0}),"Splash above waterline");
    for(const auto& v:world.mesh.vertices) if(v.material==Grassland)
        require(close(world.ground.height(xz(v.position)),v.position.y,.002f) ||
                world.ground.height(xz(v.position))>v.position.y,"Island collision below mesh");
    Pilot p;
    p.reset(world,0);
    auto travel=[&](vec2 target){
        int frames=0;
        Input run;
        run.boost=true;
        while(length(xz(p.eye)-target)>.49f && ++frames<12000){
            run.move=normalize(target-xz(p.eye));
            p.advance(world,run,1.f/60);
        }
        step(p,world,{},45,60);
        require(frames<12000 && length(xz(p.eye)-target)<.35f,"Access to lift blocked");
    };
    auto ride=[&](int i,int lane,int rate){
        const auto& lift=world.lifts[i];
        int direction=p.liftHere(world);
        require(direction && p.useLift(world),"Lift did not respond");
        require(!p.useLift(world) && !p.liftHere(world),"Reversed a moving lift");
        int startSteps=p.footsteps;
        for(int j=0;j<int((lift.duration+.06f)*rate);++j){
            float start=p.eye.y;
            p.advance(world,{},1.f/rate);
            require((p.eye.y-start)*direction>=0 && p.grounded,"Lift ride jolted");
            require(close(p.eye.y,p.carHeights[2*i+lane]+eyeHeight,.001f),"Lost footing on lift");
            require(close(p.carHeights[2*i]+p.carHeights[2*i+1],lift.low+lift.high,.001f),
                    "Lift carriages out of sync");
        }
        require(p.liftHere(world)==-direction && p.footsteps==startSteps,"Failed to dock");
    };
    require(!p.useLift(world),"Called lift from outside");
    // At the upper stop the automatic gate must block the empty shaft.
    // A player approaching from the other side is guided around the well.
    Input straight;
    straight.move.y=1;
    straight.boost=true;
    p.reset(world,3);
    p.eye.z=-247.f;
    p.yaw=tau*.5f;
    step(p,world,straight,180,60);
    require(p.grounded && p.eye.z>-257.5f && p.eye.z<-256.f,"Unprotected lift opening");
    p.reset(world,3);
    p.eye.z=-299.f;
    step(p,world,straight,480,60);
    require(p.grounded && p.eye.z>-259.f && p.eye.y>297.f,"Could not bypass the shaft on foot");
    p.reset(world,0);
    travel(world.lifts[0].first);
    ride(0,0,60);
    travel({0,-92});
    travel({-64,-92});
    travel(world.lifts[1].first);
    ride(1,0,60);
    travel({-64,-70});
    require(p.grounded && close(p.eye.y,1470+eyeHeight,.001f),"Unable to exit at observatory");
    for(int rate:{30,240}) for(int i:{0,1}) for(int lane:{0,1}){
        const auto& lift=world.lifts[i];
        p.reset(world,0);
        p.eye=horizontal(lift.center(lane))+vec3(0,(lane?lift.high:lift.low)+eyeHeight,0);
        ride(i,lane,rate);
        ride(i,lane,rate);
        p.toggleFlight();
        require(!p.useLift(world),"Lift fired in flight");
    }
    p.reset(world,4);
    p.eye={0,284,-901};
    p.yaw=p.pitch=0;
    Input run;
    run.boost=true;
    run.move.y=1;
    step(p,world,run,33,15);
    require(p.eye.z< -767 && p.eye.z> -769,"Flew through the platform rim");
}
void checkVespers(const World& world) {
    std::cout<<"Vespers | "<<world.mesh.indices.size()/3<<" triangles | "
             <<world.stones.size()<<" standing stones\n";
    require(world.environment==Environment::Vespers && world.stones.size()>20,
            "The procession is incomplete");
    require(world.views.size()==5 && !world.views[0].flying && world.views[4].flying,
            "Missing ground or flight perspectives");
    require(world.mesh.shadowIndexCount>0 && world.mesh.shadowIndexCount<world.mesh.indices.size(),
            "Airborne fragments in stationary shadows");
    float r=world.cylinderRadius;
    require(r>0.f && !world.inWater({}),"Missing cylinder or dry ground");
    for(int z=-120;z<=120;++z){
        vec2 p(-r*tau*.5f,z+.75f);
        require(close(world.ground.height(p),world.ground.height(p+vec2(r*tau,0)),.001f),
                "Different heights across the back meridian");
    }
    Pilot p;
    Input straight;
    straight.move.y=1;
    for(int rate:{30,240}){
        p.reset(world,0);
        step(p,world,straight,rate*14,rate);
        require(p.eye.z>58 && p.grounded && p.footsteps>45,"Could not walk up the ridge");
        // Head into the first stone at maximum flight speed from its
        // narrow side. There must be no ledges between vertical slices.
        const auto& s=world.stones.front();
        p.reset(world,4);
        p.eye=horizontal(s.center-s.across()*26.f)+vec3(0,s.bottom+s.height*.54f,0);
        p.yaw=atan2f(s.across().x,s.across().y);
        p.pitch=0;
        p.flightSpeed=80;
        Input fly=straight;
        fly.boost=true;
        step(p,world,fly,rate/2,rate);
        float distance=dot(s.center-xz(p.eye),s.across());
        require(distance>4 && distance<7,"Flew through a tapered stone");
        p.reset(world,4);
        p.eye={tau*r*.5f-1,200,0};
        p.yaw=tau*.25f;
        p.pitch=0;
        step(p,world,straight,rate,rate);
        require(p.eye.x<0 && p.eye.x+tau*r*.5f<20,"Did not wrap at the back meridian");
        p.reset(world,4);
        p.eye={0,r-2,0};
        Input lift;
        lift.lift=1;
        step(p,world,lift,rate,rate);
        require(close(std::abs(p.eye.x),tau*r*.5f,.01f) && p.eye.y<r-9 && p.velocity.y<0,
                "Held rise oscillates on the cylinder axis");

        // Fly one complete orbit in a bare cylinder at constant speed.
        // At altitude the physical circumference is smaller than the map.
        World cylinder;
        cylinder.cylinderRadius=r;
        p.reset(world,0);
        p.toggleFlight();
        p.eye.y=60.f;
        p.velocity.x=(r-p.eye.y)*tau/100.f;
        p.flightSpeed=p.velocity.x/3.8f;
        Input east;
        east.move.x=1;
        east.boost=true;
        step(p,cylinder,east,100*rate,rate);
        require(glm::length(p.eye-vec3(0,60,0))<.03f,"Drift after a circuit of the cylinder");
    }
    for(const auto& stone:world.stones){
        auto q=stone.sizeAt(1.f)*vec2(.34f,-.21f);
        float top=stone.crown(q);
        p.reset(world,4);
        p.eye=horizontal(stone.center+stone.lean+q.x*stone.axis+q.y*stone.across())+
              vec3(0,top+eyeHeight+5.f,0);
        p.toggleFlight();
        step(p,world,{},90,60);
        require(p.grounded && close(p.eye.y,top+eyeHeight,.01f),"Unable to land on a crown");
    }
}
void checkPacing() {
    require(frameLimit(240,239.761f,false)==239.761f,"Ignored fractional display refresh");
    require(frameLimit(0,144,false)==144,"Missing default display limit");
    require(frameLimit(120,240,false)==120,"Ignored lower FPS cap");
    require(frameLimit(240,0,false)==240,"Lost FPS cap when refresh is unknown");
    require(frameLimit(240,144,true)==0,"Uncapped mode still limited");
    FramePacer off(0);
    require(off.delayNs(0)==0 && off.delayNs(10)==0,"Disabled cap delayed a frame");
    FramePacer cap(240);
    constexpr uint64_t interval=4'166'667;
    require(cap.delayNs(0)==0,"Delayed first frame");
    require(cap.delayNs(1'000'000)==interval-1'000'000,"Ignored time spent rendering");
    require(cap.delayNs(interval+1'020'000)==interval-1'020'000,"Sleep overshoot accumulated");
    require(cap.delayNs(3*interval)==0,"Double wait after VSync");
    require(cap.delayNs(100*interval)==0,"Extra wait after stall");
    require(cap.delayNs(100*interval+500'000)==interval-500'000,"Catch-up burst after stall");
}
void checkScaling() {
    Resolution r;
    r.reset(1.f,240.f);
    for(int i=0;i<96;++i) r.sample(i%18==0 ? 120. : 3.1,.4);
    require(r.scale()==1.f,"Resolution dips on outliers");
    for(int i=0;i<240;++i) r.sample(8.,1.);
    require(r.scale()==.5f,"Resolution did not hit lower bound");
    for(int i=0;i<1296;++i) r.sample(.95,.25);
    require(r.scale()==1.f,"Resolution never recovered");
    r.reset(1.f,84.f,.625f);
    require(r.scale()==.625f,"Adaptive startup lost its initial scale");
    for(int i=0;i<1000;++i) r.sample(3.,1.);
    require(r.scale()==1.f,"Startup scale limited adaptive recovery");
    r.reset(.55f,84.f,.625f);
    require(r.scale()==.55f,"Startup exceeded the chosen ceiling");
    r.reset(.8f,0.f,.625f);
    for(int i=0;i<72;++i) r.sample(190.,12.);
    require(r.scale()==.8f,"Fixed scale changed");
}
} // namespace
int main(){
    try {
        auto world=createWorld(catalog().front());
        checkGeometry(world);
        checkProjection(world);
        checkControls(world);
        auto afterimage=createWorld(catalog()[1]);
        checkGeometry(afterimage);
        checkProjection(afterimage);
        checkAfterimage(afterimage);
        auto quarter=createWorld(catalog()[2]);
        checkGeometry(quarter);
        checkProjection(quarter);
        checkQuarter(quarter);
        auto meridian=createWorld(catalog()[3]);
        checkGeometry(meridian);
        checkProjection(meridian);
        checkMeridian(meridian);
        auto vespers=createWorld(catalog()[4]);
        checkGeometry(vespers);
        checkProjection(vespers);
        checkVespers(vespers);
        checkCloudAtlas();
        checkPacing();
        checkScaling();
        std::cout<<"Geometry, projection, motion, collision, frame pacing and frame budget OK\n";
    }catch(const std::exception& e){ std::cerr<<e.what()<<"\n"; return 1; }
}
