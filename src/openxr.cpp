#include "application.hpp"
#include "openxr.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace worlds {
namespace {
constexpr auto stereoType=XR_VIEW_CONFIGURATION_TYPE_PRIMARY_STEREO;
constexpr auto opaque=XR_ENVIRONMENT_BLEND_MODE_OPAQUE;
constexpr auto picoExtension="XR_BD_controller_interaction";
#ifdef __ANDROID__
constexpr auto connectionHelp="Check that the headset OS supports the Khronos Android OpenXR loader.";
#else
constexpr auto connectionHelp="Connect your headset to WiVRn, or start SteamVR as your active OpenXR runtime.";
#endif

// Older runtimes give Vulkan requirements as a space-separated list.
// Keep all string storage alive through vkCreateInstance/vkCreateDevice.
struct Extensions {
    std::vector<std::string> storage;
    std::vector<const char*> names;
    template<class Info>
    void merge(Info& info,const char* required) {
        std::istringstream input(required);
        for(std::string s;input>>s;) storage.push_back(s);
        for(uint32_t i=0;i<info.enabledExtensionCount;++i)
            names.push_back(info.ppEnabledExtensionNames[i]);
        for(auto& s:storage)
            if(std::find(names.begin(),names.end(),s)==names.end()) names.push_back(s.c_str());
        info.enabledExtensionCount=uint32_t(names.size());
        info.ppEnabledExtensionNames=names.data();
    }
};
} // namespace

void OpenXR::check(XrResult result,const char* operation) const {
    if(XR_SUCCEEDED(result)) return;
    if(result==XR_ERROR_RUNTIME_UNAVAILABLE || result==XR_ERROR_FORM_FACTOR_UNAVAILABLE)
        throw std::runtime_error(std::string("OpenXR cannot reach a headset. ")+connectionHelp);
    char message[XR_MAX_RESULT_STRING_SIZE]{};
    if(!instance || XR_FAILED(xrResultToString(instance,result,message)))
        std::snprintf(message,sizeof(message),"error %d",int(result));
    std::string name=operation;
    if(name.starts_with("XR_FN(")) name.erase(0,6);
    name=name.substr(0,name.find_first_of("()"));
    std::string desc="OpenXR "+name+" failed ("+message+").";
    // Once a session has started, a failed swapchain operation can also
    // follow a GPU fault. Loader setup advice is only useful at startup.
    if(!instance || (!session && result==XR_ERROR_RUNTIME_FAILURE))
        desc+=" "+std::string(connectionHelp);
    throw std::runtime_error(desc);
}
#define XR_CHECK(call) check((call),#call)

template<class Fn> Fn OpenXR::function(const char* name) const {
    PFN_xrVoidFunction address{};
    check(xrGetInstanceProcAddr(instance,name,&address),name);
    return reinterpret_cast<Fn>(address);
}
#define XR_FN(name) function<PFN_##name>(#name)

