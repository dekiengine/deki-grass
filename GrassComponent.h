#pragma once

#include "DekiGrassAPI.h"

#include "deki-3d/Mesh3D.h"
#include "deki-3d/MeshSourceComponent.h"
#include "deki-rendering/ShaderAsset.h"

#include <deki/assets/AssetRef.h>
#include <deki/providers/Buffer.h>
#include <deki/reflection/Property.h>

#include <cstdint>
#include <string>

namespace DekiTerrain
{
class TerrainComponent;
}

namespace DekiGrass
{

/// Grass on the Terrain round the camera, every blade a solid shape: no
/// picture is cut out, so a GPU that skips what a solid surface hides (as a
/// handheld's does) draws a meadow as cheaply as any mesh of its size.
///
/// The CPU makes the blades once, in rings round the camera: close ones dense
/// and fine, far ones fewer and broader. Each ring is cut into blocks, and
/// of the blocks the camera sees only the tufts that stand are drawn (most do
/// not at any one time: thinned out with distance, or where no grass grows).
/// The GPU stands every blade on the ground where it is in the world, grown
/// where the ground shows the Terrain's chosen layer (and its mask is
/// painted), coloured by the ground under it and bent by the wind, so grass
/// stays where it is as the camera moves. Near the rings' edge blades shrink
/// into the ground, so none appears or vanishes at once.
///
/// Put it on a child of the Terrain's object, with a Mesh, and leave that
/// child at its parent's origin, unturned.
DEKI_CATEGORY("3D")
DEKI_DESCRIPTION("Grass round the camera on the Terrain, every blade solid. Put it on a child of the Terrain with a "
                 "Mesh.")
class DEKI_GRASS_API GrassComponent : public Deki3D::MeshSourceComponent
{
public:
    GrassComponent();
    ~GrassComponent() override;

    DEKI_TOOLTIP("The ground layer grass grows on, by its place in the Terrain's layers (the first is 0). -1 grows "
                 "it on all ground.")
    DEKI_RANGE(-1, 15)
    DEKI_EXPORT
    int32_t layer = 0;

    DEKI_TOOLTIP("A mask painted on the Terrain that also has to be painted for grass to grow, by its name. Empty "
                 "for none.")
    DEKI_EXPORT
    std::string mask;

    DEKI_TOOLTIP("How far from the camera grass grows, in metres. Beyond it the ground's own colour carries on.")
    DEKI_RANGE(4, 150)
    DEKI_EXPORT
    float radius = 50.0f;

    DEKI_TOOLTIP("Metres between tufts close to the camera; further out they are further apart. Smaller is denser and "
                 "costs more.")
    DEKI_RANGE(0.08f, 2)
    DEKI_EXPORT
    float spacing = 0.35f;

    DEKI_TOOLTIP("Blades a tuft.")
    DEKI_RANGE(1, 12)
    DEKI_EXPORT
    int32_t blades = 5;

    DEKI_TOOLTIP("How tall the blades are, in metres. Each is a little taller or shorter than this.")
    DEKI_RANGE(0.05f, 2)
    DEKI_EXPORT
    float height = 0.45f;

    DEKI_TOOLTIP("How wide a blade is at its widest, in metres.")
    DEKI_RANGE(0.005f, 0.3f)
    DEKI_EXPORT
    float width = 0.08f;

    DEKI_TOOLTIP("How hard the wind bends the blades, 0 to 1. The Sky's Wind Direction says which way.")
    DEKI_SLIDER(0, 1)
    DEKI_EXPORT
    float wind = 0.5f;

    DEKI_TOOLTIP("The shader that stands the blades and colours them: this package's shaders/grass.shader, or your "
                 "own copy.")
    DEKI_EXPORT
    Deki::AssetRef<DekiRendering::ShaderAsset> shader;

    const Deki3D::Mesh3D* ProvideMesh() override;
    const Deki3D::Mesh3D* ProvideMeshSeen(const Deki3D::MeshView& view, float pixelsAcross) override;
    const Deki3D::Material3D* ProvideMaterials(uint16_t& outCount) override;

