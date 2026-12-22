#include "engine/scene_debug_draw.h"

#include <algorithm>
#include <sstream>
#include <utility>

namespace quark
{
    namespace
    {
        constexpr int MIN_FONT_SIZE = 6;
        constexpr int MAX_FONT_SIZE = 200;

        template <typename TItem> void TickItems(std::vector<TItem>& vItems, float step)
        {
            for (TItem& item : vItems)
            {
                item.m_RemainingSeconds -= step;
            }
            std::erase_if(vItems,
                          [](const TItem& item)
                          {
                              return item.m_RemainingSeconds < -CSceneDebugDraw::UNRENDERED_GRACE_SECONDS ||
                                  (item.m_Rendered && item.m_RemainingSeconds < 0.0f);
                          });
        }
    } // anonymous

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

    bool CSceneDebugDraw::AddText(SSceneDebugText text)
    {
        if (m_vTexts.size() >= MAX_TEXTS || text.m_Text.empty())
        {
            return false;
        }
        text.m_RemainingSeconds = std::max(0.0f, text.m_RemainingSeconds);
        text.m_FontSize = std::clamp(text.m_FontSize, MIN_FONT_SIZE, MAX_FONT_SIZE);
        text.m_Rendered = false;
        m_vTexts.push_back(std::move(text));
        return true;
    }

    void CSceneDebugDraw::RenderTexts(const Camera3D& camera, int targetWidth, int targetHeight)
    {
        const Vec3 forward = (camera.target - camera.position).normalized();
        for (SSceneDebugText& text : m_vTexts)
        {
            text.m_Rendered = true;
            if ((text.m_Position - camera.position).dot(forward) <= 0.0f)
            {
                continue;
            }
            const Vec2 screen = GetWorldToScreenEx(text.m_Position, camera, targetWidth, targetHeight);
            std::istringstream lines(text.m_Text);
            std::string line;
            const int lineCount = 1 + static_cast<int>(std::count(text.m_Text.begin(), text.m_Text.end(), '\n'));
            int y = static_cast<int>(screen.y) - lineCount * text.m_FontSize / 2;
            while (std::getline(lines, line))
            {
                const int x = static_cast<int>(screen.x) - MeasureText(line.c_str(), text.m_FontSize) / 2;
                DrawText(line.c_str(), x + 1, y + 1, text.m_FontSize, Color{ 0, 0, 0, text.m_Color.a });
                DrawText(line.c_str(), x, y, text.m_FontSize, text.m_Color);
                y += text.m_FontSize;
            }
        }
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
        TickItems(m_vShapes, step);
        TickItems(m_vTexts, step);
    }

    void CSceneDebugDraw::Clear()
    {
        m_vShapes.clear();
        m_vTexts.clear();
    }
} // quark
