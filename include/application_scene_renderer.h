#ifndef __APPLICATION_SCENE_RENDERER_H__
#define __APPLICATION_SCENE_RENDERER_H__

#include "QuarkCore/QuarkCore.hpp"
#include "QuarkCore/QuarkLights.hpp"
#include "engine/directional_shadow.h"
#include "engine/post_process_settings.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <vector>

class CScene;
class CLightRegistry;
class CMeshComponent;
class CPreferences;
class CTaskPool;

namespace quark
{
    struct SFrustum;
} // quark

struct SSceneRendererTimings
{
    float m_UpdateMs = 0.0f;
    float m_ShadowPassMs = 0.0f;
};

struct SRenderBatchStats
{
    int m_SubmittedCommands = 0;
    int m_DrawCalls = 0;
    int m_InstancedBatches = 0;
    int m_InstancedCount = 0;
    int m_VisibleMeshCount = 0;
    int m_CulledMeshCount = 0;
    int m_TriangleCount = 0;
    int m_CulledTriangleCount = 0;
    int m_ActiveLightCount = 0;
};

struct SRenderCommand
{
    int m_EntityIndex = -1;
    int m_MeshIndex = 0;
    std::uint32_t m_ShaderId = 0;
    std::uint64_t m_MaterialId = 0;
    std::uint32_t m_TextureId = 0;
    std::uint64_t m_MeshId = 0;
    bool m_HasTexture = false;
    bool m_DisableBackfaceCulling = false;
    bool m_IsTransparent = false;
    bool m_CanInstance = false;
    float m_DistanceSq = 0.0f;
    Color m_EffectiveColor = WHITE;
    Vec3 m_EmissionColor = { 0.0f, 0.0f, 0.0f };
    float m_EmissionIntensity = 0.0f;
    float m_Metallic = 0.0f;
    float m_Roughness = 0.5f;
    Mat4 m_Transform = Mat4::identity();
    const Mesh* m_pMesh = nullptr;
    Material m_Material{};
};

struct SRenderCommandGroup
{
    std::uint32_t m_Begin = 0;
    std::uint32_t m_End = 0;
    float m_NearestDistanceSq = 0.0f;
};

struct SSceneEntityFrameData
{
    Mat4 m_WorldTransform{};
    Mat4 m_MeshWorldTransform{};
    BoundingBox m_WorldBounds{};
    const Mesh* m_pMeshes = nullptr;
    int m_MeshCount = 0;
    bool m_HasMesh = false;
};

class CSceneRenderer
{
public:
    void Initialize(int shadowMapSize, bool shadowsEnabled, float shadowBias, int shadowFilterQuality,
                    const std::filesystem::path& shaderDirectory = {});

    void Update(CScene& scene, CLightRegistry& lights, bool shadowsEnabled, float shadowBias, int shadowFilterQuality);

    void UpdateDirectionalShadows(CScene& scene, const Camera3D& camera, float aspectRatio, quark::EShadowView view);

    void PrepareFrameCache(CScene& scene);
    void SetTaskPool(CTaskPool& taskPool)
    {
        m_pTaskPool = &taskPool;
    }

    void EnsureLightingShader(CMeshComponent* pMesh);

    void RenderSceneMeshes(CScene& scene, const Camera3D& camera, float aspectRatio, const CPreferences* pPreferences,
                           bool drawEditorOverlays, std::uint32_t visibleLayers = 0xFFFFFFFFu);

    void ApplyBloom(RenderTexture2D& target, const CPreferences* pPreferences);
    void SetToneMapping(quark::EToneMappingMode mode);
    void SetFogVisible(bool visible);

    bool IsMeshVisible(CMeshComponent* pMesh, const Mat4& worldTransform, const Camera3D& camera,
                       float aspectRatio) const;
    bool IsMeshVisible(int entityIndex, const Camera3D& camera, float aspectRatio) const;
    bool IsMeshVisible(int entityIndex, const quark::SFrustum& frustum) const;

    const Mat4& GetCachedWorldTransform(int entityIndex) const;
    const Mat4& GetCachedMeshWorldTransform(int entityIndex) const;

    void SetUseTexture(bool useTexture);

    void BeginLightingPass();
    void EndLightingPass();

    Shader GetLightingShader() const
    {
        return m_LightingShader;
    }
    SSceneRendererTimings GetTimings() const
    {
        return m_Timings;
    }
    SRenderBatchStats GetLastBatchStats() const
    {
        return m_LastBatchStats;
    }
    int GetActiveLightCount() const
    {
        return m_ActiveLightCount;
    }

    void Unload();

private:
    struct alignas(64) SCollectChunk
    {
        std::vector<SRenderCommand> m_vCommands;
        std::vector<int> m_vDeferredEntities;
        SRenderBatchStats m_Stats{};
        std::uint64_t m_OrderSignature = 0;
        bool m_HasTransparent = false;
    };

    struct SDirectionalShadow
    {
        RenderTexture2D m_Map{};
        Mat4 m_View;
        Mat4 m_Projection;
        std::uint64_t m_Signature = 0;
    };

