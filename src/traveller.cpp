#include "geometry.hpp"

#include <algorithm>
#include <initializer_list>

namespace worlds {
namespace {
class Traveller : public Geometry {
    // Elliptical sections with independent offsets give the travellers a
    // relaxed stance. Normals follow the taper and folds of each garment.
    struct Ring {
        float height,width,depth,z,x=0;
    };
    void garment(vec3 base, vec3 x, vec3 z, std::initializer_list<Ring> shape, Finish finish,
                 float folds=0.f) {
        constexpr int count=36;
        std::span<const Ring> rings(shape.begin(),shape.size());
        uint32_t start=uint32_t(mesh.vertices.size());
        auto sample=[&](int j,float a){
            auto s=rings[std::clamp(j,0,int(rings.size())-1)];
            float pleat=folds*(sinf(9.f*a+s.height*3.7f)+.6f*sinf(6.f*a-s.height*2.7f));
            float sweep=finish.kind==Fabric ? .027f*sinf(a*3.f+.4f)*saturate((.95f-s.height)*5.f) : 0.f;
            return up*(s.height+sweep)+x*(s.x+cosf(a)*(s.width+pleat))+
                   z*(s.z+sinf(a)*(s.depth+pleat));
        };
        for(int j=0;j<int(rings.size());++j) {
            for(int i=0;i<count;++i) {
                float a=i*tau/count;
                vec3 v=sample(j,a);
                vec3 n=cross(sample(j+1,a)-sample(j-1,a),sample(j,a+.014f)-sample(j,a-.014f));
                if(dot(n,n)<1.e-16f) n=j==0 ? -up : up;
                Finish f=finish;
                if(f.kind==Fabric) f.wind=saturate((1.08f-v.y)*2.6f);
                point(base+v,glm::normalize(n),vec2(float(i)/count,v.y),f);
                if (j>0) {
                    uint32_t l=start+(j-1)*count+i, r=start+(j-1)*count+(i+1)%count;
                    mesh.indices.insert(mesh.indices.end(),{l,l+count,r+count,l,r+count,r});
                }
            }
        }
    }

public:
    explicit Traveller(World& w) : Geometry(w,w.seed) {}
    void build(vec2 p,float yaw,Attire style) {
        vec3 base=world.ground.surface(p)-up*.018f;
        vec3 x(cosf(yaw),0,-sinf(yaw)), z(sinf(yaw),0,cosf(yaw));
        world.collision.push_back({base+up*.875f,{.4f,1.75f,.27f},yaw});
        for(float side : {-1.f,1.f}) {
            float advance=.084f*side;
            vec3 hip=base+x*.094f*side;
            vec3 foot=hip+x*.042f*side+z*advance;
            foot.y=world.ground.height(xz(foot))-.012f;
            garment(foot,x,z,{
                {.0f,.024f,.11f,.058f},{.012f,.069f,.151f,.061f},
                {.044f,.069f,.151f,.061f},{.086f,.068f,.134f,.056f},
                {.128f,.059f,.089f,.024f},{.16f,.059f,.072f,0},
                {.19f,.065f,.067f,0},{.21f,.057f,.069f,0},
                {.27f,.071f,.074f,0},{.305f,.074f,.082f,0},
                {.315f,.068f,.075f,0}}, {Leather,.7f});
            garment(hip,x,z,{
                {.145f,.049f,.059f,advance,.042f*side},{.29f,.062f,.069f,advance,.04f*side},
                {.32f,.074f,.076f,advance,.04f*side},{.35f,.078f,.081f,advance,.039f*side},
                {.43f,.064f,.075f,advance+.01f,.034f*side},{.50f,.079f,.08f,advance+.032f,.029f*side},
                {.56f,.071f,.082f,.7f*advance+.021f,.02f*side},
                {.68f,.069f,.073f,advance*.34f,.01f*side},{.926f,.065f,.071f,-.006f}}, {Cloak,.66f},.002f);

            vec3 shoulder=base+x*.211f*side;
            float bend=side>0 ? .127f : .012f;
            garment(shoulder,x,z,{
                {.825f,.045f,.059f,bend,.057f*side},{.865f,.054f,.062f,bend,.06f*side},
                {.925f,.052f,.065f,bend*.7f,.071f*side},{1.015f,.065f,.074f,bend*.15f,.075f*side},
                {1.073f,.062f,.073f,-.025f,.073f*side},{1.104f,.069f,.088f,-.036f,.066f*side},
                {1.128f,.067f,.077f,-.031f,.058f*side},{1.25f,.073f,.094f,-.011f,.039f*side},
                {1.354f,.081f,.101f,.0f,.021f*side},{1.406f,.069f,.082f,0},
                {1.434f,.029f,.037f,0,-.013f*side}}, {Cloak,.89f},.0027f);
            vec3 wrist=shoulder+x*.056f*side+z*bend;
            garment(wrist,x,z,{{.817f,.047f,.056f,0},{.83f,.055f,.065f,0},
                          {.873f,.058f,.067f,0},{.881f,.053f,.063f,0}}, {Leather,.88f});
            garment(wrist,x,z,{{.67f,.006f,.009f,.018f},{.687f,.02f,.031f,.009f},
                          {.745f,.032f,.048f,.006f},{.77f,.037f,.047f,.0f},
                          {.83f,.031f,.045f,0},{.851f,.036f,.046f,0}}, {Leather,.67f});
            garment(wrist-x*.031f*side,x,z,{{.724f,.006f,.01f,.046f},{.739f,.014f,.016f,.042f},
                          {.79f,.017f,.018f,.022f},{.811f,.009f,.01f,.019f}}, {Leather,.67f});
        }
        garment(base,x,z,{
            {.698f,.245f,.195f,-.025f},{.724f,.239f,.193f,-.023f},
            {.832f,.223f,.172f,-.022f},{.927f,.207f,.151f,-.014f},
            {1.008f,.173f,.13f,-.014f},{1.094f,.184f,.14f,-.008f},
            {1.198f,.206f,.149f,.007f},{1.348f,.237f,.153f,.016f},
            {1.397f,.224f,.145f,.017f},{1.456f,.161f,.123f,.03f},{1.495f,.061f,.081f,.042f}},
            {Fabric,.94f},.0061f);
        garment(base,x,z,{{.986f,.19f,.147f,-.014f},{1.007f,.19f,.15f,-.014f},
                          {1.057f,.19f,.15f,-.014f},{1.065f,.181f,.139f,-.014f}}, {Leather,.77f});

        // A short weather cape, high collar and the protective shell.
        garment(base,x,z,{{1.301f,.321f,.18f,.011f},{1.349f,.319f,.18f,.011f},
                          {1.409f,.287f,.167f,.013f},{1.461f,.204f,.151f,.01f},
                          {1.529f,.134f,.119f,.024f}}, {Cloak,1.09f},.0051f);
        garment(base,x,z,{{1.401f,.147f,.157f,.028f},{1.447f,.199f,.18f,.019f},
                          {1.469f,.183f,.162f,.018f},{1.504f,.182f,.174f,.026f},
                          {1.543f,.154f,.145f,.038f},{1.557f,.12f,.1f,.041f}}, {Cloak,.7f},.005f);
        garment(base,x,z,{{1.491f,.105f,.124f,.043f},{1.564f,.125f,.142f,.049f},
                          {1.667f,.123f,.145f,.06f},{1.729f,.112f,.133f,.064f},
                          {1.764f,.091f,.11f,.062f},{1.787f,.062f,.078f,.062f},
                          {1.801f,.027f,.037f,.06f},{1.805f,0,0,.06f}}, {Cloak,.93f},.0016f);
        garment(base,x,z,{{1.521f,.03f,.025f,.163f},{1.556f,.069f,.053f,.17f},
                          {1.615f,.098f,.061f,.158f},{1.673f,.106f,.067f,.153f},
                          {1.706f,.095f,.061f,.147f},{1.73f,.074f,.042f,.142f},
                          {1.747f,.044f,.028f,.13f}}, {Visor,1.f});
        garment(base,x,z,{{1.643f,.103f,.068f,.154f},{1.65f,.104f,.069f,.154f}},
                {Brass,.87f});
        for(float side:{-1.f,1.f}){
            vec3 q=base+x*(side*.126f)+z*.037f;
            block(q+up*1.629f,x*.019f,up*.084f,z*.052f,{Leather,.82f});
            block(q+up*1.642f+x*(side*.011f),x*.006f,up*.026f,z*.019f,{Brass,.62f});
        }
        // Diagonal carrying strap and a scuffed field case at the hip.
        for(float side:{-1.f,1.f}){
            vec3 a=base-x*.145f+up*1.441f+z*(.018f+side*.126f);
            vec3 b=base-x*.063f+up*1.304f+z*(.011f+side*.184f);
            vec3 c=base+x*.048f+up*1.169f+z*(.009f+side*.159f);
            vec3 d=base+x*.177f+up*.994f+z*(side*.093f);
            beam(a,b,.012f,.039f,{Leather,1.03f});
            beam(b,c,.012f,.039f,{Leather,.97f});
            beam(c,d,.012f,.039f,{Leather,.99f});
            beam(glm::mix(b,c,.19f),glm::mix(b,c,.25f),.018f,.044f,{Brass,.81f});
        }
        vec3 satchel=base+x*.216f+up*.947f-z*.037f;
        block(satchel,x*.081f,up*.145f,z*.196f,{Leather,1.07f});
        block(satchel+up*.041f,x*.099f,up*.073f,z*.203f,{Leather,.89f});
        block(satchel+x*.051f,x*.008f,up*.02f,z*.018f,{Brass,.9f});
        if(style==Attire::Guard) {
            // A long, flat scabbard carried at the left hip. A high
            // shoulder guard and radio mast break up the silhouette.
            vec3 hand=base-x*.275f+up*.76f+z*.098f;
            vec3 shaft=normalize(.84f*x+up+.17f*z);
            vec3 tip=hand-shaft*.87f;
            beam(tip,hand,.043f,.061f,{Cloak,.81f});
            beam(tip,tip+.079f*shaft,.049f,.068f,{Leather,.78f});
            beam(hand,hand+shaft*.23f,.028f,.037f,{Leather,.67f});
            beam(hand+z*.081f,hand-z*.081f,.024f,.046f,{Brass,.6f});
            block(base+up*1.387f-z*.16f,x*.244f,up*.183f,z*.088f,{Leather,.75f});
            vec3 mast=base+x*.148f-z*.16f+up*1.348f;
            beam(mast,mast+up*.51f+x*.043f,.009f,.009f,{Cloak,.7f});
        } else if(style==Attire::Wanderer) {
            garment(base,x,z,{{.166f,.331f,.237f,-.062f},{.192f,.342f,.247f,-.059f},
                {.391f,.344f,.224f,-.074f},{.56f,.339f,.183f,-.043f},{.79f,.315f,.186f,-.021f},
                {1.18f,.31f,.172f,-.013f},{1.37f,.32f,.187f,.013f},{1.448f,.24f,.157f,.013f},
                {1.51f,.135f,.14f,.02f}}, {Fabric,.73f},.011f);
            garment(base,x,z,{{1.606f,.116f,.157f,.034f},{1.592f,.243f,.247f,.026f},
                {1.571f,.265f,.267f,.017f},{1.596f,.263f,.261f,.017f},
                {1.661f,.141f,.162f,.035f},{1.727f,.139f,.159f,.044f},
                {1.798f,.115f,.135f,.048f},{1.82f,.077f,.094f,.048f},
                {1.822f,.002f,.003f,.048f}}, {Cloak,.83f},.002f);
        }
        mesh.finishBatch();
    }

};
} // namespace

void placeTraveller(World& world,vec2 p,float yaw,Attire style) {
    Traveller(world).build(p,yaw,style);
}
} // namespace worlds
