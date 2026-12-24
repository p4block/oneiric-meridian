#include "audio.hpp"
#include "interface.hpp"
#include "openxr.hpp"
#include "options.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <future>
#include <iostream>
#include <thread>

namespace worlds {
namespace {
struct Bookmark {
    Pilot pilot;
    float time;
    size_t view;
};
} // namespace

void runVR(const Options& options,World& world,Pilot& pilot,OpenXR& headset,const std::function<AppState()>& poll) {
    Renderer renderer(nullptr,world,options.graphics,&headset);
    headset.motion.active=options.halfRate && headset.motion.available();
    Ambience audio;
    if(!options.mute) audio.start();

    using namespace std::chrono_literals;
    using Clock=std::chrono::steady_clock;
    const auto worlds=catalog();
    size_t current=size_t(options.world-worlds.data()),view=options.view;
    std::vector<std::optional<Bookmark>> bookmarks(worlds.size());
    std::future<World> loading;
    size_t destination=0;
    bool nextView=false;
    TrackingRig rig;
    VRControls controls;
    HeadsetRate rate;
    Interface ui;
    Display display{};
    display.width=int(headset.extent.width);
    display.height=int(headset.extent.height);
    display.stats=options.stats;
    display.paused=options.guide;
    auto settings=renderer.settings();
    display.canSynthesize=headset.motion.available();
    display.canFoveate=mobileGraphics && settings.foveated;
    display.flipMotionY=options.flipMotionY;
    std::array<bool,2> foveation{settings.foveated,settings.foveated && options.foveateHalfRate};
    display.multiview=settings.multiview;
    display.gsr=settings.gsr;
    std::vector<double> gpuSamples;
    if(options.frames) gpuSamples.reserve(std::min(options.frames,8192));
    int frames=0,station=0,counter=0;
    auto first=Clock::now(),sampleTime=first,lastFrame=first;
    XrTime lastPrediction=0;
    auto lastReport=first;
    float sceneTime=options.startTime,fade=0,quitProgress=0;
    double now=0;
    bool quit=false;
    auto invalidate=[&] {
        rig.reset();
        renderer.resetHistory();
        controls.sample({},false);
        lastPrediction=0;
        station=0;
        quitProgress=0;
    };
    auto notify=[&](std::string message) {
        std::cout<<"VR | "<<message<<'\n';
        ui.notify(std::move(message),now);
    };
    auto configure=[&] {
        display.halfRate=headset.motion.active;
        display.displayHz=rate.hz();
        display.foveated=foveation[display.halfRate];
        renderer.setFoveation(display.foveated);
        display.temporalUpscale=renderer.settings().temporalUpscale;
        // The runtime schedules its own generated frames. Reserve headroom
        // for compositing and leave xrWaitFrame in charge of all pacing.
        float target=rate.hz()*(display.halfRate ? .5f : 1.f);
        if(options.adaptiveVR && target>0) renderer.setTarget(target*1.17f);
        std::cout<<"VR | Display "<<rate.hz()<<" Hz | "<<(options.adaptiveVR ? "adaptive ceiling " : "fixed scale ")
                 <<settings.scale<<" | "<<(display.halfRate ? "frame synthesis requested" : "native cadence")
                 <<(display.halfRate ? (display.flipMotionY ? " (Y -1)" : " (Y +1)") : "")
                 <<" | "<<(display.foveated ? "foveated" : "uniform")
                 <<(display.temporalUpscale ? " | TAAU" : "")<<"\n"<<std::flush;
        ui.invalidate();
    };
    std::cout<<"VR | "<<worlds[current].name<<" | Click the left stick for controls.\n"<<std::flush;
    for(;;) {
        auto app=poll();
        if(app==AppState::Destroyed) break;
        quit|=app==AppState::Quit;
        auto status=headset.poll(quit);
        if(status==OpenXR::Status::Exit) break;
        if(status==OpenXR::Status::Idle) {
            audio.update(world,pilot,0);
            invalidate();
            std::this_thread::sleep_for(10ms);
            continue;
        }
        auto frame=headset.beginFrame();
        // Keep meeting the runtime's frame contract while Android is
        // paused. Discard elapsed time and require neutral controls on return.
        if(!frame.render || app==AppState::Paused) {
            headset.endFrame(false);
            audio.update(world,pilot,0);
            invalidate();
            continue;
        }
        if(frame.rebase) invalidate();
        if(display.layout!=frame.layout) {
            display.layout=frame.layout;
            controls.sample({},false);
            ui.invalidate();
        }
        bool rateChanged=rate.observe(frame.interval,frame.displayHz);
        if(rateChanged || !frames) configure();
        // Advance simulation once per predicted display interval. Never
        // simulate elapsed time spent in the system menu or loading a world.
        float dt=lastPrediction ? std::clamp(float(frame.predicted-lastPrediction)*1e-9f,0.f,.05f) : 0.f;
        lastPrediction=frame.predicted;
        now+=dt;
        bool changing=nextView || loading.valid();
        auto cmd=controls.sample(frame.controls,frame.focused && !changing);
        if(cmd.guide) {
            display.paused=!display.paused;
            quitProgress=0;
            ui.invalidate();
            pilot.velocity={};
            pilot.jumpQueue=0;
            controls.sample({},false);
        }
        if(!frame.focused) {
            pilot.velocity={};
            pilot.jumpQueue=0;
        }
        if(display.paused) {
            if(cmd.center) {
                display.stats=!display.stats;
                ui.invalidate();
            }
            if(cmd.use && display.canSynthesize) {
                headset.motion.active=!headset.motion.active;
                renderer.resetHistory();
                configure();
            }
            if(cmd.fly && display.canFoveate) {
                foveation[display.halfRate]=!display.foveated;
                configure();
            }
            if(cmd.view && display.halfRate) {
                display.flipMotionY=!display.flipMotionY;
                configure();
            }
            bool held=frame.layout==ControllerLayout::Simple ? frame.controls.view && frame.controls.world :
                                                              frame.controls.slow>.8f && frame.controls.boost>.8f;
            if(frame.focused && held)
                quitProgress=saturate(quitProgress+dt/1.2f);
            else quitProgress=0;
            quit|=quitProgress>=1;
        }
        bool playing=frame.focused && !display.paused && !changing;
        if(cmd.center && playing) {
            pilot.yaw=glm::radians(world.views[view].yaw);
            pilot.velocity={};
            rig.reset();
            renderer.resetHistory();
            notify("Recentered");
        }
        if(playing && cmd.snap) renderer.resetHistory();
        rig.track(pilot,frame.views,playing ? cmd.snap : 0.f);
        if(playing && (cmd.view || cmd.world)) {
            if(cmd.world) {
                destination=(current+1)%worlds.size();
                loading=std::async(std::launch::async,[spec=worlds[destination]]{return createWorld(spec);});
            } else nextView=true;
            playing=false;
            changing=true;
        }
        vec3 locomotion{};
        if(playing) {
            if(cmd.fly) {
                pilot.toggleFlight();
                notify(pilot.flying ? "Flight" : "Walking");
            }
            if(cmd.speedStep) {
                pilot.flightSpeed=std::clamp(pilot.flightSpeed*exp2f(cmd.speedStep*.5f),1.f,80.f);
                notify(std::format("Flight    /    {:.1f} m/s",pilot.flightSpeed));
            }
            cmd.motion.jump=cmd.use && !pilot.flying && !pilot.useLift(world);
            if(pilot.flying) cmd.motion=rig.flightInput(cmd.motion);
            bool grounded=pilot.grounded;
            int before=pilot.footsteps;
            vec3 previousEye=pilot.eye+vec3(0,pilot.eyeOffset,0);
            pilot.advance(world,cmd.motion,dt);
            if(headset.motion.active) locomotion=rig.locomotion(previousEye,pilot,world.cylinderRadius);
            int lift=pilot.liftHere(world);
            if(lift && lift!=station) notify(lift>0 ? "A    /    Ride up" : "A    /    Ride down");
            station=lift;
            sceneTime+=dt;
            if((pilot.footsteps!=before || (!grounded && pilot.grounded)) && world.inWater(pilot.eye)) {
                vec3 foot=pilot.eye+pilot.camera().right*(pilot.footsteps%2?.13f:-.13f);
                renderer.ripple(xz(foot),sceneTime);
            }
        }

        fade=saturate(fade+(changing ? 7.f : -4.5f)*dt);
        audio.update(world,pilot,frame.focused ? options.volume*(1.f-fade)*(display.paused?.16f:1.f) : 0.f);
        display.speed=display.paused ? pilot.flightSpeed : glm::length(pilot.velocity);
        display.actualScale=renderer.activeScale();
        display.renderSize=renderer.renderSize();
        display.gpu=renderer.timings();
        auto overlay=ui.headset(world,worlds[current],display,now,quitProgress);
        auto cameras=rig.cameras(pilot,frame.views);
        auto images=headset.acquire(locomotion,display.flipMotionY);
        renderer.drawStereo(cameras,images,sceneTime,overlay,fade);
        headset.endFrame(true);

        lastFrame=Clock::now();
        if(++frames==1) {
            first=sampleTime=lastFrame;
            std::cout<<std::format("VR | Eye separation {:.1f} mm\n",
                    1000*glm::length(frame.views[1].position-frame.views[0].position))<<std::flush;
            if(options.frames) for(size_t e=0;e<2;++e) {
                vec4 a=glm::degrees(frame.views[e].angles);
                vec3 axis=glm::normalize(cameras[0].forward+cameras[1].forward);
                float cant=glm::degrees(atan2f(dot(cameras[e].right,axis),dot(cameras[e].forward,axis)));
                std::cout<<std::format("VR | Eye {} FOV (left right down up) {:.2f} {:.2f} {:.2f} {:.2f} degrees | cant {:.2f}\n",
                                      e,a.x,a.y,a.z,a.w,cant)<<std::flush;
            }
        } else ++counter;
        double span=std::chrono::duration<double>(lastFrame-sampleTime).count();
        if(span>=.5) {
            display.fps=float(counter/span);
            if(mobileGraphics && lastFrame-lastReport>=2s) {
                auto gpu=renderer.timings();
                std::cout<<std::format("VR | {} | {:.1f} fps at {}x{} per eye | GPU pair {:.2f} + {:.2f} + {:.2f} ms | {} draws, record {:.3f} ms\n",
                    worlds[current].id,display.fps,display.renderSize.x,display.renderSize.y,
                    gpu.sceneMs,gpu.airMs,gpu.finishMs,gpu.sceneDraws,gpu.recordMs);
                lastReport=lastFrame;
            }
            sampleTime=lastFrame;
            counter=0;
        }
        if(options.frames) {
            // Like the PC stereo benchmark, omit startup and shader warmup.
            double ms=renderer.timings().totalMs();
            if(frames>32 && frames<=options.frames && ms>0 && gpuSamples.size()<8192) gpuSamples.push_back(ms);
            if(frames>=options.frames) quit=true;
        }

        // Only replace GPU resources after submitting a fully faded frame.
        if(fade>=1 && (nextView || (loading.valid() && loading.wait_for(0s)==std::future_status::ready))) {
            if(nextView) {
                nextView=false;
                view=(view+1)%world.views.size();
                pilot.reset(world,view);
                notify(std::string(world.views[view].name));
            } else {
                bookmarks[current]=Bookmark{pilot,sceneTime,view};
                current=destination;
                world=loading.get();
                renderer.setWorld(world);
                if(auto& mark=bookmarks[current]) {
                    pilot=mark->pilot;
                    pilot.velocity={};
                    pilot.jumpQueue=0;
                    sceneTime=mark->time;
                    view=mark->view;
                } else {
                    view=0;
                    pilot.reset(world,view);
                    sceneTime=options.startTime;
                }
                notify(std::string(worlds[current].name));
            }
            invalidate();
        }
    }
    renderer.finish();
    if(!gpuSamples.empty()) {
        std::sort(gpuSamples.begin(),gpuSamples.end());
        auto percentile=[&](double q) {
            double i=(gpuSamples.size()-1)*q;
            return std::lerp(gpuSamples[size_t(i)],gpuSamples[size_t(std::ceil(i))],i-std::floor(i));
        };
        std::cout<<std::format("VR | {} GPU pairs | median {:.3f} ms | p95 {:.3f} ms\n",
                               gpuSamples.size(),percentile(.5),percentile(.95));
    }
    if(frames>2) {
        double seconds=std::chrono::duration<double>(lastFrame-first).count();
        std::cout<<std::format("VR | {} stereo frames | {:.1f} fps | last GPU pair {:.2f} ms at {:.0f}%\n",
                               frames,(frames-1)/seconds,renderer.timings().totalMs(),renderer.activeScale()*100);
    }
}
} // namespace worlds
