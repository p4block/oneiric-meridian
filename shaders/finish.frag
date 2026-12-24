#version 460
#include "common.glsl"
#include "ink.glsl"
layout(location=0) in vec2 uv;
layout(location=0) out vec4 paint;
#include "present.glsl"
layout(binding=9) uniform sampler2D resolved;
vec3 at(vec2 pixel) {
    vec2 st=clamp(pixel,vec2(.5),cam.resolution.xy-.5)+cam.viewportOrigin.xy;
    return textureLod(resolved,st*cam.activeArea.xy/cam.resolution.xy,0.).rgb;
}

#ifdef WORLDS_MOBILE
#include "sgsr.glsl"
#else
#include "cubic.glsl"
vec3 upscale(vec2 pixel) {
    Cubic k=cubicKernel(pixel);
    vec2 base=k.base,center=k.center,w0=k.low,w=k.mid,w3=k.high;
    vec3 c=at(center)*(w.x*w.y);
    c+=at(vec2(base.x-1.,center.y))*(w0.x*w.y);
    c+=at(vec2(base.x+2.,center.y))*(w3.x*w.y);
    c+=at(vec2(center.x,base.y-1.))*(w.x*w0.y);
    c+=at(vec2(center.x,base.y+2.))*(w.x*w3.y);
    return c/(w.x+w.y-w.x*w.y);
}
#endif
void main() {
    vec2 pixel=uv*cam.resolution.xy;
    bool stereo=cam.uiEffects.w>0.;
#ifdef WORLDS_MOBILE
    vec3 c;
    if(cam.options.z>0. && (cam.resolution.x<cam.resolution.z || cam.options.y>0.)) {
        c=sgsr(pixel);
    } else {
        vec2 grid=pixel-.5;
        vec2 f=fract(grid);
        c=at(floor(grid)+.5+mix(f,f*f*(3.-2.*f),.42));
    }
#else
    vec4 brush=vec4(0),tooth=vec4(0);
    if(cam.sun.w==3.) {
        // A fine ink nib follows the fibres of the page.
        vec2 st=gl_FragCoord.xy/cam.resolution.w;
        brush=textureLod(etching,st*.83,0.)-.5;
        tooth=textureLod(etching,st.yx*2.81,0.)-.5;
        if(!stereo) pixel+=(brush.rg*1.63+tooth.gr*.98)*cam.resolution.y/1410.;
    }
    vec3 c;
    if(cam.resolution.x<cam.resolution.z) {
        c=upscale(pixel);
    } else {
        c=at(pixel);
        if(cam.options.z>0.) {
            vec3 a=at(pixel+vec2(1,0));
            vec3 b=at(pixel-vec2(1,0));
            vec3 d=at(pixel+vec2(0,1));
            vec3 e=at(pixel-vec2(0,1));
            c+=clamp(c-.25*(a+b+d+e),-.065,.065)*cam.options.z;
        }
    }
    vec2 p=uv*2.-1.;
    if(!stereo && cam.sun.w!=3.) c*=1.-.063*sq(dot(p,p)*.5);
    float n=hash12(gl_FragCoord.xy+mod(floor(time*12.),64.)*19.1);
    float m=hash12(gl_FragCoord.yx+37.);
    if(cam.sun.w==1.) {
        // A little dry ink collects against hard edges. Use the fixed
        // paper tooth for the coarser dots so they do not crawl over time.
        float darkness=1.-smoothstep(.42,.91,c.g);
        float tone=smoothstep(.02,.31,c.r);
        float edge=sat(fwidth(c.r)*1.8);
        vec3 dir=normalize(viewRay(uv));
        vec4 paper=textureLod(etching,dir.xy*.96+dir.z*vec2(.72,.15),0.);
        vec4 crossgrain=textureLod(etching,dir.zy*1.84+dir.x*vec2(.3,1.7),0.);
        float stipple=smoothstep(.866,1.12,.62*m+.26*paper.b+.22*paper.r+.13*crossgrain.a);
        float fibre=paper.g*paper.a+.43*crossgrain.g;
        float weather=sat(stipple*(.34+.63*darkness+edge)+fibre*.19);
        c*=1.-weather*tone*min(1.,cam.options.y*37.);
        c+=((n+m)-1.)*cam.options.y*min(1.,c.r*13.)*(.7+darkness*.87);
        c+=vec3(.11,.006,.04)*edge*paper.b;
        c=max(vec3(0),c-vec3(.003,.002,.003));
    } else if(cam.sun.w==2. || cam.sun.w==4.) {
        // Paint lives on surfaces and in the weather before temporal AA.
        // Keep only changing film grain on the desktop.
        if(!stereo) c+=(n-.5)*cam.options.y*.62;
    } else if(cam.sun.w==3.) {
        c+=((n+m)-1.)*cam.options.y*.39;
        c+=vec3(.012,.017,.024)*(brush.b+.5*tooth.a)*smoothstep(.0,.241,c.r);
    } else {
        c+=((n+m)-1.)*cam.options.y;
    }
#endif
    paint=present(c,uv,stereo);
}
