#include "PlayerController.hpp"

#include <algorithm>
#include <cmath>

void PlayerController::OnStart()
{
    m_SpawnPosition = m_Entity->GetTransform().position;
}

void PlayerController::OnUpdate(float deltaTime)
{
    m_MoveInput = Input::GetAxis("Horizontal");
    m_JumpTimer = Input::GetActionPressed("Jump") ? m_JumpBufferTime : m_JumpTimer - deltaTime;

    if (m_MoveInput != 0.0f)
    {
        SpriteRenderer::SetFlippedX(m_Entity, m_MoveInput < 0.0f);
    }

    const Vec2 velocity = Rigidbody2D::GetVelocity(m_Entity);
    Animator::SetFloat(m_Entity, "Speed", std::abs(velocity.x));
    Animator::SetFloat(m_Entity, "VerticalSpeed", velocity.y);
    Animator::SetBool(m_Entity, "Grounded", m_GroundedTimer > 0.0f && !m_IsJumping);
}

void PlayerController::OnFixedUpdate(float fixedDeltaTime)
{
    if (m_Entity->GetTransform().position.y < m_FallLimit)
    {
        Respawn();
        return;
    }

    Vec2 velocity = Rigidbody2D::GetVelocity(m_Entity);
    const float maxChange = m_Acceleration * fixedDeltaTime;
    velocity.x += std::clamp(m_MoveInput * m_Speed - velocity.x, -maxChange, maxChange);

    m_GroundedTimer = Rigidbody2D::IsGrounded(m_Entity) ? m_CoyoteTime : m_GroundedTimer - fixedDeltaTime;
    if (velocity.y <= 0.0f)
    {
        m_IsJumping = false;
    }
    if (m_JumpTimer > 0.0f && m_GroundedTimer > 0.0f && !m_IsJumping)
    {
        velocity.y = m_JumpSpeed;
        m_JumpTimer = 0.0f;
        m_GroundedTimer = 0.0f;
        m_IsJumping = true;
    }
    else if (m_IsJumping && !Input::GetActionDown("Jump"))
    {
        velocity.y *= 0.5f;
        m_IsJumping = false;
    }
    Rigidbody2D::SetVelocity(m_Entity, velocity);
}

void PlayerController::Respawn()
{
    SScriptTransform transform = m_Entity->GetTransform();
    transform.position = m_SpawnPosition;
    Rigidbody2D::SetVelocity(m_Entity, { 0.0f, 0.0f });
}

REGISTER_SCRIPT(PlayerController)
