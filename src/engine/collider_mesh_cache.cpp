#include "engine/collider_mesh_cache.h"
#include "component.h"
#include "entity.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cstring>

namespace quark::physics
{
    namespace
    {
        constexpr float MIN_NORMAL_LENGTH = 1e-6f;
        constexpr std::uint64_t MAX_UNUSED_STEPS = 300;
        constexpr std::uint64_t HASH_PRIME = 0x9E3779B97F4A7C15ull;
        constexpr std::size_t HASH_LANES = 4;

        std::uint64_t MixHash(std::uint64_t hash, std::uint64_t value)
        {
            hash = (hash ^ value) * HASH_PRIME;
            return hash ^ (hash >> 32);
        }

        std::uint64_t HashBlock(std::uint64_t hash, const void* pData, std::size_t size)
        {
            const unsigned char* pBytes = static_cast<const unsigned char*>(pData);
            std::array<std::uint64_t, HASH_LANES> aLanes = { hash, hash + 1, hash + 2, hash + 3 };
            std::size_t offset = 0;
            for (; offset + sizeof(aLanes) <= size; offset += sizeof(aLanes))
            {
                std::array<std::uint64_t, HASH_LANES> aWords;
                std::memcpy(aWords.data(), pBytes + offset, sizeof(aWords));
                for (std::size_t lane = 0; lane < HASH_LANES; ++lane)
                {
                    aLanes[lane] = MixHash(aLanes[lane], aWords[lane]);
                }
            }
            for (; offset < size; offset += sizeof(std::uint64_t))
            {
                std::uint64_t word = 0;
                std::memcpy(&word, pBytes + offset, std::min(sizeof(word), size - offset));
                aLanes[0] = MixHash(aLanes[0], word);
            }
            std::uint64_t result = MixHash(hash, size);
            for (const std::uint64_t lane : aLanes)
            {
                result = MixHash(result, lane);
            }
            return result;
        }

        std::uint64_t HashSource(const CMeshComponent* pMesh)
        {
            std::uint64_t hash = HASH_PRIME;
            if (!pMesh)
            {
                return hash;
            }
            if (pMesh->m_Model.meshCount > 0 && pMesh->m_Model.meshes)
            {
                for (int meshIndex = 0; meshIndex < pMesh->m_Model.meshCount; ++meshIndex)
                {
                    const Mesh& mesh = pMesh->m_Model.meshes[meshIndex];
                    if (!mesh.vertices || mesh.vertexCount <= 0)
                    {
                        continue;
                    }
                    hash = HashBlock(hash, mesh.vertices,
                                     static_cast<std::size_t>(mesh.vertexCount) * 3 * sizeof(*mesh.vertices));
                    if (mesh.indices && mesh.triangleCount > 0)
                    {
                        hash = HashBlock(hash, mesh.indices,
                                         static_cast<std::size_t>(mesh.triangleCount) * 3 * sizeof(*mesh.indices));
                    }
                }
                return hash;
            }
            if (pMesh->m_IsEditableMesh)
            {
                for (const SEditableVertex& vertex : pMesh->m_EditableMesh.m_vVertices)
                {
                    hash = HashBlock(hash, &vertex.m_Position, sizeof(vertex.m_Position));
                }
                for (const SEditableTriangle& triangle : pMesh->m_EditableMesh.m_vTriangles)
                {
                    const std::array<int, 3> aCorners = { triangle.m_A, triangle.m_B, triangle.m_C };
                    hash = HashBlock(hash, aCorners.data(), sizeof(aCorners));
                }
            }
            return hash;
        }

        bool IsSame(const Mat4& a, const Mat4& b)
        {
            return std::memcmp(a.m, b.m, sizeof(a.m)) == 0;
        }
    } // anonymous

