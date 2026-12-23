#include "application.hpp"
#include "renderer.hpp"
#include "../shaders/mesh_limits.h"
#include <glm/gtc/packing.hpp>
#include "interface.hpp"
#include "resolution.hpp"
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
constexpr uint32_t shadowVS[] =
#include "shadow.vert.inc"
;
constexpr uint32_t solidVS[] =
#include "solid.vert.inc"
;
constexpr uint32_t solidFS[] =
#include "solid.frag.inc"
;
constexpr uint32_t groundVS[] =
#include "ground.vert.inc"
;
constexpr uint32_t groundFS[] =
#include "ground.frag.inc"
;
constexpr uint32_t floraVS[] =
#include "flora.vert.inc"
;
constexpr uint32_t floraFS[] =
#include "flora.frag.inc"
;
constexpr uint32_t glowVS[] =
#include "glow.vert.inc"
;
constexpr uint32_t glowFS[] =
#include "glow.frag.inc"
;
constexpr uint32_t screenVS[] =
#include "screen.vert.inc"
;
constexpr uint32_t atmosphereFS[] =
#include "atmosphere.frag.inc"
;
constexpr uint32_t afterimageVS[] =
#include "afterimage.vert.inc"
;
constexpr uint32_t afterimageFS[] =
#include "afterimage.frag.inc"
;
constexpr uint32_t floodplainFS[] =
#include "floodplain.frag.inc"
;
constexpr uint32_t festivalVS[] =
#include "festival.vert.inc"
;
constexpr uint32_t festivalFS[] =
#include "festival.frag.inc"
;
constexpr uint32_t powderFS[] =
#include "powder.frag.inc"
;
#ifdef WORLDS_MOBILE
constexpr uint32_t pigmentFS[] =
#include "pigment.frag.inc"
;
#endif
constexpr uint32_t meridianVS[] =
#include "meridian.vert.inc"
;
constexpr uint32_t meridianFS[] =
#include "meridian.frag.inc"
;
constexpr uint32_t azureFS[] =
#include "azure.frag.inc"
;
constexpr uint32_t vespersVS[] =
#include "vespers.vert.inc"
;
constexpr uint32_t vespersFS[] =
#include "vespers.frag.inc"
;
constexpr uint32_t wasteVS[] =
#include "waste.vert.inc"
;
constexpr uint32_t tempestFS[] =
#include "tempest.frag.inc"
;
constexpr uint32_t finishFS[] =
#include "finish.frag.inc"
;
}

constexpr VkFormat sceneFormat=VK_FORMAT_R8G8B8A8_UNORM;
constexpr VkFormat historyFormat=VK_FORMAT_R16G16B16A16_SFLOAT;
constexpr VkFormat depthFormat=VK_FORMAT_D32_SFLOAT;
constexpr uint32_t framesPerEye=2;
constexpr uint32_t samplerCount=mobileGraphics ? 14 : 13;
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
    VkRenderPass pass{}; // shared by all targets with the same attachments
    VkFramebuffer framebuffer{};
    VkDeviceMemory memory{};
    VkImageAspectFlags aspect=VK_IMAGE_ASPECT_COLOR_BIT;
    VkImageLayout layout=VK_IMAGE_LAYOUT_UNDEFINED;
    uint32_t levels=1,layers=1;
    void destroy(VkDevice device) {
        vkDestroyFramebuffer(device,framebuffer,nullptr);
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
    vec4 resolution,options,jitter,activeArea;
    vec4 uiRect,uiEffects;
    mat4 lightClip;
    vec4 sun;
    std::array<vec4,8> ripples;
    vec4 carHeights,gateOffsets;
    vec4 cylinder;
    vec4 panelRight,panelUp,panelForward;
};
static_assert(sizeof(FrameUniforms)==592);

