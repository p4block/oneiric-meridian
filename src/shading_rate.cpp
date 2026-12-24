#include "shading_rate.hpp"
#include <algorithm>
#include <cstring>
#include <iostream>
#include <vector>

namespace worlds {
bool ShadingRate::enable(VkInstance instance,VkPhysicalDevice gpu,VkDeviceCreateInfo& device) {
    uint32_t count=0;
    if(vkEnumerateDeviceExtensionProperties(gpu,nullptr,&count,nullptr)!=VK_SUCCESS) return false;
    std::vector<VkExtensionProperties> list(count);
    if(vkEnumerateDeviceExtensionProperties(gpu,nullptr,&count,list.data())!=VK_SUCCESS) return false;
    auto has=[&](const char* name) {
        return std::any_of(list.begin(),list.end(),[&](auto& p){return !std::strcmp(name,p.extensionName);});
    };
    auto supports=[&](VkFormat f,VkImageUsageFlags flags,VkFormatFeatureFlags feature) {
        VkFormatProperties props;
        vkGetPhysicalDeviceFormatProperties(gpu,f,&props);
        if(!(props.optimalTilingFeatures&feature)) return false;
        VkImageFormatProperties limits;
        return vkGetPhysicalDeviceImageFormatProperties(gpu,f,VK_IMAGE_TYPE_2D,VK_IMAGE_TILING_OPTIMAL,
                    flags|VK_IMAGE_USAGE_TRANSFER_DST_BIT,0,&limits)==VK_SUCCESS;
    };

    if(has(VK_EXT_FRAGMENT_DENSITY_MAP_EXTENSION_NAME)) {
        VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,&density};
        vkGetPhysicalDeviceFeatures2(gpu,&features);
        // The resolve reads regular depth and color texels. Subsampled
        // layouts require different samplers and disallow those fetches.
        if(density.fragmentDensityMap && density.fragmentDensityMapNonSubsampledImages &&
           supports(VK_FORMAT_R8G8_UNORM,VK_IMAGE_USAGE_FRAGMENT_DENSITY_MAP_BIT_EXT,
                    VK_FORMAT_FEATURE_FRAGMENT_DENSITY_MAP_BIT_EXT)) {
            VkPhysicalDeviceFragmentDensityMapPropertiesEXT limits{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_DENSITY_MAP_PROPERTIES_EXT};
            VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,&limits};
            vkGetPhysicalDeviceProperties2(gpu,&props);
            // At 752 pixels per eye, the Adreno 650 maximum of 256
            // gives only three texels across. The protected region can
            // then cover the whole frame. Keep a fine, bounded map.
            auto lo=limits.minFragmentDensityTexelSize,hi=limits.maxFragmentDensityTexelSize;
            if(!lo.width || !lo.height || lo.width>hi.width || lo.height>hi.height) return false;
            tile={std::clamp(16u,lo.width,hi.width),std::clamp(16u,lo.height,hi.height)};
            format=VK_FORMAT_R8G8_UNORM;
            usage=VK_IMAGE_USAGE_FRAGMENT_DENSITY_MAP_BIT_EXT;
            layout=VK_IMAGE_LAYOUT_FRAGMENT_DENSITY_MAP_OPTIMAL_EXT;
            extensions[0]=VK_EXT_FRAGMENT_DENSITY_MAP_EXTENSION_NAME;
            density.fragmentDensityMapDynamic=VK_FALSE;
            device.pNext=&density;
            device.ppEnabledExtensionNames=extensions;
            device.enabledExtensionCount=1;
            return true;
        }
        std::cout<<"Stereo | Regular density-map render targets unavailable\n";
    }
    if(!has(VK_KHR_FRAGMENT_SHADING_RATE_EXTENSION_NAME) || !has(VK_KHR_CREATE_RENDERPASS_2_EXTENSION_NAME))
        return false;
    VkPhysicalDeviceFeatures2 features{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2,&shading};
    vkGetPhysicalDeviceFeatures2(gpu,&features);
    if(!shading.attachmentFragmentShadingRate ||
       !supports(VK_FORMAT_R8_UINT,VK_IMAGE_USAGE_FRAGMENT_SHADING_RATE_ATTACHMENT_BIT_KHR,
                 VK_FORMAT_FEATURE_FRAGMENT_SHADING_RATE_ATTACHMENT_BIT_KHR)) return false;
    auto query=reinterpret_cast<PFN_vkGetPhysicalDeviceFragmentShadingRatesKHR>(
        vkGetInstanceProcAddr(instance,"vkGetPhysicalDeviceFragmentShadingRatesKHR"));
    if(!query || query(gpu,&count,nullptr)!=VK_SUCCESS) return false;
    std::vector<VkPhysicalDeviceFragmentShadingRateKHR> rates(count,{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_KHR});
    if(query(gpu,&count,rates.data())!=VK_SUCCESS) return false;
    for(unsigned w:{1u,2u}) for(unsigned h:{1u,2u})
        if(std::none_of(rates.begin(),rates.end(),[&](auto& r) {
            return r.fragmentSize.width==w && r.fragmentSize.height==h && (r.sampleCounts&VK_SAMPLE_COUNT_1_BIT);
        })) return false;

    VkPhysicalDeviceFragmentShadingRatePropertiesKHR limits{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FRAGMENT_SHADING_RATE_PROPERTIES_KHR};
    VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,&limits};
    vkGetPhysicalDeviceProperties2(gpu,&props);
    tile=limits.minFragmentShadingRateAttachmentTexelSize;
    if(!tile.width || !tile.height) return false;
    format=VK_FORMAT_R8_UINT;
    usage=VK_IMAGE_USAGE_FRAGMENT_SHADING_RATE_ATTACHMENT_BIT_KHR;
    layout=VK_IMAGE_LAYOUT_FRAGMENT_SHADING_RATE_ATTACHMENT_OPTIMAL_KHR;
    extensions[0]=VK_KHR_FRAGMENT_SHADING_RATE_EXTENSION_NAME;
    extensions[1]=VK_KHR_CREATE_RENDERPASS_2_EXTENSION_NAME;
    shading.primitiveFragmentShadingRate=shading.pipelineFragmentShadingRate=VK_FALSE;
    device.pNext=&shading;
    device.ppEnabledExtensionNames=extensions;
    device.enabledExtensionCount=2;
    return true;
}

