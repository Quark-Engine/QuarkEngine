#ifndef __TEX_H__
#define __TEX_H__

#include "assets/texture_metadata_store.h"
#include "editor/editor_preferences.h"
#include "entity.h"
#include "scene.h"

#include <filesystem>
#include <string>

struct STextureOption
{
    std::string m_Name;
    Texture2D m_Texture;
    std::string m_SourcePath;
    bool m_IsLoaded = true;
};

class CEntityTextureService
{
public:
    static constexpr float UV_MODE_REPEAT = 1.0f;
    static constexpr float UV_MODE_AUTO = 2.0f;
    static constexpr float STRETCHED_SCALE_RATIO = 4.0f;

    static void WriteUvParams(const CMaterialComponent* pMaterial, float* pParams);
    static bool IsStretchedScale(const Vec3& scale);
    static void EnableWorldUv(CEntity* pEntity);
    static void EnableWorldUvOnStretch(CEntity* pEntity, const Vec3& previousScale);
    static void StoreUV(CEntity* pEntity);
    static void MarkEntityUVDirty(CEntity* pEntity);
    static void MarkEntityBoundsDirty(CEntity* pEntity);
    static void RefreshEntityRenderState(CEntity& entity);
    static void StoreMaterialTextures(CEntity* pEntity);
    static void RestoreModelTextures(CEntity* pEntity);
    static void ClearMaterialTextures(CEntity* pEntity);
    static void DrawEntityWithTexture(CEntity& entity, const Mat4& worldTransform, const CPreferences& preferences);
    static void CloneModelMaterials(CEntity* pEntity);
};

void DrawCollisionDebug(CEntity& entity, const Mat4& worldTransform, const CPreferences& preferences);

#endif // __TEX_H__
