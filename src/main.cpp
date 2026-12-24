#include "application.hpp"
#include "audio.hpp"
#include "frame_pacer.hpp"
#include "interface.hpp"
#include "options.hpp"
#ifdef WORLDS_OPENXR
#include "openxr.hpp"
#endif
#include "renderer.hpp"

#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <format>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace worlds {
namespace {
constexpr std::string_view help=R"(  /  Native procedural landscapes

  worlds [options]

  --world ID          Select a world (see --list-worlds, Tab to switch)
  --view N            Initial vantage point, numbered from 1
  --vr                Play on the active OpenXR headset (WiVRn or SteamVR)
  --foveated          Reduce peripheral shading in VR where supported
  --multiview         Submit stereo geometry together when Vulkan supports it
  --windowed          Start in a resizable window instead of fullscreen
  --size WxH          Window or offscreen resolution, e.g. 5120x1440
  --scale N           Internal resolution multiplier, 0.50 to 1.50
  --target-fps N      Cap gameplay FPS and adapt scene scale (F4 toggles scaling)
  --fov N             Vertical field of view, 40 to 95 degrees (65)
  --architectural     Start with vertical lens shift (L toggles)
  --sensitivity N     Mouse degrees per count, 0.01 to 1 (0.084)
  --volume N          Audio gain, 0 to 1 (0.67)
  --mute              Skip audio initialisation
  --no-aa             Disable temporal antialiasing
  --no-motion         Disable head bob, lean and sprint FOV changes
  --no-grain          Disable film grain
  --uncapped          Disable the FPS cap and opt out of VSync where supported
  --stats             Display frame rate and GPU timings
  --guide             Start with the controls visible
  --validate          Enable the Khronos Vulkan validation layer
  --frames N          Stop after N frames, also sets capture sample count
  --capture FILE.png  Render a still offscreen without a display or audio
  --camera X,Y,Z,A,P  Absolute eye position, yaw and pitch in degrees
  --time N            Initial scene time in seconds
  --benchmark N       Measure N frames over a fixed offscreen flight
  --list-worlds       Show available worlds

  Move with WASD, look with the mouse, use Shift to go faster.
  F switches between walking and flight. Space jumps or rises.
  Ctrl descends. Scroll adjusts flight speed. Hold RMB to focus.
  E operates lifts in The White Meridian when standing on a car.
  Esc / F1 opens the guide. F11 toggles fullscreen. Ctrl+Q quits.

  VR uses headset optics and refresh. Push the left stick forward
  to walk on the ground or fly where you look. The right stick
  turns or adjusts altitude. A jumps or uses a lift.
  B toggles flight. X changes viewpoint. Y changes world.
  Click the left stick for controls and quit, the right to recenter.
)";

