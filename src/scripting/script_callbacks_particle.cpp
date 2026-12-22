#include "scripting/script_callbacks.h"

#include "component.h"
#include "engine/particle_emitter.h"
#include "engine/particle_settings.h"
#include "engine/particle_system.h"
#include "engine/transform.h"
#include "entity.h"
#include "QuarkEngine/SDK.h"
#include "scene.h"
#include "scripting/script_callback_utils.h"
#include "scripting/script_engine.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>

namespace quark::script
{
    namespace
    {
        CParticleSystemComponent* FindParticleSystem(CScriptEntity* pEntity)
        {
            return FindScriptComponent<CParticleSystemComponent>(pEntity);
        }

        quark::CParticleEmitter* FindParticleEmitter(CScriptEntity* pEntity)
        {
            CParticleSystemComponent* pParticles = FindParticleSystem(pEntity);
            return pParticles && pParticles->m_Enabled ? &quark::CParticleSystem::Get().Awake(*pParticles) : nullptr;
        }

        bool IsSameOrDescendant(const CScene& scene, int entityIndex, int ancestorIndex)
        {
            constexpr int MAX_DEPTH = 64;
            const int entityCount = static_cast<int>(scene.m_vEntities.size());
            int current = entityIndex;
            for (int depth = 0; depth < MAX_DEPTH && current >= 0 && current < entityCount; ++depth)
            {
                if (current == ancestorIndex)
                {
                    return true;
                }
                current = scene.m_vEntities[static_cast<size_t>(current)].m_ParentId;
            }
            return false;
        }

        template <typename TAction>
        void ForEachParticleSystem(CScriptEntity* pEntity, bool withChildren, const TAction& action)
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            const int rootIndex = pScene && pRaw ? quark::IndexOfEntity(*pScene, *pRaw) : -1;
            if (rootIndex < 0)
            {
                return;
            }
            for (int i = 0; i < static_cast<int>(pScene->m_vEntities.size()); ++i)
            {
                CParticleSystemComponent* pParticles =
                    pScene->m_vEntities[static_cast<size_t>(i)].Get<CParticleSystemComponent>();
                if (pParticles && pParticles->m_Enabled &&
                    (i == rootIndex || (withChildren && IsSameOrDescendant(*pScene, i, rootIndex))))
                {
                    action(*pParticles, quark::CParticleSystem::Get().Awake(*pParticles));
                }
            }
        }

        void SetParticleProperty(quark::SParticleSettings& settings, quark::script::EParticleSystemProperty property,
                                 float value)
        {
            using quark::script::EParticleSystemProperty;
            quark::SParticleMainModule& main = settings.m_Main;
            const float bounded = std::clamp(value, -quark::particles::VALUE_LIMIT, quark::particles::VALUE_LIMIT);
            switch (property)
            {
                case EParticleSystemProperty::DURATION:
                    main.m_Duration = bounded;
                    break;
                case EParticleSystemProperty::LOOP:
                    main.m_Loop = bounded != 0.0f;
                    break;
                case EParticleSystemProperty::START_DELAY:
                    main.m_StartDelay.SetConstant(bounded);
                    break;
                case EParticleSystemProperty::START_LIFETIME:
                    main.m_StartLifetime.SetConstant(bounded);
                    break;
                case EParticleSystemProperty::START_SPEED:
                    main.m_StartSpeed.SetConstant(bounded);
                    break;
                case EParticleSystemProperty::START_SIZE:
                    main.m_StartSize.SetConstant(bounded);
                    break;
                case EParticleSystemProperty::START_ROTATION:
                    main.m_StartRotation.SetConstant(bounded);
                    break;
                case EParticleSystemProperty::GRAVITY_MODIFIER:
                    main.m_GravityModifier = bounded;
                    break;
                case EParticleSystemProperty::SIMULATION_SPEED:
                    main.m_SimulationSpeed = bounded;
                    break;
                case EParticleSystemProperty::MAX_PARTICLES:
                    main.m_MaxParticles = static_cast<int>(bounded);
                    break;
                case EParticleSystemProperty::PLAY_ON_AWAKE:
                    main.m_PlayOnAwake = bounded != 0.0f;
                    break;
                case EParticleSystemProperty::EMISSION_ENABLED:
                    settings.m_Emission.m_Enabled = bounded != 0.0f;
                    break;
                case EParticleSystemProperty::RATE_OVER_TIME:
                    settings.m_Emission.m_RateOverTime = bounded;
                    break;
                case EParticleSystemProperty::RATE_OVER_DISTANCE:
                    settings.m_Emission.m_RateOverDistance = bounded;
                    break;
                case EParticleSystemProperty::SHAPE_RADIUS:
                    settings.m_Shape.m_Radius = bounded;
                    break;
                case EParticleSystemProperty::SHAPE_ANGLE:
                    settings.m_Shape.m_Angle = bounded;
                    break;
            }
            quark::particles::Sanitize(settings);
        }

