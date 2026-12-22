#ifndef __CAMERAFOLLOW_HPP__
#define __CAMERAFOLLOW_HPP__

#include "QuarkEngine/SDK.h"

class CameraFollow : public IScript
{
public:
    SEntityRef m_Target;
    Vec3 m_Offset = { 0.0f, 1.0f, 0.0f };
    Vec3 m_MinPosition = { -10.0f, -10.0f, 0.0f };
    Vec3 m_MaxPosition = { 10.0f, 10.0f, 0.0f };
    float m_SmoothTime = 0.15f;

    QUARK_PROPERTIES(QUARK_FIELD(m_Target), QUARK_FIELD(m_Offset), QUARK_FIELD(m_MinPosition),
                     QUARK_FIELD(m_MaxPosition), QUARK_FIELD(m_SmoothTime))

    void OnStart() override;
    void OnLateUpdate(float deltaTime) override;

private:
    Vec3 GetTargetPosition();

    CScriptEntity* m_pTarget = nullptr;
    Vec3 m_Velocity;
};

#endif // __CAMERAFOLLOW_HPP__
