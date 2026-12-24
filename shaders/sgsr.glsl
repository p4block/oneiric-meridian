// Adapted from Qualcomm's sgsr/v1/include/glsl/sgsr1_shader_mobile.frag.
// Copyright (c) 2025, Qualcomm Innovation Center, Inc. All rights reserved.
// SPDX-License-Identifier: BSD-3-Clause. See licenses/sgsr.txt.

// Keep the entire filter in float32. RelaxedPrecision on the original
// XR2 can corrupt tap weights, causing a checkerboard on high contrast edges.
precision highp float;
precision highp int;
// Lanczos approximation. Return the weight and its contribution to luma.
vec2 sgsrTap(float x,float y,float contrast,float scale) {
    float t=(x*x+y*y)*.55+clamp(abs(contrast)*scale,0.,1.);
    float a=t-4.;
    float w=(t*a-a)*(a*a);
    return vec2(w,w*contrast);
}

// RGBA mode uses green for luminance. History alpha holds log depth.
// Pixel coordinates refer to the active rectangle inside a larger image.
vec3 sgsr(vec2 pixel) {
    vec3 rgb;
    // Blend in a reconstruction of the coarser fragments before the
    // driver's rectangular boundary. The transition follows visual angle.
    float strength=1.;
    if(cam.options.y>0.) {
        vec2 p=uv*2.-1.-vec2(cam.jitter.w,cam.forwardShift.w);
        vec2 slope=p*vec2(cam.rightTanX.w,cam.upTanY.w);
        float outer=smoothstep(.30*.30,.49*.49,dot(slope,slope));
        strength=1.-outer;
        vec2 h=vec2(.5)*outer;
        rgb=outer<=0. ? at(pixel) : .25*(at(pixel+h)+at(pixel-h)+at(pixel+vec2(h.x,-h.y))+at(pixel+vec2(-h.x,h.y)));
        if(strength<=0. || cam.resolution.x>=cam.resolution.z) return rgb;
    } else rgb=at(pixel);
    vec2 grid=pixel+vec2(-.5,.5);
    vec2 origin=floor(grid);
    // Keep all four gathers in bounds even immediately after a scale drop.
    // Use the clamped linear sample for the outermost 1.5 source pixels.
    if(any(lessThan(origin,vec2(1,2))) ||
       any(greaterThan(origin,cam.resolution.xy-vec2(3,2)))) return rgb;
    vec2 stepUV=cam.activeArea.xy/cam.resolution.xy;
    vec2 st=(origin+cam.viewportOrigin.xy)*stepUV;
    vec4 l=textureGather(resolved,st,1);
    float edge=abs(l.z-l.y)+abs(rgb.g-l.y)+abs(rgb.g-l.z);
    if(edge<=4./255.) return rgb;
    // A hard on/off sharpening threshold flickers on low-contrast lines.
    strength*=.65*smoothstep(4./255.,44./255.,edge);

    vec4 r=textureGather(resolved,st+stepUV*vec2(2,0),1);
    vec4 v=vec4(textureGather(resolved,st+stepUV*vec2(1,-1),1).wz,
                        textureGather(resolved,st+stepUV,1).yx);
    float mean=(l.y+l.z+r.x+r.w)*.25;
    l-=mean;
    r-=mean;
    v-=mean;
    float scale=2.181818/max(dot(abs(l)+abs(r)+abs(v),vec4(1)),.0001);
    vec2 p=grid-origin;
    vec2 sum=sgsrTap(p.x,p.y+1.,v.x,scale);
    sum+=sgsrTap(p.x-1.,p.y+1.,v.y,scale);
    sum+=sgsrTap(p.x-1.,p.y-2.,v.z,scale);
    sum+=sgsrTap(p.x,p.y-2.,v.w,scale);
    sum+=sgsrTap(p.x+1.,p.y-1.,l.x,scale);
    sum+=sgsrTap(p.x,p.y-1.,l.y,scale);
    sum+=sgsrTap(p.x,p.y,l.z,scale);
    sum+=sgsrTap(p.x+1.,p.y,l.w,scale);
    sum+=sgsrTap(p.x-1.,p.y-1.,r.x,scale);
    sum+=sgsrTap(p.x-2.,p.y-1.,r.y,scale);
    sum+=sgsrTap(p.x-2.,p.y,r.z,scale);
    sum+=sgsrTap(p.x-1.,p.y,r.w,scale);
    float lo=min(min(l.y,l.z),min(r.x,r.w));
    float hi=max(max(l.y,l.z),max(r.x,r.w));
    float sharpened=clamp(2.*sum.y/max(sum.x,.0001),lo,hi);
    return rgb+strength*clamp(sharpened-(rgb.g-mean),-16./255.,16./255.);
}
