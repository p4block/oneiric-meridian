#pragma once

#include "renderer.hpp"
#include <optional>

namespace worlds {
struct Options {
    RenderSettings graphics;
    const WorldSpec* world=&catalog().front();
    size_t view{};
    std::string capture;
    std::optional<std::array<float,5>> camera;
    int frames{},benchmark{};
    float startTime=3.f, volume=.67f, sensitivity=.084f, fov=65.f;
    bool fullscreen=true, mute{}, stats{}, guide{}, motion=true, architectural{},vr{};
};
void runVR(const Options&,World&,Pilot&);
} // namespace worlds
