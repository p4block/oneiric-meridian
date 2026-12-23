layout(binding=4) uniform Volume lighting;
layout(binding=13) uniform Volume pigments;

// Front-to-back extinction, clipped to both the scene depth and the dyed
// volume. The domain moves at two scales so that small eddies turn over
// while the plume as a whole remains tied to its source in the square.
vec4 integratePowder(vec3 d,float dist,out float parallax) {
    parallax=0.;
    const vec3 lo=vec3(-64,-4,-44),span=vec3(128,80,160);
    vec3 delta=eye-lo;
    vec3 inv=1./d;
    vec3 a=-delta*inv,b=(span-delta)*inv;
    vec3 entry=min(a,b),exitAt=max(a,b);
    float t=max(max(.4,entry.x),max(entry.y,entry.z));
    float end=min(min(dist,exitAt.x),min(exitAt.y,exitAt.z));
    if(end<=t) return vec4(0.,0.,0.,1.);
    float jitter=mix(.215,.785,volumeJitter(uv));
    vec3 breeze=vec3(.003,.0073,.0033)*time;
    vec3 sum=vec3(0);
    float view=1.;
#ifdef WORLDS_MOBILE
    const float growth=.115,firstStep=1.1;
    const int steps=30;
#else
    const float growth=.042,firstStep=.584;
    const int steps=74;
#endif
    for(int i=0;i<steps && t<end && view>.009;i++) {
        float dt=min(firstStep+growth*t,end-t);
        // A cell is 1 m wide, trilinear support extends .25 m beyond
        // its edge, and the two eddies can move a sample by up to 1.65 m.
        ivec3 cell=ivec3(clamp(delta+d*t,vec3(0.),span-1.));
        float skip=texelFetch(lighting,cell,0).x*255.-2.9;
        if(skip>=dt) {
            // Advance in whole sample intervals so the positions used in
            // the next cloud are independent of how we crossed clear air.
            float count=floor(log2(1.+growth*skip/dt)/log2(1.+growth));
            t+=dt*max(1.,(pow(1.+growth,count)-1.)/growth);
            continue;
        }
        float depth=t+dt*jitter;
        vec3 p=eye+d*depth;
        vec4 wind=windField(p*.063-breeze)-.5;
        vec4 wisp=windField(p*.192-breeze*2.9+wind.rgb*.109)-.5;
        vec3 curl=clamp(wind.gbr*vec3(4.6,3.2,3.8)+wisp.brg*1.38,-1.65,1.65);
        vec4 hint=sampleVolume(pigments,(p-lo+curl)/span,false);
        float roughness=wind.r*.71+wind.a*.16+wisp.r*.41+wisp.a*.12;
        float density=max(hint.a*(1.+roughness*2.)-.127+roughness*.77,0.);
        density*=smoothstep(.006,.091,hint.a);
        float k=1.51*smoothstep(1.42,5.86,depth);
        float opacity=1.-exp2(-density*k*dt);
        float shade=wind.g*.85+wisp.g*.51+wisp.b*.26+wind.b*.73;
        shade+=.16*smoothstep(.15,.43,roughness)-.11*smoothstep(.58,.88,hint.a);
        float fragments=smoothstep(.21,.426,wisp.g+.5*wind.g);
        vec3 rgb=hint.rgb*(.86+shade);
        // The fine pigment rides the same wind field as the plume.
        rgb+=fragments*vec3(.16,.18,.1)+(wisp.a-.5)*vec3(.09,.074,.08);
        rgb+=vec3(.26,.193,.085)*smoothstep(.021,.53,shade-.71*roughness);
        rgb+=vec3(.039,.011,.078)*smoothstep(.021,.3,-shade);
        float high=smoothstep(33.,69.,p.y);
        rgb=mix(rgb,vec3(1.,.817,.619),high*.52);
        float weight=view*opacity;
        sum+=rgb*weight;
        parallax+=weight/depth;
        view*=1.-opacity;
        t+=dt;
    }
    return vec4(sum,view);
}
