#pragma once

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace worlds {
using glm::vec2;
using glm::vec3;
using glm::vec4;
using glm::mat4;

#ifdef WORLDS_MOBILE
inline constexpr bool mobileGraphics=true;
#else
inline constexpr bool mobileGraphics=false;
#endif

constexpr float tau = 6.28318530718f;
constexpr float eyeHeight = 1.66f;

inline float saturate(float value) { return glm::clamp(value, 0.f, 1.f); }
inline float square(float v) { return v * v; }
inline vec2 xz(vec3 v) { return {v.x, v.z}; }
inline vec3 horizontal(vec2 v) { return {v.x, 0.f, v.y}; }
inline uint32_t hash(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    return x ^ (x >> 16);
}
inline float random01(uint32_t x) { return (hash(x) >> 8) * (1.f / 16777216.f); }
struct Random {
    uint32_t state;
    float next() { return random01(++state); }
    float range(float a, float b) { return glm::mix(a, b, next()); }
    bool chance(float p) { return next() < p; }
    int index(int n) { return int(next() * float(n)); }
};

struct Texels {
    int width{}, height{}, depth{1};
    std::vector<uint32_t> data;
    explicit Texels(int w = 0, int h = 0, int d = 1)
        : width(w), height(h), depth(d), data(size_t(w) * h * d) {}
    uint32_t& at(int x, int y, int z = 0) { return data[(z * height + y) * width + x]; }
};

struct Terrain {
    // Finite islands share the same triangulation between the mesh and walker.
    struct Island {
        vec2 origin;
        int width,depth;
        float pitch;
        std::vector<float> heights;
        float height(vec2 p) const;
    };
    std::vector<Island> islands;
    // Meters per texel. The same fields are sampled by the walker and the GPU.
    static constexpr int extent = 2048;
    static constexpr int tile = 512;
    static constexpr float spacing = 1.f;
    static constexpr float tileMeters = 48.f;
    std::vector<float> elevation;
    Texels relief;
    float height(vec2 p) const;
    float baseHeight(vec2 p) const;
    float cover(vec2 p) const;
    vec3 surface(vec2 p) const { return {p.x, height(p), p.y}; }
};
Terrain makeTerrain(uint32_t seed);
Terrain makeVesperTerrain(uint32_t seed);
Texels makeRockMap(uint32_t seed);
Texels makeStrata(uint32_t seed);
Texels makeFissures(uint32_t seed);
Texels makePanelMap(uint32_t seed);
Texels makeFlowers(uint32_t seed);
Texels makeCloudMap(uint32_t seed,bool pairSlices=false);
Texels makeEtching(uint32_t seed);
Texels makeBrushMap(uint32_t seed);
Texels makeOilMap(uint32_t seed);

// Box axes rotate about Y. Dimensions include the full width of the box.
struct Box {
    vec3 center;
    vec3 dimensions;
    float angle{};
    bool step{};
    vec3 right() const { return {cosf(angle), 0.f, -sinf(angle)}; }
    vec3 forward() const { return {sinf(angle), 0.f, cosf(angle)}; }
    vec3 local(vec3 p) const {
        vec3 d = p - center;
        return {dot(d, right()), d.y, dot(d, forward())};
    }
    vec3 world(vec3 p) const { return center + right()*p.x + vec3(0,p.y,0) + forward()*p.z; }
};

// Convex footprints, including the faceted rim and the bevels on the towers.
struct Prism {
    vec2 center,half;
    float bottom,top;
    std::vector<vec3> planes; // outward normal in XY, plane distance in Z
};
// Cross sections of a leaning, tapered stone in its local frame.
struct StandingStone {
    vec2 center,axis,half,lean;
    float bottom,height,taper,fracture;
    uint32_t seed;
    vec2 across() const { return {-axis.y,axis.x}; }
    vec2 sizeAt(float t) const {
        return half*(1.f-taper*t+.064f*square(1.f-saturate(t*7.f)));
    }
    float crown(vec2 local) const;
};
struct Lift {
    static constexpr int maxPairs=2; // Two heights per pair in the frame uniform.
    vec2 first;
    float low,high,duration;
    float exitSign=1;
    vec2 center(int lane) const { return first+vec2(lane*12.f,0); }
    Box car(int lane,float height) const {
        return {horizontal(center(lane))+vec3(0,height-.41f,0),{11.82f,.82f,11.82f}};
    }
    Box gate(int lane) const {
        return {horizontal(center(lane))+vec3(0,high+.58f,6.51f*exitSign),{11.76f,1.16f,.26f}};
    }
    float gateTravel(float height) const {
        return -1.24f*(1.f-glm::smoothstep(.0f,1.21f,high-height));
    }
};

enum Material : uint8_t {
    Metal, Underside, Rock, Cloak, Brass, Light, Cable, Fabric, Visor, Leather,
    Enamel, Copper, Charcoal, Concrete, Signal, Filament, Pennant, Glass, Pavement,
    Plaster, Masonry, Tiles, Shutter, Timber, Iron, Dome, Limestone, Lamp,
    Banner, Kite, Swallow, Paving, Awning, Mosaic, Bell, Petal,
    Alabaster, Cobalt, Glazing, WhiteTrim, Reveal, Inlay, Concourse, Garden,
    Bedrock, Grassland, Brake, Stratus, Swift, Carriage, GuideLight, Tidepool, LiftGate,
    Menhir, Shale, Rush, Chaff, Cowl, Silt, MaterialCount
};
struct Vertex {
    vec3 position;
    uint32_t normal;
    vec2 uv;
    uint32_t color;
    uint32_t material;
};
static_assert(sizeof(Vertex) == 32);
struct Batch {
    uint32_t firstIndex, indexCount;
    vec3 center;
    float radius;
    bool stratus=false;
    float mobileRange{}; // Optional distance to the nearest point of the bounding sphere
    bool coverage=false; // Draw partially covered lights over opaque geometry.
};
struct Spark {
    vec3 position;
    float size;
    vec3 color;
    float phase;
};
struct Mesh {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<Batch> batches;
    std::vector<Spark> sparks;
    uint32_t shadowIndexCount{};
    void finishBatch(float mobileRange=0);
};
struct View {
    std::string_view name;
    vec3 position; // Ground relative eye height for walkers, absolute eye height for flyers
    float yaw, pitch; // degrees
    bool flying;
};
enum class Environment { Meadow, Floodplain, Festival, Meridian, Vespers };
struct World {
    uint32_t seed{};
    vec3 sunDirection{-.81f,.405f,.42f};
    vec3 shadowCenter{-64.f,170.f,100.f};
    Environment environment=Environment::Meadow;
    float maxLensShift=.55f;
    Terrain ground;
    Mesh mesh;
    std::vector<Box> collision;
    std::vector<Prism> prisms;
    std::vector<StandingStone> stones;
    std::vector<Lift> lifts;
    float flightSpeed=16.f;
    float cylinderRadius{}; // X measures distance along the inner circumference, Z along the axis.
    std::vector<Box> pavement;
    std::vector<vec3> resonators;
    std::vector<View> views;
    bool inWater(vec3 eye) const;
};
struct WorldSpec {
    std::string_view id, name;
    uint32_t seed;
    void (*build)(World&,uint32_t);
};
struct PowderField { Texels pigments,lighting; };
PowderField makePigments(const World& world);
std::span<const WorldSpec> catalog();
World createWorld(const WorldSpec& definition);
enum class Attire { Pilgrim, Guard, Wanderer };
void placeTraveller(World& world,vec2 p,float yaw,Attire style=Attire::Pilgrim);
void buildLongQuiet(World& world, uint32_t seed);
void buildAfterimage(World& world, uint32_t seed);
void buildPaintedQuarter(World& world, uint32_t seed);
void buildWhiteMeridian(World& world, uint32_t seed);
void buildVespers(World& world, uint32_t seed);

struct Camera {
    vec3 eye{}, right{}, up{}, forward{};
    float fov{}, shift{}; // vertical field of view (radians) and lens shift in NDC
    vec4 carHeights{};
    // Headsets supply four independent field angles. A desktop camera
    // derives the tangent extents from fov and the window aspect instead.
    vec2 halfTangents{};
    float shiftX{};
    mat4 projection(float aspect) const;
    vec2 tangents(float aspect) const {
        return halfTangents.x>0.f ? halfTangents : vec2(aspect,1.f)*tanf(fov*.5f);
    }
    vec3 direction() const {
        auto t=tangents(1.f);
        return glm::normalize(forward - right*(shiftX*t.x) + up*(shift*t.y));
    }
};

struct Input {
    vec2 move{};
    float lift{};
    bool boost{}, slow{}, zoom{}, jump{};
};
struct Pilot {
    vec3 eye{}, velocity{};
    float yaw{}, pitch{}, flightSpeed{16.f}, maxLensShift{.55f};
    bool flying{}, grounded{}, bobEnabled{true}, architectural{};
    float stride{}, stepEnergy{}, zoom{}, bank{}, boost{}, stepTimer{};
    float jumpQueue{}, grace{}, bob{}, eyeOffset{}, stepSmoothing{};
    int footsteps{};
    vec4 carHeights{};
    std::array<double,Lift::maxPairs> liftPhase{};
    std::array<int,Lift::maxPairs> liftDirection{};
    void reset(const World& world, size_t index);
    void look(vec2 delta);
    void toggleFlight();
    int liftHere(const World& world) const;
    bool useLift(const World& world);
    void advance(const World& world, Input input, float dt);
    Camera camera(float fovDegrees = 65.f) const;
private:
    bool reverseLift{}; // Preserve a held rise through the cylinder axis.
    vec3 travelRemainder{}; // Sub-millimetre motion lost when adding to large coordinates.
    void simulate(const World& world, Input input, float dt);
};
} // namespace worlds
