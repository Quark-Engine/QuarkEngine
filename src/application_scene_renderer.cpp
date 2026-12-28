#include "application_scene_renderer.h"

#include "engine/directional_shadow.h"
#include "engine/frustum.h"

#include "component.h"
#include "editor/editor_preferences.h"
#include "lighting.h"
#include "models.h"
#include "scene.h"
#include "tex.h"
#include "engine/cpu_task_pool.h"
#include "engine/profiler.h"
#include "engine/skeletal_animation.h"
#include "engine/sorted_renderer.h"
#include "engine/transform.h"

#include <cfloat>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <algorithm>
#include <chrono>
#include <future>
#include <unordered_map>
#include <string>
namespace
{
    constexpr float WIREFRAME_PERSPECTIVE_SCALE = 0.998f;
    constexpr float WIREFRAME_ORTHO_OFFSET = 0.01f;
    constexpr float SORTED_CULLING_MARGIN = 1.02f;

    float ElapsedMilliseconds(const std::chrono::steady_clock::time_point& start)
    {
        return std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
    }

    void ExpandBoundsWithPoint(BoundingBox& bounds, const Vec3& point);

    void HashBytes(std::uint64_t& hash, const void* pData, std::size_t size)
    {
        const auto* pBytes = static_cast<const unsigned char*>(pData);
        for (std::size_t i = 0; i < size; ++i)
        {
            hash ^= pBytes[i];
            hash *= 1099511628211ull;
        }
    }

    template <typename T> void HashValue(std::uint64_t& hash, const T& value)
    {
        HashBytes(hash, &value, sizeof(value));
    }

    std::uint64_t CombineHash(std::uint64_t hash, const void* pData, std::size_t size)
    {
        HashBytes(hash, pData, size);
        return hash;
    }

    BoundingBox GetWorldBounds(CMeshComponent* pMesh, const Mat4& worldTransform)
    {
        if (pMesh->m_BoundsDirty)
        {
            pMesh->m_CachedLocalBounds = GetModelBoundingBox(pMesh->m_Model);
            pMesh->m_BoundsDirty = false;
        }

        const BoundingBox local = pMesh->m_CachedLocalBounds;
        const Vec3 aCorners[8] = {
            { local.min.x, local.min.y, local.min.z }, { local.max.x, local.min.y, local.min.z },
            { local.min.x, local.max.y, local.min.z }, { local.max.x, local.max.y, local.min.z },
            { local.min.x, local.min.y, local.max.z }, { local.max.x, local.min.y, local.max.z },
            { local.min.x, local.max.y, local.max.z }, { local.max.x, local.max.y, local.max.z }
        };

        BoundingBox world = { Vec3{ FLT_MAX, FLT_MAX, FLT_MAX }, Vec3{ -FLT_MAX, -FLT_MAX, -FLT_MAX } };
        for (const Vec3& corner : aCorners)
        {
            const Vec3 point = Vec3(worldTransform * corner);
            ExpandBoundsWithPoint(world, point);
        }
        return world;
    }

    bool IsBoundsVisible(const BoundingBox& bounds, const Camera3D& camera, float aspectRatio)
    {
        const quark::SFrustum frustum = quark::BuildCameraFrustum(camera, aspectRatio);
        return quark::IntersectsAabb(frustum, bounds);
    }

    Mat4 BuildWireframeDepthBias(const Camera3D& camera)
    {
        const Vec3 eye = camera.position;
        if (camera.projection == CAMERA_ORTHOGRAPHIC)
        {
            const Vec3 toEye = (eye - camera.target).normalized() * WIREFRAME_ORTHO_OFFSET;
            return Mat4::translation(toEye.x, toEye.y, toEye.z);
        }
        return Mat4::translation(eye.x, eye.y, eye.z) *
            Mat4::scale(WIREFRAME_PERSPECTIVE_SCALE, WIREFRAME_PERSPECTIVE_SCALE, WIREFRAME_PERSPECTIVE_SCALE) *
            Mat4::translation(-eye.x, -eye.y, -eye.z);
    }

    void ExpandBoundsWithPoint(BoundingBox& bounds, const Vec3& point)
    {
        bounds.min.x = fminf(bounds.min.x, point.x);
        bounds.min.y = fminf(bounds.min.y, point.y);
        bounds.min.z = fminf(bounds.min.z, point.z);
        bounds.max.x = fmaxf(bounds.max.x, point.x);
        bounds.max.y = fmaxf(bounds.max.y, point.y);
        bounds.max.z = fmaxf(bounds.max.z, point.z);
    }

    BoundingBox ComputeSceneBounds(const CScene& scene, const std::vector<SSceneEntityFrameData>& vFrameData)
    {
        BoundingBox bounds = { { FLT_MAX, FLT_MAX, FLT_MAX }, { -FLT_MAX, -FLT_MAX, -FLT_MAX } };
        bool hasBounds = false;

        for (const auto& entity : scene.m_vEntities)
        {
            const CMeshComponent* pMesh = entity.GetMeshComponent();
            if (!pMesh || !pMesh->m_Enabled || pMesh->m_Model.meshCount <= 0 || !pMesh->m_Model.meshes)
            {
                continue;
            }

            const int entityIndex = static_cast<int>(&entity - scene.m_vEntities.data());
            if (entityIndex >= static_cast<int>(vFrameData.size()) || !vFrameData[entityIndex].m_HasMesh)
            {
                continue;
            }

            const BoundingBox& worldBounds = vFrameData[entityIndex].m_WorldBounds;
            ExpandBoundsWithPoint(bounds, worldBounds.min);
            ExpandBoundsWithPoint(bounds, worldBounds.max);
            hasBounds = true;
        }

        if (!hasBounds)
        {
            bounds.min = { -5.0f, -5.0f, -5.0f };
            bounds.max = { 5.0f, 5.0f, 5.0f };
        }

        return bounds;
    }

    void SetModelShader(Model& model, Shader& shader)
    {
        for (int i = 0; i < model.materialCount; i++)
        {
            model.materials[i].shader = &shader;
        }
    }

    void SetShaderLightEnabled(Shader shader, int location, bool enabled)
    {
        int enabledValue = enabled ? 1 : 0;
        SetShaderValue(shader, location, &enabledValue, SHADER_UNIFORM_INT);
    }

    void DisableAllShaderLights(Shader shader, const std::array<int, QC_MAX_LIGHTS>& aLocations)
    {
        for (int slot = 0; slot < QC_MAX_LIGHTS; slot++)
        {
            SetShaderLightEnabled(shader, aLocations[slot], false);
        }
    }

    bool PrepareSceneLightUniforms(CScene& scene, CLightRegistry& lights, Shader shader,
                                   const std::array<int, QC_MAX_LIGHTS>& aLightEnabledLocations,
                                   const Vec3& sceneCenter, const std::vector<SSceneEntityFrameData>& vFrameData)
    {
        DisableAllShaderLights(shader, aLightEnabledLocations);

        bool hasActiveSceneLight = false;
        for (int entityIndex = 0; entityIndex < static_cast<int>(scene.m_vEntities.size()); ++entityIndex)
        {
            CEntity& e = scene.m_vEntities[entityIndex];
            CLightComponent* pLight = e.GetLightComponent();
            CTransformComponent* pTransform = e.GetTransformComponent();
            if (!pLight || !pTransform)
            {
                continue;
            }

            if (!pLight->m_Enabled)
            {
                if (pLight->m_Created)
                {
                    lights.Free(pLight->m_Light.m_Id);
                    pLight->m_Created = false;
                    pLight->m_Light.m_Id = -1;
                }
                pLight->m_Light.m_Enabled = false;
                continue;
            }

            pLight->m_Light.m_Enabled = true;
            const Mat4& worldTransform = vFrameData[entityIndex].m_WorldTransform;
            const Vec3 worldPosition = Vec3(worldTransform * Vec3{ 0.0f, 0.0f, 0.0f });

            if (!pLight->m_Created)
            {
                int newId = lights.Allocate();
                if (newId != -1)
                {
                    pLight->m_Light.m_Id = newId;
                    pLight->m_Light.m_Light =
                        CreateLightAtSlot(newId, pLight->m_Light.m_Light.type, worldPosition, pLight->m_Light.m_Target,
                                          pLight->m_Light.m_Color, shader);
                    InitializeLightingUniformCache(pLight->m_Light, shader, newId);
                    pLight->m_Created = true;
                }
            }

            if (!pLight->m_Created || pLight->m_Light.m_Id == -1)
            {
                continue;
            }

            pLight->m_Light.m_Position = worldPosition;

            if (pLight->m_Light.m_Light.type == LIGHT_TYPE_DIRECTIONAL &&
                (pLight->m_Light.m_Position - pLight->m_Light.m_Target).length() <= 0.000001f)
            {
                pLight->m_Light.m_Target = sceneCenter;
            }

            pLight->m_Light.m_Light.position = pLight->m_Light.m_Position;
            pLight->m_Light.m_Light.target = pLight->m_Light.m_Target;
            pLight->m_Light.m_Light.color = pLight->m_Light.m_Color;
            UpdateLighting(shader, pLight->m_Light);
            hasActiveSceneLight = true;
        }

        return hasActiveSceneLight;
    }

    bool IsLargeGroundReceiver(const BoundingBox& bounds)
    {
        const Vec3 size = bounds.max - bounds.min;
        const float horizontalSpan = std::max(size.x, size.z);
        return horizontalSpan > 12.0f && size.y < 2.5f;
    }

