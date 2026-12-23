#pragma once

#include <vulkan/vulkan.h>
#include <array>
#include <vector>

namespace worlds {
// A stereo runtime chooses the GPU and owns the presentation images.
// The renderer owns the Vulkan handles and all views into those images.
struct StereoDisplay {
    uint32_t apiVersion=VK_API_VERSION_1_1;
    VkExtent2D extent{};
    VkFormat format=VK_FORMAT_UNDEFINED;
    std::array<std::vector<VkImage>,2> images;

    virtual ~StereoDisplay()=default;
    virtual VkResult createInstance(const VkInstanceCreateInfo&,VkInstance&)=0;
    virtual VkPhysicalDevice physicalDevice(VkInstance)=0;
    virtual VkResult createDevice(VkPhysicalDevice,const VkDeviceCreateInfo&,VkDevice&)=0;
    virtual void open(VkInstance,VkPhysicalDevice,VkDevice,uint32_t family)=0;
    virtual void close() noexcept=0;
};
} // namespace worlds
