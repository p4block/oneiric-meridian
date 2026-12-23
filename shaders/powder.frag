#version 460
#include "common.glsl"
layout(location=0) in vec2 uv;
layout(location=0) out vec4 paint;
layout(binding=4) uniform Volume lighting;
layout(binding=6) uniform sampler2D scene;
layout(binding=7) uniform sampler2D depthImage;
layout(binding=8) uniform sampler2D history;
layout(binding=12) uniform sampler2D brush;
layout(binding=13) uniform Volume pigments;
#include "resolve.glsl"

vec3 dusk(vec3 d) {
    vec3 p=d*vec3(.819,.72,.84)+vec3(time*.0011,0.,0.);
    vec4 cloud=windField(p);
    vec4 paintCloud=windField(p*3.23);
    float height=d.y+(cloud.r-.5)*.11+.045*(paintCloud.g-.5);
    float warmth=smoothstep(.555,.788,height);
    vec3 sky=mix(vec3(1.,.968,.777),vec3(.872,.356,.465),warmth);
    // Stereographic sky coordinates keep the strokes round at the
    // horizon and continuous overhead. Drift with the high cloud.
    vec2 st=d.xz/max(1.+d.y,.125)+vec2(time*.0009,0.);
    vec4 lay=texture(brush,1.31*st)-.5;
    vec4 fleck=texture(brush,2.78*vec2(st.y,-st.x))-.5;
    sky+=vec3(.88,.73,.77)*(.10*lay.a+.06*fleck.a+.057*(lay.b+fleck.b));
    sky+=vec3(.089,.118,.049)*pow(sat(dot(d,cam.sun.xyz)),9.);
    sky+=vec3(.12,.078,.073)*(cloud.g-.5)+vec3(.074,.173,.089)*(paintCloud.r-.5);
    sky-=vec3(.31,.094,.069)*smoothstep(.698,.972,d.y);
    return sky;
}

vec3 haze(vec3 c,vec3 p,float dist,vec3 d,vec3 sky) {
    vec4 bank=windField(p*.0197+vec3(time*.0033,0.,0.));
    vec3 violet=mix(vec3(.157,.162,.377),vec3(.496,.31,.406),sat(bank.x+.24*d.y));
    vec3 air=mix(violet,vec3(1.,.759,.45),smoothstep(15.,70.,p.y));
    float path=dist*(.77+.38*bank.g)*(1.26-.49*smoothstep(8.,42.,p.y));
    float wash=1.-exp2(-.008*path);
    vec3 color=mix(c,air,wash);
    float far=1.-exp2(-.00011*sq(max(0.,path-39.)));
    vec3 veiled=mix(vec3(.496,.425,.531),sky,smoothstep(19.,63.,p.y));
    return mix(mix(color,veiled,far),sky,smoothstep(136.,213.,dist));
}

// Front-to-back extinction, clipped to both the scene depth and the dyed
// volume. The domain moves at two scales so that small eddies turn over
// while the plume as a whole remains tied to its source in the square.
vec3 procession(vec3 d,inout float dist,vec3 background) {
    const vec3 lo=vec3(-64,-4,-44),span=vec3(128,80,160);
    vec3 delta=eye-lo;
    vec3 inv=1./d;
    vec3 a=-delta*inv,b=(span-delta)*inv;
    vec3 entry=min(a,b),exitAt=max(a,b);
    float t=max(max(.4,entry.x),max(entry.y,entry.z));
    float end=min(min(dist,exitAt.x),min(exitAt.y,exitAt.z));
    if(end<=t) return background;
    float jitter=mix(.215,.785,volumeJitter(uv));
    vec3 breeze=vec3(.003,.0073,.0033)*time;
    vec3 sum=vec3(0);
    float view=1.,parallax=0.;
#ifdef WORLDS_MOBILE
    const float growth=.115,firstStep=1.1;
    const int steps=30;
#else
    const float growth=.042,firstStep=.584;
    const int steps=74;
#endif
    for(int i=0;i<steps && t<end && view>.009;i++) {
        float dt=min(firstStep+growth*t,end-t);
        // A cell is 1 m wide, trilinear support extends .25 m beyond
        // its edge, and the two eddies can move a sample by up to 1.65 m.
        ivec3 cell=ivec3(clamp(delta+d*t,vec3(0.),span-1.));
        float skip=texelFetch(lighting,cell,0).x*255.-2.9;
        if(skip>=dt) {
            // Advance in whole sample intervals so the positions used in
            // the next cloud are independent of how we crossed clear air.
            float count=floor(log2(1.+growth*skip/dt)/log2(1.+growth));
            t+=dt*max(1.,(pow(1.+growth,count)-1.)/growth);
            continue;
        }
        float depth=t+dt*jitter;
        vec3 p=eye+d*depth;
        vec4 wind=windField(p*.063-breeze)-.5;
        vec4 wisp=windField(p*.192-breeze*2.9+wind.rgb*.109)-.5;
        vec3 curl=clamp(wind.gbr*vec3(4.6,3.2,3.8)+wisp.brg*1.38,-1.65,1.65);
        vec4 hint=sampleVolume(pigments,(p-lo+curl)/span,false);
        float roughness=wind.r*.71+wind.a*.16+wisp.r*.41+wisp.a*.12;
        float density=max(hint.a*(1.+roughness*2.)-.127+roughness*.77,0.);
        density*=smoothstep(.006,.091,hint.a);
        float k=1.51*smoothstep(1.42,5.86,depth);
        float opacity=1.-exp2(-density*k*dt);
        float shade=wind.g*.85+wisp.g*.51+wisp.b*.26+wind.b*.73;
        shade+=.16*smoothstep(.15,.43,roughness)-.11*smoothstep(.58,.88,hint.a);
        float fragments=smoothstep(.21,.426,wisp.g+.5*wind.g);
        vec3 rgb=hint.rgb*(.86+shade);
        // The fine pigment rides the same wind field as the plume.
        rgb+=fragments*vec3(.16,.18,.1)+(wisp.a-.5)*vec3(.09,.074,.08);
        rgb+=vec3(.26,.193,.085)*smoothstep(.021,.53,shade-.71*roughness);
        rgb+=vec3(.039,.011,.078)*smoothstep(.021,.3,-shade);
        float high=smoothstep(33.,69.,p.y);
        rgb=mix(rgb,vec3(1.,.817,.619),high*.52);
        float weight=view*opacity;
        sum+=rgb*weight;
        parallax+=weight/depth;
        view*=1.-opacity;
        t+=dt;
    }
    // Sample history at the apparent depth of the moving veil. A thick
    // cloud slides across a distant roof much faster than the roof itself.
    dist=1./(parallax+view/dist);
    return background*view+sum;
}

void main(){
    ivec2 pixel=ivec2(gl_FragCoord.xy);
    float raw=texelFetch(depthImage,pixel,0).x;
    vec3 base=texelFetch(scene,pixel,0).rgb;
    vec3 ray=viewRay(uv);
    vec3 d=normalize(ray);
    vec3 pos=eye+ray*(.048/max(raw,.000001));
    float dist=length(pos-eye);
    vec3 sky=dusk(d);
    vec3 c=raw<=0.?sky+base:haze(base,pos,dist,d,sky);
    c=procession(d,dist,c);
    paint=resolveFrame(c,eye+d*dist,uv);
}