    void ConfigureShadowCameraForLight(const CScene& scene, const std::vector<SSceneEntityFrameData>& vFrameData,
                                       const CLightComponent& lightComp, const Vec3& lightPosition,
                                       const Vec3& sceneCenter, Camera3D& shadowCamera)
    {
        shadowCamera.position = lightPosition;
        shadowCamera.projection = CAMERA_PERSPECTIVE;

        const int lightType = lightComp.m_Light.m_Light.type;
        if (lightType == LIGHT_TYPE_SPOT)
        {
            shadowCamera.target = lightComp.m_Light.m_Target;
            if ((shadowCamera.position - shadowCamera.target).length() <= 0.000001f)
            {
                shadowCamera.target = sceneCenter;
                if ((shadowCamera.position - shadowCamera.target).length() <= 0.000001f)
                {
                    shadowCamera.target = shadowCamera.position + Vec3{ 0.0f, -1.0f, 0.0f };
                }
            }

            const Vec3 lookDir = (shadowCamera.target - shadowCamera.position).normalized();
            shadowCamera.up = (std::fabs(lookDir.y) > 0.98f) ? Vec3{ 0.0f, 0.0f, -1.0f } : Vec3{ 0.0f, 1.0f, 0.0f };

            shadowCamera.fovy = std::clamp(lightComp.m_Light.m_SpotAngle * 2.1f, 55.0f, 110.0f);
            return;
        }

        float receiverY = FLT_MAX;
        for (int entityIndex = 0; entityIndex < static_cast<int>(scene.m_vEntities.size()); ++entityIndex)
        {
            if (entityIndex >= static_cast<int>(vFrameData.size()) || !vFrameData[entityIndex].m_HasMesh)
            {
                continue;
            }
            receiverY = std::min(receiverY, vFrameData[entityIndex].m_WorldBounds.max.y);
        }
        if (receiverY == FLT_MAX)
        {
            receiverY = -0.5f;
        }

        const float lightRange = std::max(lightComp.m_Light.m_Range, 5.0f);
        std::vector<Vec3> vFocusPoints;
        vFocusPoints.reserve(scene.m_vEntities.size() * 16);

        for (int entityIndex = 0; entityIndex < static_cast<int>(scene.m_vEntities.size()); ++entityIndex)
        {
            if (entityIndex >= static_cast<int>(vFrameData.size()) || !vFrameData[entityIndex].m_HasMesh)
            {
                continue;
            }

            const BoundingBox& bounds = vFrameData[entityIndex].m_WorldBounds;
            if (IsLargeGroundReceiver(bounds))
            {
                continue;
            }

            const Vec3 center = (bounds.min + bounds.max) * 0.5f;
            if ((center - lightPosition).length() > lightRange * 1.5f)
            {
                continue;
            }

            const Vec3 aCorners[8] = {
                { bounds.min.x, bounds.min.y, bounds.min.z }, { bounds.max.x, bounds.min.y, bounds.min.z },
                { bounds.min.x, bounds.max.y, bounds.min.z }, { bounds.max.x, bounds.max.y, bounds.min.z },
                { bounds.min.x, bounds.min.y, bounds.max.z }, { bounds.max.x, bounds.min.y, bounds.max.z },
                { bounds.min.x, bounds.max.y, bounds.max.z }, { bounds.max.x, bounds.max.y, bounds.max.z }
            };

            for (const Vec3& corner : aCorners)
            {
                vFocusPoints.push_back(corner);
                const Vec3 ray = corner - lightPosition;
                if (lightPosition.y > receiverY + 0.1f && ray.y < -0.05f)
                {
                    const float t = std::clamp((receiverY - lightPosition.y) / ray.y, 1.0f, 2.2f);
                    vFocusPoints.push_back(lightPosition + ray * t);
                }
            }
        }

        if (vFocusPoints.empty())
        {
            shadowCamera.target = lightComp.m_Light.m_Target;
            if ((shadowCamera.position - shadowCamera.target).length() <= 0.000001f)
            {
                shadowCamera.target = sceneCenter;
                if ((shadowCamera.position - shadowCamera.target).length() <= 0.000001f)
                {
                    shadowCamera.target = shadowCamera.position + Vec3{ 0.0f, -1.0f, 0.0f };
                }
            }
            const Vec3 lookDir = (shadowCamera.target - shadowCamera.position).normalized();
            shadowCamera.up = (std::fabs(lookDir.y) > 0.98f) ? Vec3{ 0.0f, 0.0f, -1.0f } : Vec3{ 0.0f, 1.0f, 0.0f };
            shadowCamera.fovy = 65.0f;
            return;
        }

        std::vector<Vec3> vUnitDirs;
        vUnitDirs.reserve(vFocusPoints.size());
        Vec3 dirSum = { 0.0f, 0.0f, 0.0f };
        float distSum = 0.0f;
        for (const Vec3& pt : vFocusPoints)
        {
            const Vec3 toPt = pt - lightPosition;
            const float dist = toPt.length();
            if (dist > 0.001f)
            {
                const Vec3 unitDir = toPt * (1.0f / dist);
                vUnitDirs.push_back(unitDir);
                dirSum = dirSum + unitDir;
                distSum += dist;
            }
        }

        Vec3 forward =
            (!vUnitDirs.empty() && dirSum.length() > 0.001f) ? dirSum.normalized() : Vec3{ 0.0f, -1.0f, 0.0f };

        for (int iter = 0; iter < 12 && !vUnitDirs.empty(); ++iter)
        {
            Vec3 worstDir = forward;
            float minDot = 1.0f;
            for (const Vec3& d : vUnitDirs)
            {
                const float c = forward.dot(d);
                if (c < minDot)
                {
                    minDot = c;
                    worstDir = d;
                }
            }
            const float step = 0.35f / static_cast<float>(iter + 1);
            const Vec3 blended = forward * (1.0f - step) + worstDir * step;
            if (blended.length() > 0.001f)
            {
                forward = blended.normalized();
            }
        }

        const float avgDist =
            !vUnitDirs.empty() ? std::max(distSum / static_cast<float>(vUnitDirs.size()), 1.0f) : 4.0f;
        shadowCamera.target = lightPosition + forward * avgDist;

        shadowCamera.up = (std::fabs(forward.y) > 0.98f) ? Vec3{ 0.0f, 0.0f, -1.0f } : Vec3{ 0.0f, 1.0f, 0.0f };
        const Vec3 right = forward.cross(shadowCamera.up).normalized();
        const Vec3 up = right.cross(forward).normalized();

        float maxTanHalfAngle = std::tan(27.5f * DEG2RAD);
        for (const Vec3& pt : vFocusPoints)
        {
            const Vec3 rel = pt - lightPosition;
            const float z = rel.dot(forward);
            if (z <= 0.1f)
            {
                continue;
            }
            const float tanX = std::fabs(rel.dot(right)) / z;
            const float tanY = std::fabs(rel.dot(up)) / z;
            maxTanHalfAngle = std::max(maxTanHalfAngle, std::max(tanX, tanY));
        }

        const float requiredFovDeg = 2.0f * std::atan(maxTanHalfAngle * 1.18f) * RAD2DEG;
        shadowCamera.fovy = std::clamp(requiredFovDeg, 55.0f, 125.0f);
    }

    struct SShadowBatch
    {
        const Mesh* m_pMesh = nullptr;
        std::vector<Matrix> m_vTransforms;
    };

    std::uint64_t ShadowGeometryKey(const CMeshComponent& mesh, int meshIndex)
    {
        std::uint64_t key = 1469598103934665603ull;
        if (!mesh.m_AssetName.empty())
        {
            HashBytes(key, mesh.m_AssetName.data(), mesh.m_AssetName.size());
        }
        else
        {
            HashValue(key, static_cast<int>(mesh.m_Type));
            HashValue(key, mesh.m_Segments);
        }
        const Mesh& source = mesh.m_Model.meshes[meshIndex];
        HashValue(key, meshIndex);
        HashValue(key, source.vertexCount);
        HashValue(key, source.triangleCount);
        return key;
    }

    static constexpr int POINT_SHADOW_FACE_COUNT = 6;
    static constexpr int POINT_SHADOW_FACE_CODE = 10;
    static constexpr int DIRECTIONAL_SHADOW_CODE = POINT_SHADOW_FACE_CODE + POINT_SHADOW_FACE_COUNT;

    Camera3D BuildPointShadowFaceCamera(const Vec3& lightPosition, int face)
    {
        static const Vec3 s_aFaceForward[POINT_SHADOW_FACE_COUNT] = { { 1.0f, 0.0f, 0.0f }, { -1.0f, 0.0f, 0.0f },
                                                                      { 0.0f, 1.0f, 0.0f }, { 0.0f, -1.0f, 0.0f },
                                                                      { 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, -1.0f } };
        static const Vec3 s_aFaceUp[POINT_SHADOW_FACE_COUNT] = { { 0.0f, 1.0f, 0.0f },  { 0.0f, 1.0f, 0.0f },
                                                                 { 0.0f, 0.0f, -1.0f }, { 0.0f, 0.0f, 1.0f },
                                                                 { 0.0f, 1.0f, 0.0f },  { 0.0f, 1.0f, 0.0f } };

        Camera3D camera = CreateCamera3D();
        camera.position = lightPosition;
        camera.target = lightPosition + s_aFaceForward[face];
        camera.up = s_aFaceUp[face];
        camera.fovy = 90.0f;
        camera.projection = CAMERA_PERSPECTIVE;
        return camera;
    }

    struct SShadowCaster
    {
        int m_EntityIndex = -1;
        const CMeshComponent* m_pMesh = nullptr;
        bool m_Mirrored = false;
        std::vector<SShadowBatch*> m_vBatches;
    };

    std::vector<SShadowCaster> CollectShadowCasters(const CScene& scene,
                                                    const std::vector<SSceneEntityFrameData>& vFrameData,
                                                    std::unordered_map<std::uint64_t, SShadowBatch>& shadowBatches)
    {
        std::vector<SShadowCaster> vCasters;
        vCasters.reserve(scene.m_vEntities.size());
        for (int entityIndex = 0; entityIndex < static_cast<int>(scene.m_vEntities.size()); ++entityIndex)
        {
            const CEntity& entity = scene.m_vEntities[entityIndex];
            const CMeshComponent* pMesh = entity.GetMeshComponent();
            if (!pMesh || !pMesh->m_Enabled || !entity.GetTransformComponent() || pMesh->m_Model.meshCount <= 0 ||
                !pMesh->m_Model.meshes)
            {
                continue;
            }

            SShadowCaster caster;
            caster.m_EntityIndex = entityIndex;
            caster.m_pMesh = pMesh;
            caster.m_Mirrored = quark::HasNegativeDeterminant(vFrameData[entityIndex].m_MeshWorldTransform);
            if (!caster.m_Mirrored && !pMesh->m_MeshTrianglesDetached && !CMeshOverrideService::Has(entity) &&
                !quark::skeletal_animation::IsSkinned(pMesh->m_Model))
            {
                caster.m_vBatches.reserve(static_cast<std::size_t>(pMesh->m_Model.meshCount));
                for (int meshIndex = 0; meshIndex < pMesh->m_Model.meshCount; ++meshIndex)
                {
                    caster.m_vBatches.push_back(&shadowBatches[ShadowGeometryKey(*pMesh, meshIndex)]);
                }
            }
            vCasters.push_back(std::move(caster));
        }
        return vCasters;
    }

    void DrawShadowCasters(const std::vector<SShadowCaster>& vCasters,
                           const std::vector<SSceneEntityFrameData>& vFrameData, const Camera3D& shadowCamera,
                           const Material& shadowMaterial,
                           std::unordered_map<std::uint64_t, SShadowBatch>& shadowBatches)
    {
        const quark::SFrustum shadowFrustum = quark::BuildCameraFrustum(shadowCamera, 1.0f, 0.05f, 1000.0f);
        for (auto& [key, batch] : shadowBatches)
        {
            (void)key;
            batch.m_vTransforms.clear();
        }
        for (const SShadowCaster& caster : vCasters)
        {
            const SSceneEntityFrameData& frameData = vFrameData[caster.m_EntityIndex];
            if (frameData.m_HasMesh && !quark::IntersectsAabb(shadowFrustum, frameData.m_WorldBounds))
            {
                continue;
            }

            const Model& model = caster.m_pMesh->m_Model;
            if (!caster.m_vBatches.empty())
            {
                for (int meshIndex = 0; meshIndex < model.meshCount; ++meshIndex)
                {
                    SShadowBatch& batch = *caster.m_vBatches[meshIndex];
                    if (batch.m_vTransforms.empty())
                    {
                        batch.m_pMesh = &model.meshes[meshIndex];
                    }
                    batch.m_vTransforms.push_back(frameData.m_MeshWorldTransform);
                }
                continue;
            }
            if (caster.m_Mirrored)
            {
                DisableBackfaceCulling();
            }
            for (int meshIndex = 0; meshIndex < model.meshCount; ++meshIndex)
            {
                DrawMesh(model.meshes[meshIndex], shadowMaterial, frameData.m_MeshWorldTransform);
            }
            if (caster.m_Mirrored)
            {
                EnableBackfaceCulling();
            }
        }

        for (const auto& [key, batch] : shadowBatches)
        {
            (void)key;
            const int instanceCount = static_cast<int>(batch.m_vTransforms.size());
            if (instanceCount == 1)
            {
                DrawMesh(*batch.m_pMesh, shadowMaterial, batch.m_vTransforms[0]);
            }
            else if (instanceCount > 1)
            {
                DrawMeshInstanced(*batch.m_pMesh, shadowMaterial, batch.m_vTransforms.data(), instanceCount);
            }
        }
    }

