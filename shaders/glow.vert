#version 460
#include "common.glsl"
layout(location=0) in vec4 source;
layout(location=1) in vec4 light;
layout(location=0) out vec2 coord;
layout(location=1) out vec3 radiance;
void main(){
    vec2 index=vec2((gl_VertexIndex<<1)&2,gl_VertexIndex&2);
    coord=index*2.-1.;
    vec3 pos=source.xyz;
    float energy=1.;
    if(source.w<0.) {
        vec3 wind=vec3(.39,.102,.164)*time;
        wind+=.38*sin(vec3(.71,.64,.34)*time+light.w*vec3(2.,5.,4.));
        vec3 period=vec3(136.);
        if(cam.cylinder.x>0.) {
            period.x=cam.cylinder.y/round(cam.cylinder.y/136.);
            energy=1.-smoothstep(80.,203.,eye.y);
        }
        vec3 delta=mod(pos+wind-eye+.5*period,period)-.5*period;
        pos=eye+delta;
        float range=length(delta);
        energy*=smoothstep(3.,16.,range)*(1.-smoothstep(41.,68.,range));
        energy*=.35+.63*sq(sin(.54*time+light.w));
    }
    if(cam.cylinder.x>0.) pos=curvedPosition(pos);
    vec4 center=project(pos);
    float r=abs(source.w)*cam.resolution.y/(2.*cam.upTanY.w*max(center.w,.1));
    float flicker=.88+.12*sin(time*2.+light.w*5.);
    radiance=light.rgb*energy*flicker*min(1.05,r*1.35);
    vec2 offset=(coord*max(r,.72)*5.)/cam.resolution.xy;
    if(cam.sun.w>.5) {
        float grain=smoothstep(.5,2.,r);
        offset*=mix(vec2(.73,.49),vec2(.8),grain);
        radiance*=mix(1.7,.76,grain);
    }
    gl_Position=center+vec4(offset*center.w*2.,0,0);
}
