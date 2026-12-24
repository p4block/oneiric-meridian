#pragma once

#include "stereo_display.hpp"
#include "vr.hpp"

#ifdef __ANDROID__
#define XR_USE_PLATFORM_ANDROID
#include <android/native_activity.h>
#endif
#define XR_USE_GRAPHICS_API_VULKAN
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

namespace worlds {
class OpenXR final : public StereoDisplay {
public:
    OpenXR()=default;
    ~OpenXR() override;
    OpenXR(const OpenXR&)=delete;
    OpenXR& operator=(const OpenXR&)=delete;

#ifdef __ANDROID__
    void initialize(ANativeActivity& activity);
#else
    void initialize();
#endif
    VkResult createInstance(const VkInstanceCreateInfo&,VkInstance&) override;
    VkPhysicalDevice physicalDevice(VkInstance) override;
    VkResult createDevice(VkPhysicalDevice,const VkDeviceCreateInfo&,VkDevice&) override;
    void open(VkInstance,VkPhysicalDevice,VkDevice,uint32_t family) override;
    void close() noexcept override;

    enum class Status { Idle, Running, Exit };
    Status poll(bool quit);
    struct Frame {
        TrackedViews views;
        ControllerState controls;
        ControllerLayout layout{};
        XrTime predicted{};
        XrDuration interval{};
        float displayHz{};
        bool focused{},render{},rebase{};
    };
    Frame beginFrame();
    std::array<uint32_t,2> acquire(vec3 locomotion,bool flipMotionY);
    void endFrame(bool rendered);

private:
    XrInstance instance{};
    XrSystemId system{};
    XrSession session{};
    XrSpace space{};
    XrActionSet actions{};
    ControllerLayout layout{};
    struct {
        XrAction move{},turn{},slow{},boost{},use{},fly{},view{},world{},guide{},center{},slower{},faster{};
    } input;
    std::array<XrCompositionLayerProjectionView,2> projections{};
#ifdef __ANDROID__
    std::array<XrFrameSynthesisInfoEXT,2> synthesis{};
#endif
    XrSessionState state=XR_SESSION_STATE_UNKNOWN;
    XrTime displayTime{},spaceChange{};
    float displayHz{};
    bool enable2{},pico{},refreshRate{},running{},exitRequested{},frameBegun{};
    std::array<XrSwapchain,6> acquired{};

    void check(XrResult result,const char* operation) const;
    template<class Fn> Fn function(const char* name) const;
    void createActions();
    void createSwapchains();
    void updateProfile();
    ControllerState readActions();
};
} // namespace worlds
