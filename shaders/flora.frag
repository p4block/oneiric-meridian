#version 460
layout(binding=12) uniform sampler2D blooms;
layout(location=0) in vec2 uv;
layout(location=1) in vec3 tint;
layout(location=0) out vec4 paint;
void main(){
    vec4 petals=texture(blooms,uv);
    if(petals.a<.32) discard;
    vec3 pigment=petals.rgb/petals.a;
    paint=vec4(pigment*tint+vec3(.039,.042,.044),1.);
}
