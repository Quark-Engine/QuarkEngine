#ifndef __CANVAS_TEXT_H__
#define __CANVAS_TEXT_H__

#include "QuarkCore/QuarkCore.hpp"
#include "component.h"
#include "engine/bitmap_font.h"
#include "engine/ui_text.h"

#include <string>
#include <vector>

namespace quark::ui
{
    struct STextDrawContext
    {
        const quark::CBitmapFont* m_pBitmapFont = nullptr;
        CInputFieldComponent* m_pInputField = nullptr;
        double m_Time = 0.0;
        float m_Opacity = 1.0f;
        Rectangle m_Clip = {};
        bool m_HasClip = false;
        bool m_PixelPerfect = false;
    };

    std::vector<std::string> LayoutBitmapTextLines(const quark::CBitmapFont& font, const CTextComponent& text,
                                                   float scale, float boxWidth);
    STextBlock MakeTextBlock(const CTextComponent& text, const Vec2& scale, const Rectangle& box);
    void ConfigureInputBlock(STextBlock& block, const CInputFieldComponent& field);
    void DrawCanvasText(const CTextComponent& text, const STextDrawContext& context, const Mat4& transform,
                        const Rectangle& rect, float canvasHeight, float originX, float originY, Color color);
} // quark::ui

#endif // __CANVAS_TEXT_H__
