#include "GrassComponent.h"

#include "GrassStand.h"

#include "deki-3d/Math3D.h"
#include "deki-3d/Mesh3DBackend.h"  // NextRevision
#include "deki-3d/MeshComponent.h"
#include "deki-terrain/TerrainComponent.h"

#include <deki/Object.h>
#include <deki/Scene.h>
#include <deki/Time.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

namespace DekiGrass
{
namespace
{

// The blades a tuft in each ring (GrassStand.h's kRingCells), as a share of
// Blades: fewer in the far tufts.
constexpr float kRingBlades[kRings] = { 1.0f, 0.8f, 0.6f };
// Corners a blade: one triangle, base and tip; and close to the camera five,
// three triangles that grass.shader bends into a curve (kCurvedRoles' middle
// two), straightening as the blade gets further away until it is one triangle
// again, where the blades go back to three corners.
constexpr int kPlainCorners = 3;
constexpr int kCurvedCorners = 5;
constexpr int kPlainRoles[kPlainCorners] = { 0, 1, 4 };          // base left, base right, tip
constexpr int kCurvedRoles[kCurvedCorners] = { 0, 1, 2, 3, 4 };  // and the middle's left and right
constexpr uint32_t kCurvedIndices[9] = { 0, 1, 3, 0, 3, 2, 2, 3, 4 };
// Where grass.shader has straightened the curved blades, as a share of
// kAllStand of the radius: grass.shader's kCurvedTo.
constexpr float kCurvedTo = 0.75f;
// The ground's picture for the GPU, a side.
constexpr int kField = 512;
// The field's texels a side of each square its lowest and highest ground are
// kept for (m_HeightSquares), and the squares a side.
constexpr int kSquareTexels = 8;
constexpr int kSquares = kField / kSquareTexels;
// The shader's name for what it draws (Material3D::shaderUse).
constexpr const char* kShaderUse = "grass";
// This package's grass.shader (its GUID comes from its path in the package).
constexpr const char* kShaderGuid = "ebf27cb6-efb3-7b1c-2384-d941b131cba8";
// The layer's share below which no grass grows, and from which it grows in
// full. Height Blend lets one layer cover another and leaves the covered one
// a small share (on a beach painted part grass, up to a fifth): the ground
// there shows only the other layer, so grass must not grow on it either.
constexpr float kGrowsFrom = 0.3f;
constexpr float kGrowsFully = 0.6f;
// The blocks each ring is cut into, about this many metres across: only those
// the camera sees are drawn. Smaller leaves out more and makes more runs to
// draw. Blocks whose middle is within this many blocks of the camera's come
// first in the mesh, the rest in order round it, so what a view sees is a few
// runs of indices: the ones round the camera and a slice of each ring.
constexpr float kBlockMetres[kRings] = { 2.0f, 4.5f, 9.0f };
constexpr float kNearBlocks = 1.5f;
// How close to a cell's edge, in cells, the camera's cell counts as either
// side's (ChooseStanding), and how much less grass than a tuft's place in
// the queue still counts as growing: grass.shader has the last word on both.
constexpr float kCellSlack = 0.001f;
constexpr float kGrowSlack = 0.004f;
// How far a blade reaches past its tuft's cell, as grass.shader stands it:
// its blades' widest and tallest (kWidest, kTallest), a blade's tallest share
// of the height (its clump's 1.25, the patches' 1.4), and how far its tip
// leans out (up to 0.5 of its height) and bends with the wind (up to 1.25).
constexpr float kWidest = 1.6f;
constexpr float kTallest = 1.1f;
constexpr float kTallestShare = 1.25f * 1.4f;
constexpr float kTipReach = 1.75f;

/// True unless all eight corners of the box are beyond one side of the view.
bool BoxSeen(const Deki::Vector3& lo, const Deki::Vector3& hi, const Deki::Mat4& toClip)
{
    uint32_t outside = 0x3F;
    for (int i = 0; i < 8 && outside != 0; ++i)
    {
        const Deki::Vector3 p((i & 1) ? hi.x : lo.x, (i & 2) ? hi.y : lo.y, (i & 4) ? hi.z : lo.z);
        float w = 1.0f;
        const Deki::Vector3 clip = Deki3D::TransformPoint(toClip, p, w);
        const uint32_t beyond = (clip.x < -w ? 1u : 0u) | (clip.x > w ? 2u : 0u) | (clip.y < -w ? 4u : 0u) |
                                (clip.y > w ? 8u : 0u) | (clip.z < -w ? 16u : 0u) | (clip.z > w ? 32u : 0u);
        outside &= beyond;
    }
    return outside == 0;
}

uint64_t Mix(uint64_t hash, const void* data, size_t bytes)
{
    const uint8_t* at = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < bytes; ++i)
    {
        hash = (hash ^ at[i]) * 1099511628211ull;
    }
    return hash;
}

template <typename T>
uint64_t MixValue(uint64_t hash, const T& value)
{
    return Mix(hash, &value, sizeof(value));
}

/// The Terrain the grass grows on: its parent's, else the scene's first.
DekiTerrain::TerrainComponent* TerrainOf(const Deki::Object* owner)
{
    using DekiTerrain::TerrainComponent;
    if (!owner)
    {
        return nullptr;
    }
    for (Deki::Object* parent = owner->GetParent(); parent; parent = parent->GetParent())
    {
        if (TerrainComponent* found = parent->GetComponent<TerrainComponent>())
        {
            return found;
        }
    }
    const Deki::Scene* scene = owner->GetOwnerScene();
    if (!scene)
    {
        return nullptr;
    }
    const auto find = [](const auto& self, Deki::Object* object) -> TerrainComponent*
    {
        if (TerrainComponent* found = object->GetComponent<TerrainComponent>())
        {
            return found;
        }
        for (Deki::Object* child : object->GetChildren())
        {
            if (TerrainComponent* found = self(self, child))
            {
                return found;
            }
        }
        return nullptr;
    };
    for (Deki::Object* root : scene->GetObjects())
    {
        if (TerrainComponent* found = find(find, root))
        {
            return found;
        }
    }
    return nullptr;
}

int ShiftOf(int side)
{
    int shift = 0;
    while ((1 << shift) < side)
    {
        ++shift;
    }
    return shift;
}

void ShapeTexture(Deki3D::Texture3D& texture, const uint8_t* pixels, int width, int height)
{
    texture = Deki3D::Texture3D{};
    texture.pixels = pixels;
    texture.format = Deki3D::TexelFormat::RGBA8888;
    texture.width = static_cast<uint16_t>(width);
    texture.height = static_cast<uint16_t>(height);
    texture.widthShift = static_cast<uint8_t>(ShiftOf(width));
    texture.heightShift = static_cast<uint8_t>(ShiftOf(height));
    texture.filter = Deki::TextureFilter::Bilinear;
    texture.revision = Deki3D::NextRevision();
}

uint8_t Byte(float value)
{
    return static_cast<uint8_t>(std::lround(std::min(std::max(value, 0.0f), 1.0f) * 255.0f));
}

/// How much grass grows where its layer has `share` of the ground: none
/// where the ground does not show the layer, all of it where it does.
float GrowsFor(float share)
{
    const float t = std::min(std::max((share - kGrowsFrom) / (kGrowsFully - kGrowsFrom), 0.0f), 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

// The noise grass.shader reads (uTexture3): its side in texels, and its cells
// a side for the patches (red, 3 m across over grass.shader's kNoiseRepeat of
// 192 m) and for the gusts (green and blue, 12 m).
constexpr int kNoiseSide = 256;
constexpr int kPatchCells = 64;
constexpr int kGustCells = 16;

// One channel of `pixels` (RGBA, `side` a side): value noise of `cells` a
// side that tiles, the cells' values blended smoothly.
void ValueNoise(uint8_t* pixels, int side, int cells, int channel, uint32_t salt)
{
    const auto value = [&](int x, int z)
    {
        uint32_t h = static_cast<uint32_t>((x % cells + cells) % cells) * 73856093u ^
                     static_cast<uint32_t>((z % cells + cells) % cells) * 19349663u ^ salt;
        h ^= h >> 13;
        h *= 0x5bd1e995u;
        h ^= h >> 15;
        return static_cast<float>(h & 1023u) / 1023.0f;
    };
    const float per = static_cast<float>(side) / static_cast<float>(cells);
    for (int z = 0; z < side; ++z)
    {
        for (int x = 0; x < side; ++x)
        {
            const float fx = (static_cast<float>(x) + 0.5f) / per - 0.5f;
            const float fz = (static_cast<float>(z) + 0.5f) / per - 0.5f;
            const int cx = static_cast<int>(std::floor(fx));
            const int cz = static_cast<int>(std::floor(fz));
            float tx = fx - static_cast<float>(cx);
            float tz = fz - static_cast<float>(cz);
            tx = tx * tx * (3.0f - 2.0f * tx);
            tz = tz * tz * (3.0f - 2.0f * tz);
            const float a = value(cx, cz) + (value(cx + 1, cz) - value(cx, cz)) * tx;
            const float b = value(cx, cz + 1) + (value(cx + 1, cz + 1) - value(cx, cz + 1)) * tx;
            pixels[(static_cast<size_t>(z) * side + x) * 4 + channel] = Byte(a + (b - a) * tz);
        }
    }
}

}  // namespace

GrassComponent::GrassComponent()
{
    shader.guid = kShaderGuid;
    m_Mesh.layout = Deki3D::LayoutPNTC();
    m_Mesh.indexBytes = 4;
    m_Mesh.submeshes = &m_Part;
    m_Mesh.submeshCount = 1;
    m_Part.materialIndex = 0;
    m_Material.doubleSided = true;
    m_Material.shaderUse = kShaderUse;
}

GrassComponent::~GrassComponent() = default;

bool GrassComponent::BuildField(DekiTerrain::TerrainComponent& terrain)
{
    const float size = terrain.Size();
    if (!(size > 0.0f))
    {
        return false;
    }
    const size_t texels = static_cast<size_t>(kField) * kField;
    if (!m_FieldPixels.Allocate(texels * 4, Deki::Memory::External) ||
        !m_ColourPixels.Allocate(texels * 8, Deki::Memory::External))
    {
        return false;
    }
    const int32_t maskIndex = mask.empty() ? -1 : terrain.FindMask(mask.c_str());
    const bool masked = !mask.empty();
    std::vector<float> heights(texels);
    std::vector<float> shares(16);
    float lowest = 1e30f;
    float highest = -1e30f;
    uint8_t* field = m_FieldPixels.Data();
    uint8_t* colour = m_ColourPixels.Data();
    for (int z = 0; z < kField; ++z)
    {
        for (int x = 0; x < kField; ++x)
        {
            const float wx = (static_cast<float>(x) + 0.5f) / kField * size - size * 0.5f;
            const float wz = (static_cast<float>(z) + 0.5f) / kField * size - size * 0.5f;
            const size_t at = static_cast<size_t>(z) * kField + x;
            const float h = terrain.HeightAt(wx, wz);
            heights[at] = h;
            lowest = std::min(lowest, h);
            highest = std::max(highest, h);
            float grows = 1.0f;
            if (layer >= 0)
            {
                std::fill(shares.begin(), shares.end(), 0.0f);
                terrain.LayersAt(wx, wz, shares.data(), static_cast<int32_t>(shares.size()));
                grows =
                    GrowsFor(layer < static_cast<int32_t>(shares.size()) ? shares[static_cast<size_t>(layer)] : 0.0f);
            }
            if (masked)
            {
                grows *= maskIndex >= 0 ? terrain.MaskAt(maskIndex, wx, wz) : 0.0f;
            }
            float rgb[3];
            terrain.ColourAt(wx, wz, rgb);
            field[at * 4 + 2] = Byte(grows);
            field[at * 4 + 3] = 255;
            // The ground's own colour on the left, for the blades' roots;
            // the blades' colour on the right, worked out below.
            uint8_t* own = colour + (static_cast<size_t>(z) * kField * 2 + x) * 4;
            for (int c = 0; c < 3; ++c)
            {
                own[c] = Byte(rgb[c]);
                own[kField * 4 + c] = own[c];
            }
            own[3] = 255;
            own[kField * 4 + 3] = 255;
        }
    }
    // Where little grass grows the ground is another layer's colour (sand,
    // earth): the blades there take the colour of the ground where grass
    // grows most, so they stay grass, while their roots keep the ground's.
    double sum[3] = { 0.0, 0.0, 0.0 };
    double weight = 0.0;
    for (size_t at = 0; at < texels; ++at)
    {
        const double w = field[at * 4 + 2] > 230 ? 1.0 : 0.0;
        for (int c = 0; c < 3; ++c)
        {
            sum[c] += w * colour[(at / kField * kField * 2 + at % kField) * 4 + c];
        }
        weight += w;
    }
    if (weight > 0.0)
    {
        for (size_t at = 0; at < texels; ++at)
        {
            const float g = field[at * 4 + 2] / 255.0f;
            const float own = std::min(std::max((g - 0.35f) / 0.5f, 0.0f), 1.0f);
            uint8_t* blade = colour + (at / kField * kField * 2 + kField + at % kField) * 4;
            for (int c = 0; c < 3; ++c)
            {
                const float typical = static_cast<float>(sum[c] / weight);
                blade[c] = static_cast<uint8_t>(std::lround(typical + (blade[c] - typical) * own));
            }
        }
    }
    if (!m_HeightSquares.Allocate(static_cast<size_t>(kSquares) * kSquares * 2, Deki::Memory::External))
    {
        return false;
    }
    for (int sz = 0; sz < kSquares; ++sz)
    {
        for (int sx = 0; sx < kSquares; ++sx)
        {
            float low = 1e30f;
            float high = -1e30f;
            for (int z = sz * kSquareTexels; z < (sz + 1) * kSquareTexels; ++z)
            {
                for (int x = sx * kSquareTexels; x < (sx + 1) * kSquareTexels; ++x)
                {
                    const float h = heights[static_cast<size_t>(z) * kField + x];
                    low = std::min(low, h);
                    high = std::max(high, h);
                }
            }
            m_HeightSquares[(static_cast<size_t>(sz) * kSquares + sx) * 2] = low;
            m_HeightSquares[(static_cast<size_t>(sz) * kSquares + sx) * 2 + 1] = high;
        }
    }
    const float range = std::max(highest - lowest, 1e-3f);
    for (size_t at = 0; at < texels; ++at)
    {
        const uint32_t level = static_cast<uint32_t>(std::lround((heights[at] - lowest) / range * 65535.0f));
        field[at * 4 + 0] = static_cast<uint8_t>(level >> 8);
        field[at * 4 + 1] = static_cast<uint8_t>(level & 255u);
    }
    ShapeTexture(m_Field, field, kField, kField);
    ShapeTexture(m_Colour, colour, kField * 2, kField);
    m_Size = size;
    m_Lowest = lowest;
    m_Range = range;
    return true;
}

bool GrassComponent::BuildNoise()
{
    if (!m_NoisePixels.Allocate(static_cast<size_t>(kNoiseSide) * kNoiseSide * 4, Deki::Memory::External))
    {
        return false;
    }
    std::memset(m_NoisePixels.Data(), 255, m_NoisePixels.Count());
    ValueNoise(m_NoisePixels.Data(), kNoiseSide, kPatchCells, 0, 0x1234567u);
    ValueNoise(m_NoisePixels.Data(), kNoiseSide, kGustCells, 1, 0x89abcdeu);
    ValueNoise(m_NoisePixels.Data(), kNoiseSide, kGustCells, 2, 0x2468aceu);
    ShapeTexture(m_Noise, m_NoisePixels.Data(), kNoiseSide, kNoiseSide);
    return true;
}

bool GrassComponent::BuildMesh()
{
    const float near = std::max(spacing, 0.05f);
    const int perTuft = std::min(std::max(blades, 1), 12);
    struct Tuft
    {
        int i, j, ring;
        int ti, tj;   // its block, in blocks across the ring
        bool curved;  // its blades have five corners
    };
    const auto bladesOf = [&](int ring)
    { return std::max(1, static_cast<int>(std::lround(perTuft * kRingBlades[ring]))); };
    std::vector<Tuft> tufts;
    int tileCells[kRings];
    // Where each ring hands the grass on to the next.
    const auto handsOn = [&](int ring)
    { return ring + 1 < kRings ? kAllStand * radius * kRingCells[ring + 1] : radius; };
    for (int ring = 0; ring < kRings; ++ring)
    {
        const float cell = near * kRingCells[ring];
        tileCells[ring] = std::max(1, static_cast<int>(std::lround(kBlockMetres[ring] / cell)));
        const auto tileOf = [&](int at) { return at >= 0 ? at / tileCells[ring] : -((-at - 1) / tileCells[ring]) - 1; };
        // A tuft sits anywhere in its cell, and the camera anywhere in its
        // own.
        const float from = ring > 0 ? handsOn(ring - 1) - cell * 2.0f : 0.0f;
        const float reach = handsOn(ring) + cell * 2.0f;
        const int across = static_cast<int>(std::ceil(reach / cell));
        for (int j = -across; j <= across; ++j)
        {
            for (int i = -across; i <= across; ++i)
            {
                const float d = std::sqrt(static_cast<float>(i * i + j * j)) * cell;
                if (d <= reach && d >= from)
                {
                    // Curved out to where grass.shader has straightened them,
                    // wherever in its cell a tuft and the camera are.
                    const bool curved = ring == 0 && d < kCurvedTo * kAllStand * radius + cell * 2.0f;
                    tufts.push_back({ i, j, ring, tileOf(i), tileOf(j), curved });
                }
            }
        }
    }

    // The blocks: the tufts gathered by ring and block, then the blocks put
    // in their order (kNearBlocks).
    std::sort(tufts.begin(), tufts.end(), [](const Tuft& a, const Tuft& b)
              { return a.ring != b.ring ? a.ring < b.ring : (a.tj != b.tj ? a.tj < b.tj : a.ti < b.ti); });
    struct Gathered
    {
        Block block;
        size_t first, count;  // its tufts, in `tufts`
        bool nearest;
        float angle;
    };
    std::vector<Gathered> gathered;
    for (size_t t = 0; t < tufts.size(); ++t)
    {
        const Tuft& tuft = tufts[t];
        if (t == 0 || tufts[t - 1].ring != tuft.ring || tufts[t - 1].ti != tuft.ti || tufts[t - 1].tj != tuft.tj)
        {
            Gathered next{};
            next.block.ring = tuft.ring;
            next.block.i0 = next.block.i1 = tuft.i;
            next.block.j0 = next.block.j1 = tuft.j;
            next.first = t;
            gathered.push_back(next);
        }
        Gathered& at = gathered.back();
        at.block.i0 = std::min(at.block.i0, tuft.i);
        at.block.i1 = std::max(at.block.i1, tuft.i);
        at.block.j0 = std::min(at.block.j0, tuft.j);
        at.block.j1 = std::max(at.block.j1, tuft.j);
        ++at.count;
    }
    for (Gathered& at : gathered)
    {
        const float cell = near * kRingCells[at.block.ring];
        const float x = (static_cast<float>(at.block.i0 + at.block.i1) * 0.5f + 0.5f) * cell;
        const float z = (static_cast<float>(at.block.j0 + at.block.j1) * 0.5f + 0.5f) * cell;
        at.nearest = std::sqrt(x * x + z * z) < kBlockMetres[at.block.ring] * kNearBlocks;
        at.angle = std::atan2(z, x);
    }
    std::stable_sort(gathered.begin(), gathered.end(),
                     [](const Gathered& a, const Gathered& b)
                     {
                         if (a.block.ring != b.block.ring)
                         {
                             return a.block.ring < b.block.ring;
                         }
                         if (a.nearest != b.nearest)
                         {
                             return a.nearest;
                         }
                         return a.angle < b.angle;
                     });

    size_t corners = 0;
    size_t indices = 0;
    for (const Tuft& tuft : tufts)
    {
        corners += static_cast<size_t>(bladesOf(tuft.ring)) * (tuft.curved ? kCurvedCorners : kPlainCorners);
        indices += static_cast<size_t>(bladesOf(tuft.ring)) * (tuft.curved ? 9 : 3);
    }
    // The tufts that stand at once are a share of them all: fewer the
    // further out, and only those the view sees. Half of the mesh holds
    // them; a view that sees more draws the blocks whole (ChooseStanding).
    if (!m_Vertices.Allocate(corners, Deki::Memory::External) || !m_Indices.Allocate(indices, Deki::Memory::External) ||
        !m_Blocks.Allocate(gathered.size(), Deki::Memory::External) ||
        !m_SeenBlocks.Allocate(gathered.size(), Deki::Memory::External) ||
        !m_Tufts.Allocate(tufts.size(), Deki::Memory::External) ||
        !m_StandingVertices.Allocate(corners / 2 + kCurvedCorners, Deki::Memory::External) ||
        !m_StandingIndices.Allocate(indices / 2 + 9, Deki::Memory::External))
    {
        return false;
    }
    for (int ring = 0; ring < kRings; ++ring)
    {
        m_BladesOf[ring] = bladesOf(ring);
    }
    Deki3D::VertexPNTC* vertex = m_Vertices.Data();
    uint32_t* index = m_Indices.Data();
    uint32_t next = 0;
    // What every corner carries: its tuft's cell and ring (position), the
    // ground's measures (normal), which blade and which corner of it (uv), and
    // the blades a tuft in each ring (red, green, blue), so a blade the next
    // ring has not got thins out before it.
    const Deki::Vector3 ground(m_Size, m_Lowest, m_Range);
    const uint32_t colour = 0xFF000000u | static_cast<uint32_t>(bladesOf(0)) | static_cast<uint32_t>(bladesOf(1)) << 8 |
                            static_cast<uint32_t>(bladesOf(2)) << 16;
    uint32_t bladeCount = 0;
    uint32_t indexAt = 0;
    uint32_t tuftAt = 0;
    for (size_t b = 0; b < gathered.size(); ++b)
    {
        Block& block = m_Blocks[b];
        block = gathered[b].block;
        block.firstIndex = indexAt;
        block.firstTuft = tuftAt;
        block.tuftCount = static_cast<uint32_t>(gathered[b].count);
        for (size_t t = gathered[b].first; t < gathered[b].first + gathered[b].count; ++t)
        {
            const Tuft& tuft = tufts[t];
            const int count = bladesOf(tuft.ring);
            GrassComponent::Tuft& kept = m_Tufts[tuftAt++];
            kept.i = static_cast<int16_t>(tuft.i);
            kept.j = static_cast<int16_t>(tuft.j);
            kept.ring = static_cast<uint8_t>(tuft.ring);
            kept.curved = tuft.curved ? 1 : 0;
            kept.firstVertex = next;
            for (int blade = 0; blade < count; ++blade)
            {
                const uint32_t first = next;
                const int cornerCount = tuft.curved ? kCurvedCorners : kPlainCorners;
                const int* roles = tuft.curved ? kCurvedRoles : kPlainRoles;
                for (int c = 0; c < cornerCount; ++c)
                {
                    Deki3D::VertexPNTC& v = vertex[next++];
                    v.position = Deki::Vector3(static_cast<float>(tuft.i), static_cast<float>(tuft.ring),
                                               static_cast<float>(tuft.j));
                    v.normal = ground;
                    v.u = static_cast<float>(blade);
                    v.v = static_cast<float>(roles[c]);
                    v.color = colour;
                }
                if (tuft.curved)
                {
                    for (uint32_t corner : kCurvedIndices)
                    {
                        *index++ = first + corner;
                    }
                    indexAt += 9;
                }
                else
                {
                    *index++ = first;
                    *index++ = first + 1;
                    *index++ = first + 2;
                    indexAt += 3;
                }
            }
            bladeCount += static_cast<uint32_t>(count);
        }
        block.indexCount = indexAt - block.firstIndex;
    }
    m_IndexCount = static_cast<uint32_t>(indices);
    m_Blades = bladeCount;
    m_Mesh.vertices = m_Vertices.Data();
    m_Mesh.vertexCount = static_cast<uint32_t>(corners);
    m_Mesh.indices = m_Indices.Data();
    m_Mesh.indexCount = m_IndexCount;
    m_Part.firstIndex = 0;
    m_Part.indexCount = m_IndexCount;
    m_Mesh.revision = Deki3D::NextRevision();
    return true;
}

void GrassComponent::SetUpMesh()
{
    Deki3D::MeshComponent* mesh = GetOwner() ? GetOwner()->GetComponent<Deki3D::MeshComponent>() : nullptr;
    if (!mesh)
    {
        return;
    }
    // The Mesh's shader draws every material of its source (Mesh3DPass): this
    // package's, unless one of the user's own is set.
    if (!mesh->shader.HasGuid() && shader.HasGuid())
    {
        mesh->shader.guid = shader.guid;
        mesh->shader.ptr = nullptr;
        mesh->shader.loadAttempted = false;
    }
    mesh->castShadows = false;
    // Its blades would lie flat in a mirror (grass.shader): none is drawn
    // there, which spares the mirror every blade's corners.
    mesh->inMirror = false;
    const Deki::Vector3 params(std::max(spacing, 0.05f), std::max(radius, 1.0f), std::max(height, 0.01f));
    if (mesh->shaderParams != params)
    {
        mesh->shaderParams = params;
    }
    // Red and green: which way the wind blows (x and z, 0 to 1 for -1 to 1),
    // the scene's (a Sky's, so the grass bends the way the clouds go) else a
    // steady one; blue: how hard, Wind times the scene's; alpha: how wide a
    // blade is, 1 for 0.3 m.
    Deki3D::Wind3D blowing;
    Deki3D::SceneWind(GetOwner(), blowing);
    const Deki::Color colour(Byte(blowing.towardX * 0.5f + 0.5f), Byte(blowing.towardZ * 0.5f + 0.5f),
                             Byte(wind * blowing.strength), Byte(width / 0.3f));
    if (mesh->shaderColor.r != colour.r || mesh->shaderColor.g != colour.g || mesh->shaderColor.b != colour.b ||
        mesh->shaderColor.a != colour.a)
    {
        mesh->shaderColor = colour;
    }
}

const Deki3D::Mesh3D* GrassComponent::ProvideMesh()
{
    DekiTerrain::TerrainComponent* terrain = TerrainOf(GetOwner());
    if (!terrain)
    {
        return nullptr;
    }
    uint64_t fieldKey = 14695981039346656037ull;
    fieldKey = MixValue(fieldKey, terrain);
    fieldKey = MixValue(fieldKey, terrain->Revision());
    fieldKey = MixValue(fieldKey, layer);
    fieldKey = Mix(fieldKey, mask.data(), mask.size());
    if (fieldKey != m_FieldKey)
    {
        if (!BuildField(*terrain))
        {
            return nullptr;
        }
        m_FieldKey = fieldKey;
    }
    if (!m_Noise.Valid() && !BuildNoise())
    {
        return nullptr;
    }
    uint64_t meshKey = 14695981039346656037ull;
    meshKey = MixValue(meshKey, radius);
    meshKey = MixValue(meshKey, spacing);
    meshKey = MixValue(meshKey, blades);
    meshKey = MixValue(meshKey, m_Size);
    meshKey = MixValue(meshKey, m_Lowest);
    meshKey = MixValue(meshKey, m_Range);
    if (meshKey != m_MeshKey)
    {
        if (!BuildMesh())
        {
            return nullptr;
        }
        m_MeshKey = meshKey;
    }
    // All of it, to whoever asks without a view.
    m_Mesh.submeshes = &m_Part;
    m_Mesh.submeshCount = 1;
    SetUpMesh();
    if (wind > 0.0f)
    {
        Deki::Time::NoteTimeDrivenFrame();  // blades that sway need the next frame drawn
    }
    return &m_Mesh;
}

const Deki3D::Mesh3D* GrassComponent::ProvideMeshSeen(const Deki3D::MeshView& view, float pixelsAcross)
{
    (void)pixelsAcross;
    const Deki3D::Mesh3D* mesh = ProvideMesh();
    if (mesh)
    {
        // The square round the eye, where the shader puts the blades.
        const float reach = std::max(radius, 1.0f) + std::max(spacing, 0.05f) * kRingCells[kRings - 1] * 2.0f;
        m_Mesh.boundsMin = Deki::Vector3(view.eye.x - reach, m_Lowest - 1.0f, view.eye.z - reach);
        m_Mesh.boundsMax =
            Deki::Vector3(view.eye.x + reach, m_Lowest + m_Range + height * 1.5f + 1.0f, view.eye.z + reach);
        FindSeenBlocks(view);
        if (ChooseStanding(view))
        {
            m_Standing.boundsMin = m_Mesh.boundsMin;
            m_Standing.boundsMax = m_Mesh.boundsMax;
            return &m_Standing;
        }
        ChooseParts();
    }
    return mesh;
}

void GrassComponent::FindSeenBlocks(const Deki3D::MeshView& view)
{
    // A block's box: the cells its tufts stand in round the camera's cell,
    // grown by as far as their blades reach, from the lowest ground to the
    // highest plus the tallest blade.
    const float fine = std::max(spacing, 0.05f);
    float reach[kRings];
    float top = 0.0f;
    for (int ring = 0; ring < kRings; ++ring)
    {
        // How far apart the tufts that stand are, at most, where this ring
        // draws (grass.shader's `apart`): the blades are widened and made
        // taller by it. They spread over the furthest ring's cell at most
        // (grass.shader's `spread`, for a tuft kept out to the radius).
        const float apart = kRingCells[std::min(ring + 1, kRings - 1)];
        const float ringTall = 1.0f + (kTallest - 1.0f) * (apart - 1.0f) / (kRingCells[kRings - 1] - 1.0f);
        const float tallest = std::max(height, 0.01f) * ringTall * kTallestShare;
        reach[ring] = 0.55f * fine * kRingCells[kRings - 1] + tallest * kTipReach + width * kWidest * 0.6f;
        top = std::max(top, tallest);
    }
    // The ground's lowest and highest under a box, from the squares it
    // touches (and a texel round them, as the GPU reads between texels).
    const float texelsPerMetre = static_cast<float>(kField) / std::max(m_Size, 1e-3f);
    const auto squareOf = [&](float metres)
    {
        const float texel = (metres + m_Size * 0.5f) * texelsPerMetre - 0.5f;
        return std::min(std::max(static_cast<int>(std::floor(texel / kSquareTexels)), 0), kSquares - 1);
    };
    const auto groundUnder = [&](const Deki::Vector3& lo, const Deki::Vector3& hi, float& low, float& high)
    {
        const float texel = 1.0f / texelsPerMetre;
        const int x0 = squareOf(lo.x - texel);
        const int x1 = squareOf(hi.x + texel);
        const int z0 = squareOf(lo.z - texel);
        const int z1 = squareOf(hi.z + texel);
        low = 1e30f;
        high = -1e30f;
        for (int z = z0; z <= z1; ++z)
        {
            for (int x = x0; x <= x1; ++x)
            {
                low = std::min(low, m_HeightSquares[(static_cast<size_t>(z) * kSquares + x) * 2]);
                high = std::max(high, m_HeightSquares[(static_cast<size_t>(z) * kSquares + x) * 2 + 1]);
            }
        }
    };
    m_SeenCount = 0;
    for (size_t b = 0; b < m_Blocks.Count(); ++b)
    {
        const Block& block = m_Blocks[b];
        const float cell = fine * kRingCells[block.ring];
        const float cellX = std::floor(view.eye.x / cell);
        const float cellZ = std::floor(view.eye.z / cell);
        const float r = reach[block.ring];
        Deki::Vector3 lo((cellX + static_cast<float>(block.i0)) * cell - r, 0.0f,
                         (cellZ + static_cast<float>(block.j0)) * cell - r);
        Deki::Vector3 hi((cellX + static_cast<float>(block.i1) + 1.0f) * cell + r, 0.0f,
                         (cellZ + static_cast<float>(block.j1) + 1.0f) * cell + r);
        groundUnder(lo, hi, lo.y, hi.y);
        lo.y -= 0.1f;
        hi.y += top + 0.1f;
        if (block.indexCount != 0 && BoxSeen(lo, hi, view.toClip))
        {
            m_SeenBlocks[m_SeenCount++] = static_cast<uint32_t>(b);
        }
    }
}

// The blocks seen as runs of the mesh's indices: every tuft of them, for the
// GPU to find the ones that stand. For a view that sees more tufts standing
// than ChooseStanding has room for.
void GrassComponent::ChooseParts()
{
    uint16_t parts = 0;
    for (uint32_t seen = 0; seen < m_SeenCount; ++seen)
    {
        const Block& block = m_Blocks[m_SeenBlocks[seen]];
        Deki3D::Submesh3D* last = parts > 0 ? &m_Seen[parts - 1] : nullptr;
        if (last && last->firstIndex + last->indexCount == block.firstIndex)
        {
            last->indexCount += block.indexCount;
        }
        else if (parts < kMostParts)
        {
            m_Seen[parts] = Deki3D::Submesh3D{};
            m_Seen[parts].firstIndex = block.firstIndex;
            m_Seen[parts].indexCount = block.indexCount;
            ++parts;
        }
        else
        {
            // Too many runs: the last takes this block and those between.
            last->indexCount = block.firstIndex + block.indexCount - last->firstIndex;
        }
    }
    if (parts == 0)
    {
        // None seen: one empty part, as no parts at all would draw the whole.
        m_Seen[0] = Deki3D::Submesh3D{};
        parts = 1;
    }
    m_Mesh.submeshes = m_Seen;
    m_Mesh.submeshCount = parts;
}

// The tufts that stand in the blocks seen (GrassStand.h), their corners
// copied out of the mesh one after another: what the GPU is given to draw.
// False when none stands, or more than there is room for: ChooseParts draws
// the blocks then.
bool GrassComponent::ChooseStanding(const Deki3D::MeshView& view)
{
    const size_t texels = static_cast<size_t>(kField) * kField;
    if (m_SeenCount == 0 || m_FieldPixels.Count() < texels * 4 || !(m_Size > 0.0f))
    {
        return false;
    }
    const float fine = std::max(spacing, 0.05f);
    const float far = std::max(radius, 1.0f);
    // The camera's cell in each ring's grid, as grass.shader works it out.
    // Right at a cell's edge the two may round to either side: there a
    // tuft's place counts for both cells.
    struct Cells
    {
        int32_t x[2];
        int32_t z[2];
        int xs;
        int zs;
    };
    Cells cells[kRings];
    const auto cellsOf = [](float at, int32_t* out)
    {
        out[0] = static_cast<int32_t>(std::floor(at));
        const int32_t above = static_cast<int32_t>(std::floor(at + kCellSlack));
        const int32_t below = static_cast<int32_t>(std::floor(at - kCellSlack));
        out[1] = above != out[0] ? above : below;
        return out[1] != out[0] ? 2 : 1;
    };
    for (int ring = 0; ring < kRings; ++ring)
    {
        const float cell = fine * kRingCells[ring];
        cells[ring].xs = cellsOf(view.eye.x / cell, cells[ring].x);
        cells[ring].zs = cellsOf(view.eye.z / cell, cells[ring].z);
    }
    // Whether any grass grows within the tuft's reach for its place in the
    // queue (grass.shader: a blade grows where the field's blue is over it):
    // the most of the field's texels the GPU reads from, between which it
    // blends, anywhere a blade of the tuft may stand.
    const uint8_t* field = m_FieldPixels.Data();
    const float texelsPerMetre = static_cast<float>(kField) / m_Size;
    const auto texelOf = [&](float metres, int more)
    {
        const int texel = static_cast<int>(std::floor((metres + m_Size * 0.5f) * texelsPerMetre - 0.5f)) + more;
        return std::min(std::max(texel, 0), kField - 1);
    };
    const auto grows = [&](const StandingTuft& tuft)
    {
        const int x0 = texelOf(tuft.x - tuft.reach, 0);
        const int x1 = texelOf(tuft.x + tuft.reach, 1);
        const int z0 = texelOf(tuft.z - tuft.reach, 0);
        const int z1 = texelOf(tuft.z + tuft.reach, 1);
        uint8_t most = 0;
        for (int z = z0; z <= z1; ++z)
        {
            for (int x = x0; x <= x1; ++x)
            {
                most = std::max(most, field[(static_cast<size_t>(z) * kField + x) * 4 + 2]);
            }
        }
        return tuft.queue <= static_cast<float>(most) * (1.0f / 255.0f) + kGrowSlack;
    };
    Deki3D::VertexPNTC* vertices = m_StandingVertices.Data();
    uint32_t* indices = m_StandingIndices.Data();
    uint32_t vertexAt = 0;
    uint32_t indexAt = 0;
    for (uint32_t seen = 0; seen < m_SeenCount; ++seen)
    {
        const Block& block = m_Blocks[m_SeenBlocks[seen]];
        const Cells& here = cells[block.ring];
        for (uint32_t t = block.firstTuft; t < block.firstTuft + block.tuftCount; ++t)
        {
            const Tuft& tuft = m_Tufts[t];
            bool stands = false;
            for (int a = 0; a < here.xs && !stands; ++a)
            {
                for (int b = 0; b < here.zs && !stands; ++b)
                {
                    StandingTuft at;
                    stands = TuftStands(tuft.ring, here.x[a] + tuft.i, here.z[b] + tuft.j, view.eye.x, view.eye.z, fine,
                                        far, at) &&
                             grows(at);
                }
            }
            if (!stands)
            {
                continue;
            }
            const uint32_t blades = static_cast<uint32_t>(m_BladesOf[tuft.ring]);
            const uint32_t bladeCorners = tuft.curved ? kCurvedCorners : kPlainCorners;
            const uint32_t bladeIndices = tuft.curved ? 9u : 3u;
            if (vertexAt + blades * bladeCorners > m_StandingVertices.Count() ||
                indexAt + blades * bladeIndices > m_StandingIndices.Count())
            {
                return false;
            }
            std::memcpy(vertices + vertexAt, m_Vertices.Data() + tuft.firstVertex,
                        static_cast<size_t>(blades) * bladeCorners * sizeof(Deki3D::VertexPNTC));
            for (uint32_t blade = 0; blade < blades; ++blade)
            {
                const uint32_t first = vertexAt + blade * bladeCorners;
                if (tuft.curved)
                {
                    for (uint32_t corner : kCurvedIndices)
                    {
                        indices[indexAt++] = first + corner;
                    }
                }
                else
                {
                    indices[indexAt++] = first;
                    indices[indexAt++] = first + 1;
                    indices[indexAt++] = first + 2;
                }
            }
            vertexAt += blades * bladeCorners;
        }
    }
    if (indexAt == 0)
    {
        m_SeenCount = 0;
        return false;
    }
    m_Standing.layout = m_Mesh.layout;
    m_Standing.indexBytes = m_Mesh.indexBytes;
    m_Standing.vertices = vertices;
    m_Standing.vertexCount = vertexAt;
    m_Standing.indices = indices;
    m_Standing.indexCount = indexAt;
    m_Standing.revision = 0;
    m_StandingPart = Deki3D::Submesh3D{};
    m_StandingPart.indexCount = indexAt;
    m_Standing.submeshes = &m_StandingPart;
    m_Standing.submeshCount = 1;
    return true;
}

const Deki3D::Material3D* GrassComponent::ProvideMaterials(uint16_t& outCount)
{
    m_Material.shaderTextures[0] = m_Field.Valid() ? &m_Field : nullptr;
    m_Material.shaderTextures[1] = m_Colour.Valid() ? &m_Colour : nullptr;
    m_Material.shaderTextures[2] = m_Noise.Valid() ? &m_Noise : nullptr;
    outCount = 1;
    return &m_Material;
}

}  // namespace DekiGrass
