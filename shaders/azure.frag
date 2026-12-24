#version 460
#include "common.glsl"
#include "ink.glsl"
layout(location=0) in vec2 uv;
layout(location=0) out vec4 paint;
layout(binding=6) uniform sampler2D scene;
layout(binding=7) uniform sampler2D depthImage;
layout(binding=8) uniform sampler2D history;
#include "resolve.glsl"

vec3 azure(vec3 d,float coast){
    float h=1.-smoothstep(-.052,.273,d.y);
    vec3 sky=mix(vec3(.258,.677,.914),vec3(.317,.705,.922),-d.x);
    vec3 c=mix(sky,vec3(.122,.647,.942),coast);
    return c+vec3(.095,.052,.022)*h*(.86-.43*d.x);
}

// Thin planes of colour on each wind-driven crest. Offset the two ends
// independently so the silhouette breaks up like the drag of a flat brush.
float crest(vec2 q,float spread,float noise) {
    float row=floor(q.y);
    q.x+=hash12(vec2(row,36.4))*9.;
    vec3 r=hash32(floor(q));
    vec2 p=fract(q)-.5;
    float edge=abs(p.y+.17*(r.y-.5)+p.x*.24*(r.z-.5))+.37*max(0.,abs(p.x)-r.x*.32);
    float band=spread*(.1+.77*r.z)-edge+noise*.071;
    return smoothstep(-.012,.013,band)*(1.-smoothstep(.41,.5,abs(p.x)));
}

vec3 sea(vec3 p,float dist,float coast) {
    vec2 g=p.xz;
    float L=log2(max(.01,dist/cam.resolution.y));
    vec2 flow=vec2(time*.31,time*.131);
    vec2 q=vec2(g.y,g.x);
    vec4 brush=textureLod(etching,q*vec2(.0021,.0087)+.003*flow,L+1.21)-.5;
    vec4 base=textureLod(rocks,q*vec2(.00043,.0016)+.001*flow+brush.rg*.011,L+.78)-.5;
    vec4 mid=textureLod(etching,(q+flow*1.6+base.rg*3.1)*vec2(.054,.26),L+6.32)-.5;
    vec4 tip=textureLod(rocks,(q-flow*.64)*vec2(.07,.34)+mid.rg*.028,L+7.13)-.5;
    float broken=base.a+base.b*.93+brush.b*.41+brush.a*.47+mid.a*.11+tip.a*.18;
    float chroma=1.-smoothstep(-1436.,1570.,g.x+broken*518.);
    float px=dist*dist/max(1.,eye.y*cam.resolution.y);
    vec2 waves=q+vec2(.23,1.)*sin(q.x*.033+q.y*.069+time*.78)+brush.rg*.56;
    float sheet=crest((waves-flow*1.8)*vec2(.027,.117),.34,broken);
    float band=crest((waves+flow)*vec2(.068,.303),.29,broken);
    float fine=crest((waves+mid.rg*.41-flow*.72)*vec2(.166,.981),.18,broken);
    float sharp=crest((waves+tip.rg*.053+flow*.34)*vec2(.43,3.8),.079,mid.b);
    float light=smoothstep(65.,193.,dist);
    float turquoise=light+broken*.38+.43*sheet+.24*band-.41;
    vec3 c=mix(vec3(.056,.352,.706),vec3(.016,.551,.845),step(.04,turquoise));
    c=mix(c,vec3(.014,.69,.722),step(.442,turquoise));
    c=mix(c,vec3(.046,.884,.896),step(.853,turquoise));
    c=mix(c,vec3(.069,.95,.965),step(.38,sheet*band+broken*.16));
    c=mix(c,vec3(.038,.284,.517),step(.92,band*sheet)*light);
    vec3 west=mix(vec3(.149,.461,.839),vec3(.216,.572,.894),
                  smoothstep(.0,.47,light+.278*broken+.15*sheet));
    c=mix(c,west,chroma)+vec3(.036,.054,.072)*broken;
    float distant=smoothstep(1.47,6.8,px);
    vec3 wide=mix(vec3(.027,.669,.743),vec3(.126,.499,.847),chroma);
    wide+=vec3(.19,.168,.135)*broken;
    c=mix(c,wide,distant*.94);
    float pier=1.-smoothstep(133.,232.,abs(p.z)+broken*124.);
    c=mix(c,vec3(.094,.398,.659),pier*smoothstep(1425.,2124.,dist)*.51);
    float nearWave=1.-smoothstep(.27,2.4,px);
    float cracks=fine*(1.-smoothstep(.7,4.,px));
    float glitter=smoothstep(.29,.51,mid.r+tip.a+mid.b*.52)*nearWave;
    float foam=(cracks*step(.73,sheet)+sharp*nearWave+glitter*.42)*
               (.064+.73*chroma)*smoothstep(48.,145.,dist);
    foam+=fine*sat(smoothstep(.28,.413,mid.a+tip.g)*.42+band*sheet*.35)*nearWave;
    float faraway=smoothstep(2062.,8912.,dist);
    if(dist<8.){
        for(int i=0;i<8;i++){
            vec4 source=cam.ripples[i];
            float age=time-source.z;
            if(source.w==0. || age<0. || age>2.3) continue;
            float phase=length(g-source.xy)-1.48*age;
            float amp=exp2(-sq(phase*5.7)-age*1.52)*smoothstep(.0,.04,age);
            foam+=amp*max(0.,sin(phase*37.))*1.6;
        }
    }
    c=mix(c,vec3(.963,1.,1.),sat(foam));
    vec3 haze=azure(normalize(p-eye),coast);
    return mix(c,haze,faraway);
}

