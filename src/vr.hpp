#pragma once

#include "world.hpp"
#include <glm/gtc/quaternion.hpp>

namespace worlds {
// Tracking space is in metres with -Z forward. Keep raw poses separate
// from the game-space cameras that include locomotion and snap turns.
struct TrackedView {
    vec3 position{};
    glm::quat orientation{1,0,0,0};
    vec4 angles{}; // Left, right, down, up in signed radians.
};
using TrackedViews=std::array<TrackedView,2>;

class TrackingRig {
    vec3 last{};
    vec3 gaze{0,0,1}; // Head forward relative to the pilot's level heading.
    float originY{},heading{};
    bool calibrated{};
public:
    void reset(){ calibrated=false; }
    void track(Pilot& pilot,const TrackedViews& views,float turn=0.f);
    Input flightInput(Input input) const;
    vec3 locomotion(vec3 previousEye,const Pilot& pilot,float cylinderRadius) const;
    std::array<Camera,2> cameras(const Pilot& pilot,const TrackedViews& views) const;
};

enum class ControllerLayout { Touch,Index,Motion,Simple };
struct ControllerState {
    vec2 move{},turn{};
    float slow{},boost{};
    bool use{},fly{},view{},world{},guide{},center{},slower{},faster{};
};
struct VRCommands {
    Input motion{};
    float snap{};
    int speedStep{};
    bool use{},fly{},view{},world{},guide{},center{};
};
class VRControls {
    ControllerState last{};
    bool active{},turnReady{};
public:
    VRCommands sample(const ControllerState& state,bool focused);
};

// Use stable compositor predictions for the resolution budget. This is
// independent of CPU timing, transient late frames and monitor refresh.
class HeadsetRate {
    int current{},candidate{},samples{};
public:
    bool observe(int64_t periodNs,float displayHz=0.f);
    int hz() const { return current; }
};
} // namespace worlds
