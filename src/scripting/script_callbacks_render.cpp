#include "scripting/script_callbacks.h"

#include "component.h"
#include "entity.h"
#include "QuarkEngine/SDK.h"

#include <algorithm>

namespace quark::script
{
    void RegisterRenderCallbacks()
    {
        g_RenderCallbacks.pfnSetMaterialColor = [](CScriptEntity* pEntity, Color color)
        {
            if (pEntity)
            {
                pEntity->SetMaterialColor(color);
            }
        };

        g_RenderCallbacks.pfnGetMaterialColor = [](CScriptEntity* pEntity) -> Color
        {
            return pEntity ? pEntity->GetMaterialColor() : WHITE;
        };

        g_RenderCallbacks.pfnSetEmissionColor = [](CScriptEntity* pEntity, Color color)
        {
            if (pEntity && pEntity->GetRawEntity())
            {
                if (CMaterialComponent* pMat = pEntity->GetRawEntity()->GetMaterialComponent())
                {
                    pMat->m_EmissionColor = color;
                }
            }
        };

        g_RenderCallbacks.pfnGetEmissionColor = [](CScriptEntity* pEntity) -> Color
        {
            if (pEntity && pEntity->GetRawEntity())
            {
                if (const CMaterialComponent* pMat = pEntity->GetRawEntity()->GetMaterialComponent())
                {
                    return pMat->m_EmissionColor;
                }
            }
            return Color{ 0, 0, 0, 255 };
        };

        g_RenderCallbacks.pfnSetEmissionIntensity = [](CScriptEntity* pEntity, float intensity)
        {
            if (pEntity && pEntity->GetRawEntity())
            {
                if (CMaterialComponent* pMat = pEntity->GetRawEntity()->GetMaterialComponent())
                {
                    pMat->m_EmissionIntensity = std::clamp(intensity, 0.0f, 20.0f);
                }
            }
        };

        g_RenderCallbacks.pfnGetEmissionIntensity = [](CScriptEntity* pEntity) -> float
        {
            if (pEntity && pEntity->GetRawEntity())
            {
                if (const CMaterialComponent* pMat = pEntity->GetRawEntity()->GetMaterialComponent())
                {
                    return pMat->m_EmissionIntensity;
                }
            }
            return 0.0f;
        };

        g_RenderCallbacks.pfnSetMetallic = [](CScriptEntity* pEntity, float metallic)
        {
            if (pEntity && pEntity->GetRawEntity())
            {
                if (CMaterialComponent* pMat = pEntity->GetRawEntity()->GetMaterialComponent())
                {
                    pMat->m_Metallic = std::clamp(metallic, 0.0f, 1.0f);
                }
            }
        };

        g_RenderCallbacks.pfnGetMetallic = [](CScriptEntity* pEntity) -> float
        {
            if (pEntity && pEntity->GetRawEntity())
            {
                if (const CMaterialComponent* pMat = pEntity->GetRawEntity()->GetMaterialComponent())
                {
                    return pMat->m_Metallic;
                }
            }
            return 0.0f;
        };

        g_RenderCallbacks.pfnSetRoughness = [](CScriptEntity* pEntity, float roughness)
        {
            if (pEntity && pEntity->GetRawEntity())
            {
                if (CMaterialComponent* pMat = pEntity->GetRawEntity()->GetMaterialComponent())
                {
                    pMat->m_Roughness = std::clamp(roughness, 0.04f, 1.0f);
                }
            }
        };

        g_RenderCallbacks.pfnGetRoughness = [](CScriptEntity* pEntity) -> float
        {
            if (pEntity && pEntity->GetRawEntity())
            {
                if (const CMaterialComponent* pMat = pEntity->GetRawEntity()->GetMaterialComponent())
                {
                    return pMat->m_Roughness;
                }
            }
            return 0.5f;
        };

        g_RenderCallbacks.pfnSetMaterialTexture = [](CScriptEntity* pEntity, const char* pTexturePath)
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            if (CMaterialComponent* pMat = pEntity->GetRawEntity()->GetMaterialComponent())
            {
                pMat->m_TextureName = pTexturePath ? pTexturePath : "";
                pMat->m_AlbedoTextureName = pMat->m_TextureName;
                pMat->m_TextureSource = pMat->m_TextureName.empty() ? TEXTURE_NONE : TEXTURE_EXTERNAL;
            }
        };

