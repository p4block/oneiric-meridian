#version 460
#include "common.glsl"
#ifdef WORLDS_MOBILE
const int bankSteps=3, dustSteps=4, cloudSteps=5;
#else
const int bankSteps=6, dustSteps=10, cloudSteps=12;
#endif
#include "ink.glsl"
#include "vespers.glsl"
layout(location=0) in vec2 uv;
layout(location=0) out vec4 paint;
layout(binding=6) uniform sampler2D scene;
layout(binding=7) uniform sampler2D depthImage;
layout(binding=8) uniform sampler2D history;
#include "resolve.glsl"

// The cylinder is filled with weather. The dark mass stays to windward,
// against a pale, diffuse strip of day along the other side of the valley.
vec3 distanceColor(vec3 d){
    float side=d.x+.126*(1.-d.z);
    vec3 west=mix(vec3(.158,.231,.151),vec3(.411,.386,.231),smoothstep(-1.11,-.14,side));
    vec3 east=mix(vec3(.423,.467,.374),vec3(.777,.826,.713),smoothstep(.36,1.24,side));
    return mix(west,east,smoothstep(.04,.84,side));
}

vec3 storm(vec3 d,vec3 farTint){
    vec3 wind=vec3(.00091,.00007,-.00042)*time;
    // Sample the far storm in the same fixed frame as the cloud sea.
    float r=cam.cylinder.x;
    float angle=eye.x/r;
    vec3 origin=vec3((r-eye.y)*sin(angle),eye.y+2.*(r-eye.y)*sq(sin(.5*angle)),eye.z);
    vec3 q=d+origin*.00068+wind;
    vec2 st=q.xy+q.z*vec2(.19,-.25);
    vec4 lay=textureLod(etching,st*.64,0.)-.5;
    vec4 bristle=textureLod(etching,st*1.27,0.)-.5;
    vec4 bristle2=textureLod(etching,st.yx*3.97,0.)-.5;
    q.xy+=bristle.rg*.044+bristle2.gr*.017+lay.rg*.036;
    vec4 mass=windField(q*.69+vec3(.23,.18,.32))-.5;
    vec4 curl=windField(q*2.31+mass.grb*.154)-.5;
    vec4 veil=windField(q*5.61+curl.rgb*.13)-.5;
    float turb=.36*mass.r+.142*curl.g+.069*veil.r+.046*bristle.b+.032*lay.a;
    float front=d.x+.18*d.y+.084*(1.-d.z)+turb;
    float high=smoothstep(.04,.44,d.y+.34*turb);
    float soot=smoothstep(-1.04,.16,front+.083*mass.b);
    vec3 dark=mix(vec3(.013,.055,.047),vec3(.178,.242,.173),soot);
    vec3 grey=mix(vec3(.421,.513,.434),vec3(.77,.829,.764),smoothstep(.11,1.08,front+.065*curl.r));
    float bright=smoothstep(-.201,.516,front-.354*d.y);
    vec3 sky=mix(dark,grey,bright);
    float rust=exp2(-sq((front+.115)*5.)-sq((d.y-.473)*3.42));
    sky+=vec3(.23,.115,.018)*rust*sat(.79+.6*curl.b-.51*mass.r);
    sky+=vec3(.106,.133,.093)*(turb+.63*curl.g)*(.29+.71*soot);
    sky=mix(farTint,sky,smoothstep(-.021,.39,d.y+.373*turb));
    // Draw the anvil as thin, successively nearer banks of vapour. The
    // short offset along the light samples the shadow of each rolling lip.
    float bank=d.x+d.y*.768+.206*(1.-d.z);
    float lift=d.x-d.y*.18+.104*(1.-d.z)+.49*turb;
    float zone=exp2(-sq((bank-.667)*3.14))*smoothstep(-.244,.153,lift);
    float billow=zone*smoothstep(.06,.269,d.y);
    if(billow>.002){
        vec3 p=origin*.00162+wind*1.93+vec3(.48,.71,.83);
        vec3 ray=d+vec3(bristle.rg*.041+bristle2.gr*.018,.0);
        ray+=.097*curl.rgb+.045*veil.rgb;
        vec3 off=vec3(.037,.049,.004);
        vec3 root=mix(vec3(.192,.254,.192),vec3(.633,.717,.673),smoothstep(-.11,.58,front));
        float haze=smoothstep(.08,.47,d.y+mass.r*.27);
        for(int i=0;i<bankSteps;++i) {
            float u=float(i)/float(bankSteps-1);
            vec3 at=p+ray*(1.97-.829*u);
            vec4 puff=windField(at);
            float occult=windField(at+off).r;
            float density=puff.r*.77+puff.g*.23+.167*veil.r+.092*bristle.a;
            float edge=smoothstep(.53,.73,density);
            float light=sat(.49+2.17*(puff.r-occult)+.38*curl.g);
            vec3 colour=mix(root,vec3(1.,.992,.873),light*(.59+.32*haze));
            colour+=vec3(.157,.136,.096)*(veil.g+bristle.a*.29+.43*puff.a-.25);
            sky=mix(sky,colour,billow*(.04+.641*edge));
        }
    }
    // Long strokes of warm, grazing light sweep across the cooler
    // shadow mass. The small strokes catch most strongly on their rims.
    float fold=bank+.34*turb+.094*curl.r+.026*bristle.a;
    float ridge=exp2(-sq((fold-.956)*12.2))+.76*exp2(-sq((fold-1.159)*11.3));
    float edgeLight=exp2(-sq((fold-.575)*7.1))+.93*exp2(-sq((fold-.416)*6.2));
    float pale=sat(.71*ridge+.46*edgeLight)*high*smoothstep(-.153,.221,lift);
    sky=mix(sky,vec3(.971,.966,.826),pale*(.31+.35*smoothstep(-.1,.263,curl.r+.28*lay.r)));
    sky+=vec3(.046,.061,.051)*billow*high;
    sky+=vec3(-.026,-.012,.003)*pow(sat(dot(cam.sun.xyz,d)),9.);
    sky+=vec3(.005,.013,.013)*high*smoothstep(.43,1.02,front);
    sky+=vec3(.073,.073,.062)*(bristle.a+.49*bristle2.a+.51*lay.a)*(.083+.917*billow);
    sky+=vec3(.096,.081,.047)*bristle.b*(.4*billow+pale);
    float hollow=exp2(-sq((fold-.797)*7.19));
    sky-=vec3(.116,.124,.088)*hollow*high;
    sky+=vec3(.029,.025,.019)*edgeLight*high;
    sky-=vec3(.046,.032,.031)*high*smoothstep(.27,.75,d.x)*exp2(-sq((d.y-.37)*3.1));
    float overcast=exp2(-sq((d.x-.13)*5.31)-sq((d.y-.302)*5.67));
    sky+=vec3(.103,.109,.081)*overcast;
    sky=mix(sky,vec3(.074,.141,.129),.31*exp2(-sq((d.x+.767)*6.)-sq((d.y-.3)*7.)));
    sky+=vec3(.02,.031,.013)*exp2(-sq((d.x+.629)*4.84))*smoothstep(.0,.32,d.y);
    // A pin of cold light behind the cover, framed by an opening in it.
    vec3 disk=normalize(vec3(.455,.524,1.));
    vec2 delta=vec2(dot(d-disk,normalize(vec3(1.,0.,-.455))),
                    dot(d-disk,normalize(cross(disk,vec3(1.,0.,-.455)))));
    float v=length(delta);
    if(v<.18 && dot(d,disk)>.0){
        float edge=smoothstep(.019,.023,v+.0013*bristle.b);
        float light=smoothstep(-.015,.021,delta.x+.004*veil.b);
        float face=(1.-edge)*(.12+.729*light);
        sky=mix(sky,vec3(.961,1.,1.),face);
        sky+=vec3(.043,.093,.149)*exp2(-sq(v*32.));
    }
    // Carry the warm, dry strokes into the haze with the cloud bank.
    vec3 wash=mix(farTint,sky,smoothstep(-.045,.125,d.y));
    float tone=dot(wash,vec3(.31,.52,.17));
    float load=smoothstep(.03,.28,tone)*(1.-.7*smoothstep(.41,.89,tone))+.051;
    float stroke=lay.a*.067+bristle2.a*.024+(bristle.b+bristle2.b)*.052;
    return wash+vec3(.89,.81,.62)*(load*stroke);
}