    void RenderSceneShadowMaps(
        CScene& scene, Shader shadowShader, std::array<RenderTexture2D, QC_MAX_LIGHTS>& aShadowMaps,
        std::array<Camera3D, QC_MAX_LIGHTS>& aShadowCameras, const Vec3& sceneCenter, Shader lightingShader,
        std::array<Mat4, QC_MAX_LIGHTS>& aCachedLightViews, std::array<Mat4, QC_MAX_LIGHTS>& aCachedLightProjections,
        std::array<int, QC_MAX_LIGHTS>& aLightViewLocations, std::array<int, QC_MAX_LIGHTS>& aLightProjectionLocations,
        const std::array<bool, QC_MAX_LIGHTS>& aRenderSlots, const std::vector<SSceneEntityFrameData>& vFrameData)
    {
        std::array<bool, QC_MAX_LIGHTS> aRendered = {};
        Material shadowMaterial = {};
        shadowMaterial.shader = &shadowShader;
        Material pointShadowMaterial = shadowMaterial;
        std::array<MaterialMap, MATERIAL_MAP_BRDF + 1> aPointShadowMaps = {};
        pointShadowMaterial.maps = aPointShadowMaps.data();
        std::unordered_map<std::uint64_t, SShadowBatch> shadowBatches;
        std::vector<SShadowCaster> vCasters;
        if (std::find(aRenderSlots.begin(), aRenderSlots.end(), true) != aRenderSlots.end())
        {
            vCasters = CollectShadowCasters(scene, vFrameData, shadowBatches);
        }

        for (auto& entity : scene.m_vEntities)
        {
            CLightComponent* pLight = entity.GetLightComponent();
            CTransformComponent* pTransform = entity.GetTransformComponent();
            if (!pLight || !pTransform || !pLight->m_Enabled || !pLight->m_Created || pLight->m_Light.m_Id < 0 ||
                pLight->m_Light.m_Id >= QC_MAX_LIGHTS || aRendered[pLight->m_Light.m_Id])
            {
                continue;
            }

            const int slot = pLight->m_Light.m_Id;
            if (!aRenderSlots[slot])
            {
                continue;
            }
            const int lightEntityIndex = static_cast<int>(&entity - scene.m_vEntities.data());
            const Mat4& lightTransform = vFrameData[lightEntityIndex].m_WorldTransform;
            const Vec3 lightWorldPos = Vec3(lightTransform * Vec3{ 0.0f, 0.0f, 0.0f });
            const bool pointLight = pLight->m_Light.m_Light.type == LIGHT_TYPE_POINT;
            aRendered[slot] = true;

            Mat4 lightView;
            Mat4 lightProjection;
            BeginTextureMode(aShadowMaps[slot]);
            ClearBackground(WHITE);
            if (pointLight)
            {
                for (int face = 0; face < POINT_SHADOW_FACE_COUNT; ++face)
                {
                    const Camera3D faceCamera = BuildPointShadowFaceCamera(lightWorldPos, face);
                    aPointShadowMaps[MATERIAL_MAP_ALBEDO].color =
                        Color{ static_cast<unsigned char>(POINT_SHADOW_FACE_CODE + face), 0, 0, 255 };
                    BeginMode3D(faceCamera);
                    BeginShaderMode(shadowShader);
                    DrawShadowCasters(vCasters, vFrameData, faceCamera, pointShadowMaterial, shadowBatches);
                    for (int i = 0; i < 16; ++i)
                    {
                        lightProjection.m[i] = GetMatrixProjection()[i];
                    }
                    EndShaderMode();
                    EndMode3D();
                }
                aShadowCameras[slot] = BuildPointShadowFaceCamera(lightWorldPos, 0);
                lightView = Mat4::translation(-lightWorldPos.x, -lightWorldPos.y, -lightWorldPos.z);
            }
            else
            {
                ConfigureShadowCameraForLight(scene, vFrameData, *pLight, lightWorldPos, sceneCenter,
                                              aShadowCameras[slot]);
                BeginMode3D(aShadowCameras[slot]);
                BeginShaderMode(shadowShader);
                DrawShadowCasters(vCasters, vFrameData, aShadowCameras[slot], shadowMaterial, shadowBatches);
                for (int i = 0; i < 16; ++i)
                {
                    lightView.m[i] = GetMatrixModelview()[i];
                    lightProjection.m[i] = GetMatrixProjection()[i];
                }
                EndShaderMode();
                EndMode3D();
            }
            EndTextureMode();

            aCachedLightViews[slot] = lightView;
            aCachedLightProjections[slot] = lightProjection;
            SetShaderValueMatrix(lightingShader, aLightViewLocations[slot], lightView.m);
            SetShaderValueMatrix(lightingShader, aLightProjectionLocations[slot], lightProjection.m);
        }
    }

    void RenderDirectionalShadowMap(const CScene& scene, const std::vector<SSceneEntityFrameData>& vFrameData,
                                    Shader shadowShader, const RenderTexture2D& shadowMap, const Camera3D& shadowCamera,
                                    Mat4& outView, Mat4& outProjection)
    {
        std::array<MaterialMap, MATERIAL_MAP_BRDF + 1> aMaps = {};
        aMaps[MATERIAL_MAP_ALBEDO].color = Color{ static_cast<unsigned char>(DIRECTIONAL_SHADOW_CODE), 0, 0, 255 };
        Material material = {};
        material.shader = &shadowShader;
        material.maps = aMaps.data();
        std::unordered_map<std::uint64_t, SShadowBatch> shadowBatches;
        const std::vector<SShadowCaster> vCasters = CollectShadowCasters(scene, vFrameData, shadowBatches);

        BeginTextureMode(shadowMap);
        ClearBackground(WHITE);
        BeginMode3D(shadowCamera);
        BeginShaderMode(shadowShader);
        DrawShadowCasters(vCasters, vFrameData, shadowCamera, material, shadowBatches);
        for (int i = 0; i < 16; ++i)
        {
            outView.m[i] = GetMatrixModelview()[i];
            outProjection.m[i] = GetMatrixProjection()[i];
        }
        EndShaderMode();
        EndMode3D();
        EndTextureMode();
    }

    void BindShadowMaps(Model& model, const std::array<Texture2D, QC_MAX_LIGHTS>& aShadowTextures)
    {
        for (int materialIndex = 0; materialIndex < model.materialCount; ++materialIndex)
        {
            Material& material = model.materials[materialIndex];
            if (!material.maps)
            {
                continue;
            }
            for (int shadowIndex = 0; shadowIndex < QC_MAX_LIGHTS; ++shadowIndex)
            {
                material.maps[MATERIAL_MAP_HEIGHT + shadowIndex].texture = aShadowTextures[shadowIndex];
            }
        }
    }

    void AssignShadowMaps(CScene& scene, const std::array<Texture2D, QC_MAX_LIGHTS>& aShadowTextures,
                          Shader lightingShader)
    {
        for (auto& entity : scene.m_vEntities)
        {
            CMeshComponent* pMesh = entity.GetMeshComponent();
            if (!pMesh || !pMesh->m_Model.materials)
            {
                continue;
            }

            SetModelShader(pMesh->m_Model, lightingShader);
            BindShadowMaps(pMesh->m_Model, aShadowTextures);
            pMesh->m_ShaderAssigned = true;
        }
    }

    bool IsLayerVisible(std::uint32_t visibleLayers, const CEntity& entity)
    {
        return entity.m_Layer < 0 || entity.m_Layer >= 32 || (visibleLayers >> entity.m_Layer & 1u) != 0;
    }
} // anonymous

void CSceneRenderer::Initialize(int shadowMapSize, bool shadowsEnabled, float shadowBias, int shadowFilterQuality,
                                const std::filesystem::path& shaderDirectory)
{
    const std::filesystem::path shaderRoot =
        shaderDirectory.empty() ? std::filesystem::path("assets/shader") : shaderDirectory;
    m_VulkanBackend = GetCurrentBackend() == RendererType::Vulkan;
    const bool d3d11Backend = GetCurrentBackend() == RendererType::D3D11 || GetCurrentBackend() == RendererType::D3D12;
    const std::string lightingVertex =
        m_VulkanBackend ? "lighting_vulkan.vs" : (d3d11Backend ? "lighting_d3d11.vs" : "lighting.vs");
    const std::string lightingFragment =
        m_VulkanBackend ? "lighting_vulkan.fs" : (d3d11Backend ? "lighting_d3d11.fs" : "lighting.fs");
    const std::string shadowVertex =
        m_VulkanBackend ? "shadow_depth_vulkan.vs" : (d3d11Backend ? "shadow_depth_d3d11.vs" : "shadow_depth.vs");
    const std::string shadowFragment =
        m_VulkanBackend ? "shadow_depth_vulkan.fs" : (d3d11Backend ? "shadow_depth_d3d11.fs" : "shadow_depth.fs");
    const std::string skyboxVertex =
        m_VulkanBackend ? "skybox_vulkan.vs" : (d3d11Backend ? "skybox_d3d11.vs" : "skybox.vs");
    const std::string skyboxFragment =
        m_VulkanBackend ? "skybox_vulkan.fs" : (d3d11Backend ? "skybox_d3d11.fs" : "skybox.fs");
    const std::string bloomVertex =
        m_VulkanBackend ? "bloom_vulkan.vs" : (d3d11Backend ? "bloom_d3d11.vs" : "bloom.vs");
    const std::string bloomFragment =
        m_VulkanBackend ? "bloom_vulkan.fs" : (d3d11Backend ? "bloom_d3d11.fs" : "bloom.fs");
    m_LightingShader =
        LoadShader((shaderRoot / lightingVertex).string().c_str(), (shaderRoot / lightingFragment).string().c_str());
    m_ShadowShader =
        LoadShader((shaderRoot / shadowVertex).string().c_str(), (shaderRoot / shadowFragment).string().c_str());
    m_SkyboxShader =
        LoadShader((shaderRoot / skyboxVertex).string().c_str(), (shaderRoot / skyboxFragment).string().c_str());
    m_BloomShader =
        LoadShader((shaderRoot / bloomVertex).string().c_str(), (shaderRoot / bloomFragment).string().c_str());
    m_LightingShader.locs[SHADER_LOC_VECTOR_VIEW] = GetShaderLocation(m_LightingShader, "viewPos");
    m_GlobalParamsLoc = m_VulkanBackend ? GetShaderLocation(m_LightingShader, "lights[3].type") : -1;
    m_ShadowsEnabledLoc = GetShaderLocation(m_LightingShader, "shadowsEnabled");
    m_ShadowBiasLoc = GetShaderLocation(m_LightingShader, "shadowBias");
    m_ShadowFilterLoc = GetShaderLocation(m_LightingShader, "shadowFilterQuality");
    m_PostParamsLoc = GetShaderLocation(m_LightingShader, "postParams");
    m_FogPlaneLoc = GetShaderLocation(m_LightingShader, "fogPlane");
    m_FogParamsLoc = GetShaderLocation(m_LightingShader, "fogParams");
    m_FogColorLoc = GetShaderLocation(m_LightingShader, "fogColor");
    m_SkyboxSunDirLoc = m_SkyboxShader.id != 0 ? GetShaderLocation(m_SkyboxShader, "sunDir") : -1;
    m_SkyboxPostParamsLoc = m_SkyboxShader.id != 0 ? GetShaderLocation(m_SkyboxShader, "postParams") : -1;
    m_BloomParamsLoc = m_BloomShader.id != 0 ? GetShaderLocation(m_BloomShader, "bloomParams") : -1;

    if (m_SkyboxShader.id != 0)
    {
        m_SkyboxMesh = GenMeshSphere(1.0f, 24, 16);
        UploadMesh(&m_SkyboxMesh, false);
        m_SkyboxMaterial = LoadMaterialDefault();
        m_SkyboxMaterial.shader = &m_SkyboxShader;
        m_SkyboxReady = true;
    }

    const int shadowsEnabledValue = shadowsEnabled ? 1 : 0;
    SetShaderValue(m_LightingShader, m_ShadowsEnabledLoc, &shadowsEnabledValue, SHADER_UNIFORM_INT);
    SetShaderValue(m_LightingShader, m_ShadowBiasLoc, shadowBias);
    SetShaderValue(m_LightingShader, m_ShadowFilterLoc, shadowFilterQuality);
    if (m_PostParamsLoc >= 0)
    {
        SetShaderValue(m_LightingShader, m_PostParamsLoc, Vec4{ 1.05f, 1.0f, 0.25f, 1.0f });
    }

    for (int i = 0; i < QC_MAX_LIGHTS; ++i)
    {
        m_aShadowMaps[i] = LoadRenderTexture(shadowMapSize, shadowMapSize);
        m_aBoundShadowTextures[i] = m_aShadowMaps[i].texture;
        m_aShadowCameras[i] = CreateCamera3D();
        m_aShadowCameras[i].fovy = 55.0f;
        m_aCachedLightViews[i] = Mat4::identity();
        m_aCachedLightProjections[i] = Mat4::identity();
        m_aLightEnabledLocations[i] = GetShaderLocation(m_LightingShader, TextFormat("lights[%i].enabled", i));
        m_aLightViewLocations[i] = GetShaderLocation(m_LightingShader, TextFormat("lightViews[%i]", i));
        m_aLightProjectionLocations[i] = GetShaderLocation(m_LightingShader, TextFormat("lightProjections[%i]", i));
    }

    m_UseTexLoc = GetShaderLocation(m_LightingShader, "useTexture");
    m_AmbientLoc = GetShaderLocation(m_LightingShader, "ambient");
    m_EmissionColorLoc = GetShaderLocation(m_LightingShader, "emissionColor");
    m_EmissionPowerLoc = GetShaderLocation(m_LightingShader, "emissionPower");
    m_PbrParamsLoc = GetShaderLocation(m_LightingShader, "pbrParams");
    SetShaderValue(m_LightingShader, m_AmbientLoc, Vec4{ 0.025f, 0.025f, 0.025f, 1.0f });
    SetShaderValue(m_LightingShader, m_EmissionColorLoc, Vec3{ 0.0f, 0.0f, 0.0f });
    SetShaderValue(m_LightingShader, m_EmissionPowerLoc, 0.0f);
    if (m_PbrParamsLoc >= 0)
    {
        SetShaderValue(m_LightingShader, m_PbrParamsLoc, Vec4{ 0.0f, 0.5f, 0.0f, 0.0f });
    }
    m_aShadowSignatures.fill(0);
    m_ShadowCacheValid = false;
    m_ShadowBindingsAssigned = false;
}

