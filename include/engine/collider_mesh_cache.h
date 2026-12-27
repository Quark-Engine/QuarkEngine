#ifndef __ENGINE_COLLIDER_MESH_CACHE_H__
#define __ENGINE_COLLIDER_MESH_CACHE_H__

#include "QuarkCore/QuarkCore.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

class CCollisionComponent;
class CEntity;

namespace quark::physics
{
    struct SColliderTriangle
    {
        Vec3 m_V0 = { 0.0f, 0.0f, 0.0f };
        Vec3 m_V1 = { 0.0f, 0.0f, 0.0f };
        Vec3 m_V2 = { 0.0f, 0.0f, 0.0f };
        Vec3 m_Normal = { 0.0f, 1.0f, 0.0f };
        BoundingBox m_Bounds{};
    };

    struct SColliderMesh
    {
        std::vector<SColliderTriangle> m_vTriangles;
        std::vector<Vec3> m_vConvexVertices;
        BoundingBox m_Bounds{};
    };

    class CColliderMeshCache
    {
    public:
        std::shared_ptr<const SColliderMesh> GetMesh(const CEntity& entity, const Mat4& world,
                                                     const CCollisionComponent& collider);
        void EndStep();
        void Clear();
        std::size_t GetSize() const
        {
            return m_Entries.size();
        }

    private:
        struct SEntry
        {
            std::uint64_t m_SourceHash = 0;
            std::uint64_t m_LastUsedStep = 0;
            bool m_Convex = false;
            Vec3 m_Center = { 0.0f, 0.0f, 0.0f };
            Mat4 m_World;
            Mat4 m_ModelTransform;
            std::shared_ptr<const SColliderMesh> m_pMesh;
        };

        static std::shared_ptr<const SColliderMesh> BuildMesh(const CEntity& entity, const Mat4& world,
                                                              const CCollisionComponent& collider);

        std::unordered_map<int, SEntry> m_Entries;
        std::uint64_t m_Step = 1;
    };
} // quark::physics

#endif // __ENGINE_COLLIDER_MESH_CACHE_H__
