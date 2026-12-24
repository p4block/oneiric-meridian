#version 460
#include "common.glsl"
#include "present.glsl"
layout(binding=8) uniform sampler2D history;
layout(binding=15) uniform sampler2D radiance;
#define DISPLAY_HISTORY
#include "history.glsl"

layout(location=0) in vec2 uv;
layout(location=0) out vec4 paint;
layout(location=1) out vec4 nextHistory;

vec4 sceneAt(vec2 pixel) {
    vec2 p=clamp(pixel,vec2(.5),cam.resolution.xy-.5)+cam.viewportOrigin.xy;
    return textureLod(radiance,p*cam.activeArea.xy/cam.resolution.xy,0.);
}

// The scene shifts subpixel samples each frame. Keep history on the fixed
// display grid so different samples can resolve separate thin lines even
// when the adaptive controller changes the source resolution.
void main() {
    vec2 pixel=(uv+.5*cam.jitter.xy)*cam.resolution.xy;
    // Evaluate a separable Gaussian with one bilinear fetch. A sample
    // nearer the output pixel has more influence on the accumulated image.
    vec2 base=floor(pixel-.5)+.5;
    vec2 f=pixel-base;
    vec4 d=vec4(f,1.-f);
    vec4 taps=exp2(-12.*d*d);
    vec2 weight=taps.xy+taps.zw;
    vec4 current=sceneAt(base+taps.zw/weight);
    float confidence=weight.x*weight.y;
    float depth=current.a;
    float invZ=depth*.25;
    vec3 ray=viewRay(uv+.5*cam.jitter.xy);
    vec4 origin=cam.lastClip*vec4(eye,1.);
    vec4 last=cam.lastClip*vec4(ray,0.)+origin*invZ;
    vec2 oldUV=last.xy/max(.0001,last.w)*.5+.5;
    vec3 c;
    if(cam.options.x>0. && last.w>0. && all(greaterThan(oldUV,vec2(0))) && all(lessThan(oldUV,vec2(1)))) {
        vec4 old=historySample(oldUV*cam.resolution.zw,1./cam.resolution.zw,vec2(1.));
        float velocity=length((oldUV-uv)*cam.resolution.zw);
        float delta=abs(depth-old.a*last.w)/max(depth,old.a*last.w);
        vec2 baseline=(origin.xy-origin.w*(last.xy/last.w))*(.5*cam.resolution.zw);
        float parallax=length(baseline)*abs(old.a*.25-invZ/last.w);
        float reveal=smoothstep(.029,.105,delta)*smoothstep(.10,.86,parallax);
        float blend=1.-mix(.145,.33,smoothstep(.02,.85,velocity))*confidence;
        blend*=(1.-reveal)*(1.-.7*smoothstep(1.5,14.,velocity));
        c=current.rgb;
        if(blend<.5) c=mix(sceneAt(pixel).rgb,c,blend*2.);

        // Glows have no depth of their own. When moving past them, limit
        // history to colours still present in the surrounding four taps.
        // A pure rotation can retain subpixel detail between samples.
        float travel=smoothstep(.001,.025,length(origin.xyw));
        if(travel>0. && any(greaterThan(abs(old.rgb-c),vec3(.018)))) {
            vec3 a=sceneAt(base).rgb,b=sceneAt(base+vec2(0,1)).rgb;
            vec3 e=sceneAt(base+vec2(1,0)).rgb,g=sceneAt(base+1.).rgb;
            vec3 lo=min(min(a,b),min(e,g)),hi=max(max(a,b),max(e,g));
            old.rgb=mix(old.rgb,clamp(old.rgb,lo-.018,hi+.018),travel);
        }
        depth=max(depth,old.a*last.w*blend);
        c=mix(c,old.rgb,blend);
    } else c=sceneAt(pixel).rgb;
    nextHistory=vec4(clamp(c,0.,1.),depth);
    paint=present(c,uv,true);
}
