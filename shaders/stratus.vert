#version 460
#include "common.glsl"
layout(location=0) in vec3 pos;
layout(location=1) in vec4 normal;
layout(location=3) in vec4 paint;
layout(location=0) out vec3 worldPos;
layout(location=1) out vec3 worldNorm;

void main(){
    worldPos=pos;
    worldNorm=normal.xyz;
    float phase=paint.y*83.;
    float swell=sin(time*.053+phase)+.56*sin(pos.x*.087+pos.y*.119+pos.z*.097+time*.076);
    worldPos+=vec3(11.*sin(phase+time*.018),0,6.*cos(phase+time*.021));
    float scale=smoothstep(4.,118.,abs(pos.y));
    worldPos+=normal.xyz*(swell*3.04)*scale;
    gl_Position=project(worldPos);
}