template<typename T> T number(std::string_view arg,T lo,T hi) {
    T value{};
    auto [end,error]=std::from_chars(arg.data(),arg.data()+arg.size(),value);
    if(error!=std::errc{} || end!=arg.data()+arg.size() || !std::isfinite(value) || value<lo || value>hi)
        throw std::invalid_argument(std::format("Expected a value between {} and {}, got '{}'.",lo,hi,arg));
    return value;
}
std::optional<Options> parse(int argc,char** argv){
    Options o;
    bool desktopDisplay=false;
    auto& g=o.graphics;
    for(int i=1;i<argc;++i) {
        const std::string_view a=argv[i];
        auto next=[&]()->std::string_view {
            if(i+1>=argc) throw std::invalid_argument("Missing value for "+std::string(a));
            return argv[++i];
        };
        if(a=="--help" || a=="-h") { std::cout<<appName<<help; return {}; }
        else if(a=="--list-worlds") {
            for(const auto& item:catalog()) std::cout<<item.id<<"    "<<item.name<<"\n";
            return {};
        } else if(a=="--world") {
            auto id=next();
            auto list=catalog();
            auto which=std::find_if(list.begin(),list.end(),[&](const auto& w){return id==w.id;});
            if(which==list.end()) throw std::invalid_argument("Unknown world '"+std::string(id)+"'. See --list-worlds.");
            o.world=&*which;
        } else if(a=="--size") {
            desktopDisplay=true;
            auto size=next();
            auto x=size.find_first_of("xX");
            if(x==size.npos) throw std::invalid_argument("Use --size WIDTHxHEIGHT.");
            g.width=number(size.substr(0,x),64,16384);
            g.height=number(size.substr(x+1),64,16384);
            o.fullscreen=false;
        } else if(a=="--camera"){
            auto s=next();
            std::array<float,5> coords;
            for(size_t j=0;j<coords.size();++j) {
                auto split=s.find(',');
                if((j+1==coords.size())!=(split==s.npos))
                    throw std::invalid_argument("Use --camera X,Y,Z,YAW,PITCH.");
                coords[j]=number(s.substr(0,split),-50000.f,50000.f);
                if(split!=s.npos) s.remove_prefix(split+1);
            }
            o.camera=coords;
        } else if(a=="--view") o.view=size_t(number(next(),1,99)-1);
        else if(a=="--vr") o.vr=true;
        else if(a=="--multiview") g.multiview=true;
        else if(a=="--foveated") g.foveated=true;
        else if(a=="--windowed") o.fullscreen=false;
        else if(a=="--fullscreen") o.fullscreen=true;
        else if(a=="--architectural") o.architectural=true;
        else if(a=="--stats") o.stats=true;
        else if(a=="--guide") o.guide=true;
        else if(a=="--mute") o.mute=true;
        else if(a=="--no-motion") o.motion=false;
        else if(a=="--no-grain") g.grain=0.f;
        else if(a=="--no-aa") g.temporal=false;
        else if(a=="--uncapped") g.uncapped=true;
        else if(a=="--validate") g.validation=true;
        else if(a=="--frames") o.frames=number(next(),1,10000000);
        else if(a=="--benchmark") o.benchmark=number(next(),10,1000000);
        else if(a=="--fov") { o.fov=number(next(),40.f,95.f); desktopDisplay=true; }
        else if(a=="--time") o.startTime=number(next(),0.f,86400.f);
        else if(a=="--volume") o.volume=number(next(),0.f,1.f);
        else if(a=="--target-fps") g.targetHz=number(next(),20.f,1000.f);
        else if(a=="--scale") g.scale=number(next(),.5f,1.5f);
        else if(a=="--sensitivity") o.sensitivity=number(next(),.01f,1.f);
        else if(a=="--capture") {
            o.capture=next();
            if(o.capture.empty()) throw std::invalid_argument("A filename is required for --capture.");
        } else throw std::invalid_argument("Unknown option '"+std::string(a)+"'. Try --help.");
    }
    if(!o.capture.empty() && o.benchmark)
        throw std::invalid_argument("Choose --capture or --benchmark for a single run.");
    if(!o.vr && (g.foveated || g.multiview))
        throw std::invalid_argument("--foveated and --multiview require --vr.");
    if(o.vr) {
#ifndef WORLDS_OPENXR
        throw std::invalid_argument("VR is unavailable in this build. Install the OpenXR SDK and rebuild with -DWORLDS_OPENXR=ON.");
#endif
        if(o.benchmark || !o.capture.empty())
            throw std::invalid_argument("--vr cannot be combined with --benchmark or --capture.");
        if(desktopDisplay || o.architectural || g.uncapped || g.targetHz)
            throw std::invalid_argument("OpenXR sets the refresh, size and field of view. Use --scale to adjust VR resolution.");
        o.motion=false;
    }
    return o;
}

void setView(const World& world,const Options& options,Pilot& pilot){
    if(options.view>=world.views.size())
        throw std::invalid_argument(std::format("This world has {} viewpoints.",world.views.size()));
    pilot.bobEnabled=options.motion;
    pilot.architectural=options.architectural;
    pilot.reset(world,options.view);
    if(options.camera){
        auto v=*options.camera;
        pilot.eye={v[0],v[1],v[2]};
        pilot.yaw=glm::radians(v[3]);
        pilot.pitch=glm::radians(std::clamp(v[4],-89.f,89.f));
        pilot.flying=true;
        pilot.grounded=false;
    }
}

using Clock=std::chrono::steady_clock;
double elapsed(Clock::time_point start){
    return std::chrono::duration<double>(Clock::now()-start).count();
}

