#ifndef __ENGINE_SCENE_DEBUG_DRAW_H__
#define __ENGINE_SCENE_DEBUG_DRAW_H__

#include "QuarkCore/QuarkCore.hpp"

#include <cstddef>
#include <string>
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

    struct SSceneDebugText
    {
        Vec3 m_Position;
        std::string m_Text;
        int m_FontSize = 18;
        Color m_Color = WHITE;
        float m_RemainingSeconds = 0.0f;
        bool m_Rendered = false;
    };

    class CSceneDebugDraw
    {
    public:
        static constexpr size_t MAX_SHAPES = 32768;
        static constexpr size_t MAX_TEXTS = 1024;
        static constexpr float UNRENDERED_GRACE_SECONDS = 1.0f;

        bool Add(const SSceneDebugShape& shape);
        bool AddText(SSceneDebugText text);
        void Render();
        void RenderTexts(const Camera3D& camera, int targetWidth, int targetHeight);
        void Tick(float deltaTime);
        void Clear();

        size_t GetCount() const
        {
            return m_vShapes.size() + m_vTexts.size();
        }

    private:
        std::vector<SSceneDebugShape> m_vShapes;
        std::vector<SSceneDebugText> m_vTexts;
    };
} // quark

#endif // __ENGINE_SCENE_DEBUG_DRAW_H__
