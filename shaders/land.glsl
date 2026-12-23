#ifndef LAND_GLSL
#define LAND_GLSL
// Pixel centres match the CPU terrain sampler (metres, +Z forwards).
vec2 regionUV(vec2 p){return (p+.5)/2048.;}
vec2 tileUV(vec2 p){return p/48.+.5/512.;}
float landHeight(vec2 p,vec4 data) {
    return textureLod(elevations,regionUV(p),0.).r + (data.r-.5)*.38;
}

float sunlight(vec2 p) {
    vec2 position=p+vec2(.13*time,0.);
    float clouds=textureLod(relief,position*.0027,0.).a;
    float shade=dot(p,vec2(.33,1.))+.85*clouds;
    float light=smoothstep(7.7,11.8,shade+1.9*textureLod(relief,p*.065,0.).b);
    float bands=.37+.63*smoothstep(.15,.55,clouds);
    return mix(light,bands,smoothstep(32.,98.,length(p)));
}
vec3 saffron(float light,float growth,float exposure) {
    vec3 unlit=vec3(.064,.061,.058);
    vec3 gold=mix(vec3(.21,.237,.025),vec3(.923,.858,.045),sat(growth));
    return mix(unlit,gold,exposure*light);
}
vec3 groundPaint(vec3 p, vec3 baseN, float stone) {
    vec2 t=p.xz+vec2(.23,-.46)*p.y;
    vec4 macro=texture(relief,tileUV(p.xz));
    vec4 bed=texture(rocks,t*.124);
    vec4 detail=texture(rocks,mat2(.72,-.44,.44,.72)*t);
    vec4 small=texture(rocks,t*3.1);
    vec2 grad=bed.rg-.5+(detail.rg-.5)*.7+(small.rg-.5)*.4;
    vec3 n=normalize(baseN+vec3(grad.x,0.,grad.y)*1.32);
    float brightness=dot(n,vec3(-.69,.55,.47));
    float stoneLight=dot(n,vec3(-.51,.35,.76));
    float cracks = bed.b*.5 + detail.b*.28 +small.b*.22;
    float cavity = smoothstep(.13,.56,cracks);
    float highlight = smoothstep(.48,1.,stoneLight)*(.25+.75*cavity);
    vec3 basalt=vec3(.084,.096,.106)+vec3(.166,.21,.23)*sat(brightness)*cavity;
    basalt+=vec3(.43,.48,.447)*highlight*(.47+detail.a*.53);
    basalt*=.74+.53*small.b;

    // Thin colonies in hollows, broken by bare stone on the windward slopes.
    float growth=macro.g*.56 + bed.a*.54 + detail.a*.42 + small.a*.31;
    growth+=.23*(baseN.y-1.)+.18*(cracks-.47) - stone*.167;
    float hills=smoothstep(.05,.92,macro.a);
    float bare=smoothstep(1.24,4.55,p.x)*smoothstep(8.,13.4,p.z)*(1.-smoothstep(17.,25.,p.z));
    bare*=1.-smoothstep(7.,14.,p.x);
    growth-=bare*.33*(.75+hills);
    float highland=smoothstep(3.,44.,p.y);
    float yellow=smoothstep(.899,1.071,growth-highland*.114);
    float fuzz=sat(.004+bed.b*.63+detail.a*.47+small.a*.36+.19*(growth-.8));
    float light=sunlight(p.xz)*(.72+.28*sunVisibility(p,baseN));
    light*=.82+.18*smoothstep(-.06,.59,brightness);
    vec3 petals=saffron(sat(.69+.42*brightness),fuzz,light);
    basalt=mix(vec3(.058,.059,.068),basalt,.06+.94*light);
    vec3 surface=mix(basalt,petals,yellow);
    float sparkle=smoothstep(.51,.91,small.a)*smoothstep(.65,.97,detail.b);
    surface+=stone*light*vec3(.132,.17,.176)*smoothstep(.12,.73,baseN.y)*(.29+detail.g);
    return surface+vec3(.21,.207,.134)*sparkle*light;
}
#endif
