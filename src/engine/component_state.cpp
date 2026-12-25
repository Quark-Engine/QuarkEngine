#include "engine/component_state.h"

#include "component.h"
#include "engine/json_fields.h"
#include "entity.h"
#include "nlohmann/json.hpp"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>

namespace quark::component_state
{
    void Save(const CEntity& entity, nlohmann::json& outState)
    {
        if (const CRigidbodyComponent* pBody = entity.GetRigidbodyComponent())
        {
            const Vec3& velocity = pBody->m_Velocity;
            const Vec3& angularVelocity = pBody->m_AngularVelocity;
            outState["rigidbody"] = { { "velocity", { velocity.x, velocity.y, velocity.z } },
                                      { "angular_velocity",
                                        { angularVelocity.x, angularVelocity.y, angularVelocity.z } } };
        }
        if (const CRigidbody2DComponent* pBody = entity.Get<CRigidbody2DComponent>())
        {
            outState["rigidbody_2d"] = { { "velocity", { pBody->m_Velocity.x, pBody->m_Velocity.y } },
                                         { "angular_velocity", pBody->m_AngularVelocity } };
        }
        if (const CAnimatorComponent* pAnimator = entity.Get<CAnimatorComponent>())
        {
            nlohmann::json animator = nlohmann::json::object();
            pAnimator->SaveState(animator);
            outState["animator"] = std::move(animator);
        }
    }

    void Load(CEntity& entity, const nlohmann::json& state)
    {
        using namespace quark::json_fields;
        CRigidbodyComponent* pBody = entity.GetRigidbodyComponent();
        if (const auto it = state.find("rigidbody"); pBody && it != state.end() && it->is_object())
        {
            pBody->ResetRuntimeState();
            Read(*it, "velocity", pBody->m_Velocity);
            Read(*it, "angular_velocity", pBody->m_AngularVelocity);
        }
        CRigidbody2DComponent* pBody2D = entity.Get<CRigidbody2DComponent>();
        if (const auto it = state.find("rigidbody_2d"); pBody2D && it != state.end() && it->is_object())
        {
            pBody2D->ResetRuntimeState();
            Read(*it, "velocity", pBody2D->m_Velocity);
            Read(*it, "angular_velocity", pBody2D->m_AngularVelocity);
        }
        CAnimatorComponent* pAnimator = entity.Get<CAnimatorComponent>();
        if (const auto it = state.find("animator"); pAnimator && it != state.end() && it->is_object())
        {
            pAnimator->LoadState(*it);
        }
    }

    bool RestoreComponents(CEntity& entity, const nlohmann::json& components)
    {
        bool isModelChanged = false;
        for (const nlohmann::json& saved : components)
        {
            const std::string typeName = saved["type"];
            const auto it = std::find_if(entity.GetComponents()->GetAllComponents().begin(),
                                         entity.GetComponents()->GetAllComponents().end(),
                                         [&typeName](const std::shared_ptr<IComponent>& pComponent)
                                         {
                                             return pComponent->GetTypeName() == typeName;
                                         });
            if (it == entity.GetComponents()->GetAllComponents().end())
            {
                continue;
            }
            IComponent& component = **it;
            component.m_Enabled = saved.value("enabled", true);
            nlohmann::json current;
            component.Serialize(current);
            const auto data = saved.find("data");
            if (component.GetType() == COMPONENT_SCRIPT || data == saved.end() || *data == current)
            {
                continue;
            }
            component.Deserialize(*data);
            isModelChanged |= component.GetType() == COMPONENT_MESH || component.GetType() == COMPONENT_MATERIAL;
        }
        return isModelChanged;
    }
} // quark::component_state
