#version 460
layout(location=0) in vec2 coord;
layout(location=1) in vec3 radiance;
layout(location=0) out vec4 paint;
void main(){
    float r2=dot(coord,coord);
    float glow=exp2(-r2*32.)+exp2(-r2*5.2)*.13;
    paint=vec4(radiance*glow,0.);
}
