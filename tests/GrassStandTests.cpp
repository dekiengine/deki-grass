#include "GrassStand.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

using namespace DekiGrass;

namespace
{

// Tufts 0.1 m apart out to 60 m: every one stands out to 4.8 m, the middle
// ring takes over at 9.6 m and the far one at 28.8 m.
constexpr float kFine = 0.1f;
constexpr float kRadius = 60.0f;
constexpr float kEyeX = 0.33f;
constexpr float kEyeZ = -0.21f;

float FromEye(const StandingTuft& tuft)
{
    return std::hypot(tuft.x - kEyeX, tuft.z - kEyeZ);
}

// The cells of `ring`'s grid whose tufts may lie within `reach` of the eye.
int CellsOut(int ring, float reach)
{
    return static_cast<int>(std::ceil(reach / (kFine * kRingCells[ring]))) + 2;
}

}  // namespace

TEST(GrassStand, EveryTuftStandsNearTheEye)
{
    const float allStand = kAllStand * kRadius;
    const int out = CellsOut(0, allStand);
    int near = 0;
    for (int z = -out; z <= out; ++z)
    {
        for (int x = -out; x <= out; ++x)
        {
            StandingTuft tuft;
            const bool stands = TuftStands(0, x, z, kEyeX, kEyeZ, kFine, kRadius, tuft);
            if (FromEye(tuft) < allStand - 0.05f)
            {
                ++near;
                EXPECT_TRUE(stands) << "cell " << x << ", " << z;
            }
        }
    }
    EXPECT_GT(near, 5000);
}

TEST(GrassStand, ATuftLiesInItsCell)
{
    for (int ring = 0; ring < kRings; ++ring)
    {
        const float cell = kFine * kRingCells[ring];
        for (int z = -20; z <= 20; ++z)
        {
            for (int x = -20; x <= 20; ++x)
            {
                StandingTuft tuft;
                TuftStands(ring, x, z, kEyeX, kEyeZ, kFine, kRadius, tuft);
                EXPECT_GE(tuft.x, static_cast<float>(x) * cell - 1e-4f);
                EXPECT_LE(tuft.x, static_cast<float>(x + 1) * cell + 1e-4f);
                EXPECT_GE(tuft.z, static_cast<float>(z) * cell - 1e-4f);
                EXPECT_LE(tuft.z, static_cast<float>(z + 1) * cell + 1e-4f);
            }
        }
    }
}

// The grass thins out with distance and never moves: a ring's tuft is one of
// the tufts of the ring before, in one of the cells its own cell holds, and
// kept as far out in both. The rest of the ring before's go no further.
TEST(GrassStand, AFarRingsTuftIsANearerRingsOwn)
{
    for (int ring = 1; ring < kRings; ++ring)
    {
        const int across = static_cast<int>(kRingCells[ring] / kRingCells[ring - 1]);
        for (int z = -15; z <= 15; ++z)
        {
            for (int x = -15; x <= 15; ++x)
            {
                StandingTuft far;
                TuftStands(ring, x, z, kEyeX, kEyeZ, kFine, kRadius, far);
                int same = 0;
                for (int j = 0; j < across; ++j)
                {
                    for (int i = 0; i < across; ++i)
                    {
                        StandingTuft near;
                        TuftStands(ring - 1, x * across + i, z * across + j, kEyeX, kEyeZ, kFine, kRadius, near);
                        if (near.x == far.x && near.z == far.z)
                        {
                            ++same;
                            EXPECT_EQ(near.queue, far.queue);
                            EXPECT_EQ(near.kept, far.kept) << "ring " << ring << " cell " << x << ", " << z;
                        }
                        else
                        {
                            EXPECT_EQ(near.kept, ring - 1) << "ring " << ring << " cell " << x << ", " << z;
                        }
                    }
                }
                EXPECT_EQ(same, 1) << "ring " << ring << " cell " << x << ", " << z;
            }
        }
    }
}

