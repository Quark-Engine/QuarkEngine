#include "Parallax.hpp"

void Parallax::OnStart()
{
    m_pCamera = CameraAPI::GetMainCamera();
    m_StartPosition = m_Entity->GetTransform().position;
    if (m_pCamera)
    {
        m_CameraStart = m_pCamera->GetWorldPosition();
    }
}

void Parallax::OnLateUpdate(float deltaTime)
{
    if (!m_pCamera)
    {
        return;
    }
    const Vec3 moved = m_pCamera->GetWorldPosition() - m_CameraStart;
    SScriptTransform transform = m_Entity->GetTransform();
    transform.position.x = m_StartPosition.x + moved.x * m_FollowX;
    transform.position.y = m_StartPosition.y + moved.y * m_FollowY;
}

REGISTER_SCRIPT(Parallax)