void benchmark(const Options& o,const World& world,Renderer& renderer,Pilot pilot){
    for(int i=0;i<8;++i) renderer.draw(pilot.camera(o.fov),o.startTime);
    renderer.finish();
    std::vector<double> samples;
    samples.reserve(o.benchmark);
    Timings sum;
    auto start=Clock::now();
    for(int frame=0;frame<o.benchmark;++frame){
        float t=float(frame)/float(o.benchmark-1);
        // Follow a repeatable, continuous path independently of render rate.
        if(world.environment==Environment::Vespers) {
            // Skim the ridge, climb through the gap between the first two
            // stones, and wheel back into the raking light.
            float climb=glm::smoothstep(.24f,.81f,t);
            float turn=glm::smoothstep(.47f,1.f,t);
            vec2 p(-6.2f*sinf(4.3f*t)-39.f*turn,158.f*t+33.f*climb);
            pilot.eye=world.ground.surface(p)+vec3(0,eyeHeight+71.f*climb,0);
            pilot.yaw=glm::radians(-18.f*sinf(6.11f*t)+157.f*turn);
            pilot.pitch=glm::radians(12.65f+21.f*sinf(5.84f*t)-37.f*climb);
        } else if(world.environment==Environment::Meridian) {
            // Come over the headland, pass the rim, climb past the
            // gatehouse and look down the length of the white blades.
            float cross=glm::smoothstep(0.f,.67f,t);
            float climb=glm::smoothstep(.34f,1.f,t);
            pilot.eye={158.f*sinf(t*6.28f)*climb+74.f*climb,
                       world.ground.height({0,-1540})+eyeHeight+82.f*cross+1370.f*climb,
                       -1540.f+1226.f*cross+174.f*climb};
            pilot.yaw=glm::radians(-11.f*sinf(9.f*t)+38.f*glm::smoothstep(.73f,1.f,t));
            pilot.pitch=glm::radians(17.47f-9.f*cross-61.f*climb+22.f*sinf(t*9.3f));
        } else if(world.environment==Environment::Festival) {
            // Cross the lower plumes, rise over the covered way and turn
            // to look back through the bell towers at the square.
            float climb=glm::smoothstep(.22f,.65f,t);
            float turn=glm::smoothstep(.55f,1.f,t);
            pilot.eye={-4.f*climb-11.f*turn,eyeHeight+37.f*climb+17.f*turn,76.f*t};
            pilot.yaw=glm::radians(6.f*sinf(t*9.f)+154.f*turn);
            pilot.pitch=glm::radians(27.5f-22.f*climb-34.f*turn-17.f*sinf(t*12.f));
        } else {
            pilot.eye=world.ground.surface({0,0})+vec3(-92*glm::smoothstep(.0f,.7f,t),
                           eyeHeight+146*glm::smoothstep(.1f,1.f,t),356*t);
            pilot.yaw=glm::radians(7.f*sinf(9.f*t)+132.f*glm::smoothstep(.28f,1.f,t));
            pilot.pitch=glm::radians(18.1f-31.f*t+13.f*sinf(t*8.f));
        }
        renderer.draw(pilot.camera(o.fov),o.startTime+t*18.f);
        auto timings=renderer.timings();
        if(timings.totalMs()>0){
            samples.push_back(timings.totalMs());
            sum.sceneMs+=timings.sceneMs;
            sum.airMs+=timings.airMs;
            sum.finishMs+=timings.finishMs;
        }
    }
    renderer.finish();
    double duration=elapsed(start);
    auto g=renderer.settings();
    std::cout<<std::format("Offscreen | {}x{} at {:.0f}% | {} frames in {:.3f} s | {:.1f} fps\n",
                             g.width,g.height,g.scale*100,o.benchmark,duration,o.benchmark/duration);
    if(g.targetHz>0)
        std::cout<<std::format("Adaptive target {:.0f} fps | final scale {:.1f}%\n",g.targetHz,100*renderer.activeScale());
    if(samples.empty()) return;
    std::sort(samples.begin(),samples.end());
    double n=double(samples.size());
    std::cout<<std::format("GPU median {:.3f} ms | p95 {:.3f} ms | p99 {:.3f} ms\n",
                            samples[samples.size()/2], samples[size_t(n*.95)],samples[size_t(n*.99)])
             <<std::format("Mean scene {:.3f} ms | atmosphere {:.3f} ms | finish {:.3f} ms\n",
                           sum.sceneMs/n,sum.airMs/n,sum.finishMs/n);
}
void offscreen(const Options& o,const World& world,Pilot pilot) {
    Renderer renderer(nullptr,world,o.graphics);
    if(o.benchmark) {
        benchmark(o,world,renderer,pilot);
        return;
    }
    Interface ui;
    Display d{o.graphics.width,o.graphics.height,o.guide,o.stats,pilot.flying,o.mute,o.motion,
              o.graphics.temporal,o.graphics.scale};
    d.architectural=pilot.architectural;
    int frames=o.frames ? o.frames : (o.graphics.temporal ? 8 : 1);
    for(int i=0;i<frames;++i) {
        d.gpu=renderer.timings();
        renderer.draw(pilot.camera(o.fov),o.startTime,i+1==frames ? o.capture : "",
                      ui.draw(world,*o.world,d,i*.3));
    }
}

