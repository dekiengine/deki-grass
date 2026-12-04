#include "GrassStand.h"

#include <gtest/gtest.h>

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
                EXPECT_GT(tuft.queue, 0.0f);
                EXPECT_LT(tuft.queue, 1.0f);
            }
        }
    }
}

// The grass thins out with distance and never moves: a ring's tuft is one of
// the tufts of the ring before, in one of the cells its own cell holds.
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

TEST(GrassStand, NoneStandsPastTheRadius)
{
    const int ring = kRings - 1;
    const int out = CellsOut(ring, kRadius * 1.1f);
    int inside = 0;
    for (int z = -out; z <= out; ++z)
    {
        for (int x = -out; x <= out; ++x)
        {
            StandingTuft tuft;
            const bool stands = TuftStands(ring, x, z, kEyeX, kEyeZ, kFine, kRadius, tuft);
            if (FromEye(tuft) > kRadius + 0.05f)
            {
                EXPECT_FALSE(stands) << "cell " << x << ", " << z;
            }
            else if (stands)
            {
                ++inside;
            }
        }
    }
    EXPECT_GT(inside, 1000);
}
