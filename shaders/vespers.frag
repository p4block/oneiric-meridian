#version 460
#if defined(WORLDS_MULTIVIEW) && defined(WORLDS_MOBILE)
// Avoid dynamically indexing the entire lighting block per fragment on
// Adreno. Interpolate the actual position in the eye's tangent plane.
#define SHARED_FRAME
#endif
#include "common.glsl"
#include "ink.glsl"
#include "vespers.glsl"
#include "land.glsl"
layout(location=0) in vec3 worldPos;
layout(location=1) in vec3 worldNorm;
layout(location=2) in vec2 uv;
layout(location=3) in vec3 tint;
layout(location=4) flat in uint kind;
#ifdef SHARED_FRAME
layout(location=6) in vec3 viewOffset;
#endif
layout(location=0) out vec4 paint;
layout(binding=4) uniform sampler2D strata;
layout(binding=13) uniform sampler2D fissures;

// The wind parts the roof of the storm in broad swathes. The same
// patches of sun fall on the ridge, the stones and the mourners.
float lightPool(vec3 p) {
    p.x=cam.cylinder.x*sin(p.x/cam.cylinder.x);
    vec2 k=p.xz-vec2(1.37,.59)*p.y;
    float cloud=textureLod(relief,k*.00269+vec2(.073*time*.01,.12),0.).a;
    float ray=dot(k,vec2(.77,.37))+(cloud-.5)*16.;
    float east=smoothstep(-14.,19.,ray);
    float breaks=smoothstep(7.,27.,p.z)*(1.-smoothstep(41.,98.,p.z));
    return (.453+.492*east+.16*breaks)*(.94+.26*cloud);
}
float visibility(vec3 p,vec3 n) {
    return stoneShadow(p,n,.058,.000047);
}