// Convert our single-subpass scene/resolve description to the renderpass2
// form required by VK_KHR_fragment_shading_rate. The rate image comes last.
VkResult ShadingRate::createPass(VkDevice device,const VkRenderPassCreateInfo& info,
                                 uint32_t viewMask,VkRenderPass& pass) const {
    auto create=reinterpret_cast<PFN_vkCreateRenderPass2KHR>(vkGetDeviceProcAddr(device,"vkCreateRenderPass2KHR"));
    if(!create) return VK_ERROR_EXTENSION_NOT_PRESENT;
    VkAttachmentDescription2 attachments[3]{};
    VkAttachmentReference2 refs[3]{};
    for(uint32_t i=0;i<info.attachmentCount;++i) {
        const auto& a=info.pAttachments[i];
        attachments[i]={VK_STRUCTURE_TYPE_ATTACHMENT_DESCRIPTION_2,nullptr,a.flags,a.format,a.samples,a.loadOp,
                        a.storeOp,a.stencilLoadOp,a.stencilStoreOp,a.initialLayout,a.finalLayout};
        refs[i]={VK_STRUCTURE_TYPE_ATTACHMENT_REFERENCE_2,nullptr,i,a.initialLayout,0};
    }
    VkFragmentShadingRateAttachmentInfoKHR rate{VK_STRUCTURE_TYPE_FRAGMENT_SHADING_RATE_ATTACHMENT_INFO_KHR};
    rate.pFragmentShadingRateAttachment=&refs[info.attachmentCount-1];
    rate.shadingRateAttachmentTexelSize=tile;
    VkSubpassDescription2 subpass{VK_STRUCTURE_TYPE_SUBPASS_DESCRIPTION_2,&rate};
    subpass.viewMask=viewMask;
    subpass.pipelineBindPoint=VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount=1;
    subpass.pColorAttachments=&refs[0];
    if(info.pSubpasses->pDepthStencilAttachment) subpass.pDepthStencilAttachment=&refs[1];
    VkRenderPassCreateInfo2 ci{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO_2};
    ci.attachmentCount=info.attachmentCount;
    ci.pAttachments=attachments;
    ci.subpassCount=1;
    ci.pSubpasses=&subpass;
    if(viewMask) {
        ci.correlatedViewMaskCount=1;
        ci.pCorrelatedViewMasks=&viewMask;
    }
    return create(device,&ci,nullptr,&pass);
}
} // namespace worlds
