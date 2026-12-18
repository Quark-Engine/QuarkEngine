#include "engine/transform.h"

#include <algorithm>
#include <cmath>

namespace quark
{
    Mat4 ComposeLocal(const CTransformComponent& transform)
    {
        if (transform.m_HasLocalMatrixOverride)
        {
            return transform.m_LocalMatrixOverride;
        }

        return Mat4::translation(transform.m_Position.x, transform.m_Position.y, transform.m_Position.z) *
            Mat4::rotationY(transform.m_Rotation.y * DEG2RAD) * Mat4::rotationX(transform.m_Rotation.x * DEG2RAD) *
            Mat4::rotationZ(transform.m_Rotation.z * DEG2RAD) *
            Mat4::scale(transform.m_Scale.x, transform.m_Scale.y, transform.m_Scale.z);
    }

    Mat4 ComposeLocal(const CEntity& entity)
    {
        const CTransformComponent* pTransform = entity.GetTransformComponent();
        if (!pTransform)
        {
            return Mat4::identity();
        }
        return ComposeLocal(*pTransform);
    }

    int IndexOfEntity(const CScene& scene, const CEntity& entity)
    {
        const std::vector<CEntity>& vEntities = scene.m_vEntities;
        if (!vEntities.empty() && &entity >= vEntities.data() && &entity < vEntities.data() + vEntities.size())
        {
            return static_cast<int>(&entity - vEntities.data());
        }
        return -1;
    }

    namespace
    {
        constexpr int MAX_TRANSFORM_DEPTH = 64;
        constexpr std::uint8_t WORLD_UNKNOWN = 0;
        constexpr std::uint8_t WORLD_VISITING = 1;
        constexpr std::uint8_t WORLD_KNOWN = 2;

        Mat4 ComposeWorldFixed(const CScene& scene, int entityIndex, int* pStack, int depth)
        {
            if (entityIndex < 0 || entityIndex >= static_cast<int>(scene.m_vEntities.size()))
            {
                return Mat4::identity();
            }

            if (depth >= MAX_TRANSFORM_DEPTH)
            {
                return ComposeLocal(scene.m_vEntities[entityIndex]);
            }

            for (int i = 0; i < depth; ++i)
            {
                if (pStack[i] == entityIndex)
                {
                    return ComposeLocal(scene.m_vEntities[entityIndex]);
                }
            }

            pStack[depth] = entityIndex;
            const CEntity& entity = scene.m_vEntities[entityIndex];
            Mat4 world = ComposeLocal(entity);
            if (entity.m_ParentId != entityIndex && entity.m_ParentId >= 0 &&
                entity.m_ParentId < static_cast<int>(scene.m_vEntities.size()))
            {
                world = ComposeWorldFixed(scene, entity.m_ParentId, pStack, depth + 1) * world;
            }
            return world;
        }
    } // anonymous

    Mat4 ComposeWorld(const CScene& scene, int entityIndex, std::vector<int>& vStack)
    {
        if (entityIndex < 0 || entityIndex >= static_cast<int>(scene.m_vEntities.size()))
        {
            return Mat4::identity();
        }

        if (std::find(vStack.begin(), vStack.end(), entityIndex) != vStack.end())
        {
            return ComposeLocal(scene.m_vEntities[entityIndex]);
        }

        vStack.push_back(entityIndex);
        const CEntity& entity = scene.m_vEntities[entityIndex];
        Mat4 world = ComposeLocal(entity);
        if (entity.m_ParentId != entityIndex && entity.m_ParentId >= 0 &&
            entity.m_ParentId < static_cast<int>(scene.m_vEntities.size()))
        {
            world = ComposeWorld(scene, entity.m_ParentId, vStack) * world;
        }
        vStack.pop_back();
        return world;
    }

    Mat4 ComposeWorld(const CScene& scene, int entityIndex)
    {
        int aStack[MAX_TRANSFORM_DEPTH];
        return ComposeWorldFixed(scene, entityIndex, aStack, 0);
    }

