#include "engine/scene_upgrade.h"

#include "component.h"
#include "engine/transform.h"
#include "entity.h"
#include "lighting.h"
#include "scene.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

namespace quark
{
    namespace
    {
        constexpr const char* LIGHT_TARGET_KEY = "light_target";
        constexpr float MIN_DIRECTION_LENGTH = 0.000001f;
        constexpr float MAX_MATRIX_ERROR = 0.001f;

        nlohmann::json* FindComponentData(nlohmann::json& entity, const char* pTypeName)
        {
            const auto components = entity.find("components");
            if (components == entity.end())
            {
                return nullptr;
            }
            for (nlohmann::json& component : *components)
            {
                if (component["type"] == pTypeName && component.contains("data"))
                {
                    return &component["data"];
                }
            }
            return nullptr;
        }

        bool ReadLightTarget(const nlohmann::json& light, Vec3& target)
        {
            const auto it = light.find(LIGHT_TARGET_KEY);
            const auto fnIsNumber = [](const nlohmann::json& value)
            {
                return value.is_number();
            };
            if (it == light.end() || !it->is_array() || it->size() != 3 ||
                !std::all_of(it->begin(), it->end(), fnIsNumber))
            {
                return false;
            }
            const int type = light.value("light_type", static_cast<int>(LIGHT_TYPE_POINT));
            target = { (*it)[0].get<float>(), (*it)[1].get<float>(), (*it)[2].get<float>() };
            return type == LIGHT_TYPE_DIRECTIONAL || type == LIGHT_TYPE_SPOT;
        }

        Vec3 RotationToward(const Vec3& offset)
        {
            if (offset.length() <= MIN_DIRECTION_LENGTH)
            {
                return { -90.0f, 0.0f, 0.0f };
            }
            const Vec3 direction = offset.normalized();
            const float yaw = std::hypot(direction.x, direction.z) > MIN_DIRECTION_LENGTH
                ? std::atan2(-direction.x, -direction.z) * RAD2DEG
                : 0.0f;
            return { std::asin(std::clamp(direction.y, -1.0f, 1.0f)) * RAD2DEG, yaw, 0.0f };
        }

        bool NearlyEqual(const Mat4& left, const Mat4& right)
        {
            for (int i = 0; i < 16; ++i)
            {
                if (std::fabs(left.m[i] - right.m[i]) > MAX_MATRIX_ERROR)
                {
                    return false;
                }
            }
            return true;
        }

        CTransformComponent RotateWorldToward(const Mat4& world, const Vec3& target)
        {
            const Vec3 position = { world.m[12], world.m[13], world.m[14] };
            CTransformComponent rotated;
            rotated.m_Position = position;
            rotated.m_Rotation = RotationToward(target - position);
            rotated.m_Scale = { Vec3{ world.m[0], world.m[1], world.m[2] }.length(),
                                Vec3{ world.m[4], world.m[5], world.m[6] }.length(),
                                Vec3{ world.m[8], world.m[9], world.m[10] }.length() };
            return rotated;
        }
    } // anonymous

    void CSceneUpgrade::ConvertLightTargets(nlohmann::json& entities)
    {
        struct SLightTarget
        {
            size_t m_EntityIndex = 0;
            Vec3 m_Target;
        };
        std::vector<SLightTarget> vTargets;
        for (size_t i = 0; i < entities.size(); ++i)
        {
            nlohmann::json* pLight = FindComponentData(entities[i], "Light");
            if (!pLight)
            {
                continue;
            }
            SLightTarget light;
            light.m_EntityIndex = i;
            if (ReadLightTarget(*pLight, light.m_Target))
            {
                vTargets.push_back(light);
            }
            pLight->erase(LIGHT_TARGET_KEY);
        }
        if (vTargets.empty())
        {
            return;
        }

        CScene scene;
        scene.m_vEntities.resize(entities.size());
        for (size_t i = 0; i < entities.size(); ++i)
        {
            CEntity& entity = scene.m_vEntities[i];
            entity.m_ParentId = entities[i].value("parent_id", -1);
            if (const nlohmann::json* pData = FindComponentData(entities[i], "Transform"))
            {
                entity.GetTransformComponent()->Deserialize(*pData);
            }
        }

        std::vector<Mat4> vWorlds(entities.size());
        for (size_t i = 0; i < entities.size(); ++i)
        {
            vWorlds[i] = ComposeWorld(scene, static_cast<int>(i));
        }
        std::vector<bool> vMoved(entities.size(), false);
        for (const SLightTarget& light : vTargets)
        {
            const CTransformComponent rotated = RotateWorldToward(vWorlds[light.m_EntityIndex], light.m_Target);
            vWorlds[light.m_EntityIndex] = ComposeLocal(rotated);
            *scene.m_vEntities[light.m_EntityIndex].GetTransformComponent() = rotated;
            vMoved[light.m_EntityIndex] = true;
        }

        for (size_t i = 0; i < entities.size(); ++i)
        {
            const int parentId = scene.m_vEntities[i].m_ParentId;
            const bool hasParent =
                parentId >= 0 && parentId < static_cast<int>(entities.size()) && parentId != static_cast<int>(i);
            nlohmann::json* pData = FindComponentData(entities[i], "Transform");
            if (!pData || (!vMoved[i] && !(hasParent && vMoved[static_cast<size_t>(parentId)])))
            {
                continue;
            }
            CTransformComponent local = *scene.m_vEntities[i].GetTransformComponent();
            if (hasParent)
            {
                const Mat4& parentWorld = vWorlds[static_cast<size_t>(parentId)];
                DecomposeLocal(parentWorld, vWorlds[i], local);
                local.ClearLocalMatrixOverride();
                Mat4 inverseParent;
                if (TryInvertAffine(parentWorld, inverseParent) &&
                    !NearlyEqual(parentWorld * ComposeLocal(local), vWorlds[i]))
                {
                    local.SetLocalMatrixOverride(inverseParent * vWorlds[i]);
                }
            }
            nlohmann::json data;
            local.Serialize(data);
            *pData = std::move(data);
        }
    }
} // quark