bool CSceneRenderer::IsMeshVisible(CMeshComponent* pMesh, const Mat4& worldTransform, const Camera3D& camera,
                                   float aspectRatio) const
{
    if (!pMesh || !pMesh->m_Enabled || pMesh->m_Model.meshCount <= 0 || !pMesh->m_Model.meshes)
    {
        return false;
    }
    return IsBoundsVisible(GetWorldBounds(pMesh, worldTransform), camera, aspectRatio);
}

void CSceneRenderer::PrepareFrameCache(CScene& scene)
{
    const quark::SProfilerScope profilerScope("Transforms", quark::EProfilerCategory::RENDERING);
    const int entityCount = static_cast<int>(scene.m_vEntities.size());
    std::atomic<bool> anyChanged{ false };
    if (static_cast<int>(m_vFrameData.size()) != entityCount)
    {
        m_vFrameData.assign(static_cast<std::size_t>(entityCount), SSceneEntityFrameData{});
        anyChanged.store(true, std::memory_order_relaxed);
    }

    const auto prepareRange = [&](int beginIndex, int endIndex)
    {
        bool localChanged = false;
        for (int entityIndex = beginIndex; entityIndex < endIndex; ++entityIndex)
        {
            CEntity& entity = scene.m_vEntities[entityIndex];
            SSceneEntityFrameData& frameData = m_vFrameData[entityIndex];
            const Mat4 newWorldTransform = quark::ComposeWorld(scene, entityIndex);
            if (std::memcmp(frameData.m_WorldTransform.m, newWorldTransform.m, sizeof(newWorldTransform.m)) != 0)
            {
                frameData.m_WorldTransform = newWorldTransform;
                localChanged = true;
            }

            CMeshComponent* pMesh = entity.GetMeshComponent();
            const bool hasMesh =
                pMesh && pMesh->m_Enabled && pMesh->m_Model.meshCount > 0 && pMesh->m_Model.meshes != nullptr;
            if (!hasMesh)
            {
                if (frameData.m_HasMesh)
                {
                    frameData.m_HasMesh = false;
                    localChanged = true;
                }
                continue;
            }

            const Mat4 newMeshWorldTransform = newWorldTransform * pMesh->m_Model.transform;
            const bool meshTransformChanged = !frameData.m_HasMesh || pMesh->m_BoundsDirty ||
                frameData.m_pMeshes != pMesh->m_Model.meshes || frameData.m_MeshCount != pMesh->m_Model.meshCount ||
                std::memcmp(frameData.m_MeshWorldTransform.m, newMeshWorldTransform.m,
                            sizeof(newMeshWorldTransform.m)) != 0;
            if (meshTransformChanged)
            {
                frameData.m_HasMesh = true;
                frameData.m_pMeshes = pMesh->m_Model.meshes;
                frameData.m_MeshCount = pMesh->m_Model.meshCount;
                frameData.m_MeshWorldTransform = newMeshWorldTransform;
                frameData.m_WorldBounds = GetWorldBounds(pMesh, newMeshWorldTransform);
                localChanged = true;
            }
        }
        if (localChanged)
        {
            anyChanged.store(true, std::memory_order_relaxed);
        }
    };

    const int workerCount = static_cast<int>(CTaskPool::DefaultWorkerCount());
    if (m_pTaskPool != nullptr && entityCount >= 32 && workerCount > 1)
    {
        const int chunkCount = std::min(workerCount, (entityCount + 15) / 16);
        if (chunkCount > 1)
        {
            std::vector<std::future<void>> vFutures;
            vFutures.reserve(static_cast<std::size_t>(chunkCount - 1));
            for (int c = 1; c < chunkCount; ++c)
            {
                const int beginIdx = (c * entityCount) / chunkCount;
                const int endIdx = ((c + 1) * entityCount) / chunkCount;
                vFutures.push_back(m_pTaskPool->Submit("Prepare scene frame cache",
                                                       [&, beginIdx, endIdx]()
                                                       {
                                                           prepareRange(beginIdx, endIdx);
                                                       }));
            }

            prepareRange(0, entityCount / chunkCount);

            for (std::future<void>& future : vFutures)
            {
                future.get();
            }
            if (anyChanged.load(std::memory_order_relaxed))
            {
                ++m_GeometryRevision;
                scene.BumpTransformRevision();
            }
            return;
        }
    }

    prepareRange(0, entityCount);
    if (anyChanged.load(std::memory_order_relaxed))
    {
        ++m_GeometryRevision;
        scene.BumpTransformRevision();
    }
}

bool CSceneRenderer::IsMeshVisible(int entityIndex, const Camera3D& camera, float aspectRatio) const
{
    if (entityIndex < 0 || entityIndex >= static_cast<int>(m_vFrameData.size()) || !m_vFrameData[entityIndex].m_HasMesh)
    {
        return false;
    }
    return IsBoundsVisible(m_vFrameData[entityIndex].m_WorldBounds, camera, aspectRatio);
}

bool CSceneRenderer::IsMeshVisible(int entityIndex, const quark::SFrustum& frustum) const
{
    if (entityIndex < 0 || entityIndex >= static_cast<int>(m_vFrameData.size()) || !m_vFrameData[entityIndex].m_HasMesh)
    {
        return false;
    }
    return quark::IntersectsAabb(frustum, m_vFrameData[entityIndex].m_WorldBounds);
}

const Mat4& CSceneRenderer::GetCachedWorldTransform(int entityIndex) const
{
    static const Mat4 s_Identity = Mat4::identity();
    if (entityIndex < 0 || entityIndex >= static_cast<int>(m_vFrameData.size()))
    {
        return s_Identity;
    }
    return m_vFrameData[entityIndex].m_WorldTransform;
}

const Mat4& CSceneRenderer::GetCachedMeshWorldTransform(int entityIndex) const
{
    static const Mat4 s_Identity = Mat4::identity();
    if (entityIndex < 0 || entityIndex >= static_cast<int>(m_vFrameData.size()) || !m_vFrameData[entityIndex].m_HasMesh)
    {
        return s_Identity;
    }
    return m_vFrameData[entityIndex].m_MeshWorldTransform;
}

