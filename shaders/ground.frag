#version 460
#include "common.glsl"
#include "land.glsl"
layout(location=0) in vec3 worldPos;
layout(location=0) out vec4 paint;
void main(){
    vec3 n=normalize(cross(dFdx(worldPos),dFdy(worldPos)));
    if(n.y<0.) n=-n;
    vec3 color=groundPaint(worldPos,n,0.);
    paint=vec4(color,1.);
}
