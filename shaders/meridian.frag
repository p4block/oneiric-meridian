#version 460
#include "common.glsl"
#include "ink.glsl"
layout(location=0) in vec3 worldPos;
layout(location=1) in vec3 worldNorm;
layout(location=2) in vec2 uv;
layout(location=3) in vec3 tint;
layout(location=4) flat in uint kind;
layout(location=0) out vec4 paint;
layout(binding=4) uniform sampler2D panels;

const vec3 pen=vec3(.025,.072,.16);
const vec3 pearl=vec3(.911,.942,.985);
const vec3 lightBlue=vec3(.64,.877,.984);

float stroke(float dist,float width,float pixel){
    return sat((width-abs(dist))/max(.0001,pixel)+.5)*sat(width*2.7/max(.0001,pixel));
}
float seam(float x,float pitch){
    return abs(fract(x/pitch+.5)-.5)*pitch;
}

// A lattice with sloping joints and staggered bays. Distort the two sets
// of seams in object space so the hairlines stay attached during flight.
float plates(vec2 p,vec4 brush,float pixel){
    vec2 wobble=sin(p.yx*.021+p*.011)*vec2(.074,.131);
    vec2 q=p/vec2(67,112)+wobble+vec2(.17,.043)+brush.rg*.006;
    q+=.063*sin(q*vec2(3.43,1.81)+q.yx*vec2(.38,1.91));
    vec2 a=abs(mod(q+vec2(.5,.75),vec2(1,1.5))-vec2(.5,.75));
    vec2 b=abs(mod(q,vec2(1,1.5))-vec2(.5,.75));
    float l=min(max(2.*a.x,a.x+2.*a.y),max(2.*b.x,b.x+2.*b.y));
    float split=seam(p.x+brush.g*.42+step(.72,b.y)*.27,23.7);
    float width=mix(.147,.702,smoothstep(.04,1.04,pixel));
    float line=stroke((1.-l)*41.,width,pixel);
    line=max(line,.52*stroke((1.-l)*41.-.541,.062,pixel));
    float m=stroke(split,.41,pixel)*smoothstep(.59,.72,cos(p.y*.067+floor(p.x/23.7)));
    return max(line,m*.72)*(.95+.41*brush.a);
}

vec3 marble(vec2 st,vec4 brush,float nearby,float coast,float lit,float pixel){
    vec3 surface=mix(pearl,vec3(1),coast);
    float ridge=dot(worldNorm,vec3(.036,.073,.014));
    surface+=ridge*(1.-coast)*(.42+.74*nearby);
    surface-=nearby*(1.-lit)*vec3(.22,.136,.049);
    float outline=plates(st,brush,pixel);
    vec2 tiles=fract(st/vec2(4.2,6.6));
    float joint=stroke(min(seam(st.x,4.2),seam(st.y,6.6)),.021,pixel);
    float panel=texture(panels,st*vec2(.013,.0049)).r;
    surface+=nearby*(panel-.5)*.064;
    surface=mix(surface,vec3(.23,.396,.61),joint*.52*nearby);
    float vent=stroke(seam(st.x,21.),.27,pixel)*step(.18,tiles.y)*step(tiles.y,.78);
    surface=mix(surface,vec3(.12,.28,.46),vent*nearby);
    return mix(surface,pen,outline*(1.-coast*.902));
}

