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
layout(location=5) flat out float mirror;

void main(){
    kind=material;
    worldPos=pos;
    worldNorm=normal.xyz;
    uv=st;
    tint=paint.xyz*vec3(2.,1.,1.);
    float phase=paint.y*31.;
    mirror=gl_InstanceIndex==1 ? -1. : 1.;
    if(kind==15u) {
        worldPos.y+=.67*sin(time*.45+phase);
#ifdef WORLDS_MOBILE
        // A single ribbon covers the width of the light plus a half
        // pixel border. Pass the original half width for the coverage test.
        vec3 axis=worldPos-st.x*normal.xyz;
        vec3 delta=axis*vec3(1.,mirror,1.)-eye;
        vec3 across=vec3(delta.z,0.,-delta.x)/max(.001,length(delta.xz));
        float pixel=2.*cam.upTanY.w*max(.01,dot(forward,delta))/cam.resolution.y;
        uv.x=st.x+sign(st.x)*pixel*.55;
        worldNorm.x=abs(st.x);
        worldPos=axis+across*uv.x;
#endif
    } else if(kind==16u) {
        float t=st.y;
        worldPos.xz+=vec2(.34*sin(phase+time*1.1+t*3.),
                          .45*cos(phase+time*1.5+t*5.))*(.21+t);
        worldPos.y+=.82*sin(time*.38+phase)+.17*st.x*sin(time*1.6+phase);
    }
    worldPos.y=max(0.,worldPos.y);
    gl_Position=project(worldPos*vec3(1.,mirror,1.));
}
