#pragma once

// Which tufts grass.shader stands, worked out here, a tuft at a time, so only
// the ones that stand and are in view are handed to it. Most of the rings'
// tufts are not shown at any one time: thinned out with distance, where no
// grass grows, or off to a side of the view. The GPU would find that out a
// corner at a time, and its corners are the grass's cost.
//
// Which tuft of the world a ring's cell holds is worked out here alone, and
// said in every corner (CornerOf). How far it is and whether it has thinned
// out are the same sums as grass.shader's GrassVertex, in the same order
// (GrassEquations.h), so both agree on every tuft. Where a rounding could
// make them differ (a distance right at an edge) a tuft counts as standing:
// the shader has the last word.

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
    // Its cell on the nearest ring's grid, in the world: what it is known by.
    int32_t cellX = 0;
    int32_t cellZ = 0;
    // How many rings' edges it carries on past: 0 the nearest ring's alone,
    // 2 out to the radius.
    int kept = 0;
};

/// Whether grass.shader may draw the tuft in cell (`cellX`, `cellZ`) of
/// `ring`'s grid (the camera's cell there plus the tuft's place in the
/// ring), seen from (`eyeX`, `eyeZ`), with tufts `fine` apart in the nearest
/// ring and grass out to `radius`; and the tuft in `out`. False for one that
/// is another ring's there, past the radius or thinned out. Where grass
/// grows is the caller's to ask of the ground (`out.queue`, `out.reach`).
DEKI_GRASS_API bool TuftStands(int ring, int32_t cellX, int32_t cellZ, float eyeX, float eyeZ, float fine, float radius,
                               StandingTuft& out);

/// What a corner of a blade says of itself to grass.shader, as one number
/// (a vertex's height, beside its tuft's cell): the ring that draws it, how
/// far out its tuft is kept (StandingTuft::kept), which blade of the tuft (0
/// to 15) and which corner of the blade (grass.shader's roles, 0 to 4).
DEKI_GRASS_API float CornerOf(int ring, int kept, int blade, int role);

/// The sides of a view a tuft may be beyond: left, right, bottom, top and
/// near. A point (x, y, z) is within a side (a, b, c, d) when
/// a * x + b * y + c * z + d is not below 0.
struct ViewSides
{
    float side[5][4];
};

/// The sides of the view `toClip` gives: the sixteen numbers of a matrix that
/// takes a point to clip space, a column after another (Deki::Mat4's).
DEKI_GRASS_API ViewSides SidesOf(const float* toClip);

/// Whether any of a box is within every side: its middle at (`x`, `y`, `z`),
/// reaching `level` each way along x and z and `upright` each way up and
/// down. True for some boxes just outside a corner of the view, never false
/// for one in it.
DEKI_GRASS_API bool BoxInView(const ViewSides& sides, float x, float y, float z, float level, float upright);

}  // namespace DekiGrass
