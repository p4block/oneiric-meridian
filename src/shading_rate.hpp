#pragma once

#include <vulkan/vulkan.h>

namespace worlds {
// EXT density maps work with Vulkan 1.1 render passes on mobile. KHR
// shading rate attachments use renderpass2 and the same CPU-generated field.
struct ShadingRate {
    VkExtent2D tile{};
    VkFormat format=VK_FORMAT_UNDEFINED;
    VkImageUsageFlags usage{};
    VkImageLayout layout{};
    VkPhysicalDeviceFragmentDensityMapFeaturesEXT density{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_DENSITY_MAP_FEATURES_EXT};
    VkPhysicalDeviceFragmentShadingRateFeaturesKHR shading{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_FEATURES_KHR};
    const char* extensions[2]{};

    bool enable(VkInstance,VkPhysicalDevice,VkDeviceCreateInfo&);
    VkResult createPass(VkDevice,const VkRenderPassCreateInfo&,uint32_t viewMask,VkRenderPass&) const;
};
} // namespace worlds
