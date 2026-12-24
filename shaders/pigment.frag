#version 460
#include "common.glsl"
layout(location=0) in vec2 uv;
layout(location=0) out vec4 paint;
layout(binding=7) uniform sampler2D depthImage;
#include "pigment.glsl"

void main() {
    ivec2 pixel=ivec2(uv*cam.resolution.xy)+ivec2(cam.viewportOrigin.xy);
    float raw=texelFetch(depthImage,pixel,0).r;
    vec3 ray=viewRay(uv);
    float dist=length(ray)*(.048/max(raw,.000001));
    float parallax;
    vec4 layer=integratePowder(normalize(ray),dist,parallax);
    // Half floats represent integers through 2047 exactly. Store six bits
    // of opacity and five of log distance in the spare channel. The latter
    // is the harmonic mean of contributing depths, excluding the background.
    float opacity=1.-layer.a;
    float level=round(clamp(log2(max(1.,opacity/max(parallax,1.e-6)))*4.,0.,31.));
    paint=vec4(layer.rgb,level*64.+round(opacity*63.));
}
