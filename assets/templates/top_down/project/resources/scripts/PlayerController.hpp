#ifndef __PLAYERCONTROLLER_HPP__
#define __PLAYERCONTROLLER_HPP__

#include "QuarkEngine/SDK.h"

class PlayerController : public IScript
{
public:
    float m_Speed = 4.0f;
    float m_SprintMultiplier = 1.6f;

    QUARK_PROPERTIES(QUARK_FIELD(m_Speed), QUARK_FIELD(m_SprintMultiplier))

    void OnUpdate(float deltaTime) override;
    void OnFixedUpdate(float fixedDeltaTime) override;

private:
    void UpdateAnimation();

    Vec2 m_MoveInput = { 0.0f, 0.0f };
};

#endif // __PLAYERCONTROLLER_HPP__
