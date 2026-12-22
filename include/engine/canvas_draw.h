#ifndef __CANVAS_DRAW_H__
#define __CANVAS_DRAW_H__

#include "QuarkCore/QuarkCore.hpp"
#include "component.h"
#include "entity.h"

#include <array>
#include <string>
#include <vector>

namespace quark::ui
{
    struct SImageDrawDesc
    {
        EUiImageType m_ImageType = EUiImageType::SIMPLE;
        bool m_PreserveAspect = false;
        std::array<float, 4> m_aBorder = {};
        bool m_FillCenter = true;
        float m_PixelsPerUnitMultiplier = 1.0f;
        EUiFillMethod m_FillMethod = EUiFillMethod::HORIZONTAL;
        int m_FillOrigin = 0;
        bool m_FillClockwise = true;
        float m_FillAmount = 1.0f;
    };

    struct SEffectPass
    {
        Vec2 m_Offset = { 0.0f, 0.0f };
        Color m_Color = { 0, 0, 0, 255 };
    };

    void DrawCanvasRect(const Mat4& transform, const Rectangle& rect, float canvasHeight, float originX, float originY,
                        Color color, bool rounded = false, float roundness = 0.0f, bool pixelPerfect = false);
    void DrawCanvasRectOutline(const Mat4& transform, const Rectangle& rect, float canvasHeight, float originX,
                               float originY, float thickness, Color color, bool rounded = false,
                               bool pixelPerfect = false);
    void DrawCanvasTexture(const Mat4& transform, const Rectangle& rect, float canvasHeight, float originX,
                           float originY, const Texture2D& texture, Color tint, const SImageDrawDesc& desc,
                           bool pixelPerfect);
    bool EnsureUiTexture(Texture2D& runtimeTexture, bool& textureLoaded, std::string& loadedTexturePath,
                         const std::string& texturePath);
    void CollectEffectPasses(const CEntity& entity, const Color& graphicColor, std::vector<SEffectPass>& vOutPasses);
    Mat4 OffsetTextPassInScreenPixels(const Mat4& transform, const Vec2& offset);
} // quark::ui

#endif // __CANVAS_DRAW_H__