#ifdef __ANDROID__
void OpenXR::initialize(ANativeActivity& activity) {
    // The Android loader needs a VM and context before its first enumeration.
    XrLoaderInitInfoAndroidKHR loader{XR_TYPE_LOADER_INIT_INFO_ANDROID_KHR};
    loader.applicationVM=activity.vm;
    loader.applicationContext=activity.clazz;
    XR_CHECK(XR_FN(xrInitializeLoaderKHR)(reinterpret_cast<const XrLoaderInitInfoBaseHeaderKHR*>(&loader)));
#else
void OpenXR::initialize() {
#endif
    uint32_t count=0;
    XR_CHECK(xrEnumerateInstanceExtensionProperties(nullptr,0,&count,nullptr));
    std::vector<XrExtensionProperties> available(count,{XR_TYPE_EXTENSION_PROPERTIES});
    XR_CHECK(xrEnumerateInstanceExtensionProperties(nullptr,count,&count,available.data()));
    auto has=[&](const char* name) {
        return std::any_of(available.begin(),available.end(),[&](const auto& e){
            return std::strcmp(e.extensionName,name)==0;
        });
    };
    enable2=has(XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME);
    if(!enable2 && !has(XR_KHR_VULKAN_ENABLE_EXTENSION_NAME))
        throw std::runtime_error("This OpenXR runtime has no Vulkan graphics binding.");
    pico=has(picoExtension);
    refreshRate=has(XR_FB_DISPLAY_REFRESH_RATE_EXTENSION_NAME);
    std::vector<const char*> extensions={enable2 ? XR_KHR_VULKAN_ENABLE2_EXTENSION_NAME :
                                                   XR_KHR_VULKAN_ENABLE_EXTENSION_NAME};
    if(pico) extensions.push_back(picoExtension);
    if(refreshRate) extensions.push_back(XR_FB_DISPLAY_REFRESH_RATE_EXTENSION_NAME);
    XrInstanceCreateInfo info{XR_TYPE_INSTANCE_CREATE_INFO};
#ifdef __ANDROID__
    bool synthesize=mobileGraphics && pico && has(XR_EXT_FRAME_SYNTHESIS_EXTENSION_NAME);
    if(synthesize) extensions.push_back(XR_EXT_FRAME_SYNTHESIS_EXTENSION_NAME);
    if(!has(XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME))
        throw std::runtime_error("Missing XR_KHR_android_create_instance.");
    extensions.push_back(XR_KHR_ANDROID_CREATE_INSTANCE_EXTENSION_NAME);
    XrInstanceCreateInfoAndroidKHR androidInfo{XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR};
    androidInfo.applicationVM=activity.vm;
    androidInfo.applicationActivity=activity.clazz;
    info.next=&androidInfo;
#endif
    static_assert(sizeof(appName)<=XR_MAX_APPLICATION_NAME_SIZE);
    std::strcpy(info.applicationInfo.applicationName,appName);
    info.applicationInfo.applicationVersion=1;
    info.applicationInfo.apiVersion=XR_MAKE_VERSION(1,0,0);
    info.enabledExtensionCount=uint32_t(extensions.size());
    info.enabledExtensionNames=extensions.data();
    XR_CHECK(xrCreateInstance(&info,&instance));
    XrInstanceProperties runtime{XR_TYPE_INSTANCE_PROPERTIES};
    XR_CHECK(xrGetInstanceProperties(instance,&runtime));
    std::cout<<"OpenXR | "<<runtime.runtimeName<<" | "<<extensions[0]<<'\n';

    XrSystemGetInfo request{XR_TYPE_SYSTEM_GET_INFO};
    request.formFactor=XR_FORM_FACTOR_HEAD_MOUNTED_DISPLAY;
    XR_CHECK(xrGetSystem(instance,&request,&system));
    XrSystemProperties device{XR_TYPE_SYSTEM_PROPERTIES};
    XR_CHECK(xrGetSystemProperties(instance,system,&device));
    std::cout<<"Headset | "<<device.systemName<<'\n';
    XrGraphicsRequirementsVulkanKHR requirements{XR_TYPE_GRAPHICS_REQUIREMENTS_VULKAN_KHR};
    if(enable2) XR_CHECK(XR_FN(xrGetVulkanGraphicsRequirements2KHR)(instance,system,&requirements));
    else XR_CHECK(XR_FN(xrGetVulkanGraphicsRequirementsKHR)(instance,system,&requirements));
    const auto minimum=requirements.minApiVersionSupported;
    apiVersion=std::max(VK_API_VERSION_1_1,VK_MAKE_API_VERSION(0,XR_VERSION_MAJOR(minimum),XR_VERSION_MINOR(minimum),0));
    if(requirements.maxApiVersionSupported<XR_MAKE_VERSION(1,1,0))
        throw std::runtime_error("The OpenXR runtime must support Vulkan 1.1 or later.");

    XR_CHECK(xrEnumerateEnvironmentBlendModes(instance,system,stereoType,0,&count,nullptr));
    std::vector<XrEnvironmentBlendMode> modes(count);
    XR_CHECK(xrEnumerateEnvironmentBlendModes(instance,system,stereoType,count,&count,modes.data()));
    if(std::find(modes.begin(),modes.end(),opaque)==modes.end())
        throw std::runtime_error("An opaque stereo OpenXR display is required.");
    XR_CHECK(xrEnumerateViewConfigurationViews(instance,system,stereoType,0,&count,nullptr));
    if(count!=2) throw std::runtime_error("Two OpenXR stereo views are required.");
    XrViewConfigurationView views[2]={{XR_TYPE_VIEW_CONFIGURATION_VIEW},{XR_TYPE_VIEW_CONFIGURATION_VIEW}};
#ifdef __ANDROID__
    XrFrameSynthesisConfigViewEXT mv[2]={{XR_TYPE_FRAME_SYNTHESIS_CONFIG_VIEW_EXT},
                                         {XR_TYPE_FRAME_SYNTHESIS_CONFIG_VIEW_EXT}};
    if(synthesize) for(int i=0;i<2;++i) views[i].next=&mv[i];
#endif
    XR_CHECK(xrEnumerateViewConfigurationViews(instance,system,stereoType,2,&count,views));
#ifdef __ANDROID__
    if(synthesize) {
        motion.extent={std::max(mv[0].recommendedMotionVectorImageRectWidth,mv[1].recommendedMotionVectorImageRectWidth),
                       std::max(mv[0].recommendedMotionVectorImageRectHeight,mv[1].recommendedMotionVectorImageRectHeight)};
    }
#endif
    auto& [l,r]=views;
    for(const auto& view:views)
        std::cout<<"OpenXR | Eye recommended "<<view.recommendedImageRectWidth<<"x"<<view.recommendedImageRectHeight
                 <<" | maximum "<<view.maxImageRectWidth<<"x"<<view.maxImageRectHeight<<"\n";
    extent.width=std::min({std::max(l.recommendedImageRectWidth,r.recommendedImageRectWidth),
                           l.maxImageRectWidth,r.maxImageRectWidth});
    extent.height=std::min({std::max(l.recommendedImageRectHeight,r.recommendedImageRectHeight),
                            l.maxImageRectHeight,r.maxImageRectHeight});
#ifdef WORLDS_MOBILE
    // Limit both compositor traffic and per-eye history allocations. Keep
    // the recommended aspect ratio and use the exact runtime FOVs.
    const float ratio=1536.f/float(std::max(extent.width,extent.height));
    if(ratio<1.f) {
        extent.width=std::max(1u,uint32_t(std::round(extent.width*ratio)));
        extent.height=std::max(1u,uint32_t(std::round(extent.height*ratio)));
    }
#endif
    createActions();
}

VkResult OpenXR::createInstance(const VkInstanceCreateInfo& info,VkInstance& vk) {
    if(enable2) {
        XrVulkanInstanceCreateInfoKHR ci{XR_TYPE_VULKAN_INSTANCE_CREATE_INFO_KHR};
        ci.systemId=system;
        ci.pfnGetInstanceProcAddr=vkGetInstanceProcAddr;
        ci.vulkanCreateInfo=&info;
        VkResult result{};
        XR_CHECK(XR_FN(xrCreateVulkanInstanceKHR)(instance,&ci,&vk,&result));
        return result;
    }
    auto query=XR_FN(xrGetVulkanInstanceExtensionsKHR);
    uint32_t size=0;
    XR_CHECK(query(instance,system,0,&size,nullptr));
    std::vector<char> required(size+1);
    XR_CHECK(query(instance,system,size,&size,required.data()));
    auto ci=info;
    Extensions extensions;
    extensions.merge(ci,required.data());
    return vkCreateInstance(&ci,nullptr,&vk);
}

VkPhysicalDevice OpenXR::physicalDevice(VkInstance vk) {
    VkPhysicalDevice physical{};
    if(enable2) {
        XrVulkanGraphicsDeviceGetInfoKHR info{XR_TYPE_VULKAN_GRAPHICS_DEVICE_GET_INFO_KHR};
        info.systemId=system;
        info.vulkanInstance=vk;
        XR_CHECK(XR_FN(xrGetVulkanGraphicsDevice2KHR)(instance,&info,&physical));
    } else XR_CHECK(XR_FN(xrGetVulkanGraphicsDeviceKHR)(instance,system,vk,&physical));
    return physical;
}

VkResult OpenXR::createDevice(VkPhysicalDevice physical,const VkDeviceCreateInfo& info,VkDevice& device) {
    if(enable2) {
        XrVulkanDeviceCreateInfoKHR ci{XR_TYPE_VULKAN_DEVICE_CREATE_INFO_KHR};
        ci.systemId=system;
        ci.pfnGetInstanceProcAddr=vkGetInstanceProcAddr;
        ci.vulkanPhysicalDevice=physical;
        ci.vulkanCreateInfo=&info;
        VkResult result{};
        XR_CHECK(XR_FN(xrCreateVulkanDeviceKHR)(instance,&ci,&device,&result));
        return result;
    }
    auto query=XR_FN(xrGetVulkanDeviceExtensionsKHR);
    uint32_t size=0;
    XR_CHECK(query(instance,system,0,&size,nullptr));
    std::vector<char> required(size+1);
    XR_CHECK(query(instance,system,size,&size,required.data()));
    auto ci=info;
    Extensions extensions;
    extensions.merge(ci,required.data());
    return vkCreateDevice(physical,&ci,nullptr,&device);
}

void OpenXR::open(VkInstance vk,VkPhysicalDevice gpu,VkDevice device,uint32_t family) {
    XrGraphicsBindingVulkanKHR binding{XR_TYPE_GRAPHICS_BINDING_VULKAN_KHR};
    binding.instance=vk;
    binding.physicalDevice=gpu;
    binding.device=device;
    binding.queueFamilyIndex=family;
    binding.queueIndex=0;
    XrSessionCreateInfo info{XR_TYPE_SESSION_CREATE_INFO,&binding};
    info.systemId=system;
    XR_CHECK(xrCreateSession(instance,&info,&session));
    XrSessionActionSetsAttachInfo attach{XR_TYPE_SESSION_ACTION_SETS_ATTACH_INFO};
    attach.countActionSets=1;
    attach.actionSets=&actions;
    XR_CHECK(xrAttachSessionActionSets(session,&attach));
    XrReferenceSpaceCreateInfo reference{XR_TYPE_REFERENCE_SPACE_CREATE_INFO};
    reference.referenceSpaceType=XR_REFERENCE_SPACE_TYPE_LOCAL;
    reference.poseInReferenceSpace.orientation.w=1.f;
    XR_CHECK(xrCreateReferenceSpace(session,&reference,&space));
    createSwapchains();
}

void OpenXR::createSwapchains() {
    uint32_t count=0;
    XR_CHECK(xrEnumerateSwapchainFormats(session,0,&count,nullptr));
    std::vector<int64_t> formats(count);
    XR_CHECK(xrEnumerateSwapchainFormats(session,count,&count,formats.data()));
    auto supports=[&](VkFormat f){ return std::find(formats.begin(),formats.end(),f)!=formats.end(); };
    for(auto candidate:{VK_FORMAT_R8G8B8A8_SRGB,VK_FORMAT_B8G8R8A8_SRGB,
                        VK_FORMAT_R8G8B8A8_UNORM,VK_FORMAT_B8G8R8A8_UNORM}) {
        if(supports(candidate)) {
            format=candidate;
            break;
        }
    }
    if(format==VK_FORMAT_UNDEFINED) throw std::runtime_error("No RGBA8 OpenXR swapchain format.");
    auto create=[&](XrSwapchainSubImage& sub,std::vector<VkImage>& dest,VkExtent2D size,
                    VkFormat fmt,XrSwapchainUsageFlags usage) {
        XrSwapchainCreateInfo info{XR_TYPE_SWAPCHAIN_CREATE_INFO};
        info.usageFlags=usage;
        info.format=fmt;
        info.width=size.width;
        info.height=size.height;
        info.sampleCount=info.faceCount=info.arraySize=info.mipCount=1;
        XR_CHECK(xrCreateSwapchain(session,&info,&sub.swapchain));
        XR_CHECK(xrEnumerateSwapchainImages(sub.swapchain,0,&count,nullptr));
        std::vector<XrSwapchainImageVulkanKHR> buffers(count,{XR_TYPE_SWAPCHAIN_IMAGE_VULKAN_KHR});
        XR_CHECK(xrEnumerateSwapchainImages(sub.swapchain,count,&count,
                 reinterpret_cast<XrSwapchainImageBaseHeader*>(buffers.data())));
        for(auto& buffer:buffers) dest.push_back(buffer.image);
        sub.imageRect.extent={int32_t(size.width),int32_t(size.height)};
    };
    for(size_t eye=0;eye<projections.size();++eye) {
        auto& view=projections[eye];
        view.type=XR_TYPE_COMPOSITION_LAYER_PROJECTION_VIEW;
        create(view.subImage,images[eye],extent,format,XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT);
    }
#ifdef __ANDROID__
    if(!supports(Motion::vectorFormat) || !supports(Motion::depthFormat)) motion.extent={};
    if(motion.available()) try {
        for(size_t eye=0;eye<synthesis.size();++eye) {
            auto& info=synthesis[eye];
            info.type=XR_TYPE_FRAME_SYNTHESIS_INFO_EXT;
            info.layerFlags=XR_FRAME_SYNTHESIS_INFO_REQUEST_RELAXED_FRAME_INTERVAL_BIT_EXT;
            info.motionVectorScale={1,1,1,1};
            info.appSpaceDeltaPose.orientation.w=1;
            info.nearZ=.048f;
            info.farZ=48000.f;
            info.maxDepth=1;
            auto& targets=motion.eyes[eye];
            create(info.motionVectorSubImage,targets.vectors,motion.extent,Motion::vectorFormat,
                   XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT|XR_SWAPCHAIN_USAGE_SAMPLED_BIT);
            create(info.depthSubImage,targets.depth,motion.extent,Motion::depthFormat,
                   XR_SWAPCHAIN_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT|XR_SWAPCHAIN_USAGE_SAMPLED_BIT);
        }
        std::cout<<"OpenXR | Frame synthesis available, "<<motion.extent.width<<"x"<<motion.extent.height
                 <<" depth and motion per eye\n";
    } catch(const std::runtime_error& error) {
        std::cerr<<"OpenXR | Frame synthesis unavailable. "<<error.what()<<"\n";
        motion={};
    }
#endif
    std::cout<<"Stereo | "<<extent.width<<"x"<<extent.height<<" per eye | OpenXR pacing\n";
}

void OpenXR::close() noexcept {
    // All application submissions have completed and VkImageViews have
    // been released by the renderer before the runtime frees the images.
    if(!session) return;
    if(frameBegun) {
        try { endFrame(false); } catch(...) {}
    }
    auto destroy=[](XrSwapchainSubImage& image) {
        if(image.swapchain) xrDestroySwapchain(image.swapchain);
        image={};
    };
    for(size_t i=0;i<projections.size();++i) {
        images[i].clear();
        destroy(projections[i].subImage);
#ifdef __ANDROID__
        destroy(synthesis[i].motionVectorSubImage);
        destroy(synthesis[i].depthSubImage);
#endif
    }
    motion={};
    if(space) xrDestroySpace(space);
    space=XR_NULL_HANDLE;
    xrDestroySession(session);
    session=XR_NULL_HANDLE;
}
OpenXR::~OpenXR() {
    close();
    if(actions) xrDestroyActionSet(actions);
    if(instance) xrDestroyInstance(instance);
}

void OpenXR::createActions() {
    XrActionSetCreateInfo set{XR_TYPE_ACTION_SET_CREATE_INFO};
    std::strcpy(set.actionSetName,"explore");
    std::strcpy(set.localizedActionSetName,"Explore");
    XR_CHECK(xrCreateActionSet(instance,&set,&actions));
    auto action=[&](XrActionType type,const char* name,const char* label) {
        XrActionCreateInfo info{XR_TYPE_ACTION_CREATE_INFO};
        info.actionType=type;
        std::snprintf(info.actionName,sizeof(info.actionName),"%s",name);
        std::snprintf(info.localizedActionName,sizeof(info.localizedActionName),"%s",label);
        XrAction handle{};
        XR_CHECK(xrCreateAction(actions,&info,&handle));
        return handle;
    };
    input.move=action(XR_ACTION_TYPE_VECTOR2F_INPUT,"move","Move");
    input.turn=action(XR_ACTION_TYPE_VECTOR2F_INPUT,"turn","Turn and change altitude");
    input.slow=action(XR_ACTION_TYPE_FLOAT_INPUT,"slow","Move slowly");
    input.boost=action(XR_ACTION_TYPE_FLOAT_INPUT,"boost","Boost");
    input.use=action(XR_ACTION_TYPE_BOOLEAN_INPUT,"use","Jump or operate lift");
    input.fly=action(XR_ACTION_TYPE_BOOLEAN_INPUT,"fly","Toggle flight");
    input.view=action(XR_ACTION_TYPE_BOOLEAN_INPUT,"view","Next viewpoint");
    input.world=action(XR_ACTION_TYPE_BOOLEAN_INPUT,"world","Next world");
    input.guide=action(XR_ACTION_TYPE_BOOLEAN_INPUT,"guide","Pause and show controls");
    input.center=action(XR_ACTION_TYPE_BOOLEAN_INPUT,"center","Recenter");
    input.slower=action(XR_ACTION_TYPE_BOOLEAN_INPUT,"slower","Lower flight speed");
    input.faster=action(XR_ACTION_TYPE_BOOLEAN_INPUT,"faster","Raise flight speed");

    auto path=[&](const std::string& name){
        XrPath id{};
        XR_CHECK(xrStringToPath(instance,name.c_str(),&id));
        return id;
    };
    auto left=[&](XrAction a,const char* control){
        return XrActionSuggestedBinding{a,path(std::string("/user/hand/left/input/")+control)};
    };
    auto right=[&](XrAction a,const char* control){
        return XrActionSuggestedBinding{a,path(std::string("/user/hand/right/input/")+control)};
    };
    using Bindings=std::vector<XrActionSuggestedBinding>;
    auto suggest=[&](const char* profile,const Bindings& bindings){
        XrInteractionProfileSuggestedBinding info{XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING};
        info.interactionProfile=path(std::string("/interaction_profiles/")+profile);
        info.countSuggestedBindings=uint32_t(bindings.size());
        info.suggestedBindings=bindings.data();
        auto result=xrSuggestInteractionProfileBindings(instance,&info);
        if(result==XR_ERROR_PATH_UNSUPPORTED) return;
        check(result,profile);
    };
    const Bindings sticks={
        left(input.move,"thumbstick"),right(input.turn,"thumbstick"),
        left(input.slow,"trigger/value"),right(input.boost,"trigger/value"),
        left(input.guide,"thumbstick/click"),right(input.center,"thumbstick/click")
    };
    auto touch=sticks;
    touch.insert(touch.end(),{
        right(input.use,"a/click"),right(input.fly,"b/click"),
        left(input.view,"x/click"),left(input.world,"y/click"),
        left(input.slower,"squeeze/value"),right(input.faster,"squeeze/value")
    });
    suggest("oculus/touch_controller",touch);
    if(pico) suggest("bytedance/pico4_controller",touch);
    auto index=sticks;
    index.insert(index.end(),{
        right(input.use,"a/click"),right(input.fly,"b/click"),
        left(input.view,"a/click"),left(input.world,"b/click"),
        left(input.slower,"squeeze/force"),right(input.faster,"squeeze/force")
    });
    suggest("valve/index_controller",index);
    auto wmr=sticks;
    wmr.insert(wmr.end(),{
        right(input.use,"trackpad/click"),right(input.fly,"menu/click"),
        left(input.view,"trackpad/click"),left(input.world,"menu/click"),
        left(input.slower,"squeeze/click"),right(input.faster,"squeeze/click")
    });
    suggest("microsoft/motion_controller",wmr);
    suggest("khr/simple_controller",{left(input.view,"select/click"),right(input.world,"select/click"),
                                    left(input.guide,"menu/click"),right(input.center,"menu/click")});
}

void OpenXR::updateProfile() {
    for(auto hand:{"/user/hand/left","/user/hand/right"}) {
        XrPath user{};
        XR_CHECK(xrStringToPath(instance,hand,&user));
        XrInteractionProfileState current{XR_TYPE_INTERACTION_PROFILE_STATE};
        XR_CHECK(xrGetCurrentInteractionProfile(session,user,&current));
        if(current.interactionProfile==XR_NULL_PATH) continue;
        char path[XR_MAX_PATH_LENGTH];
        uint32_t size=0;
        XR_CHECK(xrPathToString(instance,current.interactionProfile,sizeof(path),&size,path));
        std::string_view profile(path);
        if(profile.ends_with("/index_controller")) layout=ControllerLayout::Index;
        else if(profile.ends_with("/motion_controller")) layout=ControllerLayout::Motion;
        else if(profile.ends_with("/simple_controller")) layout=ControllerLayout::Simple;
        else layout=ControllerLayout::Touch;
        std::cout<<"Input | "<<path<<'\n';
        return;
    }
}

ControllerState OpenXR::readActions() {
    XrActiveActionSet active{actions,XR_NULL_PATH};
    XrActionsSyncInfo sync{XR_TYPE_ACTIONS_SYNC_INFO};
    sync.countActiveActionSets=1;
    sync.activeActionSets=&active;
    auto result=xrSyncActions(session,&sync);
    if(result==XR_SESSION_NOT_FOCUSED) return {};
    check(result,"xrSyncActions");
    XrActionStateGetInfo get{XR_TYPE_ACTION_STATE_GET_INFO};
    auto stick=[&](XrAction a) {
        get.action=a;
        XrActionStateVector2f value{XR_TYPE_ACTION_STATE_VECTOR2F};
        XR_CHECK(xrGetActionStateVector2f(session,&get,&value));
        return value.isActive ? vec2(value.currentState.x,value.currentState.y) : vec2(0);
    };
    auto trigger=[&](XrAction a) {
        get.action=a;
        XrActionStateFloat value{XR_TYPE_ACTION_STATE_FLOAT};
        XR_CHECK(xrGetActionStateFloat(session,&get,&value));
        return value.isActive ? value.currentState : 0.f;
    };
    auto pressed=[&](XrAction a) {
        get.action=a;
        XrActionStateBoolean value{XR_TYPE_ACTION_STATE_BOOLEAN};
        XR_CHECK(xrGetActionStateBoolean(session,&get,&value));
        return value.isActive && value.currentState;
    };
    return {stick(input.move),stick(input.turn),trigger(input.slow),trigger(input.boost),
            pressed(input.use),pressed(input.fly),pressed(input.view),pressed(input.world),
            pressed(input.guide),pressed(input.center),pressed(input.slower),pressed(input.faster)};
}

OpenXR::Status OpenXR::poll(bool quit) {
    for(;;) {
        XrEventDataBuffer event{XR_TYPE_EVENT_DATA_BUFFER};
        auto result=xrPollEvent(instance,&event);
        if(result==XR_EVENT_UNAVAILABLE) break;
        check(result,"xrPollEvent");
        if(event.type==XR_TYPE_EVENT_DATA_INSTANCE_LOSS_PENDING) return Status::Exit;
        if(event.type==XR_TYPE_EVENT_DATA_INTERACTION_PROFILE_CHANGED && running) updateProfile();
        if(event.type==XR_TYPE_EVENT_DATA_DISPLAY_REFRESH_RATE_CHANGED_FB)
            displayHz=reinterpret_cast<const XrEventDataDisplayRefreshRateChangedFB&>(event).toDisplayRefreshRate;
        if(event.type==XR_TYPE_EVENT_DATA_REFERENCE_SPACE_CHANGE_PENDING) {
            const auto& change=reinterpret_cast<const XrEventDataReferenceSpaceChangePending&>(event);
            if(change.referenceSpaceType==XR_REFERENCE_SPACE_TYPE_LOCAL) spaceChange=change.changeTime;
        }
        if(event.type!=XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) continue;
        state=reinterpret_cast<const XrEventDataSessionStateChanged&>(event).state;
        switch(state) {
        case XR_SESSION_STATE_READY: {
            XrSessionBeginInfo begin{XR_TYPE_SESSION_BEGIN_INFO};
            begin.primaryViewConfigurationType=stereoType;
            XR_CHECK(xrBeginSession(session,&begin));
            running=true;
            // A compositor can give the application half-rate predictions
            // under load. Prefer the actual display rate for GPU budgeting.
            if(refreshRate) {
                if(XR_FAILED(XR_FN(xrGetDisplayRefreshRateFB)(session,&displayHz))) displayHz=0.f;
                auto enumerate=XR_FN(xrEnumerateDisplayRefreshRatesFB);
                uint32_t count=0;
                if(XR_SUCCEEDED(enumerate(session,0,&count,nullptr)) && count) {
                    std::vector<float> rates(count);
                    if(XR_SUCCEEDED(enumerate(session,count,&count,rates.data()))) {
                        std::cout<<"OpenXR | Refresh rates";
                        for(float hz:rates) std::cout<<" "<<hz;
                        std::cout<<" Hz | current "<<displayHz<<" Hz\n";
                    }
                }
            }
            break;
        }
        case XR_SESSION_STATE_STOPPING:
            XR_CHECK(xrEndSession(session));
            running=false;
            break;
        case XR_SESSION_STATE_EXITING:
        case XR_SESSION_STATE_LOSS_PENDING:
            return Status::Exit;
        default: break;
        }
    }
    if(quit && !running) return Status::Exit;
    if(quit && !exitRequested) {
        XR_CHECK(xrRequestExitSession(session));
        exitRequested=true;
        // Check for STOPPING before beginning any more frames. Some
        // compositors queue the entire exit sequence synchronously.
        return Status::Idle;
    }
    return running ? Status::Running : Status::Idle;
}

OpenXR::Frame OpenXR::beginFrame() {
    XrFrameState prediction{XR_TYPE_FRAME_STATE};
    XrFrameWaitInfo wait{XR_TYPE_FRAME_WAIT_INFO};
    XR_CHECK(xrWaitFrame(session,&wait,&prediction));
    XrFrameBeginInfo begin{XR_TYPE_FRAME_BEGIN_INFO};
    XR_CHECK(xrBeginFrame(session,&begin));
    frameBegun=true;
    displayTime=prediction.predictedDisplayTime;
    Frame frame{};
    frame.predicted=displayTime;
    frame.interval=prediction.predictedDisplayPeriod;
    frame.displayHz=displayHz;
    if(!prediction.shouldRender || exitRequested) return frame;

    XrViewLocateInfo locate{XR_TYPE_VIEW_LOCATE_INFO};
    locate.viewConfigurationType=stereoType;
    locate.displayTime=displayTime;
    locate.space=space;
    XrViewState validity{XR_TYPE_VIEW_STATE};
    XrView views[2]={{XR_TYPE_VIEW},{XR_TYPE_VIEW}};
    uint32_t count=0;
    XR_CHECK(xrLocateViews(session,&locate,&validity,2,&count,views));
    constexpr auto valid=XR_VIEW_STATE_ORIENTATION_VALID_BIT|XR_VIEW_STATE_POSITION_VALID_BIT;
    if(count!=2 || (validity.viewStateFlags&valid)!=valid) return frame;
    frame.render=true;
    frame.layout=layout;
    if(spaceChange && displayTime>=spaceChange) {
        frame.rebase=true;
        spaceChange=0;
    }
    for(size_t eye=0;eye<projections.size();++eye) {
        // Submit the exact poses that the compositor predicted in LOCAL
        // space. The world transform is applied only to the game cameras.
        auto& view=views[eye];
        projections[eye].pose=view.pose;
        projections[eye].fov=view.fov;
        auto& p=view.pose.position;
        auto& q=view.pose.orientation;
        auto& f=view.fov;
        frame.views[eye]={{p.x,p.y,p.z},{q.w,q.x,q.y,q.z},
                          {f.angleLeft,f.angleRight,f.angleDown,f.angleUp}};
    }
    frame.focused=state==XR_SESSION_STATE_FOCUSED;
    if(frame.focused) frame.controls=readActions();
    return frame;
}

std::array<uint32_t,2> OpenXR::acquire([[maybe_unused]] vec3 locomotion,[[maybe_unused]] bool flipMotionY) {
    std::array<uint32_t,2> indices{};
    XrSwapchainImageAcquireInfo request{XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO};
    XrSwapchainImageWaitInfo wait{XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO};
    wait.timeout=XR_INFINITE_DURATION;
    size_t count=0;
    auto get=[&](XrSwapchainSubImage sub,uint32_t& index) {
        XR_CHECK(xrAcquireSwapchainImage(sub.swapchain,&request,&index));
        XR_CHECK(xrWaitSwapchainImage(sub.swapchain,&wait));
        acquired[count++]=sub.swapchain;
    };
    for(size_t eye=0;eye<projections.size();++eye) {
        get(projections[eye].subImage,indices[eye]);
#ifdef __ANDROID__
        projections[eye].next=motion.active ? &synthesis[eye] : nullptr;
        if(motion.active) {
            // Vulkan uses down-positive image motion here. Adapt just the
            // compositor input for runtimes expecting up-positive vectors.
            synthesis[eye].motionVectorScale.y=flipMotionY ? -1.f : 1.f;
            synthesis[eye].appSpaceDeltaPose.position={locomotion.x,locomotion.y,locomotion.z};
            auto& targets=motion.eyes[eye];
            get(synthesis[eye].motionVectorSubImage,targets.vectorIndex);
            get(synthesis[eye].depthSubImage,targets.depthIndex);
        }
#endif
    }
    return indices;
}

void OpenXR::endFrame(bool rendered) {
    // All Vulkan commands were submitted to the queue bound to this
    // session. The compositor performs the GPU synchronization.
    XrSwapchainImageReleaseInfo release{XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO};
    for(auto& chain:acquired) if(chain) {
        XR_CHECK(xrReleaseSwapchainImage(chain,&release));
        chain=XR_NULL_HANDLE;
    }
    XrCompositionLayerProjection layer{XR_TYPE_COMPOSITION_LAYER_PROJECTION};
    layer.space=space;
    layer.viewCount=uint32_t(projections.size());
    layer.views=projections.data();
    auto header=reinterpret_cast<const XrCompositionLayerBaseHeader*>(&layer);
    XrFrameEndInfo info{XR_TYPE_FRAME_END_INFO};
    info.displayTime=displayTime;
    info.environmentBlendMode=opaque;
    info.layerCount=rendered ? 1 : 0;
    info.layers=rendered ? &header : nullptr;
    frameBegun=false;
    XR_CHECK(xrEndFrame(session,&info));
}
} // namespace worlds
