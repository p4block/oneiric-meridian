#include "audio.hpp"

#ifndef __ANDROID__
#include <SDL3/SDL.h>
#endif
#include <algorithm>
#include <cmath>
#include <iostream>

namespace worlds {
#ifdef __ANDROID__
bool Ambience::start() {
    AAudioStreamBuilder* builder{};
    auto result=AAudio_createStreamBuilder(&builder);
    if(result==AAUDIO_OK) {
        AAudioStreamBuilder_setDirection(builder,AAUDIO_DIRECTION_OUTPUT);
        AAudioStreamBuilder_setChannelCount(builder,2);
        AAudioStreamBuilder_setSampleRate(builder,rate);
        AAudioStreamBuilder_setFormat(builder,AAUDIO_FORMAT_PCM_FLOAT);
        AAudioStreamBuilder_setUsage(builder,AAUDIO_USAGE_GAME);
        AAudioStreamBuilder_setDataCallback(builder,[](AAudioStream*,void* user,void* out,int32_t frames) -> aaudio_data_callback_result_t {
            static_cast<Ambience*>(user)->render({static_cast<float*>(out),size_t(frames)*2});
            return AAUDIO_CALLBACK_RESULT_CONTINUE;
        },this);
        result=AAudioStreamBuilder_openStream(builder,&stream);
        AAudioStreamBuilder_delete(builder);
    }
    if(result==AAUDIO_OK) result=AAudioStream_requestStart(stream);
    if(result!=AAUDIO_OK) {
        std::cerr<<"Audio unavailable | "<<AAudio_convertResultToText(result)<<"\n";
        if(stream) AAudioStream_close(stream);
        stream=nullptr;
        return false;
    }
    std::cout<<"Audio | AAudio\n";
    return true;
}
Ambience::~Ambience() {
    if(stream) {
        AAudioStream_requestStop(stream);
        AAudioStream_close(stream);
    }
}
#else
namespace {
void SDLCALL mix(void* data,SDL_AudioStream* stream,int requested,int) {
    auto& ambience=*static_cast<Ambience*>(data);
    float block[1024];
    while(requested>0) {
        int count=std::min(int(sizeof(block)),requested);
        count-=count%int(2*sizeof(float));
        if(!count) break;
        ambience.render({block,size_t(count)/sizeof(float)});
        if(!SDL_PutAudioStreamData(stream,block,count)) break;
        requested-=count;
    }
}
} // namespace

bool Ambience::start(){
    if(!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        std::cerr<<"Audio unavailable | "<<SDL_GetError()<<"\n";
        return false;
    }
    SDL_AudioSpec spec{SDL_AUDIO_F32,2,rate};
    stream=SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,&spec,mix,this);
    if(!stream || !SDL_ResumeAudioStreamDevice(stream)) {
        std::cerr<<"Audio unavailable | "<<SDL_GetError()<<"\n";
        if(stream) SDL_DestroyAudioStream(stream);
        stream=nullptr;
        return false;
    }
    std::cout<<"Audio | "<<SDL_GetCurrentAudioDriver()<<"\n";
    return true;
}
Ambience::~Ambience() {
    if(stream) SDL_DestroyAudioStream(stream);
}

#endif

