#include "engine/canvas_text.h"

#include "component.h"
#include "engine/bitmap_font.h"
#include "engine/canvas_geometry.h"
#include "engine/ui_clip.h"
#include "engine/ui_text.h"
#include "engine/ui_text_editor.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <sstream>
#include <string>
#include <vector>

namespace quark::ui
{
    namespace
    {
        constexpr float MIN_TEXT_BOX_SIZE = 16.0f;

        void DrawBitmapCanvasText(const quark::CBitmapFont& font, const CTextComponent& text, const Mat4& transform,
                                  const Rectangle& rect, float canvasHeight, float originX, float originY, Color color,
                                  float opacity, const Rectangle& clipRect, bool hasClip, bool pixelPerfect)
        {
            if (font.GetLineHeight() <= 0.0f || !IsCanvasAxisAligned(transform))
            {
                return;
            }
            Vec2 topLeft =
                TransformCanvasPointToScreen(transform, { 0.0f, rect.height }, canvasHeight, originX, originY);
            if (pixelPerfect)
            {
                topLeft.x = std::round(topLeft.x);
                topLeft.y = std::round(topLeft.y);
            }
            const float boxWidth = rect.width * transform.m[0];
            const float boxHeight = rect.height * transform.m[5];
            const float scale = (text.m_FontSize / font.GetLineHeight()) * transform.m[5];
            const float lineAdvance = font.GetLineHeight() * scale * text.m_LineSpacing;
            std::vector<std::string> vLines = LayoutBitmapTextLines(font, text, scale, boxWidth);
            if (text.m_VerticalOverflow == EUiTextOverflow::TRUNCATE)
            {
                size_t visibleLines = 0;
                while (visibleLines < vLines.size() && (visibleLines + 1) * lineAdvance <= boxHeight + 0.001f)
                {
                    ++visibleLines;
                }
                vLines.resize(visibleLines);
            }
            if (vLines.empty())
            {
                return;
            }

            const float blockHeight =
                lineAdvance * static_cast<float>(vLines.size() - 1) + font.GetLineHeight() * scale;
            float top = topLeft.y;
            if (text.m_VerticalAlignment == EUiTextVerticalAlignment::MIDDLE)
            {
                top += (boxHeight - blockHeight) * 0.5f;
            }
            else if (text.m_VerticalAlignment == EUiTextVerticalAlignment::BOTTOM)
            {
                top += boxHeight - blockHeight;
            }
            color.a =
                static_cast<unsigned char>(std::lround(static_cast<float>(color.a) * std::clamp(opacity, 0.0f, 1.0f)));
            if (hasClip)
            {
                quark::ui::CUiClip::Get().BeginRect(clipRect);
            }
            for (size_t lineIndex = 0; lineIndex < vLines.size(); ++lineIndex)
            {
                const std::string& line = vLines[lineIndex];
                float x = topLeft.x;
                if (text.m_HorizontalAlignment == EUiTextAlignment::CENTER)
                {
                    x = (topLeft.x + boxWidth * 0.5f) - font.MeasureLine(line, scale) * 0.5f;
                }
                else if (text.m_HorizontalAlignment == EUiTextAlignment::RIGHT)
                {
                    x = topLeft.x + boxWidth - font.MeasureLine(line, scale);
                }
                font.DrawLine(line, { x, top + static_cast<float>(lineIndex) * lineAdvance }, scale, color);
            }
            if (hasClip)
            {
                EndScissorMode();
            }
        }

        float ScrollTowards(float scroll, float start, float size, float available)
        {
            return std::max(0.0f,
                            std::clamp(scroll, start + size - available, std::max(start, start + size - available)));
        }