        float GetParticleProperty(const quark::SParticleSettings& settings,
                                  quark::script::EParticleSystemProperty property)
        {
            using quark::script::EParticleSystemProperty;
            const quark::SParticleMainModule& main = settings.m_Main;
            switch (property)
            {
                case EParticleSystemProperty::DURATION:
                    return main.m_Duration;
                case EParticleSystemProperty::LOOP:
                    return main.m_Loop ? 1.0f : 0.0f;
                case EParticleSystemProperty::START_DELAY:
                    return main.m_StartDelay.m_Min;
                case EParticleSystemProperty::START_LIFETIME:
                    return main.m_StartLifetime.m_Min;
                case EParticleSystemProperty::START_SPEED:
                    return main.m_StartSpeed.m_Min;
                case EParticleSystemProperty::START_SIZE:
                    return main.m_StartSize.m_Min;
                case EParticleSystemProperty::START_ROTATION:
                    return main.m_StartRotation.m_Min;
                case EParticleSystemProperty::GRAVITY_MODIFIER:
                    return main.m_GravityModifier;
                case EParticleSystemProperty::SIMULATION_SPEED:
                    return main.m_SimulationSpeed;
                case EParticleSystemProperty::MAX_PARTICLES:
                    return static_cast<float>(main.m_MaxParticles);
                case EParticleSystemProperty::PLAY_ON_AWAKE:
                    return main.m_PlayOnAwake ? 1.0f : 0.0f;
                case EParticleSystemProperty::EMISSION_ENABLED:
                    return settings.m_Emission.m_Enabled ? 1.0f : 0.0f;
                case EParticleSystemProperty::RATE_OVER_TIME:
                    return settings.m_Emission.m_RateOverTime;
                case EParticleSystemProperty::RATE_OVER_DISTANCE:
                    return settings.m_Emission.m_RateOverDistance;
                case EParticleSystemProperty::SHAPE_RADIUS:
                    return settings.m_Shape.m_Radius;
                case EParticleSystemProperty::SHAPE_ANGLE:
                    return settings.m_Shape.m_Angle;
            }
            return 0.0f;
        }

