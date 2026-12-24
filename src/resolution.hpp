#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace worlds {
// Scale only the 3D passes. Use a trimmed window of timestamps, so pipeline
// compilation and a single slow submission do not change the picture.
class Resolution {
public:
    void reset(float maximum,float targetHz,float initial=0.f) {
        ceiling=active=maximum;
        if(targetHz>0 && initial>0) active=std::min(maximum,std::max(.5f,initial));
        target=targetHz;
        count=0;
        headroom=0;
    }
    float scale() const { return active; }
    float targetHz() const { return target; }

    bool sample(double sceneAndAir,double finish) {
        if(target<=0 || sceneAndAir<=0 || finish<0 || !std::isfinite(sceneAndAir+finish)) return false;
        // The final pass and UI always run at display resolution.
        double budget=std::max(1000./target*.94-finish,.15);
        window[count++]=sceneAndAir/budget;
        if(count<window.size()) return false;
        count=0;
        std::sort(window.begin(),window.end());
        double ratio=window[window.size()*2/3];
        float next=active;
        if(ratio>1.026){
            next=std::max(active-.125f,active/float(std::sqrt(ratio)));
            next=std::floor(next*32.f)/32.f;
            headroom=0;
        } else if(ratio<.86) {
            if(++headroom>=3){
                next+=1.f/32.f;
                headroom=0;
            }
        } else headroom=0;
        next=std::clamp(next,.5f,ceiling);
        if(std::abs(next-active)<.0001f) return false;
        active=next;
        return true;
    }
private:
    std::array<double,24> window{};
    size_t count{};
    int headroom{};
    float active=1.f,ceiling=1.f,target{};
};
} // namespace worlds