        STextSelection UpdateInputView(CInputFieldComponent& field, const STextBlock& block, float scale, double now)
        {
            STextSelection selection;
            const float safeScale = std::max(0.001f, scale);
            const CUiTextEditor editor(field);
            selection.m_Caret = CUiTextEditor::ToDisplayPosition(field, field.m_CaretPosition);
            selection.m_Start = CUiTextEditor::ToDisplayPosition(field, editor.GetSelectionStart());
            selection.m_End = CUiTextEditor::ToDisplayPosition(field, editor.GetSelectionEnd());
            const double phase =
                std::fmod(now - field.m_CaretChangeTime, 1.0 / std::max(0.01f, field.m_CaretBlinkRate));
            selection.m_CaretVisible = !field.m_ReadOnly && selection.m_Start == selection.m_End &&
                (field.m_CaretBlinkRate <= 0.0f || phase * field.m_CaretBlinkRate < 0.5);
            selection.m_CaretWidth = static_cast<float>(field.m_CaretWidth) * safeScale;
            selection.m_CaretColor = field.m_CustomCaretColor ? field.m_CaretColor : block.m_Color;
            selection.m_SelectionColor = field.m_SelectionColor;

            const STextLayout layout = LayoutTextBlock(block);
            const Vec2 caret = GetCaretPosition(block, layout, selection.m_Caret);
            const Vec2 local = { (caret.x - block.m_Box.x) / safeScale, (caret.y - block.m_Box.y) / safeScale };
            const float lineHeight = block.m_FontSize / safeScale;
            const float width = block.m_Box.width / safeScale;
            const float height = block.m_Box.height / safeScale;
            const float maxScrollX = std::max(0.0f, layout.m_Size.x / safeScale + field.m_CaretWidth - width);
            field.m_Scroll.x = layout.m_Size.x > block.m_Box.width - selection.m_CaretWidth
                ? std::min(maxScrollX,
                           ScrollTowards(field.m_Scroll.x, local.x, static_cast<float>(field.m_CaretWidth), width))
                : 0.0f;
            field.m_Scroll.y = field.IsMultiLine() && layout.m_Size.y > block.m_Box.height
                ? ScrollTowards(field.m_Scroll.y, local.y, lineHeight, height)
                : 0.0f;
            selection.m_Scroll = { field.m_Scroll.x * safeScale, field.m_Scroll.y * safeScale };
            return selection;
        }

        void DrawPreparedText(STextBlock& block, const STextDrawContext& context, float scale)
        {
            if (!context.m_pInputField)
            {
                DrawTextBlock(block);
                return;
            }
            ConfigureInputBlock(block, *context.m_pInputField);
            if (!context.m_pInputField->m_IsFocused)
            {
                DrawTextBlock(block);
                return;
            }
            STextSelection selection = UpdateInputView(*context.m_pInputField, block, scale, context.m_Time);
            const auto fade = [&context](Color color)
            {
                color.a = static_cast<unsigned char>(std::lround(static_cast<float>(color.a) * context.m_Opacity));
                return color;
            };
            selection.m_CaretColor = fade(selection.m_CaretColor);
            selection.m_SelectionColor = fade(selection.m_SelectionColor);
            DrawTextBlock(block, &selection);
        }
    } // anonymous

    std::vector<std::string> LayoutBitmapTextLines(const quark::CBitmapFont& font, const CTextComponent& text,
                                                   float scale, float boxWidth)
    {
        std::vector<std::string> vLines;
        std::string paragraph;
        std::istringstream paragraphs(text.GetDisplayText());
        while (std::getline(paragraphs, paragraph))
        {
            if (!paragraph.empty() && paragraph.back() == '\r')
            {
                paragraph.pop_back();
            }
            if (text.m_HorizontalOverflow != EUiTextOverflow::WRAP || boxWidth <= 0.0f)
            {
                vLines.push_back(paragraph);
                continue;
            }
            std::istringstream words(paragraph);
            std::string word;
            std::string line;
            while (words >> word)
            {
                const std::string candidate = line.empty() ? word : line + " " + word;
                if (!line.empty() && font.MeasureLine(candidate, scale) > boxWidth)
                {
                    vLines.push_back(line);
                    line = word;
                }
                else
                {
                    line = candidate;
                }
            }
            vLines.push_back(line);
        }
        return vLines;
    }

    STextBlock MakeTextBlock(const CTextComponent& text, const Vec2& scale, const Rectangle& box)
    {
        STextBlock block;
        block.m_Text = text.GetDisplayText();
        block.m_Font = text.m_Font;
        block.m_Material = text.m_Material;
        block.m_FontStyle = text.m_FontStyle;
        block.m_HorizontalAlignment = text.m_HorizontalAlignment;
        block.m_VerticalAlignment = text.m_VerticalAlignment;
        block.m_HorizontalOverflow = text.m_HorizontalOverflow;
        block.m_VerticalOverflow = text.m_VerticalOverflow;
        block.m_FontSize = std::max(1.0f, text.m_FontSize) * scale.y;
        block.m_LineSpacing = text.m_LineSpacing;
        block.m_CharacterSpacing = text.m_CharacterSpacing * scale.x;
        block.m_RichText = text.m_RichText;
        block.m_BestFit = text.m_BestFit;
        block.m_BestFitMinSize = static_cast<float>(text.m_BestFitMinSize) * scale.y;
        block.m_BestFitMaxSize = static_cast<float>(text.m_BestFitMaxSize) * scale.y;
        block.m_Color = text.m_Color;
        block.m_Box = { box.x, box.y, std::max(MIN_TEXT_BOX_SIZE, box.width), std::max(MIN_TEXT_BOX_SIZE, box.height) };
        return block;
    }

