#include "editor/editor_scene_picker.h"

#include "editor/editor_utils.h"
#include "engine/sprite_geometry.h"
#include "engine/sprite_system.h"
#include "engine/transform.h"
#include "models.h"
Vec3 CScenePicker::RayPlaneHit(Ray ray)
{
    if (fabsf(ray.direction.y) < 0.0001f)
    {
        return ray.position;
    }

    const float t = -ray.position.y / ray.direction.y;

    return { ray.position.x + ray.direction.x * t, 0.0f, ray.position.z + ray.direction.z * t };
}

namespace
{
    constexpr float VIEWPORT_NEAR_PLANE = 0.1f;
    constexpr float VIEWPORT_FAR_PLANE = 1000.0f;

    Vec4 WorldToClip(const CViewportState& viewport, const Vec3& world, const Camera3D& camera)
    {
        const Mat4 view = Mat4::lookAt(camera.position, camera.target, camera.up);
        return CScenePicker::ProjectionMatrix(viewport, camera) * (view * Vec4{ world.x, world.y, world.z, 1.0f });
    }

    Vec2 ClipToScreen(const CViewportState& viewport, const Vec4& clip)
    {
        if (fabsf(clip.w) <= 0.000001f)
        {
            return { viewport.m_WindowPos.x, viewport.m_WindowPos.y };
        }

        const float nx = clip.x / clip.w * 0.5f + 0.5f;
        const float ny = -clip.y / clip.w * 0.5f + 0.5f;
        return { viewport.m_WindowPos.x + nx * viewport.m_WindowSize.x,
                 viewport.m_WindowPos.y + ny * viewport.m_WindowSize.y };
    }

    Vec4 ClipToNearPlane(const Vec4& behind, const Vec4& front)
    {
        const float t = (VIEWPORT_NEAR_PLANE - behind.w) / (front.w - behind.w);
        return Vec4{ behind.x + (front.x - behind.x) * t, behind.y + (front.y - behind.y) * t,
                     behind.z + (front.z - behind.z) * t, VIEWPORT_NEAR_PLANE };
    }
} // anonymous

Mat4 CScenePicker::ProjectionMatrix(const CViewportState& viewport, const Camera3D& camera)
{
    const float aspect = viewport.m_WindowSize.x / viewport.m_WindowSize.y;
    if (camera.projection == CAMERA_ORTHOGRAPHIC)
    {
        const float halfHeight = camera.fovy * 0.5f;
        return Mat4::ortho(-halfHeight * aspect, halfHeight * aspect, -halfHeight, halfHeight, VIEWPORT_NEAR_PLANE,
                           VIEWPORT_FAR_PLANE);
    }
    return Mat4::perspective(camera.fovy * DEG2RAD, aspect, VIEWPORT_NEAR_PLANE, VIEWPORT_FAR_PLANE);
}

Vec2 CScenePicker::WorldToScreen(const CViewportState& viewport, const Vec3& world, const Camera3D& camera)
{
    return ClipToScreen(viewport, WorldToClip(viewport, world, camera));
}

bool CScenePicker::WorldToVisibleScreen(const CViewportState& viewport, const Vec3& world, const Camera3D& camera,
                                        Vec2& outScreen)
{
    const Vec4 clip = WorldToClip(viewport, world, camera);
    if (clip.w < VIEWPORT_NEAR_PLANE)
    {
        return false;
    }
    outScreen = ClipToScreen(viewport, clip);
    return true;
}

bool CScenePicker::WorldSegmentToScreen(const CViewportState& viewport, const Vec3& from, const Vec3& to,
                                        const Camera3D& camera, Vec2& outFrom, Vec2& outTo)
{
    Vec4 clipFrom = WorldToClip(viewport, from, camera);
    Vec4 clipTo = WorldToClip(viewport, to, camera);
    if (clipFrom.w < VIEWPORT_NEAR_PLANE && clipTo.w < VIEWPORT_NEAR_PLANE)
    {
        return false;
    }
    if (clipFrom.w < VIEWPORT_NEAR_PLANE)
    {
        clipFrom = ClipToNearPlane(clipFrom, clipTo);
    }
    else if (clipTo.w < VIEWPORT_NEAR_PLANE)
    {
        clipTo = ClipToNearPlane(clipTo, clipFrom);
    }
    outFrom = ClipToScreen(viewport, clipFrom);
    outTo = ClipToScreen(viewport, clipTo);
    return true;
}

Ray CScenePicker::ScreenToWorldRay(const CViewportState& viewport, const Vec2& mouse, const Camera3D& camera)
{
    if (viewport.m_WindowSize.x <= 1.0f || viewport.m_WindowSize.y <= 1.0f)
    {
        return Ray{ camera.position, (camera.target - camera.position).normalized() };
    }

    const Vec2 localMouse = { mouse.x - viewport.m_WindowPos.x, mouse.y - viewport.m_WindowPos.y };
    return GetScreenToWorldRayEx(localMouse, camera, static_cast<int>(viewport.m_WindowSize.x),
                                 static_cast<int>(viewport.m_WindowSize.y));
}

