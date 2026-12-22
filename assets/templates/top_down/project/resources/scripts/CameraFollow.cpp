#include "CameraFollow.hpp"

#include <algorithm>

void CameraFollow::OnStart()
{
    m_pTarget = Scene::FindEntityById(m_Target.m_EntityId);
    if (m_pTarget)
    {
        SScriptTransform transform = m_Entity->GetTransform();
        transform.position = GetTargetPosition();
    }
}

void CameraFollow::OnLateUpdate(float deltaTime)
{
    if (!m_pTarget)
    {
        return;
    }
    SScriptTransform transform = m_Entity->GetTransform();
    transform.position = Math::SmoothDamp(transform.position, GetTargetPosition(), m_Velocity, m_SmoothTime, deltaTime);
}

Vec3 CameraFollow::GetTargetPosition()
{
    const Vec3 position = m_pTarget->GetWorldPosition() + m_Offset;
    return { std::clamp(position.x, m_MinPosition.x, m_MaxPosition.x),
             std::clamp(position.y, m_MinPosition.y, m_MaxPosition.y), m_Entity->GetTransform().position.z };
}

REGISTER_SCRIPT(CameraFollow)
