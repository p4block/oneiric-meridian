#include "interface.hpp"
#ifdef __ANDROID__
#include "painter.hpp"
#else
#include <cairo/cairo.h>
#endif
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <format>

namespace worlds {
namespace {
struct Palette { vec3 ivory,muted,accent,ink; };
constexpr Palette meadow{{.917f,.937f,.834f},{.607f,.69f,.665f},{.918f,.826f,.226f},{.055f,.083f,.097f}};
constexpr Palette dusk{{1.f,.907f,.86f},{.81f,.647f,.69f},{1,.57f,.34f},{.069f,.019f,.044f}};
constexpr Palette festival{{1.f,.945f,.821f},{.697f,.725f,.843f},{1.f,.65f,.345f},{.061f,.063f,.158f}};
constexpr Palette meridian{{.913f,.958f,1.f},{.593f,.765f,.909f},{.314f,.915f,.953f},{.041f,.131f,.269f}};
constexpr Palette vespers{{.954f,.924f,.816f},{.702f,.721f,.61f},{.881f,.646f,.291f},{.05f,.072f,.056f}};
constexpr const Palette& palette(Environment environment) {
    if(environment==Environment::Vespers) return vespers;
    if(environment==Environment::Meridian) return meridian;
    if(environment==Environment::Festival) return festival;
    return environment==Environment::Floodplain?dusk:meadow;
}

// Rasterise small UI surfaces only on a change. The world and lens effects
// stay on the GPU and there is no UI texture transfer during normal play.
#ifdef __ANDROID__
using android::Painter;
#else
struct Painter {
    cairo_surface_t* surface;
    cairo_t* ctx;
    float scale;
    Painter(Overlay& o,int w,int h,float factor) : scale(factor) {
        o.width=int(std::ceil(w*factor));
        o.height=int(std::ceil(h*factor));
        o.pixels.assign(size_t(o.width)*o.height,0);
        ++o.revision;
        surface=cairo_image_surface_create_for_data(reinterpret_cast<unsigned char*>(o.pixels.data()),
                                                   CAIRO_FORMAT_ARGB32,o.width,o.height,o.width*4);
        ctx=cairo_create(surface);
        cairo_scale(ctx,factor,factor);
    }
    ~Painter(){
        cairo_surface_flush(surface);
        cairo_destroy(ctx);
        cairo_surface_destroy(surface);
    }
    void color(vec3 c,float alpha=1) { cairo_set_source_rgba(ctx,c.x,c.y,c.z,alpha); }
    void rect(float x,float y,float w,float h,vec3 c,float alpha=1) {
        color(c,alpha);
        cairo_rectangle(ctx,x,y,w,h);
        cairo_fill(ctx);
    }
    void text(std::string_view s,float x,float y,float size,vec3 c,
              float align=0,const char* font="sans-serif",bool bold=false,float maxWidth=0) {
        cairo_select_font_face(ctx,font,CAIRO_FONT_SLANT_NORMAL,bold ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
        cairo_set_font_size(ctx,size);
        std::string str(s);
        cairo_text_extents_t ext;
        cairo_text_extents(ctx,str.c_str(),&ext);
        if(maxWidth>0 && ext.x_advance>maxWidth) {
            cairo_set_font_size(ctx,size*maxWidth/ext.x_advance);
            cairo_text_extents(ctx,str.c_str(),&ext);
        }
        color(c);
        cairo_move_to(ctx,x-ext.x_advance*align,y);
        cairo_show_text(ctx,str.c_str());
    }
    void label(std::string_view s,float x,float y,vec3 c,float size=11.f) {
        for(char ch:s) {
            text(std::string_view(&ch,1),x,y,size,c,0.f,"monospace",true);
            x+=size*.79f;
        }
    }
};
float uiScale(const Display& d){
    return std::clamp(float(d.height)/1050.f,.85f,2.1f);
}
#endif
} // namespace

void Interface::notify(std::string what,double now) {
    notice=std::move(what);
    expires=now+1.75;
    dirty=true;
}
#ifndef __ANDROID__
Action Interface::at(int x,int y) const {
    for(const auto& hit:targets) {
        auto r=hit.rect;
        if(x>=r.x && y>=r.y && x<r.x+r.z && y<r.y+r.w) return hit.action;
    }
    return Action::None;
}
void Interface::move(int x,int y) {
    Action next=at(x,y);
    if(hover!=next){ hover=next; dirty=true; }
}

void Interface::guide(const World& world,const WorldSpec& spec,const Display& d){
    const auto& [ivory,muted,gold,ink]=palette(world.environment);
    constexpr int w=834,h=570;
    float scale=std::min({uiScale(d),float(d.width)*.96f/w,float(d.height)*.96f/h});
    Painter art(overlay,w,h,scale);
    overlay.x=(d.width-overlay.width)/2;
    overlay.y=(d.height-overlay.height)/2;
    overlay.opacity=1.f;
    overlay.dim=.44f;
    auto button=[&](Action action, float x,float y,float width,float height){
        targets.push_back({vec4(x*scale+overlay.x,y*scale+overlay.y,width*scale,height*scale),action});
        bool hot=hover==action;
        if(hot) art.rect(x,y,width,height,ivory,.082f);
        return hot ? gold : ivory;
    };
    art.rect(0,0,w,h,ink,.98f);
    art.rect(0,0,w,2,gold);
    auto worlds=catalog();
    size_t iWorld=size_t(&spec-worlds.data());
    art.label(std::format("WORLD  {:02}",iWorld+1),43,44,gold,12.f);
    art.text(spec.name,41,95,40,ivory,0.f,"serif",false,333);
    if(worlds.size()>1) {
        vec3 c=button(Action::NextWorld,398,27,287,78);
        art.label("NEXT WORLD",413,49,muted);
        art.text(worlds[(iWorld+1)%worlds.size()].name,412,85,21,c,0.f,"serif",false,209);
        art.text("Tab",668,84,14,gold,1,"monospace",true);
    }
    art.label("PAUSED",715,46,muted,12.f);
    for(int i=0;i<5;++i){
        float len=i==1 ? 44 : 22+6*(i%3);
        art.rect(750+8*i,96-len,4,len,i==1?gold:muted,.9f);
    }
    art.rect(43,123,w-86,1,muted,.26f);
    art.label("VANTAGE POINTS",43,161,muted);
    art.label("MOVEMENT",413,161,muted);
    for(size_t i=0;i<world.views.size();++i) {
        float y=179+float(i)*46.f;
        Action action=Action(int(Action::View1)+int(i));
        vec3 c=button(action,34,y,311,42);
        art.text(std::to_string(i+1),45,y+26,15,gold,0,"monospace");
        art.text(world.views[i].name,81,y+26,17,c);
        art.text(world.views[i].flying ? "AIR" : "LAND",330,y+25,11,muted,1,"monospace");
    }
    art.rect(370,151,1,313,muted,.18f);
    int line=0;
    auto binding=[&](const char* description,const char* key){
        float y=199+float(line++)*30;
        art.text(description,413,y,15,ivory);
        art.text(key,790,y,14,muted,1,"monospace");
    };
    binding("Move","W A S D");
    binding("Look / focus","Mouse / Hold RMB");
    binding("Walk / fly","F");
    if(world.lifts.empty()) binding("Jump / rise","Space");
    else binding("Jump / rise / use lift","Space  /  E");
    binding("Descend","Ctrl");
    binding("Fast / slow","Shift / Alt");
    binding("Flight speed","Scroll");
    binding("Scale / adaptive","-   +   /   F4");
    binding("Save photograph","F12");
    vec3 lens=button(Action::Lens,405,447,393,30);
    art.text(d.architectural ? "Lens    /    Architectural" : "Lens    /    First person",413,469,15,lens);
    art.text("L",790,469,14,muted,1,"monospace");
    art.rect(43,420,290,1,muted,.23f);
    vec3 a=button(Action::Sound,34,430,92,34);
    art.text(d.muted ? "M  Muted" : "M  Audio",43,452,13,a);
    a=button(Action::Motion,128,430,117,34);
    art.text(d.motion ? "B  Sway on" : "B  Sway off",138,452,13,a);
    a=button(Action::AA,247,430,97,34);
    art.text(d.temporal ? "T  AA on" : "T  AA off",257,452,13,a);
    art.rect(43,488,w-86,1,muted,.26f);
    art.rect(43,508,136,42,gold,hover==Action::Resume ? 1.f : .89f);
    button(Action::Resume,43,508,136,42);
    art.text("Resume",57,534,16,ink,0,"sans-serif",true);
    art.text("Esc",165,534,13,ink,1,"monospace");
    a=button(Action::Stats,201,508,106,42);
    art.text("F3   Stats",214,534,15,a);
    a=button(Action::Fullscreen,324,508,153,42);
    art.text("F11   Fullscreen",336,534,15,a);
    art.text(std::format("{}% scale",int(std::round(100*d.scale))),680,534,14,muted,1.f,"monospace");
    a=button(Action::Quit,713,508,87,42);
    art.text("Quit",789,534,16,a,1.f);
}
void Interface::notification(const Display& d,Environment environment) {
    const auto& [ivory,muted,gold,ink]=palette(environment);
    float scale=std::min(uiScale(d),float(d.width)*.92f/350.f);
    Painter art(overlay,350,48,scale);
    overlay.x=(d.width-overlay.width)/2;
    overlay.y=d.height-overlay.height-int(51*scale);
    overlay.dim=0;
    art.rect(0,0,350,48,ink,.88f);
    art.rect(0,0,3,48,gold);
    art.text(notice,175,30,16,ivory,.5f);
}
void Interface::profile(const Display& d,Environment environment) {
    const auto& [ivory,muted,gold,ink]=palette(environment);
    float scale=std::min(uiScale(d),float(d.width)*.92f/371.f);
    Painter art(overlay,371,100,scale);
    overlay.x=overlay.y=int(22*scale);
    overlay.dim=0;
    overlay.opacity=1.f;
    art.rect(0,0,371,100,ink,.9f);
    art.rect(0,0,2,100,gold);
    art.text(std::format("{:.0f} FPS",d.fps),16,26,16,gold,0,"monospace",true);
    art.text(std::format("{} x {}   {:.0f}%   {}",d.width,d.height,(d.actualScale>0?d.actualScale:d.scale)*100,
                         d.temporal ? "TAA" : "RAW"),353,26,14,ivory,1.f,"monospace");
    art.text(std::format("GPU  {:.2f} ms    {:.2f} + {:.2f} + {:.2f}",d.gpu.totalMs(),
                         d.gpu.sceneMs,d.gpu.airMs,d.gpu.finishMs),16,56,14,ivory,0,"monospace");
    art.text(std::format("{}   {:.1f} m/s",d.flying ? "FLIGHT" : "WALK",d.speed),16,83,14,muted,0,"monospace");
    art.text(d.targetHz>0 ? std::format("AUTO  {:.0f}",d.targetHz) : d.muted ? "MUTED" : "F1  Guide",
             353,83,14,muted,1,"monospace");
}
const Overlay* Interface::draw(const World& world,const WorldSpec& spec,const Display& d,double now){
    if(d.width<1||d.height<1) return nullptr;
    if(d.paused){
        if(dirty) {
            targets.clear();
            guide(world,spec,d);
        }
    } else if(d.stats) {
        if(dirty || now>=refreshAt) {
            profile(d,world.environment);
            refreshAt=now+.25;
        }
    } else if(now<expires) {
        if(dirty) notification(d,world.environment);
        overlay.opacity=saturate(float(expires-now)*3.f);
    } else return nullptr;
    dirty=false;
    return &overlay;
}
#endif
const Overlay* Interface::headset(const World& world,const WorldSpec& spec,const Display& d,
                                  double now,float quitProgress) {
    const auto& [ivory,muted,accent,ink]=palette(world.environment);
    // Virtual canvas shared by the two projections in finish.frag.
    constexpr int width=1440,height=1080;
    if(d.paused) {
        if(!dirty && (lastQuitProgress==quitProgress || (quitProgress>0 && now<refreshAt))) return &overlay;
        lastQuitProgress=quitProgress;
        constexpr int w=1180,h=840;
        Painter art(overlay,w,h,1);
        overlay.x=(width-w)/2;
        overlay.y=(height-h)/2;
        overlay.opacity=1;
        overlay.dim=.52f;
        art.rect(0,0,w,h,ink,.96f);
        art.rect(0,0,w,5,accent);
        art.label("ONEIRIC MERIDIAN   /   PAUSED",54,67,accent,24);
        art.text(spec.name,52,153,64,ivory,0,"serif",false,w-104);
        art.rect(54,200,w-108,2,muted,.38f);
        int extra=int(d.canSynthesize)+int(d.canFoveate)+int(d.halfRate);
        auto row=[&](int i,std::string_view key,std::string_view result){
            float y=extra ? 249+i*(400.f/(7+extra)) : 263+i*52;
            art.text(key,54,y,31,accent,0,"sans-serif",true);
            art.text(result,451,y,32,ivory,0,"sans-serif",false,w-505);
        };
        bool simple=d.layout==ControllerLayout::Simple;
        if(simple) {
            row(0,"Left select","Next viewpoint");
            row(1,"Right select","Next world");
            row(2,"Right menu",d.stats ? "Recenter  /  hide stats while paused" : "Recenter  /  show stats while paused");
            row(3,"Left menu","Resume");
        } else {
            bool motion=d.layout==ControllerLayout::Motion;
            row(0,"Left stick","Walk or fly where you look");
            row(1,"Right stick","Snap turn  /  rise or descend");
            row(2,motion ? "Right pad / menu" : "Right A / B","Jump or ride a lift  /  toggle flight");
            row(3,motion ? "Left pad / menu" : d.layout==ControllerLayout::Index ? "Left A / B" : "Left X / Y",
                "Next viewpoint  /  next world");
            row(4,"Triggers","Left to slow down  /  right to boost");
            row(5,"Grips","Lower or raise flight speed");
            row(6,"Click right stick",d.stats ? "Recenter  /  hide stats while paused" : "Recenter  /  show stats while paused");
            row(7,"Click left stick","Resume");
            if(d.canSynthesize)
                row(8,"A while paused",d.halfRate ? "Frame synthesis on  /  switch to full rate" :
                                                   "Full rate  /  try frame synthesis");
            if(d.canFoveate)
                row(d.canSynthesize ? 9 : 8,"B while paused",d.foveated ? "Foveation on  /  use uniform shading" :
                                                                        "Uniform shading  /  try foveation");
            if(d.halfRate)
                row(9+int(d.canFoveate),"X while paused",d.flipMotionY ? "Pitch correction on  /  turn off" :
                                                                        "Pitch correction off  /  turn on");
        }
        art.rect(54,680,w-108,2,muted,.38f);
        art.text(simple ? "Hold both select buttons here to quit" : "Hold both triggers here to quit",54,753,31,ivory);
        if(!simple) art.text(std::format("Flight   {:.1f} m/s",d.speed),w-54,753,29,muted,1);
        art.rect(54,782,w-108,5,muted,.2f);
        art.rect(54,782,(w-108)*quitProgress,5,accent);
        refreshAt=now+.06;
    } else if(now<expires || d.stats) {
        bool toast=now<expires;
        overlay.dim=0;
        overlay.opacity=toast ? saturate(float(expires-now)*3.f) : 1.f;
        if(dirty || now>=refreshAt) {
            std::string text=toast ? notice : std::format("{:.0f} fps     GPU {:.2f} ms     {:.0f}%     {:.1f} m/s",
                d.fps,d.gpu.totalMs(),d.actualScale*100,d.speed);
            bool modes=d.foveated || d.multiview || d.gsr || d.canSynthesize;
            int w=toast ? 848 : 952,h=toast ? 92 : modes ? 166 : 126;
            Painter art(overlay,w,h,1);
            overlay.x=(width-w)/2;
            overlay.y=height-h-32;
            art.rect(0,0,w,h,ink,.90f);
            art.rect(0,0,5,h,accent);
            if(toast) art.text(text,w*.5f,59,35,ivory,.5f,"sans-serif",false,w-70);
            else {
                auto pixels=std::format("Render {} × {}    /    Output {} × {}    per eye",
                    d.renderSize.x,d.renderSize.y,d.width,d.height);
                art.text(pixels,w*.5f,50,35,ivory,.5f,"sans-serif",true,w-60);
                art.text(text,w*.5f,98,33,accent,.5f,"sans-serif",false,w-60);
                if(modes) {
                    auto mode=std::format("{}    /    {}    /    {}",
                        d.foveated ? "Fixed foveation" : "Uniform",
                        d.multiview ? "Multiview" : "Separate eyes",
                        d.temporalUpscale ? "TAAU" : d.gsr && d.renderSize.x<d.width ? "GSR" :
                        d.renderSize.x==d.width ? "1:1" : "Scaled");
                    if(d.canSynthesize) mode+=std::format("    /    {} {} Hz",d.halfRate ? "AppSW" : "Native",d.displayHz);
                    art.text(mode,w*.5f,140,28,ivory,.5f,"sans-serif",false,w-60);
                }
            }
            refreshAt=toast ? expires : now+.33;
        }
    } else return nullptr;
    dirty=false;
    return &overlay;
}
} // namespace worlds
