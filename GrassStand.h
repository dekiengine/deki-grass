#pragma once

// Which tufts grass.shader stands, worked out here as it works them out
// there. Most of the rings' tufts are not shown at any one time: thinned out
// with distance, or where no grass grows. The GPU finds that out a corner at
// a time; found out here, a tuft at a time, only the ones that stand are
// handed to it.
//
// The same sums as grass.shader's GrassVertex, in the same order, so both
// agree on every tuft. Where a rounding could make them differ (a distance
// right at an edge) a tuft counts as standing: the shader has the last word.

#include "DekiGrassAPI.h"

#include <cstdint>

namespace DekiGrass
{

// The rings round the camera, as grass.shader has them: their cells, times
// the nearest ring's (each a whole number of the one before, so a cell holds
// whole cells of the rings nearer in). Near: single blades. Middle: fewer,
// broader. Far: a canopy of big sparse tufts, so grass carries on to the
// radius for few corners. A far ring's tuft is one of the nearer ring's,
// with the same blades: the grass thins out with distance, never moves.
constexpr int kRings = 3;
constexpr float kRingCells[kRings] = { 1.0f, 2.0f, 6.0f };
// How far out every tuft stands, as a share of the radius (grass.shader's
// kAllStand). Beyond, they thin out by the square of the distance: a ring
// ends where as few stand as its next one has, at its next one's cells
// times this.
constexpr float kAllStand = 0.08f;

/// A tuft as grass.shader stands it, in the grass's own space.
struct StandingTuft
{
    float x = 0.0f;  // its middle
    float z = 0.0f;
    // Its place in the queue as grass grows thinner: its blades grow where
    // the ground's share of grass is over this, 0 to 1.
    float queue = 0.0f;
    float reach = 0.0f;  // how far from its middle its blades stand, at most
};

/// Whether grass.shader may draw the tuft in cell (`cellX`, `cellZ`) of
/// `ring`'s grid (the camera's cell there plus the tuft's place in the
/// ring), seen from (`eyeX`, `eyeZ`), with tufts `fine` apart in the nearest
/// ring and grass out to `radius`; and the tuft in `out`. False for one that
/// is another ring's there, past the radius or thinned out. Where grass
/// grows is the caller's to ask of the ground (`out.queue`, `out.reach`).
DEKI_GRASS_API bool TuftStands(int ring, int32_t cellX, int32_t cellZ, float eyeX, float eyeZ, float fine, float radius,
                               StandingTuft& out);

}  // namespace DekiGrass
