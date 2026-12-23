#version 460
#include "common.glsl"
layout(location=0) in vec2 uv;
layout(location=0) out vec4 paint;
layout(binding=6) uniform sampler2D scene;
layout(binding=7) uniform sampler2D depthImage;
layout(binding=8) uniform sampler2D history;

#include "resolve.glsl"

const vec3 lightDir=vec3(-.69,.285,.67);
const vec3 milk=vec3(.912,.944,.773);
vec3 sky(vec3 d) {
    vec3 p=d*vec3(1.,1.4,1.)*.61+vec3(.37,.45,.69);
    p.x+=time*.00081;
    vec2 billow=textureLod(vapour,p,0.).xy;
    vec2 cotton=textureLod(vapour,p*3.4,0.).xy;
    vec2 fine=textureLod(vapour,p*9.1,0.).xy;
    float layer=billow.x+.44*billow.y+.24*cotton.x+.11*cotton.y+.063*fine.y;
    float veil=smoothstep(.86,.99,layer+.04*fine.x);
    float facing=sat(dot(d,lightDir));
    float warmth=sq(facing);
    vec3 haze=mix(milk,vec3(.936,.963,.784),warmth);
    vec3 zenith=mix(vec3(.752,.841,.75),vec3(.932,.964,.79),veil);
    vec3 sky=mix(haze,zenith,smoothstep(.02,1.07,d.y)*.64);
    sky+=vec3(.021,.017,.007)*(veil+billow.y-.84);
    sky+=vec3(.042,.027,.014)*pow(facing,22.);
    return sky;
}

vec3 fog(vec3 surface,vec3 position,vec3 d,float distanceToSurface) {
    float depth=max(0.,distanceToSurface-56.);
    float y=position.y;
    float rise=smoothstep(210.,375.,y)*(1.-smoothstep(382.,461.,y));
    float horizontal=length(position.xz-eye.xz);
    float heightFactor=1.-.53*smoothstep(25.,370.,min(y,eye.y));
    float base=.00016*depth+pow(max(horizontal,0.)*.00159,3.21)*heightFactor;
    base*=1.-.81*rise;
    base+=.095*smoothstep(348.,520.,horizontal)*(1.-rise);
    vec3 air=mix(vec3(.402,.525,.534),milk,smoothstep(.28,2.6,base));
    vec3 color=mix(surface,air,1.-exp(-base));
    // Turbulent, ground-hugging clouds. Sample an advected volume in world
    // space, with a tighter octave at the intersection with the architecture.
    if(depth>0. && min(eye.y,y)<185.) {
        vec3 drift=vec3(time*.47,0.,time*.18);
        vec2 puff=textureLod(vapour,(position-drift)/125.,0.).xy;
        vec2 billow=textureLod(vapour,(position-drift)/47.,0.).xy;
        float detail=textureLod(vapour,(position-drift)/14.,0.).x;
        float edge=y+(puff.x-.5)*21.+(billow.x-.5)*14.+(detail-.5)*8.;
        float density=pow(depth/103.,1.54)*exp2(-max(-8.,edge-depth*.032)*.096);
        float cloud=0.;
        for(int i=0;i<4;++i){
            float f=(float(i)+1.)*.2;
            vec3 p=position-d*(depth*(1.-f));
            vec2 layer=textureLod(vapour,(p-drift)/238.,0.).xy;
            float altitude=p.y+(layer.x-.5)*62.+(layer.y-.5)*22.;
            cloud+=1.-smoothstep(-2.,37.,altitude);
        }
        density+=cloud*max(0.,depth-205.)*.00165;
        density*=.61+.45*(1.-smoothstep(0.,51.,y));
        density+=max(0.,depth-405.)*.016*(1.-smoothstep(90.,195.,edge));
        vec3 mist=mix(vec3(.274,.402,.411),milk,smoothstep(.018,2.3,density+base));
        // Seen from the air the bank has an illuminated, broken surface.
        // Anchor this lighting in the cloud layer rather than on the ground.
        if(eye.y>32. && d.y<-.01){
            vec3 q=eye+d*clamp((22.-eye.y)/d.y,0.,distanceToSurface)-drift;
            vec2 noise=textureLod(vapour,q/380.,0.).xy;
            float lace=textureLod(vapour,q/98.,0.).y;
            float backlight=smoothstep(.33,.9,noise.x*.65+noise.y*.33+lace*.25);
            mist+=vec3(.089,.069,.056)*(backlight-.67)*smoothstep(32.,96.,eye.y);
        }
        color=mix(color,mist,1.-exp(-density));
    }
    float height=max(0.,y-412.);
    float highHaze=smoothstep(378.,416.,min(y,eye.y));
    if(highHaze>0.){
        vec2 stratus=textureLod(vapour,(position-vec3(time*1.24,0.,0.))/264.,0.).xy;
        float vapor=exp(-max(0.,height+(stratus.x-.5)*31.)*.044);
        float density=(.00081+.0033*vapor)*max(0.,distanceToSurface-34.);
        vec3 light=mix(vec3(.55,.674,.642),milk,smoothstep(.12,1.,density));
        color=mix(color,light,highHaze*(1.-exp(-density)));
    }
    return color;
}
void main(){
    ivec2 pixel=ivec2(gl_FragCoord.xy);
    float raw=texelFetch(depthImage,pixel,0).x;
    vec3 ray=viewRay(uv);
    vec3 d=normalize(ray);
    vec3 pos=eye+ray*(.048/max(raw,.000001));
    float dist=length(pos-eye);
    vec3 color;
    if(raw<=0.){
        color=sky(d);
    } else {
        vec3 base=texelFetch(scene,pixel,0).rgb;
        color=fog(base,pos,d,dist);
        if(dist>1020.) color=mix(color,sky(d),smoothstep(1020.,1850.,dist));
    }
    paint=resolveFrame(color,pos,uv);
}
