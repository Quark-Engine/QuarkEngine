#include "component.h"

#include "engine/animation_assets.h"
#include "engine/animation_bindings.h"
#include "engine/animator.h"
#include "engine/json_fields.h"
#include "entity.h"
#include "scene.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace
{
    void WriteSprite(CScene& scene, int entityIndex, const std::string& sprite, int index)
    {
        if (entityIndex < 0 || entityIndex >= static_cast<int>(scene.m_vEntities.size()))
        {
            return;
        }
        CSpriteRendererComponent* pRenderer =
            scene.m_vEntities[static_cast<size_t>(entityIndex)].Get<CSpriteRendererComponent>();
        if (!pRenderer)
        {
            return;
        }
        if (!sprite.empty() && pRenderer->m_Sprite != sprite)
        {
            pRenderer->m_Sprite = sprite;
        }
        pRenderer->m_SpriteIndex = std::max(0, index);
    }
} // anonymous

const quark::SAnimatorController* CAnimatorComponent::GetController() const
{
    if (!m_ControllerPath.empty())
    {
        return quark::CAnimationAssets::Get().GetController(m_ControllerPath);
    }
    return m_HasEmbeddedController ? &m_EmbeddedController : nullptr;
}

const quark::FAnimationClipResolver& CAnimatorComponent::GetResolver()
{
    static const quark::FAnimationClipResolver s_fnResolve = [](const std::string& motion)
    {
        return quark::CAnimationAssets::Get().GetClip(motion);
    };
    return s_fnResolve;
}

void CAnimatorComponent::Update(float deltaTime, std::vector<quark::SAnimatorFiredEvent>* pvEvents)
{
    const quark::SAnimatorController* pController = GetController();
    if (!pController)
    {
        return;
    }
    const float speed = std::isfinite(m_Speed) ? std::clamp(m_Speed, 0.0f, quark::animator::MAX_SPEED) : 1.0f;
    quark::animator::Advance(*pController, m_Runtime, deltaTime * speed, GetResolver(), pvEvents);
}

void CAnimatorComponent::Bind(const CScene& scene, int entityIndex)
{
    const quark::SAnimatorController* pController = GetController();
    const std::uint64_t generation = quark::CAnimationAssets::Get().GetGeneration();
    if (pController == m_pBoundController && generation == m_BoundGeneration)
    {
        return;
    }
    if (m_pBoundController && pController != m_pBoundController)
    {
        m_Runtime = {};
    }
    m_pBoundController = pController;
    m_BoundGeneration = generation;
    std::vector<quark::SAnimatorBinding> vBindings;
    bool animatesSprite = false;
    if (pController)
    {
        quark::animator::CollectBindings(*pController, GetResolver(), vBindings, animatesSprite);
    }
    std::vector<float> vDefaults(vBindings.size(), 0.0f);
    std::vector<bool> vHasDefaults(vBindings.size(), false);
    for (size_t i = 0; i < vBindings.size(); ++i)
    {
        const auto it = std::find(m_vBindings.begin(), m_vBindings.end(), vBindings[i]);
        if (it != m_vBindings.end() && m_vHasDefaults[static_cast<size_t>(it - m_vBindings.begin())])
        {
            vDefaults[i] = m_vDefaults[static_cast<size_t>(it - m_vBindings.begin())];
            vHasDefaults[i] = true;
            continue;
        }
        const int target = quark::animation_bindings::ResolvePath(scene, entityIndex, vBindings[i].m_Path);
        float value = 0.0f;
        if (quark::animation_bindings::Read(scene, target, vBindings[i].m_Property, value))
        {
            vDefaults[i] = value;
            vHasDefaults[i] = true;
        }
    }
    m_vBindings = std::move(vBindings);
    m_vDefaults = std::move(vDefaults);
    m_vHasDefaults = std::move(vHasDefaults);
    m_AnimatesSprite = animatesSprite;
    if (m_AnimatesSprite && !m_HasDefaultSprite && entityIndex >= 0 &&
        entityIndex < static_cast<int>(scene.m_vEntities.size()))
    {
        if (const CSpriteRendererComponent* pRenderer =
                scene.m_vEntities[static_cast<size_t>(entityIndex)].Get<CSpriteRendererComponent>())
        {
            m_DefaultSprite = pRenderer->m_Sprite;
            m_DefaultSpriteIndex = pRenderer->m_SpriteIndex;
            m_HasDefaultSprite = true;
        }
    }
}

