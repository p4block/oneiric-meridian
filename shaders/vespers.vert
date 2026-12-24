#version 460
#include "common.glsl"
#define VESPERS_VERTEX
#include "vespers.glsl"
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
    if(material==cowl || material==rush) {
        float gust=sin(pos.x*.61+pos.z*.78+time*1.21);
        float flap=sin(3.13*time+2.31*pos.y+6.28*paint.y+pos.x*4.);
        float pull=material==cowl ? .049*paint.z*paint.z : paint.z*.32*st.y*st.y;
        worldPos.xz+=pull*(vec2(-.9,.51)*(.37*gust+.33*flap-.22)+vec2(-.49,-.38)*flap*.25);
    }else if(material==chaff){
        // Each spall has one phase for all its vertices. Pieces orbit
        // close to the scarp in little eddies of wind.
        float a=paint.z*6.28+time*(.21+.32*paint.y);
        float t=paint.y*21.+time*.31;
        worldPos+=vec3(cos(a)*1.57,.96+1.23*sin(t),1.24*sin(a));
    }
    gl_Position=projectSurface(worldPos);
}
