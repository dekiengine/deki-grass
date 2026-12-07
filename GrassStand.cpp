#include "GrassStand.h"

#include "GrassEquations.h"

#include <cmath>

namespace DekiGrass
{
using namespace Equations;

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
    out.x = InCell(cellX, ByteOf(tuft.x, 0u), fine);
    out.z = InCell(cellZ, ByteOf(tuft.x, 1u), fine);
    out.queue = LowHalf(tuft.y);
    out.reach = TuftReach(fine, kept);
    const float dx = out.x - eyeX;
    const float dz = out.z - eyeZ;
    const float d = std::sqrt(dx * dx + dz * dz);

    // Drawn by this ring from where the ring before hands it on to where
    // this one hands it on; and not thinned out: every tuft stands out to
    // allStand, then fewer by the square of the distance, each in its turn.
    return RingDraws(ring, d, radius, kEdgeSlack) &&
           StillStands(Standing(d, radius), PlaceInQueue(kept, HighHalf(tuft.y)), kThinSlack);
}

float CornerOf(int ring, int kept, int blade, int role)
{
    // Two bits, two bits, four bits, and the rest: a float holds it whole.
    return static_cast<float>(ring | kept << 2 | blade << 4 | role << 8);
}

ViewSides SidesOf(const float* toClip)
{
    // Left, right, bottom, top and near: w plus or minus clip x, y and z.
    const int rows[5] = { 0, 0, 1, 1, 2 };
    const float signs[5] = { 1.0f, -1.0f, 1.0f, -1.0f, 1.0f };
    ViewSides sides;
    for (int s = 0; s < 5; ++s)
    {
        SideOf(toClip, rows[s], signs[s], sides.side[s]);
    }
    return sides;
}

bool BoxInView(const ViewSides& sides, float x, float y, float z, float level, float upright)
{
    for (const float* side : sides.side)
    {
        if (!BoxWithin(side, x, y, z, level, upright))
        {
            return false;
        }
    }
    return true;
}

}  // namespace DekiGrass
