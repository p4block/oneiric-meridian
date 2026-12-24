// A coarse fragment can straddle the last column of an odd-sized
// viewport. Keep depth and material reads inside the active scene.
ivec2 scenePixel() {
    ivec2 start=ivec2(cam.viewportOrigin.xy);
    return clamp(ivec2(gl_FragCoord.xy),start,start+ivec2(cam.resolution.xy)-1);
}

// The environments share the temporal history format and reprojection.
vec4 resolveFrame(vec3 color,vec3 pos,vec2 uv) {
    float depth=log2(max(.01,dot(pos-eye,forward)));
    if(cam.options.x>0.){
        vec4 last=cam.lastClip*vec4(pos,1.);
        // Project the unjittered centre of the current pixel. Cancelling the
        // subpixel offset here prevents stationary history from diffusing.
        vec2 sampleUV=(last.xy/last.w+cam.jitter.xy)*.5+.5;
        if(last.w>.0 && all(greaterThan(sampleUV,vec2(0))) && all(lessThan(sampleUV,vec2(1)))) {
            vec2 halfTexel=.5*cam.activeArea.xy/cam.resolution.xy;
            vec2 histUV=clamp(sampleUV*cam.activeArea.zw,halfTexel,cam.activeArea.zw-halfTexel);
            vec4 old=textureLod(history,histUV+cam.viewportOrigin.zw,0.);
            float delta=log2(max(last.w,.01))-old.a;
            float rejected=smoothstep(.043,.16,abs(delta));
            float motion=length((sampleUV-uv)*cam.resolution.xy);
            float blend=cam.options.x*(1.-.55*smoothstep(1.,18.,motion));
            // Newly exposed sky barely moves. Also test the camera's
            // translation in pixels at the old foreground depth.
            vec4 origin=cam.lastClip*vec4(eye,1.);
            vec2 baseline=(origin.xy-origin.w*(last.xy/last.w))*(.5*cam.resolution.xy);
            float parallax=length(baseline)*exp2(-old.a);
            blend*=1.-rejected*smoothstep(.035,.38,max(motion,parallax));
            // A jittered edge can still contain foreground colour on a
            // sky sample. Fade its inverse depth with the same weight.
            if(blend>0.) depth-=max(0.,delta+log2(blend));
            color=mix(color,old.rgb,blend);
        }
    }
    return vec4(color,depth);
}