vec3 city(vec3 p,vec3 n,vec2 st,vec4 brush,float nearby,float coast,float lit,float pixel){
    float h=smoothstep(247.,854.,p.y);
    vec3 distant=mix(vec3(.124,.313,.552),vec3(.161,.391,.655),h);
    vec3 strait=mix(vec3(.223,.337,.49),vec3(.119,.418,.721),smoothstep(196.,338.,p.y));
    distant=mix(distant,strait,coast);
    float top=max(n.y,0.);
    float face=dot(n,vec3(-.043,.07,.032));
    distant+=face*vec3(.35,.68,.87);
    vec3 blue=mix(vec3(.073,.168,.321),vec3(.175,.443,.734),lit);
    blue+=face+vec3(.15,.16,.12)*top+vec3(.02,.057,.118)*h;
    vec3 surface=mix(distant,blue,nearby);
    if(kind==38u) surface=mix(surface*.851,vec3(.039,.118,.24)+lit*vec3(.062,.166,.275),nearby);
    if(kind==40u) surface=mix(surface*.742,pen,nearby);
    if(kind==41u) surface=mix(surface*1.14,lightBlue*(.63+.37*lit),max(nearby,step(925.,p.y)*.56));
    if(kind==39u) surface=mix(surface,pearl*(.82+.18*lit),.43+.56*nearby);
    surface*=mix(1.,tint.x,.78);
    float seamY=seam(st.y+brush.x*.16,24.);
    float seamX=seam(st.x+brush.y*.29,13.);
    float section=stroke(min(seamY,seamX),.105,pixel);
    float tick=stroke(seam(st.x+st.y*.023+brush.y*.55,34.),.36,pixel)
              *smoothstep(.14,.37,sin(st.y*.054+tint.y*27.));
    surface=mix(surface,pen,(section*.58+tick*.38)*(1.-coast*.65));
    if(nearby>0.) {
        vec4 sheet=texture(panels,st*vec2(.011,.0056)+tint.y);
        vec2 s=st+vec2(tint.y*21.,0.);
        float dx=seam(s.x,2.4),dy=seam(s.y,4.);
        float glass=smoothstep(.096,.096+pixel,dx)*smoothstep(.78,.78+pixel,dy);
        vec2 pane=floor(s/vec2(2.4,4.));
        float r=hash12(pane);
        float window=glass*step(.237,hash12(floor(pane/vec2(5.,3.))));
        float factor=(1.-smoothstep(.16,1.08,pixel))*nearby;
        if(abs(n.y)<.38 && (kind==37u || kind==38u)) {
            vec3 reflected=reflect(normalize(p-eye),n);
            float high=smoothstep(.057,.61,reflected.y);
            float streak=smoothstep(.27,.98,sin((s.x-s.y*.19)*.36));
            vec3 tintSky=mix(vec3(.042,.151,.32),vec3(.336,.724,.97),.53*lit+.35*high);
            tintSky*=.81+.16*r+.07*fract(s.y*.25);
            tintSky+=(streak*.046+.041*step(.74,streak))*(.5+high);
            float shadeLine=smoothstep(.93,.99,hash12(floor(pane*vec2(.16,.33))));
            tintSky+=shadeLine*vec3(.014,.093,.132);
            if(r>.91 && dy>1.46) tintSky=mix(tintSky,lightBlue,.45+(r-.91)*4.);
            surface=mix(surface,tintSky,window*factor);
        }
        surface+=vec3(.09,.138,.17)*factor*(sheet.r-.5);
        float joint=stroke(min(dx,dy),.047,pixel);
        surface=mix(surface,pen,factor*joint*.52);
    }
    return surface;
}