void CSceneRenderer::Update(CScene& scene, CLightRegistry& lights, bool shadowsEnabled, float shadowBias,
                            int shadowFilterQuality)
{
    const quark::SProfilerScope profilerScope("Lights", quark::EProfilerCategory::RENDERING);
    const auto updateStart = std::chrono::steady_clock::now();
    m_Timings = {};
    if (m_GeometryRevision != m_LastGeometryRevision)
    {
        m_LastSceneBounds = ComputeSceneBounds(scene, m_vFrameData);
        std::vector<BoundingBox> vBounds;
        vBounds.reserve(m_vFrameData.size());
        for (const SSceneEntityFrameData& frameData : m_vFrameData)
        {
            if (frameData.m_HasMesh)
            {
                vBounds.push_back(frameData.m_WorldBounds);
            }
        }
        m_vShadowCasterBounds = quark::SelectShadowCasters(vBounds);
        m_LastGeometryRevision = m_GeometryRevision;
    }
    const BoundingBox& sceneBounds = m_LastSceneBounds;
    const std::uint64_t geometrySignature =
        CombineHash(1469598103934665603ull, &m_GeometryRevision, sizeof(m_GeometryRevision));
    const Vec3 sceneCenter = { (sceneBounds.min.x + sceneBounds.max.x) * 0.5f,
                               (sceneBounds.min.y + sceneBounds.max.y) * 0.5f,
                               (sceneBounds.min.z + sceneBounds.max.z) * 0.5f };

    const int runtimeShadowsEnabled = shadowsEnabled ? 1 : 0;
    SetShaderValue(m_LightingShader, m_ShadowsEnabledLoc, &runtimeShadowsEnabled, SHADER_UNIFORM_INT);
    SetShaderValue(m_LightingShader, m_ShadowBiasLoc, shadowBias);
    SetShaderValue(m_LightingShader, m_ShadowFilterLoc, shadowFilterQuality);
    PrepareSceneLightUniforms(scene, lights, m_LightingShader, m_aLightEnabledLocations, sceneCenter, m_vFrameData);
    m_ActiveLightCount = 0;
    for (const CEntity& entity : scene.m_vEntities)
    {
        if (const CLightComponent* pLight = entity.GetLightComponent(); pLight && pLight->m_Enabled)
        {
            ++m_ActiveLightCount;
        }
    }
    if (m_VulkanBackend)
    {
        WriteVulkanGlobals(scene, shadowsEnabled, shadowFilterQuality);
    }
    if (shadowsEnabled)
    {
        const quark::SProfilerScope shadowScope("Shadow Maps", quark::EProfilerCategory::RENDERING);
        const auto shadowStart = std::chrono::steady_clock::now();
        std::array<bool, QC_MAX_LIGHTS> aRenderSlots = {};
        std::array<std::uint64_t, QC_MAX_LIGHTS> aNextSignatures = {};
        for (const auto& entity : scene.m_vEntities)
        {
            const CLightComponent* pLight = entity.GetLightComponent();
            if (!pLight || !pLight->m_Enabled || !pLight->m_Created || pLight->m_Light.m_Id < 0 ||
                pLight->m_Light.m_Id >= QC_MAX_LIGHTS || pLight->m_Light.m_Light.type == LIGHT_TYPE_DIRECTIONAL)
            {
                continue;
            }

            const int slot = pLight->m_Light.m_Id;
            std::uint64_t signature = geometrySignature;
            signature = CombineHash(signature, &pLight->m_Light.m_Light.type, sizeof(pLight->m_Light.m_Light.type));
            signature = CombineHash(signature, &pLight->m_Light.m_Position, sizeof(Vec3));
            signature = CombineHash(signature, &pLight->m_Light.m_Target, sizeof(Vec3));
            aNextSignatures[slot] = signature;
        }

        for (int slot = 0; slot < QC_MAX_LIGHTS; ++slot)
        {
            aRenderSlots[slot] = aNextSignatures[slot] != 0 &&
                (!m_ShadowCacheValid || aNextSignatures[slot] != m_aShadowSignatures[slot]);
        }

        RenderSceneShadowMaps(scene, m_ShadowShader, m_aShadowMaps, m_aShadowCameras, sceneCenter, m_LightingShader,
                              m_aCachedLightViews, m_aCachedLightProjections, m_aLightViewLocations,
                              m_aLightProjectionLocations, aRenderSlots, m_vFrameData);
        m_Timings.m_ShadowPassMs = ElapsedMilliseconds(shadowStart);
        m_aShadowSignatures = aNextSignatures;
        m_ShadowCacheValid = true;
    }
    else
    {
        m_ShadowCacheValid = false;
    }

    if (shadowsEnabled)
    {
        for (int slot = 0; slot < QC_MAX_LIGHTS; ++slot)
        {
            if (m_aShadowSignatures[slot] == 0)
            {
                continue;
            }
            SetShaderValueMatrix(m_LightingShader, m_aLightViewLocations[slot], m_aCachedLightViews[slot].m);
            SetShaderValueMatrix(m_LightingShader, m_aLightProjectionLocations[slot],
                                 m_aCachedLightProjections[slot].m);
        }
    }

    if (!m_ShadowBindingsAssigned)
    {
        AssignShadowMaps(scene, m_aBoundShadowTextures, m_LightingShader);
        m_ShadowBindingsAssigned = true;
    }
    m_Timings.m_UpdateMs = ElapsedMilliseconds(updateStart);
}

void CSceneRenderer::UpdateDirectionalShadows(CScene& scene, const Camera3D& camera, float aspectRatio,
                                              quark::EShadowView view)
{
    if (!m_ShadowCacheValid)
    {
        return;
    }

    const quark::SProfilerScope shadowScope("Shadow Maps", quark::EProfilerCategory::RENDERING);
    const auto shadowStart = std::chrono::steady_clock::now();
    std::array<SDirectionalShadow, QC_MAX_LIGHTS>& aShadows = m_aaDirectionalShadows[static_cast<std::size_t>(view)];
    std::array<Texture2D, QC_MAX_LIGHTS> aTextures = {};
    for (int slot = 0; slot < QC_MAX_LIGHTS; ++slot)
    {
        aTextures[slot] = m_aShadowMaps[slot].texture;
    }

    for (const CEntity& entity : scene.m_vEntities)
    {
        const CLightComponent* pLight = entity.GetLightComponent();
        if (!pLight || !pLight->m_Enabled || !pLight->m_Created || pLight->m_Light.m_Id < 0 ||
            pLight->m_Light.m_Id >= QC_MAX_LIGHTS || pLight->m_Light.m_Light.type != LIGHT_TYPE_DIRECTIONAL)
        {
            continue;
        }

        const int slot = pLight->m_Light.m_Id;
        const int mapSize = m_aShadowMaps[slot].texture.width;
        SDirectionalShadow& shadow = aShadows[slot];
        if (shadow.m_Map.id == 0)
        {
            shadow.m_Map = LoadRenderTexture(mapSize, mapSize);
        }
        const Camera3D shadowCamera = quark::FitDirectionalShadowCamera(
            pLight->m_Light.m_Target - pLight->m_Light.m_Position, camera, aspectRatio, m_vShadowCasterBounds, mapSize);
        std::uint64_t signature = CombineHash(1469598103934665603ull, &m_GeometryRevision, sizeof(m_GeometryRevision));
        signature = CombineHash(signature, &shadowCamera.position, sizeof(shadowCamera.position));
        signature = CombineHash(signature, &shadowCamera.target, sizeof(shadowCamera.target));
        signature = CombineHash(signature, &shadowCamera.fovy, sizeof(shadowCamera.fovy));
        if (signature != shadow.m_Signature)
        {
            RenderDirectionalShadowMap(scene, m_vFrameData, m_ShadowShader, shadow.m_Map, shadowCamera, shadow.m_View,
                                       shadow.m_Projection);
            shadow.m_Signature = signature;
        }
        aTextures[slot] = shadow.m_Map.texture;
        SetShaderValueMatrix(m_LightingShader, m_aLightViewLocations[slot], shadow.m_View.m);
        SetShaderValueMatrix(m_LightingShader, m_aLightProjectionLocations[slot], shadow.m_Projection.m);
    }

    const auto fnSameTexture = [](const Texture2D& left, const Texture2D& right)
    {
        return left.id == right.id;
    };
    if (!std::equal(aTextures.begin(), aTextures.end(), m_aBoundShadowTextures.begin(), fnSameTexture))
    {
        m_aBoundShadowTextures = aTextures;
        AssignShadowMaps(scene, m_aBoundShadowTextures, m_LightingShader);
    }
    m_Timings.m_ShadowPassMs += ElapsedMilliseconds(shadowStart);
}

void CSceneRenderer::WriteVulkanGlobals(CScene& scene, bool shadowsEnabled, int shadowFilterQuality)
{
    if (m_GlobalParamsLoc < 0)
    {
        return;
    }

    int lightType = 0;
    for (const auto& entity : scene.m_vEntities)
    {
        const CLightComponent* pLight = entity.GetLightComponent();
        if (pLight && pLight->m_Created && pLight->m_Light.m_Id == 3)
        {
            lightType = pLight->m_Light.m_Light.type;
        }
    }

    std::uint32_t globals = 0;
    globals |= shadowsEnabled ? 1u : 0u;
    globals |= (static_cast<std::uint32_t>(std::clamp(shadowFilterQuality, 0, 3)) & 3u) << 1;
    globals |= 1u << 20;

    const int packed = static_cast<int>((globals << 2) | (static_cast<std::uint32_t>(lightType) & 3u));
    SetShaderValue(m_LightingShader, m_GlobalParamsLoc, &packed, SHADER_UNIFORM_INT);
}

void CSceneRenderer::BeginLightingPass()
{
    if (m_VulkanBackend && m_LightingShader.id != 0)
    {
        BeginShaderMode(m_LightingShader);
    }
}

void CSceneRenderer::EndLightingPass()
{
    if (m_VulkanBackend)
    {
        EndShaderMode();
    }
}

void CSceneRenderer::EnsureLightingShader(CMeshComponent* pMesh)
{
    if (!pMesh)
    {
        return;
    }

    const bool hasMaterials = pMesh->m_Model.materialCount > 0 && pMesh->m_Model.materials != nullptr;
    const bool shaderMissing = hasMaterials &&
        (pMesh->m_Model.materials[0].shader == nullptr ||
         pMesh->m_Model.materials[0].shader->id != m_LightingShader.id);

    if (!pMesh->m_ShaderAssigned || shaderMissing)
    {
        SetModelShader(pMesh->m_Model, m_LightingShader);
        BindShadowMaps(pMesh->m_Model, m_aBoundShadowTextures);
    }
    pMesh->m_ShaderAssigned = true;
}

void CSceneRenderer::SetUseTexture(bool useTexture)
{
    if (m_VulkanBackend)
    {
        return;
    }
    const int use = useTexture ? 1 : 0;
    if (m_LastUseTexState == use)
    {
        return;
    }
    m_LastUseTexState = use;
    SetShaderValue(m_LightingShader, m_UseTexLoc, &use, SHADER_UNIFORM_INT);
}

void CSceneRenderer::RenderSkybox(const Camera3D& camera, const CPreferences* pPreferences)
{
    if (!m_SkyboxReady || m_SkyboxShader.id == 0 || camera.projection != CAMERA_PERSPECTIVE)
    {
        return;
    }

    const bool skyboxEnabled = pPreferences ? pPreferences->m_SkyboxEnabled : true;
    if (!skyboxEnabled)
    {
        return;
    }

    const float exposure = pPreferences ? pPreferences->m_Exposure : 1.05f;
    const float toneMapping = ResolveToneMapping(pPreferences);
    const float bloomStrength = pPreferences ? pPreferences->m_BloomStrength : 0.25f;
    const Vec4 postParams{ exposure, toneMapping, bloomStrength, 1.0f };

    if (m_SkyboxSunDirLoc >= 0)
    {
        if (m_VulkanBackend || GetCurrentBackend() == RendererType::D3D11 || GetCurrentBackend() == RendererType::D3D12)
        {
            SetShaderValue(m_SkyboxShader, m_SkyboxSunDirLoc,
                           Vec4{ m_SunDirection.x, m_SunDirection.y, m_SunDirection.z, 0.0f });
        }
        else
        {
            SetShaderValue(m_SkyboxShader, m_SkyboxSunDirLoc, m_SunDirection);
        }
    }
    if (m_SkyboxPostParamsLoc >= 0)
    {
        SetShaderValue(m_SkyboxShader, m_SkyboxPostParamsLoc, postParams);
    }

    constexpr float SKYBOX_RADIUS = 450.0f;
    const Mat4 skyTransform = Mat4::translation(camera.position.x, camera.position.y, camera.position.z) *
        Mat4::scale(SKYBOX_RADIUS, SKYBOX_RADIUS, SKYBOX_RADIUS);

    DisableBackfaceCulling();
    BeginShaderMode(m_SkyboxShader);
    DrawMesh(m_SkyboxMesh, m_SkyboxMaterial, skyTransform);
    EndShaderMode();
    EnableBackfaceCulling();
}

bool CSceneRenderer::NeedsRenderStateRefresh(const CMeshComponent& mesh) const
{
    if (mesh.m_UvDirty || !mesh.m_ShaderAssigned)
    {
        return true;
    }
    const Shader* pShader = mesh.m_Model.materials[0].shader;
    return pShader == nullptr || pShader->id != m_LightingShader.id;
}