float bankShadow(vec3 p) {
    // Look up the windward slope, on the same height field the walker
    // uses, for the contact shadow under the crumbling lip of the bank.
    float dist=distance(p,eye);
    if(dist>=175.) return 1.;
    float slope=0.;
    // Sample both ends at the same mip. Distant mesh vertices represent
    // the coarser rings and would otherwise cast shadows on themselves.
    float y=landHeight(p.xz,textureLod(relief,tileUV(p.xz),0.));
    for(int i=0;i<5;++i){
        float t=.23*exp2(float(i));
        vec2 q=p.xz+t*cam.sun.xz;
        float h=landHeight(q,textureLod(relief,tileUV(q),0.));
        slope=max(slope,(h-y-.024)/t);
    }
    return 1.-smoothstep(.112,.475,slope)*(1.-smoothstep(48.,175.,dist));
}
vec2 windRows(vec2 p,vec2 rate) {
    return vec2(p.x*rate.x+p.y*ringRate(.042*rate.x),p.y*ringRate(rate.y));
}
vec3 earth(vec3 p,vec3 n,vec3 toEye) {
    vec4 macro=texture(relief,tileUV(p.xz));
    vec4 gravel=texture(rocks,p.xz*vec2(ringRate(.278),.278));
    vec4 dust=texture(rocks,p.xz*vec2(ringRate(1.636),1.636)+macro.gb*.56);
    // Cross bedding long exposed to a wind down the flank of the bank.
    vec2 drifts=p.zx+vec2(.094*macro.b+.061*gravel.a,0.);
    vec4 slate=texture(strata,windRows(drifts,vec2(.236,.043)));
    vec4 lines=texture(strata,windRows(drifts,vec2(.93,.17)));
    vec4 siltMarks=texture(etching,windRows(drifts,vec2(.51,.092)));
    vec2 grad=(gravel.rg-.5)*.147+(dust.rg-.5)*.14+(slate.gr-.5)*.113;
    vec3 grain=normalize(n+vec3(grad.x,0.,grad.y));
    float ndl=dot(cam.sun.xyz,grain);
    float h=.49*slate.b+.22*gravel.b+.19*dust.b+.1*lines.b;
    float cracks=smoothstep(.22,.51,h);
    float chips=sat(.71*macro.b+.47*macro.g+.57*gravel.a+.36*dust.a-.58);
    float vein=smoothstep(.46,.79,macro.a+.17*(gravel.a-.5)+.37*(slate.b-.48));
    float erosion=smoothstep(.51,.91,macro.g*.51+slate.a*.21+gravel.a*.43);
    float sun=lightPool(p)*visibility(p,n)*bankShadow(p);
    float diffuse=smoothstep(.023,.687,ndl)*sun;
    // A very pale runnel winds back towards the procession.
    float channel=dot(p.xz,vec2(1,.61))-9.57+1.33*macro.b+.38*slate.b;
    float track=exp2(-sq(channel*.665))*exp2(-sq((p.z-9.)*.068));
    float salt=smoothstep(.54,.89,erosion*.43+vein*.42+chips*.29+.46*track);
    float slope=smoothstep(.061,.34,1.-n.y);
    vec2 cuts=p.zx*vec2(.376,ringRate(.047))+vec2(ringRate(.019)*p.x,.14*p.y)+.034*macro.gb;
    vec4 bristle=mix(texture(etching,cuts),texture(etching,cuts.yx),slope);
    vec4 grit=texture(etching,p.zx*vec2(.772,ringRate(.168))+.101*macro.gb);
    // The local salt deposits end well before the open dunes.
    float shore=1.-smoothstep(70.,170.,abs(p.x));
    float dry=bristle.a*.67+grit.a*.33-.5;
    vec3 low=mix(vec3(.045,.054,.049),vec3(.124,.117,.052),sat(.21+n.y*.43+ndl*.41));
    vec3 sand=mix(vec3(.374,.256,.049),vec3(.665,.525,.151),.45*vein+.55*chips);
    sand=mix(sand,vec3(.678,.628,.374),.26*erosion+.36*salt+.48*track);
    vec3 body=low+sand*(diffuse*.903+.039*sun);
    body+=vec3(.143,.126,.069)*track*(.077+sun*.673);
    body+=vec3(.085,.073,.031)*shore*smoothstep(.0,7.,p.x)*exp2(-sq((p.z-6.)*.183))*(.17+.77*sun);
    body*=.588+.137*cracks+.464*h+.39*(siltMarks.a-.5)+.21*(lines.b-.42);
    body-=vec3(.026,.017,.0)*shore*(1.-smoothstep(-6.,1.,p.x))*exp2(-sq((p.z-9.)*.45));
    float sandbar=exp2(-sq((p.x-1.)*.043)-sq((p.z-21.)*.103));
    body+=vec3(.054,.048,.024)*sandbar*sun;
    body+=vec3(.218,.192,.124)*dry*mix(.57,1.1,sun);
    float chalk=smoothstep(.68,.834,grit.b*.45+bristle.a*.37+.33*slate.b);
    body+=vec3(.186,.186,.157)*chalk*(.16+.84*sun)*(.56+.44*track);
    float reflection=sat(dot(grain,normalize(cam.sun.xyz+toEye)));
    float shine=pow(reflection,76.)*(.046+.115*vein+.146*salt);
    float fleck=smoothstep(.787,.912,gravel.a*.56+.503*dust.a)*smoothstep(.41,.69,slate.b+track*.13);
    // Drag a nearly dry brush across the sand. The streaks follow the
    // surface, so moving past a bank reveals the short marks on its face.
    vec2 strokeUV=vec2(ringRate(.039)*p.x,.608*p.z+.019*macro.g+.14*p.y);
    vec4 brush=texture(etching,strokeUV,-.68);
    float ochre=brush.a-.5+.43*(brush.b-.5);
    float load=(.21+.57*sun)*(.53+.47*macro.b)*(1.-.56*slope);
    body+=vec3(.314,.213,.043)*ochre*load;
    body+=bone*load*.24*smoothstep(.317,.531,ochre+.073*track);
    return body+bone*sun*(shine+fleck*.69);
}

