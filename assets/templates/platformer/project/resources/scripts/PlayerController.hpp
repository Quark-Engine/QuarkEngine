#ifndef __PLAYERCONTROLLER_HPP__
#define __PLAYERCONTROLLER_HPP__

#include "QuarkEngine/SDK.h"

class PlayerController : public IScript
{
public:
    float m_Speed = 6.0f;
    float m_Acceleration = 60.0f;
    float m_JumpSpeed = 13.0f;
    float m_CoyoteTime = 0.1f;
    float m_JumpBufferTime = 0.1f;
    float m_FallLimit = -12.0f;

    QUARK_PROPERTIES(QUARK_FIELD(m_Speed), QUARK_FIELD(m_Acceleration), QUARK_FIELD(m_JumpSpeed),
                     QUARK_FIELD(m_CoyoteTime), QUARK_FIELD(m_JumpBufferTime), QUARK_FIELD(m_FallLimit))

    void OnStart() override;
    void OnUpdate(float deltaTime) override;
    void OnFixedUpdate(float fixedDeltaTime) override;

private:
    void Respawn();

    Vec3 m_SpawnPosition;
    float m_MoveInput = 0.0f;
    float m_GroundedTimer = 0.0f;
    float m_JumpTimer = 0.0f;
    bool m_IsJumping = false;
};

#endif // __PLAYERCONTROLLER_HPP__