void CSceneRenderer::CollectRenderCommands(const CScene& scene, const Camera3D& camera, const quark::SFrustum* pFrustum,
                                           int beginIndex, int endIndex, bool deferRefresh, std::uint32_t visibleLayers,
                                           SCollectChunk& chunk) const
{
    chunk.m_vCommands.clear();
    chunk.m_vDeferredEntities.clear();
    chunk.m_Stats = {};
    chunk.m_OrderSignature = 1469598103934665603ull;
    chunk.m_HasTransparent = false;

    for (int entityIndex = beginIndex; entityIndex < endIndex; ++entityIndex)
    {
        const CEntity& entity = scene.m_vEntities[entityIndex];
        const CMeshComponent* pMeshComp = entity.GetMeshComponent();
        const CTransformComponent* pTransform = entity.GetTransformComponent();
        const CMaterialComponent* pMatComp = entity.GetMaterialComponent();
        if (!pMeshComp || !pMeshComp->m_Enabled || !pTransform || !pMatComp || !IsLayerVisible(visibleLayers, entity))
        {
            continue;
        }
        if (pMeshComp->m_Model.meshCount <= 0 || !pMeshComp->m_Model.meshes || pMeshComp->m_Model.materialCount <= 0 ||
            !pMeshComp->m_Model.materials)
        {
            continue;
        }

        if (pFrustum != nullptr)
        {
            bool visible = true;
            if (entityIndex < static_cast<int>(m_vFrameData.size()) && m_vFrameData[entityIndex].m_HasMesh)
            {
                visible = quark::IntersectsAabb(*pFrustum, m_vFrameData[entityIndex].m_WorldBounds);
            }
            if (!visible)
            {
                ++chunk.m_Stats.m_CulledMeshCount;
                for (int meshIndex = 0; meshIndex < pMeshComp->m_Model.meshCount; ++meshIndex)
                {
                    chunk.m_Stats.m_CulledTriangleCount += pMeshComp->m_Model.meshes[meshIndex].triangleCount;
                }
                continue;
            }
        }

        if (deferRefresh && NeedsRenderStateRefresh(*pMeshComp))
        {
            chunk.m_vDeferredEntities.push_back(entityIndex);
            continue;
        }

        ++chunk.m_Stats.m_VisibleMeshCount;

        const Mat4& meshWorldTransform = GetCachedMeshWorldTransform(entityIndex);
        const bool hasOverride = CMeshOverrideService::Has(entity);
        const bool canInstance = !hasOverride && !pMeshComp->m_MeshTrianglesDetached &&
            !quark::skeletal_animation::IsSkinned(pMeshComp->m_Model);
        const bool disableBackfaceCulling =
            hasOverride || pMeshComp->m_MeshTrianglesDetached || quark::HasNegativeDeterminant(meshWorldTransform);

        float distanceSq = 0.0f;
        if (entityIndex < static_cast<int>(m_vFrameData.size()) && m_vFrameData[entityIndex].m_HasMesh)
        {
            const BoundingBox& bounds = m_vFrameData[entityIndex].m_WorldBounds;
            const Vec3 center = (bounds.min + bounds.max) * 0.5f;
            const Vec3 delta = center - camera.position;
            distanceSq = delta.x * delta.x + delta.y * delta.y + delta.z * delta.z;
        }

        const bool hasComponentTex = (pMatComp->m_Texture.id != 0);
        const Color tintColor = pMatComp->m_Color;

        for (int meshIndex = 0; meshIndex < pMeshComp->m_Model.meshCount; ++meshIndex)
        {
            const Mesh& mesh = pMeshComp->m_Model.meshes[meshIndex];
            if (mesh.vertexCount <= 0)
            {
                continue;
            }
            chunk.m_Stats.m_TriangleCount += mesh.triangleCount;

            int materialIndex = 0;
            if (pMeshComp->m_Model.meshMaterial && pMeshComp->m_Model.meshMaterial[meshIndex] >= 0 &&
                pMeshComp->m_Model.meshMaterial[meshIndex] < pMeshComp->m_Model.materialCount)
            {
                materialIndex = pMeshComp->m_Model.meshMaterial[meshIndex];
            }

            const Material& material = pMeshComp->m_Model.materials[materialIndex];
            const std::uint32_t shaderId = material.shader ? material.shader->id : m_LightingShader.id;

            std::uint32_t textureId = 0;
            bool hasTexture = hasComponentTex;
            Color baseAlbedo = WHITE;
            if (material.maps)
            {
                baseAlbedo = material.maps[MATERIAL_MAP_ALBEDO].color;
                if (material.maps[MATERIAL_MAP_ALBEDO].texture.valid ||
                    material.maps[MATERIAL_MAP_ALBEDO].texture.id != 0)
                {
                    textureId = material.maps[MATERIAL_MAP_ALBEDO].texture.id;
                    hasTexture = true;
                }
            }
            if (textureId == 0 && hasComponentTex)
            {
                textureId = pMatComp->m_Texture.id;
            }

            const Color effectiveColor = {
                static_cast<unsigned char>((static_cast<int>(baseAlbedo.r) * static_cast<int>(tintColor.r)) / 255),
                static_cast<unsigned char>((static_cast<int>(baseAlbedo.g) * static_cast<int>(tintColor.g)) / 255),
                static_cast<unsigned char>((static_cast<int>(baseAlbedo.b) * static_cast<int>(tintColor.b)) / 255),
                static_cast<unsigned char>((static_cast<int>(baseAlbedo.a) * static_cast<int>(tintColor.a)) / 255)
            };

            std::uint64_t materialId = 1469598103934665603ull;
            HashValue(materialId, shaderId);
            HashValue(materialId, textureId);
            HashValue(materialId, effectiveColor);
            if (material.maps)
            {
                for (int mapIdx = MATERIAL_MAP_METALNESS; mapIdx <= MATERIAL_MAP_EMISSION; ++mapIdx)
                {
                    HashValue(materialId, material.maps[mapIdx].texture.id);
                    HashValue(materialId, material.maps[mapIdx].value);
                }
            }

            std::uint64_t meshId = 1469598103934665603ull;
            if (canInstance)
            {
                if (!pMeshComp->m_AssetName.empty())
                {
                    HashBytes(meshId, pMeshComp->m_AssetName.data(), pMeshComp->m_AssetName.size());
                }
                else
                {
                    const int objType = static_cast<int>(pMeshComp->m_Type);
                    HashValue(meshId, objType);
                    HashValue(meshId, pMeshComp->m_Segments);
                }
                HashValue(meshId, meshIndex);
                HashValue(meshId, mesh.vertexCount);
                HashValue(meshId, mesh.triangleCount);
            }
            else
            {
                HashValue(meshId, entityIndex);
                HashValue(meshId, meshIndex);
                HashValue(meshId, mesh.vaoId);
            }

            SRenderCommand cmd = {};
            cmd.m_EntityIndex = entityIndex;
            cmd.m_MeshIndex = meshIndex;
            cmd.m_ShaderId = shaderId;
            HashValue(materialId, pMatComp->m_EmissionColor.r);
            HashValue(materialId, pMatComp->m_EmissionColor.g);
            HashValue(materialId, pMatComp->m_EmissionColor.b);
            HashValue(materialId, static_cast<int>(pMatComp->m_EmissionIntensity * 100.0f));
            HashValue(materialId, static_cast<int>(pMatComp->m_Metallic * 255.0f));
            HashValue(materialId, static_cast<int>(pMatComp->m_Roughness * 255.0f));
            cmd.m_Material = material;
            CEntityTextureService::WriteUvParams(pMatComp, cmd.m_Material.params);
            HashBytes(materialId, cmd.m_Material.params, sizeof(cmd.m_Material.params));
            cmd.m_MaterialId = materialId;
            cmd.m_TextureId = textureId;
            cmd.m_MeshId = meshId;
            cmd.m_HasTexture = hasTexture;
            cmd.m_DisableBackfaceCulling = disableBackfaceCulling;
            cmd.m_IsTransparent = (effectiveColor.a < 255);
            cmd.m_CanInstance = canInstance;
            cmd.m_DistanceSq = distanceSq;
            cmd.m_EffectiveColor = effectiveColor;
            cmd.m_EmissionColor = { static_cast<float>(pMatComp->m_EmissionColor.r) / 255.0f,
                                    static_cast<float>(pMatComp->m_EmissionColor.g) / 255.0f,
                                    static_cast<float>(pMatComp->m_EmissionColor.b) / 255.0f };
            cmd.m_EmissionIntensity = std::clamp(pMatComp->m_EmissionIntensity, 0.0f, 20.0f);
            cmd.m_Metallic = std::clamp(pMatComp->m_Metallic, 0.0f, 1.0f);
            cmd.m_Roughness = std::clamp(pMatComp->m_Roughness, 0.04f, 1.0f);
            cmd.m_Transform = meshWorldTransform;
            cmd.m_pMesh = &mesh;
            HashValue(chunk.m_OrderSignature, cmd.m_EntityIndex);
            HashValue(chunk.m_OrderSignature, cmd.m_MeshIndex);
            HashValue(chunk.m_OrderSignature, cmd.m_ShaderId);
            HashValue(chunk.m_OrderSignature, cmd.m_MaterialId);
            HashValue(chunk.m_OrderSignature, cmd.m_TextureId);
            HashValue(chunk.m_OrderSignature, cmd.m_MeshId);
            HashValue(chunk.m_OrderSignature, cmd.m_HasTexture);
            HashValue(chunk.m_OrderSignature, cmd.m_DisableBackfaceCulling);
            HashValue(chunk.m_OrderSignature, cmd.m_CanInstance);
            chunk.m_HasTransparent = chunk.m_HasTransparent || cmd.m_IsTransparent;
            chunk.m_vCommands.push_back(cmd);
        }
    }
}

void CSceneRenderer::BuildRenderCommands(CScene& scene, const Camera3D& camera, const quark::SFrustum* pFrustum,
                                         std::uint32_t visibleLayers)
{
    const int entityCount = static_cast<int>(scene.m_vEntities.size());
    constexpr int MIN_ENTITIES_PER_CHUNK = 1024;
    const int workerCount = static_cast<int>(CTaskPool::DefaultWorkerCount());
    int chunkCount = 1;
    if (m_pTaskPool != nullptr && workerCount > 1)
    {
        chunkCount = std::clamp(entityCount / MIN_ENTITIES_PER_CHUNK, 1, workerCount);
    }
    if (static_cast<int>(m_vCollectChunks.size()) < chunkCount)
    {
        m_vCollectChunks.resize(static_cast<std::size_t>(chunkCount));
    }

    std::vector<std::future<void>> vFutures;
    vFutures.reserve(static_cast<std::size_t>(chunkCount - 1));
    for (int chunkIndex = 1; chunkIndex < chunkCount; ++chunkIndex)
    {
        const int beginIndex = (chunkIndex * entityCount) / chunkCount;
        const int endIndex = ((chunkIndex + 1) * entityCount) / chunkCount;
        SCollectChunk* pChunk = &m_vCollectChunks[static_cast<std::size_t>(chunkIndex)];
        vFutures.push_back(m_pTaskPool->Submit(
            "Collect render commands",
            [this, &scene, &camera, pFrustum, beginIndex, endIndex, visibleLayers, pChunk]()
            {
                CollectRenderCommands(scene, camera, pFrustum, beginIndex, endIndex, true, visibleLayers, *pChunk);
            }));
    }
    CollectRenderCommands(scene, camera, pFrustum, 0, entityCount / chunkCount, true, visibleLayers,
                          m_vCollectChunks[0]);
    for (std::future<void>& future : vFutures)
    {
        future.get();
    }

    m_vRenderCommands.clear();
    std::uint64_t orderSignature = 1469598103934665603ull;
    bool hasTransparent = false;
    for (int chunkIndex = 0; chunkIndex < chunkCount; ++chunkIndex)
    {
        AppendCollectChunk(m_vCollectChunks[static_cast<std::size_t>(chunkIndex)], orderSignature, hasTransparent);
    }

    for (int chunkIndex = 0; chunkIndex < chunkCount; ++chunkIndex)
    {
        for (int entityIndex : m_vCollectChunks[static_cast<std::size_t>(chunkIndex)].m_vDeferredEntities)
        {
            CEntity& entity = scene.m_vEntities[entityIndex];
            CEntityTextureService::RefreshEntityRenderState(entity);
            EnsureLightingShader(entity.GetMeshComponent());
            CollectRenderCommands(scene, camera, pFrustum, entityIndex, entityIndex + 1, false, visibleLayers,
                                  m_DeferredChunk);
            AppendCollectChunk(m_DeferredChunk, orderSignature, hasTransparent);
        }
    }
    HashValue(orderSignature, m_vRenderCommands.size());

    SortRenderCommands(orderSignature, hasTransparent);
    OrderOpaqueGroupsFrontToBack();
}

