#ifndef COMMON_GLSL
#define COMMON_GLSL
#if defined(WORLDS_MULTIVIEW) && !defined(SHARED_FRAME)
#extension GL_EXT_multiview : require
#endif
struct CameraData {
    mat4 clip;
    mat4 lastClip;
    vec4 eyeTime;
    vec4 rightTanX;
    vec4 upTanY;
    vec4 forwardShift;
    vec4 resolution; // scene pixels, output pixels
    vec4 options;    // history weight, grain (mobile: foveation), sharpening (mobile: 1 GSR, 2 TAAU), sRGB surface
    vec4 jitter;     // current jitter in NDC, frame number and horizontal shift
    vec4 activeArea; // Current and previous viewport fractions
    vec4 viewportOrigin; // Scene origin in pixels, previous history origin in UV
    vec4 uiRect,uiEffects;
    mat4 lightClip;
    vec4 sun; // XYZ direction and environment index
    vec4 ripples[8]; // World-space XZ, start time, strength.
    vec4 carHeights,gateOffsets;
    vec4 cylinder; // Radius and circumference in metres, zero for flat worlds.
    vec4 panelRight,panelUp,panelForward;
};
layout(std140, set=0, binding=0) uniform Frame {
#if defined(WORLDS_MULTIVIEW) && !defined(SHARED_FRAME)
    CameraData cameras[2];
#define cam cameras[gl_ViewIndex]
#else
    // Shared material data (sun, light matrix, cylinder) is identical in
    // both records. A shared fragment shader gets its eye from the vertex.
    CameraData cam;
#endif
};
layout(binding=1) uniform sampler2D elevations;
layout(binding=2) uniform sampler2D relief;
layout(binding=3) uniform sampler2D rocks;
#ifdef WORLDS_MOBILE
#include "cloud_grid.h"
// The Quarter's dye and lighting fields clamp at the volume boundary.
#define Volume sampler2DArray
vec4 sampleVolume(Volume field,vec3 p) {
    float z=p.z*float(textureSize(field,0).z)-.5;
    float a=floor(z),b=a+1.;
    return mix(textureLod(field,vec3(p.xy,a),0.),textureLod(field,vec3(p.xy,b),0.),fract(z));
}

// XY wraps in each tile's gutter. At the final slice the repeat sampler
// wraps the next tile row to the first one.
layout(binding=5) uniform sampler2D vapour;
vec2 cloudUV(float slice,vec2 local) {
    const vec2 grid=vec2(CLOUD_COLUMNS,CLOUD_SIDE/CLOUD_COLUMNS);
    vec2 cell=vec2(mod(slice,grid.x),floor(slice/grid.x));
    return (cell+local)/grid;
}
vec4 windField(vec3 p) {
    const float n=float(CLOUD_SIDE);
    vec2 local=(fract(p.xy)*n+1.)/(n+2.);
    float z=fract(p.z-.5/n)*n;
    vec4 a=textureLod(vapour,cloudUV(floor(z),local),0.);
#ifdef PAIRED_CLOUD_SLICES
    return vec4(mix(a.xy,a.zw,fract(z)),0.,0.);
#else
    vec4 b=textureLod(vapour,cloudUV(floor(z)+1.,local),0.);
    return mix(a,b,fract(z));
#endif
}
#else
#define Volume sampler3D
vec4 sampleVolume(Volume field,vec3 p) { return textureLod(field,p,0.); }
layout(binding=5) uniform Volume vapour;
vec4 windField(vec3 p) { return sampleVolume(vapour,p); }
#endif
layout(binding=11) uniform sampler2DShadow shade;
float sunVisibility(vec3 position,vec3 normal) {
    vec3 st=(cam.lightClip*vec4(position+normal*.19,1.)).xyz;
    st.xy=st.xy*.5+.5;
    st.z+=.000127;
    return textureLod(shade,st,0.);
}

#ifdef SHARED_FRAME
layout(location=5) flat in vec3 viewOrigin;
#define eye viewOrigin
#else
#define eye cam.eyeTime.xyz
#endif
#define time cam.eyeTime.w
#define right cam.rightTanX.xyz
#define up cam.upTanY.xyz
#define forward cam.forwardShift.xyz

float sat(float v){return clamp(v,0.,1.);}
float sq(float v){return v*v;}
float hash12(vec2 p) {
    vec3 q=fract(vec3(p.xyx)*vec3(.1031,.103,.0973));
    q+=dot(q,q.yzx+33.33);
    return fract((q.x+q.y)*q.z);
}
vec3 hash32(vec2 p){
    vec3 p3=fract(p.xyx*vec3(.1031,.1030,.0973));
    p3+=dot(p3,p3.yxz+33.33);
    return fract((p3.xxy+p3.yzz)*p3.zyx);
}
vec3 viewRay(vec2 screen) {
    vec2 p=screen*2.-1.-cam.jitter.xy;
    return forward+right*(cam.rightTanX.w*(p.x-cam.jitter.w))+up*(cam.upTanY.w*(cam.forwardShift.w-p.y));
}
// Seed the march from the unjittered world ray so corresponding rays
// in asymmetric eye projections sample the same part of each interval.
float volumeJitter(vec2 screen) {
    if(cam.options.x<=0.) return .5;
    vec3 cell=floor(normalize(viewRay(screen+cam.jitter.xy*.5))*1024.);
    return fract(hash12(cell.xy+cell.z*vec2(.31,.77))+cam.jitter.z*.618034);
}
vec4 project(vec3 p){
    vec4 pos=cam.clip*vec4(p,1.);
    pos.xy+=cam.jitter.xy*pos.w;
    return pos;
}
// Arc length to the observer's tangent coordinates. The half-angle
// identity preserves centimetre differences near the ground.
vec3 curvedPosition(vec3 p) {
    float r=cam.cylinder.x;
    float a=(p.x-eye.x)/r;
    return vec3(eye.x+(r-p.y)*sin(a),p.y+2.*(r-p.y)*sq(sin(.5*a)),p.z);
}
#endif