struct Frame {
    VkCommandBuffer cmd{};
    VkFence ready{};
    VkSemaphore acquired{};
    VkDescriptorSet set{};
    VkQueryPool timestamps{};
    bool timingReady{};
    Buffer uniform;
    Image ui,history;
    Buffer uiStaging;
    uint64_t uiSerial{};
    int uiWidth=1,uiHeight=1;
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
    struct Pass { VkFormat color; bool depth; VkRenderPass handle; };
    std::vector<Pass> passes;
    VkPipeline shadowPipeline{},solid{},ground{},waste{},flora{},glow{},atmosphere{},finishPass{};
    VkPipeline pigmentPass{};
    Image powderLayer{};
    VkExtent2D powderSize{};
    VkSampler comparator{},linear{},repeat{},nearest{},anisotropic{};
    VkExtent2D extent{},sceneSize{},capacity{},shadowExtent{};
    Resolution resolution;
    float allocatedScale{};
    VkFormat outputFormat=sceneFormat;
    bool canCapture=true, hasAnisotropy{}, hasTimings{};
    bool dirty=true, historyValid=false, shadowsDirty=true;
    Timings timings;
    std::vector<Frame> frames;
    std::vector<Image> outputs;
    std::vector<VkSemaphore> presented;
    Image shadowMap{},color{},depth{};
    Image elevation{},detailMap{},relief{},rockMap{},panelMap{},clouds{},pigments{};
    Buffer solidVertices{},solidIndices{},sparks{},gridVertices{},gridIndices{},readback{};
    uint32_t gridCount{},frameNumber{};
    struct Lens {
        mat4 previous{1};
        float previousArc{};
        vec2 previousArea{1.f};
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
    VkExtent2D scaledExtent(float scale) const {
        return {std::max(1u,uint32_t(std::round(extent.width*scale))),
                std::max(1u,uint32_t(std::round(extent.height*scale)))};
    }
    void updateTargets();
    void releaseTargets();
    void updateSets();
    void updateOverlay(Frame& frame,const Overlay* overlay);
    void buildPipelines();
    VkRenderPass renderPass(VkFormat format,bool useDepth);
    void framebuffer(Image& target,VkExtent2D size,VkFormat format,Image* z=nullptr);
    VkPipeline pipeline(std::span<const uint32_t> vs,std::span<const uint32_t> fs,
                        VkFormat format,bool useDepth,bool add,
                        std::span<const VkVertexInputAttributeDescription> attributes={},uint32_t stride=0);
    uint32_t memoryType(uint32_t available,VkMemoryPropertyFlags wanted);
    Buffer buffer(size_t size,VkBufferUsageFlags usage,bool host=false);
    Image image(VkExtent3D size,VkFormat format,VkImageUsageFlags usage,uint32_t levels=1);
    void view(Image& image,VkFormat format,VkImageViewType type);
    VkSampler sampler(bool tiled,bool point,bool aniso=false);
    Buffer stage(const void* data,size_t bytes);
    Buffer uploadBuffer(VkCommandBuffer cmd,const void* data,size_t bytes,VkBufferUsageFlags usage);
    Image texture(VkCommandBuffer cmd,const void* data,int w,int h,int d,VkFormat format,bool mip);
    void castShadows(VkCommandBuffer cmd);
    void renderScene(VkCommandBuffer cmd,const Camera& camera);
    bool draw(const Camera& camera,float time,const std::string& capture,const Overlay* overlay,bool pixels=false,
              uint32_t eye=0,uint32_t index=0,const Camera* other=nullptr,float fade=0.f);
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
                hasTimings=families[i].timestampValidBits>0;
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
Image Renderer::State::image(VkExtent3D size,VkFormat format,VkImageUsageFlags usage,uint32_t levels){
    Image img;
    img.levels=levels;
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
    const uint32_t frameCount=framesPerEye*(stereo ? 2 : 1);
    frames.resize(frameCount);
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
        frame.uniform=buffer(sizeof(FrameUniforms),VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,true);
        frame.ui=image({1,1,1},sceneFormat,VK_IMAGE_USAGE_TRANSFER_DST_BIT|VK_IMAGE_USAGE_SAMPLED_BIT);
        VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        alloc.descriptorPool=descriptors;
        alloc.descriptorSetCount=1;
        alloc.pSetLayouts=&descriptorLayout;
        VK_CHECK(vkAllocateDescriptorSets(device,&alloc,&frame.set));
        if(hasTimings) {
            VkQueryPoolCreateInfo qp{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            qp.queryCount=4;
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
        framebuffer(shadowMap,shadowExtent,VK_FORMAT_UNDEFINED);
    }
    auto seed=world->seed;
    std::future<Texels> patina;
    if(!festival()) patina=std::async(std::launch::async,vespers()?makeStrata:makePanelMap,seed+718);
    auto stone=std::async(std::launch::async,makeRockMap,seed+675);
    auto air=std::async(std::launch::async,makeCloudMap,seed+917);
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
    clouds=map(air.get());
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
        framebuffer(powderLayer,powderSize,historyFormat);
    }
    for(uint32_t i=0;i<frames.size();++i) {
        VkDescriptorBufferInfo uniform{frames[i].uniform.handle,0,sizeof(FrameUniforms)};
        std::array<VkDescriptorImageInfo,samplerCount> images{};
        auto add=[&](int binding,Image& img,VkSampler sm) {
            images[binding-1]={sm,img.view,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        };
        // Supply valid textures for unused slots across world switches.
        add(1,terrain() ? elevation : detailMap,repeat);
        add(2,terrain() ? relief : detailMap,repeat);
        add(3,rockMap,anisotropic);
        add(4,panelMap,festival() ? linear : anisotropic);
        add(5,clouds,repeat);
        add(6,color,nearest);
        add(7,depth,nearest);
        add(8,frames[i^1].history,linear);
        add(9,frames[i].history,linear);
        add(10,frames[i].ui,stereo ? linear : nearest);
        add(11,shadowMap,comparator);
        add(12,detailMap,meadow() ? linear : repeat);
        add(13,festival() || vespers() ? pigments : clouds,vespers() ? anisotropic : linear);
        if constexpr(mobileGraphics) add(14,pigmentPass ? powderLayer : detailMap,nearest);
        std::array<VkWriteDescriptorSet,samplerCount+1> writes{};
        for(uint32_t b=0;b<writes.size();++b) {
            auto& w=writes[b];
            w.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            w.dstSet=frames[i].set;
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
VkRenderPass Renderer::State::renderPass(VkFormat format,bool useDepth) {
    for(auto pass:passes)
        if(pass.color==format && pass.depth==useDepth) return pass.handle;
    VkAttachmentDescription attachments[2]{};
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
    VkAttachmentReference rgb{},z{};
    if(format!=VK_FORMAT_UNDEFINED) {
        rgb=attachment(format,VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
        subpass.colorAttachmentCount=1;
        subpass.pColorAttachments=&rgb;
    }
    if(useDepth) {
        z=attachment(depthFormat,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
        subpass.pDepthStencilAttachment=&z;
    }
    VkRenderPassCreateInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    info.attachmentCount=count;
    info.pAttachments=attachments;
    info.subpassCount=1;
    info.pSubpasses=&subpass;
    VkRenderPass handle{};
    VK_CHECK(vkCreateRenderPass(device,&info,nullptr,&handle));
    passes.push_back({format,useDepth,handle});
    return handle;
}

void Renderer::State::framebuffer(Image& target,VkExtent2D size,VkFormat format,Image* z) {
    target.pass=renderPass(format,z || format==VK_FORMAT_UNDEFINED);
    VkImageView views[]={target.view,z ? z->view : VK_NULL_HANDLE};
    VkFramebufferCreateInfo info{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
    info.renderPass=target.pass;
    info.attachmentCount=z ? 2 : 1;
    info.pAttachments=views;
    info.width=size.width;
    info.height=size.height;
    info.layers=1;
    VK_CHECK(vkCreateFramebuffer(device,&info,nullptr,&target.framebuffer));
}

VkPipeline Renderer::State::pipeline(std::span<const uint32_t> vs,std::span<const uint32_t> fs,
                                      VkFormat format,bool useDepth,bool add,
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
    VkVertexInputBindingDescription binding{0,stride,add ? VK_VERTEX_INPUT_RATE_INSTANCE : VK_VERTEX_INPUT_RATE_VERTEX};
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
    ds.depthTestEnable=useDepth;
    ds.depthWriteEnable=useDepth && !add;
    ds.depthCompareOp=VK_COMPARE_OP_GREATER_OR_EQUAL;
    VkPipelineColorBlendAttachmentState blend{};
    blend.colorWriteMask=0xf;
    blend.blendEnable=add;
    blend.srcColorBlendFactor=blend.dstColorBlendFactor=VK_BLEND_FACTOR_ONE;
    blend.srcAlphaBlendFactor=blend.dstAlphaBlendFactor=VK_BLEND_FACTOR_ONE;
    VkPipelineColorBlendStateCreateInfo blendInfo{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blendInfo.attachmentCount=fs.empty() ? 0 : 1;
    blendInfo.pAttachments=&blend;
    VkDynamicState states[]={VK_DYNAMIC_STATE_VIEWPORT,VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamic.dynamicStateCount=2;
    dynamic.pDynamicStates=states;
    VkGraphicsPipelineCreateInfo ci{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    ci.renderPass=renderPass(format,useDepth);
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
    if(!shadowPipeline) {
        shadowPipeline=pipeline(spv::shadowVS,{},VK_FORMAT_UNDEFINED,true,false,gridAttrs,sizeof(Vertex));
        ground=pipeline(spv::groundVS,spv::groundFS,sceneFormat,true,false,gridAttrs,sizeof(vec3));
        glow=pipeline(spv::glowVS,spv::glowFS,sceneFormat,true,true,lightAttrs,sizeof(Spark));
        flora=pipeline(spv::floraVS,spv::floraFS,sceneFormat,true,false);
    }
    if(vespers()) {
        solid=pipeline(spv::vespersVS,spv::vespersFS,sceneFormat,true,false,attrs,sizeof(Vertex));
        waste=pipeline(spv::wasteVS,spv::vespersFS,sceneFormat,true,false,gridAttrs,sizeof(vec3));
        atmosphere=pipeline(spv::screenVS,spv::tempestFS,historyFormat,false,false);
    } else if(meridian()) {
        solid=pipeline(spv::meridianVS,spv::meridianFS,sceneFormat,true,false,attrs,sizeof(Vertex));
        atmosphere=pipeline(spv::screenVS,spv::azureFS,historyFormat,false,false);
    } else if(festival()) {
        solid=pipeline(spv::festivalVS,spv::festivalFS,sceneFormat,true,false,attrs,sizeof(Vertex));
#ifdef WORLDS_MOBILE
        pigmentPass=pipeline(spv::screenVS,spv::pigmentFS,historyFormat,false,false);
#endif
        atmosphere=pipeline(spv::screenVS,spv::powderFS,historyFormat,false,false);
    } else if(flooded()) {
        solid=pipeline(spv::afterimageVS,spv::afterimageFS,sceneFormat,true,false,attrs,sizeof(Vertex));
        atmosphere=pipeline(spv::screenVS,spv::floodplainFS,historyFormat,false,false);
    } else {
        solid=pipeline(spv::solidVS,spv::solidFS,sceneFormat,true,false,attrs,sizeof(Vertex));
        atmosphere=pipeline(spv::screenVS,spv::atmosphereFS,historyFormat,false,false);
    }
}

void Renderer::State::releaseTargets() {
    for(auto s : presented) vkDestroySemaphore(device,s,nullptr);
    presented.clear();
    for(auto& out:outputs) out.destroy(device);
    outputs.clear();
    color.destroy(device);
    depth.destroy(device);
    powderLayer.destroy(device);
    for(auto& frame:frames) frame.history.destroy(device);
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
    } else {
        outputs.push_back(image({extent.width,extent.height,1},sceneFormat,
                                VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT));
    }
    if(!finishPass || oldFormat!=outputFormat) {
        vkDestroyPipeline(device,finishPass,nullptr);
        finishPass=pipeline(spv::screenVS,spv::finishFS,outputFormat,false,false);
    }
    allocatedScale=stereo ? config.scale : std::max(1.f,config.scale);
    capacity=scaledExtent(allocatedScale);
    VkExtent3D size={capacity.width,capacity.height,1};
    auto usage=VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT;
    color=image(size,sceneFormat,usage);
    depth=image(size,depthFormat,VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT);
    framebuffer(color,capacity,sceneFormat,&depth);
    for(auto& frame:frames) {
        frame.history=image(size,historyFormat,usage);
        framebuffer(frame.history,capacity,historyFormat);
    }
    for(auto& output:outputs) framebuffer(output,extent,outputFormat);
    updateSets();
    dirty=false;
    historyValid=false;
}

namespace {
void beginPass(VkCommandBuffer cmd,VkExtent2D size,Image& target,Image* depth=nullptr) {
    auto layout=target.aspect==VK_IMAGE_ASPECT_DEPTH_BIT ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL
                                                        : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    if(target.layout==layout) barrier(cmd,target,layout,layout,0,1);
    else transition(cmd,target,layout);
    if(depth) transition(cmd,*depth,VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
    // Reversed Z clears to zero, as do the scene color and coverage.
    const VkClearValue clear[2]{};
    VkRenderPassBeginInfo info{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    info.renderPass=target.pass;
    info.framebuffer=target.framebuffer;
    info.renderArea.extent=size;
    info.clearValueCount=depth ? 2 : 1;
    info.pClearValues=clear;
    vkCmdBeginRenderPass(cmd,&info,VK_SUBPASS_CONTENTS_INLINE);
    VkViewport viewport{0,0,float(size.width),float(size.height),0,1};
    vkCmdSetViewport(cmd,0,1,&viewport);
    vkCmdSetScissor(cmd,0,1,&info.renderArea);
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
void Renderer::State::renderScene(VkCommandBuffer cmd,const Camera& camera){
    beginPass(cmd,sceneSize,color,&depth);
    VkDeviceSize offset=0;
    if(terrain()) {
        vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,vespers()?waste:ground);
        vkCmdBindVertexBuffers(cmd,0,1,&gridVertices.handle,&offset);
        vkCmdBindIndexBuffer(cmd,gridIndices.handle,0,VK_INDEX_TYPE_UINT32);
        vkCmdDrawIndexed(cmd,gridCount,1,0,0,0);
    }

    const mat4 m=glm::transpose(camera.projection(float(extent.width)/extent.height));
    vec4 planes[]={m[3]+m[0],m[3]-m[0],m[3]+m[1],m[3]-m[1],m[3]-m[2]};
    for(auto& plane:planes) plane/=glm::length(vec3(plane));
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,solid);
    vkCmdBindVertexBuffers(cmd,0,1,&solidVertices.handle,&offset);
    vkCmdBindIndexBuffer(cmd,solidIndices.handle,0,VK_INDEX_TYPE_UINT32);
    for(const auto& batch:world->mesh.batches) {
        auto visible=[&](vec3 center) {
            if(float r=world->cylinderRadius;r>0.f){
                float a=(center.x-camera.eye.x)/r;
                center.x=camera.eye.x+(r-center.y)*sinf(a);
                center.y+=2.f*(r-center.y)*square(sinf(a*.5f));
            }
            for(auto& plane:planes)
                if(dot(plane,vec4(center,1))<-(batch.radius+.25f)) return false;
            return true;
        };
        // The second instance draws the virtual image below the waterline.
        // Real structures occlude it in the same depth buffer.
        bool direct=visible(batch.center);
        bool reflection=flooded() && visible(batch.center*vec3(1,-1,1));
        if(direct || reflection)
            vkCmdDrawIndexed(cmd,batch.indexCount,direct+reflection,batch.firstIndex,0,direct ? 0 : 1);
    }
    if(meadow() && camera.eye.y-world->ground.height(xz(camera.eye))<42.f){
        vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,flora);
        vkCmdDraw(cmd,6,FLOWER_SIDE*FLOWER_SIDE,0,0);
    }
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,glow);
    vkCmdBindVertexBuffers(cmd,0,1,&sparks.handle,&offset);
    vkCmdDraw(cmd,3,uint32_t(world->mesh.sparks.size()),0,0);
    vkCmdEndRenderPass(cmd);
    transition(cmd,color,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    transition(cmd,depth,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

void Renderer::State::updateOverlay(Frame& frame,const Overlay* overlay){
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
        transition(frame.cmd,frame.ui,VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
        VkBufferImageCopy copy{};
        copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
        copy.imageExtent={uint32_t(overlay->width),uint32_t(overlay->height),1};
        vkCmdCopyBufferToImage(frame.cmd,frame.uiStaging.handle,frame.ui.handle,frame.ui.layout,1,&copy);
        frame.uiSerial=overlay->revision;
    }
    transition(frame.cmd,frame.ui,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
}

bool Renderer::State::draw(const Camera& camera,float time,const std::string& capture,const Overlay* overlay,bool pixels,
                           uint32_t eye,uint32_t index,const Camera* other,float fade){
    if(config.width<=0 || config.height<=0) return false;
    if(dirty) updateTargets();
    auto& [previous,previousArc,previousArea]=lenses[eye];
    uint32_t i=eye*framesPerEye+frameNumber%framesPerEye;
    auto& frame=frames[i];
    VK_CHECK(vkWaitForFences(device,1,&frame.ready,true,UINT64_MAX));
    if(hasTimings && frame.timingReady) {
        uint64_t stamp[4];
        VK_CHECK(vkGetQueryPoolResults(device,frame.timestamps,0,4,sizeof(stamp),stamp,sizeof(uint64_t),
                                       VK_QUERY_RESULT_64_BIT|VK_QUERY_RESULT_WAIT_BIT));
        double toMs=double(properties.limits.timestampPeriod)*1e-6;
        if(!eye) timings={};
        timings.sceneMs+=double(stamp[1]-stamp[0])*toMs;
        timings.airMs+=double(stamp[2]-stamp[1])*toMs;
        timings.finishMs+=double(stamp[3]-stamp[2])*toMs;
        if(!stereo) resolution.sample(timings.sceneMs+timings.airMs,timings.finishMs);
    }
    sceneSize=scaledExtent(resolution.scale());
    // Both eyes use the same scale. Apply stereo feedback to the next pair.
    if(eye && hasTimings && frame.timingReady)
        resolution.sample(timings.sceneMs+timings.airMs,timings.finishMs);
    if(window) {
        auto result=vkAcquireNextImageKHR(device,swapchain,UINT64_MAX,frame.acquired,VK_NULL_HANDLE,&index);
        if(result==VK_ERROR_OUT_OF_DATE_KHR){ dirty=true; return false; }
        if(result!=VK_SUBOPTIMAL_KHR) check(result,"Acquire window image");
    }

    auto cmd=frame.cmd;
    VK_CHECK(vkResetFences(device,1,&frame.ready));
    VK_CHECK(vkResetCommandBuffer(cmd,0));
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags=VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    VK_CHECK(vkBeginCommandBuffer(cmd,&begin));
    float aspect=float(extent.width)/extent.height;
    auto tan=camera.tangents(aspect);
    bool linearOutput=stereo || outputFormat==VK_FORMAT_B8G8R8A8_SRGB || outputFormat==VK_FORMAT_R8G8B8A8_SRGB;
    float historyWeight=config.temporal && historyValid ? .81f : 0.f;
    float sharpness=config.temporal ? .19f : 0.f;
    vec2 area=vec2(sceneSize.width,sceneSize.height)/vec2(capacity.width,capacity.height);
    vec2 jitter(0.f);
    if(config.temporal) {
        int f=int(frameNumber%16)+1;
        jitter=vec2(halton(f,2)-.5f,halton(f,3)-.5f)*2.f/vec2(sceneSize.width,sceneSize.height);
    }
    FrameUniforms data{
        camera.projection(aspect),previous,vec4(camera.eye,time),
        vec4(camera.right,tan.x),vec4(camera.up,tan.y),vec4(camera.forward,camera.shift),
        vec4(sceneSize.width,sceneSize.height,extent.width,extent.height),
        vec4(historyWeight,config.grain,sharpness,linearOutput?1.f:0.f),vec4(jitter,float(frameNumber%64),camera.shiftX),
        vec4(area,previousArea)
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
    updateOverlay(frame,overlay);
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
    std::memcpy(frame.uniform.mapped,&data,sizeof(data));
    if(hasTimings) {
        vkCmdResetQueryPool(cmd,frame.timestamps,0,4);
        vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,frame.timestamps,0);
    }
    vkCmdBindDescriptorSets(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,pipelineLayout,0,1,&frame.set,0,nullptr);
    if(shadowsDirty) { castShadows(cmd); shadowsDirty=false; }
    renderScene(cmd,camera);
    if(hasTimings) vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,frame.timestamps,1);
    if(pigmentPass) {
        beginPass(cmd,powderSize,powderLayer);
        vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,pigmentPass);
        vkCmdDraw(cmd,3,1,0,0);
        vkCmdEndRenderPass(cmd);
        transition(cmd,powderLayer,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
    transition(cmd,frames[i^1].history,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    beginPass(cmd,sceneSize,frame.history);
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,atmosphere);
    vkCmdDraw(cmd,3,1,0,0);
    vkCmdEndRenderPass(cmd);
    transition(cmd,frame.history,VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    if(hasTimings) vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,frame.timestamps,2);

    auto& out=outputs[index];
    beginPass(cmd,extent,out);
    vkCmdBindPipeline(cmd,VK_PIPELINE_BIND_POINT_GRAPHICS,finishPass);
    vkCmdDraw(cmd,3,1,0,0);
    vkCmdEndRenderPass(cmd);
    if(hasTimings) vkCmdWriteTimestamp(cmd,VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,frame.timestamps,3);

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
    VkPipelineStageFlags waitStage=VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    if(window){
        submit.waitSemaphoreCount=submit.signalSemaphoreCount=1;
        submit.pWaitSemaphores=&frame.acquired;
        submit.pWaitDstStageMask=&waitStage;
        submit.pSignalSemaphores=&presented[index];
    }
    VK_CHECK(vkQueueSubmit(queue,1,&submit,frame.ready));
    frame.timingReady=true;
    if(!stereo || eye==1) {
        historyValid=true;
        ++frameNumber;
    }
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
    setupFrames();
    upload();
    buildPipelines();
    if(stereo) updateTargets();
}
void Renderer::State::releaseWorld() {
    vkDestroyPipeline(device,solid,nullptr);
    vkDestroyPipeline(device,waste,nullptr);
    vkDestroyPipeline(device,atmosphere,nullptr);
    vkDestroyPipeline(device,pigmentPass,nullptr);
    solid=waste=atmosphere=pigmentPass=VK_NULL_HANDLE;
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
        for(auto pipeline : {shadowPipeline,ground,glow,flora,finishPass})
            vkDestroyPipeline(device,pipeline,nullptr);
        for(auto& frame:frames) {
            frame.uniform.destroy(device);
            frame.ui.destroy(device);
            frame.uiStaging.destroy(device);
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
    state->resolution.reset(settings.scale,settings.targetHz);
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
    if(!s.dirty) s.updateSets();
    for(auto& frame:s.frames) frame.timingReady=false;
    s.shadowsDirty=true;
    s.historyValid=false;
    s.ripples={};
    s.timings={};
    s.resolution.reset(s.config.scale,s.config.targetHz);
}
void Renderer::resize(int width,int height,float scale) {
    auto& c=state->config;
    if(c.width==width && c.height==height && c.scale==scale) return;
    if(c.width!=width || c.height!=height || scale>state->allocatedScale) state->dirty=true;
    c.width=width;
    c.height=height;
    c.scale=scale;
    state->resolution.reset(scale,c.targetHz);
}
void Renderer::resetHistory(){ state->historyValid=false; }
void Renderer::ripple(vec2 position,float time) {
    auto& s=*state;
    s.ripples[s.nextRipple]=vec4(position,time,1);
    s.nextRipple=(s.nextRipple+1)%s.ripples.size();
}
void Renderer::setTarget(float hz){
    state->config.targetHz=hz;
    state->resolution.reset(state->config.scale,hz);
}
float Renderer::activeScale() const { return state->resolution.scale(); }
glm::ivec2 Renderer::renderSize() const {
    auto size=state->scaledExtent(activeScale());
    return {int(size.width),int(size.height)};
}
void Renderer::setTemporal(bool enabled){ state->config.temporal=enabled; resetHistory(); }
bool Renderer::draw(const Camera& camera,float time,const std::string& capture,const Overlay* overlay){
    if(state->stereo) throw std::logic_error("A headset requires two views.");
    return state->draw(camera,time,capture,overlay);
}
void Renderer::drawStereo(const std::array<Camera,2>& cameras,const std::array<uint32_t,2>& indices,
                          float time,const Overlay* overlay,float fade){
    if(!state->stereo) throw std::logic_error("A stereo display is required.");
    const auto& chains=state->stereo->images;
    if(indices[0]>=chains[0].size() || indices[1]>=chains[1].size())
        throw std::out_of_range("Invalid stereo image index.");
    state->draw(cameras[0],time,{},overlay,false,0,indices[0],&cameras[1],fade);
    state->draw(cameras[1],time,{},overlay,false,1,uint32_t(chains[0].size())+indices[1],&cameras[0],fade);
}
std::span<const uint32_t> Renderer::renderPixels(const Camera& camera,float time){
    if(state->window || state->stereo) throw std::logic_error("renderPixels needs an offscreen renderer.");
    if(!state->draw(camera,time,{},nullptr,true)) return {};
    return {static_cast<const uint32_t*>(state->readback.mapped),size_t(state->extent.width)*state->extent.height};
}
Timings Renderer::timings() const { return state->timings; }
std::string Renderer::gpuName() const { return state->properties.deviceName; }
RenderSettings Renderer::settings() const { return state->config; }
void Renderer::finish() { VK_CHECK(vkDeviceWaitIdle(state->device)); }

} // namespace worlds
