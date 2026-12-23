#version 460
#include "common.glsl"
layout(location=0) in vec2 uv;
layout(location=0) out vec4 paint;
layout(binding=6) uniform sampler2D scene;
layout(binding=7) uniform sampler2D depthImage;
layout(binding=8) uniform sampler2D history;
layout(binding=12) uniform sampler2D brush;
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

#ifdef WORLDS_MOBILE
layout(binding=14) uniform sampler2D powderLayer;

vec4 reconstructPowder(float dist,out float parallax) {
    // Unpack before filtering. Keep a plume behind the building that
    // occludes it even if the two straddle the same coarse texel.
    ivec2 size=textureSize(powderLayer,0);
    vec2 p=uv*vec2(size)-.5,f=fract(p);
    ivec2 q=ivec2(floor(p));
    ivec2 a=max(q,ivec2(0)),b=min(q+1,size-1);
    vec4 c0=texelFetch(powderLayer,a,0);
    vec4 c1=texelFetch(powderLayer,ivec2(b.x,a.y),0);
    vec4 c2=texelFetch(powderLayer,ivec2(a.x,b.y),0);
    vec4 c3=texelFetch(powderLayer,b,0);
    vec4 code=vec4(c0.a,c1.a,c2.a,c3.a);
    vec4 level=floor(code/64.);
    vec4 inverseDepth=exp2(-level*.25);
    vec4 opacity=(code-level*64.)/63.;
    vec4 weight=vec4(1.-f.x,f.x,1.-f.x,f.x)*vec4(1.-f.y,1.-f.y,f.y,f.y);
    weight*=smoothstep(.85,1.08,dist*inverseDepth);
    vec3 sum=c0.rgb*weight.x+c1.rgb*weight.y+c2.rgb*weight.z+c3.rgb*weight.w;
    parallax=dot(weight*opacity,inverseDepth);
    return vec4(sum,1.-dot(weight,opacity));
}
#else
#include "pigment.glsl"
#endif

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
    float parallax;
#ifdef WORLDS_MOBILE
    vec4 layer=reconstructPowder(dist,parallax);
#else
    vec4 layer=integratePowder(d,dist,parallax);
#endif
    // Reproject at the apparent depth of the moving veil.
    dist=1./(parallax+layer.a/dist);
    c=c*layer.a+layer.rgb;
    paint=resolveFrame(c,eye+d*dist,uv);
}
