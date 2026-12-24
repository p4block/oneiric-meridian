#pragma once

#include "world.hpp"
#include <span>

namespace worlds {
// A single map can drive two eyes even when the GPU lacks layered rate
// attachments. Protect the union of their straight-ahead fields, measured
// in tangent space so unequal FOVs and canted displays stay aligned.
struct Foveation {
    struct Lens { vec2 center,span; };
    std::array<Lens,2> lenses;
    explicit Foveation(std::span<const Camera> eyes,float aspect) {
        vec3 axis=glm::normalize(eyes[0].forward+eyes[1].forward);
        for(size_t e=0;e<2;++e) {
            const auto& c=eyes[e];
            vec2 span=2.f*c.tangents(aspect);
            vec2 offset=vec2(dot(axis,c.right),-dot(axis,c.up))/dot(axis,c.forward);
            lenses[e]={.5f+.5f*vec2(c.shiftX,c.shift)+offset/span,span};
        }
    }

    // At half scale a top-left viewport puts the optical center on the
    // intersection of four large Adreno tiles. Inset it into a single tile.
    // At the PICO 4's recommended size we measured 384 x 368 pixel bins.
    // Fit the center of the second bin up to a 1080 x 1080 scene. At
    // larger sizes and on other layouts use a quarter of the spare space.
    static constexpr bool singleBin(uint32_t capacity,uint32_t active) {
        return capacity==1504 && active<=1080;
    }
    static constexpr int inset(uint32_t capacity,uint32_t active,bool vertical) {
        if(singleBin(capacity,active)) {
            int bin=vertical ? 368 : 384;
            return 3*bin/2-int((active+2)/4)*2;
        }
        return int((capacity-active+32)/64)*16;
    }
    // With a nonzero inset there is room for a full resolve tile. Keep
    // the scissor and the projection at the actual scene dimensions.
    static constexpr uint32_t renderExtent(uint32_t active,int inset) {
        return inset ? (active+uint32_t(inset)+15u)&~15u : active;
    }

    // One bit per axis uses the Vulkan fragment shading rate encoding.
    // 0 = full, 1 = 1x2, 4 = 2x1, 5 = 2x2. Preserve at least 23 degrees
    // normally. In the PICO bin above, protect 20 degrees and let the
    // hardware round out to the full bin (20–28 degrees across scales).
    uint8_t rate(vec2 uv,vec2 halfTile,bool oneBin=false) const {
        float inner=oneBin ? .367f : .43f;
        uint8_t mask=5;
        for(auto& lens:lenses) {
            vec2 p=glm::max(glm::abs(uv-lens.center)-halfTile,vec2(0))*lens.span;
            float radius2=dot(p,p);
            if(radius2<inner*inner) return 0;
            if(radius2<.76f*.76f) mask&=p.x>p.y ? 4 : 1;
        }
        return mask;
    }

    // EXT converts density to fragment size by taking the reciprocal.
    // 128/255 would request 1.992 pixels, which a driver may round down
    // to one. Round density down so a 2-pixel fragment stays permissible.
    static constexpr std::array<uint8_t,2> density(uint8_t mask) {
        return {uint8_t(mask&4 ? 127 : 255),uint8_t(mask&1 ? 127 : 255)};
    }
};
} // namespace worlds
