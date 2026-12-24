#include "cubic.glsl"

vec4 historyTap(vec2 pixel,vec2 unit) {
#ifdef DISPLAY_HISTORY
    // The full-size history uses a clamp-to-edge sampler.
    return textureLod(history,pixel*unit,0.);
#else
    vec2 h=unit*.5;
    vec2 st=clamp(pixel*unit,h,cam.activeArea.zw-h);
    return textureLod(history,st+cam.viewportOrigin.zw,0.);
#endif
}

vec4 historySample(vec2 pixel,vec2 unit,vec2 footprint) {
#ifndef DISPLAY_HISTORY
    // A 2x2 fragment writes identical neighbours. Plain bilinear sampling
    // sticks to one value for half a pixel before it starts interpolating.
    // Remap each coarse axis onto the boundary between the duplicated taps.
    bvec2 coarse=greaterThan(footprint,vec2(1.5));
    if(cam.options.y>0. && any(coarse)) {
        vec2 shift=mix(vec2(0.),.5-fract(pixel*.5-.5),coarse);
        return historyTap(pixel+shift,unit);
    }
#endif
    // A slowly rotating view resamples the same detail many times. Keep
    // sharp edges in colour, but never introduce cubic overshoot in depth.
    Cubic k=cubicKernel(pixel);
    vec2 w=k.mid;
    vec4 m=historyTap(k.center,unit);
    vec3 c=m.rgb*(w.x*w.y);
    c+=historyTap(vec2(k.base.x-1.,k.center.y),unit).rgb*(k.low.x*w.y);
    c+=historyTap(vec2(k.base.x+2.,k.center.y),unit).rgb*(k.high.x*w.y);
    c+=historyTap(vec2(k.center.x,k.base.y-1.),unit).rgb*(w.x*k.low.y);
    c+=historyTap(vec2(k.center.x,k.base.y+2.),unit).rgb*(w.x*k.high.y);
    return vec4(clamp(c/(w.x+w.y-w.x*w.y),0.,1.),m.a);
}