// Where one ring hands a tuft on to the next, one of them draws it: never
// both, never neither. Right at the edge both may (the shader has the last
// word there), so the tufts within a few centimetres of one are left out.
TEST(GrassStand, OneRingDrawsATuftKeptFurtherOut)
{
    const float allStand = kAllStand * kRadius;
    for (int ring = 1; ring < kRings; ++ring)
    {
        const float edge = allStand * kRingCells[ring];
        const int across = static_cast<int>(kRingCells[ring] / kRingCells[ring - 1]);
        const int out = CellsOut(ring, edge * 1.3f);
        int nearer = 0;
        int further = 0;
        for (int z = -out; z <= out; ++z)
        {
            for (int x = -out; x <= out; ++x)
            {
                StandingTuft far;
                const bool farStands = TuftStands(ring, x, z, kEyeX, kEyeZ, kFine, kRadius, far);
                const float d = FromEye(far);
                if (d < edge * 0.8f || d > edge * 1.2f || std::fabs(d - edge) < 0.05f)
                {
                    continue;
                }
                bool nearStands = false;
                for (int j = 0; j < across; ++j)
                {
                    for (int i = 0; i < across; ++i)
                    {
                        StandingTuft near;
                        const bool stands =
                            TuftStands(ring - 1, x * across + i, z * across + j, kEyeX, kEyeZ, kFine, kRadius, near);
                        nearStands = nearStands || (stands && near.x == far.x && near.z == far.z);
                    }
                }
                // Before the edge the nearer ring draws it; past it the nearer
                // one never does, and this one does unless it has thinned out
                // (the furthest ring's never do).
                EXPECT_FALSE(nearStands && farStands) << "ring " << ring << " cell " << x << ", " << z << " at " << d;
                EXPECT_EQ(nearStands, d < edge) << "ring " << ring << " cell " << x << ", " << z << " at " << d;
                if (d < edge || ring == kRings - 1)
                {
                    EXPECT_EQ(farStands, d > edge) << "ring " << ring << " cell " << x << ", " << z << " at " << d;
                }
                nearer += nearStands ? 1 : 0;
                further += farStands ? 1 : 0;
            }
        }
        EXPECT_GT(nearer, 100);
        EXPECT_GT(further, 100);
    }
}

namespace
{

// grass.shader's Pcg2, ByteOf and HalvesOf.
void ShaderPcg2(uint32_t& x, uint32_t& y)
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
}

float ShaderByte(uint32_t bits, uint32_t at)
{
    return (static_cast<float>((bits >> (at * 8u)) & 255u) + 0.5f) * (1.0f / 256.0f);
}

float ShaderHighHalf(uint32_t bits)
{
    return (static_cast<float>(bits >> 16u) + 0.5f) * (1.0f / 65536.0f);
}

// How much a GPU's sums may round otherwise than the CPU's: a tuft's
// distance by a millimetre, its share of the queue by a part in 10000.
constexpr float kGpuMetres = 0.001f;
constexpr float kGpuShare = 1e-4f;

// Whether grass.shader's GrassVertex may draw `tuft` in `ring`, worked out
// from the cell it is told (tuft.cellX, tuft.cellZ) and kept: in the ring
// and not thinned out, give or take a GPU's rounding. `close` says whether
// it is within that rounding of either.
bool ShaderMayDraw(int ring, const StandingTuft& tuft, bool& close)
{
    uint32_t bitsX = static_cast<uint32_t>(tuft.cellX);
    uint32_t bitsY = static_cast<uint32_t>(tuft.cellZ);
    ShaderPcg2(bitsX, bitsY);
    const float baseX = (static_cast<float>(tuft.cellX) + ShaderByte(bitsX, 0u)) * kFine;
    const float baseZ = (static_cast<float>(tuft.cellZ) + ShaderByte(bitsX, 1u)) * kFine;
    const float d = std::hypot(baseX - kEyeX, baseZ - kEyeZ);
    const float allStand = kAllStand * kRadius;
    const float from = ring == 0 ? -1.0f : allStand * kRingCells[ring];
    const float upTo = ring == 2 ? kRadius : allStand * kRingCells[ring + 1];
    if (d < from - kGpuMetres || d >= upTo + kGpuMetres)
    {
        return false;
    }
    const float lastAll = 1.0f / (kRingCells[1] * kRingCells[1]);
    const float lastFew = 1.0f / (kRingCells[2] * kRingCells[2]);
    const float standing = std::max(allStand * allStand / std::max(d * d, 1e-4f), lastFew);
    const float turnOf = ShaderHighHalf(bitsY);
    const float place = tuft.kept >= 2 ? 0.0f
                        : tuft.kept >= 1 ? lastFew + (lastAll - lastFew) * turnOf
                                         : lastAll + (1.0f - lastAll) * turnOf;
    if (place > 0.0f && standing * (1.0f + kGpuShare) <= place)
    {
        return false;
    }
    close = std::fabs(d - from) < kGpuMetres || std::fabs(d - upTo) < kGpuMetres ||
            (place > 0.0f && standing * (1.0f - kGpuShare) <= place);
    return true;
}

}  // namespace

