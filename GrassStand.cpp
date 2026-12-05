#include "GrassStand.h"

#include <algorithm>
#include <cmath>

namespace DekiGrass
{
namespace
{

// How much further than grass.shader's own sums a tuft still counts as
// standing: in metres at a ring's edge, and as a share where it thins out.
constexpr float kEdgeSlack = 0.01f;
constexpr float kThinSlack = 0.001f;

struct Bits
{
    uint32_t x;
    uint32_t y;
};

// grass.shader's Pcg2.
Bits Pcg2(uint32_t x, uint32_t y)
{
    x = x * 1664525u + 1013904223u;
    y = y * 1664525u + 1013904223u;
    x += y * 1664525u;
    y += x * 1664525u;
    x ^= x >> 16u;
    y ^= y >> 16u;
    x += y * 1664525u;
    y += x * 1664525u;
    x ^= x >> 16u;
    y ^= y >> 16u;
    return Bits{ x, y };
}

// grass.shader's ByteOf and the two halves of HalvesOf.
float ByteOf(uint32_t bits, uint32_t at)
{
    return (static_cast<float>((bits >> (at * 8u)) & 255u) + 0.5f) * (1.0f / 256.0f);
}

float LowHalf(uint32_t bits)
{
    return (static_cast<float>(bits & 65535u) + 0.5f) * (1.0f / 65536.0f);
}

float HighHalf(uint32_t bits)
{
    return (static_cast<float>(bits >> 16u) + 0.5f) * (1.0f / 65536.0f);
}

// A whole-number division rounded down, as floor(a / b) is for a below 0.
int32_t FloorDiv(int32_t a, int32_t b)
{
    return a >= 0 ? a / b : -((-a - 1) / b) - 1;
}

// grass.shader's Keeper: which of a cell's finer cells, `across` x `across`
// of them, keeps its tuft in the ring further out.
void Keeper(int32_t cellX, int32_t cellZ, int level, int across, int32_t& keepX, int32_t& keepZ)
{
    const Bits bits = Pcg2(static_cast<uint32_t>(cellX) + static_cast<uint32_t>(level) * 7919u,
                           static_cast<uint32_t>(cellZ) + static_cast<uint32_t>(level) * 104729u);
    const float span = static_cast<float>(across) - 0.001f;
    keepX = static_cast<int32_t>(std::floor(LowHalf(bits.x) * span));
    keepZ = static_cast<int32_t>(std::floor(HighHalf(bits.x) * span));
}

// grass.shader's Keeps: whether the cell is the keeper of the cell it lies
// in, `across` times coarser.
bool Keeps(int32_t cellX, int32_t cellZ, int level, int across)
{
    const int32_t parentX = FloorDiv(cellX, across);
    const int32_t parentZ = FloorDiv(cellZ, across);
    int32_t keepX = 0;
    int32_t keepZ = 0;
    Keeper(parentX, parentZ, level, across, keepX, keepZ);
    return keepX == cellX - parentX * across && keepZ == cellZ - parentZ * across;
}

float Lerp(float a, float b, float t)
{
    return a + (b - a) * t;
}

}  // namespace

bool TuftStands(int ring, int32_t cellX, int32_t cellZ, float eyeX, float eyeZ, float fine, float radius,
                StandingTuft& out)
{
    // The tuft's cell on the nearest ring's grid, and how many rings' edges
    // it carries on past (2: out to the radius).
    const int across1 = static_cast<int>(kRingCells[1] / kRingCells[0]);
    const int across2 = static_cast<int>(kRingCells[2] / kRingCells[1]);
    int kept = 0;
    int32_t keepX = 0;
    int32_t keepZ = 0;
    if (ring == 2)
    {
        Keeper(cellX, cellZ, 2, across2, keepX, keepZ);
        cellX = cellX * across2 + keepX;
        cellZ = cellZ * across2 + keepZ;
        kept = 2;
    }
    else if (ring == 1)
    {
        kept = Keeps(cellX, cellZ, 2, across2) ? 2 : 1;
    }
    if (ring >= 1)
    {
        Keeper(cellX, cellZ, 1, across1, keepX, keepZ);
        cellX = cellX * across1 + keepX;
        cellZ = cellZ * across1 + keepZ;
    }
    else if (Keeps(cellX, cellZ, 1, across1))
    {
        kept = Keeps(FloorDiv(cellX, across1), FloorDiv(cellZ, across1), 2, across2) ? 2 : 1;
    }
    out.cellX = cellX;
    out.cellZ = cellZ;
    out.kept = kept;
    const Bits tuft = Pcg2(static_cast<uint32_t>(cellX), static_cast<uint32_t>(cellZ));
    out.x = (static_cast<float>(cellX) + ByteOf(tuft.x, 0u)) * fine;
    out.z = (static_cast<float>(cellZ) + ByteOf(tuft.x, 1u)) * fine;
    out.queue = LowHalf(tuft.y);
    const float spread = kept >= 2 ? kRingCells[2] : (kept >= 1 ? kRingCells[1] : kRingCells[0]);
    out.reach = fine * spread * 0.55f;
    const float dx = out.x - eyeX;
    const float dz = out.z - eyeZ;
    const float d = std::sqrt(dx * dx + dz * dz);

    // Drawn by this ring from where the ring before hands it on to where
    // this one hands it on.
    const float allStand = kAllStand * radius;
    const float from = ring == 0 ? -1.0f : allStand * kRingCells[ring];
    const float upTo = ring == 2 ? radius : allStand * kRingCells[ring + 1];
    if (d < from - kEdgeSlack || d >= upTo + kEdgeSlack)
    {
        return false;
    }

    // Thinned out: every tuft stands out to allStand, then fewer by the
    // square of the distance, each in its turn.
    const float lastAll = 1.0f / (kRingCells[1] * kRingCells[1]);
    const float lastFew = 1.0f / (kRingCells[2] * kRingCells[2]);
    const float standing = std::max(allStand * allStand / std::max(d * d, 1e-4f), lastFew);
    const float turnOf = HighHalf(tuft.y);
    const float place = kept >= 2 ? 0.0f : (kept >= 1 ? Lerp(lastFew, lastAll, turnOf) : Lerp(lastAll, 1.0f, turnOf));
    return !(place > 0.0f && standing * (1.0f + kThinSlack) <= place);
}

float CornerOf(int ring, int kept, int blade, int role)
{
    // Two bits, two bits, four bits, and the rest: a float holds it whole.
    return static_cast<float>(ring | kept << 2 | blade << 4 | role << 8);
}

ViewSides SidesOf(const float* toClip)
{
    // A point is in view while its clip x, y and z are between -w and w: w
    // plus or minus a row of the matrix, as a plane.
    const auto row = [&](int r, int c) { return toClip[c * 4 + r]; };
    const int rows[5] = { 0, 0, 1, 1, 2 };
    const float signs[5] = { 1.0f, -1.0f, 1.0f, -1.0f, 1.0f };
    ViewSides sides;
    for (int s = 0; s < 5; ++s)
    {
        for (int c = 0; c < 4; ++c)
        {
            sides.side[s][c] = row(3, c) + signs[s] * row(rows[s], c);
        }
    }
    return sides;
}

bool BoxInView(const ViewSides& sides, float x, float y, float z, float level, float upright)
{
    for (const float* side : sides.side)
    {
        // The box's corner furthest into the side is this far past its middle.
        const float reach = level * (std::fabs(side[0]) + std::fabs(side[2])) + upright * std::fabs(side[1]);
        if (side[0] * x + side[1] * y + side[2] * z + side[3] + reach < 0.0f)
        {
            return false;
        }
    }
    return true;
}

}  // namespace DekiGrass