        g_RenderCallbacks.pfnGetMaterialTexture = [](CScriptEntity* pEntity) -> const char*
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return "";
            }
            if (const CMaterialComponent* pMat = pEntity->GetRawEntity()->GetMaterialComponent())
            {
                return pMat->m_TextureName.c_str();
            }
            return "";
        };

        g_RenderCallbacks.pfnSetMaterialUVScale = [](CScriptEntity* pEntity, Vec2 uvScale)
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            if (CMaterialComponent* pMat = pEntity->GetRawEntity()->GetMaterialComponent())
            {
                pMat->m_UvScale = uvScale;
            }
        };

        g_RenderCallbacks.pfnGetMaterialUVScale = [](CScriptEntity* pEntity) -> Vec2
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return { 1.0f, 1.0f };
            }
            if (const CMaterialComponent* pMat = pEntity->GetRawEntity()->GetMaterialComponent())
            {
                return pMat->m_UvScale;
            }
            return { 1.0f, 1.0f };
        };

        g_RenderCallbacks.pfnSetLightEnabled = [](CScriptEntity* pEntity, bool enabled)
        {
            if (pEntity)
            {
                pEntity->SetLightEnabled(enabled);
            }
        };

        g_RenderCallbacks.pfnIsLightEnabled = [](CScriptEntity* pEntity) -> bool
        {
            return pEntity ? pEntity->IsLightEnabled() : false;
        };

        g_RenderCallbacks.pfnSetLightColor = [](CScriptEntity* pEntity, Color color)
        {
            if (pEntity)
            {
                pEntity->SetLightColor(color);
            }
        };

        g_RenderCallbacks.pfnGetLightColor = [](CScriptEntity* pEntity) -> Color
        {
            return pEntity ? pEntity->GetLightColor() : WHITE;
        };

        g_RenderCallbacks.pfnSetLightIntensity = [](CScriptEntity* pEntity, float intensity)
        {
            if (pEntity)
            {
                pEntity->SetLightIntensity(intensity);
            }
        };

        g_RenderCallbacks.pfnGetLightIntensity = [](CScriptEntity* pEntity) -> float
        {
            return pEntity ? pEntity->GetLightIntensity() : 1.0f;
        };

        g_RenderCallbacks.pfnSetLightRange = [](CScriptEntity* pEntity, float range)
        {
            if (pEntity)
            {
                pEntity->SetLightRange(range);
            }
        };

        g_RenderCallbacks.pfnGetLightRange = [](CScriptEntity* pEntity) -> float
        {
            return pEntity ? pEntity->GetLightRange() : 10.0f;
        };

        g_RenderCallbacks.pfnSetLightSpotAngle = [](CScriptEntity* pEntity, float spotAngle)
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            if (CLightComponent* pLight = pEntity->GetRawEntity()->GetLightComponent())
            {
                pLight->m_Light.m_SpotAngle = spotAngle;
            }
        };

        g_RenderCallbacks.pfnGetLightSpotAngle = [](CScriptEntity* pEntity) -> float
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return 45.0f;
            }
            if (const CLightComponent* pLight = pEntity->GetRawEntity()->GetLightComponent())
            {
                return pLight->m_Light.m_SpotAngle;
            }
            return 45.0f;
        };

        g_RenderCallbacks.pfnSetLightType = [](CScriptEntity* pEntity, int lightType)
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            if (CLightComponent* pLight = pEntity->GetRawEntity()->GetLightComponent())
            {
                pLight->m_Light.m_Light.type = std::clamp(lightType, 0, 3);
            }
        };

        g_RenderCallbacks.pfnGetLightType = [](CScriptEntity* pEntity) -> int
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return 1;
            }
            if (const CLightComponent* pLight = pEntity->GetRawEntity()->GetLightComponent())
            {
                return pLight->m_Light.m_Light.type;
            }
            return 1;
        };
    }
} // quark::script
