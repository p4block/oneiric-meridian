#version 460
#include "common.glsl"
#include "land.glsl"
#include "mesh_limits.h"
layout(location=0) in vec3 grid; // cell index XZ, metres per cell
layout(location=0) out vec3 worldPos;
void main(){
    float stepSize=grid.z;
    vec2 origin=eye.xz/stepSize;
    vec2 cell=floor(origin)+grid.xy;
    // Snap absolute cells, not the moving grid. Continuously morph only the
    // outer band onto the next coarser ring, including its filtered heights.
    vec2 distanceFromEye=abs(cell-origin);
    float edge=max(distanceFromEye.x,distanceFromEye.y);
    float morph=smoothstep(.75*TERRAIN_RADIUS,TERRAIN_RADIUS-1.,edge);
    vec2 p=mix(cell,2.*floor(.5*cell),morph)*stepSize;
    float lod=log2(stepSize)+morph;
    vec4 data=textureLod(relief,tileUV(p),max(0.,lod+1.15));
    float height=textureLod(elevations,regionUV(p),max(lod-1.6,0.)).r+(data.r-.5)*.38;
    worldPos=vec3(p.x,height,p.y);
    gl_Position=project(worldPos);
}
