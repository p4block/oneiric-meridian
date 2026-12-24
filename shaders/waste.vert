#version 460
#include "common.glsl"
#include "land.glsl"
#include "mesh_limits.h"
#define VESPERS_VERTEX
#include "vespers.glsl"
layout(location=0) in vec3 grid;
layout(location=0) out vec3 worldPos;
layout(location=1) out vec3 worldNorm;
layout(location=2) out vec2 uv;
layout(location=3) out vec3 tint;
layout(location=4) flat out uint kind;
float base(vec2 p,float lod) {
    return textureLod(elevations,regionUV(p),max(lod-1.6,0.)).r;
}
float detail(vec2 p,float lod) {
    return (textureLod(relief,tileUV(p),max(0.,lod+1.15)).r-.5)*.38;
}
void main(){
    float stepSize=grid.z;
    vec2 origin=eye.xz/stepSize;
    vec2 cell=floor(origin)+grid.xy;
    vec2 offset=abs(cell-origin);
    float morph=smoothstep(.75*TERRAIN_RADIUS,TERRAIN_RADIUS-1.,max(offset.x,offset.y));
    vec2 p=mix(cell,2.*floor(.5*cell),morph)*stepSize;
    float lod=log2(stepSize)+morph;
    float height=base(p,lod)+detail(p,lod);
    worldPos=vec3(p.x,height,p.y);
    vec2 h=vec2(max(.61,exp2(lod)*.74),0.);
    vec2 r=vec2(exp2(lod),0.);
    vec2 slope=vec2(base(p-h,lod)-base(p+h,lod),base(p-h.yx,lod)-base(p+h.yx,lod))/h.x;
    slope+=vec2(detail(p-r,lod)-detail(p+r,lod),detail(p-r.yx,lod)-detail(p+r.yx,lod))/r.x;
    worldNorm=normalize(vec3(slope.x,2.,slope.y));
    tint=vec3(1);
    uv=p;
    kind=silt;
    gl_Position=projectSurface(worldPos);
}
