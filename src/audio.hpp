#pragma once
#include "world.hpp"
#include <atomic>

#ifdef __ANDROID__
#include <aaudio/AAudio.h>
#else
struct SDL_AudioStream;
#endif
namespace worlds {

// Only scalar targets cross the audio thread boundary. Oscillators, filters
// and decay envelopes are owned entirely by the stream callback.
class Ambience {
public:
    bool start();
    ~Ambience();
    void update(const World& world,const Pilot& pilot,float volume);
    void render(std::span<float> stereo);
    bool active() const { return stream!=nullptr; }
    static constexpr int rate=48000;
private:
#ifdef __ANDROID__
    AAudioStream* stream{};
#else
    SDL_AudioStream* stream{};
#endif
    std::atomic<float> level{},wind{},proximity{},direction{};
    enum Surface { Grass,Deck,Water,Stone,Headland,Plaza,Strait,Loess };
    std::atomic<int> footstep{};
    std::atomic<Surface> surface{Grass};
    int played{};
    float volume{},speed{},near{},pan{};
    float thud{},crunch{},stepPitch{},stepPhase{};
    float rumble{},hiss{},breeze{},rustle{},flutter{};
    float sideLow{},sideHigh{};
    float phase[16]{};
    // Chimes and swallows are scheduled in samples, independent of FPS.
    int nextBell=rate,nextBird=rate*3,note{};
    float bellPitch{},attack{},hum{},prime{},strike{};
    float callTime=1.f,callPan{};
    std::atomic<float> seaLevel{},carSpeed{};
    float shore{},ride{},resonanceTime=9.f,reedPitch{},gullTime=2.f,gullPan{};
    int nextChord=rate*2,nextGull=rate*5,chord{};
    int nextKnell=rate*4;
    float toll{},tollPitch{},tollAttack{},grit{},heel{};
    // Two unequal delay lines for reflections between piers or buildings.
    std::array<float,7351> west{};
    std::array<float,11593> east{};
    size_t iWest{},iEast{};
    float echoLeft{},echoRight{},splash{};
    Random noise{0x42c681fu};
};
} // namespace worlds