void CSceneRenderer::AppendCollectChunk(const SCollectChunk& chunk, std::uint64_t& orderSignature, bool& hasTransparent)
{
    m_vRenderCommands.insert(m_vRenderCommands.end(), chunk.m_vCommands.begin(), chunk.m_vCommands.end());
    m_LastBatchStats.m_VisibleMeshCount += chunk.m_Stats.m_VisibleMeshCount;
    m_LastBatchStats.m_CulledMeshCount += chunk.m_Stats.m_CulledMeshCount;
    m_LastBatchStats.m_TriangleCount += chunk.m_Stats.m_TriangleCount;
    m_LastBatchStats.m_CulledTriangleCount += chunk.m_Stats.m_CulledTriangleCount;
    HashValue(orderSignature, chunk.m_OrderSignature);
    hasTransparent = hasTransparent || chunk.m_HasTransparent;
}

void CSceneRenderer::SortRenderCommands(std::uint64_t orderSignature, bool hasTransparent)
{
    if (!hasTransparent && orderSignature == m_DrawOrderSignature && m_vDrawOrder.size() == m_vRenderCommands.size())
    {
        return;
    }

    m_vDrawOrder.resize(m_vRenderCommands.size());
    for (std::size_t i = 0; i < m_vDrawOrder.size(); ++i)
    {
        m_vDrawOrder[i] = static_cast<std::uint32_t>(i);
    }

    const auto isDrawnBefore = [](const SRenderCommand& a, const SRenderCommand& b)
    {
        if (a.m_IsTransparent != b.m_IsTransparent)
        {
            return !a.m_IsTransparent;
        }
        if (a.m_IsTransparent)
        {
            if (a.m_DistanceSq != b.m_DistanceSq)
            {
                return a.m_DistanceSq > b.m_DistanceSq;
            }
        }
        if (a.m_ShaderId != b.m_ShaderId)
        {
            return a.m_ShaderId < b.m_ShaderId;
        }
        if (a.m_MaterialId != b.m_MaterialId)
        {
            return a.m_MaterialId < b.m_MaterialId;
        }
        if (a.m_TextureId != b.m_TextureId)
        {
            return a.m_TextureId < b.m_TextureId;
        }
        if (a.m_MeshId != b.m_MeshId)
        {
            return a.m_MeshId < b.m_MeshId;
        }
        if (a.m_DisableBackfaceCulling != b.m_DisableBackfaceCulling)
        {
            return !a.m_DisableBackfaceCulling;
        }
        return a.m_DistanceSq < b.m_DistanceSq;
    };

    std::sort(m_vDrawOrder.begin(), m_vDrawOrder.end(),
              [this, &isDrawnBefore](std::uint32_t a, std::uint32_t b)
              {
                  return isDrawnBefore(m_vRenderCommands[a], m_vRenderCommands[b]);
              });
    m_DrawOrderSignature = hasTransparent ? 0 : orderSignature;
}

void CSceneRenderer::OrderOpaqueGroupsFrontToBack()
{
    const auto isSameGroup = [](const SRenderCommand& a, const SRenderCommand& b)
    {
        return a.m_ShaderId == b.m_ShaderId && a.m_MaterialId == b.m_MaterialId && a.m_TextureId == b.m_TextureId &&
            a.m_MeshId == b.m_MeshId && a.m_DisableBackfaceCulling == b.m_DisableBackfaceCulling;
    };

    m_vOpaqueGroups.clear();
    const std::uint32_t commandCount = static_cast<std::uint32_t>(m_vDrawOrder.size());
    std::uint32_t begin = 0;
    while (begin < commandCount)
    {
        const SRenderCommand& first = m_vRenderCommands[m_vDrawOrder[begin]];
        if (first.m_IsTransparent)
        {
            break;
        }

        SRenderCommandGroup group{ begin, begin + 1, first.m_DistanceSq };
        while (group.m_End < commandCount)
        {
            const SRenderCommand& next = m_vRenderCommands[m_vDrawOrder[group.m_End]];
            if (next.m_IsTransparent || !isSameGroup(first, next))
            {
                break;
            }
            group.m_NearestDistanceSq = std::min(group.m_NearestDistanceSq, next.m_DistanceSq);
            ++group.m_End;
        }
        m_vOpaqueGroups.push_back(group);
        begin = group.m_End;
    }

    const auto isNearer = [](const SRenderCommandGroup& a, const SRenderCommandGroup& b)
    {
        return a.m_NearestDistanceSq < b.m_NearestDistanceSq;
    };
    if (m_vOpaqueGroups.size() < 2 || std::is_sorted(m_vOpaqueGroups.begin(), m_vOpaqueGroups.end(), isNearer))
    {
        return;
    }

    std::stable_sort(m_vOpaqueGroups.begin(), m_vOpaqueGroups.end(), isNearer);
    m_vGroupedDrawOrder.clear();
    for (const SRenderCommandGroup& group : m_vOpaqueGroups)
    {
        m_vGroupedDrawOrder.insert(m_vGroupedDrawOrder.end(), m_vDrawOrder.begin() + group.m_Begin,
                                   m_vDrawOrder.begin() + group.m_End);
    }
    std::copy(m_vGroupedDrawOrder.begin(), m_vGroupedDrawOrder.end(), m_vDrawOrder.begin());
}

void CSceneRenderer::RenderSceneMeshes(CScene& scene, const Camera3D& camera, float aspectRatio,
                                       const CPreferences* pPreferences, bool drawEditorOverlays,
                                       std::uint32_t visibleLayers)
{
    const quark::SProfilerScope profilerScope("Render Scene", quark::EProfilerCategory::RENDERING);
    m_LastBatchStats = {};

    Vec3 sunDir = { 0.4f, 0.75f, 0.5f };
    for (const CEntity& entity : scene.m_vEntities)
    {
        const CLightComponent* pLight = entity.GetLightComponent();
        if (pLight && pLight->m_Enabled && pLight->m_Light.m_Light.type == LIGHT_TYPE_DIRECTIONAL)
        {
            const Vec3 dir = pLight->m_Light.m_Position - pLight->m_Light.m_Target;
            if (dir.length() > 0.0001f)
            {
                sunDir = dir.normalized();
                break;
            }
        }
    }
    m_SunDirection = sunDir;

    const float exposure = pPreferences ? pPreferences->m_Exposure : 1.05f;
    const float toneMapping = ResolveToneMapping(pPreferences);
    const float bloomStrength = pPreferences ? pPreferences->m_BloomStrength : 0.25f;
    const bool skyboxEnabled = pPreferences ? pPreferences->m_SkyboxEnabled : true;
    if (m_PostParamsLoc >= 0)
    {
        SetShaderValue(m_LightingShader, m_PostParamsLoc,
                       Vec4{ exposure, toneMapping, bloomStrength, skyboxEnabled ? 1.0f : 0.0f });
    }

    RenderSkybox(camera, pPreferences);

    const bool frustumCullingEnabled = pPreferences ? pPreferences->m_FrustumCullingEnabled : true;
    const quark::SFrustum cameraFrustum =
        frustumCullingEnabled ? quark::BuildCameraFrustum(camera, aspectRatio) : quark::SFrustum{};

    BuildRenderCommands(scene, camera, frustumCullingEnabled ? &cameraFrustum : nullptr, visibleLayers);
    const int entityCount = static_cast<int>(scene.m_vEntities.size());

    m_LastBatchStats.m_SubmittedCommands = static_cast<int>(m_vRenderCommands.size());
    m_LastUseTexState = -1;
    EnableBackfaceCulling();
    bool backfaceCullingDisabled = false;

    SetShaderValue(m_LightingShader, m_LightingShader.locs[SHADER_LOC_VECTOR_VIEW], &camera.position,
                   SHADER_UNIFORM_VEC3);
    const SFog3D fog = m_FogVisible ? scene.m_Fog.GetRendererFog() : SFog3D{};
    UploadFog(BuildFogUniforms3D(fog, GetCameraMatrix(camera)));
    BeginLightingPass();

    const size_t commandCount = m_vDrawOrder.size();
    size_t index = 0;
    while (index < commandCount)
    {
        const SRenderCommand& first = m_vRenderCommands[m_vDrawOrder[index]];

        if (first.m_DisableBackfaceCulling != backfaceCullingDisabled)
        {
            if (first.m_DisableBackfaceCulling)
            {
                DisableBackfaceCulling();
            }
            else
            {
                EnableBackfaceCulling();
            }
            backfaceCullingDisabled = first.m_DisableBackfaceCulling;
        }

        SetUseTexture(first.m_HasTexture);

        if (m_EmissionColorLoc >= 0)
        {
            SetShaderValue(m_LightingShader, m_EmissionColorLoc, first.m_EmissionColor);
        }
        if (m_EmissionPowerLoc >= 0)
        {
            SetShaderValue(m_LightingShader, m_EmissionPowerLoc, first.m_EmissionIntensity);
        }
        if (m_PbrParamsLoc >= 0)
        {
            SetShaderValue(m_LightingShader, m_PbrParamsLoc, Vec4{ first.m_Metallic, first.m_Roughness, 0.0f, 0.0f });
        }

        size_t batchEnd = index + 1;
        if (first.m_CanInstance && !first.m_IsTransparent)
        {
            while (batchEnd < commandCount)
            {
                const SRenderCommand& next = m_vRenderCommands[m_vDrawOrder[batchEnd]];
                if (!next.m_CanInstance || next.m_IsTransparent || next.m_ShaderId != first.m_ShaderId ||
                    next.m_MaterialId != first.m_MaterialId || next.m_TextureId != first.m_TextureId ||
                    next.m_MeshId != first.m_MeshId ||
                    next.m_DisableBackfaceCulling != first.m_DisableBackfaceCulling ||
                    next.m_HasTexture != first.m_HasTexture)
                {
                    break;
                }
                ++batchEnd;
            }
        }

        const size_t batchSize = batchEnd - index;
        Material batchMaterial = first.m_Material;
        Color savedAlbedoColor = WHITE;
        const bool hasMaps = (batchMaterial.maps != nullptr);
        if (hasMaps)
        {
            savedAlbedoColor = batchMaterial.maps[MATERIAL_MAP_ALBEDO].color;
            batchMaterial.maps[MATERIAL_MAP_ALBEDO].color = first.m_EffectiveColor;
        }

        if (batchSize > 1)
        {
            m_vInstanceTransforms.clear();
            m_vInstanceTransforms.reserve(batchSize);
            for (size_t i = index; i < batchEnd; ++i)
            {
                m_vInstanceTransforms.push_back(m_vRenderCommands[m_vDrawOrder[i]].m_Transform);
            }
            DrawMeshInstanced(*first.m_pMesh, batchMaterial, m_vInstanceTransforms.data(),
                              static_cast<int>(m_vInstanceTransforms.size()));
            ++m_LastBatchStats.m_InstancedBatches;
            m_LastBatchStats.m_InstancedCount += static_cast<int>(batchSize);
        }
        else
        {
            DrawMesh(*first.m_pMesh, batchMaterial, first.m_Transform);
        }

        if (hasMaps)
        {
            batchMaterial.maps[MATERIAL_MAP_ALBEDO].color = savedAlbedoColor;
        }

        ++m_LastBatchStats.m_DrawCalls;
        index = batchEnd;
    }

    if (!backfaceCullingDisabled)
    {
        DisableBackfaceCulling();
    }

    EndLightingPass();
    UploadFog({});
    Camera3D sortedCullingCamera = camera;
    sortedCullingCamera.fovy *= SORTED_CULLING_MARGIN;
    const quark::SFrustum sortedFrustum =
        frustumCullingEnabled ? quark::BuildCameraFrustum(sortedCullingCamera, aspectRatio) : quark::SFrustum{};
    quark::CSortedRenderer::Get().Render(scene, camera, visibleLayers, fog, sortedFrustum);

    if (drawEditorOverlays && pPreferences)
    {
        const Color wireframeColor = { static_cast<unsigned char>(pPreferences->m_WireframeRed),
                                       static_cast<unsigned char>(pPreferences->m_WireframeGreen),
                                       static_cast<unsigned char>(pPreferences->m_WireframeBlue), 255 };
        const Mat4 wireframeDepthBias = BuildWireframeDepthBias(camera);
        for (int entityIndex = 0; entityIndex < entityCount; ++entityIndex)
        {
            CEntity& entity = scene.m_vEntities[entityIndex];
            CTransformComponent* pTransform = entity.GetTransformComponent();
            if (!pTransform || !IsLayerVisible(visibleLayers, entity))
            {
                continue;
            }

            const Mat4& worldTransform = GetCachedWorldTransform(entityIndex);
            CMeshComponent* pMeshComp = entity.GetMeshComponent();
            CMaterialComponent* pMatComp = entity.GetMaterialComponent();
            if (pPreferences->m_WireframeEnabled && pMeshComp && pMeshComp->m_Enabled && pMatComp &&
                pMatComp->m_OutlineColor.a > 0 && IsMeshVisible(entityIndex, camera, aspectRatio))
            {
                PushMatrix();
                MultMatrix(wireframeDepthBias * worldTransform);
                DrawModelWires(pMeshComp->m_Model, { 0, 0, 0 }, 1.0f, wireframeColor);
                PopMatrix();
            }

            const CCollisionComponent* pCollision = entity.GetCollisionComponent();
            if (pCollision && pCollision->m_Enabled && pCollision->m_Visualize &&
                (pPreferences->m_ShowColliders || scene.IsSelected(entityIndex)))
            {
                DrawCollisionDebug(entity, worldTransform, *pPreferences);
            }
        }
    }
}

