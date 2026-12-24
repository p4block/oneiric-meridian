#version 460
#include "common.glsl"
#include "ink.glsl"
layout(location=0) in vec3 worldPos;
layout(location=1) in vec3 worldNorm;
layout(location=0) out vec4 paint;

void main(){
    const vec3 pearl=vec3(.911,.942,.985);
    vec3 p=worldPos,n=normalize(worldNorm);
    float dist=length(p-eye);
    float coast=smoothstep(1350.,2300.,abs(eye.x));
    float nearby=1.-smoothstep(48.,868.,dist);
    if(dot(n,eye-p)<-.07*dist) discard;
    if(dist<157.){
        float wash=windField(p*.00162+time*.0005).r;
        if(dist<27.+121.*wash+14.*hash12(gl_FragCoord.xy-cam.viewportOrigin.xy+cam.jitter.z)) discard;
    }
    float cloudShade=smoothstep(-.7,.74,dot(n,cam.sun.xyz));
    float shade=smoothstep(.08,.64,cloudShade)+smoothstep(-2.,126.,p.y);
    vec2 st=(p.xy+p.z*vec2(.87,.41))*.0043;
    vec4 hatch=textureLod(etching,st,0.);
    float wisps=smoothstep(.47,.81,hatch.g*.84+hatch.a*.43);
    vec3 billow=pearl+vec3(.076,.053,.024)*(shade-1.6)*(.32+.68*nearby);
    billow-=vec3(.13,.092,.063)*wisps*(1.-smoothstep(-.4,.74,n.y));
    vec3 c=mix(billow,vec3(1.),coast*(1.-.41*nearby));
    paint=vec4(c,.988);
}
