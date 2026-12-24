#include "jvm.hpp"
#include "openxr.hpp"
#include "options.hpp"

#include <android/log.h>
#include <android_native_app_glue.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <iostream>
#include <streambuf>
#include <thread>

namespace {
using namespace worlds;
using namespace worlds::android;
constexpr auto tag="OneiricMeridian";

// Preserve the renderer and OpenXR diagnostics in adb logcat.
class Log : public std::streambuf {
    std::ostream& output;
    std::streambuf* previous;
    std::string line;
    int priority;
    int_type overflow(int_type ch) override {
        if(ch=='\n' || ch==traits_type::eof()) flushLine();
        else line.push_back(char(ch));
        return traits_type::not_eof(ch);
    }
    void flushLine() {
        if(!line.empty()) __android_log_write(priority,tag,line.c_str());
        line.clear();
    }
public:
    Log(std::ostream& out,int priority):output(out),previous(out.rdbuf(this)),priority(priority) {}
    ~Log() override { flushLine(); output.rdbuf(previous); }
};

Options launchOptions(jobject activity) {
    LocalFrame frame;
    auto cls=env->GetObjectClass(activity);
    auto getIntent=env->GetMethodID(cls,"getIntent","()Landroid/content/Intent;");
    auto intent=env->CallObjectMethod(activity,getIntent);
    checkJava();
    Options options;
    options.vr=true;
    options.motion=false;
    options.graphics.scale=1.f;
    options.graphics.foveated=true;
    options.graphics.gsr=true;
    options.graphics.temporalUpscale=true;
    options.halfRate=true;
    options.flipMotionY=true;
    if(!intent) return options;
    auto type=env->GetObjectClass(intent);
    auto getString=env->GetMethodID(type,"getStringExtra","(Ljava/lang/String;)Ljava/lang/String;");
    auto getInt=env->GetMethodID(type,"getIntExtra","(Ljava/lang/String;I)I");
    auto getFloat=env->GetMethodID(type,"getFloatExtra","(Ljava/lang/String;F)F");
    auto getBool=env->GetMethodID(type,"getBooleanExtra","(Ljava/lang/String;Z)Z");
    checkJava();
    auto key=[](const char* name){ return env->NewStringUTF(name); };
    auto id=static_cast<jstring>(env->CallObjectMethod(intent,getString,key("world")));
    if(id) {
        auto name=env->GetStringUTFChars(id,nullptr);
        checkJava();
        for(const auto& item:catalog()) if(item.id==name) options.world=&item;
        env->ReleaseStringUTFChars(id,name);
    }
    options.view=std::clamp(env->CallIntMethod(intent,getInt,key("view"),1),1,5)-1;
    options.frames=std::max(0,env->CallIntMethod(intent,getInt,key("frames"),0));
    options.stats=env->CallBooleanMethod(intent,getBool,key("stats"),JNI_FALSE);
    options.guide=env->CallBooleanMethod(intent,getBool,key("guide"),JNI_FALSE);
    options.mute=env->CallBooleanMethod(intent,getBool,key("mute"),JNI_FALSE);
    options.adaptiveVR=env->CallBooleanMethod(intent,getBool,key("adaptive"),JNI_TRUE);
    options.halfRate=env->CallBooleanMethod(intent,getBool,key("halfRate"),options.halfRate);
    options.flipMotionY=env->CallBooleanMethod(intent,getBool,key("flipMotionY"),options.flipMotionY);
    // On a normal launch, half rate starts uniform and full rate starts
    // foveated. An explicit benchmark override applies to either mode.
    options.foveateHalfRate=env->CallBooleanMethod(intent,getBool,key("foveated"),JNI_FALSE);
    options.graphics.foveated=env->CallBooleanMethod(intent,getBool,key("foveated"),options.graphics.foveated);
    options.graphics.gsr=env->CallBooleanMethod(intent,getBool,key("gsr"),options.graphics.gsr);
    options.graphics.temporalUpscale=env->CallBooleanMethod(intent,getBool,key("taau"),options.graphics.temporalUpscale);
    options.graphics.multiview=env->CallBooleanMethod(intent,getBool,key("multiview"),options.graphics.multiview);
    auto scale=env->CallFloatMethod(intent,getFloat,key("scale"),options.graphics.scale);
    if(std::isfinite(scale)) options.graphics.scale=std::clamp(scale,.5f,1.f);
    checkJava();
    return options;
}

void play(ANativeActivity& activity,const std::atomic<AppState>& state) {
    Log log(std::cout,ANDROID_LOG_INFO),errors(std::cerr,ANDROID_LOG_ERROR);
    try {
        Attachment thread(activity.vm);
        auto options=launchOptions(activity.clazz);
        OpenXR headset;
        headset.initialize(activity);
        std::cout<<"Generating "<<options.world->name<<"\n";
        auto world=createWorld(*options.world);
        if(state==AppState::Destroyed) return;
        Pilot pilot;
        pilot.bobEnabled=false;
        pilot.reset(world,options.view);
        runVR(options,world,pilot,headset,[&]{ return state.load(); });
    } catch(const std::exception& e) {
        std::cerr<<e.what()<<"\n";
    }
    if(state!=AppState::Destroyed) ANativeActivity_finish(&activity);
}
} // namespace

// Keep the activity looper responsive during procedural generation, shader
// compilation and xrWaitFrame. The runtime owns all presentation surfaces.
void android_main(android_app* app) {
    using namespace worlds;
    std::atomic state{AppState::Paused};
    app->userData=&state;
    app->onAppCmd=[](android_app* app,int32_t command) {
        auto& state=*static_cast<std::atomic<AppState>*>(app->userData);
        switch(command) {
        case APP_CMD_RESUME: state=AppState::Running; break;
        case APP_CMD_PAUSE: case APP_CMD_STOP: state=AppState::Paused; break;
        case APP_CMD_DESTROY: state=AppState::Destroyed; break;
        }
    };
    std::thread worker;
    while(!app->destroyRequested) {
        void* data=nullptr;
        int id=ALooper_pollOnce(-1,nullptr,nullptr,&data);
        if(id==ALOOPER_POLL_ERROR) break;
        if(id>=0 && data) {
            auto* source=static_cast<android_poll_source*>(data);
            source->process(app,source);
        }
        if(state==AppState::Running && !worker.joinable())
            worker=std::thread(play,std::ref(*app->activity),std::cref(state));
    }
    state=AppState::Destroyed;
    if(worker.joinable()) worker.join();
}
