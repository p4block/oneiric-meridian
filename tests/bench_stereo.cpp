// An opt-in Vulkan benchmark. Only the OpenXR display and tracking are
// simulated. Use the same shaders, resources and submission code as the app.
#include "interface.hpp"
#include "stereo_display.hpp"

#ifndef __ANDROID__
#include <png.h>
#endif
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdlib>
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
    void layout(VkImage image,VkImageLayout from,VkImageLayout to) {
        VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
        barrier.image=image;
        barrier.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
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
        for(auto& eye:images) for(int j=0;j<2;j++) {
            VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
            ci.imageType=VK_IMAGE_TYPE_2D;
            ci.extent={extent.width,extent.height,1};
            ci.format=format;
            ci.arrayLayers=ci.mipLevels=1;
            ci.samples=VK_SAMPLE_COUNT_1_BIT;
            ci.usage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
            auto& out=eye.emplace_back();
            check(vkCreateImage(d,&ci,nullptr,&out));
            VkMemoryRequirements req{};
            vkGetImageMemoryRequirements(d,out,&req);
            memory.push_back(allocate(req,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT));
            check(vkBindImageMemory(d,out,memory.back(),0));
            layout(out,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        }
        submit();
    }
    void capture(VkImage image,const fs::path& file) {
        // Read back only after the timed run has drained.
        VkBuffer buffer;
        VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        info.size=VkDeviceSize(extent.width)*extent.height*4;
        info.usage=VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        check(vkCreateBuffer(device,&info,nullptr,&buffer));
        VkMemoryRequirements req;
        vkGetBufferMemoryRequirements(device,buffer,&req);
        VkDeviceMemory mem=allocate(req,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        check(vkBindBufferMemory(device,buffer,mem,0));
        begin();
        layout(image,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        VkBufferImageCopy copy{};
        copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
        copy.imageExtent={extent.width,extent.height,1};
        vkCmdCopyImageToBuffer(cmd,image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,buffer,1,&copy);
        layout(image,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        submit();
        void* data{};
        check(vkMapMemory(device,mem,0,VK_WHOLE_SIZE,0,&data));
#ifdef __ANDROID__
        // The NDK has no libpng. PAM stores the RGBA bytes losslessly.
        std::ofstream out(file,std::ios::binary);
        out<<"P7\nWIDTH "<<extent.width<<"\nHEIGHT "<<extent.height
           <<"\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n";
        out.write(static_cast<const char*>(data),info.size);
        out.close();
        bool ok=out.good();
#else
        png_image png{};
        png.version=PNG_IMAGE_VERSION;
        png.width=extent.width;
        png.height=extent.height;
        png.format=PNG_FORMAT_RGBA;
        bool ok=png_image_write_to_file(&png,file.c_str(),false,data,0,nullptr);
#endif
        vkUnmapMemory(device,mem);
        vkDestroyBuffer(device,buffer,nullptr);
        vkFreeMemory(device,mem,nullptr);
        if(!ok) throw std::runtime_error("Cannot write "+file.string());
    }
    void close() noexcept override {
        if(!device) return;
        vkDestroyCommandPool(device,pool,nullptr);
        for(auto& eye:images) for(auto img:eye) vkDestroyImage(device,img,nullptr);
        for(auto mem:memory) vkFreeMemory(device,mem,nullptr);
    }
};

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
    bool motion=false,stats=false,vary=false,pico4=false;
    fs::path capture,csv;
    std::string_view worldId;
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
                     <<"  [--scale 0.5..1] [--multiview] [--foveated] "<<(mobileGraphics ? "[--gsr] " : "")
                     <<"[--validate]\n  "<<(hasUI ? "[--stats] " : "")<<"[--pico4] [--motion] [--vary-scale] [--capture DIR]\n";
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
        else if(arg=="--vary-scale") vary=true;
        else if(arg=="--pico4") pico4=true;
        else if(arg=="--motion") motion=true;
        else if(arg=="--stats" && hasUI) stats=true;
        else throw std::invalid_argument("Unknown option "+std::string(arg));
    }
    if(csv.empty()) throw std::invalid_argument("Specify --csv FILE.");
    if(csv.has_parent_path()) fs::create_directories(csv.parent_path());
    std::ofstream out(csv);
    out.exceptions(std::ios::badbit|std::ios::failbit);
    out<<"profile,world,view,render_px,output_px,multiview,gsr,foveated,pairs,draws,record_ms,scene_ms,air_ms,finish_ms,gpu_ms,gpu_p95_ms,wall_ms,projection,motion,vary_scale\n";
    if(!capture.empty()) fs::create_directories(capture);
    Offscreen display;
    display.extent={uint32_t(size),uint32_t(size)};
    World world;
    std::unique_ptr<Renderer> renderer;
    for(const auto& spec:catalog()) {
        if(!worldId.empty() && spec.id!=worldId) continue;
        world=createWorld(spec);
        auto initial=settings;
        if(vary) initial.scale=1.f; // force a larger allocation than the active viewport
        if(!renderer) renderer=std::make_unique<Renderer>(nullptr,world,initial,&display);
        else renderer->setWorld(world);
        auto& r=*renderer;
        r.resize(size,size,settings.scale);
        if(settings.foveated && !r.settings().foveated) throw std::runtime_error("Foveation unavailable.");
        if(settings.multiview && !r.settings().multiview) throw std::runtime_error("Multiview unavailable.");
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
            auto overlay=stats ? ui.headset(world,spec,hud,0,0) : nullptr;
            r.resetHistory();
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
                float t=float(i)/72.f;
                for(int eye=0;eye<2;++eye) {
                    eyes[eye].orientation=glm::angleAxis(pilot.pitch,vec3(1,0,0));
                    if(motion) {
                        float yaw=.25f*sinf(t*3.f)+(eye ? -.07f : .07f);
                        eyes[eye].orientation=glm::angleAxis(yaw,vec3(0,1,0))*eyes[eye].orientation;
                        eyes[eye].position.z=.08f*sinf(t*6.f);
                    }
                }
                rig.track(pilot,eyes);
                uint32_t n=unsigned(i)%2;
                indices={n,1-n};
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
            if(total.size()!=size_t(count))
                std::cerr<<spec.id<<" view "<<vi+1<<" | missing "<<count-total.size()<<" GPU samples\n";
            out<<std::format("{},{},{},{},{},{},{},{},{},{},{:.6f},{:.6f},{:.6f},{:.6f},{:.6f},{:.6f},{:.6f},{},{},{}\n",
                mobileGraphics?"mobile":"desktop",spec.id,vi+1,r.renderSize().x,size,
                int(r.settings().multiview),int(settings.gsr),int(r.settings().foveated),total.size(),
                percentile(draws,.5),percentile(record,.5),percentile(scene,.5),percentile(air,.5),
                percentile(finish,.5),percentile(total,.5),percentile(total,.95),wall,
                pico4?"pico4":"asymmetric",int(motion),int(vary));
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
