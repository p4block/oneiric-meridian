#include "world.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>

namespace worlds {
bool World::inWater(vec3 eye) const {
    if(environment==Environment::Meridian)
        return eye.y<eyeHeight+.12f && ground.height(xz(eye))<.035f;
    if(environment!=Environment::Floodplain || eye.y>=eyeHeight+.14f) return false;
    for(auto& road:pavement) {
        vec3 p=glm::abs(road.local(eye));
        if(p.x<road.dimensions.x*.5f && p.z<road.dimensions.z*.5f) return false;
    }
    return true;
}

void Mesh::finishBatch(float mobileRange) {
    uint32_t start = batches.empty() ? 0u : batches.back().firstIndex + batches.back().indexCount;
    if (start == indices.size()) return;
    vec3 lo(std::numeric_limits<float>::max()), hi(-lo);
    for (size_t i = start; i < indices.size(); ++i) {
        const auto p = vertices[indices[i]].position;
        lo = glm::min(lo, p);
        hi = glm::max(hi, p);
    }
    batches.push_back({start, uint32_t(indices.size())-start, (hi+lo)*.5f, glm::length(hi-lo)*.5f,false,mobileRange});
}

std::span<const WorldSpec> catalog() {
    static constexpr WorldSpec worlds[] = {
        {"long-quiet", "The Long Quiet", 0x52bb2608u, buildLongQuiet},
        {"afterimage", "Afterimage", 0xfa12c02du, buildAfterimage},
        {"painted-quarter", "The Painted Quarter", 0x7d423fa5u, buildPaintedQuarter},
        {"white-meridian", "The White Meridian", 0x6a483d37u, buildWhiteMeridian},
        {"vespers", "Vespers", 0x7f18a30eu, buildVespers}
    };
    return worlds;
}

World createWorld(const WorldSpec& definition) {
    World world;
    world.seed=definition.seed;
    definition.build(world, definition.seed);
    if(world.lifts.size()>Lift::maxPairs)
        throw std::length_error("Too many lift pairs for the frame uniform");
    world.mesh.finishBatch();
    return world;
}
} // namespace worlds
