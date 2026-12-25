#include "scripting/script_callbacks.h"

#include "component.h"
#include "engine/sorting_layers.h"
#include "entity.h"
#include "QuarkEngine/SDK.h"
#include "scripting/script_callback_utils.h"

#include <algorithm>
#include <cmath>

namespace quark::script
{
    namespace
    {
        float* FindValue(CLight2DComponent& light, ELight2DProperty property)
        {
            switch (property)
            {
                case ELight2DProperty::INTENSITY:
                    return &light.m_Intensity;
                case ELight2DProperty::INNER_RADIUS:
                    return &light.m_InnerRadius;
                case ELight2DProperty::OUTER_RADIUS:
                    return &light.m_OuterRadius;
                case ELight2DProperty::INNER_ANGLE:
                    return &light.m_InnerAngle;
                case ELight2DProperty::OUTER_ANGLE:
                    return &light.m_OuterAngle;
                case ELight2DProperty::FALLOFF:
                    return &light.m_Falloff;
                case ELight2DProperty::SHADOW_STRENGTH:
                    return &light.m_ShadowStrength;
                case ELight2DProperty::SHADOW_SOFTNESS:
                    return &light.m_ShadowSoftness;
                case ELight2DProperty::SHADOW_LENGTH:
                    return &light.m_ShadowLength;
                default:
                    return nullptr;
            }
        }

        const SSortingLayer* FindLayer(const char* pName)
        {
            const SSortingLayerSettings& settings = CSortingLayers::Get().GetSettings();
            const int layer = pName ? settings.FindLayer(pName) : -1;
            return layer >= 0 ? &settings.m_vLayers[static_cast<size_t>(layer)] : nullptr;
        }
    } // anonymous

    void RegisterLight2DCallbacks()
    {
        g_SceneCallbacks.pfnLight2DSetProperty = [](CScriptEntity* pEntity, int property, float value)
        {
            CLight2DComponent* pLight = FindScriptComponent<CLight2DComponent>(pEntity);
            if (!pLight || !std::isfinite(value))
            {
                return;
            }
            const ELight2DProperty target = static_cast<ELight2DProperty>(property);
            if (float* pValue = FindValue(*pLight, target))
            {
                *pValue = value;
                pLight->ClampSettings();
            }
            else if (target == ELight2DProperty::KIND)
            {
                pLight->m_Type = static_cast<ELight2DType>(
                    std::clamp(static_cast<int>(value), 0, static_cast<int>(ELight2DType::DIRECTIONAL)));
            }
            else if (target == ELight2DProperty::CASTS_SHADOWS)
            {
                pLight->m_CastsShadows = value != 0.0f;
            }
            else if (target == ELight2DProperty::ENABLED)
            {
                pLight->m_Enabled = value != 0.0f;
            }
        };

        g_SceneCallbacks.pfnLight2DGetProperty = [](CScriptEntity* pEntity, int property) -> float
        {
            CLight2DComponent* pLight = FindScriptComponent<CLight2DComponent>(pEntity);
            if (!pLight)
            {
                return 0.0f;
            }
            const ELight2DProperty source = static_cast<ELight2DProperty>(property);
            if (const float* pValue = FindValue(*pLight, source))
            {
                return *pValue;
            }
            switch (source)
            {
                case ELight2DProperty::KIND:
                    return static_cast<float>(pLight->m_Type);
                case ELight2DProperty::CASTS_SHADOWS:
                    return pLight->m_CastsShadows ? 1.0f : 0.0f;
                case ELight2DProperty::ENABLED:
                    return pLight->m_Enabled ? 1.0f : 0.0f;
                default:
                    return 0.0f;
            }
        };

        g_SceneCallbacks.pfnLight2DSetColor = [](CScriptEntity* pEntity, Color color)
        {
            if (CLight2DComponent* pLight = FindScriptComponent<CLight2DComponent>(pEntity))
            {
                pLight->m_Color = color;
            }
        };

        g_SceneCallbacks.pfnLight2DGetColor = [](CScriptEntity* pEntity) -> Color
        {
            const CLight2DComponent* pLight = FindScriptComponent<CLight2DComponent>(pEntity);
            return pLight ? pLight->m_Color : WHITE;
        };

        g_SceneCallbacks.pfnLight2DSetLayer = [](CScriptEntity* pEntity, const char* pLayer, bool affected)
        {
            CLight2DComponent* pLight = FindScriptComponent<CLight2DComponent>(pEntity);
            if (!pLight)
            {
                return;
            }
            if (!pLayer)
            {
                pLight->m_AffectsAllLayers = affected;
                pLight->m_vLayerIds.clear();
            }
            else if (const SSortingLayer* pSortingLayer = FindLayer(pLayer))
            {
                pLight->SetLayerAffected(pSortingLayer->m_Id, affected);
            }
        };

        g_SceneCallbacks.pfnLight2DGetLayer = [](CScriptEntity* pEntity, const char* pLayer)
        {
            const CLight2DComponent* pLight = FindScriptComponent<CLight2DComponent>(pEntity);
            const SSortingLayer* pSortingLayer = FindLayer(pLayer);
            return pLight && pSortingLayer && pLight->AffectsLayer(pSortingLayer->m_Id);
        };

        g_SceneCallbacks.pfnShadowCaster2DSet = [](CScriptEntity* pEntity, bool enabled, bool selfShadows)
        {
            if (CShadowCaster2DComponent* pCaster = FindScriptComponent<CShadowCaster2DComponent>(pEntity))
            {
                pCaster->m_Enabled = enabled;
                pCaster->m_SelfShadows = selfShadows;
            }
        };

        g_SceneCallbacks.pfnShadowCaster2DGet = [](CScriptEntity* pEntity, bool* pOutEnabled, bool* pOutSelfShadows)
        {
            const CShadowCaster2DComponent* pCaster = FindScriptComponent<CShadowCaster2DComponent>(pEntity);
            if (!pCaster || !pOutEnabled || !pOutSelfShadows)
            {
                return false;
            }
            *pOutEnabled = pCaster->m_Enabled;
            *pOutSelfShadows = pCaster->m_SelfShadows;
            return true;
        };
    }
} // quark::script
