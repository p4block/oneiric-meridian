// An opt-in Vulkan benchmark. Only the OpenXR display and tracking are
// simulated. Use the same shaders, resources and submission code as the app.
#include "interface.hpp"
#include "stability.hpp"
#include "stereo_display.hpp"
#include <glm/gtc/packing.hpp>

#ifndef __ANDROID__
#include <png.h>
#endif
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace {
using namespace worlds;
namespace fs=std::filesystem;
#ifdef __ANDROID__
constexpr auto imageExtension="pam";
constexpr bool hasUI=false; // Android text rendering needs the activity's JVM.
#else
constexpr auto imageExtension="png";
constexpr bool hasUI=true;
#endif
void check(VkResult r) {
    if(r!=VK_SUCCESS) throw std::runtime_error(std::format("Offscreen display Vulkan error {}",int(r)));
}

struct Offscreen : StereoDisplay {
    VkDevice device{};
    VkPhysicalDeviceMemoryProperties heaps{};
    VkQueue queue{};
    VkCommandPool pool{};
    VkCommandBuffer cmd{};
    std::vector<VkDeviceMemory> memory;

    VkResult createInstance(const VkInstanceCreateInfo& c,VkInstance& i) override {
        return vkCreateInstance(&c,nullptr,&i);
    }
    VkPhysicalDevice physicalDevice(VkInstance i) override {
        uint32_t n=0;
        check(vkEnumeratePhysicalDevices(i,&n,nullptr));
        std::vector<VkPhysicalDevice> gpu(n);
        check(vkEnumeratePhysicalDevices(i,&n,gpu.data()));
        for(auto g:gpu) {
            VkPhysicalDeviceProperties p;
            vkGetPhysicalDeviceProperties(g,&p);
            if(p.deviceType==VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) return g;
        }
        return gpu.at(0);
    }
    VkResult createDevice(VkPhysicalDevice g,const VkDeviceCreateInfo& c,VkDevice& d) override {
        return vkCreateDevice(g,&c,nullptr,&d);
    }
    VkDeviceMemory allocate(VkMemoryRequirements req,VkMemoryPropertyFlags flags) {
        for(uint32_t i=0;i<heaps.memoryTypeCount;++i) {
            if(!(req.memoryTypeBits&(1u<<i)) || (heaps.memoryTypes[i].propertyFlags&flags)!=flags) continue;
            VkMemoryAllocateInfo mem{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
            mem.allocationSize=req.size;
            mem.memoryTypeIndex=i;
            VkDeviceMemory result;
            check(vkAllocateMemory(device,&mem,nullptr,&result));
            return result;
        }
        throw std::runtime_error("No suitable memory type for the test display.");
    }
    void begin() {
        check(vkResetCommandPool(device,pool,0));
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        check(vkBeginCommandBuffer(cmd,&begin));
    }
    void submit() {
        check(vkEndCommandBuffer(cmd));
        VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        submit.commandBufferCount=1;
        submit.pCommandBuffers=&cmd;
        check(vkQueueSubmit(queue,1,&submit,VK_NULL_HANDLE));
        check(vkQueueWaitIdle(queue));
    }
    void layout(VkImage image,VkImageLayout from,VkImageLayout to,VkImageAspectFlags aspect=VK_IMAGE_ASPECT_COLOR_BIT) {
        VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        barrier.image=image;
        barrier.subresourceRange={aspect,0,1,0,1};
        barrier.oldLayout=from;
        barrier.newLayout=to;
        barrier.srcAccessMask=from==VK_IMAGE_LAYOUT_UNDEFINED ? 0u : VkAccessFlags(VK_ACCESS_MEMORY_WRITE_BIT|VK_ACCESS_MEMORY_READ_BIT);
        barrier.dstAccessMask=VK_ACCESS_MEMORY_READ_BIT|VK_ACCESS_MEMORY_WRITE_BIT;
        barrier.srcQueueFamilyIndex=barrier.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
        vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                             0,0,nullptr,0,nullptr,1,&barrier);
    }
    void open(VkInstance,VkPhysicalDevice gpu,VkDevice d,uint32_t family) override {
        device=d;
        format=VK_FORMAT_R8G8B8A8_SRGB;
        vkGetPhysicalDeviceMemoryProperties(gpu,&heaps);
        vkGetDeviceQueue(d,family,0,&queue);
        VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pc.queueFamilyIndex=family;
        check(vkCreateCommandPool(d,&pc,nullptr,&pool));
        VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        alloc.commandPool=pool;
        alloc.commandBufferCount=1;
        check(vkAllocateCommandBuffers(d,&alloc,&cmd));
        begin();
        auto create=[&](auto& chain,VkExtent2D size,VkFormat fmt,int count) {
            bool depth=fmt==Motion::depthFormat;
            VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
            ci.imageType=VK_IMAGE_TYPE_2D;
            ci.extent={size.width,size.height,1};
            ci.format=fmt;
            ci.arrayLayers=ci.mipLevels=1;
            ci.samples=VK_SAMPLE_COUNT_1_BIT;
            ci.usage=(depth ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)
                     |VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
            for(int j=0;j<count;++j) {
                auto& out=chain.emplace_back();
                check(vkCreateImage(d,&ci,nullptr,&out));
                VkMemoryRequirements req{};
                vkGetImageMemoryRequirements(d,out,&req);
                memory.push_back(allocate(req,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT));
                check(vkBindImageMemory(d,out,memory.back(),0));
                layout(out,VK_IMAGE_LAYOUT_UNDEFINED,depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL
                                                           : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                       depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT);
            }
        };
        for(auto& eye:images) create(eye,extent,format,2);
        if(motion.active) for(auto& eye:motion.eyes) {
            create(eye.vectors,motion.extent,Motion::vectorFormat,2);
            create(eye.depth,motion.extent,Motion::depthFormat,3);
        }
        submit();
    }
    std::array<uint32_t,2> acquire(unsigned frame) {
        for(unsigned e=0;e<2;++e) {
            motion.eyes[e].depthIndex=(frame+e)%3;
            motion.eyes[e].vectorIndex=(frame+1-e)%2;
        }
        return {frame%2,1-frame%2};
    }
    // Called after the timed run has drained, or in a separate untimed test.
    void read(VkImage image,auto consume,VkFormat fmt=VK_FORMAT_UNDEFINED) {
        auto size=fmt==VK_FORMAT_UNDEFINED ? extent : motion.extent;
        bool depth=fmt==Motion::depthFormat;
        auto aspect=depth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
        auto initial=depth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        VkBuffer buffer;
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size=VkDeviceSize(size.width)*size.height*(fmt==Motion::vectorFormat ? 8 : 4);
        info.usage=VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        check(vkCreateBuffer(device,&info,nullptr,&buffer));
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(device,buffer,&req);
        VkDeviceMemory mem=allocate(req,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        check(vkBindBufferMemory(device,buffer,mem,0));
        begin();
        layout(image,initial,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,aspect);
        VkBufferImageCopy copy{};
        copy.imageSubresource={aspect,0,0,1};
        copy.imageExtent={size.width,size.height,1};
        vkCmdCopyImageToBuffer(cmd,image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,buffer,1,&copy);
        layout(image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,initial,aspect);
        submit();
        void* data{};
        check(vkMapMemory(device,mem,0,VK_WHOLE_SIZE,0,&data));
        consume(static_cast<const uint8_t*>(data));
        vkUnmapMemory(device,mem);
        vkDestroyBuffer(device,buffer,nullptr);
        vkFreeMemory(device,mem,nullptr);
    }
    void capture(VkImage image,const fs::path& file) {
        bool ok=false;
        read(image,[&](const uint8_t* data) {
#ifdef __ANDROID__
            // The NDK has no libpng. PAM stores the RGBA bytes losslessly.
            std::ofstream out(file,std::ios::binary);
            out<<"P7\nWIDTH "<<extent.width<<"\nHEIGHT "<<extent.height
               <<"\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n";
            out.write(reinterpret_cast<const char*>(data),size_t(extent.width)*extent.height*4);
            out.close();
            ok=out.good();
#else
            png_image png{};
            png.version=PNG_IMAGE_VERSION;
            png.width=extent.width;
            png.height=extent.height;
            png.format=PNG_FORMAT_RGBA;
            ok=png_image_write_to_file(&png,file.c_str(),false,data,0,nullptr);
#endif
        });
        if(!ok) throw std::runtime_error("Cannot write "+file.string());
    }
    void close() noexcept override {
        if(!device) return;
        vkDestroyCommandPool(device,pool,nullptr);
        for(auto& eye:images) for(auto img:eye) vkDestroyImage(device,img,nullptr);
        for(auto& eye:motion.eyes) {
            for(auto img:eye.vectors) vkDestroyImage(device,img,nullptr);
            for(auto img:eye.depth) vkDestroyImage(device,img,nullptr);
        }
        for(auto mem:memory) vkFreeMemory(device,mem,nullptr);
    }
};

// Check the compositor inputs on actual GPU images, outside the timed run.
// Check a cut, new jitter at rest, different turns for each eye with
// translation, then pitch up and down about the eyes' own right axes.
void checkSynthesis(Offscreen& display,Renderer& renderer,const std::array<Camera,2>& base) {
    int n=int(display.motion.extent.width);
    std::vector<float> depth(n*n);
    float worst=0;
    renderer.resetHistory();
    auto previous=base;
    for(unsigned i=0;i<5;++i) {
        auto eyes=previous;
        if(i==2) for(int e=0;e<2;++e) {
            auto turn=glm::angleAxis(e ? .013f : -.011f,eyes[e].up);
            eyes[e].forward=turn*eyes[e].forward;
            eyes[e].right=turn*eyes[e].right;
            eyes[e].eye.z+=.02f;
        }
        float pitch=i==3 ? .017f : -.021f;
        if(i>=3) for(auto& c:eyes) {
            auto turn=glm::angleAxis(-pitch,c.right);
            c.forward=turn*c.forward;
            c.up=turn*c.up;
        }
        renderer.drawStereo(eyes,display.acquire(i),2.f);
        renderer.finish();
        for(int e=0;e<2;++e) {
            auto& aux=display.motion.eyes[e];
            display.read(aux.depth[aux.depthIndex],[&](const uint8_t* data) {
                std::memcpy(depth.data(),data,depth.size()*sizeof(float));
            },StereoDisplay::Motion::depthFormat);
            display.read(aux.vectors[aux.vectorIndex],[&](const uint8_t* data) {
                auto& c=eyes[e];
                mat4 last=previous[e].projection(1.f);
                for(int y=0;y<n;++y) for(int x=0;x<n;++x) {
                    int p=y*n+x;
                    auto packed=reinterpret_cast<const uint32_t*>(data)+2*p;
                    vec3 v(glm::unpackHalf2x16(packed[0]),glm::unpackHalf2x16(packed[1]).x);
                    float z=depth[p];
                    vec3 expected{};
                    if(i>=2) {
                        vec2 xy=(vec2(x,y)+.5f)*(2.f/n)-1.f;
                        vec2 t=(xy-vec2(c.shiftX,c.shift))*c.halfTangents;
                        float inv=(1-z)/.048f+z/48000.f;
                        float scale=.048f*inv/(1.f-.048f/48000.f);
                        if(i==2) {
                            vec3 ray=c.forward+c.right*t.x-c.up*t.y;
                            vec4 prev=last*vec4(ray,0.f)+(last*vec4(c.eye,1.f))*inv;
                            if(prev.w>.001f) expected=vec3(xy-vec2(prev)/prev.w,scale*(1.f/prev.w-1.f));
                        } else {
                            // Independent of the renderer's projection
                            // matrix. Positive pitch gives positive raw
                            // Vulkan Y motion everywhere in the image.
                            float cs=std::cos(pitch),sn=std::sin(pitch);
                            float w=cs+t.y*sn;
                            vec2 old=vec2(t.x,t.y*cs-sn)/w;
                            expected=vec3((t-old)/c.halfTangents,scale*(1.f/w-1.f));
                        }
                    }
                    float error=glm::length(expected-v);
                    if(!(z>=0 && z<=1 && std::isfinite(error))) worst=INFINITY;
                    else worst=std::max(worst,error);
                }
            },StereoDisplay::Motion::vectorFormat);
        }
        previous=eyes;
    }
    if(!(worst<.0005f)) throw std::runtime_error(std::format("Incorrect synthesis vectors, NDC error {}",worst));
    std::cout<<std::format("Motion and depth checked | maximum NDC error {:.7f}\n",worst);
}

double percentile(std::vector<double> samples,double q) {
    std::sort(samples.begin(),samples.end());
    double index=q*(samples.size()-1);
    return std::lerp(samples[size_t(index)],samples[size_t(std::ceil(index))],index-std::floor(index));
}
} // namespace

int main(int argc,char** argv) try {
    using namespace worlds;
    using Clock=std::chrono::steady_clock;
    int count=96,size=1504,view=0;
    bool motion=false,walk=false,stats=false,vary=false,pico4=false,synthesis=false;
    fs::path capture,csv;
    std::string_view worldId,stability;
    RenderSettings settings;
    settings.scale=.875f;
    for(int i=1;i<argc;++i) {
        std::string_view arg=argv[i];
        auto next=[&]()->std::string_view {
            if(++i>=argc) throw std::invalid_argument("Missing value for "+std::string(arg));
            return argv[i];
        };
        auto number=[&](auto& value,auto lo,auto hi) {
            auto text=next();
            auto [end,error]=std::from_chars(text.data(),text.data()+text.size(),value);
            if(error!=std::errc{} || end!=text.data()+text.size() || !(lo<=value && value<=hi))
                throw std::invalid_argument("Invalid value for "+std::string(arg));
        };
        if(arg=="--help") {
            std::cout<<"bench_stereo --csv FILE [--frames N] [--world ID] [--view N] [--size SIDE]\n"
                     <<"  [--scale 0.5..1] [--multiview] [--foveated] "<<(mobileGraphics ? "[--gsr] [--synthesis] [--taau] " : "")
                     <<"[--validate]\n  "<<(hasUI ? "[--stats] " : "")<<"[--pico4] [--motion|--walk] [--vary-scale] [--capture DIR]\n"
                     <<"  [--stability still|turn|pitch|sway|scale] [--no-taa]\n";
            return 0;
        }
        if(arg=="--world") worldId=next();
        else if(arg=="--view") number(view,1,5);
        else if(arg=="--frames") number(count,1,1000000);
        else if(arg=="--size") number(size,64,4096);
        else if(arg=="--scale") {
            // NDK r28 does not implement floating-point from_chars.
            auto text=next();
            char* end=nullptr;
            settings.scale=std::strtof(text.data(),&end);
            if(end!=text.data()+text.size() || !(settings.scale>=.5f && settings.scale<=1.f))
                throw std::invalid_argument("Invalid value for --scale");
        }
        else if(arg=="--capture") capture=next();
        else if(arg=="--csv") csv=next();
        else if(arg=="--validate") settings.validation=true;
        else if(arg=="--foveated") settings.foveated=true;
        else if(arg=="--multiview") settings.multiview=true;
        else if(arg=="--gsr" && mobileGraphics) settings.gsr=true;
        else if(arg=="--synthesis" && mobileGraphics) synthesis=true;
        else if(arg=="--taau" && mobileGraphics) settings.temporalUpscale=true;
        else if(arg=="--vary-scale") vary=true;
        else if(arg=="--pico4") pico4=true;
        else if(arg=="--motion") motion=true;
        else if(arg=="--walk") walk=true;
        else if(arg=="--no-taa") settings.temporal=false;
        else if(arg=="--stability") {
            stability=next();
            if(stability!="still" && stability!="turn" && stability!="pitch" && stability!="sway" && stability!="scale")
                throw std::invalid_argument("Use --stability still, turn, pitch, sway or scale.");
        }
        else if(arg=="--stats" && hasUI) stats=true;
        else throw std::invalid_argument("Unknown option "+std::string(arg));
    }
    if(csv.empty()) throw std::invalid_argument("Specify --csv FILE.");
    if(walk && (motion || !stability.empty()))
        throw std::invalid_argument("Use --walk without --motion or --stability.");
    if(synthesis && !settings.temporal) throw std::invalid_argument("Synthesis requires temporal history.");
    if(settings.temporalUpscale && (!synthesis || settings.foveated || settings.gsr))
        throw std::invalid_argument("Use --taau with --synthesis, uniform shading and no --gsr.");
    if(!stability.empty() && (count<2 || motion || stats))
        throw std::invalid_argument("Stability requires at least two frames and excludes --motion and --stats.");
    if(stability=="scale") vary=true;
    if(csv.has_parent_path()) fs::create_directories(csv.parent_path());
    std::ofstream out(csv);
    out.exceptions(std::ios::badbit|std::ios::failbit);
    out<<"profile,world,view,render_px,output_px,multiview,gsr,foveated,pairs,";
    if(stability.empty()) out<<"draws,record_ms,scene_ms,air_ms,finish_ms,gpu_ms,gpu_p95_ms,wall_ms,projection,motion,vary_scale,taa,synthesis,taau,walk\n";
    else out<<"projection,taa,test,eye,center_mae,center_rms,center_flash_pct,center_edge_rms,"
              "outer_mae,outer_rms,outer_flash_pct,outer_edge_rms,synthesis,taau\n";
    if(!capture.empty()) fs::create_directories(capture);
    Offscreen display;
    display.extent={uint32_t(size),uint32_t(size)};
    if(synthesis) {
        display.motion.active=true;
        display.motion.extent={uint32_t(size/4),uint32_t(size/4)};
    }
    World world;
    std::unique_ptr<Renderer> renderer;
    for(const auto& spec:catalog()) {
        if(!worldId.empty() && spec.id!=worldId) continue;
        world=createWorld(spec);
        auto initial=settings;
        if(vary) initial.scale=1.f; // force a larger allocation than the active viewport
        // PICO keeps the density map available for the pause menu even
        // when the current profile uses uniform shading.
        if(walk && pico4) initial.foveated=true;
        if(!renderer) renderer=std::make_unique<Renderer>(nullptr,world,initial,&display);
        else renderer->setWorld(world);
        auto& r=*renderer;
        if(walk) r.setFoveation(settings.foveated);
        r.resize(size,size,settings.scale);
        if(settings.foveated && !r.settings().foveated) throw std::runtime_error("Foveation unavailable.");
        if(settings.multiview && !r.settings().multiview) throw std::runtime_error("Multiview unavailable.");
        if(settings.temporalUpscale && !r.settings().temporalUpscale) throw std::runtime_error("TAAU unavailable.");
        for(size_t vi=0;vi<world.views.size();++vi) {
            if(view && int(vi+1)!=view) continue;
            Pilot pilot;
            pilot.reset(world,vi);
            pilot.bobEnabled=false;
            TrackingRig rig;
            TrackedViews eyes{};
            for(int i=0;i<2;++i) {
                // Fixed reference IPD and frustum from a PICO 4 session.
                // Keep the wider asymmetric projections as the default test.
                float halfIPD=pico4 ? .0341f : .03425f;
                eyes[i].position=vec3(i?halfIPD:-halfIPD,1.66f,0.f);
                vec4 angles=i?vec4(-45,55,-50,50):vec4(-55,45,-50,50);
                eyes[i].angles=glm::radians(pico4 ? vec4(-47.5,47.5,-47.5,47.5) : angles);
            }
            Interface ui;
            Display hud{};
            hud.stats=stats;
            hud.width=hud.height=size;
            hud.renderSize=r.renderSize();
            hud.actualScale=r.activeScale();
            hud.foveated=r.settings().foveated;
            hud.multiview=r.settings().multiview;
            hud.gsr=r.settings().gsr;
            hud.temporalUpscale=r.settings().temporalUpscale;
            hud.canSynthesize=hud.halfRate=synthesis;
            hud.displayHz=72;
            auto overlay=stats ? ui.headset(world,spec,hud,0,0) : nullptr;
            if(synthesis) {
                TrackingRig test;
                Pilot copy=pilot;
                test.track(copy,eyes);
                checkSynthesis(display,r,test.cameras(copy,eyes));
            }
            r.resetHistory();
            if(!stability.empty()) {
                rig.track(pilot,eyes);
                const auto base=rig.cameras(pilot,eyes);
                Stability scores[2];
                bool pitch=stability=="pitch";
                for(int i=-64;i<count;++i) {
                    if(stability=="scale") {
                        float step=settings.scale>.96875f ? -1.f/32 : 1.f/32;
                        r.resize(size,size,settings.scale+(i>=count/2 ? step : 0));
                    }
                    auto cameras=base;
                    float angle=Stability::rotation(stability,i,synthesis);
                    for(auto& c:cameras) {
                        auto turn=pitch ? glm::angleAxis(-angle,c.right) : glm::angleAxis(angle,c.up);
                        c.forward=turn*c.forward;
                        c.right=turn*c.right;
                        c.up=turn*c.up;
                    }
                    auto pair=display.acquire(unsigned(i+64));
                    r.drawStereo(cameras,pair,2.f); // freeze animation, keep temporal jitter
                    if(i<0) continue;
                    r.finish();
                    for(int e=0;e<2;++e) {
                        VkImage image=display.images[e][pair[e]];
                        display.read(image,[&](const uint8_t* data){ scores[e].add(data,size,base[e],angle,pitch); });
                        if(i==count-1 && !capture.empty())
                            display.capture(image,capture/std::format("{}-{}-{}.{}",spec.id,vi+1,e,imageExtension));
                    }
                }
                for(int e=0;e<2;++e) {
                    out<<std::format("{},{},{},{},{},{},{},{},{},{},{},{},{}",mobileGraphics?"mobile":"desktop",
                        spec.id,vi+1,r.renderSize().x,size,int(settings.multiview),int(settings.gsr),
                        int(settings.foveated),count,pico4?"pico4":"asymmetric",int(settings.temporal),stability,e);
                    scores[e].write(out);
                    out<<','<<int(synthesis)<<','<<int(settings.temporalUpscale)<<'\n';
                }
                out.flush();
                continue;
            }
            std::vector<double> scene,air,finish,total,draws,record;
            std::array<uint32_t,2> indices{};
            Clock::time_point start;
            constexpr int warmup=32;
            for(int i=0;i<count+warmup;++i) {
                if(i==warmup) start=Clock::now();
                // Exercise dynamic viewport changes without pacing or
                // resetting history. Return to the fixed size before timing.
                if(vary && i<warmup) {
                    float scale=i<warmup-2 ? .5f+float(i%17)/32.f : settings.scale;
                    r.resize(size,size,scale);
                }
                float dt=synthesis ? 1.f/36 : 1.f/72;
                float t=walk ? 3.f+std::max(0,i-warmup)*dt : float(i)/72.f;
                for(int eye=0;eye<2;++eye) {
                    eyes[eye].orientation=glm::angleAxis(pilot.pitch,vec3(1,0,0));
                    // A level, axis-aligned camera missed the Adreno hang
                    // on the first bank in Vespers. Use a slight pitch and roll.
                    if(walk) eyes[eye].orientation=glm::angleAxis(glm::radians(-4.f),vec3(1,0,0))
                                                 *glm::angleAxis(glm::radians(-3.f),vec3(0,0,1));
                    if(motion) {
                        float yaw=.25f*sinf(t*3.f)+(eye ? -.07f : .07f);
                        eyes[eye].orientation=glm::angleAxis(yaw,vec3(0,1,0))*eyes[eye].orientation;
                        eyes[eye].position.z=.08f*sinf(t*6.f);
                    }
                }
                rig.track(pilot,eyes);
                if(walk && i>=warmup) {
                    Input input{.move={0,1}};
                    pilot.advance(world,pilot.flying ? rig.flightInput(input) : input,dt);
                }
                indices=display.acquire(unsigned(i));
                r.drawStereo(rig.cameras(pilot,eyes),indices,t,overlay);
                if(i>=warmup) {
                    auto timing=r.timings();
                    if(!(timing.totalMs()>0)) continue;
                    draws.push_back(timing.sceneDraws);
                    record.push_back(timing.recordMs);
                    scene.push_back(timing.sceneMs);
                    air.push_back(timing.airMs);
                    finish.push_back(timing.finishMs);
                    total.push_back(timing.totalMs());
                }
            }
            double wall=std::chrono::duration<double,std::milli>(Clock::now()-start).count()/count;
            r.finish();
            if(total.empty()) throw std::runtime_error("GPU timestamps unavailable.");
            if(total.size()!=size_t(count)) {
                std::cerr<<spec.id<<" view "<<vi+1<<" | missing "<<count-total.size()<<" GPU samples\n";
                if(walk) throw std::runtime_error("Incomplete walk. Check the device log for GPU faults.");
            }
            out<<std::format("{},{},{},{},{},{},{},{},{},{},{:.6f},{:.6f},{:.6f},{:.6f},{:.6f},{:.6f},{:.6f},{},{},{},{},{},{},{}\n",
                mobileGraphics?"mobile":"desktop",spec.id,vi+1,r.renderSize().x,size,
                int(r.settings().multiview),int(settings.gsr),int(r.settings().foveated),total.size(),
                percentile(draws,.5),percentile(record,.5),percentile(scene,.5),percentile(air,.5),
                percentile(finish,.5),percentile(total,.5),percentile(total,.95),wall,
                pico4?"pico4":"asymmetric",int(motion),int(vary),int(settings.temporal),int(synthesis),int(settings.temporalUpscale),int(walk));
            out.flush();
            if(!capture.empty()) for(int eye=0;eye<2;++eye)
                display.capture(display.images[eye][indices[eye]],capture/std::format("{}-{}-{}.{}",spec.id,vi+1,eye,imageExtension));
        }
        std::cout<<spec.name<<" complete\n"<<std::flush;
    }
    if(!renderer) throw std::invalid_argument("Unknown world.");
    return 0;
} catch(const std::exception& e) {
    std::cerr<<e.what()<<"\n";
    return 1;
}
