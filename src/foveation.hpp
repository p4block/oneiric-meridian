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
    // intersection of four large Adreno tiles. All four then run at full
    // density. Inset by a quarter of the spare space, aligned to 16 pixels,
    // to put the protected area inside a tile instead. No extra allocation.
    static constexpr int inset(uint32_t capacity,uint32_t active) {
        return int((capacity-active+32)/64)*16;
    }

    // One bit per axis uses the Vulkan fragment shading rate encoding.
    // 0 = full, 1 = 1x2, 4 = 2x1, 5 = 2x2. Never coarsen the inner
    // ~23 degrees. Reduce one axis first, then both beyond ~37 degrees.
    uint8_t rate(vec2 uv,vec2 halfTile) const {
        uint8_t mask=5;
        for(auto& lens:lenses) {
            vec2 p=glm::max(glm::abs(uv-lens.center)-halfTile,vec2(0))*lens.span;
            float radius2=dot(p,p);
            if(radius2<.43f*.43f) return 0;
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