    Mat4 ComposeWorld(const CScene& scene, int entityIndex, SWorldMatrixCache& cache)
    {
        const int count = static_cast<int>(scene.m_vEntities.size());
        if (entityIndex < 0 || entityIndex >= count)
        {
            return Mat4::identity();
        }
        const int rootParent = scene.m_vEntities[static_cast<size_t>(entityIndex)].m_ParentId;
        if (rootParent == entityIndex || rootParent < 0 || rootParent >= count)
        {
            return ComposeLocal(scene.m_vEntities[static_cast<size_t>(entityIndex)]);
        }
        if (cache.m_vStates.size() != static_cast<size_t>(count))
        {
            cache.m_vStates.assign(static_cast<size_t>(count), WORLD_UNKNOWN);
            cache.m_vWorlds.resize(static_cast<size_t>(count));
            cache.m_vDepths.resize(static_cast<size_t>(count));
        }
        if (cache.m_vStates[static_cast<size_t>(entityIndex)] == WORLD_KNOWN)
        {
            return cache.m_vWorlds[static_cast<size_t>(entityIndex)];
        }
        int aChain[MAX_TRANSFORM_DEPTH];
        int length = 0;
        int cursor = entityIndex;
        while (cursor >= 0 && cache.m_vStates[static_cast<size_t>(cursor)] != WORLD_KNOWN)
        {
            if (length == MAX_TRANSFORM_DEPTH || cache.m_vStates[static_cast<size_t>(cursor)] == WORLD_VISITING)
            {
                for (int i = 0; i < length; ++i)
                {
                    cache.m_vStates[static_cast<size_t>(aChain[i])] = WORLD_UNKNOWN;
                }
                return ComposeWorld(scene, entityIndex);
            }
            cache.m_vStates[static_cast<size_t>(cursor)] = WORLD_VISITING;
            aChain[length++] = cursor;
            const int parent = scene.m_vEntities[static_cast<size_t>(cursor)].m_ParentId;
            cursor = parent != cursor && parent >= 0 && parent < count ? parent : -1;
        }
        const int ancestorDepth = cursor >= 0 ? cache.m_vDepths[static_cast<size_t>(cursor)] : 0;
        if (length + ancestorDepth > MAX_TRANSFORM_DEPTH)
        {
            for (int i = 0; i < length; ++i)
            {
                cache.m_vStates[static_cast<size_t>(aChain[i])] = WORLD_UNKNOWN;
            }
            return ComposeWorld(scene, entityIndex);
        }
        Mat4 world = cursor >= 0 ? cache.m_vWorlds[static_cast<size_t>(cursor)] : Mat4::identity();
        for (int i = length - 1; i >= 0; --i)
        {
            const size_t index = static_cast<size_t>(aChain[i]);
            world = cursor >= 0 || i < length - 1 ? world * ComposeLocal(scene.m_vEntities[index])
                                                  : ComposeLocal(scene.m_vEntities[index]);
            cache.m_vWorlds[index] = world;
            cache.m_vDepths[index] = ancestorDepth + length - i;
            cache.m_vStates[index] = WORLD_KNOWN;
        }
        return world;
    }

    Mat4 ComposeWorld(const CScene& scene, const CEntity& entity)
    {
        const int index = IndexOfEntity(scene, entity);
        if (index < 0)
        {
            return ComposeLocal(entity);
        }
        return ComposeWorld(scene, index);
    }

    Mat4 ComposeMeshWorld(const CScene& scene, const CEntity& entity)
    {
        const CMeshComponent* pMesh = entity.GetMeshComponent();
        if (!pMesh)
        {
            return ComposeWorld(scene, entity);
        }
        return ComposeWorld(scene, entity) * pMesh->m_Model.transform;
    }

    Mat4 ParentWorld(const CScene& scene, const CEntity& entity)
    {
        if (IndexOfEntity(scene, entity) < 0)
        {
            return Mat4::identity();
        }
        if (entity.m_ParentId < 0 || entity.m_ParentId >= static_cast<int>(scene.m_vEntities.size()))
        {
            return Mat4::identity();
        }
        if (&scene.m_vEntities[entity.m_ParentId] == &entity)
        {
            return Mat4::identity();
        }
        return ComposeWorld(scene, entity.m_ParentId);
    }

    bool TryInvertAffine(const Mat4& matrix, Mat4& inverse)
    {
        const float a00 = matrix.m[0];
        const float a01 = matrix.m[4];
        const float a02 = matrix.m[8];
        const float a10 = matrix.m[1];
        const float a11 = matrix.m[5];
        const float a12 = matrix.m[9];
        const float a20 = matrix.m[2];
        const float a21 = matrix.m[6];
        const float a22 = matrix.m[10];

        const float determinant =
            a00 * (a11 * a22 - a12 * a21) - a01 * (a10 * a22 - a12 * a20) + a02 * (a10 * a21 - a11 * a20);
        if (!std::isfinite(determinant) || std::fabs(determinant) <= 1e-15f)
        {
            return false;
        }

        const float inverseDeterminant = 1.0f / determinant;
        inverse = Mat4::identity();
        inverse.m[0] = (a11 * a22 - a12 * a21) * inverseDeterminant;
        inverse.m[4] = (a02 * a21 - a01 * a22) * inverseDeterminant;
        inverse.m[8] = (a01 * a12 - a02 * a11) * inverseDeterminant;
        inverse.m[1] = (a12 * a20 - a10 * a22) * inverseDeterminant;
        inverse.m[5] = (a00 * a22 - a02 * a20) * inverseDeterminant;
        inverse.m[9] = (a02 * a10 - a00 * a12) * inverseDeterminant;
        inverse.m[2] = (a10 * a21 - a11 * a20) * inverseDeterminant;
        inverse.m[6] = (a01 * a20 - a00 * a21) * inverseDeterminant;
        inverse.m[10] = (a00 * a11 - a01 * a10) * inverseDeterminant;

        const float tx = matrix.m[12];
        const float ty = matrix.m[13];
        const float tz = matrix.m[14];
        inverse.m[12] = -(inverse.m[0] * tx + inverse.m[4] * ty + inverse.m[8] * tz);
        inverse.m[13] = -(inverse.m[1] * tx + inverse.m[5] * ty + inverse.m[9] * tz);
        inverse.m[14] = -(inverse.m[2] * tx + inverse.m[6] * ty + inverse.m[10] * tz);
        return true;
    }