vec3 cliff(vec3 p,vec3 n,vec3 toEye) {
    vec2 q=uv+vec2(tint.y*27.,tint.y*34.);
    vec4 wash=texture(relief,q*vec2(.0141,.0087));
    vec4 chisel=texture(strata,q*vec2(.062,.019));
    vec4 glaze=texture(etching,q*vec2(.149,.061));
    vec4 flutes=texture(strata,q*vec2(.074,.05));
    vec4 worn=texture(strata,q*vec2(.268,.193)+.038*wash.ga);
    vec2 shift=vec2(wash.a,wash.b)*.26;
    vec4 pit=texture(rocks,q*vec2(.293,.143)+shift);
    vec4 small=texture(rocks,mat2(.804,.49,-.49,.804)*q+.29*pit.ba);
    vec4 streak=texture(etching,q*vec2(.28,.136));
    vec4 fault=texture(fissures,q*vec2(.0661,.075)+.017*wash.ga+.0049*pit.ba+.0031*worn.ab);
    vec4 flake=texture(fissures,mat2(.239,.033,-.026,.251)*q+.009*worn.ba);
    float joint=sat(fault.b+.69*flake.b)*smoothstep(.081,.68,flake.a+.37*(pit.a-.5));
    vec2 edges=fault.rg-.5+.71*(flake.rg-.5);
    vec2 grad=(flutes.rg-.5)*.76+(worn.rg-.5)*.33+(pit.rg-.5)*.36+(small.rg-.5)*.27;
    grad+=2.21*edges;
    vec3 tangent=normalize(vec3(-n.z,.0001,n.x));
    vec3 grain=normalize(n+tangent*grad.x+vec3(0,grad.y,0));
    float age=.22*flutes.b+.31*worn.b+.28*pit.b+.19*small.b;
    float height=p.y-landHeight(p.xz,textureLod(relief,tileUV(p.xz),0.));
    float scarp=smoothstep(.04,4.7,height);
    float strataLine=abs(fract(.162*(uv.y+tint.y*27.+.34*wash.g+.25*pit.b+.097*small.b))-.5);
    float fracture=(1.-smoothstep(.0,.015,strataLine))*smoothstep(.31,.77,wash.a);

    float light=dot(cam.sun.xyz,grain);
    float mask=visibility(p,n);
    float catches=.86*smoothstep(-.08,.97,light)+.14*sat(light);
    float exposure=smoothstep(-.243,1.,dot(cam.sun.xyz,n));
    float sun=mask*mix(.58,.959,smoothstep(2.,33.,height));
    float lip=smoothstep(.41,.83,tint.z+.26*(age-.54));
    float cavity=.73+.18*smoothstep(.25,.62,age)+.076*lip;
    float pale=sat(.41*wash.g+.27*wash.a+.32*age+.15*(streak.a-.5));
    float crust=smoothstep(.32,.85,pale+.12*flutes.a-.062);
    float dark=sat(.28+.25*lip+.186*flutes.a+.27*n.y);
    vec3 body=mix(vec3(.044,.059,.054),vec3(.124,.132,.089),dark)*cavity;
    body+=vec3(.029,.021,.011)*crust;
    body+=vec3(.027,.024,.016)*smoothstep(.2,.88,grain.y+.16*worn.g);
    vec3 sunlit=mix(vec3(.585,.478,.23),vec3(.967,.94,.731),.56*crust+.44*wash.a);
    body+=sunlit*(.56*exposure+.44*catches)*sun*cavity;
    float glint=smoothstep(.69,.97,dot(grain,normalize(cam.sun.xyz+toEye)));
    body+=bone*glint*sun*smoothstep(.32,.68,age)*.26;
    float stroke=smoothstep(.33,.69,chisel.b)-.5;
    float stain=smoothstep(.264,.61,flutes.b)*.58+.42*wash.b;
    body*=.951+.097*wash.b+.19*(streak.b-.5)+.14*stroke-.72*fracture;
    body*=.986+.193*(glaze.a-.5)+.14*(streak.r-.5);
    body+=vec3(.038,.034,.026)*(glaze.b+streak.b-1.)*mask;
    float stream=smoothstep(.71,.91,flutes.b+.33*(tint.z-.3));
    body+=vec3(.118,.104,.057)*stream*mix(.45,1.3,mask);
    float rivulet=(1.-smoothstep(.15,.26,chisel.b))*(.36+.5*wash.g);
    body*=1.-.29*rivulet;
    body+=vec3(.027,.024,.016)*(stain-.44)+vec3(.031,.032,.029)*(worn.a-.5);
    // The light catches a broken scab at the intersection of several
    // scales of weathering. There is no single repeating specular tile.
    float split=.31*pit.a+.37*worn.b+.39*small.b;
    float brightChip=smoothstep(.69,.972,grain.x+.14*pit.b)*smoothstep(.46,.764,split);
    float cavityEdge=smoothstep(.56,.73,.57*pit.a+.17*worn.b+.31*small.a);
    body*=.954+.138*cavityEdge;
    body+=vec3(.049,.051,.035)*cavityEdge*sat(.42-grain.z);
    body+=vec3(.147,.152,.114)*brightChip*mask;
    float damp=smoothstep(.25,.65,fault.a*.61+.38*wash.b+.15*(worn.b-.4));
    float flank=dot(edges,vec2(dot(tangent,cam.sun.xyz),cam.sun.y));
    body*=.76+.32*damp+.06*flake.a;
    body+=bone*max(.0,flank)*(.19+.68*sun);
    body*=1.-.74*smoothstep(.125,.91,joint);
    body+=vec3(.041,.024,.013)*smoothstep(.19,.62,joint);
    body*=.67+.33*scarp;
    return body*tint.x;
}
vec3 scree(vec3 p,vec3 n) {
    vec2 q=(p.xz+vec2(.41,.61)*p.y);
    vec4 bed=texture(rocks,q*.64);
    vec4 small=texture(strata,q*1.38);
    vec4 crack=texture(fissures,q*.4);
    float shade=dot(cam.sun.xyz,n)+.81*(bed.g-.5)+.43*(small.g-.5)+.93*(crack.r-.5);
    float sun=visibility(p,n)*lightPool(p);
    float wet=smoothstep(.64,.93,bed.a*.42+.59*small.b+.21*tint.y);
    vec3 chalk=mix(vec3(.425,.313,.107),vec3(.722,.654,.462),tint.y);
    vec3 shadeColor=mix(coal,vec3(.136,.117,.069),sat(.27+.67*n.y));
    vec3 color=shadeColor+chalk*sun*smoothstep(.0,.91,shade);
    color+=bone*wet*sun*smoothstep(.19,.8,shade)*.66;
    return color*tint.x*(.61+.41*bed.b+.17*small.b+.16*crack.a-.73*crack.b);
}
vec3 crown(vec3 p,vec3 n) {
    vec2 q=p.xz*mat2(.81,.59,-.59,.81);
    vec4 bed=texture(rocks,q*.094);
    vec4 worn=texture(strata,q*.152+bed.ab*.027);
    vec4 sand=texture(rocks,q*.752+.163*bed.ab);
    vec4 streak=texture(etching,q*.27);
    vec2 g=.54*(bed.rg-.5)+.37*(sand.rg-.5)+.21*(worn.rg-.5);
    float incidence=dot(normalize(n+vec3(g.x,0.,g.y)),cam.sun.xyz);
    float sun=visibility(p,n)*smoothstep(.0,.73,incidence);
    vec3 surface=mix(vec3(.352,.258,.147),vec3(.781,.682,.433),sat(worn.b+.31*streak.a));
    float grain=.53+.32*bed.b+.28*sand.b+.19*worn.b+.24*streak.a;
    return tint.x*grain*(coal+vec3(.092,.086,.061)+sun*surface);
}