// A low, moving veil of loess. Integrating in world space lets the
// figures and shafts of shade interrupt it as the eye passes the stones.
vec3 sandstorm(vec3 base,vec3 d,float dist,float aerial,vec3 farTint) {
    vec3 drift=vec3(.0072,.0006,.0023)*time;
    float east=smoothstep(.03,1.,d.x);
    float slant=smoothstep(.31,.98,dot(d,normalize(vec3(.91,.03,.37))));
    // Clip the march to the lowest air. Only a short section of a
    // steep downward ray can possibly contain windblown dust.
    float path=min(dist,183.);
    float start=0.;
    if(d.y<-.01) start=clamp((eye.y-44.)/(-d.y),0.,path);
    if(d.y>.01) path=clamp((44.-eye.y)/d.y,0.,path);
    float stepLength=(path-start)/float(dustSteps);
    float jitter=volumeJitter(uv);
    vec3 at=eye+d*(start+(.27+.46*jitter)*stepLength);
    vec3 dust=vec3(0.);
    float weight=1.;
    if(stepLength>.0 && min(eye.y,eye.y+d.y*path)<44.){
        for(int i=0;i<dustSteps;++i) {
            vec3 p=at+d*(stepLength*float(i));
            float altitude=p.y-.5*sq(p.x-eye.x)/cam.cylinder.x;
            float h=altitude-textureLod(elevations,(p.xz+.5)/2048.,0.).r;
            vec3 k=vec3(p.x,altitude,p.z);
            vec4 puff=windField(k*vec3(ringRate(.004),.029,.008)+drift*.51);
            vec4 smoke=windField(k*vec3(ringRate(.013),.072,.036)+drift*2.33);
            float v=smoke.g*.39+puff.r*.59+puff.b*.24-.42;
            float ray=smoothstep(.17,.586,v);
            float density=(.00083+.013*ray)*exp2(-max(.0,h)*.42);
            float shroud=max(.0,density*(1.-smoothstep(66.,213.,length(p.xz-eye.xz))));
            float lit=stoneShadow(k,vec3(0,1,0),.19,.000127);
            float f=sat(stepLength*shroud)*weight;
            float scatter=.27+.59*lit;
            vec3 fine=mix(vec3(.562,.491,.261),vec3(.999,.911,.72),east);
            dust+=fine*scatter*f;
            weight-=f;
        }
    }
    vec3 p=eye+d*min(dist,131.);
    vec4 mist=windField(p*vec3(ringRate(.006),.026,.008)+drift*.71);
    float range=aerial*(.92+.19*mist.g);
    float haze=1.-exp2(-.00169*range-.000022*sq(max(0.,range-42.)));
    float halo=sq(slant)*smoothstep(5.,105.,dist);
    vec3 gold=vec3(.986,.843,.599);
    vec3 air=mix(vec3(.339,.349,.212),vec3(.701,.711,.556),east);
    vec3 veil=mix(air,farTint,.34+.66*haze);
    vec3 c=mix(base,veil,haze);
    c=dust+c*weight;
    c=mix(c,gold,.461*halo*(1.-smoothstep(31.,99.,p.y)));
    c=mix(c,farTint,.52*halo*smoothstep(69.,151.,dist));
    return mix(c,farTint,smoothstep(226.,veilEnd,aerial));
}

