#version 460
#include "common.glsl"
layout(location=0) in vec3 position;
void main(){
    gl_Position=cam.lightClip*vec4(position,1.);
}