void main(){
    vec3 p=worldPos;
    vec3 toEye=normalize(eye-p);
    vec3 geometric=cross(dFdx(p),dFdy(p));
#ifdef WORLDS_MOBILE
    // Keep the depth for the storm pass, but don't shade hidden material.
#ifdef SHARED_FRAME
    float len=length(viewOffset);
    float distanceInAir=aerialDistance(len,viewOffset.y/len);
#else
    vec3 ray=viewRay((gl_FragCoord.xy-cam.viewportOrigin.xy)/cam.resolution.xy);
    float len=length(ray);
    float distanceInAir=aerialDistance(len*(.048/max(gl_FragCoord.z,.000001)),ray.y/len);
#endif
    if(distanceInAir>veilEnd+6.) {
        paint=vec4(0.,0.,0.,1.);
        return;
    }
#endif
    if(dot(geometric,worldNorm)<0.) geometric=-geometric;
    vec3 facet=normalize(geometric+1.e-13*worldNorm);
    vec3 n=normalize(worldNorm+.26*facet);
    vec3 c;
    if(kind==silt) {
        c=earth(p,normalize(worldNorm),toEye);
    }else if(kind==menhir) {
        c=cliff(p,n,toEye);
    }else if(kind==shale) {
        c=tint.z>.5?crown(p,normalize(worldNorm)):scree(p,normalize(facet+worldNorm*.59));
    }else if(kind==cowl){
        vec4 wool=texture(etching,uv*vec2(.61,1.52));
        float raking=pow(1.-sat(abs(dot(n,toEye))),3.);
        float cloth=sat(dot(cam.sun.xyz,n))*visibility(p,n);
        vec3 folds=vec3(.115,.103,.071)*cloth+vec3(.143,.121,.087)*raking*cloth;
        c=vec3(.023,.026,.026)+folds*(.44+.79*wool.a);
        c*=tint.x*(.72+.57*wool.b);
    }else if(kind==chaff){
        c=mix(coal,bone,smoothstep(.2,.94,tint.y)*sat(dot(n,cam.sun.xyz)+.29))*tint.x;
    }else{
        float light=visibility(p,n)*lightPool(p);
        c=mix(coal,vec3(.52,.362,.093),(.04+.96*uv.y)*light)*tint.x;
    }
    paint=vec4(c,1.);
}