void Ambience::update(const World& world,const Pilot& pilot,float volume) {
    float weight=0,stereo=0;
    vec3 right=pilot.camera().right;
    bool quarter=world.environment==Environment::Festival;
    bool meridian=world.environment==Environment::Meridian;
    bool vespers=world.environment==Environment::Vespers;
    float spread=quarter?24.f:meridian?186.f:vespers?32.f:79.f;
    float closest=0;
    for(vec3 source:world.resonators){
        vec3 delta=source-pilot.eye;
        float range=glm::length(delta);
        float attenuation=1.f/(1.f+square(range/spread));
        closest=std::max(closest,attenuation);
        if(quarter || vespers) attenuation*=attenuation;
        stereo+=dot(right,delta)*attenuation/std::max(1.f,range);
        weight+=attenuation;
    }
    direction.store(stereo/std::max(.03f,weight),std::memory_order_relaxed);
    proximity.store(quarter || vespers ? closest : saturate(weight*.78f),std::memory_order_relaxed);
    float air=glm::length(pilot.velocity)/62.f+glm::max(0.f,pilot.eye.y)*.00061f;
    wind.store(saturate(air),std::memory_order_relaxed);
    auto material=vespers?Loess:quarter?Stone:world.environment==Environment::Meadow?Grass:
                  world.inWater(pilot.eye)?Water:Deck;
    if(meridian) {
        float above=pilot.eye.y-eyeHeight;
        float ground=world.ground.height(xz(pilot.eye));
        material=world.inWater(pilot.eye)?Strait:above<ground+.35f?Headland:Plaza;
        seaLevel.store(1.f-glm::smoothstep(1.f,74.f,above),std::memory_order_relaxed);
        float motor=0;
        for(size_t i=0;i<world.lifts.size();++i) if(pilot.liftDirection[i]){
            float t=float(pilot.liftPhase[i]);
            for(int lane=0;lane<2;++lane) {
                vec3 delta=pilot.eye-world.lifts[i].car(lane,pilot.carHeights[2*i+lane]).center;
                motor=std::max(motor,16*square(t*(1-t))/(1.f+dot(delta,delta)/452.f));
            }
        }
        carSpeed.store(motor,std::memory_order_relaxed);
    }
    surface.store(material,std::memory_order_relaxed);
    footstep.store(pilot.footsteps,std::memory_order_relaxed);
    level.store(volume,std::memory_order_relaxed);
}

