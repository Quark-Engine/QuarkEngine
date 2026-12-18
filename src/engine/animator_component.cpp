#include "component.h"

#include "engine/animator.h"
#include "engine/json_fields.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace
{
    constexpr float MAX_ANIMATOR_SPEED = 100.0f;
} // anonymous

void CAnimatorComponent::Update(float deltaTime)
{
    const float speed = std::isfinite(m_Speed) ? std::clamp(m_Speed, 0.0f, MAX_ANIMATOR_SPEED) : 1.0f;
    quark::animator::Advance(m_Controller, m_Runtime, deltaTime * speed);
}

bool CAnimatorComponent::GetFrame(const CSpriteRendererComponent& renderer, const std::string*& pSprite,
                                  int& spriteIndex) const
{
    const quark::SAnimationClip* pClip = quark::animator::GetCurrentClip(m_Controller, m_Runtime);
    if (!pClip)
    {
        return false;
    }
    pSprite = pClip->m_Sprite.empty() ? &renderer.m_Sprite : &pClip->m_Sprite;
    spriteIndex = quark::animator::GetFrame(*pClip, m_Runtime.m_Time);
    return true;
}

void CAnimatorComponent::ApplyTo(CSpriteRendererComponent& renderer) const
{
    const std::string* pSprite = nullptr;
    int spriteIndex = 0;
    if (GetFrame(renderer, pSprite, spriteIndex))
    {
        if (pSprite != &renderer.m_Sprite)
        {
            renderer.m_Sprite = *pSprite;
        }
        renderer.m_SpriteIndex = spriteIndex;
    }
}

void CAnimatorComponent::Serialize(nlohmann::json& json) const
{
    json.update(quark::animator::ToJson(m_Controller));
    json["speed"] = m_Speed;
}

void CAnimatorComponent::Deserialize(const nlohmann::json& json)
{
    m_Controller = quark::animator::FromJson(json);
    quark::json_fields::Read(json, "speed", m_Speed);
    m_Speed = std::clamp(m_Speed, 0.0f, MAX_ANIMATOR_SPEED);
    m_Runtime = {};
}