void CSceneRenderer::SetToneMapping(quark::EToneMappingMode mode)
{
    m_ToneMapping = mode;
}

void CSceneRenderer::SetFogVisible(bool visible)
{
    m_FogVisible = visible;
}

void CSceneRenderer::UploadFog(const SFogUniforms3D& uniforms)
{
    if (m_FogPlaneLoc < 0 || m_FogParamsLoc < 0 || m_FogColorLoc < 0)
    {
        return;
    }
    SetShaderValue(m_LightingShader, m_FogPlaneLoc, uniforms.m_Plane);
    SetShaderValue(m_LightingShader, m_FogParamsLoc, uniforms.m_Params);
    SetShaderValue(m_LightingShader, m_FogColorLoc, uniforms.m_Color);
}

float CSceneRenderer::ResolveToneMapping(const CPreferences* pPreferences) const
{
    const bool projectToneMapping = !pPreferences || pPreferences->m_ToneMappingEnabled;
    return static_cast<float>(quark::post_process::GetToneMappingCode(m_ToneMapping, projectToneMapping));
}

void CSceneRenderer::ApplyBloom(RenderTexture2D& target, const CPreferences* pPreferences)
{
    if (!pPreferences || pPreferences->m_BloomStrength <= 0.001f || m_BloomShader.id == 0 ||
        (!m_VulkanBackend && m_BloomParamsLoc < 0) || target.id == 0 || !IsRenderTextureValid(target))
    {
        return;
    }

    const quark::SProfilerScope profilerScope("Bloom", quark::EProfilerCategory::RENDERING);
    const int width = target.texture.width;
    const int height = target.texture.height;
    if (width <= 0 || height <= 0)
    {
        return;
    }

    const int halfWidth = std::max(1, width / 2);
    const int halfHeight = std::max(1, height / 2);

    SBloomTargetSet* pSet = nullptr;
    for (SBloomTargetSet& candidate : m_aBloomSets)
    {
        if (candidate.m_Width == width && candidate.m_Height == height && candidate.m_Composite.id != 0)
        {
            pSet = &candidate;
            break;
        }
    }

    if (!pSet)
    {
        pSet = &m_aBloomSets[0];
        for (SBloomTargetSet& candidate : m_aBloomSets)
        {
            if (candidate.m_Composite.id == 0)
            {
                pSet = &candidate;
                break;
            }
            if (candidate.m_LastUsedFrame < pSet->m_LastUsedFrame)
            {
                pSet = &candidate;
            }
        }

        if (pSet->m_HalfA.id != 0)
        {
            UnloadRenderTexture(pSet->m_HalfA);
        }
        if (pSet->m_HalfB.id != 0)
        {
            UnloadRenderTexture(pSet->m_HalfB);
        }
        if (pSet->m_Composite.id != 0)
        {
            UnloadRenderTexture(pSet->m_Composite);
        }

        pSet->m_HalfA = LoadRenderTexture(halfWidth, halfHeight);
        pSet->m_HalfB = LoadRenderTexture(halfWidth, halfHeight);
        pSet->m_Composite = LoadRenderTexture(width, height);
        pSet->m_Width = width;
        pSet->m_Height = height;
    }

    if (pSet->m_HalfA.id == 0 || pSet->m_HalfB.id == 0 || pSet->m_Composite.id == 0 ||
        !IsRenderTextureValid(pSet->m_HalfA) || !IsRenderTextureValid(pSet->m_HalfB) ||
        !IsRenderTextureValid(pSet->m_Composite))
    {
        return;
    }

    pSet->m_LastUsedFrame = ++m_BloomUseCounter;

    constexpr float BLOOM_THRESHOLD = 0.72f;
    const Rectangle fullSource = { 0.0f, static_cast<float>(height), static_cast<float>(width),
                                   -static_cast<float>(height) };
    const Rectangle halfSource = { 0.0f, static_cast<float>(halfHeight), static_cast<float>(halfWidth),
                                   -static_cast<float>(halfHeight) };
    const Rectangle fullDest = { 0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height) };
    const Rectangle halfDest = { 0.0f, 0.0f, static_cast<float>(halfWidth), static_cast<float>(halfHeight) };

    const Vec4 extractParams = { 1.0f / static_cast<float>(width), 1.0f / static_cast<float>(height), BLOOM_THRESHOLD,
                                 0.0f };
    BeginTextureMode(pSet->m_HalfA);
    ClearBackground(BLACK);
    BeginShaderMode(m_BloomShader);
    if (m_BloomParamsLoc >= 0)
    {
        SetShaderValue(m_BloomShader, m_BloomParamsLoc, extractParams);
    }
    DrawTexturePro(target.texture, fullSource, halfDest, Vec2{ 0.0f, 0.0f }, 0.0f, Color{ 255, 255, 255, 128 });
    EndShaderMode();
    EndTextureMode();

    const Vec4 blurParams = { 1.0f / static_cast<float>(halfWidth), 1.0f / static_cast<float>(halfHeight),
                              BLOOM_THRESHOLD, 1.0f };
    BeginTextureMode(pSet->m_HalfB);
    ClearBackground(BLACK);
    BeginShaderMode(m_BloomShader);
    if (m_BloomParamsLoc >= 0)
    {
        SetShaderValue(m_BloomShader, m_BloomParamsLoc, blurParams);
    }
    DrawTexturePro(pSet->m_HalfA.texture, halfSource, halfDest, Vec2{ 0.0f, 0.0f }, 0.0f, WHITE);
    EndShaderMode();
    EndTextureMode();

    const float bloomScale = std::clamp(pPreferences->m_BloomStrength, 0.0f, 1.0f);
    const unsigned char tintByte = static_cast<unsigned char>(std::lround(bloomScale * 255.0f));
    const Color bloomTint = { tintByte, tintByte, tintByte, 255 };

    BeginTextureMode(pSet->m_Composite);
    ClearBackground(BLACK);
    DrawTexturePro(target.texture, fullSource, fullDest, Vec2{ 0.0f, 0.0f }, 0.0f, WHITE);
    BeginBlendMode(BLEND_ADDITIVE);
    DrawTexturePro(pSet->m_HalfB.texture, halfSource, fullDest, Vec2{ 0.0f, 0.0f }, 0.0f, bloomTint);
    EndBlendMode();
    EndTextureMode();

    std::swap(target, pSet->m_Composite);
}

void CSceneRenderer::Unload()
{
    UnloadShaders();
    UnloadShadowMaps();
    UnloadBloomTargets();
}

void CSceneRenderer::UnloadShaders()
{
    if (m_LightingShader.id != 0)
    {
        UnloadShader(m_LightingShader);
        m_LightingShader = Shader{};
    }

    if (m_ShadowShader.id != 0)
    {
        UnloadShader(m_ShadowShader);
        m_ShadowShader = Shader{};
    }

    if (m_SkyboxReady)
    {
        UnloadMesh(m_SkyboxMesh);
        m_SkyboxMesh = Mesh{};
        m_SkyboxMaterial.shader = nullptr;
        UnloadMaterial(m_SkyboxMaterial);
        m_SkyboxMaterial = Material{};
        m_SkyboxReady = false;
    }

    if (m_SkyboxShader.id != 0)
    {
        UnloadShader(m_SkyboxShader);
        m_SkyboxShader = Shader{};
    }

    if (m_BloomShader.id != 0)
    {
        UnloadShader(m_BloomShader);
        m_BloomShader = Shader{};
        m_BloomParamsLoc = -1;
    }
}

void CSceneRenderer::UnloadShadowMaps()
{
    for (auto& shadowMap : m_aShadowMaps)
    {
        if (shadowMap.id != 0)
        {
            UnloadRenderTexture(shadowMap);
            shadowMap = RenderTexture2D{};
        }
    }
    for (auto& aShadows : m_aaDirectionalShadows)
    {
        for (SDirectionalShadow& shadow : aShadows)
        {
            if (shadow.m_Map.id != 0)
            {
                UnloadRenderTexture(shadow.m_Map);
            }
            shadow = SDirectionalShadow{};
        }
    }
}

void CSceneRenderer::UnloadBloomTargets()
{
    for (SBloomTargetSet& targetSet : m_aBloomSets)
    {
        if (targetSet.m_HalfA.id != 0)
        {
            UnloadRenderTexture(targetSet.m_HalfA);
            targetSet.m_HalfA = RenderTexture2D{};
        }
        if (targetSet.m_HalfB.id != 0)
        {
            UnloadRenderTexture(targetSet.m_HalfB);
            targetSet.m_HalfB = RenderTexture2D{};
        }
        if (targetSet.m_Composite.id != 0)
        {
            UnloadRenderTexture(targetSet.m_Composite);
            targetSet.m_Composite = RenderTexture2D{};
        }
        targetSet.m_Width = 0;
        targetSet.m_Height = 0;
        targetSet.m_LastUsedFrame = 0;
    }
}