// The CPU keeps every tuft grass.shader may draw: none it leaves out leaves
// a gap. Right at a ring's edge, and where a tuft's turn to thin out comes,
// the GPU's sums may round the other way, so there it keeps the tufts the
// shader would draw were its sums a little out.
TEST(GrassStand, EveryTuftTheShaderMayDrawIsKept)
{
    const float allStand = kAllStand * kRadius;
    int drawn = 0;
    int close = 0;
    for (int ring = 0; ring < kRings; ++ring)
    {
        const int out = CellsOut(ring, (ring == kRings - 1 ? kRadius : allStand * kRingCells[ring + 1]) * 1.05f);
        for (int z = -out; z <= out; ++z)
        {
            for (int x = -out; x <= out; ++x)
            {
                StandingTuft tuft;
                const bool stands = TuftStands(ring, x, z, kEyeX, kEyeZ, kFine, kRadius, tuft);
                bool atTheLimit = false;
                if (!ShaderMayDraw(ring, tuft, atTheLimit))
                {
                    continue;
                }
                ++drawn;
                close += atTheLimit ? 1 : 0;
                EXPECT_TRUE(stands) << "ring " << ring << " cell " << x << ", " << z << " at " << FromEye(tuft);
            }
        }
    }
    EXPECT_GT(drawn, 10000);
    EXPECT_GT(close, 0) << "tufts at the limit, where the GPU may round the other way";
}

// Past where every tuft stands, as many stand as the square of the distance
// leaves: half as many at 1.41 times as far, 0.511 of them over 1.3 to 1.5
// times as far.
TEST(GrassStand, FewerStandWithTheSquareOfTheDistance)
{
    const float allStand = kAllStand * kRadius;
    const float from = allStand * 1.3f;
    const float upTo = allStand * 1.5f;
    const int out = CellsOut(0, upTo);
    int cells = 0;
    int standing = 0;
    for (int z = -out; z <= out; ++z)
    {
        for (int x = -out; x <= out; ++x)
        {
            StandingTuft tuft;
            const bool stands = TuftStands(0, x, z, kEyeX, kEyeZ, kFine, kRadius, tuft);
            const float d = FromEye(tuft);
            if (d >= from && d < upTo)
            {
                ++cells;
                standing += stands ? 1 : 0;
            }
        }
    }
    ASSERT_GT(cells, 3000);
    EXPECT_NEAR(static_cast<float>(standing) / static_cast<float>(cells), 0.511f, 0.03f);
}

// The furthest ring's tufts never thin out: every one stands out to the
// radius, and none past it.
TEST(GrassStand, TheFarRingStandsOutToTheRadiusAndNoFurther)
{
    const int ring = kRings - 1;
    const int out = CellsOut(ring, kRadius * 1.1f);
    int last = 0;
    for (int z = -out; z <= out; ++z)
    {
        for (int x = -out; x <= out; ++x)
        {
            StandingTuft tuft;
            const bool stands = TuftStands(ring, x, z, kEyeX, kEyeZ, kFine, kRadius, tuft);
            const float d = FromEye(tuft);
            if (d > kRadius + 0.05f)
            {
                EXPECT_FALSE(stands) << "cell " << x << ", " << z;
            }
            else if (d > kRadius - 1.0f && d < kRadius - 0.05f)
            {
                ++last;
                EXPECT_TRUE(stands) << "cell " << x << ", " << z << " at " << d;
            }
        }
    }
    EXPECT_GT(last, 500);
}

// A tuft is known by its cell on the nearest ring's grid, whichever ring
// draws it: where it stands is in that cell.
TEST(GrassStand, ATuftSaysItsCellInTheWorld)
{
    for (int ring = 0; ring < kRings; ++ring)
    {
        for (int z = -30; z <= 30; ++z)
        {
            for (int x = -30; x <= 30; ++x)
            {
                StandingTuft tuft;
                TuftStands(ring, x, z, kEyeX, kEyeZ, kFine, kRadius, tuft);
                EXPECT_EQ(tuft.cellX, static_cast<int32_t>(std::floor(tuft.x / kFine)));
                EXPECT_EQ(tuft.cellZ, static_cast<int32_t>(std::floor(tuft.z / kFine)));
            }
        }
    }
}