    std::shared_ptr<const SColliderMesh> CColliderMeshCache::GetMesh(const CEntity& entity, const Mat4& world,
                                                                     const CCollisionComponent& collider)
    {
        const CMeshComponent* pMesh = entity.GetMeshComponent();
        const Mat4 modelTransform = pMesh ? Mat4(pMesh->m_Model.transform) : Mat4::identity();
        const std::uint64_t sourceHash = HashSource(pMesh);
        SEntry& entry = m_Entries[entity.m_Id];
        const bool isCurrent = entry.m_LastUsedStep != 0 && entry.m_SourceHash == sourceHash &&
            entry.m_Convex == collider.m_Convex &&
            std::memcmp(&entry.m_Center, &collider.m_Center, sizeof(entry.m_Center)) == 0 &&
            IsSame(entry.m_World, world) && IsSame(entry.m_ModelTransform, modelTransform);
        entry.m_LastUsedStep = m_Step;
        if (!isCurrent)
        {
            entry.m_SourceHash = sourceHash;
            entry.m_Convex = collider.m_Convex;
            entry.m_Center = collider.m_Center;
            entry.m_World = world;
            entry.m_ModelTransform = modelTransform;
            entry.m_pMesh = BuildMesh(entity, world, collider);
        }
        return entry.m_pMesh;
    }

    void CColliderMeshCache::EndStep()
    {
        std::erase_if(m_Entries,
                      [this](const auto& entry)
                      {
                          return entry.second.m_LastUsedStep + MAX_UNUSED_STEPS < m_Step;
                      });
        ++m_Step;
    }

    void CColliderMeshCache::Clear()
    {
        m_Entries.clear();
    }