// In flight the eye can enter the body of the storm. Evaluate this
// layer in the cylinder's fixed Cartesian frame so the cloud field meets
// itself across the back meridian and continues through the axis.
vec3 cloudSea(vec3 c,vec3 d,float dist) {
    float r=cam.cylinder.x;
    float angle=eye.x/r;
    float a=sin(angle),b=cos(angle);
    mat2 basis=mat2(b,a,-a,b);
    vec3 origin=vec3(basis*vec2(0.,eye.y-r),eye.z);
    vec3 ray=vec3(basis*d.xy,d.z);
    vec3 offset=vec3(.00104,.00016,-.00039)*time;
    vec3 bristle=textureLod(etching,(d.xy+d.z*.57)*1.51,0.).rgb-.5;
    float path=min(dist,695.);
    float dt=path/float(cloudSteps);
    float jitter=volumeJitter(uv);
    vec3 outColor=vec3(0);
    float trans=1.;
    float alpha=smoothstep(62.,234.,eye.y);
    float sun=smoothstep(-.74,.81,d.x+.31*d.y);
    vec3 dark=mix(vec3(.108,.158,.115),vec3(.488,.534,.417),sun);
    for(int i=0;i<cloudSteps;++i){
        float t=dt*(float(i)+.23+.54*jitter);
        vec3 p=origin+t*ray;
        float altitude=r-length(p.xy);
        float envelope=smoothstep(114.,362.,altitude);
        // Below the cloud base the sample has zero extinction. On the
        // descent most steps can skip all three wind-field lookups.
        if(envelope==0.) continue;
        vec3 coord=(p+vec3(0,r,0))*vec3(.00079,.00118,.00069)+offset;
        vec4 mass=windField(coord);
        vec4 curl=windField(coord*4.38+mass.gbr*.14+.079*bristle);
        float shade=windField(coord+vec3(.062,.039,.015)).r;
        float density=.71*mass.r+.21*mass.g+.25*(curl.r-.48)+.043*bristle.g;
        float haze=smoothstep(.454,.709,density);
        float extinction=haze*.021+.0011;
        float light=sat(.26+1.93*(mass.r-shade)+.419*curl.g-.11*haze);
        vec3 vapourColor=mix(dark,vec3(.962,.944,.817),light*(.34+.66*sun));
        float w=trans*(1.-exp2(-dt*alpha*extinction*envelope));
        outColor+=w*vapourColor;
        trans-=w;
    }
    return outColor+trans*c;
}

void main(){
    ivec2 pixel=scenePixel();
    float raw=texelFetch(depthImage,pixel,0).x;
    vec3 base=texelFetch(scene,pixel,0).rgb;
    vec3 ray=viewRay(uv);
    vec3 d=normalize(ray);
    float dist=length(ray)*(.048/max(raw,.000001));
    vec3 farTint=distanceColor(d);
    vec3 c;
    float aerial=aerialDistance(dist,d.y);
    if(aerial>470.){
        c=mix(farTint,storm(d,farTint),smoothstep(470.,920.,aerial));
        if(raw<=0.) c+=base;
    }else{
        c=sandstorm(base,d,dist,aerial,farTint);
    }
    if(eye.y>62. && eye.y+max(d.y,.0)*min(dist,695.)>114.)
        c=cloudSea(c,d,dist);
    paint=resolveFrame(c,eye+d*min(dist,990.),uv);
}
