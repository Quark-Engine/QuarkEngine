#include "test_harness.h"

#include "editable_mesh.h"

#include <algorithm>

namespace
{
    CEditableMesh MakeUnitCube()
    {
        CEditableMesh mesh;
        for (int corner = 0; corner < 8; ++corner)
        {
            SEditableVertex vertex;
            vertex.m_Position = Vec3((corner & 1) ? 0.5f : -0.5f,
                                     (corner & 2) ? 0.5f : -0.5f,
                                     (corner & 4) ? 0.5f : -0.5f);
            mesh.m_vVertices.push_back(vertex);
        }
        return mesh;
    }
} // anonymous

TEST(EditableMesh, UntouchedCubeHasNoStrayVertices)
{
    CHECK(FindStrayEditableVertices(MakeUnitCube()).empty());
}

TEST(EditableMesh, VertexDraggedFarAwayIsReported)
{
    CEditableMesh mesh = MakeUnitCube();
    mesh.m_vVertices[4].m_Position = Vec3(-0.5f, -1000.5f, -1.05f);
    mesh.m_vVertices[7].m_Position = Vec3(0.5f, -1000.5f, -1.05f);

    const std::vector<int> vStray = FindStrayEditableVertices(mesh);
    CHECK(vStray.size() == 2);
    CHECK(std::find(vStray.begin(), vStray.end(), 4) != vStray.end());
    CHECK(std::find(vStray.begin(), vStray.end(), 7) != vStray.end());
}

TEST(EditableMesh, ModerateEditIsNotReported)
{
    CEditableMesh mesh = MakeUnitCube();
    mesh.m_vVertices[0].m_Position = Vec3(-2.0f, -2.0f, -2.0f);
    CHECK(FindStrayEditableVertices(mesh).empty());
}

TEST(EditableMesh, DegenerateMeshIsNotReported)
{
    CEditableMesh mesh;
    for (int i = 0; i < 6; ++i)
    {
        mesh.m_vVertices.push_back(SEditableVertex{});
    }
    mesh.m_vVertices.back().m_Position = Vec3(100.0f, 0.0f, 0.0f);
    CHECK(FindStrayEditableVertices(mesh).empty());
}
