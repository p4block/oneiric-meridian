#ifndef VESPERS_GLSL
#define VESPERS_GLSL
const uint menhir=53u, shale=54u, rush=55u, chaff=56u, cowl=57u, silt=58u;
const vec3 coal=vec3(.034,.042,.034);
const vec3 bone=vec3(.983,.952,.794);

#ifdef VESPERS_VERTEX
#if defined(WORLDS_MULTIVIEW) && defined(WORLDS_MOBILE)
layout(location=5) flat out vec3 viewOrigin;
layout(location=6) out vec3 viewOffset;
#endif
vec4 projectSurface(vec3 worldPos) {
    vec3 local=curvedPosition(worldPos);
#if defined(WORLDS_MULTIVIEW) && defined(WORLDS_MOBILE)
    viewOrigin=eye;
    viewOffset=local-eye;
#endif
    return project(local);
}
#endif

// The veil replaces the surface completely at this range. Use the same
// ray in the material and atmosphere passes, including curved terrain.
const float veilEnd=463.;
float aerialDistance(float dist,float rayY) {
    float altitude=smoothstep(18.,174.,eye.y)*min(3.24,.0059*max(eye.y,0.));
    return dist/(1.+altitude*smoothstep(-.04,.64,-rayY));
}

// Snap the crosswind frequency to whole repeats around the habitat.
// Both ends of the unwrapped height field then carry the same pigment.
float ringRate(float f) {
    return round(f*cam.cylinder.y)/cam.cylinder.y;
}

float stoneShadow(vec3 p,vec3 n,float offset,float bias) {
    vec3 st=(cam.lightClip*vec4(p+n*offset,1.)).xyz;
    if(st.z<0. || st.z>1.) return 1.;
    return textureLod(shade,vec3(.5*st.xy+.5,st.z+bias),0.);
}
#endif
