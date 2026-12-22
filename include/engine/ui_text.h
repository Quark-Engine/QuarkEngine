#ifndef __ENGINE_UI_TEXT_H__
#define __ENGINE_UI_TEXT_H__

#include "QuarkCore/QuarkCore.hpp"
#include "component.h"
#include "engine/bitmap_font.h"

#include <string>
#include <vector>

namespace quark::ui
{
    struct STextBlock
    {
        std::string m_Text;
        std::string m_Font;
        std::string m_Material;
        const quark::CBitmapFont* m_pBitmapFont = nullptr;
        EUiTextFontStyle m_FontStyle = EUiTextFontStyle::NORMAL;
        EUiTextAlignment m_HorizontalAlignment = EUiTextAlignment::LEFT;
        EUiTextVerticalAlignment m_VerticalAlignment = EUiTextVerticalAlignment::MIDDLE;
        EUiTextOverflow m_HorizontalOverflow = EUiTextOverflow::WRAP;
        EUiTextOverflow m_VerticalOverflow = EUiTextOverflow::TRUNCATE;
        float m_FontSize = 16.0f;
        float m_LineSpacing = 1.0f;
        float m_CharacterSpacing = 0.0f;
        bool m_RichText = false;
        bool m_BestFit = false;
        float m_BestFitMinSize = 10.0f;
        float m_BestFitMaxSize = 40.0f;
        bool m_Editable = false;
        Color m_Color = { 235, 235, 235, 255 };
        float m_Opacity = 1.0f;
        Rectangle m_Box = {};
        bool m_ClipToBox = true;
        bool m_HasClip = false;
        Rectangle m_Clip = {};
    };

    struct STextSpan
    {
        std::string m_Text;
        Color m_Color = { 235, 235, 235, 255 };
        EUiTextFontStyle m_FontStyle = EUiTextFontStyle::NORMAL;
        float m_SizeRatio = 1.0f;
        Vec2 m_Position = { 0.0f, 0.0f };
        float m_FontSize = 0.0f;
    };

    struct STextLine
    {
        std::vector<STextSpan> m_vSpans;
        Vec2 m_Position = { 0.0f, 0.0f };
        float m_Width = 0.0f;
        float m_Height = 0.0f;
        int m_Start = 0;
        int m_End = 0;
    };

    struct STextLayout
    {
        std::vector<STextLine> m_vLines;
        Vec2 m_Size = { 0.0f, 0.0f };
    };

    struct STextSelection
    {
        int m_Caret = 0;
        int m_Start = 0;
        int m_End = 0;
        bool m_CaretVisible = false;
        float m_CaretWidth = 1.0f;
        Color m_CaretColor = { 235, 235, 235, 255 };
        Color m_SelectionColor = { 91, 137, 176, 160 };
        Vec2 m_Scroll = { 0.0f, 0.0f };
    };

    int PreviousCharacter(const std::string& text, int position);
    int NextCharacter(const std::string& text, int position);
    int CountCharacters(const std::string& text);

    Vec2 MeasureTextBlock(const STextBlock& block, float maxWidth);
    STextLayout LayoutTextBlock(const STextBlock& block);
    int FindTextLine(const STextLayout& layout, int position);
    Vec2 GetCaretPosition(const STextBlock& block, const STextLayout& layout, int position);
    int FindCaretPosition(const STextBlock& block, const STextLayout& layout, const Vec2& point);
    void DrawTextBlock(const STextBlock& block, const STextSelection* pSelection = nullptr);
} // quark::ui

#endif // __ENGINE_UI_TEXT_H__