        quark::SParticleCurve ToEngineCurve(const SParticleCurveKey* pKeys, int count, bool smooth)
        {
            quark::SParticleCurve curve;
            curve.m_Smooth = smooth;
            float maxValue = 1.0f;
            for (int i = 0; i < count; ++i)
            {
                maxValue = std::isfinite(pKeys[i].m_Value) ? std::max(maxValue, pKeys[i].m_Value) : maxValue;
            }
            for (int i = 0; i < count; ++i)
            {
                curve.m_vKeys.push_back({ pKeys[i].m_Time, pKeys[i].m_Value / maxValue });
            }
            curve.m_Multiplier = maxValue;
            return curve;
        }
    } // anonymous

    void RegisterParticleCallbacks()
    {
        g_SceneCallbacks.pfnParticlePlay = [](CScriptEntity* pEntity, bool withChildren)
        {
            ForEachParticleSystem(pEntity, withChildren,
                                  [](CParticleSystemComponent& particles, quark::CParticleEmitter& emitter)
                                  {
                                      emitter.Play(particles.m_Settings);
                                  });
        };

        g_SceneCallbacks.pfnParticleStop = [](CScriptEntity* pEntity, bool withChildren, bool clear)
        {
            ForEachParticleSystem(pEntity, withChildren,
                                  [clear](CParticleSystemComponent&, quark::CParticleEmitter& emitter)
                                  {
                                      emitter.Stop(clear);
                                  });
        };

        g_SceneCallbacks.pfnParticlePause = [](CScriptEntity* pEntity, bool withChildren)
        {
            ForEachParticleSystem(pEntity, withChildren,
                                  [](CParticleSystemComponent&, quark::CParticleEmitter& emitter)
                                  {
                                      emitter.Pause();
                                  });
        };

        g_SceneCallbacks.pfnParticleClear = [](CScriptEntity* pEntity, bool withChildren)
        {
            ForEachParticleSystem(pEntity, withChildren,
                                  [](CParticleSystemComponent&, quark::CParticleEmitter& emitter)
                                  {
                                      emitter.Clear();
                                  });
        };

        g_SceneCallbacks.pfnParticleEmit = [](CScriptEntity* pEntity, int count)
        {
            const CScene* pScene = CScriptEngine::Get().GetActiveScene();
            quark::CParticleEmitter* pEmitter = FindParticleEmitter(pEntity);
            if (pScene && pEmitter)
            {
                pEmitter->Emit(FindParticleSystem(pEntity)->m_Settings,
                               quark::ComposeWorld(*pScene, *pEntity->GetRawEntity()), count);
            }
        };

        g_SceneCallbacks.pfnParticleGetState = [](CScriptEntity* pEntity) -> int
        {
            const quark::CParticleEmitter* pEmitter = FindParticleEmitter(pEntity);
            if (!pEmitter)
            {
                return 0;
            }
            return (pEmitter->IsPlaying() ? quark::script::PARTICLE_STATE_PLAYING : 0) |
                (pEmitter->IsPaused() ? quark::script::PARTICLE_STATE_PAUSED : 0) |
                (pEmitter->IsEmitting() ? quark::script::PARTICLE_STATE_EMITTING : 0) |
                (pEmitter->IsAlive() ? quark::script::PARTICLE_STATE_ALIVE : 0);
        };

        g_SceneCallbacks.pfnParticleGetCount = [](CScriptEntity* pEntity) -> int
        {
            const quark::CParticleEmitter* pEmitter = FindParticleEmitter(pEntity);
            return pEmitter ? static_cast<int>(pEmitter->GetParticles().size()) : 0;
        };

        g_SceneCallbacks.pfnParticleGetTime = [](CScriptEntity* pEntity) -> float
        {
            const quark::CParticleEmitter* pEmitter = FindParticleEmitter(pEntity);
            return pEmitter ? pEmitter->GetTime() : 0.0f;
        };

        g_SceneCallbacks.pfnParticleSetProperty = [](CScriptEntity* pEntity, int property, float value)
        {
            if (CParticleSystemComponent* pParticles = FindParticleSystem(pEntity); pParticles && std::isfinite(value))
            {
                SetParticleProperty(pParticles->m_Settings,
                                    static_cast<quark::script::EParticleSystemProperty>(property), value);
            }
        };

        g_SceneCallbacks.pfnParticleGetProperty = [](CScriptEntity* pEntity, int property) -> float
        {
            const CParticleSystemComponent* pParticles = FindParticleSystem(pEntity);
            return pParticles ? GetParticleProperty(pParticles->m_Settings,
                                                    static_cast<quark::script::EParticleSystemProperty>(property))
                              : 0.0f;
        };

        g_SceneCallbacks.pfnParticleSetStartColor = [](CScriptEntity* pEntity, Color color)
        {
            if (CParticleSystemComponent* pParticles = FindParticleSystem(pEntity))
            {
                pParticles->m_Settings.m_Main.m_StartColor = { color, color, false };
            }
        };

        g_SceneCallbacks.pfnParticleGetStartColor = [](CScriptEntity* pEntity) -> Color
        {
            const CParticleSystemComponent* pParticles = FindParticleSystem(pEntity);
            return pParticles ? pParticles->m_Settings.m_Main.m_StartColor.m_Min : WHITE;
        };

        g_SceneCallbacks.pfnParticleSetTexture = [](CScriptEntity* pEntity, const char* pTexture)
        {
            if (CParticleSystemComponent* pParticles = FindParticleSystem(pEntity); pParticles && pTexture)
            {
                pParticles->m_Settings.m_Renderer.m_Texture = pTexture;
            }
        };

        g_SceneCallbacks.pfnParticleSetCurve =
            [](CScriptEntity* pEntity, int curve, const SParticleCurveKey* pKeys, int count, bool smooth)
        {
            CParticleSystemComponent* pParticles = FindParticleSystem(pEntity);
            if (!pParticles || count < 0 || (count > 0 && !pKeys))
            {
                return;
            }
            quark::SParticleSettings& settings = pParticles->m_Settings;
            const quark::SParticleCurve engineCurve = ToEngineCurve(pKeys, count, smooth);
            switch (static_cast<EParticleSystemCurve>(curve))
            {
                case EParticleSystemCurve::SIZE_OVER_LIFETIME:
                    settings.m_SizeOverLifetime.m_Enabled = count > 0;
                    settings.m_SizeOverLifetime.m_Curve = engineCurve;
                    break;
                case EParticleSystemCurve::SPEED_OVER_LIFETIME:
                    settings.m_Velocity.m_Enabled = settings.m_Velocity.m_Enabled || count > 0;
                    settings.m_Velocity.m_SpeedModifier = engineCurve;
                    break;
            }
            quark::particles::Sanitize(settings);
        };

        g_SceneCallbacks.pfnParticleSetGradient = [](CScriptEntity* pEntity, const SParticleColorKey* pKeys, int count)
        {
            CParticleSystemComponent* pParticles = FindParticleSystem(pEntity);
            if (!pParticles || count < 0 || (count > 0 && !pKeys))
            {
                return;
            }
            quark::SParticleColorModule& color = pParticles->m_Settings.m_ColorOverLifetime;
            color.m_Enabled = count > 0;
            color.m_vKeys.clear();
            for (int i = 0; i < count; ++i)
            {
                color.m_vKeys.push_back({ pKeys[i].m_Time, pKeys[i].m_Color });
            }
            quark::particles::Sanitize(pParticles->m_Settings);
        };
    }
} // quark::script