std::string filename() {
    auto now=std::chrono::system_clock::now().time_since_epoch();
    auto millis=std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
    return std::format("captures/worlds-{}.png",millis);
}

struct SDLSession {
    explicit SDLSession(bool video=true) {
        SDL_SetAppMetadata(appName,"0.1.0",appId);
        if(SDL_getenv("WAYLAND_DISPLAY"))
            SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER,"wayland,x11",SDL_HINT_DEFAULT);
        SDL_SetHintWithPriority(SDL_HINT_AUDIO_DRIVER,"pipewire,pulseaudio,alsa",SDL_HINT_DEFAULT);
        if(!SDL_Init(video ? SDL_INIT_VIDEO : SDL_INIT_EVENTS)) throw std::runtime_error(SDL_GetError());
        if(video) std::cout<<"Video | "<<SDL_GetCurrentVideoDriver()<<"\n";
    }
    ~SDLSession(){ SDL_Quit(); }
};

void interactive(Options o,World& world,Pilot pilot) {
    SDLSession session;
    SDL_WindowFlags flags=SDL_WINDOW_VULKAN|SDL_WINDOW_RESIZABLE|SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if(o.fullscreen) flags|=SDL_WINDOW_FULLSCREEN;
    auto windowTitle=[&](){ return std::format("{}  /  {}",appName,o.world->name); };
    std::unique_ptr<SDL_Window,decltype(&SDL_DestroyWindow)> owner(
        SDL_CreateWindow(windowTitle().c_str(),o.graphics.width,o.graphics.height,flags),SDL_DestroyWindow);
    SDL_Window* window=owner.get();
    if(!window) throw std::runtime_error(SDL_GetError());
    SDL_SetWindowMinimumSize(window,640,420);
    auto g=o.graphics;
    SDL_GetWindowSizeInPixels(window,&g.width,&g.height);
    Renderer renderer(window,world,g);
    Ambience audio;
    bool muted=o.mute || !audio.start();
    Interface ui;
    Display d{g.width,g.height,o.guide,o.stats,pilot.flying,muted,o.motion,g.temporal,g.scale};
    d.architectural=pilot.architectural;
    bool running=true, jump=false;
    int station=0;
    auto start=Clock::now();
    double now=0,previous=0,fpsTime=0,firstFrame=0;
    int frames=0,fpsCounter=0;
    float sceneTime=o.startTime;
    struct Bookmark { Pilot pose; float time; };
    auto worlds=catalog();
    size_t current=size_t(o.world-worlds.data());
    std::vector<std::optional<Bookmark>> bookmarks(worlds.size());
    int changeWorld=0;
    std::string capture;
    auto pause=[&](bool enabled){
        d.paused=enabled;
        ui.invalidate();
        jump=false;
        if(!SDL_SetWindowRelativeMouseMode(window,!enabled) && !enabled)
            std::cerr<<"Mouse capture | "<<SDL_GetError()<<"\n";
    };
    pause(o.guide);
    auto perform=[&](Action action){
        switch(action) {
        case Action::None: return;
        case Action::Resume: pause(false); break;
        case Action::NextWorld: changeWorld=1; break;
        case Action::Quit: running=false; break;
        case Action::Stats: d.stats=!d.stats; break;
        case Action::Fullscreen:
            SDL_SetWindowFullscreen(window,!(SDL_GetWindowFlags(window)&SDL_WINDOW_FULLSCREEN));
            break;
        case Action::Sound:
            if(!audio.active() && !audio.start()) {
                ui.notify("Audio device unavailable",now);
                break;
            }
            d.muted=!d.muted;
            ui.notify(d.muted ? "Sound off" : "Sound on",now);
            break;
        case Action::Motion:
            d.motion=pilot.bobEnabled=!pilot.bobEnabled;
            ui.notify(d.motion ? "Camera sway on" : "Camera sway off",now);
            break;
        case Action::Lens:
            d.architectural=pilot.architectural=!pilot.architectural;
            renderer.resetHistory();
            ui.notify(d.architectural ? "Architectural lens" : "First-person lens",now);
            break;
        case Action::AA:
            d.temporal=!d.temporal;
            renderer.setTemporal(d.temporal);
            ui.notify(d.temporal ? "Temporal AA on" : "Temporal AA off",now);
            break;
        default:{
            auto index=size_t(int(action)-int(Action::View1));
            if(index<world.views.size()){
                pilot.reset(world,index);
                renderer.resetHistory();
                ui.notify(std::string(world.views[index].name),now);
                pause(false);
            }
            break;
        }
        }
        ui.invalidate();
    };
    auto scale=[&](float increment){
        d.scale=std::clamp(std::round((d.scale+increment)*20.f)*.05f,.5f,1.5f);
        renderer.resize(d.width,d.height,d.scale);
        ui.notify(std::format("Render scale   {:.0f}%",d.scale*100.f),now);
    };
    auto flight=[&](){
        pilot.toggleFlight();
        ui.notify(pilot.flying ? std::format("Flight    /    {:.1f} m/s",pilot.flightSpeed) : "Walk",now);
    };
    auto refreshRate=[&](){
        auto* mode=SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
        return mode && mode->refresh_rate>10 ? mode->refresh_rate : 0.f;
    };
    auto key=[&](const SDL_KeyboardEvent& e) {
        if(e.repeat) return;
        if(e.scancode>=SDL_SCANCODE_1 && e.scancode<=SDL_SCANCODE_5){
            perform(Action(int(Action::View1)+(e.scancode-SDL_SCANCODE_1)));
            return;
        }
        switch(e.scancode){
        case SDL_SCANCODE_TAB: changeWorld=(e.mod&SDL_KMOD_SHIFT)?-1:1; break;
        case SDL_SCANCODE_ESCAPE:
        case SDL_SCANCODE_F1: pause(!d.paused); break;
        case SDL_SCANCODE_F3: perform(Action::Stats); break;
        case SDL_SCANCODE_F4: {
            bool enable=renderer.settings().targetHz==0;
            float hz=o.graphics.targetHz>0 ? o.graphics.targetHz : refreshRate();
            if(hz==0) hz=240.f;
            renderer.setTarget(enable ? hz : 0.f);
            ui.notify(enable ? std::format("Adaptive    /    {:.0f} fps",hz) : "Fixed render scale",now);
            break;
        }
        case SDL_SCANCODE_F11: perform(Action::Fullscreen); break;
        case SDL_SCANCODE_F12: capture=filename(); break;
        case SDL_SCANCODE_F: if(!d.paused) flight(); break;
        case SDL_SCANCODE_E:
            if(!d.paused && pilot.useLift(world))
                ui.notify(station>0?"Ascending":"Descending",now);
            break;
        case SDL_SCANCODE_SPACE: if(!d.paused) jump=true; break;
        case SDL_SCANCODE_HOME:
        case SDL_SCANCODE_R: perform(Action::View1); break;
        case SDL_SCANCODE_M: perform(Action::Sound); break;
        case SDL_SCANCODE_B: perform(Action::Motion); break;
        case SDL_SCANCODE_L: perform(Action::Lens); break;
        case SDL_SCANCODE_T: perform(Action::AA); break;
        case SDL_SCANCODE_Q: if(e.mod&SDL_KMOD_CTRL) perform(Action::Quit); break;
        case SDL_SCANCODE_MINUS:
        case SDL_SCANCODE_KP_MINUS: scale(-.05f); break;
        case SDL_SCANCODE_EQUALS:
        case SDL_SCANCODE_KP_PLUS: scale(.05f); break;
        default: break;
        }
    };
    float cap=0;
    FramePacer pacer(0);
    auto updateCap=[&](){
        float hz=frameLimit(g.targetHz,refreshRate(),g.uncapped);
        if(hz==cap) return;
        cap=hz;
        pacer=FramePacer(cap);
        if(cap>0) std::cout<<std::format("Frame limit | {} fps\n",cap);
    };
    updateCap();
    std::cout<<"F1 controls | Tab worlds | F flight | Esc pause | Ctrl+Q quit\n";
    while(running && (!o.frames || frames<o.frames)){
        if(auto wait=pacer.delayNs(SDL_GetTicksNS())) SDL_DelayPrecise(wait);
        now=elapsed(start);
        float dt=std::min(.075f,float(now-previous));
        previous=now;
        SDL_Event event;
        while(SDL_PollEvent(&event)){
            switch(event.type){
            case SDL_EVENT_QUIT:
            case SDL_EVENT_WINDOW_CLOSE_REQUESTED: running=false; break;
            case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
            case SDL_EVENT_DISPLAY_CURRENT_MODE_CHANGED: updateCap(); break;
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                d.width=event.window.data1;
                d.height=event.window.data2;
                renderer.resize(d.width,d.height,d.scale);
                ui.invalidate();
                break;
            case SDL_EVENT_WINDOW_FOCUS_LOST: pause(true); break;
            case SDL_EVENT_KEY_DOWN: key(event.key); break;
            case SDL_EVENT_MOUSE_MOTION:
                if(d.paused){
                    float density=SDL_GetWindowPixelDensity(window);
                    ui.move(int(event.motion.x*density),int(event.motion.y*density));
                }else if(SDL_GetWindowRelativeMouseMode(window))
                    pilot.look(vec2(event.motion.xrel,event.motion.yrel)*glm::radians(o.sensitivity));
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN:
                if(event.button.button==SDL_BUTTON_LEFT){
                    if(d.paused){
                        float density=SDL_GetWindowPixelDensity(window);
                        perform(ui.at(int(event.button.x*density),int(event.button.y*density)));
                    } else if(!SDL_GetWindowRelativeMouseMode(window)) pause(false);
                }
                break;
            case SDL_EVENT_MOUSE_WHEEL:
                if(!d.paused && pilot.flying){
                    float amount=event.wheel.y*(event.wheel.direction==SDL_MOUSEWHEEL_FLIPPED ? -1.f : 1.f);
                    pilot.flightSpeed=std::clamp(pilot.flightSpeed*exp2f(amount*.25f),1.f,80.f);
                    ui.notify(std::format("Flight    /    {:.1f} m/s",pilot.flightSpeed),now);
                }
                break;
            default: break;
            }
        }
        if(!running) break;
        if(changeWorld && worlds.size()>1) {
            audio.update(world,pilot,0);
            bookmarks[current]=Bookmark{pilot,sceneTime};
            current=(current+(changeWorld>0 ? 1 : worlds.size()-1))%worlds.size();
            changeWorld=0;
            o.world=&worlds[current];
            world=createWorld(*o.world);
            renderer.setWorld(world);
            if(auto& mark=bookmarks[current]) {
                pilot=mark->pose;
                pilot.velocity={};
                pilot.jumpQueue=pilot.bank=pilot.zoom=pilot.boost=0.f;
                sceneTime=mark->time;
            } else {
                pilot.reset(world,0);
                sceneTime=o.startTime;
            }
            pilot.bobEnabled=d.motion;
            pilot.architectural=d.architectural;
            SDL_SetWindowTitle(window,windowTitle().c_str());
            pause(false);
            SDL_FlushEvent(SDL_EVENT_MOUSE_MOTION);
            dt=0.f;
            previous=now=fpsTime=elapsed(start);
            fpsCounter=0;
            ui.notify(std::string(o.world->name),now);
        }
        if(SDL_GetWindowFlags(window)&SDL_WINDOW_MINIMIZED) {
            audio.update(world,pilot,0.f);
            SDL_Delay(80);
            continue;
        }
        if(!d.paused) {
            const bool* held=SDL_GetKeyboardState(nullptr);
            Input input{};
            input.move={held[SDL_SCANCODE_D]-held[SDL_SCANCODE_A],held[SDL_SCANCODE_W]-held[SDL_SCANCODE_S]};
            input.lift=float(held[SDL_SCANCODE_SPACE])-float(held[SDL_SCANCODE_LCTRL] || held[SDL_SCANCODE_RCTRL]);
            input.boost=held[SDL_SCANCODE_LSHIFT] || held[SDL_SCANCODE_RSHIFT];
            input.slow=held[SDL_SCANCODE_LALT] || held[SDL_SCANCODE_RALT];
            input.zoom=SDL_GetMouseState(nullptr,nullptr)&SDL_BUTTON_RMASK;
            input.jump=std::exchange(jump,false);
            int before=pilot.footsteps;
            bool grounded=pilot.grounded;
            pilot.advance(world,input,dt);
            int lift=pilot.liftHere(world);
            if(lift && lift!=station)
                ui.notify(lift>0?"E    /    Ride up":"E    /    Ride down",now);
            station=lift;
            sceneTime+=dt;
            if((pilot.footsteps!=before || (!grounded && pilot.grounded)) && world.inWater(pilot.eye)) {
                vec3 foot=pilot.eye+pilot.camera().right*(pilot.footsteps%2?.13f:-.13f);
                renderer.ripple(xz(foot),sceneTime);
            }
        }
        d.flying=pilot.flying;
        d.speed=glm::length(pilot.velocity);
        d.gpu=renderer.timings();
        d.actualScale=renderer.activeScale();
        d.targetHz=renderer.settings().targetHz;
        audio.update(world,pilot,d.muted ? 0.f : o.volume*(d.paused ? .16f : 1.f));
        const Overlay* layer=capture.empty() ? ui.draw(world,*o.world,d,now) : nullptr;
        if(!renderer.draw(pilot.camera(o.fov),sceneTime,capture,layer)) {
            SDL_Delay(8);
            continue;
        }
        if(!capture.empty()){
            ui.notify("Photograph saved",now);
            capture.clear();
        }
        ++frames;
        if(frames==1) firstFrame=fpsTime=now;
        else ++fpsCounter;
        if(now-fpsTime>.4) {
            d.fps=float(fpsCounter/(now-fpsTime));
            fpsCounter=0;
            fpsTime=now;
        }
        if(d.paused) SDL_Delay(24);
    }
    renderer.finish();
    if(o.frames && frames>1 && now>firstFrame)
        std::cout<<std::format("Interactive | {}x{} | {} frames | {:.1f} fps\n",
                               d.width,d.height,frames,(frames-1)/(now-firstFrame));
}
} // namespace
} // namespace worlds

int main(int argc,char** argv) {
    try {
        using namespace worlds;
        auto options=parse(argc,argv);
        if(!options) return 0;
        auto world=createWorld(*options->world);
        Pilot pilot;
        setView(world,*options,pilot);
#ifdef WORLDS_OPENXR
        if(options->vr) {
            SDLSession events(false);
            OpenXR headset;
            headset.initialize();
            runVR(*options,world,pilot,headset,[]{
                SDL_Event event;
                while(SDL_PollEvent(&event)) if(event.type==SDL_EVENT_QUIT) return AppState::Quit;
                return AppState::Running;
            });
            return 0;
        }
#endif
        if(!options->capture.empty() || options->benchmark) offscreen(*options,world,pilot);
        else interactive(*options,world,pilot);
        return 0;
    } catch(const std::exception& e) {
        std::cerr<<worlds::appName<<" | "<<e.what()<<"\n";
        return 1;
    }
}
