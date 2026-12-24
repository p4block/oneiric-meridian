#version 460
#include "common.glsl"
#include "ink.glsl"
layout(location=0) in vec2 uv;
layout(location=0) out vec4 paint;
layout(binding=6) uniform sampler2D scene;
layout(binding=7) uniform sampler2D depthImage;
layout(binding=8) uniform sampler2D history;
#include "resolve.glsl"

vec3 sky(vec3 d) {
    vec3 q=d*vec3(1.,1.4,1.)*.88;
    q.x+=time*.00081;
    vec4 cloud=windField(q);
    vec4 dust=windField(q*3.1);
    float turbulence=(cloud.r-.5)*.064+(dust.g-.5)*.034;
    float h=d.y+turbulence*smoothstep(.04,.23,d.y);
    vec3 color=dusk(h);
    color+=vec3(.113,.024,.056)*smoothstep(.59,.82,dust.g+.21*cloud.a)*
           (1.-smoothstep(.11,.35,h));
    // A black disc cuts into the setting sun on the far side of the water.
    float radius=length(d-cam.sun.xyz);
    float spill=exp2(-7.*radius);
    float rim=exp2(-58.*abs(radius-.161));
    color+=vec3(.48,.196,.037)*spill+vec3(.26,.17,.046)*rim;
    float disk=1.-smoothstep(.16,.162,radius);
    float shadow=1.-smoothstep(.137,.139,length(d-normalize(cam.sun.xyz+vec3(-.017,.024,-.027))));
    vec3 fire=mix(vec3(1.,.254,.13),vec3(1.,.793,.461),smoothstep(.061,.32,d.y));
    color=mix(color,fire,disk);
    color=mix(color,vec3(.021,.0,.013)+vec3(.32,.019,.078)*(1.-smoothstep(.1,.28,h)),shadow);
    // At altitude the distant flood and sky become one bank of dust.
    float below=smoothstep(.02,.85,-d.y);
    color*=1.-below*(.23+.46*cloud.x+.23*dust.w);
    return color;
}

vec3 haze(vec3 color,vec3 p,float distanceToSurface) {
    vec3 drift=vec3(time*.59,0.,time*.24);
    vec3 a=(p-drift)*vec3(.0057,.013,.0057);
    vec4 bank=windField(a);
    vec4 wind=windField(a*3.8);
    float smoke=bank.x+.31*wind.y+.17*bank.y;
    float y=p.y+(smoke-.74)*27.;
    float depth=max(0.,distanceToSurface-49.);
    float low=1.-smoothstep(2.,39.,y);
    float t=.000026*depth+sq(depth*.0031)*(.5+.79*low);
    t+=max(0.,smoke-.64)*.57*low*smoothstep(46.,155.,distanceToSurface);
    vec3 hue=mix(vec3(.19,.004,.079),carmine,smoothstep(.04,2.7,t));
    hue+=vec3(.15,.018,.079)*(wind.x-.49)*(1.-smoothstep(260.,510.,distanceToSurface));
    vec3 outColor=mix(color,hue,1.-exp2(-t));
    if(eye.y>6. && p.y<55.) {
        float rise=smoothstep(6.,59.,eye.y);
        vec3 ray=p-eye;
        // Project drifting strata into world space so the haze has
        // parallax where it curls in front of the silhouetted rooftops.
        vec3 q=eye+ray*clamp((eye.y-17.)/max(.01,-ray.y),0.,1.)-drift;
        vec4 band=windField(q*vec3(.0051,.017,.0051));
        vec4 stratus=windField(q*.017);
        float billow=band.x+.43*band.y+.19*stratus.y+.12*wind.x;
        float edge=p.y+(billow-.82)*42.;
        float density=(1.-smoothstep(1.,38.,edge))*smoothstep(56.,246.,distanceToSurface);
        vec3 red=mix(vec3(.31,.006,.136),vec3(.75,.064,.305),smoothstep(.34,1.3,billow));
        float amount=rise*density*(.28+smoothstep(.51,1.2,billow)*.29);
        outColor=mix(outColor,red,amount);
    }
    return outColor;
}

