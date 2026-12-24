#version 460
#include "common.glsl"
#include "present.glsl"

layout(binding=9) uniform sampler2D resolved;
layout(location=0) in vec2 uv;
layout(location=0) out vec4 motion;

// OpenXR uses the change in Vulkan NDC between submitted frames. The
// history alpha already contains axial depth, including water and sky.
// Neither the camera's temporal jitter nor a change of scene resolution
// should look like movement to the compositor.
void main() {
    const float nearZ=.048,farZ=48000.;
    const float factor=farZ/(farZ-nearZ);
    // The guide and stats follow the head. Moving the world behind them
    // must not drag their text across the synthesized frame.
    motion=vec4(0.);
    if(cam.uiEffects.x>0.) {
        float distanceToPanel;
        if(interfaceAt(uv,true,distanceToPanel).a>.5) {
            gl_FragDepth=clamp((1.-nearZ/distanceToPanel)*factor,0.,1.);
            return;
        }
    }
    vec2 pixel=cam.options.z>1.5 ? uv*cam.resolution.zw : uv*cam.resolution.xy+cam.viewportOrigin.xy;
    float z=texelFetch(resolved,ivec2(pixel),0).a;
    float invZ=clamp(cam.options.z>1.5 ? z*.25 : exp2(-z),1./farZ,1./nearZ);
    gl_FragDepth=clamp((1.-nearZ*invZ)*factor,0.,1.);

    vec3 ray=viewRay(uv+.5*cam.jitter.xy);
    vec4 old=cam.lastClip*vec4(ray,0.)+(cam.lastClip*vec4(eye,1.))*invZ;
    if(cam.options.x>0. && old.w>.001) {
        vec2 delta=uv*2.-1.-old.xy/old.w;
        float dz=factor*nearZ*invZ*(1./old.w-1.);
        motion=vec4(delta,dz,0.);
    }
}
