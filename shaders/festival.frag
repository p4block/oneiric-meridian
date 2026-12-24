#version 460
#include "common.glsl"
layout(location=0) in vec3 worldPos;
layout(location=1) in vec3 worldNorm;
layout(location=2) in vec2 uv;
layout(location=3) in vec3 tint;
layout(location=4) flat in uint kind;
layout(location=0) out vec4 paint;
layout(binding=4) uniform Volume lighting;
layout(binding=12) uniform sampler2D brush;
layout(binding=13) uniform Volume pigments;

vec3 enamel(float t) {
    if(t<.16) return vec3(1.,.092,.133);
    if(t<.28) return vec3(.99,.31,.05);
    if(t<.43) return vec3(1.,.71,.11);
    if(t<.55) return vec3(.025,.75,.72);
    if(t<.69) return vec3(.09,.193,.48);
    if(t<.82) return vec3(.81,.057,.322);
    if(t<.93) return vec3(1.,.94,.76);
    return vec3(.081,.032,.087);
}

vec3 stonework(vec2 st,vec4 reliefMap) {
    vec2 grid=st+reliefMap.xy*.09;
    grid.x+=.5*mod(floor(grid.y),2.);
    vec2 f=fract(grid);
    float v=hash12(floor(grid));
    vec2 edge=min(f,1.-f);
    float bevel=smoothstep(.017,.061,min(edge.x,edge.y));
    return vec3(.74+.44*v,.69+.26*v,.63+.27*v)*(.64+.36*bevel);
}