    struct SBloomTargetSet
    {
        RenderTexture2D m_HalfA{};
        RenderTexture2D m_HalfB{};
        RenderTexture2D m_Composite{};
        int m_Width = 0;
        int m_Height = 0;
        std::uint64_t m_LastUsedFrame = 0;
    };

    void UnloadShaders();
    void UnloadShadowMaps();
    void UnloadBloomTargets();
    float ResolveToneMapping(const CPreferences* pPreferences) const;
    void UploadFog(const SFogUniforms3D& uniforms);
    void RenderSkybox(const Camera3D& camera, const CPreferences* pPreferences);
    void WriteVulkanGlobals(CScene& scene, bool shadowsEnabled, int shadowFilterQuality);
    bool NeedsRenderStateRefresh(const CMeshComponent& mesh) const;
    void CollectRenderCommands(const CScene& scene, const Camera3D& camera, const quark::SFrustum* pFrustum,
                               int beginIndex, int endIndex, bool deferRefresh, std::uint32_t visibleLayers,
                               SCollectChunk& chunk) const;
    void AppendCollectChunk(const SCollectChunk& chunk, std::uint64_t& orderSignature, bool& hasTransparent);
    void BuildRenderCommands(CScene& scene, const Camera3D& camera, const quark::SFrustum* pFrustum,
                             std::uint32_t visibleLayers);
    void SortRenderCommands(std::uint64_t orderSignature, bool hasTransparent);
    void OrderOpaqueGroupsFrontToBack();

    Shader m_LightingShader{};
    Shader m_ShadowShader{};
    Shader m_SkyboxShader{};
    Shader m_BloomShader{};
    Mesh m_SkyboxMesh{};
    Material m_SkyboxMaterial{};
    bool m_SkyboxReady = false;
    Vec3 m_SunDirection = { 0.4f, 0.75f, 0.5f };

    bool m_VulkanBackend = false;
    int m_GlobalParamsLoc = -1;
    int m_ShadowsEnabledLoc = -1;
    int m_ShadowBiasLoc = -1;
    int m_ShadowFilterLoc = -1;
    int m_PostParamsLoc = -1;
    int m_FogPlaneLoc = -1;
    int m_FogParamsLoc = -1;
    int m_FogColorLoc = -1;
    int m_SkyboxSunDirLoc = -1;
    int m_SkyboxPostParamsLoc = -1;
    int m_BloomParamsLoc = -1;
    quark::EToneMappingMode m_ToneMapping = quark::EToneMappingMode::PROJECT;
    bool m_FogVisible = true;
    std::array<SBloomTargetSet, 2> m_aBloomSets{};
    std::uint64_t m_BloomUseCounter = 0;
    int m_UseTexLoc = -1;
    int m_LastUseTexState = -1;
    int m_AmbientLoc = -1;
    int m_EmissionColorLoc = -1;
    int m_EmissionPowerLoc = -1;
    int m_PbrParamsLoc = -1;
    std::array<int, QC_MAX_LIGHTS> m_aLightEnabledLocations{};

    std::array<RenderTexture2D, QC_MAX_LIGHTS> m_aShadowMaps{};
    std::array<Texture2D, QC_MAX_LIGHTS> m_aBoundShadowTextures{};
    std::array<std::array<SDirectionalShadow, QC_MAX_LIGHTS>, quark::SHADOW_VIEW_COUNT> m_aaDirectionalShadows{};
    std::array<Camera3D, QC_MAX_LIGHTS> m_aShadowCameras{};
    std::array<Mat4, QC_MAX_LIGHTS> m_aCachedLightViews{};
    std::array<Mat4, QC_MAX_LIGHTS> m_aCachedLightProjections{};
    std::array<int, QC_MAX_LIGHTS> m_aLightViewLocations{};
    std::array<int, QC_MAX_LIGHTS> m_aLightProjectionLocations{};
    std::array<std::uint64_t, QC_MAX_LIGHTS> m_aShadowSignatures{};
    std::uint64_t m_GeometryRevision = 0;
    std::uint64_t m_LastGeometryRevision = 0;
    BoundingBox m_LastSceneBounds = { { -5.0f, -5.0f, -5.0f }, { 5.0f, 5.0f, 5.0f } };
    std::vector<BoundingBox> m_vShadowCasterBounds;
    bool m_ShadowCacheValid = false;
    bool m_ShadowBindingsAssigned = false;
    std::vector<SSceneEntityFrameData> m_vFrameData;
    std::vector<SRenderCommand> m_vRenderCommands;
    std::vector<SCollectChunk> m_vCollectChunks;
    SCollectChunk m_DeferredChunk;
    std::vector<std::uint32_t> m_vDrawOrder;
    std::uint64_t m_DrawOrderSignature = 0;
    std::vector<SRenderCommandGroup> m_vOpaqueGroups;
    std::vector<std::uint32_t> m_vGroupedDrawOrder;
    std::vector<Matrix> m_vInstanceTransforms;
    SSceneRendererTimings m_Timings{};
    SRenderBatchStats m_LastBatchStats{};
    int m_ActiveLightCount = 0;
    CTaskPool* m_pTaskPool = nullptr;
};

#endif // __APPLICATION_SCENE_RENDERER_H__