void CAnimatorComponent::Apply(CScene& scene, int entityIndex)
{
    Bind(scene, entityIndex);
    const quark::SAnimatorController* pController = GetController();
    if (!pController || !m_Runtime.m_Started)
    {
        return;
    }
    quark::SAnimatorPose pose;
    quark::animator::EvaluatePose(*pController, m_Runtime, GetResolver(), pose);
    if (pose.m_HasSprite)
    {
        const int target = quark::animation_bindings::ResolvePath(scene, entityIndex, pose.m_SpritePath);
        const bool useDefaultSheet = pose.m_Sprite.empty() && target == entityIndex && m_HasDefaultSprite;
        WriteSprite(scene, target, useDefaultSheet ? m_DefaultSprite : pose.m_Sprite, pose.m_SpriteIndex);
    }
    else if (m_AnimatesSprite && pose.m_WriteDefaults && m_HasDefaultSprite)
    {
        WriteSprite(scene, entityIndex, m_DefaultSprite, m_DefaultSpriteIndex);
    }
    std::vector<bool> vWritten(m_vBindings.size(), false);
    for (const quark::SAnimatorPoseValue& value : pose.m_vValues)
    {
        const int target = quark::animation_bindings::ResolvePath(scene, entityIndex, value.m_Path);
        quark::animation_bindings::Write(scene, target, value.m_Property, value.m_Value);
        const auto it = std::find(m_vBindings.begin(), m_vBindings.end(),
                                  quark::SAnimatorBinding{ value.m_Path, value.m_Property });
        if (it != m_vBindings.end())
        {
            vWritten[static_cast<size_t>(it - m_vBindings.begin())] = true;
        }
    }
    if (!pose.m_WriteDefaults)
    {
        return;
    }
    for (size_t i = 0; i < m_vBindings.size(); ++i)
    {
        if (!vWritten[i] && m_vHasDefaults[i])
        {
            const int target = quark::animation_bindings::ResolvePath(scene, entityIndex, m_vBindings[i].m_Path);
            quark::animation_bindings::Write(scene, target, m_vBindings[i].m_Property, m_vDefaults[i]);
        }
    }
}

void CAnimatorComponent::RestoreDefaults(CScene& scene, int entityIndex)
{
    for (size_t i = 0; i < m_vBindings.size(); ++i)
    {
        if (m_vHasDefaults[i])
        {
            const int target = quark::animation_bindings::ResolvePath(scene, entityIndex, m_vBindings[i].m_Path);
            quark::animation_bindings::Write(scene, target, m_vBindings[i].m_Property, m_vDefaults[i]);
        }
    }
    if (m_HasDefaultSprite)
    {
        WriteSprite(scene, entityIndex, m_DefaultSprite, m_DefaultSpriteIndex);
    }
    ResetRuntime();
}

void CAnimatorComponent::ResetRuntime()
{
    m_Runtime = {};
    m_pBoundController = nullptr;
    m_BoundGeneration = 0;
    m_vBindings.clear();
    m_vDefaults.clear();
    m_vHasDefaults.clear();
    m_AnimatesSprite = false;
    m_HasDefaultSprite = false;
    m_DefaultSprite.clear();
    m_DefaultSpriteIndex = 0;
}

void CAnimatorComponent::Serialize(nlohmann::json& json) const
{
    json["controller"] = m_ControllerPath;
    json["update_mode"] = static_cast<int>(m_UpdateMode);
    json["culling_mode"] = static_cast<int>(m_CullingMode);
    json["speed"] = m_Speed;
    if (m_HasEmbeddedController)
    {
        json["embedded_controller"] = quark::animator::ToJson(m_EmbeddedController);
    }
}

void CAnimatorComponent::Deserialize(const nlohmann::json& json)
{
    m_ControllerPath.clear();
    m_HasEmbeddedController = false;
    m_EmbeddedController = {};
    if (quark::animator::IsLegacyJson(json))
    {
        m_EmbeddedController = quark::animator::FromJson(json);
        m_HasEmbeddedController = true;
    }
    else if (const auto it = json.find("embedded_controller"); it != json.end() && it->is_object())
    {
        m_EmbeddedController = quark::animator::FromJson(*it);
        m_HasEmbeddedController = true;
    }
    quark::json_fields::Read(json, "controller", m_ControllerPath);
    quark::json_fields::ReadEnum(json, "update_mode", EAnimatorUpdateMode::UNSCALED_TIME, m_UpdateMode);
    quark::json_fields::ReadEnum(json, "culling_mode", EAnimatorCullingMode::CULL_COMPLETELY, m_CullingMode);
    quark::json_fields::Read(json, "speed", m_Speed);
    m_Speed = std::isfinite(m_Speed) ? std::clamp(m_Speed, 0.0f, quark::animator::MAX_SPEED) : 1.0f;
    ResetRuntime();
}