    /// How many blades the rings hold, drawn or not; and their triangles.
    uint32_t BladeCount() const { return m_Blades; }
    uint32_t TriangleCount() const { return m_IndexCount / 3; }

private:
    /// A square of one ring's cells, round the camera's cell: its tufts,
    /// their run of indices, and the cells it covers (the tufts', not the
    /// square's).
    struct Block
    {
        int32_t ring = 0;
        int32_t i0 = 0;
        int32_t i1 = 0;
        int32_t j0 = 0;
        int32_t j1 = 0;
        uint32_t firstIndex = 0;
        uint32_t indexCount = 0;
        uint32_t firstTuft = 0;
        uint32_t tuftCount = 0;
    };

    /// A tuft of the mesh: its cell in its ring, round the camera's, and its
    /// blades' corners in m_Vertices, one blade after another.
    struct Tuft
    {
        int16_t i = 0;
        int16_t j = 0;
        uint8_t ring = 0;
        uint8_t curved = 0;  // its blades have five corners
        uint32_t firstVertex = 0;
    };

    /// The most runs of blocks drawn: past it, a run takes the blocks
    /// between it and the one before too.
    static constexpr int kMostParts = 16;

    bool BuildMesh();
    bool BuildField(DekiTerrain::TerrainComponent& terrain);
    bool BuildNoise();
    void SetUpMesh();
    void FindSeenBlocks(const Deki3D::MeshView& view);
    void ChooseParts();
    bool ChooseStanding(const Deki3D::MeshView& view);

    Deki3D::Mesh3D m_Mesh;
    Deki3D::Submesh3D m_Part;
    // The runs of blocks the view sees, this frame.
    Deki3D::Submesh3D m_Seen[kMostParts];
    Deki::Buffer<Block> m_Blocks;
    // The blocks the view sees, this frame, in the mesh's order.
    Deki::Buffer<uint32_t> m_SeenBlocks;
    uint32_t m_SeenCount = 0;
    Deki::Buffer<Tuft> m_Tufts;
    int m_BladesOf[3] = { 1, 1, 1 };  // blades a tuft, in each ring
    // The tufts that stand in the blocks the view sees, this frame: their
    // corners, copied out of the mesh. Without a revision, as it changes
    // every frame.
    Deki3D::Mesh3D m_Standing;
    Deki3D::Submesh3D m_StandingPart;
    Deki::Buffer<Deki3D::VertexPNTC> m_StandingVertices;
    Deki::Buffer<uint32_t> m_StandingIndices;
    Deki3D::Material3D m_Material;
    Deki::Buffer<Deki3D::VertexPNTC> m_Vertices;
    Deki::Buffer<uint32_t> m_Indices;
    uint32_t m_IndexCount = 0;
    uint32_t m_Blades = 0;
    uint64_t m_MeshKey = 0;

    // The ground, as the GPU reads it: height in red and green (a high and a
    // low byte, which blend between texels as the height would), where grass
    // grows in blue. In the other, twice as wide: the ground's own colour on
    // the left, for the blades' roots, and the blades' on the right.
    Deki::Buffer<uint8_t> m_FieldPixels;
    Deki::Buffer<uint8_t> m_ColourPixels;
    Deki3D::Texture3D m_Field;
    Deki3D::Texture3D m_Colour;
    // Smooth noise that tiles, for the shader to read in place of working
    // it out at every corner: the tall and short patches in red, the gusts
    // in green and blue. Made once.
    Deki::Buffer<uint8_t> m_NoisePixels;
    Deki3D::Texture3D m_Noise;
    // The ground's lowest and highest in squares of the field's texels, so a
    // block's box reaches only as high and low as the ground under it.
    Deki::Buffer<float> m_HeightSquares;
    uint64_t m_FieldKey = 0;
    float m_Size = 0.0f;
    float m_Lowest = 0.0f;
    float m_Range = 1.0f;
};

}  // namespace DekiGrass
