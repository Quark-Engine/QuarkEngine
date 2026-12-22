#include "PlayerController.hpp"

#include <cmath>

namespace
{
    enum EDirection
    {
        DIRECTION_DOWN = 0,
        DIRECTION_SIDE = 1,
        DIRECTION_UP = 2
    };
} // anonymous

void PlayerController::OnUpdate(float deltaTime)
{
    m_MoveInput = { Input::GetAxis("Horizontal"), Input::GetAxis("Vertical") };
    const float length = std::hypot(m_MoveInput.x, m_MoveInput.y);
    if (length > 1.0f)
    {
        m_MoveInput = m_MoveInput / length;
    }
    UpdateAnimation();
}

void PlayerController::OnFixedUpdate(float fixedDeltaTime)
{
    const float speed = Input::GetActionDown("Sprint") ? m_Speed * m_SprintMultiplier : m_Speed;
    Rigidbody2D::SetVelocity(m_Entity, m_MoveInput * speed);
}

void PlayerController::UpdateAnimation()
{
    const bool isMoving = m_MoveInput.x != 0.0f || m_MoveInput.y != 0.0f;
    Animator::SetBool(m_Entity, "Moving", isMoving);
    if (!isMoving)
    {
        return;
    }
    if (std::abs(m_MoveInput.x) >= std::abs(m_MoveInput.y))
    {
        Animator::SetInteger(m_Entity, "Direction", DIRECTION_SIDE);
        SpriteRenderer::SetFlippedX(m_Entity, m_MoveInput.x < 0.0f);
    }
    else
    {
        Animator::SetInteger(m_Entity, "Direction", m_MoveInput.y > 0.0f ? DIRECTION_UP : DIRECTION_DOWN);
        SpriteRenderer::SetFlippedX(m_Entity, false);
    }
}

REGISTER_SCRIPT(PlayerController)
