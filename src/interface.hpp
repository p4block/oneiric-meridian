#pragma once
#include "renderer.hpp"
#include "vr.hpp"

#include <string>
#include <vector>

namespace worlds {
struct Overlay {
    std::vector<uint32_t> pixels;
    int x{},y{},width{},height{};
    float opacity=1,dim{};
    uint64_t revision{};
};

struct Display {
    int width{},height{};
    bool paused{},stats{},flying{},muted{},motion{},temporal{};
    float scale{},fps{},speed{};
    Timings gpu{};
    float actualScale{},targetHz{};
    bool architectural{};
    ControllerLayout layout{};
    glm::ivec2 renderSize{};
    bool foveated{},multiview{},gsr{},temporalUpscale{};
    bool canSynthesize{},halfRate{},canFoveate{},flipMotionY{};
    int displayHz{};
};

enum class Action { None,Resume,Quit,Stats,Fullscreen,Sound,Motion,AA,NextWorld,Lens,View1,View2,View3,View4,View5 };

class Interface {
    Overlay overlay;
    struct Hit { vec4 rect; Action action; };
    std::vector<Hit> targets;
    std::string notice;
    double expires{},refreshAt{};
    float lastQuitProgress{};
    Action hover{};
    bool dirty=true;
    void guide(const World&,const WorldSpec&,const Display&);
    void notification(const Display&,Environment);
    void profile(const Display&,Environment);
public:
    void notify(std::string text,double now);
    void invalidate(){ dirty=true; }
    Action at(int x,int y) const;
    void move(int x,int y);
    const Overlay* draw(const World&,const WorldSpec&,const Display&,double now);
    const Overlay* headset(const World&,const WorldSpec&,const Display&,double now,float quitProgress);
};
} // namespace worlds
