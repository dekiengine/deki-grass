// Editor-only translation unit (a firmware build compiles nothing from it).
#ifdef DEKI_EDITOR

// The grass's shader use (deki-rendering's ShaderUses.h): "grass", a program
// of its own beside the meshes' (Deki3D::Material3D::shaderUse). It starts
// with the meshes' head, so a blade reads the scene's light, shadows and haze
// as a mesh does; its vertex and pixel stages are the file's own
// (assets/shaders/grass.shader, or a copy of it):
//
//   Blade GrassVertex(VertexIn v)    stands a corner of a blade and lights it
//   float4 GrassPixel(Blade i)       colours a pixel of it

#include "deki-3d/editor/MeshShaderUse.h"
#include "deki-rendering/editor/ShaderUses.h"

#include <string>

namespace DekiGrass
{
namespace
{

const char* const kGrassShaderHead = R"(
struct VertexIn
{
    [[vk::location(0)]] float3 position : POSITION;
    [[vk::location(1)]] float3 normal : NORMAL;
    [[vk::location(2)]] float2 uv : TEXCOORD0;
    [[vk::location(3)]] float4 color : COLOR0;
};

// What GrassVertex hands GrassPixel: the corner's colour already lit, and the
// haze between the eye and it (its colour times how much, and how much).
// Colours, so half (deki-3d's MeshShaderUse.cpp says which are).
struct Blade
{
    float4 clip : SV_Position;
    [[vk::location(0)]] half3 colour : TEXCOORD0;
    [[vk::location(1)]] half4 haze : TEXCOORD1;
};
)";

const char* const kGrassShaderTail = R"(
Blade VertexMain(VertexIn v)
{
    return GrassVertex(v);
}

float4 FragmentMain(Blade i) : SV_Target0
{
    return GrassPixel(i);
}
)";

struct GrassShaderUseRegistrar
{
    GrassShaderUseRegistrar()
    {
        DekiRendering::ShaderUse use;
        use.name = "grass";
        use.hooks = { { "GrassVertex", "DEKI_GRASS_VERTEX", true }, { "GrassPixel", "DEKI_GRASS_PIXEL", true } };
        use.head = std::string(Deki3D::MeshShaderHead()) + kGrassShaderHead;
        use.tail = kGrassShaderTail;
        DekiRendering::RegisterShaderUse(use);
    }
};
GrassShaderUseRegistrar s_GrassShaderUseRegistrar;

}  // namespace
}  // namespace DekiGrass

#endif  // DEKI_EDITOR