vec3 flood(vec3 d,vec3 p,float dist,vec3 base,float raw) {
    // At grazing angles one pixel spans many metres of water. Filter the
    // short waves away before looking up the reflected image.
    vec2 g=p.xz;
    float lod=log2(max(.01,dist*1.65/cam.resolution.y)*1024.);
    vec4 basin=textureLod(etching,g*.026,lod-5.);
    vec4 tide=textureLod(rocks,g*.093+vec2(time*.004,-time*.011),lod-3.);
    vec4 ripple=textureLod(rocks,g*vec2(.34,.72)+vec2(-.017,.021)*time,lod-.9);
    vec4 flakes=textureLod(etching,g*.38,lod-1.6);
    vec2 slope=(tide.rg-.5)*.62+(ripple.rg-.5)*.44;
    float wake=0.;
    if(dist<23.) {
        for(int i=0;i<8;i++) {
            vec4 source=cam.ripples[i];
            float age=time-source.z;
            if(source.w==0. || age<0. || age>2.3) continue;
            vec2 delta=g-source.xy;
            float r=length(delta);
            float phase=r-1.43*age;
            float amp=exp2(-sq(phase*5.7)-age*1.52)*smoothstep(0.,.04,age);
            float wave=amp*sin(phase*37.);
            slope+=delta/max(.04,r)*wave*.74;
            wake+=max(wave,0.);
        }
    }
    float rough=(.4+.68*basin.r)*(.6+.4*smoothstep(.2,.6,ripple.a));
    vec2 offset=slope*vec2(.014,.059)*rough;
    vec2 t=clamp(uv+offset,.0001,.9999);
    ivec2 px=ivec2(t*cam.resolution.xy)+ivec2(cam.viewportOrigin.xy);
    float tap=texelFetch(depthImage,px,0).x;
    vec3 ray=viewRay(t);
    // Keep a foreground object from leaking into its own reflection.
    if(ray.y<0. && (tap==0. || eye.y+.048*ray.y/tap<0.)){
        d=normalize(ray);
        raw=tap;
        base=texelFetch(scene,px,0).rgb;
    }
    vec3 reflected=vec3(d.x,-d.y,d.z);
    vec3 image;
    if(raw<=0.) image=sky(reflected)+base;
    else {
        vec3 q=eye+d*(.048/(raw*dot(d,forward)));
        image=haze(base,vec3(q.x,-q.y,q.z),distance(eye,q));
    }
    float dry=basin.a+.31*tide.a+.19*flakes.b-.14*basin.g;
    float shallows=1.-smoothstep(.48,.71,dry);
    float wash=smoothstep(.71,.95,ripple.a+.28*tide.a+.13*flakes.b);
    float fresnel=1.-sat(-d.y);
    float reflectivity=(.043+.71*shallows+.28*wash)*(.26+.79*fresnel*fresnel);
    vec3 color=image*reflectivity;
    color+=vec3(.69,.083,.194)*wake*(.42+.58*fresnel);
    color+=vec3(.22,.011,.078)*wash*(.31+.52*shallows);
    color+=vec3(.13,.01,.063)*smoothstep(.65,.97,flakes.b)*tide.b;
    return haze(color,p,dist);
}

void main(){
    ivec2 pixel=scenePixel();
    float raw=texelFetch(depthImage,pixel,0).x;
    vec4 surface=texelFetch(scene,pixel,0);
    vec3 base=surface.rgb;
    vec3 ray=viewRay(uv);
    vec3 d=normalize(ray);
#ifdef WORLDS_MOBILE
    // Thin lights are composited over opaque surfaces in the mesh pass.
    // Complete partially covered pixels where they cross the sky.
    if(raw>0. && surface.a<1.) base+=dusk(abs(d.y))*(1.-surface.a);
#endif
    vec3 pos=eye+ray*(.048/max(raw,.000001));
    float dist=length(pos-eye);
    vec3 color;
    bool water=d.y<0. && (raw==0. || pos.y<.0001);
    if(water) {
        dist=min(48000.,eye.y/(-d.y));
        pos=eye+d*dist;
    }
    if(dist>=810.) {
        color=sky(d);
        if(!water && raw==0.) color+=base;
    } else {
        color=water ? flood(d,pos,dist,base,raw) : haze(base,pos,dist);
        if(dist>410.) color=mix(color,sky(d),smoothstep(410.,810.,dist));
    }
    paint=resolveFrame(color,pos,uv);
}
