#include "component.h"

#include "engine/json_fields.h"

#include <algorithm>

namespace
{
    constexpr float MAX_VALUE = 1000000.0f;
    constexpr float MIN_MASS = 0.0001f;
    constexpr float MIN_SIZE = 0.0001f;
    constexpr float MAX_BOUNCINESS = 1.0f;
} // anonymous

void CRigidbody2DComponent::WakeUp()
{
    m_IsSleeping = false;
    m_SleepTimer = 0.0f;
}

void CRigidbody2DComponent::AddForce(const Vec2& force)
{
    if (IsDynamic())
    {
        WakeUp();
        m_AccumulatedForce = m_AccumulatedForce + force;
    }
}

void CRigidbody2DComponent::AddImpulse(const Vec2& impulse)
{
    if (IsDynamic())
    {
        WakeUp();
        m_Velocity = m_Velocity + impulse * GetInverseMass();
    }
}

void CRigidbody2DComponent::AddTorque(float torque)
{
    if (IsDynamic())
    {
        WakeUp();
        m_AccumulatedTorque += torque;
    }
}

void CRigidbody2DComponent::AddAngularImpulse(float impulse)
{
    if (IsDynamic())
    {
        WakeUp();
        m_AngularImpulse += impulse;
    }
}

void CRigidbody2DComponent::SetVelocity(const Vec2& velocity)
{
    WakeUp();
    m_Velocity = velocity;
}

void CRigidbody2DComponent::SetAngularVelocity(float angularVelocity)
{
    WakeUp();
    m_AngularVelocity = angularVelocity;
}

void CRigidbody2DComponent::MovePosition(const Vec2& position)
{
    WakeUp();
    m_MoveTarget = position;
    m_HasMoveTarget = true;
}

void CRigidbody2DComponent::MoveRotation(float angle)
{
    WakeUp();
    m_RotationTarget = angle;
    m_HasRotationTarget = true;
}

void CRigidbody2DComponent::ResetRuntimeState()
{
    m_Velocity = { 0.0f, 0.0f };
    m_AngularVelocity = 0.0f;
    m_AccumulatedForce = { 0.0f, 0.0f };
    m_AccumulatedTorque = 0.0f;
    m_AngularImpulse = 0.0f;
    m_HasMoveTarget = false;
    m_HasRotationTarget = false;
    m_IsGrounded = false;
    m_HasInterpolationState = false;
    WakeUp();
}

void CRigidbody2DComponent::Serialize(nlohmann::json& json) const
{
    json["body_type"] = static_cast<int>(m_BodyType);
    json["mass"] = m_Mass;
    json["linear_drag"] = m_LinearDrag;
    json["angular_drag"] = m_AngularDrag;
    json["gravity_scale"] = m_GravityScale;
    json["collision_detection"] = static_cast<int>(m_CollisionDetection);
    json["interpolate"] = static_cast<int>(m_Interpolate);
    json["freeze_position_x"] = m_FreezePositionX;
    json["freeze_position_y"] = m_FreezePositionY;
    json["freeze_rotation"] = m_FreezeRotation;
}

void CRigidbody2DComponent::Deserialize(const nlohmann::json& json)
{
    using namespace quark::json_fields;
    ReadEnum(json, "body_type", ERigidbody2DType::STATIC, m_BodyType);
    Read(json, "mass", m_Mass);
    Read(json, "linear_drag", m_LinearDrag);
    Read(json, "angular_drag", m_AngularDrag);
    Read(json, "gravity_scale", m_GravityScale);
    ReadEnum(json, "collision_detection", ECollisionDetectionMode2D::CONTINUOUS, m_CollisionDetection);
    ReadEnum(json, "interpolate", ERigidbodyInterpolate::EXTRAPOLATE, m_Interpolate);
    Read(json, "freeze_position_x", m_FreezePositionX);
    Read(json, "freeze_position_y", m_FreezePositionY);
    Read(json, "freeze_rotation", m_FreezeRotation);
    m_Mass = std::clamp(m_Mass, MIN_MASS, MAX_VALUE);
    m_LinearDrag = std::clamp(m_LinearDrag, 0.0f, MAX_VALUE);
    m_AngularDrag = std::clamp(m_AngularDrag, 0.0f, MAX_VALUE);
    m_GravityScale = std::clamp(m_GravityScale, -MAX_VALUE, MAX_VALUE);
}

void CCollider2DComponent::Serialize(nlohmann::json& json) const
{
    json["is_trigger"] = m_IsTrigger;
    json["offset"] = { m_Offset.x, m_Offset.y };
    json["friction"] = m_Friction;
    json["bounciness"] = m_Bounciness;
}

void CCollider2DComponent::Deserialize(const nlohmann::json& json)
{
    using namespace quark::json_fields;
    Read(json, "is_trigger", m_IsTrigger);
    Read(json, "offset", m_Offset);
    Read(json, "friction", m_Friction);
    Read(json, "bounciness", m_Bounciness);
    m_Friction = std::clamp(m_Friction, 0.0f, MAX_VALUE);
    m_Bounciness = std::clamp(m_Bounciness, 0.0f, MAX_BOUNCINESS);
}

void CBoxCollider2DComponent::Serialize(nlohmann::json& json) const
{
    CCollider2DComponent::Serialize(json);
    json["size"] = { m_Size.x, m_Size.y };
}

void CBoxCollider2DComponent::Deserialize(const nlohmann::json& json)
{
    CCollider2DComponent::Deserialize(json);
    quark::json_fields::Read(json, "size", m_Size);
    m_Size = { std::clamp(m_Size.x, MIN_SIZE, MAX_VALUE), std::clamp(m_Size.y, MIN_SIZE, MAX_VALUE) };
}

void CCircleCollider2DComponent::Serialize(nlohmann::json& json) const
{
    CCollider2DComponent::Serialize(json);
    json["radius"] = m_Radius;
}

void CCircleCollider2DComponent::Deserialize(const nlohmann::json& json)
{
    CCollider2DComponent::Deserialize(json);
    quark::json_fields::Read(json, "radius", m_Radius);
    m_Radius = std::clamp(m_Radius, MIN_SIZE, MAX_VALUE);
}
