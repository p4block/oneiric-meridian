#pragma once

#include "vr.hpp"

#include <cmath>
#include <format>
#include <ostream>
#include <string_view>
#include <vector>

namespace worlds {
// Measure *display* luma on the finished eye image. Predict where the same
// ray landed in the preceding frame. Rotation about each eye keeps the
// mapping exact at every depth, including subpixel silhouettes in the sky.
class Stability {
    struct Error {
        double sum{},square{},flashes{},detail{},samples{};
        void add(float delta,float dx,float dy) {
            sum+=std::abs(delta);
            square+=delta*delta;
            flashes+=std::abs(delta)>16.5f;
            detail+=dx*dx+dy*dy;
            ++samples;
        }
    };
    Error center,outer;
    std::vector<float> last,current;
    float lastAngle{};

public:
    static float rotation(std::string_view mode,int frame,bool halfRate) {
        // Compare equal head speeds. A 3 degree/s turn covers about half
        // a pixel per frame at 72 Hz, or a full pixel at 36 Hz.
        float ticks=float(frame)*(halfRate ? 2.f : 1.f);
        if(mode=="turn" || mode=="pitch") return .00072f*ticks;
        if(mode=="sway") return .00072f*1.7f*std::sin(.4f*ticks);
        return 0.f;
    }

    void add(const uint8_t* rgba,int n,const Camera& eye,float angle,bool pitch) {
        current.resize(n*n);
        for(auto& luma:current) {
            luma=.2126f*rgba[0]+.7152f*rgba[1]+.0722f*rgba[2];
            rgba+=4;
        }
        if(!last.empty()) {
            float c=std::cos(angle-lastAngle),s=std::sin(angle-lastAngle);
            float fx=.5f*n/eye.halfTangents.x,fy=.5f*n/eye.halfTangents.y;
            float cx=.5f*n*(1+eye.shiftX)-.5f,cy=.5f*n*(1+eye.shift)-.5f;
            auto limit=[](float degrees){ float t=std::tan(glm::radians(degrees)); return t*t; };
            const float a=limit(20),b=limit(26),d=limit(44);
            for(int y=3;y<n-3;++y) for(int x=3;x<n-3;++x) {
                float u=(x-cx)/fx,v=(y-cy)/fy;
                float radius=u*u+v*v;
                if(radius>d || (radius>a && radius<b)) continue;
                // Image Y increases down. Looking up moves the old
                // image down, so sample above this pixel for comparison.
                float z=pitch ? c+s*v : c-s*u;
                float px=fx*(pitch ? u : c*u+s)/z+cx;
                float py=fy*(pitch ? c*v-s : v)/z+cy;
                if(px<0 || py<0 || px>=n-1 || py>=n-1) continue;
                int p=int(py)*n+int(px),i=y*n+x;
                float f=px-int(px),g=py-int(py);
                float left=last[p]+f*(last[p+1]-last[p]);
                float right=last[p+n]+f*(last[p+n+1]-last[p+n]);
                float value=current[i];
                (radius<=a ? center : outer).add(value-(left+g*(right-left)),
                                                value-current[i-1],value-current[i-n]);
            }
        }
        current.swap(last);
        lastAngle=angle;
    }

    void write(std::ostream& out) const {
        for(auto& e:{center,outer}) {
            double n=e.samples;
            out<<std::format(",{:.5f},{:.5f},{:.5f},{:.5f}",e.sum/n,std::sqrt(e.square/n),
                             100*e.flashes/n,std::sqrt(e.detail/n));
        }
    }
};
} // namespace worlds
