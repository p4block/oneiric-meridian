#ifndef VESPERS_GLSL
#define VESPERS_GLSL
const uint menhir=53u, shale=54u, rush=55u, chaff=56u, cowl=57u, silt=58u;
const vec3 coal=vec3(.034,.042,.034);
const vec3 bone=vec3(.983,.952,.794);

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
