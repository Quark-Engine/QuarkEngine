#include "engine/scene_debug_draw.h"

#include <algorithm>

namespace quark
{
    bool CSceneDebugDraw::Add(const SSceneDebugShape& shape)
    {
        if (m_vShapes.size() >= MAX_SHAPES)
        {
            return false;
        }
        SSceneDebugShape stored = shape;
        stored.m_RemainingSeconds = std::max(0.0f, stored.m_RemainingSeconds);
        stored.m_Radius = std::max(0.0f, stored.m_Radius);
        stored.m_Rendered = false;
        m_vShapes.push_back(stored);
        return true;
    }

    void CSceneDebugDraw::Render()
    {
        for (SSceneDebugShape& shape : m_vShapes)
        {
            switch (shape.m_Shape)
            {
                case ESceneDebugShape::LINE:
                    DrawLine3D(shape.m_A, shape.m_B, shape.m_Color);
                    break;
                case ESceneDebugShape::WIRE_BOX:
                    DrawCubeWires(shape.m_A, shape.m_B.x, shape.m_B.y, shape.m_B.z, shape.m_Color);
                    break;
                case ESceneDebugShape::WIRE_SPHERE:
                    DrawSphereWires(shape.m_A, shape.m_Radius, 12, 12, shape.m_Color);
                    break;
            }
            shape.m_Rendered = true;
        }
    }

    void CSceneDebugDraw::Tick(float deltaTime)
    {
        const float step = std::max(0.0f, deltaTime);
        for (SSceneDebugShape& shape : m_vShapes)
        {
            shape.m_RemainingSeconds -= step;
        }
        m_vShapes.erase(std::remove_if(m_vShapes.begin(), m_vShapes.end(),
                                       [](const SSceneDebugShape& shape)
                                       {
                                           return shape.m_RemainingSeconds < -UNRENDERED_GRACE_SECONDS ||
                                               (shape.m_Rendered && shape.m_RemainingSeconds < 0.0f);
                                       }),
                        m_vShapes.end());
    }

    void CSceneDebugDraw::Clear()
    {
        m_vShapes.clear();
    }
} // quark
