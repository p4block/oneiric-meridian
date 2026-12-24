#include "vr.hpp"
#include "foveation.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace worlds;
namespace {
void require(bool ok,const char* why) {
    if(!ok) throw std::runtime_error(why);
}
bool close(vec3 a,vec3 b,float tolerance=1e-4f) {
    return glm::length(a-b)<tolerance;
}
TrackedViews sample(vec3 center,glm::quat pose={1,0,0,0}) {
    TrackedViews views;
    for(int i=0;i<2;++i) {
        views[i].position=center+pose*vec3(i?.032f:-.032f,0,0);
        views[i].orientation=pose;
        views[i].angles={i?-.72f:-.94f,i?.94f:.72f,-.89f,.81f};
    }
    return views;
}
void projection() {
    // Unequal tangent extents, canted displays and roll. The four edges
    // must project to exactly +/-1 irrespective of image aspect ratio.
    auto views=sample({1,1.3f,-2},glm::angleAxis(.41f,vec3(1,0,0))*glm::angleAxis(.2f,vec3(0,0,1)));
    for(int i=0;i<2;++i) views[i].orientation*=glm::angleAxis(i?-.08f:.08f,vec3(0,1,0));
    Pilot p;
    p.eye={3,7,-4};
    p.yaw=-.73f;
    p.pitch=.94f;
    p.bank=.24f;
    p.zoom=1;
    p.bob=.15f;
    p.boost=1;
    TrackingRig rig;
    rig.track(p,views);
    auto eyes=rig.cameras(p,views);
    require(close((eyes[0].eye+eyes[1].eye)*.5f,p.eye),"Artificial head motion in stereo");
    require(std::abs(glm::distance(eyes[0].eye,eyes[1].eye)-.064f)<1e-5f,"IPD changed");
    for(size_t i=0;i<2;++i) {
        const auto& c=eyes[i];
        require(close(cross(c.right,c.up),c.forward),"Invalid eye basis");
        require(c.up.y<.99f && c.forward.y>.3f,"Pitch or roll lost");
        const auto t=glm::tan(views[i].angles);
        const auto clip=c.projection(3.55f);
        auto project=[&](vec3 point) {
            vec4 r=clip*vec4(point,1.f);
            return vec3(r)/r.w;
        };
        for(int x=0;x<2;++x) for(int y=0;y<2;++y) {
            auto ray=c.forward+t[x]*c.right+t[2+y]*c.up;
            require(close(project(c.eye+ray*10.f),vec3(2*x-1,1-2*y,.0048f)),"Asymmetric frustum corner");
        }
        auto center=project(c.eye+c.direction()*24.f);
        require(glm::length(vec2(center))<1e-5f,"Lens center and projected ray disagree");
        require(std::abs(project(c.eye+c.forward*.048f).z-1.f)<.0001f,"Reverse-Z near plane");
    }
}
void foveation() {
    for(uint32_t side:{751u,1503u,1504u,1536u,2048u}) {
        for(uint32_t active=side/2;active<=side;++active) for(bool vertical:{false,true}) {
            int offset=Foveation::inset(side,active,vertical);
            uint32_t end=Foveation::renderExtent(active,offset);
            require(offset>=0 && offset%2==0 && active+offset<=end && end<=side,"Viewport exceeds backing image");
            if(offset) require(end%16==0,"Unaligned Adreno resolve");
        }
    }
    Pilot pilot;
    TrackingRig rig;
    auto views=sample({0,1.66f,0});
    for(size_t e=0;e<2;++e)
        views[e].orientation=glm::angleAxis(e ? -.07f : .07f,vec3(0,1,0));
    rig.track(pilot,views);
    auto eyes=rig.cameras(pilot,views);
    Foveation map(eyes,1.f);
    vec3 axis=glm::normalize(eyes[0].forward+eyes[1].forward);
    for(size_t e=0;e<2;++e) {
        vec4 p=eyes[e].projection(1.f)*vec4(eyes[e].eye+axis*5.f,1.f);
        vec2 center=vec2(p)*(.5f/p.w)+.5f;
        require(glm::length(center-map.lenses[e].center)<1e-5f,"Fovea escaped canted projection");
        for(int i=0;i<32;++i) {
            vec2 dir(cosf(tau*i/32),sinf(tau*i/32));
            auto uv=center+.42f*dir/map.lenses[e].span;
            require(map.rate(uv,vec2(0))==0,"Coarse fragments inside the protected angle");
            for(uint32_t step=16;step<=32;++step) {
                uint32_t size=(47*step)&~1u;
                bool one=Foveation::singleBin(1504,size);
                auto edge=center+(one ? .364f : .42f)*dir/map.lenses[e].span;
                vec2 tile=vec2(16.f/size);
                vec2 offset=vec2(Foveation::inset(1504,size,false),Foveation::inset(1504,size,true))/float(size);
                vec2 midpoint=(glm::floor((edge+offset)/tile)+.5f)*tile-offset;
                require(map.rate(midpoint,tile*.5f,one)==0,"Adaptive scale moved the fovea");
            }
        }
    }
    for(auto& c:eyes) {
        c.forward=axis;
        c.right=glm::normalize(cross(c.up,axis));
        c.shift=c.shiftX=0;
        c.halfTangents=vec2(1);
    }
    Foveation symmetric(eyes,1.f);
    require(symmetric.rate({.5f,.5f},{0,0})==0,"Centre must be full rate");
    require(symmetric.rate({.8f,.5f},{0,0})==4,"Wrong horizontal shading rate");
    require(symmetric.rate({.5f,.8f},{0,0})==1,"Wrong vertical shading rate");
    require(symmetric.rate({.03f,.03f},{0,0})==5,"Corners must be coarse");
    // At the PICO 4's symmetric 95-degree FOV, a single 384 x 368
    // hardware bin must contain every full-density map texel.
    for(auto& c:eyes) c.halfTangents=vec2(tanf(glm::radians(47.5f)));
    Foveation pico(eyes,1.f);
    for(uint32_t step=16;step<=23;++step) {
        uint32_t size=(47*step)&~1u;
        vec2 origin(Foveation::inset(1504,size,false),Foveation::inset(1504,size,true));
        require(Foveation::singleBin(1504,size),"Lost PICO tile alignment");
        require(glm::length(origin+.5f*size-vec2(576,552))<1.5f,"Misplaced PICO fovea");
        for(int y=0;y<1504;y+=16) for(int x=0;x<1504;x+=16) {
            vec2 uv=(vec2(x+8,y+8)-origin)/float(size);
            if(pico.rate(uv,vec2(8.f/size),true)==0)
                require(x>=384 && x<768 && y>=368 && y<736,"Full-density region escaped PICO tile");
        }
    }
    for(uint8_t mask:{0,1,4,5}) {
        auto [x,y]=Foveation::density(mask);
        auto valid=[](int value,bool coarse) {
            return coarse ? (255.f/value>=2 && 255.f/value<2.1f) : value==255;
        };
        require(valid(x,mask&4) && valid(y,mask&1),"Density map lost the requested shading rate");
    }
}
void tracking() {
    Pilot p;
    p.eye={7,eyeHeight,8};
    p.yaw=tau/4;
    TrackingRig rig;
    auto initial=sample({.2f,1.25f,-2});
    rig.track(p,initial);
    auto eyes=rig.cameras(p,initial);
    require(close(eyes[0].forward,{1,0,0}),"Spawn yaw");
    require(close(eyes[1].eye-eyes[0].eye,{0,0,-.064f}),"Crossed eyes");
    auto step=sample({.45f,.85f,-2.5f});
    rig.track(p,step);
    eyes=rig.cameras(p,step);
    vec3 head=(eyes[0].eye+eyes[1].eye)*.5f;
    require(close(head,{7.5f,eyeHeight-.4f,7.75f}),"Room-scale translation, crouch or yaw");
    require(p.eye.y==eyeHeight,"Crouch must not move the player's feet");
    require(close(rig.locomotion(p.eye,p,0),{}),"Room-scale motion counted twice");
    require(close(rig.locomotion(p.eye-vec3(1,.2f,0),p,0),{0,.2f,-1}),"Forward locomotion in LOCAL space");
    require(close(rig.locomotion(p.eye+vec3(0,0,1),p,0),{1,0,0}),"Lateral locomotion in LOCAL space");
    require(close(rig.locomotion(p.eye-vec3(1,0,0),p,2*p.eye.y),{0,0,-.5f}),"Arc length at altitude");
    require(close(rig.locomotion(p.eye-vec3(500,0,0),p,100),{}),"Cylinder wrap must invalidate motion");
    rig.track(p,step,tau/12.f);
    eyes=rig.cameras(p,step);
    require(close((eyes[0].eye+eyes[1].eye)*.5f,head),"Snap turn moved head");
    require(close(eyes[0].forward,{.8660254f,0,-.5f}),"Snap turn direction");
    auto look=sample({.45f,.85f,-2.5f},glm::angleAxis(-tau/4,vec3(0,1,0)));
    rig.track(p,look);
    eyes=rig.cameras(p,look);
    require(close(eyes[0].forward,{-.5f,0,-.8660254f}),"Head rotation sign");
    auto old=p.eye;
    rig.reset();
    rig.track(p,initial);
    eyes=rig.cameras(p,initial);
    require(close((eyes[0].eye+eyes[1].eye)*.5f,old),"Tracking-space reset teleported player");
    require(close(eyes[0].forward,{-.5f,0,-.8660254f}),"Rebase changed heading");
    auto zenith=sample({.2f,1.25f,-2},glm::angleAxis(tau/4,vec3(1,0,0)));
    rig.track(p,zenith);
    require(close(rig.cameras(p,zenith)[0].forward,{0,1,0}),"Vertical gaze");
}
void pitch() {
    // Test a stationary landmark, starting from a nonzero heading and
    // asymmetric eye frusta. Vulkan image coordinates increase downwards.
    Pilot p;
    p.eye={3,eyeHeight,8};
    p.yaw=.87f;
    vec3 center{.2f,1.66f,-2};
    auto yaw=glm::angleAxis(.38f,vec3(0,1,0));
    auto views=sample(center,yaw);
    TrackingRig rig;
    rig.track(p,views);
    auto initial=rig.cameras(p,views);
    for(float a:{.07f,-.21f,.54f,-.58f,0.f}) {
        views=sample(center,yaw*glm::angleAxis(a,vec3(1,0,0)));
        rig.track(p,views);
        auto eyes=rig.cameras(p,views);
        for(int i=0;i<2;++i) {
            const auto& c=eyes[i];
            require(close(c.eye,initial[i].eye),"Pitch translated an eye");
            auto landmark=c.eye+initial[i].forward*10.f;
            vec4 clip=c.projection(1.f)*vec4(landmark,1);
            float expectedY=initial[i].shift+std::tan(a)/initial[i].halfTangents.y;
            require(std::abs(clip.x/clip.w-initial[i].shiftX)<.0001f,"Pitch induced horizontal drift");
            require(std::abs(clip.y/clip.w-expectedY)<.0001f,"Head pitch projected in the wrong direction");
        }
    }
}
void travel() {
    World floor;
    Pilot p;
    p.eye={0,eyeHeight,0};
    p.grounded=true;
    p.bobEnabled=false;
    TrackingRig rig;
    rig.track(p,sample({0,1.3f,0}));
    auto turn=glm::angleAxis(-tau/4,vec3(0,1,0));
    auto views=sample({0,1.3f,0},turn*glm::angleAxis(.98f,vec3(1,0,0)));
    Input forward;
    forward.move.y=1;
    for(int i=0;i<90;++i) {
        rig.track(p,views);
        p.advance(floor,forward,1.f/90.f);
    }
    require(p.eye.x>3.f && std::abs(p.eye.z)<.001f && p.grounded && p.eye.y==eyeHeight,
            "Walking must follow head yaw and stay level");
    p.toggleFlight();
    p.velocity={};
    vec3 start=p.eye;
    for(int i=0;i<72;++i) {
        rig.track(p,views);
        p.advance(floor,rig.flightInput(forward),1.f/72.f);
    }
    require(p.eye.y>eyeHeight+10 && close(glm::normalize(p.eye-start),rig.cameras(p,views)[0].forward),
            "Forward flight must follow the headset");

    // Include a snap turn, roll and canted eyes. Backing up reverses
    // the same path. Strafing and manual lift remain independent.
    for(float pitch:{-.76f,0.f,tau/4,-tau/4}) {
        views=sample({0,1.3f,0},turn*glm::angleAxis(pitch,vec3(1,0,0))*glm::angleAxis(.35f,vec3(0,0,1)));
        for(int i=0;i<2;++i) views[i].orientation*=glm::angleAxis(i?-.08f:.08f,vec3(0,1,0));
        rig.track(p,views,tau/12.f);
        auto eyes=rig.cameras(p,views);
        vec3 gaze=glm::normalize(eyes[0].forward+eyes[1].forward);
        auto fly=[&](Input input) {
            p.velocity={};
            p.advance(floor,rig.flightInput(input),.05f);
            return glm::normalize(p.velocity);
        };
        require(close(fly(forward),gaze),"Gaze and forward flight diverged");
        require(close(fly({.move={0,-1}}),-gaze),"Reverse flight");
        require(close(fly({.move={1,0}}),{cosf(p.yaw),0,-sinf(p.yaw)}),"Strafing changed altitude");
        require(close(fly({.lift=1}),{0,1,0}),"Manual ascent");
    }

    floor.cylinderRadius=100;
    p.eye={0,98,0};
    p.velocity={};
    views=sample({0,1.3f,0},glm::angleAxis(tau/4,vec3(1,0,0)));
    for(int i=0;i<90;++i) {
        rig.track(p,views);
        p.advance(floor,rig.flightInput(forward),1.f/90.f);
    }
    require(p.eye.y<91 && p.velocity.y<0,"Gaze flight stalled at the cylinder axis");
}
void controls() {
    VRControls controls;
    ControllerState s;
    controls.sample(s,true);
    s.move={.08f,-.05f};
    s.turn={.05f,.12f};
    auto cmd=controls.sample(s,true);
    require(cmd.motion.move==vec2(0) && !cmd.snap && !cmd.motion.lift,"Controller drift");
    s.move={0,.5f};
    cmd=controls.sample(s,true);
    require(cmd.motion.move.y>0 && cmd.motion.move.y<.35f,"Stick lacks fine speed control");
    s.move={.8f,.8f};
    s.turn={.9f,.3f};
    s.use=s.fly=s.faster=true;
    cmd=controls.sample(s,true);
    require(std::abs(glm::length(cmd.motion.move)-1.f)<1e-5f,"Diagonal speed");
    require(cmd.snap==tau/12.f && cmd.motion.lift==0,"Snap angle or vertical drift");
    require(cmd.use && cmd.fly && cmd.speedStep==1,"Lost button edge");
    s.turn.x=.52f;
    controls.sample(s,true);
    s.turn.x=.97f;
    cmd=controls.sample(s,true);
    require(!cmd.snap && !cmd.use && !cmd.fly && !cmd.speedStep,"Held input repeated");
    s.turn={-.1f,-1.f};
    cmd=controls.sample(s,true);
    require(cmd.motion.lift==-1.f && !cmd.snap,"Descent");
    s.turn={-1,0};
    require(controls.sample(s,true).snap==-tau/12.f,"Turn did not rearm");
    s.world=true;
    s.boost=1;
    for(bool focus:{false,true,true}) {
        cmd=controls.sample(s,focus);
        require(!cmd.world && !cmd.motion.boost && cmd.motion.move==vec2(0),"Held controls after focus loss");
    }
    controls.sample({},true);
    require(controls.sample(s,true).world,"Controls failed to resume");

    // The pause guide consumes the recenter click to toggle stats. Holding
    // that click through resume must not also recenter the player.
    s={};
    s.guide=true;
    require(controls.sample(s,true).guide,"Missing guide click");
    controls.sample({},false);
    controls.sample({},true);
    s.guide=false;
    s.center=true;
    require(controls.sample(s,true).center,"Missing stats click");
    require(!controls.sample(s,true).center,"Held stats click repeated");
    controls.sample({},false);
    controls.sample(s,true);
    require(!controls.sample(s,true).center,"Held stats click recentered after resume");
    controls.sample({},true);
    require(controls.sample(s,true).center,"Recenter did not rearm");
}
void budget() {
    HeadsetRate rate;
    require(!rate.observe(0) && !rate.observe(16000000),"Transient startup refresh");
    for(int i=0;i<11;++i) require(!rate.observe(11111111),"Unstable refresh");
    require(rate.observe(11111111) && rate.hz()==90,"Failed to detect 90 Hz");
    for(int i=0;i<40;++i) require(!rate.observe(i%2 ? 11111111 : 22222222),"Single late frame changed budget");
    for(int i=0;i<20;++i) require(!rate.observe(22222222),"Half-rate reprojection lowered GPU target");
    for(int i=0;i<12;++i) rate.observe(13888889);
    require(rate.hz()==72,"72 Hz refresh change");
    require(rate.observe(22222222,90.f) && rate.hz()==90,"Native refresh must override reprojection");
}
} // namespace

int main() {
    try {
        projection();
        foveation();
        tracking();
        pitch();
        travel();
        controls();
        budget();
        std::cout<<"Stereo projection, tracking and controller checks passed\n";
    } catch(const std::exception& e) {
        std::cerr<<e.what()<<'\n';
        return 1;
    }
}