void Ambience::render(std::span<float> stereo) {
    const float gain=level.load(std::memory_order_relaxed);
    const float rush=wind.load(std::memory_order_relaxed);
    const float resonance=proximity.load(std::memory_order_relaxed);
    const float side=direction.load(std::memory_order_relaxed);
    const float surf=seaLevel.load(std::memory_order_relaxed);
    const float car=carSpeed.load(std::memory_order_relaxed);
    auto material=surface.load(std::memory_order_relaxed);
    int now=footstep.load(std::memory_order_relaxed);
    if(now>played) {
        thud=noise.range(.73f,1.f);
        crunch=.9f;
        stepPitch=material==Stone ? noise.range(101.f,130.f) :
                  (material==Deck || material==Plaza) ? noise.range(93.f,119.f) : noise.range(67.f,91.f);
        splash=material==Water || material==Strait ? 1.f : 0.f;
        stepPhase=0;
    }
    played=now;
    auto sine=[&](int i,float hz) {
        phase[i]+=tau*hz/rate;
        if(phase[i]>tau) phase[i]-=tau;
        return sinf(phase[i]);
    };
    for(size_t i=0;i+1<stereo.size();i+=2) {
        volume+=(gain-volume)*.00036f;
        speed+=(rush-speed)*.00012f;
        near+=(resonance-near)*.0001f;
        pan+=(side-pan)*.00013f;
        float dry=noise.next()-.5f;
        float wet=noise.next()-.5f;
        rumble+=.011f*(dry-rumble);
        hiss+=.19f*(dry-hiss);
        breeze+=.048f*(dry-breeze);
        flutter+=.00029f*(wet-flutter);
        rustle+=.27f*(wet-rustle);
        sideLow+=.016f*(wet-sideLow);
        sideHigh+=.086f*(wet-sideHigh);

        float swell=.62f+.25f*sine(0,.044f)+.13f*sine(1,.073f);
        float air=swell+.16f+speed*1.5f+6.f*flutter;
        float windBed=(rumble*.51f+(breeze-rumble)*.125f+(hiss-breeze)*(.018f+speed*.04f))*air;
        float distance=sine(2,.019f);
        if(material==Loess) {
            // A pair of slightly detuned modes beat slowly inside the
            // cylinder. The upper partials localise to the nearest stone.
            float breath=.5f+.5f*sine(3,.058f+.008f*distance);
            float root=36.708f+.08f*distance+.46f*flutter;
            float bass=sine(4,root)+.69f*sine(5,root*1.5f)+.53f*sine(6,root*1.507f);
            float throat=sine(7,root*2.f)+.67f*sine(8,root*3.f+.2f*swell);
            throat+=.41f*sine(9,root*4.008f)+.24f*sine(10,root*5.994f);
            float drone=bass*(.011f+.006f*swell);
            float voice=throat*near*(.004f+.014f*square(breath));
            // One distant, muffled toll. Higher modes die much sooner
            // than the fundamental, leaving a long tail over the plain.
            if(--nextKnell<=0) {
                constexpr float bells[]={73.416f,55.f,82.407f,73.416f};
                tollPitch=bells[noise.index(int(std::size(bells)))];
                nextKnell=int(rate*noise.range(14.1f,28.6f));
                toll=1.f;
                tollAttack=0.f;
            }
            if(toll>.0001f) {
                tollAttack+=.00039f*(1.f-tollAttack);
                float ring=sine(11,tollPitch)+.67f*sine(12,1.0051f*tollPitch);
                ring+=toll*(.42f*sine(13,2.38f*tollPitch)+.37f*sine(14,3.012f*tollPitch));
                ring+=square(square(toll))*.37f*sine(15,4.163f*tollPitch);
                voice+=(.011f+.012f*near)*toll*tollAttack*ring;
                toll*=.9999931f;
            }
            // Footfall followed by grains of loose shale sliding underfoot.
            stepPhase+=tau*(stepPitch+thud*48.f)/rate;
            heel+=.00094f*(thud-heel);
            grit*=.973f;
            if(std::abs(wet)>.488f) grit+=.32f*wet*crunch;
            float step=thud*(.093f*sinf(stepPhase)+breeze*.47f);
            step+=heel*(rustle*.153f+hiss*.116f)+.16f*grit;
            thud*=.99903f;
            crunch*=.99951f;
            float send=(voice*.61f+step*.29f)*(.41f+.74f*near);
            echoLeft+=.089f*(west[iWest]-echoLeft);
            echoRight+=.078f*(east[iEast]-echoRight);
            west[iWest]=send+echoRight*.71f;
            east[iEast]=send+echoLeft*.69f;
            iWest=(iWest+1)%west.size();
            iEast=(iEast+1)%east.size();
            float sand=(hiss-breeze)*square(swell)*.047f;
            float mid=windBed*.73f+sand+drone+voice+step;
            float field=(sideLow*.15f+(sideHigh-sideLow)*.073f)*air+
                        voice*pan*.68f+step*(played%2?.15f:-.15f);
            stereo[i]=glm::clamp(volume*(mid-field+echoLeft),-.95f,.95f);
            stereo[i+1]=glm::clamp(volume*(mid+field+echoRight),-.95f,.95f);
            continue;
        }
        if(material==Headland || material==Strait || material==Plaza) {
            shore+=.000081f*(surf-shore);
            ride+=.00019f*(car-ride);
            // Air passing through the long central joint excites a low
            // fifth, with quieter glass partials that carry over the sea.
            if(--nextChord<=0) {
                constexpr float scale[]={246.94f,369.99f,554.37f,277.18f,329.63f,493.88f,369.99f};
                reedPitch=scale[chord++%std::size(scale)];
                resonanceTime=0;
                nextChord=int(rate*noise.range(4.4f,9.3f));
            }
            float tone=.0071f*sine(3,61.74f+distance*.21f)+.0056f*sine(4,92.5f+.18f*swell);
            tone*=swell*(.4f+near);
            if(resonanceTime<8.f) {
                float fade=glm::smoothstep(.0f,1.12f,resonanceTime)*(1.f-glm::smoothstep(.73f,8.f,resonanceTime));
                resonanceTime+=1.f/rate;
                float overtone=sine(5,reedPitch)+sine(6,reedPitch*2.003f)*.38f+sine(7,reedPitch*3.007f)*.17f;
                tone+=square(fade)*(.003f+near*.0092f)*overtone;
            }
            float motor=ride*(.018f*sine(8,41.f+ride*24.f)+.008f*sine(9,83.f+ride*48.f)+.09f*rumble);
            float tide=.52f+.28f*sine(10,.137f)+.2f*sine(11,.089f);
            float breaker=shore*(.16f+.57f*square(tide));
            float surfBed=breaker*(.18f*(breeze-rumble)+.073f*hiss+.022f*rustle);
            if(--nextGull<=0) {
                nextGull=int(noise.range(6.f,14.f)*rate);
                gullPan=noise.range(-.81f,.81f);
                gullTime=0;
            }
            float gull=0;
            if(gullTime<.92f) {
                float t=gullTime/.92f;
                float arch=sinf(t*tau*.5f);
                float hz=1041.f+337.f*arch-358.f*t+33.f*sinf(t*63.f);
                gull=(.0011f+.0042f*shore)*square(arch)*(sine(12,hz)+.26f*sine(13,hz*2.02f));
                gullTime+=1.f/rate;
            }
            stepPhase+=tau*(stepPitch+thud*56.f)/rate;
            float heel=material==Plaza?.032f*sinf(stepPhase*2.97f):rustle*.071f;
            float step=thud*(.096f*sinf(stepPhase)+breeze*.47f+heel)+crunch*rustle*.079f;
            step+=splash*(rustle*.171f+.14f*(hiss-breeze));
            thud*=.99913f;
            crunch*=.9987f;
            splash*=.99968f;
            float send=(tone+step+motor)*(.14f+.25f*near);
            echoLeft+=.27f*(west[iWest]-echoLeft);
            echoRight+=.23f*(east[iEast]-echoRight);
            west[iWest]=send+echoRight*.55f;
            east[iEast]=send+echoLeft*.61f;
            iWest=(iWest+1)%west.size();
            iEast=(iEast+1)%east.size();
            float mid=windBed*.68f+surfBed+tone+motor+step+gull;
            float field=(sideHigh-sideLow)*(.061f*air+.125f*breaker)+pan*tone*.71f+
                        gull*gullPan+step*(played%2?.13f:-.13f);
            stereo[i]=glm::clamp(volume*(mid-field+echoLeft),-.95f,.95f);
            stereo[i+1]=glm::clamp(volume*(mid+field+echoRight),-.95f,.95f);
            continue;
        }
        if(material==Stone) {
            // The hum, prime and upper partials of a bronze bell each
            // decay at a different rate. Its strike travels with the tower.
            if(--nextBell<=0) {
                constexpr float bells[]={293.665f,440.f,329.628f,220.f,293.665f,391.995f};
                bellPitch=bells[note];
                note=(note+1)%std::size(bells);
                nextBell=int(noise.range(4.6f,11.3f)*rate);
                attack=0;
                hum=prime=strike=1;
            }
            attack+=.009f*(1.f-attack);
            float bell=hum*.58f*sine(3,bellPitch*.503f);
            bell+=prime*(sine(4,bellPitch)+.41f*sine(5,bellPitch*1.0043f));
            bell+=strike*(.51f*sine(6,bellPitch*1.197f)+.67f*sine(7,bellPitch*2.013f)
                         +.26f*sine(8,bellPitch*2.734f)+rustle*.075f);
            bell*=attack*(.012f+.024f*near);
            hum*=.999988f;
            prime*=.999981f;
            strike*=.99991f;
            float drone=(sine(9,73.42f+.08f*distance)+.63f*sine(10,110.12f+.17f*swell))*.0073f;
            if(--nextBird<=0) {
                callTime=0;
                nextBird=int(noise.range(3.71f,9.64f)*rate);
                callPan=noise.range(-.89f,.89f);
            }
            float call=0;
            if(callTime<.37f) {
                float t=callTime/.37f;
                float fluttering=square(sinf(tau*t))*(1.f-.41f*t);
                call=sine(11,1840.f+721.f*t+390.f*fluttering)*fluttering*.0044f;
                callTime+=1.f/rate;
            }
            stepPhase+=tau*(stepPitch+thud*63.f)/rate;
            float step=thud*(.092f*sinf(stepPhase)+breeze*.47f+.027f*sinf(stepPhase*2.75f));
            step+=crunch*(.124f*rustle+.043f*hiss);
            thud*=.99912f;
            crunch*=.99864f;
            float send=bell*.58f+step*.39f+call*.33f;
            echoLeft+=.35f*(west[iWest]-echoLeft);
            echoRight+=.28f*(east[iEast]-echoRight);
            west[iWest]=send+echoRight*.61f;
            east[iEast]=send+echoLeft*.54f;
            iWest=(iWest+1)%west.size();
            iEast=(iEast+1)%east.size();
            float mid=windBed*.73f+drone*swell+bell+call+step;
            float field=bell*pan*.68f+call*callPan+(sideHigh-sideLow)*.044f*air
                       +step*(played%2?.14f:-.14f);
            stereo[i]=glm::clamp(volume*(mid-field+echoLeft),-.95f,.95f);
            stereo[i+1]=glm::clamp(volume*(mid+field+echoRight),-.95f,.95f);
            continue;
        }
        if(material==Deck || material==Water) {
            // A slow three-note beacon above a pair of detuned transformers.
            // Its dry sound follows the nearest sources, the tail surrounds us.
            float pulse=.5f+.5f*sine(3,.196f);
            float gate=square(square(pulse));
            float hum=sine(4,36.708f+.16f*swell)+.64f*sine(5,55.f+.23f*distance);
            hum+=.36f*sine(6,73.514f+.31f*flutter)+.19f*sine(7,110.2f+.18f*distance);
            float ping=sine(8,220.f+.24f*distance)*gate;
            ping+=.53f*sine(9,293.665f+.36f*swell)*square(.5f+.5f*sine(10,.103f));
            ping+=.29f*sine(11,439.8f+.17f*distance)*gate*gate;
            float machine=hum*(.014f+near*.019f)+ping*(.0028f+near*.0082f);
            stepPhase+=tau*(stepPitch+thud*54.f)/rate;
            float clang=.039f*sinf(stepPhase*2.013f)+.019f*sinf(stepPhase*4.23f);
            float step=thud*(.082f*sinf(stepPhase)+breeze*.53f+clang*(1.f-splash));
            step+=.067f*crunch*rustle+splash*(.18f*rustle+.14f*(hiss-breeze))*(1.13f-.8f*splash);
            thud*=.99931f;
            crunch*=.9987f;
            splash*=.99966f;
            float waves=(breeze-rumble)*(.06f+.14f*swell)+.011f*rustle;
            float send=step*.42f+machine*.35f+ping*.0021f;
            echoLeft+=.29f*(west[iWest]-echoLeft);
            echoRight+=.23f*(east[iEast]-echoRight);
            west[iWest]=send+echoRight*.6f;
            east[iEast]=send+echoLeft*.54f;
            iWest=(iWest+1)%west.size();
            iEast=(iEast+1)%east.size();
            float mid=windBed*.82f+machine+step+waves;
            float stereoField=(sideHigh-sideLow)*.046f*air+machine*pan*.54f+step*(played%2?.13f:-.13f);
            stereo[i]=glm::clamp(volume*(mid-stereoField+echoLeft),-.95f,.95f);
            stereo[i+1]=glm::clamp(volume*(mid+stereoField+echoRight),-.95f,.95f);
            continue;
        }
        float root=46.249f+flutter*.74f;
        float drone=.009f*sine(3,root)+.008f*sine(4,root*1.501f+.16f*distance);
        float overtones=sine(5,root*3.f+.31f*swell)*.012f+sine(6,root*4.008f)*.0065f;
        float harmonics=drone*(1.15f+near*2.7f)+overtones*near*(swell+.28f);
        float call=.008f*square(saturate((distance-.31f)*1.45f))*
                   (sine(7,root*5.f+.41f*swell)+.38f*sine(8,root*7.5f));
        stepPhase+=tau*(stepPitch+thud*46.f)/rate;
        float step=thud*(.11f*sinf(stepPhase)+breeze*.56f)+crunch*(.12f*rustle+.021f*wet);
        thud*=.9992f;
        crunch*=.99952f;
        float mid=windBed+harmonics+call+step;
        float spatial=(sideLow*.27f+(sideHigh-sideLow)*.064f)*air+.58f*pan*harmonics+
                      step*(played%2 ? .14f : -.14f);
        stereo[i]=glm::clamp(volume*(mid-spatial),-.95f,.95f);
        stereo[i+1]=glm::clamp(volume*(mid+spatial),-.95f,.95f);
    }
}
} // namespace worlds
