// Composite the interface at output resolution, outside temporal history.
layout(binding=10) uniform sampler2D interfaceLayer;
vec4 interfaceAt(vec2 uv,bool stereo,out float distanceToPanel) {
    vec2 point=gl_FragCoord.xy;
    distanceToPanel=0.;
    if(stereo) {
        // A 1440 x 1080 virtual canvas at 1.5 m. Cancel subpixel
        // scene jitter for text so it remains still across frames.
        vec3 ray=viewRay(uv+cam.jitter.xy*.5);
        distanceToPanel=(1.5-cam.panelForward.w)/max(.001,dot(ray,cam.panelForward.xyz));
        vec2 pos=vec2(dot(ray,cam.panelRight.xyz),dot(ray,cam.panelUp.xyz))*distanceToPanel
                +vec2(cam.panelRight.w,cam.panelUp.w);
        point=vec2(720,540)+pos*vec2(1060,-1060);
    }
    vec2 st=(point-cam.uiRect.xy)/cam.uiRect.zw;
    if(any(lessThan(st,vec2(0))) || any(greaterThan(st,vec2(1)))) return vec4(0);
    return textureLod(interfaceLayer,st,0.).bgra*cam.uiEffects.x;
}

vec4 present(vec3 c,vec2 uv,bool stereo) {
    c=clamp(c,0.,1.);
    if(cam.uiEffects.x>0.){
        c*=1.-cam.uiEffects.y;
        float distanceToPanel;
        vec4 ui=interfaceAt(uv,stereo,distanceToPanel);
        c=c*(1.-ui.a)+ui.rgb;
    }
    c*=1.-cam.uiEffects.z;
    if(cam.options.w>0.) c=mix(c/12.92,pow((c+.055)/1.055,vec3(2.4)),greaterThan(c,vec3(.04045)));
    return vec4(c,1.);
}
