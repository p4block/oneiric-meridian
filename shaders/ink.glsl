#ifndef INK_GLSL
#define INK_GLSL
layout(binding=12) uniform sampler2D etching;
const vec3 amber=vec3(1.,.663,.423);
const vec3 rose=vec3(.994,.033,.18);
const vec3 carmine=vec3(.71,.071,.335);

vec3 signalColor(float tint) {
    vec3 coal=mix(vec3(.86,.012,.327),vec3(1.,.188,.192),smoothstep(.0,.48,tint));
    return mix(coal,vec3(1.,.805,.417),smoothstep(.33,1.,tint));
}

// The colour at the horizon is also the limit of the distance fog.
vec3 dusk(float altitude){
    float h=max(0.,altitude);
    float t=1.-smoothstep(.0,.54,h);
    float hue=smoothstep(.02,.42,h);
    return mix(carmine,vec3(.61,.022,.171),hue)*t;
}
#endif
