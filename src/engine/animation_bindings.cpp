#include "engine/animation_bindings.h"

#include "component.h"
#include "engine/light_2d_geometry.h"
#include "entity.h"
#include "scene.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace quark::animation_bindings
{
    namespace
    {
        constexpr float COLOR_SCALE = 255.0f;
        constexpr float MAX_ORDER = 32767.0f;

        const CEntity* EntityAt(const CScene& scene, int entityIndex)
        {
            return entityIndex >= 0 && entityIndex < static_cast<int>(scene.m_vEntities.size())
                ? &scene.m_vEntities[static_cast<size_t>(entityIndex)]
                : nullptr;
        }

        CEntity* EntityAt(CScene& scene, int entityIndex)
        {
            return entityIndex >= 0 && entityIndex < static_cast<int>(scene.m_vEntities.size())
                ? &scene.m_vEntities[static_cast<size_t>(entityIndex)]
                : nullptr;
        }

        float* VectorComponent(Vec3& vector, int axis)
        {
            switch (axis)
            {
                case 0:
                    return &vector.x;
                case 1:
                    return &vector.y;
                default:
                    return &vector.z;
            }
        }

        unsigned char* ColorComponent(Color& color, int channel)
        {
            switch (channel)
            {
                case 0:
                    return &color.r;
                case 1:
                    return &color.g;
                case 2:
                    return &color.b;
                default:
                    return &color.a;
            }
        }

        bool IsTransformProperty(EAnimationProperty property)
        {
            return property >= EAnimationProperty::POSITION_X && property <= EAnimationProperty::SCALE_Z;
        }

        int PropertyOffset(EAnimationProperty property, EAnimationProperty first)
        {
            return static_cast<int>(property) - static_cast<int>(first);
        }

        bool ReadLight(const CEntity& entity, EAnimationProperty property, float& outValue)
        {
            const CLight2DComponent* pLight = entity.Get<CLight2DComponent>();
            if (!pLight)
            {
                return false;
            }
            Color color = pLight->m_Color;
            switch (property)
            {
                case EAnimationProperty::LIGHT_2D_INTENSITY:
                    outValue = pLight->m_Intensity;
                    return true;
                case EAnimationProperty::LIGHT_2D_OUTER_RADIUS:
                    outValue = pLight->m_OuterRadius;
                    return true;
                case EAnimationProperty::LIGHT_2D_ENABLED:
                    outValue = pLight->m_Enabled ? 1.0f : 0.0f;
                    return true;
                default:
                    outValue = static_cast<float>(*ColorComponent(
                                   color, PropertyOffset(property, EAnimationProperty::LIGHT_2D_COLOR_R))) /
                        COLOR_SCALE;
                    return true;
            }
        }

        bool WriteLight(CEntity& entity, EAnimationProperty property, float value)
        {
            CLight2DComponent* pLight = entity.Get<CLight2DComponent>();
            if (!pLight)
            {
                return false;
            }
            switch (property)
            {
                case EAnimationProperty::LIGHT_2D_INTENSITY:
                    pLight->m_Intensity = std::clamp(value, 0.0f, lights_2d::MAX_INTENSITY);
                    return true;
                case EAnimationProperty::LIGHT_2D_OUTER_RADIUS:
                    pLight->m_OuterRadius = std::clamp(value, lights_2d::MIN_RADIUS, lights_2d::MAX_RADIUS);
                    return true;
                case EAnimationProperty::LIGHT_2D_ENABLED:
                    pLight->m_Enabled = value >= 0.5f;
                    return true;
                default:
                    *ColorComponent(pLight->m_Color, PropertyOffset(property, EAnimationProperty::LIGHT_2D_COLOR_R)) =
                        static_cast<unsigned char>(std::lround(std::clamp(value, 0.0f, 1.0f) * COLOR_SCALE));
                    return true;
            }
        }
    } // anonymous

    int ResolvePath(const CScene& scene, int rootIndex, const std::string& path)
    {
        if (!EntityAt(scene, rootIndex))
        {
            return -1;
        }
        int current = rootIndex;
        size_t start = 0;
        while (start < path.size())
        {
            const size_t end = std::min(path.find('/', start), path.size());
            const std::string name = path.substr(start, end - start);
            start = end + 1;
            if (name.empty())
            {
                continue;
            }
            int found = -1;
            for (const int child : scene.GetChildrenIndices(current))
            {
                if (scene.m_vEntities[static_cast<size_t>(child)].m_Name == name)
                {
                    found = child;
                    break;
                }
            }
            if (found < 0)
            {
                return -1;
            }
            current = found;
        }
        return current;
    }

    bool MakePath(const CScene& scene, int rootIndex, int targetIndex, std::string& outPath)
    {
        std::vector<std::string> vNames;
        int current = targetIndex;
        while (const CEntity* pEntity = EntityAt(scene, current))
        {
            if (current == rootIndex)
            {
                outPath.clear();
                for (auto it = vNames.rbegin(); it != vNames.rend(); ++it)
                {
                    outPath += outPath.empty() ? *it : "/" + *it;
                }
                return true;
            }
            vNames.push_back(pEntity->m_Name);
            current = scene.FindEntityIndexById(pEntity->m_ParentId);
        }
        return false;
    }

    bool HasProperty(const CScene& scene, int entityIndex, EAnimationProperty property)
    {
        float value = 0.0f;
        return Read(scene, entityIndex, property, value);
    }

    bool Read(const CScene& scene, int entityIndex, EAnimationProperty property, float& outValue)
    {
        const CEntity* pEntity = EntityAt(scene, entityIndex);
        if (!pEntity)
        {
            return false;
        }
        if (IsTransformProperty(property))
        {
            const CTransformComponent* pTransform = pEntity->GetTransformComponent();
            if (!pTransform)
            {
                return false;
            }
            Vec3 position = pTransform->m_Position;
            Vec3 rotation = pTransform->m_Rotation;
            Vec3 scale = pTransform->m_Scale;
            if (property <= EAnimationProperty::POSITION_Z)
            {
                outValue = *VectorComponent(position, PropertyOffset(property, EAnimationProperty::POSITION_X));
            }
            else if (property <= EAnimationProperty::ROTATION_Z)
            {
                outValue = *VectorComponent(rotation, PropertyOffset(property, EAnimationProperty::ROTATION_X));
            }
            else
            {
                outValue = *VectorComponent(scale, PropertyOffset(property, EAnimationProperty::SCALE_X));
            }
            return true;
        }
        if (property >= EAnimationProperty::LIGHT_2D_INTENSITY)
        {
            return ReadLight(*pEntity, property, outValue);
        }
        const CSpriteRendererComponent* pRenderer = pEntity->Get<CSpriteRendererComponent>();
        if (!pRenderer)
        {
            return false;
        }
        switch (property)
        {
            case EAnimationProperty::SPRITE_COLOR_R:
            case EAnimationProperty::SPRITE_COLOR_G:
            case EAnimationProperty::SPRITE_COLOR_B:
            case EAnimationProperty::SPRITE_COLOR_A:
            {
                Color color = pRenderer->m_Color;
                outValue = static_cast<float>(
                               *ColorComponent(color, PropertyOffset(property, EAnimationProperty::SPRITE_COLOR_R))) /
                    COLOR_SCALE;
                return true;
            }
            case EAnimationProperty::SPRITE_FLIP_X:
                outValue = pRenderer->m_FlipX ? 1.0f : 0.0f;
                return true;
            case EAnimationProperty::SPRITE_FLIP_Y:
                outValue = pRenderer->m_FlipY ? 1.0f : 0.0f;
                return true;
            case EAnimationProperty::SPRITE_ENABLED:
                outValue = pRenderer->m_Enabled ? 1.0f : 0.0f;
                return true;
            case EAnimationProperty::SPRITE_ORDER_IN_LAYER:
                outValue = static_cast<float>(pRenderer->m_OrderInLayer);
                return true;
            default:
                return false;
        }
    }

    bool Write(CScene& scene, int entityIndex, EAnimationProperty property, float value)
    {
        CEntity* pEntity = EntityAt(scene, entityIndex);
        if (!pEntity || !std::isfinite(value))
        {
            return false;
        }
        if (IsTransformProperty(property))
        {
            CTransformComponent* pTransform = pEntity->GetTransformComponent();
            if (!pTransform)
            {
                return false;
            }
            float* pTarget = nullptr;
            if (property <= EAnimationProperty::POSITION_Z)
            {
                pTarget =
                    VectorComponent(pTransform->m_Position, PropertyOffset(property, EAnimationProperty::POSITION_X));
            }
            else if (property <= EAnimationProperty::ROTATION_Z)
            {
                pTarget =
                    VectorComponent(pTransform->m_Rotation, PropertyOffset(property, EAnimationProperty::ROTATION_X));
            }
            else
            {
                pTarget = VectorComponent(pTransform->m_Scale, PropertyOffset(property, EAnimationProperty::SCALE_X));
            }
            if (*pTarget != value)
            {
                *pTarget = value;
                scene.BumpTransformRevision();
            }
            return true;
        }
        if (property >= EAnimationProperty::LIGHT_2D_INTENSITY)
        {
            return WriteLight(*pEntity, property, value);
        }
        CSpriteRendererComponent* pRenderer = pEntity->Get<CSpriteRendererComponent>();
        if (!pRenderer)
        {
            return false;
        }
        switch (property)
        {
            case EAnimationProperty::SPRITE_COLOR_R:
            case EAnimationProperty::SPRITE_COLOR_G:
            case EAnimationProperty::SPRITE_COLOR_B:
            case EAnimationProperty::SPRITE_COLOR_A:
                *ColorComponent(pRenderer->m_Color, PropertyOffset(property, EAnimationProperty::SPRITE_COLOR_R)) =
                    static_cast<unsigned char>(std::lround(std::clamp(value, 0.0f, 1.0f) * COLOR_SCALE));
                return true;
            case EAnimationProperty::SPRITE_FLIP_X:
                pRenderer->m_FlipX = value >= 0.5f;
                return true;
            case EAnimationProperty::SPRITE_FLIP_Y:
                pRenderer->m_FlipY = value >= 0.5f;
                return true;
            case EAnimationProperty::SPRITE_ENABLED:
                pRenderer->m_Enabled = value >= 0.5f;
                return true;
            case EAnimationProperty::SPRITE_ORDER_IN_LAYER:
                pRenderer->m_OrderInLayer = static_cast<int>(std::lround(std::clamp(value, -MAX_ORDER, MAX_ORDER)));
                return true;
            default:
                return false;
        }
    }

    std::vector<EAnimationProperty> ListProperties(const CScene& scene, int entityIndex)
    {
        std::vector<EAnimationProperty> vProperties;
        for (int i = 0; i < static_cast<int>(EAnimationProperty::COUNT); ++i)
        {
            const EAnimationProperty property = static_cast<EAnimationProperty>(i);
            if (HasProperty(scene, entityIndex, property))
            {
                vProperties.push_back(property);
            }
        }
        return vProperties;
    }
} // quark::animation_bindings