    std::shared_ptr<const SColliderMesh> CColliderMeshCache::BuildMesh(const CEntity& entity, const Mat4& world,
                                                                       const CCollisionComponent& collider)
    {
        auto pResult = std::make_shared<SColliderMesh>();
        const CMeshComponent* pMeshComp = entity.GetMeshComponent();
        Vec3 bMin{ FLT_MAX, FLT_MAX, FLT_MAX };
        Vec3 bMax{ -FLT_MAX, -FLT_MAX, -FLT_MAX };

        auto appendTriangle = [&](const Vec3& w0, const Vec3& w1, const Vec3& w2)
        {
            const Vec3 e1 = w1 - w0;
            const Vec3 e2 = w2 - w0;
            Vec3 n = e1.cross(e2);
            const float nLen = n.length();
            if (nLen <= MIN_NORMAL_LENGTH)
            {
                return;
            }
            n = n * (1.0f / nLen);

            SColliderTriangle tri;
            tri.m_V0 = w0;
            tri.m_V1 = w1;
            tri.m_V2 = w2;
            tri.m_Normal = n;
            tri.m_Bounds.min = { std::min({ w0.x, w1.x, w2.x }), std::min({ w0.y, w1.y, w2.y }),
                                 std::min({ w0.z, w1.z, w2.z }) };
            tri.m_Bounds.max = { std::max({ w0.x, w1.x, w2.x }), std::max({ w0.y, w1.y, w2.y }),
                                 std::max({ w0.z, w1.z, w2.z }) };
            pResult->m_vTriangles.push_back(tri);

            bMin.x = std::min(bMin.x, tri.m_Bounds.min.x);
            bMin.y = std::min(bMin.y, tri.m_Bounds.min.y);
            bMin.z = std::min(bMin.z, tri.m_Bounds.min.z);
            bMax.x = std::max(bMax.x, tri.m_Bounds.max.x);
            bMax.y = std::max(bMax.y, tri.m_Bounds.max.y);
            bMax.z = std::max(bMax.z, tri.m_Bounds.max.z);
        };

        const Vec3 centerOffset = Vec3(world * collider.m_Center) - Vec3(world * Vec3{ 0.0f, 0.0f, 0.0f });
        if (pMeshComp && pMeshComp->m_Model.meshCount > 0 && pMeshComp->m_Model.meshes)
        {
            const Mat4 meshWorld = world * pMeshComp->m_Model.transform;
            for (int m = 0; m < pMeshComp->m_Model.meshCount; ++m)
            {
                const Mesh& mesh = pMeshComp->m_Model.meshes[m];
                if (!mesh.vertices || mesh.vertexCount <= 0)
                {
                    continue;
                }
                const auto readVertex = [&](int idx) -> Vec3
                {
                    const Vec3 local{ mesh.vertices[idx * 3 + 0], mesh.vertices[idx * 3 + 1],
                                      mesh.vertices[idx * 3 + 2] };
                    return Vec3(meshWorld * local) + centerOffset;
                };
                if (mesh.indices && mesh.triangleCount > 0)
                {
                    pResult->m_vTriangles.reserve(pResult->m_vTriangles.size() +
                                                  static_cast<size_t>(mesh.triangleCount));
                    for (int t = 0; t < mesh.triangleCount; ++t)
                    {
                        const int i0 = mesh.indices[t * 3 + 0];
                        const int i1 = mesh.indices[t * 3 + 1];
                        const int i2 = mesh.indices[t * 3 + 2];
                        if (i0 < mesh.vertexCount && i1 < mesh.vertexCount && i2 < mesh.vertexCount)
                        {
                            appendTriangle(readVertex(i0), readVertex(i1), readVertex(i2));
                        }
                    }
                }
                else if (mesh.vertexCount >= 3)
                {
                    const int triCount = mesh.vertexCount / 3;
                    pResult->m_vTriangles.reserve(pResult->m_vTriangles.size() + static_cast<size_t>(triCount));
                    for (int t = 0; t < triCount; ++t)
                    {
                        appendTriangle(readVertex(t * 3 + 0), readVertex(t * 3 + 1), readVertex(t * 3 + 2));
                    }
                }
            }
        }
        else if (pMeshComp && pMeshComp->m_IsEditableMesh && !pMeshComp->m_EditableMesh.m_vVertices.empty() &&
                 !pMeshComp->m_EditableMesh.m_vTriangles.empty())
        {
            const auto& vVerts = pMeshComp->m_EditableMesh.m_vVertices;
            const auto& vTris = pMeshComp->m_EditableMesh.m_vTriangles;
            pResult->m_vTriangles.reserve(vTris.size());
            for (const SEditableTriangle& tri : vTris)
            {
                if (tri.m_A >= 0 && tri.m_B >= 0 && tri.m_C >= 0 && static_cast<size_t>(tri.m_A) < vVerts.size() &&
                    static_cast<size_t>(tri.m_B) < vVerts.size() && static_cast<size_t>(tri.m_C) < vVerts.size())
                {
                    appendTriangle(Vec3(world * vVerts[static_cast<size_t>(tri.m_A)].m_Position) + centerOffset,
                                   Vec3(world * vVerts[static_cast<size_t>(tri.m_B)].m_Position) + centerOffset,
                                   Vec3(world * vVerts[static_cast<size_t>(tri.m_C)].m_Position) + centerOffset);
                }
            }
        }

        if (pResult->m_vTriangles.empty())
        {
            return nullptr;
        }

        pResult->m_Bounds = { bMin, bMax };
        if (collider.m_Convex)
        {
            pResult->m_vConvexVertices.reserve(pResult->m_vTriangles.size() * 3);
            auto addUniqueVertex = [&](const Vec3& pt)
            {
                for (const Vec3& existing : pResult->m_vConvexVertices)
                {
                    if ((existing - pt).lengthSquared() <= 1e-8f)
                    {
                        return;
                    }
                }
                pResult->m_vConvexVertices.push_back(pt);
            };
            for (const SColliderTriangle& tri : pResult->m_vTriangles)
            {
                addUniqueVertex(tri.m_V0);
                addUniqueVertex(tri.m_V1);
                addUniqueVertex(tri.m_V2);
            }
        }
        return pResult;
    }
} // quark::physics
