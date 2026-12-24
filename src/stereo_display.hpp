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

    // The compositor can optionally request a lower-resolution pair of
    // motion and depth images for each eye. Each chain advances independently.
    struct Motion {
        static constexpr auto vectorFormat=VK_FORMAT_R16G16B16A16_SFLOAT;
        static constexpr auto depthFormat=VK_FORMAT_D32_SFLOAT;
        struct Eye {
            std::vector<VkImage> vectors,depth;
            uint32_t vectorIndex{},depthIndex{};
        };
        VkExtent2D extent{};
        std::array<Eye,2> eyes;
        bool active{};
        bool available() const { return extent.width && extent.height; }
    } motion;

    virtual ~StereoDisplay()=default;
    virtual VkResult createInstance(const VkInstanceCreateInfo&,VkInstance&)=0;
    virtual VkPhysicalDevice physicalDevice(VkInstance)=0;
    virtual VkResult createDevice(VkPhysicalDevice,const VkDeviceCreateInfo&,VkDevice&)=0;
    virtual void open(VkInstance,VkPhysicalDevice,VkDevice,uint32_t family)=0;
    virtual void close() noexcept=0;
};
} // namespace worlds
