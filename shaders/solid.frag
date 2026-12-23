#version 460
#include "common.glsl"
layout(binding=4) uniform sampler2D hull;
#include "land.glsl"
layout(location=0) in vec3 worldPos;
layout(location=1) in vec3 worldNorm;
layout(location=2) in vec2 uv;
layout(location=3) in vec3 tint;
layout(location=4) flat in uint kind;
layout(location=0) out vec4 outColor;

vec3 alloy(vec3 p,vec3 n,bool vault) {
    float sun=max(0.,dot(n,vec3(-.96,.21,-.19)));
    float penumbra=smoothstep(220.,516.,p.z);
    float cover=1.-.92*smoothstep(112.+102.*penumbra,257.+118.*penumbra,p.y)*(1.-smoothstep(382.,425.,p.y));
    cover*=.36+.64*smoothstep(38.,102.,p.y);
    sun*=1.-tint.z;
    if (p.y>410.) sun=max(sun,.78*n.y);
    vec2 coord=uv*vec2(.023,.011);
    if(vault) coord=uv*.015;
    vec4 strip=texture(hull,coord);
    vec4 micro=texture(hull,coord*4.76);
    vec4 stains=texture(rocks,p.xz*.015 + p.y*vec2(.004,.0065));
    float streak=(strip.g-.5)*.51+(strip.a-.5)*.22+(micro.g-.5)*.4;
    float plates=(strip.r-.5)*1.04+(micro.r-.5)*.54;
    float surface=(1.+streak+plates+.19*(stains.b-.5))*tint.x;
    float visibility=sunVisibility(p,n);
    float openSky=smoothstep(385.,423.,p.y);
    surface*=mix(.67,.28,openSky)+visibility*mix(.33,.72,openSky);
    float base=.047+sun*.425+openSky*.084;
    vec3 dark=vec3(.05,.058,.081);
    vec3 lit=vec3(.77,.948,.96);
    vec3 color=dark+lit*(base*surface*cover);
    float flake=smoothstep(.71,.95,strip.a)*smoothstep(.4,.63,micro.r);
    color+=vec3(.35,.34,.23)*flake*(.11+sun*.85)*cover;
    color-=vec3(.053,.06,.062)*(1.-smoothstep(.1,.33,micro.r))*sun*cover;
    float coolEdge=smoothstep(.52,.9,strip.g+.43*(strip.r-.5));
    color+=vec3(.059,.071,.061)*coolEdge*sun*cover;
    color+=vec3(.22,.23,.18)*smoothstep(.85,1.,strip.a)*strip.g*sun;
    if(vault && n.y<.5){
        float distToEdge=length(p.xz-vec2(-60,105));
        float spill=smoothstep(118.,507.,distToEdge);
        color=vec3(.043,.051,.064)+vec3(.032,.045,.054)*(.31+spill)*surface;
        color+=vec3(.098,.135,.134)*smoothstep(.56,.84,strip.r)*(.21+spill);
    }
    color+=strip.b*vec3(1.,.865,.54)*1.5;
    color+=vec3(.11,.092,.032)*openSky*visibility*max(n.y,0.);
    return color;
}
void main() {
    vec3 n=normalize(worldNorm);
    vec3 color;
    if(kind==2u){
        vec3 face=normalize(cross(dFdx(worldPos),dFdy(worldPos)));
        n=normalize(mix(n,face*sign(dot(face,n)),.71));
        color=groundPaint(worldPos,n,1.)*tint.x;
    } else if (kind==3u || kind==7u || kind==9u) {
        float sun=max(0.,dot(n,vec3(-.72,.59,.36)));
        float edge=pow(1.-abs(dot(n,normalize(eye-worldPos))),3.);
        vec3 cloth=kind==9u ? vec3(.145,.113,.087) : vec3(.063,.083,.101);
        color=cloth*(.59+.76*sun+.21*n.y)*tint.x;
        color+=vec3(.11,.141,.129)*edge*(.23+sun);
        vec3 stitch=texture(hull,uv*vec2(.55,.16)).rga;
        color*=.81+.41*stitch.y;
        color+=vec3(.022,.023,.02)*smoothstep(.42,.64,stitch.z);
        color=mix(color,vec3(.054,.064,.089)*tint.x,smoothstep(6.,28.,length(eye-worldPos))*.81);
    } else if(kind==8u) {
        vec3 v=normalize(worldPos-eye);
        vec3 r=reflect(v,n);
        vec3 metallic=mix(vec3(.029,.049,.067),vec3(.195,.244,.234),smoothstep(-.06,.02,r.y));
        metallic+=vec3(.28,.183,.068)*(.6+.4*r.x)*smoothstep(.28,.82,r.y);
        color=metallic+vec3(.205,.27,.25)*pow(1.-abs(dot(n,v)),4.);
    } else if(kind==4u) {
        color=vec3(.49,.324,.146)*tint.x*(.62+.31*n.y-.19*n.x);
    } else if(kind==5u) {
        color=mix(vec3(1.,.98,.8),vec3(1.,.58,.22),tint.y);
    } else if(kind==6u) {
        color=vec3(.063,.082,.108)*tint.x;
    } else {
        color=alloy(worldPos,n,kind==1u);
    }
    outColor=vec4(color,1.);
}
