#ifndef __PARALLAX_HPP__
#define __PARALLAX_HPP__

#include "QuarkEngine/SDK.h"

class Parallax : public IScript
{
public:
    float m_FollowX = 0.8f;
    float m_FollowY = 1.0f;

    QUARK_PROPERTIES(QUARK_FIELD(m_FollowX), QUARK_FIELD(m_FollowY))

    void OnStart() override;
    void OnLateUpdate(float deltaTime) override;

private:
    CScriptEntity* m_pCamera = nullptr;
    Vec3 m_StartPosition;
    Vec3 m_CameraStart;
};

#endif // __PARALLAX_HPP__