// Trace a single stroke on the nearer side of each discontinuity. A
// second difference rejects foreshortened floors and other smooth slopes.
float outline(ivec2 pixel,float depth,float tag,vec3 pos,float coast){
    ivec2 start=ivec2(cam.viewportOrigin.xy),end=start+ivec2(cam.resolution.xy)-1;
    ivec2 l=max(pixel-ivec2(1,0),start),r=min(pixel+ivec2(1,0),end);
    ivec2 t=max(pixel-ivec2(0,1),start),b=min(pixel+ivec2(0,1),end);
    vec4 z=vec4(texelFetch(depthImage,l,0).x,texelFetch(depthImage,r,0).x,
                texelFetch(depthImage,t,0).x,texelFetch(depthImage,b,0).x);
    vec2 edge=2.-(z.xz+z.yw)/depth;
    bool cloud=tag>.93;
    float tolerance=cloud?.032:(tag<.12?.04:.005);
    float line=smoothstep(tolerance,tolerance*2.7,max(edge.x,edge.y));
    if(tag>.12 && !cloud) {
        vec4 n=vec4(texelFetch(scene,l,0).a,texelFetch(scene,r,0).a,
                    texelFetch(scene,t,0).a,texelFetch(scene,b,0).a);
        vec4 fold=tag-n;
        float crease=max(max(fold.x,fold.y),max(fold.z,fold.w));
        line=max(line,.88*smoothstep(.048,.107,crease));
    }
    float tooth=textureLod(etching,(pos.xy+pos.z*vec2(.56,.93))*.004,0.).a;
    return line*(.47+.63*tooth)*(1.-coast*.86)*(cloud?.79:1.);
}

void main(){
    ivec2 pixel=scenePixel();
    float raw=texelFetch(depthImage,pixel,0).x;
    vec3 ray=viewRay(uv);
    vec3 d=normalize(ray);
    float coast=smoothstep(1350.,2300.,abs(eye.x));
    vec3 pos=eye+ray*(.048/max(raw,.000001));
    vec3 c;
    if(d.y<0. && (raw<=0. || pos.y<0.)) {
        float dist=min(48000.,eye.y/(-d.y));
        pos=eye+d*dist;
        c=sea(pos,dist,coast);
    } else if(raw<=0.) {
        c=azure(d,coast);
    } else {
        vec4 base=texelFetch(scene,pixel,0);
        float ink=outline(pixel,raw,base.a,pos,coast);
        vec3 pigment=mix(vec3(.008,.035,.092),vec3(.053,.108,.188),base.b);
        c=mix(base.rgb,pigment,ink);
    }
    paint=resolveFrame(c,pos,uv);
}
