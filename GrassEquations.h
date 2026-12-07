#pragma once

// The grass's sums, each as one statement, so GrassStand, GrassComponent and
// their tests share them: which tuft of a cell stands where, how the grass
// thins out with distance and where each ring hands it on, how far a tuft's
// blades reach and whether a box is in view. How the tufts are cut into
// blocks and corners and handed to the GPU is GrassStand's and
// GrassComponent's, and may change; these should not.
//
// grass.shader works most of them again on the GPU, where it cannot include
// this: where one is the shader's, its comment names the lines, and the two
// change together.
//
// Distances are in metres in the grass's own space; a share is 0 to 1.

#include "GrassStand.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace DekiGrass::Equations
{

// What a tuft is: where it stands in its cell and its place in the queue.

struct Bits
{
    uint32_t x;
    uint32_t y;
};

/// 64 random bits from a whole-number place: Jarzynski and Olano's pcg2d
/// ("Hash Functions for GPU Rendering", 2020). grass.shader's Pcg2, lines
/// 89-99.
inline Bits Pcg2(uint32_t x, uint32_t y)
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

/// Byte `at` (0 to 3) of `bits` as a share: (byte + 0.5) / 256, never 0 or
/// 1. grass.shader's ByteOf, lines 102-105.
inline float ByteOf(uint32_t bits, uint32_t at)
{
    return (static_cast<float>((bits >> (at * 8u)) & 255u) + 0.5f) * (1.0f / 256.0f);
}

/// The low and high 16 bits of `bits` as shares: (half + 0.5) / 65536.
/// grass.shader's HalvesOf, lines 107-110.
inline float LowHalf(uint32_t bits)
{
    return (static_cast<float>(bits & 65535u) + 0.5f) * (1.0f / 65536.0f);
}

inline float HighHalf(uint32_t bits)
{
    return (static_cast<float>(bits >> 16u) + 0.5f) * (1.0f / 65536.0f);
}

/// A whole-number division rounded down, as floor(a / b) is for a below 0.
inline int32_t FloorDiv(int32_t a, int32_t b)
{
    return a >= 0 ? a / b : -((-a - 1) / b) - 1;
}

/// Which of a cell's finer cells, `across` x `across` of them, keeps its
/// tuft in the ring further out (`level` 1 the middle ring, 2 the far one):
/// the low and high halves of the cell's hash, salted by the level, times
/// `across`. grass.shader's comment at lines 139-143.
inline void Keeper(int32_t cellX, int32_t cellZ, int level, int across, int32_t& keepX, int32_t& keepZ)
{
    const Bits bits = Pcg2(static_cast<uint32_t>(cellX) + static_cast<uint32_t>(level) * 7919u,
                           static_cast<uint32_t>(cellZ) + static_cast<uint32_t>(level) * 104729u);
    const float span = static_cast<float>(across) - 0.001f;
    keepX = static_cast<int32_t>(std::floor(LowHalf(bits.x) * span));
    keepZ = static_cast<int32_t>(std::floor(HighHalf(bits.x) * span));
}

/// Whether the cell is the keeper of the cell it lies in, `across` times
/// coarser.
inline bool Keeps(int32_t cellX, int32_t cellZ, int level, int across)
{
    const int32_t parentX = FloorDiv(cellX, across);
    const int32_t parentZ = FloorDiv(cellZ, across);
    int32_t keepX = 0;
    int32_t keepZ = 0;
    Keeper(parentX, parentZ, level, across, keepX, keepZ);
    return keepX == cellX - parentX * across && keepZ == cellZ - parentZ * across;
}

/// A place `share` of the way across cell `cell` of cells `size` apart:
/// (cell + share) * size. grass.shader's `base`, line 149.
inline float InCell(int32_t cell, float share, float size)
{
    return (static_cast<float>(cell) + share) * size;
}

/// The cells, of the nearest ring's, a tuft kept out to `kept` rings' edges
/// has to itself where it is the last left: its blades spread over them.
/// grass.shader's `spread`, line 218.
inline float Spread(int kept)
{
    return kept >= 2 ? kRingCells[2] : (kept >= 1 ? kRingCells[1] : kRingCells[0]);
}

/// How far from its middle a tuft's blades stand, at most: 0.55 of its
/// spread. grass.shader stands a blade at that times the square root of a
/// byte (line 222), which is under 1.
inline float TuftReach(float fine, int kept)
{
    return fine * Spread(kept) * 0.55f;
}

// How the grass thins out with distance, and where each ring draws it.

/// Where `ring` hands the grass on to the next: allStand (kAllStand of the
/// radius) times the next ring's cells, and the furthest at the radius.
/// grass.shader's `upTo`, line 164.
inline float HandsOn(int ring, float radius)
{
    const float allStand = kAllStand * radius;
    return ring + 1 < kRings ? allStand * kRingCells[ring + 1] : radius;
}

/// Where `ring` takes the grass over: where the ring before hands it on, and
/// the nearest from -1, closer than any tuft. grass.shader's `from`, line 163.
inline float TakesOver(int ring, float radius)
{
    const float allStand = kAllStand * radius;
    return ring == 0 ? -1.0f : allStand * kRingCells[ring];
}

/// Whether `ring` draws a tuft `d` from the eye: from where it takes the
/// grass over to where it hands it on, that and `slack` further each way.
/// With no slack, grass.shader's test at line 165.
inline bool RingDraws(int ring, float d, float radius, float slack)
{
    return !(d < TakesOver(ring, radius) - slack || d >= HandsOn(ring, radius) + slack);
}

/// The share of tufts that stand once the middle ring takes over (one in
/// 2 x 2), and the fewest that ever stand (one in 6 x 6: the far ring's).
constexpr float kLastAll = 1.0f / (kRingCells[1] * kRingCells[1]);
constexpr float kLastFew = 1.0f / (kRingCells[2] * kRingCells[2]);

/// The share of tufts that stand `d` from the eye: all of them out to
/// allStand, then (allStand / d)^2, so as many stand on the screen at every
/// distance, never below kLastFew. grass.shader's `standing`, line 179.
inline float Standing(float d, float radius)
{
    const float allStand = kAllStand * radius;
    return std::max(allStand * allStand / std::max(d * d, 1e-4f), kLastFew);
}

inline float Lerp(float a, float b, float t)
{
    return a + (b - a) * t;
}

/// A tuft's place in the queue as the grass thins out, by how far out it is
/// kept and its `turn` (0 to 1): 0 for the far ring's, which always stand;
/// kLastFew to kLastAll for the middle ring's; kLastAll to 1 for the rest.
/// It stands while more than its place stand. grass.shader's `place`, line
/// 181.
inline float PlaceInQueue(int kept, float turn)
{
    return kept >= 2 ? 0.0f : (kept >= 1 ? Lerp(kLastFew, kLastAll, turn) : Lerp(kLastAll, 1.0f, turn));
}

/// Whether a tuft at `place` still stands where `standing` of them do:
/// while standing is over its place, or by `slack` of it. With no slack,
/// grass.shader's: its Left (lines 115-118) is above 0 just then.
inline bool StillStands(float standing, float place, float slack)
{
    return !(place > 0.0f && standing * (1.0f + slack) <= place);
}

// How much further than grass.shader's own sums the CPU still counts a
// tuft as standing, so it keeps every tuft the GPU's rounding may draw: in
// metres at a ring's edge, as a share where it thins out, and of the ground's
// share of grass where it grows.
constexpr float kEdgeSlack = 0.01f;
constexpr float kThinSlack = 0.001f;
constexpr float kGrowSlack = 0.004f;

// Where grass grows.

// The layer's share below which no grass grows, and from which it grows in
// full. Height Blend lets one layer cover another and leaves the covered one
// a small share (on a beach painted part grass, up to a fifth): the ground
// there shows only the other layer, so grass must not grow on it either.
constexpr float kGrowsFrom = 0.3f;
constexpr float kGrowsFully = 0.6f;

/// How much grass grows where its layer has `share` of the ground: none up
/// to kGrowsFrom, all of it from kGrowsFully, a smoothstep between.
inline float GrowsFor(float share)
{
    const float t = std::min(std::max((share - kGrowsFrom) / (kGrowsFully - kGrowsFrom), 0.0f), 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

/// Whether a tuft at `queue` grows where `grows` of grass does: while its
/// place is under it, or by `slack`. With no slack, grass.shader's test at
/// line 235.
inline bool Grows(float queue, float grows, float slack)
{
    return queue <= grows + slack;
}

/// How much of the ground's own colour the blades keep where `grows` of
/// grass does: none up to 0.35, all of it from 0.85; the rest is the colour
/// where grass grows most, so blades on sand stay green.
inline float BladesOwnColour(float grows)
{
    return std::min(std::max((grows - 0.35f) / 0.5f, 0.0f), 1.0f);
}

// The blades.

/// The blades a tuft in each ring, as a share of the tuft's own: fewer in
/// the far tufts.
constexpr float kRingBlades[kRings] = { 1.0f, 0.8f, 0.6f };

/// The blades a tuft of `ring` has, of `perTuft`: rounded, never none.
inline int BladesInRing(int perTuft, int ring)
{
    return std::max(1, static_cast<int>(std::lround(perTuft * kRingBlades[ring])));
}

/// Where the curved blades have straightened, as a share of allStand:
/// grass.shader's kCurvedTo (line 69).
constexpr float kCurvedTo = 0.75f;

/// How far from the eye a blade is curved at all: grass.shader straightens
/// it from half this to this (`curve`, line 255).
inline float CurvedOutTo(float radius)
{
    return kCurvedTo * kAllStand * radius;
}

// How much wider and taller than near ones the blades of the sparsest tufts
// are (grass.shader's kWidest and kTallest, lines 53-54); a blade's tallest
// share of the height (its clump's 1.25, the patches' 1.4, lines 315 and
// 322); and how far its tip leans out (up to 0.5 of its height) and bends
// with the wind (up to 1.25).
constexpr float kWidest = 1.6f;
constexpr float kTallest = 1.1f;
constexpr float kTallestShare = 1.25f * 1.4f;
constexpr float kTipReach = 1.75f;

/// How far apart the tufts that stand are, in the nearest ring's cells, at
/// most where `ring` draws: the next ring's cells, the furthest's own.
/// grass.shader's `apart` (d / allStand, from 1 to kRingCells[2], line 207)
/// where the ring hands on.
inline float MostApart(int ring)
{
    return kRingCells[std::min(ring + 1, kRings - 1)];
}

/// How much taller the blades are where the tufts are `apart`: 1 where they
/// all stand, kTallest at the far ring's. grass.shader's `ringTall`, line 209.
inline float RingTall(float apart)
{
    return 1.0f + (kTallest - 1.0f) * (apart - 1.0f) / (kRingCells[kRings - 1] - 1.0f);
}

/// The tallest a blade of grass `height` tall stands where the tufts are
/// `apart`.
inline float TallestBlade(float height, float apart)
{
    return height * RingTall(apart) * kTallestShare;
}

/// How far past where it stands a blade `tallest` at most and `width` wide
/// reaches: its tip leaning and bending, and its widest half (0.6 of it, a
/// little over).
inline float BladePast(float tallest, float width)
{
    return tallest * kTipReach + width * kWidest * 0.6f;
}

// What the view sees.

/// A side of the view `toClip` gives (sixteen numbers, a column after
/// another): w plus `sign` times clip `row` (0 x, 1 y, 2 z), as a plane
/// (a, b, c, d). A point is in view while its clip x, y and z are between
/// -w and w (Gribb and Hartmann, "Fast Extraction of Viewing Frustum Planes
/// from the World-View-Projection Matrix", 2001).
inline void SideOf(const float* toClip, int row, float sign, float* side)
{
    for (int c = 0; c < 4; ++c)
    {
        side[c] = toClip[c * 4 + 3] + sign * toClip[c * 4 + row];
    }
}

/// Whether any of a box is within `side`: its middle at (x, y, z), reaching
/// `level` each way along x and z and `upright` up and down. Its corner
/// furthest into the side is level * (|a| + |c|) + upright * |b| past its
/// middle, and is within while a x + b y + c z + d plus that is not below 0.
inline bool BoxWithin(const float* side, float x, float y, float z, float level, float upright)
{
    const float reach = level * (std::fabs(side[0]) + std::fabs(side[2])) + upright * std::fabs(side[1]);
    return !(side[0] * x + side[1] * y + side[2] * z + side[3] + reach < 0.0f);
}

}  // namespace DekiGrass::Equations
