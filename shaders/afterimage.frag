#version 460
#include "common.glsl"
#include "ink.glsl"
layout(binding=4) uniform sampler2D hull;
layout(location=0) in vec3 worldPos;
layout(location=1) in vec3 worldNorm;
layout(location=2) in vec2 uv;
layout(location=3) in vec3 tint;
layout(location=4) flat in uint kind;
layout(location=5) flat in float mirror;
layout(location=0) out vec4 paint;

vec3 lacquer(vec3 p,vec3 n,vec3 view) {
    vec2 coord=uv*vec2(.043,.029);
    vec4 plate=texture(hull,coord);
    vec4 closePlate=texture(hull,coord*4.72);
    vec4 print=texture(etching,coord*vec2(1.37,2.1));
    vec4 fleck=texture(etching,uv*.413);
    float shade=tint.x;
    float light=dot(n,cam.sun.xyz);
    float sun=sunVisibility(p,n);
    float gold=smoothstep(.045,.94,light)*(.18+.82*sun);
    float rim=1.-sat(abs(dot(view,n)));
    float grain=(plate.g-.5)*.099+(closePlate.a-.5)*.12+(print.b-.38)*.12;
    float mineral=(plate.r-.5)*.26+(print.r-.5)*.074;
    float cut=sat(.73*print.g+.41*fleck.g);
    float wash=smoothstep(.35,.76,print.a*.33+.19*print.r+.21*plate.a+.39*plate.r);
    float blots=smoothstep(.64,.84,print.b+.29*fleck.b-.39*print.a);
    float etched=1.-sat(cut+blots*.8+.71*(1.-smoothstep(.13,.25,plate.r)));
    float pigment=1.+grain+mineral;
    float orientation=.3+.7*sat(n.z*.72-n.x+.17);
    float front=1.-smoothstep(.04,.67,light);
    float bleed=orientation*(.63+.37*wash)*(.018+.98*smoothstep(.36,.88,tint.y));
    float low=1.-smoothstep(0.,24.,p.y);
    // Warm bounce in the undercroft, and narrow violet reflections from the
    // spindle. They remain attached to the structure when the player moves.
    vec3 toCore=vec3(-1.6,0,96)+vec3(.687,0,.726)*23.+vec3(-.726,0,.687)*21.8-p;
    float dist=length(toCore.xz);
    float inner=(1.-smoothstep(5.,17.,dist))*sat(dot(n.xz,toCore.xz/max(.01,dist)));
    float floorLight=1.-smoothstep(.3,3.8,abs(p.y-17.35));
    vec3 shadow=vec3(.003,.0,.007)+vec3(.29,.012,.102)*bleed*front;
    shadow+=vec3(.112,.014,.068)*rim*rim*rim+vec3(.46,.035,.15)*inner;
    shadow*=.76+.24*wash+.46*mineral;
    vec3 lit=mix(vec3(.79,.103,.157),amber,smoothstep(.17,.95,gold));
    vec3 ink=shadow;
    if(kind==10u){ // enamel
        float glaze=sat(gold*1.52+.04);
        float bounce=smoothstep(20.,88.,p.y);
        float sunlit=gold*shade*(.68+.37*bounce);
        vec3 porcelain=mix(vec3(.98,.216,.162),vec3(1.038,.679,.45),smoothstep(.41,.97,sunlit));
        float ridges=1.-smoothstep(.11,.34,plate.r);
        ink=mix(shadow*1.27,porcelain*mix(.73,1.,shade)*(.93+.08*pigment),glaze);
        ink+=vec3(.029,.039,.036)*wash*glaze;
        ink*=1.-.4*ridges;
    } else if(kind==11u){ // oxidized copper
        vec3 face=mix(vec3(.73,.074,.134),vec3(1.,.421,.288),wash);
        ink=mix(shadow*1.44,face,sat(gold*1.37))*shade;
        ink+=vec3(.047,.003,.022)*sun;
    } else if(kind==12u){ // structural carbon
        ink=shadow*(.13+.39*wash)*shade+vec3(.19,.012,.073)*gold*wash*shade;
        ink+=vec3(.11,.01,.05)*smoothstep(.72,.93,plate.g)*rim;
    } else if(kind==13u){ // painted concrete
        ink=mix(shadow*1.28,lit,sat(gold*1.07))*(.71+.17*wash)*shade;
        ink+=vec3(.12,.008,.032)*(1.-wash)*max(n.y,0.);
    } else if(kind==17u){ // smoked glass
        vec3 r=reflect(view,n);
        vec3 glass=dusk(r.y)*(.053+rim*.27+.13*wash);
        ink=mix(shadow*.24,glass,.77)+vec3(.16,.01,.043)*gold*wash;
        ink+=vec3(1.,.47,.26)*pow(sat(dot(r,cam.sun.xyz)),55.)*sun;
        ink+=vec3(.29,.012,.048)*(1.-smoothstep(.03,.057,abs(r.y)))*wash;
    } else { // flooded road
        vec4 m=texture(rocks,p.xz*.19);
        vec4 stone=texture(rocks,p.xz*1.3);
        float grit=pow(sat(m.a*.72+stone.b*.47+.19*m.b),4.);
        float stripe=smoothstep(.78,.93,m.a+.28*stone.b);
        vec3 r=reflect(view,normalize(n+vec3(m.r-.5,0.,m.g-.5)*.32));
        return (.18*grit+.29*stripe)*dusk(r.y)*(.31+wash)*(.26+rim*rim)*shade;
    }
    ink*=pigment*(.12+.88*etched);
    float upwards=max(n.y,0.);
    float downwards=max(-n.y,0.);
    ink*=1.-.87*downwards;
    ink+=vec3(.14,.013,.058)*upwards*(.2+.65*wash);
    ink+=vec3(.22,.017,.068)*floorLight*front*wash;
    ink+=vec3(.25,.013,.045)*sun*max(0.,light)*wash*low;
    ink+=vec3(1.,.33,.16)*plate.b*.9;
    ink+=vec3(.4,.055,.091)*smoothstep(.81,1.,print.b)*smoothstep(.72,1.,plate.a);
    return ink;
}
void main() {
    vec3 p=worldPos,n=normalize(worldNorm);
    vec3 view=normalize(p-eye*vec3(1.,mirror,1.));
    vec3 color;
    float coverage=1.;
    if(kind==14u) {
        color=signalColor(tint.z)*tint.x;
    } else if(kind==15u) {
        float travel=fract(.083*time+tint.y);
        float t=sat(uv.y);
        float head=1.-smoothstep(.0,.10,abs(t-(1.-travel)));
        float tail=.46+.64*(1.-smoothstep(.16,1.,t));
        color=signalColor(sat(tint.z+.36*t))*tint.x*(tail+.34*head);
#ifdef WORLDS_MOBILE
        // Integrate the strip across the pixel instead of sampling a
        // bright hairline that can disappear completely between frames.
        float pixel=max(.00001,length(vec2(dFdx(uv.x),dFdy(uv.x))));
        float radius=worldNorm.x;
        coverage=sat(min(2.*radius,.5*pixel+radius-abs(uv.x))/pixel);
#endif
    } else if(kind==16u) {
        color=mix(vec3(.51,.026,.162),vec3(1.,.249,.191),tint.z)*tint.x;
        color*=1.-.28*uv.y;
    } else {
        color=lacquer(p,n,view);
    }
    paint=vec4(color,coverage);
}
