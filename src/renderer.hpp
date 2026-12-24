#pragma once

#include "world.hpp"
#include <memory>
#include <string>

struct SDL_Window;

namespace worlds {
struct Overlay;
struct StereoDisplay;
struct RenderSettings {
    int width=1600, height=900;
    float scale=1.f;
    float targetHz{};
    float grain=.027f;
    bool temporal=true;
    bool validation=false;
    bool uncapped=false;
    bool gsr=false;
    bool temporalUpscale=false;
    bool multiview=false;
    bool foveated=false;
};

struct Timings {
    double sceneMs{}, airMs{}, finishMs{};
    double recordMs{};
    uint32_t sceneDraws{};
    double totalMs() const { return sceneMs+airMs+finishMs; }
};
class Renderer {
public:
    // With no window or headset, render into a host-readable image.
    Renderer(SDL_Window* window, const World& world, RenderSettings settings,StereoDisplay* stereo=nullptr);
    ~Renderer();
    void setWorld(const World& world);
    void resize(int width,int height,float scale);
    void resetHistory();
    void ripple(vec2 position,float time);
    void setTemporal(bool enabled);
    void setTarget(float hz);
    void setFoveation(bool enabled);
    float activeScale() const;
    glm::ivec2 renderSize() const;
    bool draw(const Camera& camera, float time, const std::string& capture={},const Overlay* overlay=nullptr);
    void drawStereo(const std::array<Camera,2>& cameras,const std::array<uint32_t,2>& indices,
                    float time,const Overlay* overlay=nullptr,float fade=0.f);
    // Packed RGBA8 for offline rendering. Valid until the next draw or resize.
    std::span<const uint32_t> renderPixels(const Camera& camera, float time);
    Timings timings() const;
    std::string gpuName() const;
    RenderSettings settings() const;
    void finish();
private:
    struct State;
    std::unique_ptr<State> state;
};
} // namespace worlds
