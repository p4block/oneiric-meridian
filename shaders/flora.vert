#version 460
#include "common.glsl"
#include "land.glsl"
#include "mesh_limits.h"
layout(location=0) out vec2 uv;
layout(location=1) out vec3 tint;
const vec2 corners[6]=vec2[](vec2(0,0),vec2(1,0),vec2(1,1),vec2(0,0),vec2(1,1),vec2(0,1));
void main(){
    // A sliding grid of flowering cushions. Integer cell identity pins roots
    // to the rock, and only the flexible ends of the stalks move in the wind.
    int id=gl_InstanceIndex;
    const int side=FLOWER_SIDE;
    vec2 cell=floor(eye.xz*5.)+vec2(id%side,id/side)-float(side/2);
    vec3 random=hash32(cell);
    vec2 p=(cell+random.xy)*.2;
    vec4 cover=textureLod(relief,tileUV(p),0.);
    float ground=landHeight(p,cover);
    vec3 root=vec3(p.x,ground-.031,p.y);
    float d=distance(root,eye);
    float visibility=(1.-smoothstep(13.*side/224.,21.7*side/224.,d))*smoothstep(.38,.66,cover.g);
    if(visibility<.025 || dot(root-eye,forward)<-.32) {
        gl_Position=vec4(0,0,-1,1);
        uv=vec2(0.);
        tint=vec3(0);
        return;
    }
    float light=sunlight(p)*(.48+.52*sunVisibility(root,vec3(0,1,0)));
    float h=(.088+.133*random.z)*visibility;
    vec2 corner=corners[gl_VertexIndex];
    float wind=sin(p.x*.89+p.y*.47+time*2.1)*.067+sin(p.y*3.+time*3.)*.03;
    vec3 localRight=normalize(vec3(p.y-eye.z,.00001,eye.x-p.x));
    vec3 localUp=mix(vec3(0,1,0),normalize(cross(root-eye,localRight)),.45);
    vec3 position=root+localRight*(corner.x-.5)*h*1.47;
    position+=h*corner.y*(localUp+vec3(wind+random.y*.18,0.,-.1));
    vec2 tile=floor(fract(random.xy*31.)*4.);
    uv=.25*(tile+mix(vec2(.014),vec2(.986),corner));
    tint=mix(vec3(.069,.07,.092),vec3(.98,.996,.86),light)*(.65+.4*random.x);
    gl_Position=project(position);
}
