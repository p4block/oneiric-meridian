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
    if(material==49u) {
        worldPos.y+=cam.carHeights[int(round(paint.z*3.))];
    } else if(material==52u) {
        worldPos.y+=cam.gateOffsets[int(round(paint.z*3.))];
    } else if(material==46u && paint.z>.6 && paint.z<.8) {
        float wind=sin(pos.x*1.14+time*2.7+pos.z*.58)+.31*sin(time*4.4+pos.z*.81);
        worldPos.x+=wind*.31*st.y;
    } else if(material==47u) {
        float phase=paint.y*83.;
        float swell=sin(time*.053+phase)+.56*sin(pos.x*.087+pos.y*.119+pos.z*.097+time*.076);
        worldPos+=vec3(11.*sin(phase+time*.018),0,6.*cos(phase+time*.021));
        float scale=smoothstep(4.,118.,abs(pos.y));
        worldPos+=normal.xyz*(swell*3.04)*scale;
    } else if(material==48u) {
        float t=time*(.18+paint.y*.07)+paint.y*63.;
        float wing=sin(t*39.)*smoothstep(.38,.66,sin(t*4.));
        worldPos+=vec3(44.*sin(t),8.*sin(t*2.17)+st.x*(.52*wing+.17),44.*cos(t));
    } else if(material==7u) {
        worldPos.z+=.033*paint.z*sin(st.y+time*3.2+pos.x*5.);
        worldPos.x-=sign(pos.x)*paint.z*(.04+.026*sin(time*2.61+pos.z*6.));
    }
    gl_Position=project(worldPos);
}