// Broad flurries of dry pigment across the slopes. Light breaks through
// on either side of the great shadow. A silver road follows the valley.
vec3 field(vec3 p,vec3 n,float distanceToEye,float light){
    vec2 q=p.xz;
    float lod=log2(max(.0001,distanceToEye/cam.resolution.y));
    vec4 brush=textureLod(etching,q*vec2(.0043,.0098),lod+1.1)-.5;
    vec4 small=textureLod(etching,(q+brush.rg*.71)*vec2(.032,.086),lod+3.89)-.5;
    vec4 rock=textureLod(rocks,q*vec2(.0016,.0032)+brush.rg*.019,lod+1.03)-.5;
    float fleck=.67*brush.b+.63*brush.a+.49*small.b+.25*small.a+.96*rock.a;
    vec3 shadow=vec3(.06,.121,.254);
    vec3 grass=vec3(.223,.627,.345);
    float sun=smoothstep(-.074,.039,fleck+.16+(n.x+n.z)*.34);
    if(tint.y>.2) {
        float green=smoothstep(.68,.87,tint.y);
        vec3 base=mix(vec3(.057,.052,.147),vec3(.043,.211,.195),green);
        float littoral=1.-smoothstep(0.,2.1,p.y);
        if(tint.y>.7 && tint.y<.9) {
            base=mix(vec3(.033,.136,.274),vec3(.136,.533,.347),step(.61+fleck*.21,n.y));
            base=mix(base,pearl,.81*(1.-smoothstep(.16,1.16,p.y)));
        }
        return (base+vec3(.04,.08,.105)*sun+fleck*.048)*(.36+.64*max(0.,n.y))
                   +vec3(.06,.344,.43)*littoral;
    }
    float flank=smoothstep(18.,112.,abs(p.x)+51.*rock.a);
    float rise=smoothstep(-1524.,-1405.,p.z);
    float coverage=flank*.51+rise*.46+.165*light;
    float value=fleck+coverage-.971+(n.x+n.z)*.32;
    value+=.097*(textureLod(rocks,q*vec2(.013,.079),lod+4.4).a-.5);
    float green=smoothstep(-.016,.046,value);
    vec3 color=mix(shadow+fleck*.029,grass+vec3(.127,.16,.068)*(fleck+rock.b),green);
    color=mix(color,vec3(.365,.814,.557),.38*stroke(value,.017,.007));
    float s=max(0.,q.y+1540.);
    float bend=-.213*s/(1.+.031*s)*(1.-smoothstep(257.,768.,s));
    float road=abs(p.x-bend-rise*(1.3*sin(q.y*.033)+.54*sin(q.y*.077)));
    vec4 track=textureLod(etching,vec2(p.x-bend,p.z)*vec2(.047,.0011),lod+2.84)-.5;
    float width=.507+min(3.57,.022*s)+.41*smoothstep(-459.,-278.,p.z);
    float border=(road+track.r*.76+rock.g*.69+small.b*.39)/width;
    float path=1.-smoothstep(.88,1.07,border);
    float white=smoothstep(-.041,.083,track.a+.94*track.g+.28*rock.a+.19*brush.r
                  +.577*smoothstep(13.,31.,s)-.477);
    vec3 silver=mix(vec3(.09,.216,.397),pearl,white);
    float footway=smoothstep(-378.,-288.,q.y);
    silver=mix(silver,vec3(.282,.515,.688)+.071*track.a,footway);
    float rails=stroke(seam(road,.39),.023,.081)+stroke(road-width*.8,.041,.09);
    silver=mix(silver,pen,sat(rails)*(.49+.66*track.b));
    color=mix(color,pen,1.-smoothstep(.95,1.22,border));
    color=mix(color,silver,path);
    color=mix(color,pearl,footway*stroke(road-2.9,.127,.073));
    if(distanceToEye<44.) {
        float detail=texture(rocks,q*.089).a-.5;
        color+=detail*.13*(1.-smoothstep(6.,44.,distanceToEye));
    }
    return color;
}

vec3 paving(vec3 p,vec4 brush,float light,float pixel){
    float r=length(p.xz);
    // White processional ways connect the perimeter, the lower lift,
    // the gate and the second lift in front of the blade.
    float mainWay=abs(p.x-1.9)-8.;
    float radial=min(abs(p.x+p.z),abs(p.x-p.z))*.707-5.;
    float crossStreet=min(abs(p.z)-12.,abs(p.z+92.)-7.);
    float way=min(min(mainWay,radial),crossStreet);
    if(p.z< -54. && p.z> -92.) way=min(way,abs(p.x+58.)-12.);
    if(p.z>39.) way=min(way,abs(p.x+58.)-7.);
    if(kind==49u) way=-14.;
    float radius=abs(r-697.)-8.;
    float white=1.-smoothstep(-.24,.27,min(radius,way));
    vec3 c=mix(vec3(.183,.367,.541),vec3(.42,.646,.764),light);
    if(kind==43u || (r>529. && white<1.)) {
        float v=texture(rocks,p.xz*.011).a-.5+brush.a*.71;
        vec3 lawn=mix(vec3(.053,.253,.309),vec3(.254,.677,.364),smoothstep(-.1,.035,v));
        c=mix(c,lawn*(.6+.4*light),kind==43u?1.:smoothstep(529.,586.,r));
    }
    vec2 st=p.xz;
    float plates=min(seam(st.x,3.),seam(st.y,6.));
    c=mix(c,mix(vec3(.429,.634,.812),pearl,light),white);
    float joint=stroke(plates,.027,pixel);
    c=mix(c,pen,joint*.63);
    float line=stroke(way-1.,.294,pixel);
    float dash=stroke(way+1.,.073,pixel)*step(.22,fract((st.x+st.y)/9.));
    c=mix(c,vec3(.11,.329,.549),line);
    c=mix(c,lightBlue,dash);
    c+=brush.a*.034;
    if(kind==49u){
        vec2 q=uv-5.91;
        float d=max(abs(q.x),abs(q.y));
        float glyph=abs(abs(q.x)+q.y-1.);
        c=mix(vec3(.048,.281,.476),pearl,stroke(glyph,.23,pixel)*step(abs(q.x),2.));
        c=mix(c,vec3(.23,.966,1.),stroke(d-5.39,.113,pixel));
    }
    return c;
}

