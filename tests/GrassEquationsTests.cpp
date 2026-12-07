// The grass's sums, checked against their own statement with numbers worked
// by hand: where a tuft stands in its cell and which is kept further out,
// how the grass thins out with the square of the distance and where each
// ring hands it on, the slack that keeps the CPU's tufts a superset of the
// GPU's, where grass grows, how far a blade reaches and whether a box is in
// view. How the tufts are cut into blocks and corners may change from
// release to release; these are the grass.

#include "GrassEquations.h"

#include <gtest/gtest.h>

#include <cmath>

namespace
{

namespace E = DekiGrass::Equations;
using DekiGrass::kRings;

constexpr float kNear = 1e-5f;

// pcg2d (Jarzynski and Olano, 2020):
//   v = v * 1664525 + 1013904223
//   v.x += v.y * 1664525; v.y += v.x * 1664525; v ^= v >> 16
//   v.x += v.y * 1664525; v.y += v.x * 1664525; v ^= v >> 16
// the steps worked through apart from this code, modulo 2^32.
TEST(GrassEquations, APlacesBitsArePcg2d)
{
    const E::Bits origin = E::Pcg2(0u, 0u);
    EXPECT_EQ(origin.x, 0x18e431a7u);
    EXPECT_EQ(origin.y, 0x055df4d1u);
    const E::Bits one = E::Pcg2(1u, 2u);
    EXPECT_EQ(one.x, 0x02bb3f0cu);
    EXPECT_EQ(one.y, 0x0cc273a5u);
    // A cell below 0 is its bits as unsigned: -1 is 2^32 - 1.
    const E::Bits below = E::Pcg2(0xffffffffu, 7u);
    EXPECT_EQ(below.x, 0x48851f71u);
    EXPECT_EQ(below.y, 0xece934a6u);
}

// share = (byte + 0.5) / 256: never 0 or 1, so a tuft is never on its cell's edge.
TEST(GrassEquations, AByteIsAShareOfItsMiddle)
{
    EXPECT_FLOAT_EQ(E::ByteOf(0x12345678u, 0u), 120.5f / 256.0f);  // 0x78
    EXPECT_FLOAT_EQ(E::ByteOf(0x12345678u, 1u), 86.5f / 256.0f);   // 0x56
    EXPECT_FLOAT_EQ(E::ByteOf(0x12345678u, 2u), 52.5f / 256.0f);   // 0x34
    EXPECT_FLOAT_EQ(E::ByteOf(0x12345678u, 3u), 18.5f / 256.0f);   // 0x12
    EXPECT_FLOAT_EQ(E::ByteOf(0u, 0u), 0.001953125f);
    EXPECT_FLOAT_EQ(E::ByteOf(0xffffffffu, 2u), 0.998046875f);
}

// share = (half + 0.5) / 65536, of the low 16 bits and of the high 16.
TEST(GrassEquations, AHalfIsAShareOfItsMiddle)
{
    EXPECT_FLOAT_EQ(E::LowHalf(0x12345678u), 22136.5f / 65536.0f);  // 0x5678
    EXPECT_FLOAT_EQ(E::HighHalf(0x12345678u), 4660.5f / 65536.0f);  // 0x1234
    EXPECT_FLOAT_EQ(E::LowHalf(0u), 0.5f / 65536.0f);
    EXPECT_FLOAT_EQ(E::HighHalf(0xffffffffu), 65535.5f / 65536.0f);
}

// floor(a / b), below 0 too.
TEST(GrassEquations, AWholeNumberDivisionRoundsDown)
{
    EXPECT_EQ(E::FloorDiv(7, 3), 2);
    EXPECT_EQ(E::FloorDiv(6, 3), 2);
    EXPECT_EQ(E::FloorDiv(0, 3), 0);
    EXPECT_EQ(E::FloorDiv(-1, 3), -1);
    EXPECT_EQ(E::FloorDiv(-3, 3), -1);
    EXPECT_EQ(E::FloorDiv(-4, 3), -2);
    EXPECT_EQ(E::FloorDiv(-7, 2), -4);
}

// keep = floor(half * (across - 0.001)), of the low half for x and the high
// for z, of pcg2d(cell + level * (7919, 104729)).
TEST(GrassEquations, ACellsKeeperIsByTheHashOfTheCellAndLevel)
{
    int32_t x = -1;
    int32_t z = -1;
    // pcg2d(7919, 104729).x: halves 0.7455 and 0.9823; times 1.999.
    E::Keeper(0, 0, 1, 2, x, z);
    EXPECT_EQ(x, 1);
    EXPECT_EQ(z, 1);
    // pcg2d(15838, 209458).x: halves 0.8718 and 0.3060; times 2.999.
    E::Keeper(0, 0, 2, 3, x, z);
    EXPECT_EQ(x, 2);
    EXPECT_EQ(z, 0);
    // pcg2d(15834, 209467).x: halves 0.9882 and 0.7340.
    E::Keeper(-4, 9, 2, 3, x, z);
    EXPECT_EQ(x, 2);
    EXPECT_EQ(z, 2);
    // pcg2d(7960, 104722).x: a low half of 32781.5 / 65536, just over a
    // half, is 0.9999 of 1.999: the first of two.
    E::Keeper(41, -7, 1, 2, x, z);
    EXPECT_EQ(x, 0);
    EXPECT_EQ(z, 0);
}

// Of the `across` x `across` cells a coarser cell holds, one keeps its tuft,
// and it is the one Keeper names: below 0 too.
TEST(GrassEquations, OneCellOfACoarserOneKeepsItsTuft)
{
    for (int level = 1; level <= 2; ++level)
    {
        for (int across = 2; across <= 3; ++across)
        {
            for (int32_t pz = -6; pz <= 6; ++pz)
            {
                for (int32_t px = -6; px <= 6; ++px)
                {
                    int32_t keepX = -1;
                    int32_t keepZ = -1;
                    E::Keeper(px, pz, level, across, keepX, keepZ);
                    EXPECT_GE(keepX, 0);
                    EXPECT_LT(keepX, across);
                    EXPECT_GE(keepZ, 0);
                    EXPECT_LT(keepZ, across);
                    int keepers = 0;
                    for (int j = 0; j < across; ++j)
                    {
                        for (int i = 0; i < across; ++i)
                        {
                            const bool keeps = E::Keeps(px * across + i, pz * across + j, level, across);
                            keepers += keeps ? 1 : 0;
                            EXPECT_EQ(keeps, i == keepX && j == keepZ)
                                << "level " << level << " across " << across << " cell " << px << ", " << pz;
                        }
                    }
                    EXPECT_EQ(keepers, 1);
                }
            }
        }
    }
}

// x = (cell + share) * size
TEST(GrassEquations, ATuftStandsItsShareOfTheWayAcrossItsCell)
{
    EXPECT_NEAR(E::InCell(3, 0.5f, 0.1f), 0.35f, kNear);
    EXPECT_NEAR(E::InCell(0, 0.25f, 2.0f), 0.5f, kNear);
    EXPECT_NEAR(E::InCell(-1, 0.5f, 0.1f), -0.05f, kNear);
    EXPECT_NEAR(E::InCell(-2, 0.25f, 2.0f), -3.5f, kNear);
}

// spread = the cells of the furthest ring that keeps it; reach = 0.55 fine spread
TEST(GrassEquations, ATuftsBladesReachOverTheCellsItHasToItself)
{
    EXPECT_EQ(E::Spread(0), 1.0f);
    EXPECT_EQ(E::Spread(1), 2.0f);
    EXPECT_EQ(E::Spread(2), 6.0f);
    EXPECT_EQ(E::Spread(3), 6.0f);
    EXPECT_NEAR(E::TuftReach(0.1f, 0), 0.055f, kNear);
    EXPECT_NEAR(E::TuftReach(0.1f, 1), 0.11f, kNear);
    EXPECT_NEAR(E::TuftReach(0.1f, 2), 0.33f, kNear);
    EXPECT_NEAR(E::TuftReach(0.25f, 2), 0.825f, kNear);
}

// allStand = 0.08 radius. A ring hands on at allStand times the next ring's
// cells (1, 2, 6), the furthest at the radius; it takes over where the ring
// before hands on.
TEST(GrassEquations, EachRingHandsTheGrassOnAtAllStandTimesTheNextRingsCells)
{
    // Out to 60 m: allStand 4.8 m.
    EXPECT_NEAR(E::HandsOn(0, 60.0f), 9.6f, 1e-4f);
    EXPECT_NEAR(E::HandsOn(1, 60.0f), 28.8f, 1e-4f);
    EXPECT_EQ(E::HandsOn(2, 60.0f), 60.0f);
    EXPECT_EQ(E::TakesOver(0, 60.0f), -1.0f);
    EXPECT_NEAR(E::TakesOver(1, 60.0f), 9.6f, 1e-4f);
    EXPECT_NEAR(E::TakesOver(2, 60.0f), 28.8f, 1e-4f);
    // Out to 20 m: allStand 1.6 m.
    EXPECT_NEAR(E::HandsOn(0, 20.0f), 3.2f, 1e-4f);
    EXPECT_NEAR(E::HandsOn(1, 20.0f), 9.6f, 1e-4f);
    EXPECT_EQ(E::HandsOn(2, 20.0f), 20.0f);
}

// The rings meet: where one hands on is, to the bit, where the next takes over.
TEST(GrassEquations, OneRingTakesOverExactlyWhereTheOneBeforeHandsOn)
{
    const float radii[] = { 1.0f, 7.3f, 20.0f, 60.0f, 150.0f };
    for (float radius : radii)
    {
        for (int ring = 1; ring < kRings; ++ring)
        {
            EXPECT_EQ(E::TakesOver(ring, radius), E::HandsOn(ring - 1, radius)) << radius;
        }
    }
}

// Drawn while from - slack <= d < upTo + slack.
TEST(GrassEquations, ARingDrawsFromWhereItTakesOverToWhereItHandsOn)
{
    // Out to 60 m: the rings meet at 9.6 and 28.8 m.
    EXPECT_TRUE(E::RingDraws(0, 0.0f, 60.0f, 0.0f));
    EXPECT_TRUE(E::RingDraws(0, 9.59f, 60.0f, 0.0f));
    EXPECT_FALSE(E::RingDraws(0, 9.61f, 60.0f, 0.0f));
    EXPECT_FALSE(E::RingDraws(1, 9.59f, 60.0f, 0.0f));
    EXPECT_TRUE(E::RingDraws(1, 9.61f, 60.0f, 0.0f));
    EXPECT_TRUE(E::RingDraws(1, 28.79f, 60.0f, 0.0f));
    EXPECT_FALSE(E::RingDraws(1, 28.81f, 60.0f, 0.0f));
    EXPECT_FALSE(E::RingDraws(2, 28.79f, 60.0f, 0.0f));
    EXPECT_TRUE(E::RingDraws(2, 28.81f, 60.0f, 0.0f));
    EXPECT_TRUE(E::RingDraws(2, 59.99f, 60.0f, 0.0f));
    EXPECT_FALSE(E::RingDraws(2, 60.0f, 60.0f, 0.0f));
    // With a centimetre's slack each ring draws a centimetre further each way.
    EXPECT_TRUE(E::RingDraws(0, 9.605f, 60.0f, 0.01f));
    EXPECT_FALSE(E::RingDraws(0, 9.615f, 60.0f, 0.01f));
    EXPECT_TRUE(E::RingDraws(1, 9.595f, 60.0f, 0.01f));
    EXPECT_FALSE(E::RingDraws(1, 9.585f, 60.0f, 0.01f));
    EXPECT_TRUE(E::RingDraws(2, 60.005f, 60.0f, 0.01f));
    EXPECT_FALSE(E::RingDraws(2, 60.015f, 60.0f, 0.01f));
}

// With no slack, as grass.shader has it, every distance short of the radius
// is one ring's and no other's, and none past it is any ring's.
TEST(GrassEquations, WithNoSlackOneRingDrawsEachDistance)
{
    for (int step = 0; step <= 7000; ++step)
    {
        const float d = static_cast<float>(step) * 0.01f;
        int drawing = 0;
        for (int ring = 0; ring < kRings; ++ring)
        {
            drawing += E::RingDraws(ring, d, 60.0f, 0.0f) ? 1 : 0;
        }
        EXPECT_EQ(drawing, d < 60.0f ? 1 : 0) << d;
    }
}

// The slack only adds: a ring draws all it draws without it, and more.
TEST(GrassEquations, TheSlackKeepsASupersetOfWhatTheShaderDraws)
{
    int more = 0;
    for (int ring = 0; ring < kRings; ++ring)
    {
        for (int step = 0; step <= 7000; ++step)
        {
            const float d = static_cast<float>(step) * 0.01f + 0.003f;
            const bool shader = E::RingDraws(ring, d, 60.0f, 0.0f);
            const bool cpu = E::RingDraws(ring, d, 60.0f, E::kEdgeSlack);
            EXPECT_TRUE(!shader || cpu) << ring << " at " << d;
            more += cpu && !shader ? 1 : 0;
        }
    }
    EXPECT_GT(more, 0);
    // And a tuft whose turn to thin out, or not to grow, has only just come.
    int thinning = 0;
    int growing = 0;
    for (int step = 0; step <= 1000; ++step)
    {
        const float share = static_cast<float>(step) * 0.001f;
        const float place = 0.4f;
        const bool stands = E::StillStands(share, place, E::kThinSlack);
        const bool grows = E::Grows(place, share, E::kGrowSlack);
        EXPECT_TRUE(!E::StillStands(share, place, 0.0f) || stands) << share;
        EXPECT_TRUE(!E::Grows(place, share, 0.0f) || grows) << share;
        thinning += stands && !E::StillStands(share, place, 0.0f) ? 1 : 0;
        growing += grows && !E::Grows(place, share, 0.0f) ? 1 : 0;
    }
    EXPECT_GT(thinning, 0);
    EXPECT_GT(growing, 0);
}

// lastAll = 1 / 2^2, lastFew = 1 / 6^2
TEST(GrassEquations, AQuarterStandWhereTheMiddleRingTakesOverAndOneIn36AtLeast)
{
    EXPECT_FLOAT_EQ(E::kLastAll, 0.25f);
    EXPECT_FLOAT_EQ(E::kLastFew, 1.0f / 36.0f);
}

// standing = max(allStand^2 / max(d^2, 1e-4), lastFew)
TEST(GrassEquations, FewerStandWithTheSquareOfTheDistance)
{
    // Out to 60 m: allStand 4.8 m.
    EXPECT_NEAR(E::Standing(2.4f, 60.0f), 4.0f, 1e-4f);
    EXPECT_NEAR(E::Standing(4.8f, 60.0f), 1.0f, kNear);
    EXPECT_NEAR(E::Standing(4.8f * std::sqrt(2.0f), 60.0f), 0.5f, kNear);
    EXPECT_NEAR(E::Standing(9.6f, 60.0f), 0.25f, kNear);
    EXPECT_NEAR(E::Standing(14.4f, 60.0f), 1.0f / 9.0f, kNear);
    EXPECT_NEAR(E::Standing(28.8f, 60.0f), 1.0f / 36.0f, kNear);
    // Never fewer than the far ring's.
    EXPECT_NEAR(E::Standing(40.0f, 60.0f), 1.0f / 36.0f, kNear);
    EXPECT_NEAR(E::Standing(1000.0f, 60.0f), 1.0f / 36.0f, kNear);
    // At the eye d^2 counts as 1e-4: 4.8^2 / 1e-4.
    EXPECT_NEAR(E::Standing(0.0f, 60.0f), 230400.0f, 1.0f);
    EXPECT_NEAR(E::Standing(0.001f, 60.0f), 230400.0f, 1.0f);
    // Out to 20 m: allStand 1.6 m.
    EXPECT_NEAR(E::Standing(3.2f, 20.0f), 0.25f, kNear);
}

// place = 0 kept to the radius; lastFew + (lastAll - lastFew) turn kept to
// the middle ring; lastAll + (1 - lastAll) turn for the rest.
TEST(GrassEquations, ATuftsPlaceInTheQueueIsByHowFarOutItIsKept)
{
    EXPECT_EQ(E::PlaceInQueue(2, 0.0f), 0.0f);
    EXPECT_EQ(E::PlaceInQueue(2, 0.9f), 0.0f);
    EXPECT_EQ(E::PlaceInQueue(3, 0.5f), 0.0f);
    EXPECT_NEAR(E::PlaceInQueue(1, 0.0f), 1.0f / 36.0f, kNear);
    EXPECT_NEAR(E::PlaceInQueue(1, 0.5f), (1.0f / 36.0f + 0.25f) * 0.5f, kNear);
    EXPECT_NEAR(E::PlaceInQueue(1, 1.0f), 0.25f, kNear);
    EXPECT_NEAR(E::PlaceInQueue(0, 0.0f), 0.25f, kNear);
    EXPECT_NEAR(E::PlaceInQueue(0, 0.5f), 0.625f, kNear);
    EXPECT_NEAR(E::PlaceInQueue(0, 1.0f), 1.0f, kNear);
}

TEST(GrassEquations, ALerpGoesFromOneEndToTheOther)
{
    EXPECT_FLOAT_EQ(E::Lerp(2.0f, 6.0f, 0.0f), 2.0f);
    EXPECT_FLOAT_EQ(E::Lerp(2.0f, 6.0f, 0.25f), 3.0f);
    EXPECT_FLOAT_EQ(E::Lerp(2.0f, 6.0f, 1.0f), 6.0f);
}

// Stands unless place > 0 and standing (1 + slack) <= place.
TEST(GrassEquations, ATuftStandsWhileMoreThanItsPlaceStand)
{
    EXPECT_TRUE(E::StillStands(0.5f, 0.4f, 0.0f));
    EXPECT_FALSE(E::StillStands(0.4f, 0.5f, 0.0f));
    EXPECT_FALSE(E::StillStands(0.25f, 0.25f, 0.0f));  // as many as its place: its turn has come
    // At place 0 always, however few stand.
    EXPECT_TRUE(E::StillStands(0.0f, 0.0f, 0.0f));
    EXPECT_TRUE(E::StillStands(0.01f, 0.0f, 0.0f));
    // A part in a thousand's slack: 0.2499 * 1.001 is over 0.25, 0.2497 * 1.001 not.
    EXPECT_TRUE(E::StillStands(0.2499f, 0.25f, 0.001f));
    EXPECT_FALSE(E::StillStands(0.2497f, 0.25f, 0.001f));
}

// The share of grass that grows: smoothstep from 0.3 to 0.6 of the layer,
// t^2 (3 - 2t) with t = (share - 0.3) / 0.3.
TEST(GrassEquations, GrassGrowsSmoothlyFromAThirdOfTheLayerToFullFromThreeFifths)
{
    EXPECT_NEAR(E::GrowsFor(0.0f), 0.0f, kNear);
    EXPECT_NEAR(E::GrowsFor(0.2f), 0.0f, kNear);
    EXPECT_NEAR(E::GrowsFor(0.3f), 0.0f, kNear);
    EXPECT_NEAR(E::GrowsFor(0.375f), 0.15625f, kNear);  // t 0.25
    EXPECT_NEAR(E::GrowsFor(0.45f), 0.5f, kNear);       // t 0.5
    EXPECT_NEAR(E::GrowsFor(0.525f), 0.84375f, kNear);  // t 0.75
    EXPECT_NEAR(E::GrowsFor(0.6f), 1.0f, kNear);
    EXPECT_NEAR(E::GrowsFor(1.0f), 1.0f, kNear);
}

// A tuft grows while queue <= grows + slack.
TEST(GrassEquations, ATuftGrowsWhereMoreGrassGrowsThanItsPlace)
{
    EXPECT_TRUE(E::Grows(0.5f, 0.6f, 0.0f));
    EXPECT_FALSE(E::Grows(0.6f, 0.5f, 0.0f));
    EXPECT_TRUE(E::Grows(0.5f, 0.5f, 0.0f));
    EXPECT_TRUE(E::Grows(0.503f, 0.5f, 0.004f));
    EXPECT_FALSE(E::Grows(0.505f, 0.5f, 0.004f));
    EXPECT_FALSE(E::Grows(0.01f, 0.0f, 0.004f));
}

// own = clamp((grows - 0.35) / 0.5, 0, 1)
TEST(GrassEquations, BladesKeepTheGroundsColourWhereGrassGrows)
{
    EXPECT_NEAR(E::BladesOwnColour(0.0f), 0.0f, kNear);
    EXPECT_NEAR(E::BladesOwnColour(0.35f), 0.0f, kNear);
    EXPECT_NEAR(E::BladesOwnColour(0.475f), 0.25f, kNear);
    EXPECT_NEAR(E::BladesOwnColour(0.6f), 0.5f, kNear);
    EXPECT_NEAR(E::BladesOwnColour(0.85f), 1.0f, kNear);
    EXPECT_NEAR(E::BladesOwnColour(1.0f), 1.0f, kNear);
}

// blades = max(1, round(perTuft * (1, 0.8, 0.6)[ring]))
TEST(GrassEquations, AFarTuftHasFewerBlades)
{
    EXPECT_EQ(E::BladesInRing(10, 0), 10);
    EXPECT_EQ(E::BladesInRing(10, 1), 8);
    EXPECT_EQ(E::BladesInRing(10, 2), 6);
    EXPECT_EQ(E::BladesInRing(12, 1), 10);  // 9.6
    EXPECT_EQ(E::BladesInRing(12, 2), 7);   // 7.2
    EXPECT_EQ(E::BladesInRing(2, 1), 2);    // 1.6
    EXPECT_EQ(E::BladesInRing(2, 2), 1);    // 1.2
    EXPECT_EQ(E::BladesInRing(1, 2), 1);    // 0.6
    EXPECT_EQ(E::BladesInRing(0, 0), 1);    // never none
}

// curvedTo = 0.75 allStand = 0.75 * 0.08 radius
TEST(GrassEquations, BladesAreCurvedOutToThreeQuartersOfAllStand)
{
    EXPECT_NEAR(E::CurvedOutTo(60.0f), 3.6f, 1e-5f);
    EXPECT_NEAR(E::CurvedOutTo(100.0f), 6.0f, 1e-5f);
}

// apart = the next ring's cells, the furthest's own;
// ringTall = 1 + (1.1 - 1) (apart - 1) / (6 - 1)
TEST(GrassEquations, BladesAreTallerWhereTheTuftsAreFurtherApart)
{
    EXPECT_EQ(E::MostApart(0), 2.0f);
    EXPECT_EQ(E::MostApart(1), 6.0f);
    EXPECT_EQ(E::MostApart(2), 6.0f);
    EXPECT_NEAR(E::RingTall(1.0f), 1.0f, kNear);
    EXPECT_NEAR(E::RingTall(2.0f), 1.02f, kNear);
    EXPECT_NEAR(E::RingTall(3.5f), 1.05f, kNear);
    EXPECT_NEAR(E::RingTall(6.0f), 1.1f, kNear);
}

// tallest = height ringTall 1.25 * 1.4; past = 1.75 tallest + 0.6 * 1.6 width
TEST(GrassEquations, ABladeReachesPastItsFootByItsLeanBendAndHalfItsWidth)
{
    EXPECT_NEAR(E::TallestBlade(1.0f, 1.0f), 1.75f, kNear);
    EXPECT_NEAR(E::TallestBlade(0.4f, 6.0f), 0.77f, kNear);  // 0.4 * 1.1 * 1.75
    EXPECT_NEAR(E::BladePast(1.0f, 0.0f), 1.75f, kNear);
    EXPECT_NEAR(E::BladePast(0.0f, 0.3f), 0.288f, kNear);
    EXPECT_NEAR(E::BladePast(0.77f, 0.1f), 1.4435f, kNear);  // 1.3475 + 0.096
}

// side = column-major toClip's row 3 + sign * row `row` (Gribb and Hartmann).
TEST(GrassEquations, AViewsSideIsWPlusOrMinusARowOfTheMatrix)
{
    float toClip[16];
    for (int i = 0; i < 16; ++i)
    {
        toClip[i] = static_cast<float>(i);  // column c, row r: 4c + r
    }
    float side[4];
    E::SideOf(toClip, 0, 1.0f, side);  // (3 + 0, 7 + 4, 11 + 8, 15 + 12)
    EXPECT_EQ(side[0], 3.0f);
    EXPECT_EQ(side[1], 11.0f);
    EXPECT_EQ(side[2], 19.0f);
    EXPECT_EQ(side[3], 27.0f);
    E::SideOf(toClip, 1, -1.0f, side);  // (3 - 1, 7 - 5, 11 - 9, 15 - 13)
    EXPECT_EQ(side[0], 2.0f);
    EXPECT_EQ(side[1], 2.0f);
    EXPECT_EQ(side[2], 2.0f);
    EXPECT_EQ(side[3], 2.0f);
    E::SideOf(toClip, 2, 1.0f, side);  // (3 + 2, 7 + 6, 11 + 10, 15 + 14)
    EXPECT_EQ(side[0], 5.0f);
    EXPECT_EQ(side[1], 13.0f);
    EXPECT_EQ(side[2], 21.0f);
    EXPECT_EQ(side[3], 29.0f);
}

// Within while a x + b y + c z + d + level (|a| + |c|) + upright |b| >= 0.
TEST(GrassEquations, ABoxIsWithinASideWhileItsFurthestCornerIs)
{
    const float left[4] = { 1.0f, 0.0f, -1.0f, 0.0f };  // x >= z
    // Its middle 2 beyond: (-12, 0, -10) is -12 + 10.
    EXPECT_FALSE(E::BoxWithin(left, -12.0f, 0.0f, -10.0f, 0.5f, 5.0f));  // reaching 1 across, however tall
    EXPECT_TRUE(E::BoxWithin(left, -12.0f, 0.0f, -10.0f, 1.0f, 0.0f));   // its corner on the side
    EXPECT_TRUE(E::BoxWithin(left, -12.0f, 0.0f, -10.0f, 1.5f, 0.0f));
    EXPECT_TRUE(E::BoxWithin(left, 0.0f, 0.0f, -10.0f, 0.0f, 0.0f));
    const float below[4] = { 0.0f, 1.0f, -1.0f, 0.0f };  // y >= z
    // Its middle 2 beyond: (0, -12, -10). Up and down count by |b|, across by |c|.
    EXPECT_FALSE(E::BoxWithin(below, 0.0f, -12.0f, -10.0f, 0.5f, 1.0f));  // 0.5 + 1
    EXPECT_TRUE(E::BoxWithin(below, 0.0f, -12.0f, -10.0f, 0.5f, 1.5f));   // 0.5 + 1.5
    EXPECT_TRUE(E::BoxWithin(below, 0.0f, -12.0f, -10.0f, 2.0f, 0.0f));
    const float near[4] = { 0.0f, 0.0f, -2.0f, -0.2f };  // z <= -0.1
    EXPECT_FALSE(E::BoxWithin(near, 0.0f, 0.0f, 1.0f, 0.5f, 0.5f));  // -2.2 + 1
    EXPECT_TRUE(E::BoxWithin(near, 0.0f, 0.0f, 1.0f, 1.2f, 0.0f));   // -2.2 + 2.4
}

}  // namespace