bool CScenePicker::PickMeshTriangle(const CScene& scene, const CEntity& entity, int meshIndex, Ray ray,
                                    int& outTriangleIndex, int& outVertexCorner)
{
    const CMeshComponent* pMeshComponent = entity.GetMeshComponent();
    if (!pMeshComponent || !HasValidModelData(pMeshComponent->m_Model))
    {
        return false;
    }
    if (meshIndex < 0 || meshIndex >= pMeshComponent->m_Model.meshCount)
    {
        return false;
    }

    const Mesh& mesh = pMeshComponent->m_Model.meshes[meshIndex];
    if (!mesh.vertices || mesh.triangleCount <= 0)
    {
        return false;
    }

    const Mat4 transform = quark::ComposeMeshWorld(scene, entity);
    float bestDistance = FLT_MAX;
    int bestTriangle = -1;
    int bestCorner = 0;

    for (int triangleIndex = 0; triangleIndex < mesh.triangleCount; triangleIndex++)
    {
        int aIndices[3] = {};
        if (!CMeshOverrideService::GetTriangleVertexIndices(mesh, triangleIndex, aIndices))
        {
            continue;
        }

        Vec3 aVertices[3] = {};
        for (int i = 0; i < 3; i++)
        {
            aVertices[i] = transform *
                Vec3(mesh.vertices[aIndices[i] * 3 + 0], mesh.vertices[aIndices[i] * 3 + 1],
                     mesh.vertices[aIndices[i] * 3 + 2]);
        }

        const RayCollision hit = GetRayCollisionTriangle(ray, aVertices[0], aVertices[1], aVertices[2]);
        if (!hit.hit || hit.distance >= bestDistance)
        {
            continue;
        }

        bestDistance = hit.distance;
        bestTriangle = triangleIndex;

        float closestCornerDistance = FLT_MAX;
        for (int i = 0; i < 3; i++)
        {
            const float distanceToCorner = (hit.point - aVertices[i]).length();
            if (distanceToCorner < closestCornerDistance)
            {
                closestCornerDistance = distanceToCorner;
                bestCorner = i;
            }
        }
    }

    if (bestTriangle < 0)
    {
        return false;
    }

    outTriangleIndex = bestTriangle;
    outVertexCorner = bestCorner;
    return true;
}

bool CScenePicker::RaycastSprite(const CScene& scene, const CEntity& entity, Ray ray, float& outDistance)
{
    const CSpriteRendererComponent* pRenderer = entity.Get<CSpriteRendererComponent>();
    if (!pRenderer || !pRenderer->m_Enabled)
    {
        return false;
    }
    const quark::SSprite sprite = quark::CSpriteSystem::Get().GetSprite(*pRenderer);
    if (!sprite.m_IsValid)
    {
        return false;
    }
    const auto aCorners = quark::sprites::WorldCorners(sprite, pRenderer->m_FlipX, pRenderer->m_FlipY,
                                                       quark::ComposeWorld(scene, entity));
    const RayCollision first = GetRayCollisionTriangle(ray, aCorners[0], aCorners[1], aCorners[2]);
    const RayCollision second = GetRayCollisionTriangle(ray, aCorners[0], aCorners[2], aCorners[3]);
    outDistance = first.hit ? first.distance : second.distance;
    return first.hit || second.hit;
}

bool CScenePicker::RaycastEntity(const CScene& scene, const CEntity& entity, Ray ray, float& outDistance)
{
    float spriteDistance = FLT_MAX;
    const bool hitSprite = RaycastSprite(scene, entity, ray, spriteDistance);
    const CMeshComponent* pMesh = entity.GetMeshComponent();
    if (!pMesh || !pMesh->m_Enabled || !HasValidModelData(pMesh->m_Model))
    {
        outDistance = spriteDistance;
        return hitSprite;
    }

    const Mat4 transform = quark::ComposeMeshWorld(scene, entity);

    bool hitAny = hitSprite;
    float bestDistance = hitSprite ? spriteDistance : FLT_MAX;

    for (int i = 0; i < pMesh->m_Model.meshCount; i++)
    {
        const Mesh& m = pMesh->m_Model.meshes[i];

        for (int j = 0; j < m.triangleCount; j++)
        {
            int aIndices[3] = {};
            if (!CMeshOverrideService::GetTriangleVertexIndices(m, j, aIndices))
            {
                continue;
            }

            Vec3 aVerts[3];

            for (int k = 0; k < 3; k++)
            {
                aVerts[k] = Vec3Transform(
                    Vec3{
                        m.vertices[aIndices[k] * 3 + 0],
                        m.vertices[aIndices[k] * 3 + 1],
                        m.vertices[aIndices[k] * 3 + 2],
                    },
                    transform);
            }

            const RayCollision hit = GetRayCollisionTriangle(ray, aVerts[0], aVerts[1], aVerts[2]);

            if (hit.hit && hit.distance < bestDistance)
            {
                bestDistance = hit.distance;
                hitAny = true;
            }
        }
    }

    outDistance = bestDistance;
    return hitAny;
}