    void ConfigureInputBlock(STextBlock& block, const CInputFieldComponent& field)
    {
        block.m_Text = CUiTextEditor::GetDisplayText(field);
        block.m_RichText = false;
        block.m_BestFit = false;
        block.m_Editable = true;
        block.m_HorizontalOverflow = field.IsMultiLine() ? EUiTextOverflow::WRAP : EUiTextOverflow::TRUNCATE;
        block.m_VerticalOverflow = EUiTextOverflow::TRUNCATE;
        const Vec2 size = MeasureTextBlock(block, field.IsMultiLine() ? block.m_Box.width : 0.0f);
        if (size.x > block.m_Box.width)
        {
            block.m_HorizontalAlignment = EUiTextAlignment::LEFT;
        }
        if (size.y > block.m_Box.height && field.IsMultiLine())
        {
            block.m_VerticalAlignment = EUiTextVerticalAlignment::TOP;
        }
    }

    void DrawCanvasText(const CTextComponent& text, const STextDrawContext& context, const Mat4& transform,
                        const Rectangle& rect, float canvasHeight, float originX, float originY, Color color)
    {
        if (context.m_pBitmapFont && !context.m_pInputField)
        {
            DrawBitmapCanvasText(*context.m_pBitmapFont, text, transform, rect, canvasHeight, originX, originY, color,
                                 context.m_Opacity, context.m_Clip, context.m_HasClip, context.m_PixelPerfect);
            return;
        }

        if (!IsCanvasAxisAligned(transform))
        {
            const float area = std::fabs(transform.m[0] * transform.m[5] - transform.m[1] * transform.m[4]);
            if (area <= 1e-6f)
            {
                return;
            }
            const float layoutScale = std::sqrt(area);
            STextBlock block = MakeTextBlock(text, { layoutScale, layoutScale },
                                             { 0.0f, 0.0f, rect.width * layoutScale, rect.height * layoutScale });
            block.m_pBitmapFont = context.m_pBitmapFont;
            block.m_Color = color;
            block.m_Opacity = context.m_Opacity;
            block.m_ClipToBox = false;
            Rectangle clip = context.m_Clip;
            if (context.m_pInputField)
            {
                const Rectangle bounds =
                    TransformCanvasRectToScreenBounds(transform, rect, canvasHeight, originX, originY);
                clip = context.m_HasClip ? IntersectRectangles(clip, bounds) : bounds;
            }

            const Mat4 screenFromCanvas =
                Mat4::translation(originX, originY + canvasHeight, 0.0f) * Mat4::scale(1.0f, -1.0f, 1.0f);
            const Mat4 canvasFromLayout =
                Mat4::translation(0.0f, rect.height, 0.0f) * Mat4::scale(1.0f / layoutScale, -1.0f / layoutScale, 1.0f);
            const bool clipped = context.m_HasClip || context.m_pInputField;
            BeginTransform2D(screenFromCanvas * transform * canvasFromLayout);
            if (clipped)
            {
                CUiClip::Get().BeginRect(clip);
            }
            DrawPreparedText(block, context, layoutScale);
            if (clipped)
            {
                EndScissorMode();
            }
            EndTransform2D();
            return;
        }

        Vec2 position = TransformCanvasPointToScreen(transform, { 0.0f, rect.height }, canvasHeight, originX, originY);
        if (context.m_PixelPerfect)
        {
            position = { std::round(position.x), std::round(position.y) };
        }
        const Vec2 scale = { std::sqrt(transform.m[0] * transform.m[0] + transform.m[1] * transform.m[1]),
                             std::sqrt(transform.m[4] * transform.m[4] + transform.m[5] * transform.m[5]) };
        STextBlock block =
            MakeTextBlock(text, scale, { position.x, position.y, rect.width * scale.x, rect.height * scale.y });
        block.m_pBitmapFont = context.m_pBitmapFont;
        block.m_Color = color;
        block.m_Opacity = context.m_Opacity;
        block.m_HasClip = context.m_HasClip;
        block.m_Clip = context.m_Clip;
        DrawPreparedText(block, context, scale.y);
    }
} // quark::ui
