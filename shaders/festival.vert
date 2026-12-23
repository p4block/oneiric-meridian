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
    vec3 p=pos;
    float phase=paint.y*33.9;
    if(material==28u){
        float wave=sin(time*2.7+phase+p.y*2.);
        p+=(.19*normal.xyz*wave+vec3(.081,.055,.013)*wave)*st.y;
    } else if(material==29u) {
        // The entire frame bows gently. Tails pick up the shorter gusts.
        float wind=time*.83+phase;
        p+=vec3(.53*sin(wind),.33*sin(wind*.53),.52*cos(wind*.62));
        p+=vec3(.081,.034,.087)*sin(2.1*time+1.6*pos.y+phase);
    } else if(material==30u){
        float angle=time*.43+phase;
        p+=vec3(sin(angle)*5.6,sin(time+phase)*.91,cos(angle)*5.6);
        p.y+=st.x*sin(time*12.7+phase)*.91;
    } else if(material==35u && paint.x>.52){
        float a=time*.82+phase;
        p+=vec3(sin(a),.84*sin(.61*time+phase)+.24*sin(2.5*a),.63*cos(a));
    }
    worldPos=p;
    worldNorm=normal.xyz;
    uv=st;
    tint=paint.xyz*vec3(2.,1.,1.);
    kind=material;
    gl_Position=project(p);
}
