#include "vr.hpp"

#include <algorithm>
#include <cmath>

namespace worlds {
namespace {
// Change handedness once, then apply the play area's rotation about +Y.
vec3 toWorld(vec3 v,float yaw) {
    float c=cosf(yaw),s=sinf(yaw);
    return {c*v.x-s*v.z,v.y,-s*v.x-c*v.z};
}
float response(float value,float threshold) {
    float t=saturate((value-threshold)/(1.f-threshold));
    // Fine control near the center, full desktop speed at the rim.
    return t*(.45f+.55f*t);
}
} // namespace

void TrackingRig::track(Pilot& pilot,const TrackedViews& views,float turn) {
    vec3 center=(views[0].position+views[1].position)*.5f;
    vec3 front{},right{};
    for(const auto& v:views) {
        front+=v.orientation*vec3(0,0,-1);
        right+=v.orientation*vec3(1,0,0);
    }
    // At the poles use the ear-to-ear axis for walking and strafing.
    // Keep the full binocular direction for flight, even straight up.
    float nextHeading=dot(xz(front),xz(front))<.04f ? atan2f(right.z,right.x) : atan2f(front.x,-front.z);
    gaze=toWorld(glm::normalize(front),-nextHeading);
    // Read back the pilot's yaw in case the cylinder changed charts.
    float yawOffset=pilot.yaw-(calibrated ? heading : nextHeading);
    if(!calibrated) {
        originY=center.y;
        calibrated=true;
    } else {
        vec3 delta=toWorld(center-last,yawOffset);
        pilot.eye+=horizontal(xz(delta));
    }
    heading=nextHeading;
    last=center;
    // Rotate about the current head midpoint, never the tracking origin.
    pilot.yaw=remainderf(heading+yawOffset+turn,tau);
    pilot.pitch=0; // Head pitch is already included in the flight input.
}

Input TrackingRig::flightInput(Input input) const {
    // Feed the vertical component through the same control as manual
    // lift so a held climb continues across the axis in Vespers.
    vec3 aim=gaze*input.move.y;
    input.move={input.move.x+aim.x,aim.z};
    input.lift+=aim.y;
    return input;
}

vec3 TrackingRig::locomotion(vec3 previousEye,const Pilot& pilot,float radius) const {
    // Sample after room-scale tracking, on either side of the simulation
    // step. OpenXR already knows the physical movement of the two eyes.
    vec3 delta=pilot.eye+vec3(0,pilot.eyeOffset,0)-previousEye;
    if(radius>0) {
        if(std::abs(delta.x)>radius) return {}; // discontinuous chart change
        delta.x*=std::max(.04f,1.f-previousEye.y/radius);
    }
    // The reflected yaw matrix in toWorld is its own inverse.
    return toWorld(delta,pilot.yaw-heading);
}

std::array<Camera,2> TrackingRig::cameras(const Pilot& pilot,const TrackedViews& views) const {
    std::array<Camera,2> result;
    vec3 center=pilot.eye+vec3(0,last.y-originY+pilot.eyeOffset,0);
    float yaw=pilot.yaw-heading;
    for(size_t i=0;i<result.size();++i) {
        auto& camera=result[i];
        const auto& view=views[i];
        camera.eye=center+toWorld(view.position-last,yaw);
        camera.right=toWorld(view.orientation*vec3(1,0,0),yaw);
        camera.up=toWorld(view.orientation*vec3(0,1,0),yaw);
        camera.forward=toWorld(view.orientation*vec3(0,0,-1),yaw);
        camera.carHeights=pilot.carHeights;
        vec4 t=glm::tan(view.angles);
        camera.halfTangents=vec2(t.y-t.x,t.w-t.z)*.5f;
        camera.shiftX=-(t.y+t.x)/(t.y-t.x);
        camera.shift=(t.w+t.z)/(t.w-t.z);
        camera.fov=view.angles.w-view.angles.z;
    }
    return result;
}

VRCommands VRControls::sample(const ControllerState& s,bool focused) {
    VRCommands out;
    // Require neutral sticks & triggers on entry and after system menus.
    // Ignore any buttons already held when focus is regained.
    if(!focused || !active) {
        active=focused && glm::length(s.move)<.2f && glm::length(s.turn)<.2f
                       && s.slow<.3f && s.boost<.3f;
        turnReady=active;
        last=s;
        return out;
    }
    float strength=glm::length(s.move);
    if(strength>.15f) out.motion.move=s.move*(response(strength,.15f)/strength);
    out.motion.slow=s.slow>.45f;
    out.motion.boost=s.boost>.45f;
    float x=std::abs(s.turn.x),y=std::abs(s.turn.y);
    if(x<.32f) turnReady=true;
    if(turnReady && x>.72f && x>y) {
        out.snap=std::copysign(tau/12.f,s.turn.x);
        turnReady=false;
    }
    if(y>x) out.motion.lift=std::copysign(response(y,.2f),s.turn.y);
    out.use=s.use && !last.use;
    out.fly=s.fly && !last.fly;
    out.view=s.view && !last.view;
    out.world=s.world && !last.world;
    out.guide=s.guide && !last.guide;
    out.center=s.center && !last.center;
    out.speedStep=int(s.faster && !last.faster)-int(s.slower && !last.slower);
    last=s;
    return out;
}

bool HeadsetRate::observe(int64_t periodNs,float displayHz) {
    if(displayHz>=30 && displayHz<=240) {
        int rate=int(std::lround(displayHz));
        if(rate==current) return false;
        current=rate;
        samples=0;
        return true;
    }
    if(periodNs<=0) return false;
    int rate=int(std::lround(1.e9/double(periodNs)));
    if(rate<30 || rate>240 || rate==current || rate*2==current) {
        samples=0;
        return false;
    }
    if(rate!=candidate) {
        samples=0;
        candidate=rate;
    }
    if(++samples<12) return false;
    current=rate;
    samples=0;
    return true;
}
} // namespace worlds
