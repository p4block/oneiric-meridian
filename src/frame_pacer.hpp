#pragma once

#include <cmath>
#include <cstdint>

namespace worlds {
// A compositor can signal FIFO readiness a little ahead of its nominal refresh.
inline float frameLimit(float targetHz,float displayHz,bool uncapped) {
    if(uncapped) return 0.f;
    if(displayHz>0 && (targetHz==0 || displayHz<targetHz)) return displayHz;
    return targetHz;
}

class FramePacer {
public:
    explicit FramePacer(float hz) : interval(hz>0 ? std::llround(1e9/hz) : 0) {}

    // Called before input sampling. Rendering and blocking on VSync both
    // count towards the interval. A missed deadline starts a fresh interval.
    uint64_t delayNs(uint64_t now) {
        if(!interval) return 0;
        if(now>=deadline) {
            deadline=now+interval;
            return 0;
        }
        uint64_t wait=deadline-now;
        deadline+=interval;
        return wait;
    }

private:
    uint64_t interval,deadline{};
};
} // namespace worlds