    bool HasNegativeDeterminant(const Mat4& matrix)
    {
        const float determinant = matrix.m[0] * (matrix.m[5] * matrix.m[10] - matrix.m[9] * matrix.m[6]) -
            matrix.m[4] * (matrix.m[1] * matrix.m[10] - matrix.m[9] * matrix.m[2]) +
            matrix.m[8] * (matrix.m[1] * matrix.m[6] - matrix.m[5] * matrix.m[2]);
        return determinant < 0.0f;
    }

    void DecomposeLocal(const Mat4& parentWorld, const Mat4& world, CTransformComponent& out)
    {
        Mat4 inverseParent;
        const Mat4 local = TryInvertAffine(parentWorld, inverseParent) ? inverseParent * world : world;
        out.m_Position = Vec3(local.m[12], local.m[13], local.m[14]);

        Mat4 parent3x3{};
        Mat4 world3x3{};
        for (int column = 0; column < 3; ++column)
        {
            for (int row = 0; row < 3; ++row)
            {
                parent3x3.m[column * 4 + row] = parentWorld.m[column * 4 + row];
                world3x3.m[column * 4 + row] = world.m[column * 4 + row];
            }
        }

        Vec3 scale = { Mat4Column(local, 0).length(), Mat4Column(local, 1).length(), Mat4Column(local, 2).length() };
        if (scale.x < 1e-6f)
        {
            scale.x = 1.0f;
        }
        if (scale.y < 1e-6f)
        {
            scale.y = 1.0f;
        }
        if (scale.z < 1e-6f)
        {
            scale.z = 1.0f;
        }

        for (int iteration = 0; iteration < 16; ++iteration)
        {
            Mat4 inverseScale{};
            inverseScale.m[0] = (scale.x > 1e-6f) ? 1.0f / scale.x : 1.0f;
            inverseScale.m[5] = (scale.y > 1e-6f) ? 1.0f / scale.y : 1.0f;
            inverseScale.m[10] = (scale.z > 1e-6f) ? 1.0f / scale.z : 1.0f;

            Mat4 rotation = Mat4PolarRotation(Mat4Transpose(parent3x3) * world3x3 * inverseScale);

            const Mat4 scaledRotation = parent3x3 * rotation;
            for (int column = 0; column < 3; ++column)
            {
                const Vec3 a = Mat4Column(scaledRotation, column);
                const Vec3 b = Mat4Column(world3x3, column);
                const float denominator = Vec3SquaredLength(a);
                float next = (denominator > 1e-6f) ? Vec3Dot(a, b) / denominator : 0.0f;
                if (next < 0.0f)
                {
                    next = 0.0f;
                }
                if (column == 0)
                {
                    scale.x = next;
                }
                else if (column == 1)
                {
                    scale.y = next;
                }
                else
                {
                    scale.z = next;
                }
            }

            if (iteration == 15)
            {
                const Vec3 right = Mat4Column(rotation, 0);
                const Vec3 up = Mat4Column(rotation, 1);
                const Vec3 dir = Mat4Column(rotation, 2);
                out.m_Rotation = Vec3(std::asin(std::clamp(-dir.y, -1.0f, 1.0f)) * RAD2DEG,
                                      std::atan2(dir.x, dir.z) * RAD2DEG, std::atan2(right.y, up.y) * RAD2DEG);
            }
        }
        out.m_Scale = scale;

        constexpr float K_EPSILON = 0.0001f;
        auto cleanup = [](float& value)
        {
            if (std::fabs(value) < K_EPSILON)
            {
                value = 0.0f;
            }
            if (std::fabs(value - 1.0f) < K_EPSILON)
            {
                value = 1.0f;
            }
        };
        cleanup(out.m_Position.x);
        cleanup(out.m_Position.y);
        cleanup(out.m_Position.z);
        cleanup(out.m_Rotation.x);
        cleanup(out.m_Rotation.y);
        cleanup(out.m_Rotation.z);
        cleanup(out.m_Scale.x);
        cleanup(out.m_Scale.y);
        cleanup(out.m_Scale.z);
    }

    void DecomposeWorld(const Mat4& world, CTransformComponent& out)
    {
        DecomposeLocal(Mat4::identity(), world, out);
    }
} // quark