void main(){
    vec3 p=worldPos,n=normalize(worldNorm);
    float dist=length(p-eye);
    float coast=smoothstep(1350.,2300.,abs(eye.x));
    float nearby=1.-smoothstep(48.,868.,dist);
    float lit=max(dot(n,cam.sun.xyz),0.);
    float sun=sunVisibility(p,n);
    float illumination=mix(.147,1.,sun)*(.34+.66*lit);
    float pixel=max(.0001,dist*2.*cam.upTanY.w/cam.resolution.y);
    vec3 c;
    float tag=.48+dot(n,vec3(.171,.243,.082));
    if(kind==45u) {
        c=field(p,n,dist,sun);
        tag=.063;
    } else if(kind==47u) {
        if(dot(n,eye-p)<-.07*dist) discard;
        if(dist<157.){
            float wash=textureLod(vapour,p*.00162+time*.0005,0.).r;
            if(dist<27.+121.*wash+14.*hash12(gl_FragCoord.xy+cam.jitter.z)) discard;
        }
        float cloudShade=smoothstep(-.7,.74,dot(n,cam.sun.xyz));
        float shade=smoothstep(.08,.64,cloudShade)+smoothstep(-2.,126.,p.y);
        vec2 st=(p.xy+p.z*vec2(.87,.41))*.0043;
        vec4 hatch=textureLod(etching,st,0.);
        float wisps=smoothstep(.47,.81,hatch.g*.84+hatch.a*.43);
        vec3 billow=pearl+vec3(.076,.053,.024)*(shade-1.6)*(.32+.68*nearby);
        billow-=vec3(.13,.092,.063)*wisps*(1.-smoothstep(-.4,.74,n.y));
        c=mix(billow,vec3(1.),coast*(1.-.41*nearby));
        tag=.988;
    } else if(kind==46u) {
        if(tint.z>.95) c=vec3(.028,.039,.068)*(.72+.4*max(n.y,0.));
        else if(tint.z>.48) c=mix(vec3(.037,.069,.142),vec3(.107,.184,.198),step(.64,tint.y));
        else {
            float leaf=texture(rocks,p.xy*.11+p.z*.079).a;
            float patchLight=illumination+(leaf-.5)*.54;
            c=mix(vec3(.031,.153,.192),vec3(.115,.459,.339),smoothstep(.14,.211,patchLight));
            c=mix(c,vec3(.47,.821,.417),smoothstep(.49,.61,patchLight));
            c*=.81+.39*leaf;
        }
        c*=tint.x;
        tag=.063;
    } else if(kind==48u) {
        c=vec3(.015,.05,.106);
        tag=.063;
    } else if(kind<36u) {
        c=vec3(.029,.031,.087)+vec3(.039,.062,.091)*max(0.,n.y);
        if(kind==8u) c+=vec3(.13,.21,.33);
        if(kind==4u) c=mix(vec3(.047,.094,.194),lightBlue,lit);
        if(kind==9u) c*=.77;
        tag=.15;
    } else {
        vec2 st=abs(n.y)>.92?p.xz:uv;
        vec4 brush=texture(etching,st*.0157)-.5;
        if(kind==36u) c=marble(st,brush,nearby,coast,illumination,pixel);
        else if(kind==42u || kind==43u || (kind==49u && n.y>.78 && tint.y<.5)) {
            c=paving(p,brush,sun,pixel);
            tag=.104;
        } else if(kind==50u || (kind==49u && tint.y>.24 && tint.y<.63)
                            || (kind==52u && tint.y>.5)) c=vec3(.614,1.,1.);
        else if(kind==51u) {
            vec4 fleck=texture(rocks,p.xz*vec2(.016,.052)+time*.001);
            c=mix(vec3(.063,.438,.715),vec3(.314,.864,.952),step(.56,fleck.a));
            if(fleck.b>.61) c=pearl;
        } else c=city(p,n,st,brush,nearby,coast,illumination,pixel);
    }
    if(kind!=47u) {
        float haze=smoothstep(1750.,5400.,dist);
        c=mix(c,vec3(.318,.714,.934),haze*.63);
    }
    paint=vec4(c,tag);
}