void main(){
    vec3 n=normalize(worldNorm);
    vec3 p=worldPos;
    vec3 v=normalize(eye-p);
    float light=sunVisibility(p,n);
    float sun=sat(dot(n,cam.sun.xyz))*light;
    float reflected=sat(dot(normalize(cam.sun.xyz+v),n));
    vec2 st=uv+vec2(tint.y*29.,tint.y);
    vec4 chip=texture(rocks,st*.098);
    vec4 stroke=texture(brush,st*vec2(.121,.066)+chip.rg*.009);
    vec4 stain=texture(rocks,st*vec2(.035,.013));
    float salt=(stroke.b-.53)*.47+(stroke.a-.5)*.51+(chip.a-.5)*.42;
    vec3 base=vec3(.5);
    float gloss=.077;
    if(kind==19u) {
        // Limewash over patches of older paint and exposed brick.
        base=mix(vec3(.24,.325,.637),vec3(.965,.481,.265),tint.z);
        base=mix(base,vec3(.91,.18,.22),smoothstep(.59,.87,stain.b+.27*salt)*.65);
        float peel=smoothstep(.68,.76,stain.a+.36*(chip.b-.5)+.19*salt);
        if(peel>0.)
            base=mix(base,vec3(.54,.19,.15)*stonework(st*vec2(2.93,6.7),chip),peel*.89);
        float crack=smoothstep(.21,.26,chip.b-.32*chip.r);
        base*=.86+crack*.21+.4*(stain.a-.5);
        if(tint.z>.97&&abs(n.y)<.2) {
            vec2 grid=vec2(uv.x/2.54,p.y/3.1);
            vec2 f=abs(fract(grid)-.5);
            if(f.x<.19&&f.y<.319)
                base=hash12(floor(grid))>.858?vec3(2.7,1.3,.32):vec3(.14,.08,.23);
        }
    } else if(kind==20u){
        base=vec3(.96,.568,.337)*stonework(st*vec2(1.34,2.52),chip);
    } else if(kind==21u){
        vec2 tile=fract((p.xz+chip.rg*.015)*vec2(5.2,3.8));
        float crown=sin(tile.x*3.14159);
        base=vec3(.735,.214,.119)*(.53+.45*crown+.27*tile.y);
        gloss=.29*crown;
    } else if(kind==22u){
        float bar=smoothstep(.14,.29,fract(uv.y*8.39));
        base=mix(vec3(.12,.098,.174),vec3(.065,.264,.216),tint.y)*(.53+.47*bar);
    } else if(kind==23u){
        base=vec3(.268,.105,.117)*(.67+.53*stain.a+.12*sin(uv.x*116.+chip.b*4.));
    } else if(kind==24u || kind==30u) {
        base=vec3(.09,.069,.117);
        gloss=kind==24u?.32:0.;
    } else if(kind==25u){
        vec2 tile=uv*vec2(4.4,6.5);
        tile.x+=.5*mod(floor(tile.y),2.);
        float patina=hash12(floor(tile))+.51*(chip.a-.5);
        base=mix(vec3(.106,.133,.252),vec3(.096,.42,.394),sat(patina));
        base*=.69+.38*fract(tile.y);
        gloss=.73;
    } else if(kind==26u) {
        base=vec3(.91,.753,.59)*(.65+.57*chip.b);
    } else if(kind==27u) {
        vec3 window=mix(vec3(.88,.212,.048),vec3(1.14,1.02,.58),sat(.42+.7*salt+.61*(stain.b-.5)));
        float uneven=smoothstep(.21,.64,chip.a*.47+stain.a*.45+stroke.a*.23);
        float brightness=uv.y<.41?.97:.27+.76*uneven;
        paint=vec4(window*tint.x*brightness,1);
        return;
    } else if(kind==31u) {
        vec2 path=p.xz*vec2(1.91,2.77);
        vec3 paving=stonework(path,chip);
        base=vec3(.438,.342,.421)*paving*(.77+.42*chip.a);
        // A pair of narrow, timeworn mosaic bands leads to the covered way.
        float border=abs(abs(p.x)-1.21);
        if(border<.17 && p.z>-.41 && p.z<39.) {
            vec2 tile=abs(fract(p.xz*9.7)-.5);
            vec3 glaze=mix(vec3(.037,.37,.45),vec3(.97,.611,.218),
                          step(.5,tile.x+tile.y)+step(.14,border)*.35);
            base=mix(base,glaze,smoothstep(.24,.76,chip.b-.52*salt));
        }
        float gold=smoothstep(.71,.91,chip.a+.43*(stain.b-.5));
        base+=vec3(.31,.17,.043)*gold;
        gloss=.27*chip.a;
    } else if(kind==32u) {
        float stripe=smoothstep(.53,.57,fract(uv.x*2.38));
        base=mix(enamel(tint.z),vec3(.93,.712,.562),stripe*.66);
    } else if(kind==33u) {
        vec2 f=abs(fract(st*10.)-.5);
        base=mix(vec3(.046,.45,.53),vec3(1.,.56,.092),step(.51,f.x+f.y));
        gloss=.38;
    } else if(kind==34u) {
        base=vec3(.78,.419,.142);
        gloss=1.;
    } else {
        vec3 silk=enamel(tint.z)*tint.x;
        if(kind==28u) silk*=.49+.42*sun;
        paint=vec4(silk*(.89+.44*salt),1);
        return;
    }
    // Shadowed plaster takes on a cool indigo cast. A second, much softer
    // fill comes from the nearest patch of airborne pigment.
    vec3 ambient=mix(vec3(.071,.064,.152),vec3(.291,.331,.61),sat(.49+n.y*.38+n.x*.21));
    vec3 lightColor=vec3(1.24,.816,.477)*sun;
    vec3 body=base*(ambient+lightColor)*(.96+salt)*tint.x;
    float bounce=smoothstep(1.,8.,p.y)+.4;
    body+=vec3(.036,.024,.094)*bounce*sat(stain.a+salt);
    const vec3 origin=vec3(-64,-4,-44),span=vec3(128,80,160);
    vec3 field=sampleVolume(lighting,(p+n*.64-origin)/span).rgb;
    vec2 street=field.gb;
    vec3 margin=min(p-origin,origin+span-p);
    street*=smoothstep(0.,2.,min(margin.x,min(margin.y,margin.z)));
    body*=1.-.6*street.y;
    float bounceLight=street.x*(kind==24u?.23:kind==32u?.58:.81);
    body+=vec3(.95,.39,.115)*bounceLight*(.52+base*.67)*(.93+salt*.73);
    vec4 cloud=vec4(0.);
#ifdef WORLDS_MOBILE
    // Red stores clearance in one-metre cells. Allow for the 1.08 m
    // between taps and both interpolation footprints before skipping dye.
    if(field.r*255.<3.5)
#endif
        cloud=sampleVolume(pigments,(p+n*1.72-origin)/span);
    body+=cloud.rgb*cloud.a*(.092+.341*base);
    if(kind==31u) body+=cloud.rgb*cloud.a*(.43+.58*salt);
    float glint=pow(reflected,19.)*light;
    float worn=smoothstep(.65,.94,stroke.a*.61+chip.g*.71);
    float edge=pow(1.-abs(dot(v,n)),4.)*worn;
    body+=vec3(1.,.703,.285)*(gloss*(glint+.29*edge)+sun*worn*.29);
    // Vary the pigment along the brush marks in the material's own UVs.
    vec3 mark=mix(vec3(.79,.18,.18),vec3(.17,.52,.74),smoothstep(.41,.59,stroke.r));
    body+=mark*(stroke.b-.5)*.11+vec3(.88,.73,.77)*(.07*(stroke.a-.5));
    body*=.65+.35*smoothstep(-.31,1.21,p.y);
    if(kind==30u) body=vec3(.043,.015,.066);
    paint=vec4(body,1);
}
