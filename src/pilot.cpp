#include "world.hpp"

#include <algorithm>
#include <cmath>

namespace worlds {
namespace {
constexpr float radius = .28f;
constexpr float head = .13f;
constexpr float gravity = 22.f;
float ease(float rate, float dt) { return 1.f-expf(-rate*dt); }
struct Footing {
    bool canStep,stair=false;
    float below=-1.e6f;
};
void constrain(const Box& box, vec3& eye, vec3& velocity, bool& onGround, Footing& foot) {
    vec3 half = box.dimensions*.5f;
    float step=box.step && foot.canStep ? .235f : 0.f;
    if (eye.y-eyeHeight > box.center.y+half.y+step || eye.y+head < box.center.y-half.y) return;
    vec2 d=xz(eye-box.center);
    float bound=half.x+half.z+radius;
    if (std::abs(d.x)>bound || std::abs(d.y)>bound) return;
    vec3 p = box.local(eye);
    vec3 depth = half + vec3(radius,0,radius) - glm::abs(p);
    if (depth.x<=0 || depth.z<=0) return;
    float up = half.y - (p.y-eyeHeight);
    float down = half.y + (p.y+head);
    if(up<0 && step>0) {
        foot.below=std::max(foot.below,box.center.y+half.y+eyeHeight);
        return;
    }
    if ((up<=glm::min(depth.x,depth.z) || up<step) && up<down) {
        eye.y += up;
        velocity.y=glm::max(0.f,velocity.y);
        onGround=true;
        foot.stair|=box.step;
    } else if (down<=glm::min(depth.x,depth.z)) {
        eye.y-=down;
        velocity.y=glm::min(0.f,velocity.y);
    } else {
        vec3 n=depth.x<depth.z ? box.right()*(p.x<0 ? -1.f : 1.f)
                              : box.forward()*(p.z<0 ? -1.f : 1.f);
        eye+=n*glm::min(depth.x,depth.z);
        velocity-=n*glm::min(0.f,dot(n,velocity));
    }
}
void constrain(const Prism& solid,vec3& eye,vec3& velocity,bool& grounded) {
    float rise=solid.top+eyeHeight-eye.y;
    float drop=eye.y+head-solid.bottom;
    if(rise<0 || drop<0) return;
    vec2 p=xz(eye);
    if(glm::any(glm::greaterThan(glm::abs(p-solid.center),solid.half+radius))) return;
    float nearest=1.e7f;
    vec3 n{};
    for(auto wall:solid.planes) {
        float penetration=wall.z+radius-dot(vec2(wall),p);
        if(penetration<=0) return;
        if(penetration<nearest) {
            nearest=penetration;
            n=horizontal(vec2(wall));
        }
    }
    if(rise<=nearest && rise<drop) {
        eye.y=solid.top+eyeHeight;
        velocity.y=std::max(0.f,velocity.y);
        grounded=true;
    } else if(drop<=nearest) {
        eye.y=solid.bottom-head;
        velocity.y=std::min(0.f,velocity.y);
    } else {
        eye+=n*nearest;
        velocity-=n*glm::min(0.f,dot(n,velocity));
    }
}
void constrain(const StandingStone& stone,vec3& eye,vec3& velocity,bool& grounded) {
    float feet=eye.y-eyeHeight;
    if(feet>stone.bottom+stone.height+5.f || eye.y+head<stone.bottom) return;
    vec2 d=xz(eye)-stone.center;
    float bound=stone.half.x+stone.half.y+glm::length(stone.lean)+radius;
    if(dot(d,d)>bound*bound) return;
    auto local=[&](vec2 v) { return vec2(dot(v,stone.axis),dot(v,stone.across())); };
    float top=stone.crown(local(d-stone.lean));
    if(feet>top) return;
    float t=saturate((feet-stone.bottom)/(top-stone.bottom));
    vec2 p=local(d-stone.lean*t);
    vec2 size=stone.sizeAt(t);
    vec2 extent=size-glm::abs(p);
    float cut=std::min({size.x*.34f,size.y*.34f,.47f});
    float diagonal=(extent.x+extent.y-cut)*.70710678f;
    float wall=std::min({extent.x,extent.y,diagonal});
    float depth=wall+radius;
    if(depth<=0) return;
    if(top-feet<=depth) {
        eye.y=top+eyeHeight;
        velocity.y=std::max(0.f,velocity.y);
        grounded=true;
    }else{
        vec2 u=(p.x<0?-1.f:1.f)*stone.axis;
        vec2 v=(p.y<0?-1.f:1.f)*stone.across();
        vec3 n=horizontal(wall==diagonal?(u+v)*.70710678f:wall==extent.x?u:v);
        eye+=n*depth;
        velocity-=n*glm::min(0.f,dot(n,velocity));
    }
}
int standingOn(const Pilot& p,const Lift& lift,int index) {
    if(!p.grounded || p.flying) return -1;
    for(int lane=0;lane<2;++lane) {
        if(std::abs(p.eye.y-eyeHeight-p.carHeights[2*index+lane])>.025f) continue;
        vec2 delta=glm::abs(xz(p.eye)-lift.center(lane));
        if(std::max(delta.x,delta.y)<5.91f) return lane;
    }
    return -1;
}
} // namespace

mat4 Camera::projection(float aspect) const {
    // Infinite, reversed Z keeps a book-sized feature sharp on a structure
    // hundreds of metres away, even with a very close near plane.
    mat4 p(0.f);
    if(halfTangents.x>0.f) {
        p[0][0]=1.f/halfTangents.x;
        p[1][1]=-1.f/halfTangents.y;
        p[2][0]=shiftX;
    } else {
        const float fy = 1.f/tanf(.5f*fov);
        p[0][0]=fy/aspect;
        p[1][1]=-fy;
    }
    p[2][1]=shift;
    p[2][3]=1.f;
    p[3][2]=.048f;
    mat4 view=glm::transpose(mat4(vec4(right, -dot(eye,right)), vec4(up, -dot(eye,up)),
                                   vec4(forward, -dot(eye,forward)), vec4(0,0,0,1)));
    return p*view;
}

void Pilot::reset(const World& world, size_t index) {
    const auto& view=world.views.at(index);
    bool useBob=bobEnabled;
    bool useShift=architectural;
    *this=Pilot{};
    bobEnabled=useBob;
    architectural=useShift;
    maxLensShift=world.maxLensShift;
    flightSpeed=world.flightSpeed;
    for(size_t i=0;i<world.lifts.size();++i) {
        carHeights[2*i]=world.lifts[i].low;
        carHeights[2*i+1]=world.lifts[i].high;
    }
    eye=view.position;
    flying=view.flying;
    grounded=!flying;
    if (!flying) eye.y+=world.ground.height(xz(eye))+eyeHeight;
    yaw=glm::radians(view.yaw);
    pitch=glm::radians(view.pitch);
}

void Pilot::look(vec2 delta) {
    yaw = remainderf(yaw+delta.x*(1.f-.67f*zoom),tau);
    pitch = glm::clamp(pitch-delta.y*(1.f-.67f*zoom), -1.561f, 1.561f);
}

void Pilot::toggleFlight() {
    flying=!flying;
    reverseLift=false;
    grounded=false;
    grace=jumpQueue=0;
    if (!flying) {
        velocity.y=glm::clamp(velocity.y,-18.f,4.2f);
        float speed = glm::length(xz(velocity));
        if(speed>9.f) {
            velocity.x*=9.f/speed;
            velocity.z*=9.f/speed;
        }
    }
}

int Pilot::liftHere(const World& world) const {
    for(size_t i=0;i<world.lifts.size();++i) {
        if(liftDirection[i]) continue;
        int lane=standingOn(*this,world.lifts[i],int(i));
        if(lane>=0) return liftPhase[i]==float(lane)?1:-1;
    }
    return 0;
}
bool Pilot::useLift(const World& world) {
    for(size_t i=0;i<world.lifts.size();++i) {
        if(liftDirection[i] || standingOn(*this,world.lifts[i],int(i))<0) continue;
        liftDirection[i]=liftPhase[i]<.5f?1:-1;
        return true;
    }
    return false;
}

void Pilot::advance(const World& world, Input input, float dt) {
    if (input.jump && !flying) jumpQueue=.14f;
    if (dot(input.move,input.move)>1) input.move=glm::normalize(input.move);
    // A speed-dependent cap keeps the camera from tunnelling through the
    // platforms at top speed. Substeps also keep jumps independent of FPS.
    dt=glm::clamp(dt,0.f,.1f);
    float current=glm::length(velocity);
    float target=flightSpeed*(input.slow ? .18f : input.boost ? 3.8f : 1.f);
    float upper=flying ? glm::max(current,glm::mix(current,target,ease(5.3f,dt)))
                       : current+gravity*dt+9.f;
    float rate=glm::max(160.f,upper/(radius*.68f));
    int steps=std::max(1,int(ceilf(dt*rate)));
    for (int i=0;i<steps;++i) simulate(world,input,dt/steps);
}

void Pilot::simulate(const World& world, Input input, float dt) {
    float s=sinf(yaw), c=cosf(yaw);
    vec3 forward(s,0,c), right(c,0,-s);
    const bool running=input.boost && !input.slow;
    float speed=input.slow ? 1.55f : (running ? 7.9f : 4.25f);
    // Carry the rider before integrating their own motion, so the lift
    // never adds walking bob, landing impulse or a sprint FOV change.
    for(size_t i=0;i<world.lifts.size();++i) if(liftDirection[i]) {
        auto& lift=world.lifts[i];
        int lane=standingOn(*this,lift,int(i));
        // Evaluate in double to avoid sub-millimetre reversals at the
        // ends of the kilometre-long express ride.
        auto t=std::clamp(liftPhase[i]+double(dt)*liftDirection[i]/lift.duration,0.,1.);
        liftPhase[i]=t;
        double travel=(lift.high-lift.low)*t*t*t*(t*(t*6.-15.)+10.);
        carHeights[2*i]=float(lift.low+travel);
        carHeights[2*i+1]=float(lift.high-travel);
        if(lane>=0) eye.y=carHeights[2*i+lane]+eyeHeight;
        if(t==0 || t==1) liftDirection[i]=0;
    }
    vec3 prior=eye;
    bool wasGrounded=grounded;
    if (flying) {
        if(input.lift<=0) reverseLift=false;
        if(reverseLift) input.lift=-input.lift;
        vec3 aim=forward*cosf(pitch)+vec3(0,sinf(pitch),0);
        vec3 direction=aim*input.move.y+right*input.move.x+vec3(0,input.lift,0);
        speed=flightSpeed*(input.slow ? .18f : running ? 3.8f : 1.f);
        vec3 target=direction*(speed/glm::max(1.f,glm::length(direction)));
        velocity=glm::mix(velocity,target,ease(dot(direction,direction)>.001f ? 5.3f : 7.7f,dt));
    } else {
        if (grounded) grace=.094f;
        else grace-=dt;
        if (jumpQueue>0 && grace>0) {
            velocity.y=6.55f;
            grounded=false;
            grace=jumpQueue=0.f;
        }
        jumpQueue-=dt;
        vec3 wanted=(forward*input.move.y+right*input.move.x)*speed;
        wanted.y=velocity.y;
        float rate=grounded ? (dot(input.move,input.move)>.0001f ? 13.f : 18.f) : 3.4f;
        velocity=glm::mix(velocity,wanted,ease(rate,dt));
        velocity.y=glm::max(-52.f, velocity.y-gravity*dt);
    }
    if(float r=world.cylinderRadius;r>0.f){
        // The surface chart uses arc metres. Compensate for the shorter
        // circumference at altitude and wrap only at the opposite meridian.
        float arcScale=r/std::max(r*.04f,r-eye.y);
        // A circuit takes hundreds of thousands of small steps. Carry the
        // part rounded off at each addition into the next integration.
        vec3 move=velocity*vec3(arcScale,1,1)*dt+travelRemainder;
        eye+=move;
        travelRemainder=move-(eye-prior);
        if(eye.y>r) {
            // At the axis the local vertical reverses. Keep travelling
            // the same way until the player releases the rise control.
            reverseLift=input.lift>0;
            eye.x+=r*tau*.5f;
            eye.y=2*r-eye.y;
            travelRemainder.y=-travelRemainder.y;
            velocity.x=-velocity.x;
            velocity.y=-velocity.y;
            yaw=-yaw;
            pitch=-pitch;
        }
        eye.x=remainderf(eye.x,tau*r);
    }else eye+=velocity*dt;
    grounded=false;
    Footing foot{wasGrounded && !flying && velocity.y<=0.f};
    for(auto& solid:world.prisms) constrain(solid,eye,velocity,grounded);
    for(auto& stone:world.stones) constrain(stone,eye,velocity,grounded);
    for (auto& b : world.collision) constrain(b,eye,velocity,grounded,foot);
    for(size_t i=0;i<world.lifts.size();++i){
        const auto& lift=world.lifts[i];
        for(int lane=0;lane<2;++lane){
            float y=carHeights[2*i+lane];
            constrain(lift.car(lane,y),eye,velocity,grounded,foot);
            for(float side:{-1.f,1.f}){
                Box rail{horizontal(lift.center(lane))+vec3(5.8f*side,y+.437f,0),{.13f,.874f,11.71f}};
                constrain(rail,eye,velocity,grounded,foot);
            }
            Box barrier=lift.gate(lane);
            barrier.center.y+=lift.gateTravel(y);
            constrain(barrier,eye,velocity,grounded,foot);
        }
    }
    if(!grounded && foot.below>eye.y-.235f) {
        eye.y=foot.below;
        velocity.y=0.f;
        foot.stair=grounded=true;
    }
    float floor=world.ground.height(xz(eye))+eyeHeight;
    if (eye.y<=floor || (!flying && wasGrounded && !grounded && velocity.y<=0 && eye.y-floor<.34f)) {
        eye.y=floor;
        if (!wasGrounded && velocity.y<-4.f)
            eyeOffset=-glm::min(.15f,.012f*(-velocity.y-4.f));
        velocity.y=glm::max(0.f,velocity.y);
        grounded=true;
    }
    vec2 delta=xz(eye-prior);
    if(world.cylinderRadius>0.f)
        delta.x=remainderf(delta.x,tau*world.cylinderRadius);
    float distance=glm::length(delta);
    float footSpeed=glm::length(xz(velocity));
    bool walking=grounded && !flying;
    if (walking && wasGrounded) eyeOffset+=prior.y-eye.y;
    if(foot.stair || std::abs(stepSmoothing)>.001f) {
        // The feet use exact treads. A critically damped eye follows them
        // without snapping 18 cm in one frame, even when sprinting downhill.
        constexpr float k=27.f;
        float advance=(stepSmoothing+k*eyeOffset)*dt;
        float decay=expf(-k*dt);
        eyeOffset=(eyeOffset+advance)*decay;
        stepSmoothing=(stepSmoothing-k*advance)*decay;
    } else {
        eyeOffset=glm::clamp(eyeOffset,-.2f,.2f)*expf(-dt*15.f);
        stepSmoothing=0.f;
    }
    stepEnergy=glm::mix(stepEnergy, walking ? saturate(footSpeed/5.f) : 0.f,ease(13,dt));
    if (walking) {
        stride+=distance/(1.58f+.14f*footSpeed);
        if (stride>=.5f) { stride-=.5f; ++footsteps; }
    }
    bob=stepEnergy*sinf(2.f*tau*stride)*.026f;
    zoom=glm::mix(zoom,input.zoom ? 1.f : 0.f,ease(13,dt));
    float lean=-input.move.x*(flying ? .024f : .0075f);
    bank=glm::mix(bank,lean,ease(flying ? 4.4f : 8.f,dt));
    float acceleration=running ? saturate(glm::length(velocity)/speed) : 0.f;
    boost=glm::mix(boost,acceleration,ease(4.f,dt));
}

Camera Pilot::camera(float fovDegrees) const {
    Camera camera;
    camera.carHeights=carHeights;
    camera.eye=eye+vec3(0,eyeOffset+(bobEnabled ? bob : 0.f),0);
    camera.fov=glm::radians(fovDegrees+(bobEnabled ? boost*3.1f : 0.f))*(1.f-.65f*zoom);
    // The normal lens is centred. One degree of look input rotates the
    // entire frustum one degree, even at the edges of an ultrawide display.
    float angle=pitch;
    if(architectural) {
        const float maxOffset=atanf(maxLensShift*tanf(camera.fov*.5f));
        float offset=glm::clamp(pitch,-maxOffset,maxOffset);
        offset*=1.f-glm::smoothstep(std::max(.42f,maxOffset),1.42f,std::abs(pitch));
        angle-=offset;
        camera.shift=tanf(offset)/tanf(camera.fov*.5f);
    }
    camera.forward=vec3(sinf(yaw)*cosf(angle),sinf(angle),cosf(yaw)*cosf(angle));
    vec3 right(cosf(yaw),0,-sinf(yaw));
    vec3 up=cross(camera.forward,right);
    float roll=bobEnabled ? bank : 0.f;
    camera.right=right*cosf(roll) + up*sinf(roll);
    camera.up=cross(camera.forward,camera.right);
    return camera;
}
} // namespace worlds
