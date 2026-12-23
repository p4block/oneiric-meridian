#version 460
#include "common.glsl"
layout(location=0) in vec3 pos;
layout(location=1) in vec4 normal;
layout(location=2) in vec2 st;
layout(location=3) in vec4 paint;
layout(location=4) in uint material;
layout(location=0) out vec3 worldPos;
layout(location=1) out vec3 worldNorm;
layout(location=2) out vec2 uv;
layout(location=3) out vec3 tint;
layout(location=4) flat out uint kind;
void main(){
    worldPos=pos;
    worldNorm=normal.xyz;
    uv=st;
    tint=paint.xyz*vec3(2.,1.,1.);
    kind=material;
    if(material==7u){
        worldPos.x+=sin(time*2.7+pos.z*6.+st.y)*.021*paint.z;
        worldPos.z-=paint.z*(.04+.024*sin(time*4.+pos.x*9.));
    }
    gl_Position=project(worldPos);
}
