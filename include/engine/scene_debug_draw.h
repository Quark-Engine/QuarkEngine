#ifndef __ENGINE_SCENE_DEBUG_DRAW_H__
#define __ENGINE_SCENE_DEBUG_DRAW_H__

#include "QuarkCore/QuarkCore.hpp"

#include <cstddef>
#include <vector>

namespace quark
{
    enum class ESceneDebugShape
    {
        LINE,
        WIRE_BOX,
        WIRE_SPHERE,
    };

    struct SSceneDebugShape
    {
        ESceneDebugShape m_Shape = ESceneDebugShape::LINE;
        Vec3 m_A;
        Vec3 m_B;
        float m_Radius = 0.0f;
        Color m_Color = WHITE;
        float m_RemainingSeconds = 0.0f;
        bool m_Rendered = false;
    };

    class CSceneDebugDraw
    {
    public:
        static constexpr size_t MAX_SHAPES = 8192;
        static constexpr float UNRENDERED_GRACE_SECONDS = 1.0f;

        bool Add(const SSceneDebugShape& shape);
        void Render();
        void Tick(float deltaTime);
        void Clear();

        size_t GetCount() const
        {
            return m_vShapes.size();
        }

    private:
        std::vector<SSceneDebugShape> m_vShapes;
    };
} // quark

#endif // __ENGINE_SCENE_DEBUG_DRAW_H__