// grass.shader spreads a tuft's blades round its middle over 0.55 of its cell
// in the furthest ring that keeps it, times the square root of a byte, so up
// to 0.999 of that: the CPU looks that far for ground that grows grass and
// for the view (ChooseStanding), or it leaves out a tuft whose blades show.
TEST(GrassStand, ATuftReachesAsFarAsItsBlades)
{
    for (int ring = 0; ring < kRings; ++ring)
    {
        for (int z = -20; z <= 20; ++z)
        {
            for (int x = -20; x <= 20; ++x)
            {
                StandingTuft tuft;
                TuftStands(ring, x, z, kEyeX, kEyeZ, kFine, kRadius, tuft);
                EXPECT_GE(tuft.reach, kFine * kRingCells[tuft.kept] * 0.55f * 0.999f)
                    << "ring " << ring << " cell " << x << ", " << z << " kept " << tuft.kept;
            }
        }
    }
}

// grass.shader takes a corner apart by its bits; every corner comes back.
TEST(GrassStand, ACornerHoldsItsRingKeptBladeAndRole)
{
    for (int ring = 0; ring < kRings; ++ring)
    {
        for (int kept = 0; kept <= 2; ++kept)
        {
            for (int blade = 0; blade < 12; ++blade)
            {
                for (int role = 0; role <= 4; ++role)
                {
                    const uint32_t corner = static_cast<uint32_t>(CornerOf(ring, kept, blade, role) + 0.5f);
                    EXPECT_EQ(static_cast<int>(corner & 3u), ring);
                    EXPECT_EQ(static_cast<int>((corner >> 2u) & 3u), kept);
                    EXPECT_EQ(static_cast<int>((corner >> 4u) & 15u), blade);
                    EXPECT_EQ(static_cast<int>(corner >> 8u), role);
                }
            }
        }
    }
}

namespace
{

// A view from the origin down -z, a right angle wide and tall, from 0.1 to
// 100 away: a point (x, y, z) is in it while |x| and |y| are under -z.
ViewSides SquareView()
{
    float toClip[16] = {};
    toClip[0 * 4 + 0] = 1.0f;
    toClip[1 * 4 + 1] = 1.0f;
    toClip[2 * 4 + 2] = -(100.0f + 0.1f) / (100.0f - 0.1f);
    toClip[2 * 4 + 3] = -1.0f;
    toClip[3 * 4 + 2] = -2.0f * 100.0f * 0.1f / (100.0f - 0.1f);
    return SidesOf(toClip);
}

}  // namespace

TEST(GrassStand, ABoxInTheViewIsInView)
{
    const ViewSides view = SquareView();
    EXPECT_TRUE(BoxInView(view, 0.0f, 0.0f, -10.0f, 0.1f, 0.1f));
    EXPECT_TRUE(BoxInView(view, 9.0f, 0.0f, -10.0f, 0.1f, 0.1f));
    EXPECT_TRUE(BoxInView(view, 0.0f, -9.0f, -10.0f, 0.1f, 0.1f));
    // Its middle outside, a part of it inside.
    EXPECT_TRUE(BoxInView(view, 10.5f, 0.0f, -10.0f, 1.0f, 0.1f));
    EXPECT_TRUE(BoxInView(view, 0.0f, 10.5f, -10.0f, 0.1f, 1.0f));
    EXPECT_TRUE(BoxInView(view, 0.0f, 0.0f, 0.5f, 1.0f, 0.1f));
}

TEST(GrassStand, ABoxBeyondASideIsNot)
{
    const ViewSides view = SquareView();
    EXPECT_FALSE(BoxInView(view, 12.0f, 0.0f, -10.0f, 0.5f, 0.5f));   // right
    EXPECT_FALSE(BoxInView(view, -12.0f, 0.0f, -10.0f, 0.5f, 0.5f));  // left
    EXPECT_FALSE(BoxInView(view, 0.0f, 12.0f, -10.0f, 0.5f, 0.5f));   // above
    EXPECT_FALSE(BoxInView(view, 0.0f, -12.0f, -10.0f, 0.5f, 0.5f));  // below
    EXPECT_FALSE(BoxInView(view, 0.0f, 0.0f, 5.0f, 0.5f, 0.5f));      // behind
    // Tall does not make it wide: upright reaches up and down only.
    EXPECT_FALSE(BoxInView(view, 12.0f, 0.0f, -10.0f, 0.5f, 1.5f));
}
