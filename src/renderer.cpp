#include "application.hpp"
#include "renderer.hpp"
#include "../shaders/mesh_limits.h"
#include <glm/gtc/packing.hpp>
#include "interface.hpp"
#include "resolution.hpp"
#include "foveation.hpp"
#include "shading_rate.hpp"
#include "stereo_display.hpp"

#include <vulkan/vulkan.h>
#ifndef __ANDROID__
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <png.h>
#endif

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <future>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace worlds {
namespace {
namespace spv {
#include "shaders.inc"
}

constexpr VkFormat sceneFormat=VK_FORMAT_R8G8B8A8_UNORM;
constexpr VkFormat historyFormat=VK_FORMAT_R16G16B16A16_SFLOAT;
constexpr VkFormat depthFormat=VK_FORMAT_D32_SFLOAT;
constexpr uint32_t framesInFlight=2;
constexpr uint32_t samplerCount=mobileGraphics ? 15 : 13;
constexpr uint32_t shadowSize=mobileGraphics ? 1536 : 4096;

void check(VkResult result,const char* operation) {
    if(result!=VK_SUCCESS)
        throw std::runtime_error(std::string(operation)+" failed (Vulkan "+std::to_string(result)+")");
}
#define VK_CHECK(call) check((call),#call)

struct Buffer {
    VkBuffer handle{};
    VkDeviceMemory memory{};
    void* mapped{};
    void destroy(VkDevice device) {
        if(mapped) vkUnmapMemory(device,memory);
        vkDestroyBuffer(device,handle,nullptr);
        vkFreeMemory(device,memory,nullptr);
        *this={};
    }
};
struct Image {
    VkImage handle{};
    VkImageView view{};
    std::array<VkImageView,2> eyeViews{}; // single-layer samplers for multiview targets
    VkRenderPass pass{}; // shared by all targets with the same attachments
    std::vector<VkFramebuffer> framebuffers; // one per shading-rate map, otherwise one
    VkDeviceMemory memory{};
    VkImageAspectFlags aspect=VK_IMAGE_ASPECT_COLOR_BIT;
    VkImageLayout layout=VK_IMAGE_LAYOUT_UNDEFINED;
    uint32_t levels=1,layers=1;
    void releaseFramebuffers(VkDevice device) {
        for(auto fb:framebuffers) vkDestroyFramebuffer(device,fb,nullptr);
        framebuffers.clear();
    }
    void destroy(VkDevice device) {
        releaseFramebuffers(device);
        for(auto eye:eyeViews) vkDestroyImageView(device,eye,nullptr);
        vkDestroyImageView(device,view,nullptr);
        if(memory) {
            vkDestroyImage(device,handle,nullptr);
            vkFreeMemory(device,memory,nullptr);
        }
        *this={};
    }
};
struct Sync {
    VkPipelineStageFlags stage;
    VkAccessFlags access;
};
Sync syncFor(VkImageLayout layout) {
    switch(layout){
    case VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL:
        return {VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT|VK_ACCESS_COLOR_ATTACHMENT_READ_BIT};
    case VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL:
        return {VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT|VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
                VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT|VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT};
    case VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL:
        return {VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT|VK_PIPELINE_STAGE_VERTEX_SHADER_BIT,
                VK_ACCESS_SHADER_READ_BIT};
    case VK_IMAGE_LAYOUT_FRAGMENT_DENSITY_MAP_OPTIMAL_EXT:
        return {VK_PIPELINE_STAGE_FRAGMENT_DENSITY_PROCESS_BIT_EXT|VK_PIPELINE_STAGE_HOST_BIT,
                VK_ACCESS_FRAGMENT_DENSITY_MAP_READ_BIT_EXT|VK_ACCESS_HOST_READ_BIT};
    case VK_IMAGE_LAYOUT_FRAGMENT_SHADING_RATE_ATTACHMENT_OPTIMAL_KHR:
        return {VK_PIPELINE_STAGE_FRAGMENT_SHADING_RATE_ATTACHMENT_BIT_KHR,VK_ACCESS_FRAGMENT_SHADING_RATE_ATTACHMENT_READ_BIT_KHR};
    case VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL:
        return {VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT};
    case VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL:
        return {VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_READ_BIT};
    default:
        return {};
    }
}
void barrier(VkCommandBuffer cmd,Image& image, VkImageLayout from,VkImageLayout to,
             uint32_t level, uint32_t levels) {
    const auto src=syncFor(from), dst=syncFor(to);
    VkImageMemoryBarrier b{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    b.srcAccessMask=src.access;
    b.dstAccessMask=dst.access;
    b.oldLayout=from;
    b.newLayout=to;
    b.srcQueueFamilyIndex=b.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
    b.image=image.handle;
    b.subresourceRange={image.aspect,level,levels,0,image.layers};
    vkCmdPipelineBarrier(cmd,src.stage ? src.stage : VkPipelineStageFlags(VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT),
                         dst.stage ? dst.stage : VkPipelineStageFlags(VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT),
                         0,0,nullptr,0,nullptr,1,&b);
}
void transition(VkCommandBuffer cmd, Image& image,VkImageLayout to) {
    if(image.layout==to) return;
    barrier(cmd,image,image.layout,to,0,image.levels);
    image.layout=to;
}
struct FrameUniforms {
    mat4 clip,lastClip;
    vec4 eyeTime,rightTanX,upTanY,forwardShift;
    vec4 resolution,options,jitter,activeArea,viewportOrigin;
    vec4 uiRect,uiEffects;
    mat4 lightClip;
    vec4 sun;
    std::array<vec4,8> ripples;
    vec4 carHeights,gateOffsets;
    vec4 cylinder;
    vec4 panelRight,panelUp,panelForward;
};
static_assert(sizeof(FrameUniforms)==608);

struct Eye {
    VkDescriptorSet set{};
    Buffer uniform;
    Image ui,history;
    Buffer uiStaging;
    uint64_t uiSerial{};
    int uiWidth=1,uiHeight=1;
};
struct Frame {
    VkCommandBuffer cmd{};
    VkFence ready{};
    VkSemaphore acquired{};
    VkQueryPool timestamps{};
    bool timingReady{};
    double recordMs{};
    uint32_t sceneDraws{};
    std::array<Eye,2> eyes;
};
struct Grid {
    std::vector<vec3> vertices;
    std::vector<uint32_t> indices;
    Grid() {
        constexpr int r=TERRAIN_RADIUS, pitch=2*r+1;
        for(int layer=0;layer<=9;++layer) {
            uint32_t base=vertices.size();
            float spacing=(8.f/r)*float(1<<layer);
            for(int y=-r;y<=r;++y) for(int x=-r;x<=r;++x) {
                vertices.emplace_back(x,y,spacing);
                if(x==r||y==r) continue;
                if(layer && std::max(std::abs(x+.5f),std::abs(y+.5f))<r*.5f) continue;
                uint32_t p=base+(y+r)*pitch+(x+r);
                indices.insert(indices.end(),{p,p+pitch,p+1,p+1,p+pitch,p+pitch+1});
            }
        }
    }
};

float halton(int i,int base) {
    float fraction=1, result=0;
    while(i>0) {
        fraction/=base;
        result+=fraction*float(i%base);
        i/=base;
    }
    return result;
}

#ifndef __ANDROID__
void saveFrame(const std::string& path, void* pixels, VkFormat format,VkExtent2D extent) {
    auto parent=std::filesystem::path(path).parent_path();
    if(!parent.empty()) std::filesystem::create_directories(parent);
    bool bgra=format==VK_FORMAT_B8G8R8A8_SRGB || format==VK_FORMAT_B8G8R8A8_UNORM;
    png_image out{};
    out.version=PNG_IMAGE_VERSION;
    out.width=extent.width;
    out.height=extent.height;
    out.format=bgra ? PNG_FORMAT_BGRA : PNG_FORMAT_RGBA;
    if(!png_image_write_to_file(&out,path.c_str(),false,pixels,0,nullptr))
        throw std::runtime_error("PNG write failed for "+path+" ("+out.message+")");
    std::cout<<"Saved "<<path<<" ("<<extent.width<<"x"<<extent.height<<")\n";
}
#endif
} // namespace

struct Renderer::State {
    SDL_Window* window{};
    StereoDisplay* stereo{};
    const World* world{};
    RenderSettings config;
    VkInstance instance{};
    VkPhysicalDevice gpu{};
    VkPhysicalDeviceProperties properties{};
    VkPhysicalDeviceMemoryProperties memoryInfo{};
    VkDevice device{};
    uint32_t family{};
    VkQueue queue{};
    VkSurfaceKHR surface{};
    VkSwapchainKHR swapchain{};
    VkCommandPool pool{};
    VkDescriptorSetLayout descriptorLayout{};
    VkDescriptorPool descriptors{};
    VkPipelineLayout pipelineLayout{};
    struct Pass { VkFormat color; bool depth{},foveated{},history{}; VkRenderPass handle{}; };
    Pass scenePass() const {
        // On the PICO 4, even an all-ones EXT density map can hang the
        // Adreno 650 in Vespers' geometry pass. Keep the viewport and
        // depth at scene resolution. The atmosphere can still use its map.
        return {sceneFormat,true,config.foveated && !(vespers() && adrenoDensity())};
    }
    Pass airPass() const { return {historyFormat,false,config.foveated}; }
    ShadingRate rate;
    VkExtent2D mapSize{};
    std::vector<Image> maps;
    size_t mapIndex{};
    bool useFoveation{};
    std::vector<Pass> passes;
    VkPipeline shadowPipeline{},solid{},stratus{},ribbons{},ground{},waste{},flora{},glow{},atmosphere{},finishPass{};
    VkPipeline pigmentPass{};
    Image powderLayer{};
    VkExtent2D powderSize{};
    VkSampler comparator{},linear{},repeat{},nearest{},anisotropic{};
    VkExtent2D extent{},sceneSize{},capacity{},shadowExtent{};
    VkOffset2D sceneOrigin{};
    Resolution resolution;
    float allocatedScale{};
    VkFormat outputFormat=sceneFormat;
    bool canCapture=true, hasAnisotropy{}, hasTimings{};
    bool dirty=true, historyValid=false, shadowsDirty=true;
    Timings timings;
    std::array<Frame,framesInFlight> frames{};
    uint32_t eyeCount() const { return stereo ? 2 : 1; }
    uint32_t uniformSize() const { return sizeof(FrameUniforms)*(config.multiview ? 2 : 1); }
    uint64_t timestampMask{};
    std::vector<Image> outputs;
#ifdef WORLDS_MOBILE
    struct MotionTargets {
        std::vector<Image> depth,targets;
    };
    std::array<MotionTargets,2> motion;
    VkPipeline motionPass{};
    VkPipeline reconstruct{};
    Image radiance;
    std::vector<std::array<Image,framesInFlight>> pairs;
#endif
    bool upscale() const {
        return config.temporalUpscale && config.temporal && stereo && stereo->motion.active && !useFoveation;
    }
    std::vector<VkSemaphore> presented;
    Image shadowMap{},color{},depth{};
    Image elevation{},detailMap{},relief{},rockMap{},panelMap{},clouds{},pigments{};
    Buffer solidVertices{},solidIndices{},sparks{},gridVertices{},gridIndices{},readback{};
    uint32_t gridCount{},frameNumber{};
    struct Lens {
        mat4 previous{1};
        float previousArc{};
        vec2 previousArea{1.f};
        vec2 previousOrigin{};
    } lenses[2];
    std::array<vec4,8> ripples{};
    size_t nextRipple{};
    std::vector<Buffer> staging;

    ~State();
    void init();
    void connect();
    void setupFrames();
    void upload();
    void releaseWorld();
    bool flooded() const { return world->environment==Environment::Floodplain; }
    bool meadow() const { return world->environment==Environment::Meadow; }
    bool festival() const { return world->environment==Environment::Festival; }
    bool meridian() const { return world->environment==Environment::Meridian; }
    bool vespers() const { return world->environment==Environment::Vespers; }
    bool terrain() const { return meadow() || vespers(); }
    void resetResolution() {
        // Avoid several slow frames on the first view and at world changes.
        // Keep the full output allocation and the user's adaptive ceiling.
        float initial=0.f;
        if(mobileGraphics && stereo) {
            initial=.625f;
            if(stereo->motion.active)
                initial=vespers() ? .5625f : flooded() ? .78125f : .71875f;
        }
        resolution.reset(config.scale,config.targetHz,initial);
    }
    VkExtent2D scaledExtent(float scale) const {
        auto side=[&](uint32_t n) {
            uint32_t pixels=uint32_t(std::round(n*scale));
            // A partial 2x2 fragment can sample the cleared border on Adreno.
            if(adrenoDensity()) pixels&=~1u;
            return std::max(1u,pixels);
        };
        return {side(extent.width),side(extent.height)};
    }
    bool adrenoDensity() const {
        return rate.format==VK_FORMAT_R8G8_UNORM && properties.vendorID==0x5143;
    }
    VkOffset2D viewportOrigin(VkExtent2D size) const {
        if(!adrenoDensity()) return {};
        return {Foveation::inset(capacity.width,size.width,false),
                Foveation::inset(capacity.height,size.height,true)};
    }
    void updateTargets();
    void uploadMaps(VkCommandBuffer cmd,std::span<const Camera> cameras);
    void releaseTargets();
    void updateSets();
    void updateOverlay(VkCommandBuffer cmd,Eye& frame,const Overlay* overlay);
    void buildPipelines();
    VkRenderPass renderPass(Pass pass);
    void framebuffer(Image& target,VkExtent2D size,Pass pass,Image* extra=nullptr);
    enum class Blend { Opaque, Add, Coverage };
    VkPipeline pipeline(std::span<const uint32_t> vs,std::span<const uint32_t> fs,
                        Pass pass,Blend mode=Blend::Opaque,
                        std::span<const VkVertexInputAttributeDescription> attributes={},uint32_t stride=0);
    uint32_t memoryType(uint32_t available,VkMemoryPropertyFlags wanted);
    Buffer buffer(size_t size,VkBufferUsageFlags usage,bool host=false);
    Image image(VkExtent3D size,VkFormat format,VkImageUsageFlags usage,uint32_t levels=1,bool layered=false);
    void view(Image& image,VkFormat format,VkImageViewType type);
    VkSampler sampler(bool tiled,bool point,bool aniso=false);
    Buffer stage(const void* data,size_t bytes);
    Buffer uploadBuffer(VkCommandBuffer cmd,const void* data,size_t bytes,VkBufferUsageFlags usage);
    Image texture(VkCommandBuffer cmd,const void* data,int w,int h,int d,VkFormat format,bool mip);
    void castShadows(VkCommandBuffer cmd);
    FrameUniforms uniforms(const Camera& camera,float time,const Overlay* overlay,
                           uint32_t eye,const Camera* other,float fade);
    uint32_t renderScene(VkCommandBuffer cmd,std::span<const Camera> cameras,VkDescriptorSet set);
    void readTimings(const Frame& frame,uint32_t queries);
    bool draw(std::span<const Camera> cameras,float time,const std::string& capture,const Overlay* overlay,
              bool pixels=false,std::array<uint32_t,2> indices={},float fade=0.f);
};

void Renderer::State::connect(){
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName=appName;
    app.applicationVersion=VK_MAKE_VERSION(0,1,0);
    app.apiVersion=stereo ? stereo->apiVersion : VK_API_VERSION_1_1;
    VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    info.pApplicationInfo=&app;
#ifndef __ANDROID__
    if(window) {
        info.ppEnabledExtensionNames=SDL_Vulkan_GetInstanceExtensions(&info.enabledExtensionCount);
        if(!info.ppEnabledExtensionNames) throw std::runtime_error(SDL_GetError());
    }
#endif
    const char* validation="VK_LAYER_KHRONOS_validation";
    if(config.validation){
        info.enabledLayerCount=1;
        info.ppEnabledLayerNames=&validation;
    }
    if(stereo) VK_CHECK(stereo->createInstance(info,instance));
    else VK_CHECK(vkCreateInstance(&info,nullptr,&instance));
#ifndef __ANDROID__
    if(window && !SDL_Vulkan_CreateSurface(window,instance,nullptr,&surface))
        throw std::runtime_error(SDL_GetError());
#endif
    uint32_t count=0;
    VK_CHECK(vkEnumeratePhysicalDevices(instance,&count,nullptr));
    std::vector<VkPhysicalDevice> devices(count);
    VK_CHECK(vkEnumeratePhysicalDevices(instance,&count,devices.data()));
    const auto required=stereo ? stereo->physicalDevice(instance) : VK_NULL_HANDLE;
    int best=-1;
    for(auto candidate : devices) {
        if(stereo && candidate!=required) continue;
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(candidate,&p);
        if(p.apiVersion<app.apiVersion) continue;
        VkPhysicalDeviceFeatures features{};
        vkGetPhysicalDeviceFeatures(candidate,&features);
        uint32_t n=0;
        vkGetPhysicalDeviceQueueFamilyProperties(candidate,&n,nullptr);
        std::vector<VkQueueFamilyProperties> families(n);
        vkGetPhysicalDeviceQueueFamilyProperties(candidate,&n,families.data());
        for(uint32_t i=0;i<n;++i) {
            if(!(families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT)) continue;
            VkBool32 present=true;
            if(window) VK_CHECK(vkGetPhysicalDeviceSurfaceSupportKHR(candidate,i,surface,&present));
            if(!present) continue;
            int score=p.deviceType==VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 3 :
                      p.deviceType==VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2 :
                      p.deviceType==VK_PHYSICAL_DEVICE_TYPE_CPU ? 0 : 1;
            if(score>best){
                best=score; family=i; gpu=candidate; properties=p;
                hasAnisotropy=features.samplerAnisotropy;
                uint32_t bits=families[i].timestampValidBits;
                hasTimings=bits>0;
                timestampMask=bits ? UINT64_MAX>>(64-bits) : 0;
            }
        }
    }
    if (!gpu) throw std::runtime_error("No compatible Vulkan graphics queue. Vulkan 1.1 or later is required.");
    std::cout<<"Vulkan | "<<properties.deviceName<<"\n";
    vkGetPhysicalDeviceMemoryProperties(gpu,&memoryInfo);
    float priority=1;
    VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    q.queueCount=1;
    q.queueFamilyIndex=family;
    q.pQueuePriorities=&priority;
    VkPhysicalDeviceFeatures features{};
    features.samplerAnisotropy=hasAnisotropy;
    VkDeviceCreateInfo deviceInfo{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    deviceInfo.queueCreateInfoCount=1;
    deviceInfo.pQueueCreateInfos=&q;
    deviceInfo.pEnabledFeatures=&features;
    VkPhysicalDeviceMultiviewFeatures mv{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MULTIVIEW_FEATURES};
    if(stereo) {
        VkPhysicalDeviceFeatures2 available{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,&mv};
        vkGetPhysicalDeviceFeatures2(gpu,&available);
        config.multiview=config.multiview && mv.multiview;
        const bool requested=config.foveated;
        config.foveated=requested && rate.enable(instance,gpu,deviceInfo);
        useFoveation=config.foveated;
        if(config.multiview) {
            mv.multiviewGeometryShader=mv.multiviewTessellationShader=VK_FALSE;
            mv.pNext=const_cast<void*>(deviceInfo.pNext);
            deviceInfo.pNext=&mv;
        }
        std::cout<<"Stereo | Foveation "<<(!requested ? "off" : !config.foveated ? "unavailable" :
                    rate.format==VK_FORMAT_R8G8_UNORM ? "EXT density map" : "KHR shading rate")
                 <<" | Multiview "<<(!mv.multiview ? "unavailable" : config.multiview ? "on" : "off")
                 <<" | GSR "<<(mobileGraphics && config.gsr ? "on" : "off")<<"\n";
        if(config.foveated) std::cout<<"Stereo | Shading tiles "<<rate.tile.width<<"x"<<rate.tile.height<<"\n";
    } else config.multiview=config.foveated=false;
    const char* swapExtension=VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    if(window) {
        deviceInfo.enabledExtensionCount=1;
        deviceInfo.ppEnabledExtensionNames=&swapExtension;
    }
    if(stereo) VK_CHECK(stereo->createDevice(gpu,deviceInfo,device));
    else VK_CHECK(vkCreateDevice(gpu,&deviceInfo,nullptr,&device));
    vkGetDeviceQueue(device,family,0,&queue);
    if(stereo) {
        stereo->open(instance,gpu,device,family);
        config.width=int(stereo->extent.width);
        config.height=int(stereo->extent.height);
    }
}

uint32_t Renderer::State::memoryType(uint32_t available,VkMemoryPropertyFlags wanted) {
    for(uint32_t i=0; i<memoryInfo.memoryTypeCount;++i)
        if((available&(1u<<i)) && (memoryInfo.memoryTypes[i].propertyFlags&wanted)==wanted) return i;
    throw std::runtime_error("No suitable Vulkan memory type.");
}
Buffer Renderer::State::buffer(size_t size,VkBufferUsageFlags usage,bool host) {
    Buffer b;
    VkBufferCreateInfo info{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    info.size=std::max(size,size_t(4));
    info.usage=usage;
    VK_CHECK(vkCreateBuffer(device,&info,nullptr,&b.handle));
    VkMemoryRequirements req;
    vkGetBufferMemoryRequirements(device,b.handle,&req);
    auto flags=host ? VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT
                    : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    alloc.memoryTypeIndex=memoryType(req.memoryTypeBits,flags);
    alloc.allocationSize=req.size;
    VK_CHECK(vkAllocateMemory(device,&alloc,nullptr,&b.memory));
    VK_CHECK(vkBindBufferMemory(device,b.handle,b.memory,0));
    if(host) VK_CHECK(vkMapMemory(device,b.memory,0,VK_WHOLE_SIZE,0,&b.mapped));
    return b;
}
void Renderer::State::view(Image& img,VkFormat format,VkImageViewType type){
    VkImageViewCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    info.image=img.handle;
    info.format=format;
    info.viewType=type;
    info.subresourceRange={img.aspect,0,img.levels,0,img.layers};
    VK_CHECK(vkCreateImageView(device,&info,nullptr,&img.view));
}
Image Renderer::State::image(VkExtent3D size,VkFormat format,VkImageUsageFlags usage,uint32_t levels,bool layered){
    Image img;
    img.levels=levels;
    if(layered) img.layers=2;
    // Store volumes as independently filtered slices on the mobile GPU.
    if(mobileGraphics && size.depth>1) {
        img.layers=size.depth;
        size.depth=1;
    }
    if(format==depthFormat) img.aspect=VK_IMAGE_ASPECT_DEPTH_BIT;
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.imageType=size.depth>1 ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D;
    ci.format=format;
    ci.extent=size;
    ci.mipLevels=levels;
    ci.arrayLayers=img.layers;
    ci.samples=VK_SAMPLE_COUNT_1_BIT;
    ci.usage=usage;
    VK_CHECK(vkCreateImage(device,&ci,nullptr,&img.handle));
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(device,img.handle,&req);
    VkMemoryAllocateInfo alloc{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    alloc.allocationSize=req.size;
    alloc.memoryTypeIndex=memoryType(req.memoryTypeBits,VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    VK_CHECK(vkAllocateMemory(device,&alloc,nullptr,&img.memory));
    VK_CHECK(vkBindImageMemory(device,img.handle,img.memory,0));
    view(img,format,img.layers>1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY :
                    size.depth>1 ? VK_IMAGE_VIEW_TYPE_3D : VK_IMAGE_VIEW_TYPE_2D);
    if(layered) for(uint32_t eye=0;eye<2;++eye) {
        VkImageViewCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        info.image=img.handle;
        info.format=format;
        info.viewType=VK_IMAGE_VIEW_TYPE_2D;
        info.subresourceRange={img.aspect,0,1,eye,1};
        VK_CHECK(vkCreateImageView(device,&info,nullptr,&img.eyeViews[eye]));
    }
    return img;
}
VkSampler Renderer::State::sampler(bool tile,bool point,bool aniso) {
    VkSamplerCreateInfo ci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    ci.magFilter=ci.minFilter=point ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
    ci.mipmapMode=point ? VK_SAMPLER_MIPMAP_MODE_NEAREST : VK_SAMPLER_MIPMAP_MODE_LINEAR;
    ci.addressModeU=ci.addressModeV=ci.addressModeW=tile ? VK_SAMPLER_ADDRESS_MODE_REPEAT : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    ci.maxLod=VK_LOD_CLAMP_NONE;
    ci.anisotropyEnable=aniso && hasAnisotropy && !mobileGraphics;
    ci.maxAnisotropy=std::min(properties.limits.maxSamplerAnisotropy,4.f);
    VkSampler handle;
    VK_CHECK(vkCreateSampler(device,&ci,nullptr,&handle));
    return handle;
}

void Renderer::State::setupFrames() {
    VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pc.queueFamilyIndex=family;
    pc.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    VK_CHECK(vkCreateCommandPool(device,&pc,nullptr,&pool));
    std::array<VkDescriptorSetLayoutBinding,samplerCount+1> bindings{};
    for(uint32_t i=0;i<bindings.size();++i) {
        auto type=i==0 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        bindings[i]={i,type,1,VK_SHADER_STAGE_VERTEX_BIT|VK_SHADER_STAGE_FRAGMENT_BIT,nullptr};
    }
    VkDescriptorSetLayoutCreateInfo dl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    dl.bindingCount=bindings.size();
    dl.pBindings=bindings.data();
    VK_CHECK(vkCreateDescriptorSetLayout(device,&dl,nullptr,&descriptorLayout));
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount=1;
    pl.pSetLayouts=&descriptorLayout;
    VK_CHECK(vkCreatePipelineLayout(device,&pl,nullptr,&pipelineLayout));
    const uint32_t frameCount=framesInFlight*eyeCount();
    VkDescriptorPoolSize sizes[]={{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,frameCount},
                                 {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,frameCount*samplerCount}};
    VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dp.maxSets=frameCount;
    dp.poolSizeCount=2;
    dp.pPoolSizes=sizes;
    VK_CHECK(vkCreateDescriptorPool(device,&dp,nullptr,&descriptors));
    for(auto& frame:frames) {
        VkCommandBufferAllocateInfo cb{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        cb.commandPool=pool;
        cb.commandBufferCount=1;
        VK_CHECK(vkAllocateCommandBuffers(device,&cb,&frame.cmd));
        VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        fence.flags=VK_FENCE_CREATE_SIGNALED_BIT;
        VK_CHECK(vkCreateFence(device,&fence,nullptr,&frame.ready));
        VkSemaphoreCreateInfo sm{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        VK_CHECK(vkCreateSemaphore(device,&sm,nullptr,&frame.acquired));

        VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        alloc.descriptorPool=descriptors;
        alloc.descriptorSetCount=1;
        alloc.pSetLayouts=&descriptorLayout;
        for(uint32_t e=0;e<eyeCount();++e) {
            auto& eye=frame.eyes[e];
            eye.uniform=buffer(uniformSize(),VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,true);
            eye.ui=image({1,1,1},sceneFormat,VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_SAMPLED_BIT);
            VK_CHECK(vkAllocateDescriptorSets(device,&alloc,&eye.set));
        }
        if(hasTimings) {
            VkQueryPoolCreateInfo qp{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            qp.queryCount=1+3*eyeCount();
            qp.queryType=VK_QUERY_TYPE_TIMESTAMP;
            VK_CHECK(vkCreateQueryPool(device,&qp,nullptr,&frame.timestamps));
        }
    }
    linear=sampler(false,false);
    nearest=sampler(false,true);
    repeat=sampler(true,false);
    anisotropic=sampler(true,false,true);
    VkSamplerCreateInfo ci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    ci.minFilter=ci.magFilter=VK_FILTER_LINEAR;
    ci.compareEnable=VK_TRUE;
    ci.compareOp=VK_COMPARE_OP_GREATER_OR_EQUAL;
    ci.addressModeU=ci.addressModeV=ci.addressModeW=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    VK_CHECK(vkCreateSampler(device,&ci,nullptr,&comparator));
}

Buffer Renderer::State::stage(const void* data,size_t bytes) {
    auto b=buffer(bytes,VK_BUFFER_USAGE_TRANSFER_SRC_BIT,true);
    std::memcpy(b.mapped,data,bytes);
    staging.push_back(b);
    return b;
}
Buffer Renderer::State::uploadBuffer([[maybe_unused]] VkCommandBuffer cmd,const void* data,size_t bytes,VkBufferUsageFlags usage) {
#ifdef __ANDROID__
    // On the headset the CPU and GPU share memory. Avoid an additional
    // full-size staging allocation for each static mesh.
    auto b=buffer(bytes,usage,true);
    if(bytes) std::memcpy(b.mapped,data,bytes);
    vkUnmapMemory(device,b.memory);
    b.mapped=nullptr;
#else
    auto b=buffer(bytes,usage|VK_BUFFER_USAGE_TRANSFER_DST_BIT);
    if(bytes) {
        auto src=stage(data,bytes);
        VkBufferCopy copy{0,0,bytes};
        vkCmdCopyBuffer(cmd,src.handle,b.handle,1,&copy);
    }
#endif
    return b;
}
Image Renderer::State::texture(VkCommandBuffer cmd,const void* data,int w,int h,int d,VkFormat format,bool mip) {
    auto src=stage(data,size_t(w)*h*d*(format==VK_FORMAT_R16_SFLOAT ? 2 : 4));
    uint32_t levels=mip ? std::bit_width(unsigned(std::max(w,h))) : 1;
    auto tex=image({unsigned(w),unsigned(h),unsigned(d)},format,
        VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT|VK_IMAGE_USAGE_SAMPLED_BIT,levels);
    transition(cmd,tex,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy copy{};
    copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,tex.layers};
    copy.imageExtent={unsigned(w),unsigned(h),unsigned(d)/tex.layers};
    vkCmdCopyBufferToImage(cmd,src.handle,tex.handle,tex.layout,1,&copy);
    for(uint32_t i=1;i<levels;++i) {
        barrier(cmd,tex,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,i-1,1);
        VkImageBlit blit{};
        blit.srcSubresource={tex.aspect,i-1,0,1};
        blit.srcOffsets[1]={w,h,1};
        w=std::max(1,w/2); h=std::max(1,h/2);
        blit.dstSubresource={tex.aspect,i,0,1};
        blit.dstOffsets[1]={w,h,1};
        vkCmdBlitImage(cmd, tex.handle,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                      tex.handle,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,1,&blit,VK_FILTER_LINEAR);
        barrier(cmd,tex,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,i-1,1);
    }
    barrier(cmd,tex,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,levels-1,1);
    tex.layout=VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    return tex;
}
void Renderer::State::upload() {
    // The procession extends almost a kilometre across the sunlight.
    // Give that axis extra texels so small objects retain their shadows.
    auto& limits=properties.limits;
    auto width=std::min({limits.maxImageDimension2D,limits.maxFramebufferWidth,
                         limits.maxViewportDimensions[0],vespers()?2*shadowSize:shadowSize});
    if(width!=shadowExtent.width){
        shadowMap.destroy(device);
        shadowExtent={width,shadowSize};
        shadowMap=image({width,shadowSize,1},depthFormat,
                        VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT);
        framebuffer(shadowMap,shadowExtent,{VK_FORMAT_UNDEFINED,true});
    }
    auto seed=world->seed;
    std::future<Texels> patina;
    if(!festival()) patina=std::async(std::launch::async,vespers()?makeStrata:makePanelMap,seed+718);
    auto stone=std::async(std::launch::async,makeRockMap,seed+675);
    auto air=std::async(std::launch::async,makeCloudMap,seed+917,meadow());
    std::future<Texels> cracks;
    if(vespers()) cracks=std::async(std::launch::async,makeFissures,seed+83);
    std::future<PowderField> powder;
    if(festival()) powder=std::async(std::launch::async,makePigments,std::cref(*world));
    VkCommandBuffer cmd=frames[0].cmd;
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    VK_CHECK(vkBeginCommandBuffer(cmd,&begin));
    auto data=[&](auto& vector, VkBufferUsageFlags usage) {
        return uploadBuffer(cmd,vector.data(),vector.size()*sizeof(vector.front()),usage);
    };
    solidVertices=data(world->mesh.vertices,VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    solidIndices=data(world->mesh.indices,VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    sparks=data(world->mesh.sparks,VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    if(!gridCount && terrain()) {
        Grid grid;
        gridCount=uint32_t(grid.indices.size());
        gridVertices=data(grid.vertices,VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
        gridIndices=data(grid.indices,VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    }
    auto map=[&](const Texels& pixels){
        return texture(cmd,pixels.data.data(),pixels.width,pixels.height,pixels.depth,sceneFormat,pixels.depth==1);
    };
    if(terrain()) {
        int size=Terrain::extent;
        // Mobile Vulkan implementations need not filter R32_SFLOAT.
        if constexpr(mobileGraphics) {
            std::vector<uint16_t> half(size_t(size)*size);
            std::transform(world->ground.elevation.begin(),world->ground.elevation.end(),half.begin(),
                           [](float value){ return glm::packHalf1x16(value); });
            elevation=texture(cmd,half.data(),size,size,1,VK_FORMAT_R16_SFLOAT,true);
        } else elevation=texture(cmd,world->ground.elevation.data(),size,size,1,VK_FORMAT_R32_SFLOAT,true);
        relief=map(world->ground.relief);
    }
    if(festival()) {
        detailMap=map(makeBrushMap(seed+37));
        auto field=powder.get();
        pigments=map(field.pigments);
        panelMap=map(field.lighting);
    } else {
        if(vespers()) {
            detailMap=map(makeOilMap(seed+37));
            pigments=map(cracks.get());
        } else detailMap=map(meridian()?makeBrushMap(seed+37):flooded()?makeEtching(seed+37):makeFlowers(seed+37));
        panelMap=map(patina.get());
    }
    {
        auto wind=air.get();
        clouds=texture(cmd,wind.data.data(),wind.width,wind.height,wind.depth,sceneFormat,false);
    }
    rockMap=map(stone.get());

    VkMemoryBarrier uploaded{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
    uploaded.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT;
    uploaded.dstAccessMask=VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT|VK_ACCESS_INDEX_READ_BIT;
    vkCmdPipelineBarrier(cmd,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_VERTEX_INPUT_BIT,
                         0,1,&uploaded,0,nullptr,0,nullptr);
    VK_CHECK(vkEndCommandBuffer(cmd));
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount=1;
    submit.pCommandBuffers=&cmd;
    VK_CHECK(vkQueueSubmit(queue,1,&submit,VK_NULL_HANDLE));
    VK_CHECK(vkQueueWaitIdle(queue));
    for(auto& b : staging) b.destroy(device);
    staging.clear();
}

void Renderer::State::updateSets() {
    // Keep the cost of the volume independent of the scene scale. The two
    // eyes reuse the scratch image in submission order, just like depth.
    if(pigmentPass && !powderLayer.handle) {
        powderSize=scaledExtent(std::min(1.f,128.f/std::max(extent.width,extent.height)));
        powderLayer=image({powderSize.width,powderSize.height,1},historyFormat,
                          VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT);
        framebuffer(powderLayer,powderSize,{historyFormat});
    }
    for(uint32_t i=0;i<frames.size();++i) for(uint32_t e=0;e<eyeCount();++e) {
        auto& eye=frames[i].eyes[e];
        VkDescriptorBufferInfo uniform{eye.uniform.handle,0,uniformSize()};
        std::array<VkDescriptorImageInfo,samplerCount> images{};
        auto add=[&](int binding,Image& img,VkSampler sm) {
            auto view=img.eyeViews[e] ? img.eyeViews[e] : img.view;
            images[binding-1]={sm,view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        };
        // Supply valid textures for unused slots across world switches.
        add(1,terrain() ? elevation : detailMap,repeat);
        add(2,terrain() ? relief : detailMap,repeat);
        add(3,rockMap,anisotropic);
        add(4,panelMap,festival() ? linear : anisotropic);
        add(5,clouds,repeat);
        add(6,color,nearest);
        add(7,depth,nearest);
        add(8,frames[i^1].eyes[e].history,linear);
        add(9,eye.history,linear);
        add(10,eye.ui,stereo ? linear : nearest);
        add(11,shadowMap,comparator);
        add(12,detailMap,meadow() ? linear : repeat);
        add(13,festival() || vespers() ? pigments : clouds,vespers() ? anisotropic : linear);
#ifdef WORLDS_MOBILE
        add(14,pigmentPass ? powderLayer : detailMap,nearest);
        add(15,config.temporalUpscale ? radiance : detailMap,linear);
#endif
        std::array<VkWriteDescriptorSet,samplerCount+1> writes{};
        for(uint32_t b=0;b<writes.size();++b) {
            auto& w=writes[b];
            w.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            w.dstSet=eye.set;
            w.dstBinding=b; w.descriptorCount=1;
            w.descriptorType=b==0 ? VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER : VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            if (b) w.pImageInfo=&images[b-1];
            else w.pBufferInfo=&uniform;
        }
        vkUpdateDescriptorSets(device,writes.size(),writes.data(),0,nullptr);
    }
}

// Vulkan 1.1 render passes work on the original XR2 as well as desktop.
// Layout transitions stay explicit, shared with texture and history uploads.
VkRenderPass Renderer::State::renderPass(Pass pass) {
    const auto format=pass.color;
    const bool useDepth=pass.depth;
    for(const auto& cached:passes)
        if(cached.color==format && cached.depth==useDepth && cached.foveated==pass.foveated &&
           cached.history==pass.history) return cached.handle;
    VkAttachmentDescription attachments[3]{};
    uint32_t count=0;
    auto attachment=[&](VkFormat type,VkImageLayout layout) {
        auto& a=attachments[count];
        a.format=type;
        a.samples=VK_SAMPLE_COUNT_1_BIT;
        a.loadOp=useDepth ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        a.storeOp=VK_ATTACHMENT_STORE_OP_STORE;
        a.stencilLoadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        a.stencilStoreOp=VK_ATTACHMENT_STORE_OP_DONT_CARE;
        a.initialLayout=a.finalLayout=layout;
        return VkAttachmentReference{count++,layout};
    };
    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS;
    VkAttachmentReference rgb[2]{},z{};
    if(format!=VK_FORMAT_UNDEFINED) {
        rgb[0]=attachment(format,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        if(pass.history) rgb[1]=attachment(historyFormat,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        subpass.colorAttachmentCount=pass.history ? 2 : 1;
        subpass.pColorAttachments=rgb;
    }
    if(useDepth) {
        z=attachment(depthFormat,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
        subpass.pDepthStencilAttachment=&z;
    }
    VkRenderPassCreateInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    const uint32_t bothEyes=3;
    VkRenderPassMultiviewCreateInfo multiview{VK_STRUCTURE_TYPE_RENDER_PASS_MULTIVIEW_CREATE_INFO};
    if(config.multiview && useDepth && format==sceneFormat) {
        multiview.subpassCount=multiview.correlationMaskCount=1;
        multiview.pViewMasks=multiview.pCorrelationMasks=&bothEyes;
        info.pNext=&multiview;
    }
    VkRenderPassFragmentDensityMapCreateInfoEXT density{VK_STRUCTURE_TYPE_RENDER_PASS_FRAGMENT_DENSITY_MAP_CREATE_INFO_EXT};
    if(pass.foveated) {
        auto ref=attachment(rate.format,rate.layout);
        attachments[ref.attachment].loadOp=VK_ATTACHMENT_LOAD_OP_LOAD;
        attachments[ref.attachment].storeOp=VK_ATTACHMENT_STORE_OP_DONT_CARE;
        if(rate.format==VK_FORMAT_R8G8_UNORM) {
            density.fragmentDensityMapAttachment=ref;
            density.pNext=info.pNext;
            info.pNext=&density;
        }
    }
    info.attachmentCount=count;
    info.pAttachments=attachments;
    info.subpassCount=1;
    info.pSubpasses=&subpass;
    if(pass.foveated && rate.format==VK_FORMAT_R8_UINT)
        VK_CHECK(rate.createPass(device,info,multiview.subpassCount ? bothEyes : 0,pass.handle));
    else VK_CHECK(vkCreateRenderPass(device,&info,nullptr,&pass.handle));
    passes.push_back(pass);
    return pass.handle;
}

void Renderer::State::framebuffer(Image& target,VkExtent2D size,Pass pass,Image* extra) {
    target.pass=renderPass(pass);
    VkImageView views[]={target.view,extra ? extra->view : VK_NULL_HANDLE,VK_NULL_HANDLE};
    VkFramebufferCreateInfo info{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    info.renderPass=target.pass;
    info.attachmentCount=(extra ? 2 : 1)+pass.foveated;
    info.pAttachments=views;
    info.width=size.width;
    info.height=size.height;
    info.layers=1;
    target.framebuffers.resize(pass.foveated ? maps.size() : 1);
    for(size_t i=0;i<target.framebuffers.size();++i) {
        if(pass.foveated) views[info.attachmentCount-1]=maps[i].view;
        VK_CHECK(vkCreateFramebuffer(device,&info,nullptr,&target.framebuffers[i]));
    }
}

VkPipeline Renderer::State::pipeline(std::span<const uint32_t> vs,std::span<const uint32_t> fs,
                                      Pass pass,Blend mode,
                                      std::span<const VkVertexInputAttributeDescription> attributes,uint32_t stride){
    auto shader=[&](auto code) {
        VkShaderModuleCreateInfo ci{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        ci.codeSize=code.size_bytes();
        ci.pCode=code.data();
        VkShaderModule module;
        VK_CHECK(vkCreateShaderModule(device,&ci,nullptr,&module));
        return module;
    };
    VkPipelineShaderStageCreateInfo stages[]={
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,nullptr,0,VK_SHADER_STAGE_VERTEX_BIT,shader(vs),"main"},
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,nullptr,0,VK_SHADER_STAGE_FRAGMENT_BIT,fs.empty() ? VK_NULL_HANDLE : shader(fs),"main"}
    };
    VkVertexInputBindingDescription binding{0,stride,mode==Blend::Add ? VK_VERTEX_INPUT_RATE_INSTANCE : VK_VERTEX_INPUT_RATE_VERTEX};
    VkPipelineVertexInputStateCreateInfo input{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    if(stride) {
        input.vertexBindingDescriptionCount=1;
        input.pVertexBindingDescriptions=&binding;
        input.vertexAttributeDescriptionCount=attributes.size();
        input.pVertexAttributeDescriptions=attributes.data();
    }
    VkPipelineInputAssemblyStateCreateInfo assembly{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    assembly.topology=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewport{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount=viewport.scissorCount=1;
    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.lineWidth=1.f;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    ds.depthTestEnable=pass.depth;
    ds.depthWriteEnable=pass.depth && mode!=Blend::Add;
    ds.depthCompareOp=VK_COMPARE_OP_GREATER_OR_EQUAL;
    VkPipelineColorBlendAttachmentState blend{};
    blend.colorWriteMask=0xf;
    blend.blendEnable=mode!=Blend::Opaque;
    blend.srcColorBlendFactor=blend.dstColorBlendFactor=VK_BLEND_FACTOR_ONE;
    blend.srcAlphaBlendFactor=blend.dstAlphaBlendFactor=VK_BLEND_FACTOR_ONE;
    if(mode==Blend::Coverage) {
        blend.srcColorBlendFactor=VK_BLEND_FACTOR_SRC_ALPHA;
        blend.dstColorBlendFactor=blend.dstAlphaBlendFactor=VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    }
    VkPipelineColorBlendStateCreateInfo blendInfo{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    VkPipelineColorBlendAttachmentState blends[]={blend,blend};
    blendInfo.attachmentCount=fs.empty() ? 0 : pass.history ? 2 : 1;
    blendInfo.pAttachments=blends;
    VkDynamicState states[]={VK_DYNAMIC_STATE_VIEWPORT,VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamic.dynamicStateCount=2;
    dynamic.pDynamicStates=states;
    VkGraphicsPipelineCreateInfo ci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    ci.renderPass=renderPass(pass);
    VkPipelineFragmentShadingRateStateCreateInfoKHR shading{VK_STRUCTURE_TYPE_PIPELINE_FRAGMENT_SHADING_RATE_STATE_CREATE_INFO_KHR};
    if(pass.foveated && rate.format==VK_FORMAT_R8_UINT) {
        shading.fragmentSize={1,1};
        shading.combinerOps[0]=VK_FRAGMENT_SHADING_RATE_COMBINER_OP_KEEP_KHR;
        shading.combinerOps[1]=VK_FRAGMENT_SHADING_RATE_COMBINER_OP_REPLACE_KHR;
        ci.pNext=&shading;
    }
    ci.layout=pipelineLayout;
    ci.stageCount=fs.empty() ? 1 : 2;
    ci.pStages=stages;
    ci.pVertexInputState=&input;
    ci.pInputAssemblyState=&assembly;
    ci.pViewportState=&viewport;
    ci.pRasterizationState=&raster;
    ci.pMultisampleState=&ms;
    ci.pDepthStencilState=&ds;
    ci.pColorBlendState=&blendInfo;
    ci.pDynamicState=&dynamic;
    VkPipeline result{};
    auto status=vkCreateGraphicsPipelines(device,VK_NULL_HANDLE,1,&ci,nullptr,&result);
    for(auto& stage:stages) vkDestroyShaderModule(device,stage.module,nullptr);
    check(status,"Create render pipeline");
    return result;
}
void Renderer::State::buildPipelines(){
    VkVertexInputAttributeDescription attrs[]={
        {0,0,VK_FORMAT_R32G32B32_SFLOAT,offsetof(Vertex,position)},
        {1,0,VK_FORMAT_R8G8B8A8_SNORM,offsetof(Vertex,normal)},
        {2,0,VK_FORMAT_R32G32_SFLOAT,offsetof(Vertex,uv)},
        {3,0,VK_FORMAT_R8G8B8A8_UNORM,offsetof(Vertex,color)},
        {4,0,VK_FORMAT_R32_UINT,offsetof(Vertex,material)}
    };
    VkVertexInputAttributeDescription gridAttrs[]={{0,0,VK_FORMAT_R32G32B32_SFLOAT,0}};
    VkVertexInputAttributeDescription lightAttrs[]={
        {0,0,VK_FORMAT_R32G32B32A32_SFLOAT,0},{1,0,VK_FORMAT_R32G32B32A32_SFLOAT,16}
    };
    // A non-multiview device must never load a module with the MultiView capability.
#define SCENE_SHADER(name) (config.multiview ? std::span<const uint32_t>(spv::mv_##name) : std::span<const uint32_t>(spv::name))
    if(!shadowPipeline)
        shadowPipeline=pipeline(spv::shadow_vert,{},{VK_FORMAT_UNDEFINED,true},Blend::Opaque,gridAttrs,sizeof(Vertex));
    if(meadow() && !ground) {
        ground=pipeline(SCENE_SHADER(ground_vert),SCENE_SHADER(ground_frag),scenePass(),Blend::Opaque,gridAttrs,sizeof(vec3));
        flora=pipeline(SCENE_SHADER(flora_vert),spv::flora_frag,scenePass());
    }
    glow=pipeline(SCENE_SHADER(glow_vert),spv::glow_frag,scenePass(),Blend::Add,lightAttrs,sizeof(Spark));
    if(vespers()) {
        solid=pipeline(SCENE_SHADER(vespers_vert),SCENE_SHADER(vespers_frag),scenePass(),Blend::Opaque,attrs,sizeof(Vertex));
        waste=pipeline(SCENE_SHADER(waste_vert),SCENE_SHADER(vespers_frag),scenePass(),Blend::Opaque,gridAttrs,sizeof(vec3));
        atmosphere=pipeline(spv::screen_vert,spv::tempest_frag,airPass());
    } else if(meridian()) {
        solid=pipeline(SCENE_SHADER(meridian_vert),SCENE_SHADER(meridian_frag),scenePass(),Blend::Opaque,attrs,sizeof(Vertex));
        // Only the cloudbanks need fragment discard. Let the opaque city
        // use early depth rejection even when flying through the clouds.
        VkVertexInputAttributeDescription skyAttrs[]={attrs[0],attrs[1],attrs[3]};
        stratus=pipeline(SCENE_SHADER(stratus_vert),SCENE_SHADER(stratus_frag),scenePass(),Blend::Opaque,skyAttrs,sizeof(Vertex));
        atmosphere=pipeline(spv::screen_vert,spv::azure_frag,airPass());
    } else if(festival()) {
        solid=pipeline(SCENE_SHADER(festival_vert),SCENE_SHADER(festival_frag),scenePass(),Blend::Opaque,attrs,sizeof(Vertex));
#ifdef WORLDS_MOBILE
        pigmentPass=pipeline(spv::screen_vert,spv::pigment_frag,{historyFormat});
#endif
        atmosphere=pipeline(spv::screen_vert,spv::powder_frag,airPass());
    } else if(flooded()) {
        solid=pipeline(SCENE_SHADER(afterimage_vert),SCENE_SHADER(afterimage_frag),scenePass(),Blend::Opaque,attrs,sizeof(Vertex));
        if(mobileGraphics)
            ribbons=pipeline(SCENE_SHADER(afterimage_vert),SCENE_SHADER(afterimage_frag),scenePass(),Blend::Coverage,attrs,sizeof(Vertex));
        atmosphere=pipeline(spv::screen_vert,spv::floodplain_frag,airPass());
    } else {
        solid=pipeline(SCENE_SHADER(solid_vert),SCENE_SHADER(solid_frag),scenePass(),Blend::Opaque,attrs,sizeof(Vertex));
        atmosphere=pipeline(spv::screen_vert,spv::atmosphere_frag,airPass());
    }
#undef SCENE_SHADER
}

// Static EXT maps can be consumed at command recording time. Upload all
// scales before the first render pass, once the headset has supplied FOVs.
void Renderer::State::uploadMaps(VkCommandBuffer cmd,std::span<const Camera> cameras) {
    Foveation pattern(cameras,float(extent.width)/extent.height);
    bool density=rate.format==VK_FORMAT_R8G8_UNORM;
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    VK_CHECK(vkResetCommandBuffer(cmd,0));
    VK_CHECK(vkBeginCommandBuffer(cmd,&begin));
    const size_t bytes=mapSize.width*mapSize.height*(density ? 2 : 1);
    const size_t stride=(bytes+3)&~size_t(3);
    auto src=buffer(maps.size()*stride,VK_BUFFER_USAGE_TRANSFER_SRC_BIT,true);
    for(size_t i=0;i<maps.size();++i) {
        auto size=scaledExtent(std::min(allocatedScale,.5f+float(i)/32.f));
        auto origin=viewportOrigin(size);
        bool oneBin=adrenoDensity() && Foveation::singleBin(capacity.width,size.width)
                                    && Foveation::singleBin(capacity.height,size.height);
        vec2 offset=vec2(origin.x,origin.y)/vec2(size.width,size.height);
        vec2 tile=vec2(rate.tile.width,rate.tile.height)/vec2(size.width,size.height);
        auto dst=static_cast<uint8_t*>(src.mapped)+i*stride;
        for(uint32_t y=0;y<mapSize.height;++y) for(uint32_t x=0;x<mapSize.width;++x) {
            uint8_t mask=i+1==maps.size() ? 0 : pattern.rate((vec2(x,y)+.5f)*tile-offset,tile*.5f,oneBin);
            if(density) {
                // Adreno 650 groups density texels into large tiles. The
                // intermediate ring would keep most tiles at full rate.
                if(adrenoDensity() && mask) mask=5;
                auto [dx,dy]=Foveation::density(mask);
                *dst++=dx;
                *dst++=dy;
            } else *dst++=mask;
        }
        auto& image=maps[i];
        transition(cmd,image,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy copy{};
        copy.bufferOffset=i*stride;
        copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
        copy.imageExtent={mapSize.width,mapSize.height,1};
        vkCmdCopyBufferToImage(cmd,src.handle,image.handle,image.layout,1,&copy);
        transition(cmd,image,rate.layout);
    }
    VK_CHECK(vkEndCommandBuffer(cmd));
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount=1;
    submit.pCommandBuffers=&cmd;
    VK_CHECK(vkQueueSubmit(queue,1,&submit,VK_NULL_HANDLE));
    VK_CHECK(vkQueueWaitIdle(queue));
    src.destroy(device);
}

void Renderer::State::releaseTargets() {
#ifdef WORLDS_MOBILE
    for(auto& output:pairs) for(auto& target:output) target.destroy(device);
    pairs.clear();
    radiance.destroy(device);
    for(auto& eye:motion) {
        for(auto& target:eye.targets) target.destroy(device);
        for(auto& z:eye.depth) z.destroy(device);
        eye={};
    }
#endif
    for(auto s : presented) vkDestroySemaphore(device,s,nullptr);
    presented.clear();
    for(auto& out:outputs) out.destroy(device);
    outputs.clear();
    color.destroy(device);
    depth.destroy(device);
    powderLayer.destroy(device);
    for(auto& frame:frames) for(auto& eye:frame.eyes) eye.history.destroy(device);
    for(auto& map:maps) map.destroy(device);
    maps.clear();
    readback.destroy(device);
    if(swapchain) vkDestroySwapchainKHR(device,swapchain,nullptr);
    swapchain=VK_NULL_HANDLE;
}
void Renderer::State::updateTargets(){
    VK_CHECK(vkDeviceWaitIdle(device));
    releaseTargets();
    extent={uint32_t(config.width),uint32_t(config.height)};
    VkFormat oldFormat=outputFormat;
    if(window) {
        VkSurfaceCapabilitiesKHR caps;
        VK_CHECK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu,surface,&caps));
        if(caps.currentExtent.width!=UINT32_MAX) extent=caps.currentExtent;
        else {
            extent.width=std::clamp(extent.width,caps.minImageExtent.width,caps.maxImageExtent.width);
            extent.height=std::clamp(extent.height,caps.minImageExtent.height,caps.maxImageExtent.height);
        }
        uint32_t count=0;
        VK_CHECK(vkGetPhysicalDeviceSurfaceFormatsKHR(gpu,surface,&count,nullptr));
        std::vector<VkSurfaceFormatKHR> formats(count);
        VK_CHECK(vkGetPhysicalDeviceSurfaceFormatsKHR(gpu,surface,&count,formats.data()));
        outputFormat=VK_FORMAT_UNDEFINED;
        for(auto preferred : {VK_FORMAT_B8G8R8A8_UNORM,VK_FORMAT_R8G8B8A8_UNORM,
                              VK_FORMAT_B8G8R8A8_SRGB,VK_FORMAT_R8G8B8A8_SRGB}) {
            if(std::any_of(formats.begin(),formats.end(),[&](VkSurfaceFormatKHR format){
                return format.format==preferred && format.colorSpace==VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
            })) {
                outputFormat=preferred;
                break;
            }
        }
        if(outputFormat==VK_FORMAT_UNDEFINED) throw std::runtime_error("No RGBA8 presentation format.");
        // FIFO waits for display refresh. Mailbox can replace queued frames indefinitely.
        VkPresentModeKHR mode=VK_PRESENT_MODE_FIFO_KHR;
        if(config.uncapped) {
            VK_CHECK(vkGetPhysicalDeviceSurfacePresentModesKHR(gpu,surface,&count,nullptr));
            std::vector<VkPresentModeKHR> modes(count);
            VK_CHECK(vkGetPhysicalDeviceSurfacePresentModesKHR(gpu,surface,&count,modes.data()));
            auto supports=[&](auto m){ return std::find(modes.begin(),modes.end(),m)!=modes.end(); };
            if(supports(VK_PRESENT_MODE_IMMEDIATE_KHR)) mode=VK_PRESENT_MODE_IMMEDIATE_KHR;
            else if(supports(VK_PRESENT_MODE_MAILBOX_KHR)) mode=VK_PRESENT_MODE_MAILBOX_KHR;
        }
        VkSwapchainCreateInfoKHR ci{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
        ci.surface=surface;
        ci.minImageCount=std::max(3u,caps.minImageCount);
        if(caps.maxImageCount) ci.minImageCount=std::min(ci.minImageCount,caps.maxImageCount);
        ci.imageFormat=outputFormat;
        ci.imageColorSpace=VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
        ci.imageExtent=extent;
        ci.imageArrayLayers=1;
        ci.imageUsage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
        canCapture=(caps.supportedUsageFlags&VK_IMAGE_USAGE_TRANSFER_SRC_BIT)!=0;
        if(canCapture) ci.imageUsage|=VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        ci.preTransform=caps.currentTransform;
        ci.compositeAlpha=(caps.supportedCompositeAlpha&VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) ?
                           VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR : VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR;
        ci.presentMode=mode;
        ci.clipped=VK_TRUE;
        VK_CHECK(vkCreateSwapchainKHR(device,&ci,nullptr,&swapchain));
        if(!finishPass) {
            std::cout<<"Presentation | "<<(mode==VK_PRESENT_MODE_FIFO_KHR ? "VSync (FIFO)" :
                mode==VK_PRESENT_MODE_MAILBOX_KHR ? "Mailbox" : "Immediate")<<"\n";
        }
        VK_CHECK(vkGetSwapchainImagesKHR(device,swapchain,&count,nullptr));
        std::vector<VkImage> images(count);
        VK_CHECK(vkGetSwapchainImagesKHR(device,swapchain,&count,images.data()));
        outputs.resize(count);
        presented.resize(count);
        VkSemaphoreCreateInfo sm{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        for(uint32_t i=0;i<count;++i) {
            outputs[i].handle=images[i];
            view(outputs[i],outputFormat,VK_IMAGE_VIEW_TYPE_2D);
            VK_CHECK(vkCreateSemaphore(device,&sm,nullptr,&presented[i]));
        }
    } else if(stereo) {
        outputFormat=stereo->format;
        canCapture=false;
        for(const auto& chain:stereo->images) for(auto handle:chain) {
            auto& out=outputs.emplace_back();
            out.handle=handle;
            out.layout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            view(out,outputFormat,VK_IMAGE_VIEW_TYPE_2D);
        }
#ifdef WORLDS_MOBILE
        if(stereo->motion.available()) {
            static_assert(StereoDisplay::Motion::depthFormat==depthFormat);
            Pass pass{StereoDisplay::Motion::vectorFormat,true};
            if(!motionPass) motionPass=pipeline(spv::screen_vert,spv::motion_frag,pass);
            for(size_t e=0;e<motion.size();++e) {
                auto& viewImages=stereo->motion.eyes[e];
                auto& buffers=motion[e];
                for(auto handle:viewImages.depth) {
                    auto& z=buffers.depth.emplace_back();
                    z.handle=handle;
                    z.aspect=VK_IMAGE_ASPECT_DEPTH_BIT;
                    z.layout=VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
                    view(z,depthFormat,VK_IMAGE_VIEW_TYPE_2D);
                }
                for(auto handle:viewImages.vectors) for(auto& z:buffers.depth) {
                    auto& target=buffers.targets.emplace_back();
                    target.handle=handle;
                    target.layout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
                    view(target,pass.color,VK_IMAGE_VIEW_TYPE_2D);
                    framebuffer(target,stereo->motion.extent,pass,&z);
                }
            }
        }
#endif
    } else {
        outputs.push_back(image({extent.width,extent.height,1},sceneFormat,
                                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT));
    }
    if(!finishPass || oldFormat!=outputFormat) {
        vkDestroyPipeline(device,finishPass,nullptr);
        finishPass=pipeline(spv::screen_vert,spv::finish_frag,{outputFormat});
    }
    allocatedScale=stereo && !config.temporalUpscale ? config.scale : std::max(1.f,config.scale);
    capacity=config.temporalUpscale ? extent : scaledExtent(allocatedScale);
    VkExtent3D size={capacity.width,capacity.height,1};
    auto usage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT;
    color=image(size,sceneFormat,usage,1,config.multiview);
    depth=image(size,depthFormat,VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT,1,config.multiview);
    if(config.foveated) {
        mapSize={(capacity.width+rate.tile.width-1)/rate.tile.width,
                 (capacity.height+rate.tile.height-1)/rate.tile.height};
        // The adaptive controller steps in 1/32 increments. Preallocate
        // every map so changing scale never stalls a running frame. One
        // extra full-density map lets a profile switch keep the same passes.
        maps.resize(2+size_t(std::ceil((allocatedScale-.5f)*32.f)));
        for(auto& map:maps)
            map=image({mapSize.width,mapSize.height,1},rate.format,rate.usage|VK_IMAGE_USAGE_TRANSFER_DST_BIT);
    }
    framebuffer(color,capacity,scenePass(),&depth);
    for(auto& frame:frames) for(uint32_t e=0;e<eyeCount();++e) {
        auto& history=frame.eyes[e].history;
        history=image(size,historyFormat,usage);
        framebuffer(history,capacity,airPass());
    }
    for(auto& output:outputs) framebuffer(output,extent,{outputFormat});
#ifdef WORLDS_MOBILE
    if(config.temporalUpscale) {
        // The intermediate scene is consumed before drawing the next
        // eye. The high-resolution history stays separate for each eye.
        radiance=image(size,historyFormat,usage);
        framebuffer(radiance,capacity,airPass());
        Pass pass{outputFormat,false,false,true};
        if(!reconstruct) reconstruct=pipeline(spv::screen_vert,spv::reconstruct_frag,pass);
        pairs.resize(outputs.size());
        for(size_t k=0;k<outputs.size();++k) {
            size_t eye=k<stereo->images[0].size() ? 0 : 1;
            for(uint32_t f=0;f<framesInFlight;++f) {
                auto& target=pairs[k][f];
                target.handle=outputs[k].handle;
                target.layout=VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
                view(target,outputFormat,VK_IMAGE_VIEW_TYPE_2D);
                framebuffer(target,extent,pass,&frames[f].eyes[eye].history);
            }
        }
    }
#endif
    updateSets();
    dirty=false;
    historyValid=false;
}

namespace {
void beginPass(VkCommandBuffer cmd,VkExtent2D size,Image& target,Image* depth=nullptr,
               size_t map=0,VkOffset2D origin={}) {
    auto layout=target.aspect==VK_IMAGE_ASPECT_DEPTH_BIT ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL
                                                        : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    if(target.layout==layout) barrier(cmd,target,layout,layout,0,1);
    else transition(cmd,target,layout);
    if(depth) transition(cmd,*depth,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    // Reversed Z clears to zero, as do the scene color and coverage.
    const VkClearValue clear[2]{};
    VkRenderPassBeginInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    info.renderPass=target.pass;
    info.framebuffer=target.framebuffers[map];
    // On Adreno 650 a nonzero FDM render area origin leaves stale strips
    // in the first tiles. Clear from (0,0) but draw only the active scene.
    info.renderArea.extent={Foveation::renderExtent(size.width,origin.x),
                            Foveation::renderExtent(size.height,origin.y)};
    info.clearValueCount=depth ? 2 : 1;
    info.pClearValues=clear;
    vkCmdBeginRenderPass(cmd,&info,VK_SUBPASS_CONTENTS_INLINE);
    VkViewport viewport{float(origin.x),float(origin.y),float(size.width),float(size.height),0,1};
    vkCmdSetViewport(cmd,0,1,&viewport);
    VkRect2D rect{origin,size};
    vkCmdSetScissor(cmd,0,1,&rect);
}
}
// The sun and architecture are stationary. A depth-only pass once per
// world supplies shadows to both the terrain and structural materials.
void Renderer::State::castShadows(VkCommandBuffer cmd){
    beginPass(cmd,shadowExtent,shadowMap);
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,shadowPipeline);
    VkDeviceSize offset=0;
    vkCmdBindVertexBuffers(cmd,0,1,&solidVertices.handle,&offset);
    vkCmdBindIndexBuffer(cmd,solidIndices.handle,0,VK_INDEX_TYPE_UINT32);
    auto end=world->mesh.shadowIndexCount;
    vkCmdDrawIndexed(cmd,end?end:uint32_t(world->mesh.indices.size()),1,0,0,0);
    vkCmdEndRenderPass(cmd);
    transition(cmd,shadowMap,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}
uint32_t Renderer::State::renderScene(VkCommandBuffer cmd,std::span<const Camera> cameras,VkDescriptorSet set){
    uint32_t draws=0;
    beginPass(cmd,sceneSize,color,&depth,scenePass().foveated ? mapIndex : 0,sceneOrigin);
    // Multiview clears bound state at both boundaries of its subpass.
    vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,pipelineLayout,0,1,&set,0,nullptr);
    VkDeviceSize offset=0;
    if(terrain()) {
        vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,vespers()?waste:ground);
        vkCmdBindVertexBuffers(cmd,0,1,&gridVertices.handle,&offset);
        vkCmdBindIndexBuffer(cmd,gridIndices.handle,0,VK_INDEX_TYPE_UINT32);
        vkCmdDrawIndexed(cmd,gridCount,1,0,0,0);
        ++draws;
    }

    std::array<std::array<vec4,5>,2> planes;
    for(size_t e=0;e<cameras.size();++e) {
        const mat4 m=glm::transpose(cameras[e].projection(float(extent.width)/extent.height));
        planes[e]={m[3]+m[0],m[3]-m[0],m[3]+m[1],m[3]-m[1],m[3]-m[2]};
        for(auto& plane:planes[e]) plane/=glm::length(vec3(plane));
    }
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,solid);
    vkCmdBindVertexBuffers(cmd,0,1,&solidVertices.handle,&offset);
    vkCmdBindIndexBuffer(cmd,solidIndices.handle,0,VK_INDEX_TYPE_UINT32);
    // Keep fine-grained culling, then join contiguous visible ranges with
    // the same material pipeline and reflection instances, in mesh order.
    VkPipeline bound=solid;
    uint32_t first=0,count=0,instances=0,firstInstance=0;
    auto flush=[&] {
        if(!count) return;
        vkCmdDrawIndexed(cmd,count,instances,first,0,firstInstance);
        ++draws;
        count=0;
    };
    for(const auto& batch:world->mesh.batches) {
        // A batch visible to either eye must survive culling. Vespers
        // bends the terrain relative to each eye's own tangent plane.
        auto visible=[&](vec3 position) {
            for(size_t e=0;e<cameras.size();++e) {
                vec3 center=position;
                if(float r=world->cylinderRadius;r>0.f){
                    float x=cameras[e].eye.x;
                    float a=(center.x-x)/r;
                    center.x=x+(r-center.y)*sinf(a);
                    center.y+=2.f*(r-center.y)*square(sinf(a*.5f));
                }
                if(mobileGraphics && batch.mobileRange>0) {
                    vec3 delta=center-cameras[e].eye;
                    if(dot(delta,delta)>square(batch.mobileRange+batch.radius)) continue;
                }
                bool inside=true;
                for(auto& plane:planes[e])
                    if(dot(plane,vec4(center,1))<-(batch.radius+.25f)) { inside=false; break; }
                if(inside) return true;
            }
            return false;
        };
        // The second instance draws the virtual image below the waterline.
        // Real structures occlude it in the same depth buffer.
        bool direct=visible(batch.center);
        bool reflection=flooded() && visible(batch.center*vec3(1,-1,1));
        if(!direct && !reflection) continue;
        auto next=batch.stratus ? stratus : batch.coverage ? ribbons : solid;
        uint32_t copies=direct+reflection,start=direct ? 0 : 1;
        if(next!=bound || first+count!=batch.firstIndex || instances!=copies || firstInstance!=start)
            flush();
        if(next!=bound) {
            vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,next);
            bound=next;
        }
        if(!count) {
            first=batch.firstIndex;
            instances=copies;
            firstInstance=start;
        }
        count+=batch.indexCount;
    }
    flush();
    if(meadow() && std::any_of(cameras.begin(),cameras.end(),[&](const auto& camera) {
        return camera.eye.y-world->ground.height(xz(camera.eye))<42.f;
    })) {
        vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,flora);
        vkCmdDraw(cmd,6,FLOWER_SIDE*FLOWER_SIDE,0,0);
        ++draws;
    }
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,glow);
    vkCmdBindVertexBuffers(cmd,0,1,&sparks.handle,&offset);
    vkCmdDraw(cmd,3,uint32_t(world->mesh.sparks.size()),0,0);
    vkCmdEndRenderPass(cmd);
    transition(cmd,color,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    transition(cmd,depth,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    return draws+1; // glow instances
}

void Renderer::State::updateOverlay(VkCommandBuffer cmd,Eye& frame,const Overlay* overlay){
    if(overlay && frame.uiSerial!=overlay->revision) {
        size_t bytes=overlay->pixels.size()*sizeof(uint32_t);
        if(overlay->width!=frame.uiWidth || overlay->height!=frame.uiHeight || !frame.uiStaging.handle) {
            frame.ui.destroy(device);
            frame.uiStaging.destroy(device);
            frame.uiWidth=overlay->width;
            frame.uiHeight=overlay->height;
            frame.ui=image({uint32_t(overlay->width),uint32_t(overlay->height),1},sceneFormat,
                           VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_SAMPLED_BIT);
            frame.uiStaging=buffer(bytes,VK_BUFFER_USAGE_TRANSFER_SRC_BIT,true);
            VkDescriptorImageInfo ui{stereo ? linear : nearest,frame.ui.view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
            write.dstSet=frame.set;
            write.dstBinding=10;
            write.descriptorCount=1;
            write.descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
            write.pImageInfo=&ui;
            vkUpdateDescriptorSets(device,1,&write,0,nullptr);
        }
        std::memcpy(frame.uiStaging.mapped,overlay->pixels.data(),bytes);
        transition(cmd,frame.ui,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy copy{};
        copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
        copy.imageExtent={uint32_t(overlay->width),uint32_t(overlay->height),1};
        vkCmdCopyBufferToImage(cmd,frame.uiStaging.handle,frame.ui.handle,frame.ui.layout,1,&copy);
        frame.uiSerial=overlay->revision;
    }
    transition(cmd,frame.ui,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

FrameUniforms Renderer::State::uniforms(const Camera& camera,float time,const Overlay* overlay,
                                         uint32_t eye,const Camera* other,float fade) {
    auto& [previous,previousArc,previousArea,previousOrigin]=lenses[eye];
    float aspect=float(extent.width)/extent.height;
    auto tan=camera.tangents(aspect);
    bool linearOutput=stereo || outputFormat==VK_FORMAT_B8G8R8A8_SRGB || outputFormat==VK_FORMAT_R8G8B8A8_SRGB;
    float historyWeight=config.temporal && historyValid ? (mobileGraphics ? .935f : .81f) : 0.f;
    float sharpness=mobileGraphics ? (upscale() ? 2.f : float(config.gsr)) : (config.temporal ? .19f : 0.f);
    vec2 area=vec2(sceneSize.width,sceneSize.height)/vec2(capacity.width,capacity.height);
    vec2 jitter(0.f);
    if(upscale()) {
        // A 16-point lattice visits all 16 strata on each axis. Bit
        // reversal distributes adjacent frames across the source pixel.
        int x=int(halton(int(frameNumber%16),2)*16.f);
        vec2 sample=(vec2(x,(5*x+9)%16)+.5f)/16.f;
        jitter=(sample*2.f-1.f)/vec2(sceneSize.width,sceneSize.height);
    } else if(config.temporal) {
        int f=int(frameNumber%16)+1;
        jitter=vec2(halton(f,2)-.5f,halton(f,3)-.5f)*2.f/vec2(sceneSize.width,sceneSize.height);
        if(mobileGraphics) jitter*=.83f;
    }
    FrameUniforms data{
        camera.projection(aspect),previous,vec4(camera.eye,time),
        vec4(camera.right,tan.x),vec4(camera.up,tan.y),vec4(camera.forward,camera.shift),
        vec4(sceneSize.width,sceneSize.height,extent.width,extent.height),
        vec4(historyWeight,mobileGraphics ? float(useFoveation) : config.grain,sharpness,linearOutput?1.f:0.f),
        vec4(jitter,float(frameNumber%64),camera.shiftX),
        vec4(area,previousArea),
        vec4(sceneOrigin.x,sceneOrigin.y,previousOrigin)
    };
    if(overlay) {
        data.uiRect=vec4(overlay->x,overlay->y,overlay->width,overlay->height);
        data.uiEffects.x=overlay->opacity;
        data.uiEffects.y=overlay->dim;
        if(other) {
            // Project the same floating panel into each eye, even with
            // canted lenses or dissimilar frusta. Offsets are in metres.
            vec3 delta=(camera.eye-other->eye)*.5f;
            auto axis=[&](vec3 v){ v=glm::normalize(v); return vec4(v,dot(v,delta)); };
            data.panelRight=axis(camera.right+other->right);
            data.panelForward=axis(camera.forward+other->forward);
            data.panelUp=axis(cross(vec3(data.panelForward),vec3(data.panelRight)));
        }
    }
    data.uiEffects.z=fade;
    data.uiEffects.w=stereo ? 1.f : 0.f;
    vec3 light=glm::normalize(world->sunDirection);
    data.sun=vec4(light,float(world->environment));
    data.ripples=ripples;
    data.carHeights=camera.carHeights;
    if(float r=world->cylinderRadius;r>0.f) {
        data.cylinder=vec4(r,tau*r,0,0);
        // The current and previous views use different tangent planes.
        // Rotate about the cylinder axis before projecting into history.
        float delta=camera.eye.x-previousArc;
        if(std::abs(delta)>r) data.options.x=0; // chart wrap, axis crossing or teleport
        else if(delta!=0.f) {
            float a=delta/r,c=cosf(a),s=sinf(a),bend=2.f*square(sinf(.5f*a));
            mat4 change(1.f);
            change[0]=vec4(c,s,0,0);
            change[1]=vec4(-s,c,0,0);
            change[3]=vec4(-delta+camera.eye.x*bend+r*s,r*bend-camera.eye.x*s,0,1);
            data.lastClip=previous*change;
        }
        previousArc=camera.eye.x;
    }
    for(size_t i=0;i<world->lifts.size();++i)
        for(int lane=0;lane<2;++lane)
            data.gateOffsets[2*i+lane]=world->lifts[i].gateTravel(camera.carHeights[2*i+lane]);
    vec3 tangent=glm::normalize(cross(light,vec3(0,1,0)));
    vec3 vertical=cross(tangent,light);
    auto plane=[&](vec3 axis,float scale,float bias=0.f) {
        return vec4(axis/scale,bias-dot(axis,world->shadowCenter)/scale);
    };
    vec2 span=vespers()?vec2(478,182):meridian()?vec2(1540,1700):meadow()?vec2(650,610):flooded()?vec2(235,164):vec2(126,91);
    data.lightClip=glm::transpose(mat4(plane(tangent,span.x),plane(vertical,span.y),
                                        plane(light,meridian()?5200.f:2100.f,.5f),vec4(0,0,0,1)));
    previous=data.clip;
    previousArea=area;
    previousOrigin=vec2(sceneOrigin.x,sceneOrigin.y)/vec2(capacity.width,capacity.height);
    return data;
}

void Renderer::State::readTimings(const Frame& frame,uint32_t queries) {
    // The submission fence has already signalled. On Adreno 650, asking
    // the driver to wait again for a missing timestamp can hang forever.
    // Drop that sample without feeding stale data to the adaptive scaler.
    timings={};
    uint64_t stamp[7];
    VkResult result=vkGetQueryPoolResults(device,frame.timestamps,0,queries,sizeof(stamp),
                                          stamp,sizeof(uint64_t),VK_QUERY_RESULT_64_BIT);
    if(result==VK_NOT_READY) return;
    check(result,"Read GPU timestamps");
    auto elapsed=[&](size_t n) {
        return double((stamp[n+1]-stamp[n])&timestampMask)*properties.limits.timestampPeriod*1e-6;
    };
    timings.sceneDraws=frame.sceneDraws;
    timings.recordMs=frame.recordMs;
    for(size_t e=0;e<eyeCount();++e) {
        timings.sceneMs+=elapsed(3*e);
        timings.airMs+=elapsed(3*e+1);
        timings.finishMs+=elapsed(3*e+2);
    }
    resolution.sample(timings.sceneMs+timings.airMs,timings.finishMs);
}

bool Renderer::State::draw(std::span<const Camera> cameras,float time,const std::string& capture,
                           const Overlay* overlay,bool pixels,std::array<uint32_t,2> indices,float fade) {
    if(config.width<=0 || config.height<=0) return false;
    if(dirty) updateTargets();
    uint32_t i=frameNumber%framesInFlight;
    auto& frame=frames[i];
    const uint32_t queries=1+3*eyeCount();
    VK_CHECK(vkWaitForFences(device,1,&frame.ready,true,UINT64_MAX));
    if(hasTimings && frame.timingReady) readTimings(frame,queries);
    sceneSize=scaledExtent(resolution.scale());
    if(config.foveated) {
        if(maps.front().layout==VK_IMAGE_LAYOUT_UNDEFINED) uploadMaps(frame.cmd,cameras);
        sceneOrigin=useFoveation ? viewportOrigin(sceneSize) : VkOffset2D{};
        mapIndex=!useFoveation ? maps.size()-1 : resolution.scale()==allocatedScale ? maps.size()-2 :
                 size_t(std::round((resolution.scale()-.5f)*32.f));
    }
    auto& index=indices[0];
    if(window) {
        auto result=vkAcquireNextImageKHR(device,swapchain,UINT64_MAX,frame.acquired,VK_NULL_HANDLE,&index);
        if(result==VK_ERROR_OUT_OF_DATE_KHR){ dirty=true; return false; }
        if(result!=VK_SUBOPTIMAL_KHR) check(result,"Acquire window image");
    }

    auto start=std::chrono::steady_clock::now();
    auto cmd=frame.cmd;
    VK_CHECK(vkResetFences(device,1,&frame.ready));
    VK_CHECK(vkResetCommandBuffer(cmd,0));
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    VK_CHECK(vkBeginCommandBuffer(cmd,&begin));
    // One submission per stereo pair, with independent temporal state.
    std::array<FrameUniforms,2> data;
    for(uint32_t e=0;e<eyeCount();++e) {
        auto& eye=frame.eyes[e];
        data[e]=uniforms(cameras[e],time,overlay,e,stereo ? &cameras[e^1] : nullptr,fade);
        updateOverlay(cmd,eye,overlay);
        std::memcpy(eye.uniform.mapped,&data[e],sizeof(FrameUniforms));
    }
    if(config.multiview)
        std::memcpy(static_cast<char*>(frame.eyes[0].uniform.mapped)+sizeof(FrameUniforms),&data[1],sizeof(FrameUniforms));
    if(hasTimings) {
        vkCmdResetQueryPool(cmd,frame.timestamps,0,queries);
        vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,frame.timestamps,0);
    }
    auto stamp=[&](uint32_t slot) {
        if(hasTimings) vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,frame.timestamps,slot);
    };
    if(shadowsDirty) {
        vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,pipelineLayout,0,1,&frame.eyes[0].set,0,nullptr);
        castShadows(cmd);
        shadowsDirty=false;
    }
    frame.sceneDraws=0;
    for(uint32_t e=0;e<eyeCount();++e) {
        auto& eye=frame.eyes[e];
        if(!config.multiview) frame.sceneDraws+=renderScene(cmd,cameras.subspan(e,1),eye.set);
        else if(e==0) frame.sceneDraws+=renderScene(cmd,cameras,eye.set);
        stamp(3*e+1);

        vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,pipelineLayout,0,1,&eye.set,0,nullptr);
        auto fullscreen=[&](VkPipeline pipeline,Image& target,VkExtent2D size,Image* z=nullptr) {
            if(pipeline==atmosphere) beginPass(cmd,size,target,nullptr,mapIndex,sceneOrigin);
            else beginPass(cmd,size,target,z);
            vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,pipeline);
            vkCmdDraw(cmd,3,1,0,0);
            vkCmdEndRenderPass(cmd);
        };
        if(pigmentPass) {
            fullscreen(pigmentPass,powderLayer,powderSize);
            transition(cmd,powderLayer,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        }
        transition(cmd,frames[i^1].eyes[e].history,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
#ifdef WORLDS_MOBILE
        if(upscale()) {
            fullscreen(atmosphere,radiance,sceneSize);
            transition(cmd,radiance,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            transition(cmd,eye.history,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
            stamp(3*e+2);
            fullscreen(reconstruct,pairs[indices[e]][i],extent);
            transition(cmd,eye.history,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        } else
#endif
        {
            fullscreen(atmosphere,eye.history,sceneSize);
            transition(cmd,eye.history,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
            stamp(3*e+2);
            fullscreen(finishPass,outputs[indices[e]],extent);
        }
#ifdef WORLDS_MOBILE
        if(stereo && stereo->motion.active) {
            auto& chain=stereo->motion.eyes[e];
            auto& buffers=motion[e];
            size_t pair=chain.vectorIndex*buffers.depth.size()+chain.depthIndex;
            auto& z=buffers.depth.at(chain.depthIndex);
            barrier(cmd,z,z.layout,z.layout,0,1);
            fullscreen(motionPass,buffers.targets.at(pair),stereo->motion.extent,&z);
        }
#endif
        stamp(3*e+3);
    }
    auto& out=outputs[index];
    if((pixels || !capture.empty()) && canCapture){
        if(!readback.handle)
            readback=buffer(size_t(extent.width)*extent.height*4,VK_BUFFER_USAGE_TRANSFER_DST_BIT,true);
        transition(cmd,out,VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        VkBufferImageCopy copy{};
        copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
        copy.imageExtent={extent.width,extent.height,1};
        vkCmdCopyImageToBuffer(cmd,out.handle,out.layout,readback.handle,1,&copy);
    }
    if(window) transition(cmd,out,VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    VK_CHECK(vkEndCommandBuffer(cmd));
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount=1;
    submit.pCommandBuffers=&cmd;
    frame.recordMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
    VkPipelineStageFlags waitStage=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    if(window){
        submit.waitSemaphoreCount=submit.signalSemaphoreCount=1;
        submit.pWaitSemaphores=&frame.acquired;
        submit.pWaitDstStageMask=&waitStage;
        submit.pSignalSemaphores=&presented[index];
    }
    VK_CHECK(vkQueueSubmit(queue,1,&submit,frame.ready));
    frame.timingReady=true;
    historyValid=true;
    ++frameNumber;
    if(window) {
        VkPresentInfoKHR present{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        present.waitSemaphoreCount=1;
        present.pWaitSemaphores=&presented[index];
        present.swapchainCount=1;
        present.pSwapchains=&swapchain;
        present.pImageIndices=&index;
        auto result=vkQueuePresentKHR(queue,&present);
        if(result==VK_ERROR_OUT_OF_DATE_KHR||result==VK_SUBOPTIMAL_KHR) dirty=true;
        else check(result,"Present frame");
    }
    if(pixels || !capture.empty()) {
        if(canCapture) {
            VK_CHECK(vkWaitForFences(device,1,&frame.ready,true,UINT64_MAX));
#ifndef __ANDROID__
            if(!capture.empty()) saveFrame(capture,readback.mapped,outputFormat,extent);
#endif
        } else std::cerr<<"This surface does not support screenshots. Use --capture for an offscreen render.\n";
    }
    return true;
}
void Renderer::State::init() {
    connect();
    config.temporalUpscale=mobileGraphics && config.temporalUpscale && stereo && stereo->motion.available();
    setupFrames();
    upload();
    buildPipelines();
    if(stereo) updateTargets();
}
void Renderer::State::releaseWorld() {
    vkDestroyPipeline(device,solid,nullptr);
    vkDestroyPipeline(device,stratus,nullptr);
    vkDestroyPipeline(device,ribbons,nullptr);
    vkDestroyPipeline(device,waste,nullptr);
    vkDestroyPipeline(device,glow,nullptr);
    vkDestroyPipeline(device,atmosphere,nullptr);
    vkDestroyPipeline(device,pigmentPass,nullptr);
    solid=stratus=ribbons=waste=glow=atmosphere=pigmentPass=VK_NULL_HANDLE;
    powderLayer.destroy(device);
    for(auto* b : {&solidVertices,&solidIndices,&sparks}) b->destroy(device);
    for(auto* img : {&elevation,&detailMap,&relief,&rockMap,&panelMap,&clouds,&pigments}) img->destroy(device);
}
Renderer::State::~State(){
    if(device) {
        vkDeviceWaitIdle(device);
        releaseTargets();
        if(stereo) stereo->close();
        releaseWorld();
        for(auto pipeline : {shadowPipeline,ground,flora,finishPass})
            vkDestroyPipeline(device,pipeline,nullptr);
#ifdef WORLDS_MOBILE
        vkDestroyPipeline(device,motionPass,nullptr);
        vkDestroyPipeline(device,reconstruct,nullptr);
#endif
        for(auto& frame:frames) {
            for(auto& eye:frame.eyes) {
                eye.uniform.destroy(device);
                eye.ui.destroy(device);
                eye.uiStaging.destroy(device);
            }
            vkDestroyFence(device,frame.ready,nullptr);
            vkDestroySemaphore(device,frame.acquired,nullptr);
            vkDestroyQueryPool(device,frame.timestamps,nullptr);
        }
        vkDestroyDescriptorPool(device,descriptors,nullptr);
        vkDestroyPipelineLayout(device,pipelineLayout,nullptr);
        vkDestroyDescriptorSetLayout(device,descriptorLayout,nullptr);
        vkDestroyCommandPool(device,pool,nullptr);
        for(auto sm : {comparator,linear,nearest,repeat,anisotropic}) vkDestroySampler(device,sm,nullptr);
        for(auto& b:staging) b.destroy(device);
        gridVertices.destroy(device);
        gridIndices.destroy(device);
        shadowMap.destroy(device);
        for(auto pass:passes) vkDestroyRenderPass(device,pass.handle,nullptr);
        vkDestroyDevice(device,nullptr);
    }
#ifndef __ANDROID__
    if(surface) SDL_Vulkan_DestroySurface(instance,surface,nullptr);
#endif
    if(instance) vkDestroyInstance(instance,nullptr);
}

Renderer::Renderer(SDL_Window* window,const World& world,RenderSettings settings,StereoDisplay* stereo):state(std::make_unique<State>()){
    if(window && stereo) throw std::logic_error("A renderer can only have one display.");
    state->window=window;
    state->stereo=stereo;
    state->world=&world;
    state->config=settings;
    state->resetResolution();
    state->init();
}
Renderer::~Renderer()=default;
void Renderer::setWorld(const World& world) {
    auto& s=*state;
    VK_CHECK(vkDeviceWaitIdle(s.device));
    s.releaseWorld();
    s.world=&world;
    s.upload();
    s.buildPipelines();
    if(!s.dirty) {
        // Crossing into or out of Vespers can change the scene attachment
        // list. Reuse the images, including all OpenXR swapchain targets.
        if(s.color.pass!=s.renderPass(s.scenePass())) {
            s.color.releaseFramebuffers(s.device);
            s.framebuffer(s.color,s.capacity,s.scenePass(),&s.depth);
        }
        s.updateSets();
    }
    for(auto& frame:s.frames) frame.timingReady=false;
    s.shadowsDirty=true;
    s.historyValid=false;
    s.ripples={};
    s.timings={};
    s.resetResolution();
}
void Renderer::resize(int width,int height,float scale) {
    auto& c=state->config;
    if(c.width==width && c.height==height && c.scale==scale) return;
    if(c.width!=width || c.height!=height || scale>state->allocatedScale) state->dirty=true;
    c.width=width;
    c.height=height;
    c.scale=scale;
    state->resetResolution();
}
void Renderer::resetHistory(){ state->historyValid=false; }
void Renderer::ripple(vec2 position,float time) {
    auto& s=*state;
    s.ripples[s.nextRipple]=vec4(position,time,1);
    s.nextRipple=(s.nextRipple+1)%s.ripples.size();
}
void Renderer::setTarget(float hz){
    if(state->config.targetHz==hz) return;
    state->config.targetHz=hz;
    state->resetResolution();
}
void Renderer::setFoveation(bool enabled) {
    bool use=enabled && state->config.foveated;
    if(use==state->useFoveation) return;
    state->useFoveation=use;
    resetHistory();
}
float Renderer::activeScale() const { return state->resolution.scale(); }
glm::ivec2 Renderer::renderSize() const {
    auto size=state->scaledExtent(activeScale());
    return {int(size.width),int(size.height)};
}
void Renderer::setTemporal(bool enabled){ state->config.temporal=enabled; resetHistory(); }
bool Renderer::draw(const Camera& camera,float time,const std::string& capture,const Overlay* overlay){
    if(state->stereo) throw std::logic_error("A headset requires two views.");
    return state->draw({&camera,1},time,capture,overlay);
}
void Renderer::drawStereo(const std::array<Camera,2>& cameras,const std::array<uint32_t,2>& indices,
                          float time,const Overlay* overlay,float fade){
    if(!state->stereo) throw std::logic_error("A stereo display is required.");
    const auto& chains=state->stereo->images;
    if(indices[0]>=chains[0].size() || indices[1]>=chains[1].size())
        throw std::out_of_range("Invalid stereo image index.");
    state->draw(cameras,time,{},overlay,false,{indices[0],uint32_t(chains[0].size())+indices[1]},fade);
}
std::span<const uint32_t> Renderer::renderPixels(const Camera& camera,float time){
    if(state->window || state->stereo) throw std::logic_error("renderPixels needs an offscreen renderer.");
    if(!state->draw({&camera,1},time,{},nullptr,true)) return {};
    return {static_cast<const uint32_t*>(state->readback.mapped),size_t(state->extent.width)*state->extent.height};
}
Timings Renderer::timings() const { return state->timings; }
std::string Renderer::gpuName() const { return state->properties.deviceName; }
RenderSettings Renderer::settings() const {
    auto active=state->config;
    active.foveated=state->useFoveation;
    active.temporalUpscale=state->upscale();
    return active;
}
void Renderer::finish() { VK_CHECK(vkDeviceWaitIdle(state->device)); }

} // namespace worlds
