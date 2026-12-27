#include "engine/ui_text.h"

#include "engine/ui_clip.h"
#include "engine/ui_font_cache.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <utility>

namespace quark::ui
{
    namespace
    {
        constexpr float WRAP_TOLERANCE = 0.01f;
        constexpr float MIN_FONT_SIZE = 1.0f;
        constexpr float MAX_FONT_SIZE = 256.0f;
        constexpr int MAX_BEST_FIT_SIZE = 512;
        constexpr float BEST_FIT_TOLERANCE = 1.5f;
        constexpr float FALLBACK_ADVANCE = 0.52f;
        constexpr float SYNTHETIC_BOLD_OFFSET = 0.045f;
        constexpr float OVERFLOW_CLIP_MARGIN = 1000.0f;
        constexpr float GLYPH_OVERHANG = 0.15f;

        std::string LowerAscii(const std::string& input)
        {
            std::string out = input;
            for (char& ch : out)
            {
                ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            }
            return out;
        }

        int HexDigitValue(char ch)
        {
            if (ch >= '0' && ch <= '9')
            {
                return ch - '0';
            }
            if (ch >= 'a' && ch <= 'f')
            {
                return 10 + (ch - 'a');
            }
            if (ch >= 'A' && ch <= 'F')
            {
                return 10 + (ch - 'A');
            }
            return -1;
        }

        bool TryParseRichColor(const std::string& rawValue, Color& outColor)
        {
            std::string val = LowerAscii(rawValue);
            if (!val.empty() && (val.front() == '"' || val.front() == '\'') && val.size() >= 2)
            {
                val = val.substr(1, val.size() - 2);
            }
            if (val.empty())
            {
                return false;
            }
            if (val[0] == '#')
            {
                if (val.size() == 7 || val.size() == 9)
                {
                    const auto parseByte = [&](size_t offset, unsigned char& outByte) -> bool
                    {
                        const int hi = HexDigitValue(val[offset]);
                        const int lo = HexDigitValue(val[offset + 1]);
                        if (hi < 0 || lo < 0)
                        {
                            return false;
                        }
                        outByte = static_cast<unsigned char>((hi << 4) | lo);
                        return true;
                    };
                    unsigned char r = 255;
                    unsigned char g = 255;
                    unsigned char b = 255;
                    unsigned char a = 255;
                    if (!parseByte(1, r) || !parseByte(3, g) || !parseByte(5, b))
                    {
                        return false;
                    }
                    if (val.size() == 9 && !parseByte(7, a))
                    {
                        return false;
                    }
                    outColor = { r, g, b, a };
                    return true;
                }
                return false;
            }
            if (val == "red")
            {
                outColor = { 235, 64, 52, 255 };
                return true;
            }
            if (val == "green" || val == "lime")
            {
                outColor = { 64, 214, 92, 255 };
                return true;
            }
            if (val == "blue")
            {
                outColor = { 66, 135, 245, 255 };
                return true;
            }
            if (val == "yellow")
            {
                outColor = { 250, 214, 55, 255 };
                return true;
            }
            if (val == "white")
            {
                outColor = { 255, 255, 255, 255 };
                return true;
            }
            if (val == "black")
            {
                outColor = { 20, 20, 20, 255 };
                return true;
            }
            if (val == "cyan" || val == "aqua")
            {
                outColor = { 56, 224, 235, 255 };
                return true;
            }
            if (val == "magenta" || val == "purple")
            {
                outColor = { 219, 75, 235, 255 };
                return true;
            }
            if (val == "orange")
            {
                outColor = { 250, 148, 45, 255 };
                return true;
            }
            if (val == "grey" || val == "gray")
            {
                outColor = { 160, 160, 160, 255 };
                return true;
            }
            return false;
        }

        std::vector<STextSpan> ParseTextSpans(const std::string& text, bool richText, Color baseColor,
                                              EUiTextFontStyle baseFontStyle, float baseFontSize)
        {
            std::vector<STextSpan> vSpans;
            if (!richText)
            {
                vSpans.push_back({ text, baseColor, baseFontStyle, 1.0f });
                return vSpans;
            }

            std::vector<Color> vColorStack = { baseColor };
            std::vector<float> vSizeRatioStack = { 1.0f };
            int boldDepth =
                baseFontStyle == EUiTextFontStyle::BOLD || baseFontStyle == EUiTextFontStyle::BOLD_ITALIC ? 1 : 0;
            int italicDepth =
                baseFontStyle == EUiTextFontStyle::ITALIC || baseFontStyle == EUiTextFontStyle::BOLD_ITALIC ? 1 : 0;

            const auto makeStyle = [&]()
            {
                const bool b = boldDepth > 0;
                const bool it = italicDepth > 0;
                if (b && it)
                {
                    return EUiTextFontStyle::BOLD_ITALIC;
                }
                if (b)
                {
                    return EUiTextFontStyle::BOLD;
                }
                if (it)
                {
                    return EUiTextFontStyle::ITALIC;
                }
                return EUiTextFontStyle::NORMAL;
            };

            std::string currentBuffer;
            const auto flushBuffer = [&]()
            {
                if (!currentBuffer.empty())
                {
                    vSpans.push_back({ currentBuffer, vColorStack.back(), makeStyle(), vSizeRatioStack.back() });
                    currentBuffer.clear();
                }
            };

            size_t pos = 0;
            while (pos < text.size())
            {
                if (text[pos] == '<')
                {
                    const size_t closePos = text.find('>', pos + 1);
                    if (closePos != std::string::npos && closePos - pos <= 48)
                    {
                        const std::string rawTag = text.substr(pos + 1, closePos - pos - 1);
                        const std::string lowerTag = LowerAscii(rawTag);
                        bool handled = false;

                        if (lowerTag == "b")
                        {
                            flushBuffer();
                            ++boldDepth;
                            handled = true;
                        }
                        else if (lowerTag == "/b")
                        {
                            flushBuffer();
                            boldDepth = std::max(0, boldDepth - 1);
                            handled = true;
                        }
                        else if (lowerTag == "i")
                        {
                            flushBuffer();
                            ++italicDepth;
                            handled = true;
                        }
                        else if (lowerTag == "/i")
                        {
                            flushBuffer();
                            italicDepth = std::max(0, italicDepth - 1);
                            handled = true;
                        }
                        else if (lowerTag.rfind("color=", 0) == 0)
                        {
                            Color parsedColor = vColorStack.back();
                            if (TryParseRichColor(rawTag.substr(6), parsedColor))
                            {
                                flushBuffer();
                                vColorStack.push_back(parsedColor);
                                handled = true;
                            }
                        }
                        else if (lowerTag == "/color")
                        {
                            flushBuffer();
                            if (vColorStack.size() > 1)
                            {
                                vColorStack.pop_back();
                            }
                            handled = true;
                        }
                        else if (lowerTag.rfind("size=", 0) == 0)
                        {
                            const float parsedSize = std::strtof(rawTag.c_str() + 5, nullptr);
                            if (parsedSize > 0.0f)
                            {
                                flushBuffer();
                                const float ratio = std::clamp(parsedSize / std::max(1.0f, baseFontSize), 0.25f, 8.0f);
                                vSizeRatioStack.push_back(ratio);
                                handled = true;
                            }
                        }
                        else if (lowerTag == "/size")
                        {
                            flushBuffer();
                            if (vSizeRatioStack.size() > 1)
                            {
                                vSizeRatioStack.pop_back();
                            }
                            handled = true;
                        }

                        if (handled)
                        {
                            pos = closePos + 1;
                            continue;
                        }
                    }
                }
                currentBuffer.push_back(text[pos]);
                ++pos;
            }
            flushBuffer();
            return vSpans;
        }

        bool IsUtf8ContinuationByte(unsigned char value)
        {
            return (value & 0xC0) == 0x80;
        }

        float GetSyntheticBoldOffset(float fontSize)
        {
            return std::max(1.0f, std::round(fontSize * SYNTHETIC_BOLD_OFFSET));
        }

        Vec2 MeasureTextSpan(const STextBlock& block, const std::string& text, float fontSize,
                             EUiTextFontStyle fontStyle)
        {
            if (text.empty())
            {
                return { 0.0f, fontSize };
            }
            const int characterCount = CountCharacters(text);
            const float spacing = static_cast<float>(characterCount - 1) * block.m_CharacterSpacing;
            if (block.m_pBitmapFont)
            {
                const float scale = fontSize / block.m_pBitmapFont->GetLineHeight();
                return { block.m_pBitmapFont->MeasureLine(text, scale), fontSize };
            }
            CUiFontCache& fonts = CUiFontCache::Get();
            fonts.RequireGlyphs(text);
            const SUiFontFace face = fonts.Acquire(block.m_Font, fontStyle, fontSize);
            if (!face.m_pFont)
            {
                return { static_cast<float>(characterCount) * fontSize * FALLBACK_ADVANCE + spacing, fontSize };
            }
            const float snappedSize = CUiFontCache::SnapFontSize(fontSize);
            Vec2 size = MeasureTextEx(*face.m_pFont, text.c_str(), snappedSize, 0.0f);
            size.x += spacing + (face.m_SyntheticBold ? GetSyntheticBoldOffset(snappedSize) : 0.0f);
            return size;
        }

        int DecodeCodepoint(const std::string& text, size_t start, size_t& outEnd)
        {
            const unsigned char lead = static_cast<unsigned char>(text[start]);
            int codepoint = lead;
            if (lead >= 0xC0)
            {
                codepoint = lead & (lead >= 0xF0 ? 0x07 : (lead >= 0xE0 ? 0x0F : 0x1F));
            }
            outEnd = start + 1;
            while (outEnd < text.size() && IsUtf8ContinuationByte(static_cast<unsigned char>(text[outEnd])))
            {
                codepoint = (codepoint << 6) | (static_cast<unsigned char>(text[outEnd]) & 0x3F);
                ++outEnd;
            }
            return codepoint;
        }

        bool IsIdeograph(int codepoint)
        {
            return (codepoint >= 0x2E80 && codepoint <= 0x9FFF) || (codepoint >= 0xF900 && codepoint <= 0xFAFF) ||
                (codepoint >= 0xFF00 && codepoint <= 0xFFEF) || (codepoint >= 0x20000 && codepoint <= 0x3FFFF);
        }

        bool IsClosingPunctuation(int codepoint)
        {
            constexpr std::array<int, 20> A_CLOSING = { 0x3001, 0x3002, 0x3009, 0x300B, 0x300D, 0x300F, 0x3011,
                                                        0x3015, 0x3017, 0x30FC, 0xFF01, 0xFF09, 0xFF0C, 0xFF0E,
                                                        0xFF1A, 0xFF1B, 0xFF1F, 0xFF3D, 0xFF5D, 0x3005 };
            return std::find(A_CLOSING.begin(), A_CLOSING.end(), codepoint) != A_CLOSING.end();
        }

        size_t FindTokenEnd(const std::string& text, size_t start)
        {
            const bool space = text[start] == ' ' || text[start] == '\t';
            bool afterIdeograph = false;
            size_t end = start;
            while (end < text.size() && text[end] != '\n' && (text[end] == ' ' || text[end] == '\t') == space)
            {
                size_t next = end;
                const int codepoint = DecodeCodepoint(text, end, next);
                const bool ideograph = IsIdeograph(codepoint);
                if (end > start && (ideograph || afterIdeograph) && !IsClosingPunctuation(codepoint))
                {
                    break;
                }
                afterIdeograph = ideograph;
                end = next;
            }
            return end;
        }

        size_t FitToken(const STextBlock& block, const std::string& text, size_t start, size_t end, float fontSize,
                        float maxWidth)
        {
            while (end > start &&
                   MeasureTextSpan(block, text.substr(start, end - start), fontSize, block.m_FontStyle).x > maxWidth)
            {
                const size_t shorter = static_cast<size_t>(PreviousCharacter(text, static_cast<int>(end)));
                if (shorter <= start)
                {
                    break;
                }
                end = shorter;
            }
            return end;
        }

        std::vector<STextLine> BuildTextLines(const STextBlock& block, float baseSize, float maxLineWidth,
                                              bool wrapHorizontally, Vec2& outSize)
        {
            const float baseFontSize = std::clamp(block.m_FontSize, 1.0f, 256.0f);
            const std::vector<STextSpan> vInputSpans =
                ParseTextSpans(block.m_Text, block.m_RichText, block.m_Color, block.m_FontStyle, baseFontSize);
            const float lineSpacing = std::clamp(block.m_LineSpacing, 0.1f, 10.0f);

            std::vector<STextLine> vLines;
            STextLine currentLine;
            currentLine.m_Height = baseSize;

            const auto finishCurrentLine = [&](int nextStart)
            {
                if (currentLine.m_Height <= 0.0f)
                {
                    currentLine.m_Height = baseSize;
                }
                vLines.push_back(currentLine);
                currentLine = STextLine{};
                currentLine.m_Height = baseSize;
                currentLine.m_Start = nextStart;
                currentLine.m_End = nextStart;
            };

            const auto appendToken = [&](const std::string& tokenText, const STextSpan& protoSpan, int tokenStart)
            {
                if (tokenText.empty())
                {
                    return;
                }
                const float spanFontSize = std::clamp(baseSize * protoSpan.m_SizeRatio, 1.0f, 256.0f);
                const Vec2 tokenSize = MeasureTextSpan(block, tokenText, spanFontSize, protoSpan.m_FontStyle);
                if (wrapHorizontally && maxLineWidth > 4.0f && !currentLine.m_vSpans.empty() &&
                    currentLine.m_Width + tokenSize.x > maxLineWidth + WRAP_TOLERANCE)
                {
                    finishCurrentLine(tokenStart);
                }

                std::string adjustedToken = tokenText;
                if (currentLine.m_vSpans.empty())
                {
                    size_t firstNonSpace = 0;
                    while (firstNonSpace < adjustedToken.size() && adjustedToken[firstNonSpace] == ' ')
                    {
                        ++firstNonSpace;
                    }
                    if (firstNonSpace > 0 && wrapHorizontally && !vLines.empty())
                    {
                        adjustedToken.erase(0, firstNonSpace);
                        currentLine.m_Start = tokenStart + static_cast<int>(firstNonSpace);
                        currentLine.m_End = currentLine.m_Start;
                    }
                }
                if (adjustedToken.empty())
                {
                    return;
                }

                const Vec2 adjSize = (adjustedToken.size() == tokenText.size())
                    ? tokenSize
                    : MeasureTextSpan(block, adjustedToken, spanFontSize, protoSpan.m_FontStyle);

                if (!currentLine.m_vSpans.empty() && currentLine.m_vSpans.back().m_FontStyle == protoSpan.m_FontStyle &&
                    std::fabs(currentLine.m_vSpans.back().m_SizeRatio - protoSpan.m_SizeRatio) < 0.001f &&
                    currentLine.m_vSpans.back().m_Color.r == protoSpan.m_Color.r &&
                    currentLine.m_vSpans.back().m_Color.g == protoSpan.m_Color.g &&
                    currentLine.m_vSpans.back().m_Color.b == protoSpan.m_Color.b &&
                    currentLine.m_vSpans.back().m_Color.a == protoSpan.m_Color.a)
                {
                    currentLine.m_vSpans.back().m_Text += adjustedToken;
                }
                else
                {
                    STextSpan piece = protoSpan;
                    piece.m_Text = adjustedToken;
                    piece.m_FontSize = spanFontSize;
                    currentLine.m_vSpans.push_back(piece);
                }
                currentLine.m_End = tokenStart + static_cast<int>(tokenText.size());
                currentLine.m_Width += adjSize.x;
                currentLine.m_Height = std::max(currentLine.m_Height, adjSize.y);
            };

            for (const STextSpan& span : vInputSpans)
            {
                size_t idx = 0;
                while (idx < span.m_Text.size())
                {
                    if (span.m_Text[idx] == '\n')
                    {
                        ++idx;
                        finishCurrentLine(static_cast<int>(idx));
                        continue;
                    }
                    if (!wrapHorizontally)
                    {
                        const size_t nextNl = span.m_Text.find('\n', idx);
                        const std::string segment = (nextNl == std::string::npos)
                            ? span.m_Text.substr(idx)
                            : span.m_Text.substr(idx, nextNl - idx);
                        appendToken(segment, span, static_cast<int>(idx));
                        idx = (nextNl == std::string::npos) ? span.m_Text.size() : nextNl;
                    }
                    else
                    {
                        size_t tokenEnd = FindTokenEnd(span.m_Text, idx);
                        if (block.m_Editable)
                        {
                            tokenEnd = FitToken(block, span.m_Text, idx, tokenEnd, baseSize, maxLineWidth);
                        }
                        appendToken(span.m_Text.substr(idx, tokenEnd - idx), span, static_cast<int>(idx));
                        idx = tokenEnd;
                    }
                }
            }
            const bool trailingLine = block.m_Editable && !block.m_Text.empty() && block.m_Text.back() == '\n';
            if (!currentLine.m_vSpans.empty() || vLines.empty() || trailingLine)
            {
                finishCurrentLine(0);
            }

            outSize.x = 0.0f;
            outSize.y = 0.0f;
            for (size_t lineIdx = 0; lineIdx < vLines.size(); ++lineIdx)
            {
                outSize.x = std::max(outSize.x, vLines[lineIdx].m_Width);
                if (lineIdx + 1 < vLines.size())
                {
                    outSize.y += vLines[lineIdx].m_Height * lineSpacing;
                }
                else
                {
                    outSize.y += vLines[lineIdx].m_Height;
                }
            }
            return vLines;
        }

        float AlignText(float start, float available, float size, int alignment)
        {
            return start + (available - size) * 0.5f * static_cast<float>(alignment);
        }

        void DrawTextSpan(const STextBlock& block, const STextSpan& span, const Vec2& offset)
        {
            CUiFontCache& fonts = CUiFontCache::Get();
            const Color tint = fonts.GetMaterialTint(block.m_Material);
            const float alpha = static_cast<float>(span.m_Color.a) * std::clamp(block.m_Opacity, 0.0f, 1.0f);
            const Color color = { static_cast<unsigned char>(static_cast<int>(span.m_Color.r) * tint.r / 255),
                                  static_cast<unsigned char>(static_cast<int>(span.m_Color.g) * tint.g / 255),
                                  static_cast<unsigned char>(static_cast<int>(span.m_Color.b) * tint.b / 255),
                                  static_cast<unsigned char>(
                                      std::lround(alpha * static_cast<float>(tint.a) / 255.0f)) };
            const Vec2 position = { std::round(span.m_Position.x + offset.x),
                                    std::round(span.m_Position.y + offset.y) };
            if (block.m_pBitmapFont)
            {
                block.m_pBitmapFont->DrawLine(span.m_Text, position,
                                              span.m_FontSize / block.m_pBitmapFont->GetLineHeight(), color);
                return;
            }
            const SUiFontFace face = fonts.Acquire(block.m_Font, span.m_FontStyle, span.m_FontSize);
            const Font font = face.m_pFont ? *face.m_pFont : GetFontDefault();
            const float fontSize = CUiFontCache::SnapFontSize(span.m_FontSize);
            DrawTextEx(font, span.m_Text.c_str(), position, fontSize, block.m_CharacterSpacing, color);
            if (face.m_SyntheticBold)
            {
                DrawTextEx(font, span.m_Text.c_str(), { position.x + GetSyntheticBoldOffset(fontSize), position.y },
                           fontSize, block.m_CharacterSpacing, color);
            }
        }

        Rectangle ResolveTextClip(const STextBlock& block)
        {
            Rectangle clip = block.m_Box;
            if (block.m_VerticalOverflow != EUiTextOverflow::TRUNCATE)
            {
                clip.y -= OVERFLOW_CLIP_MARGIN;
                clip.height += OVERFLOW_CLIP_MARGIN * 2.0f;
            }
            if (block.m_HasClip)
            {
                const float left = std::max(clip.x, block.m_Clip.x);
                const float top = std::max(clip.y, block.m_Clip.y);
                const float right = std::min(clip.x + clip.width, block.m_Clip.x + block.m_Clip.width);
                const float bottom = std::min(clip.y + clip.height, block.m_Clip.y + block.m_Clip.height);
                clip = { left, top, std::max(0.0f, right - left), std::max(0.0f, bottom - top) };
            }
            return clip;
        }

        bool IsVisible(const STextBlock& block, const STextLayout& layout, const Rectangle& clip)
        {
            const float overhang = std::max(1.0f, block.m_FontSize);
            return std::any_of(layout.m_vLines.begin(), layout.m_vLines.end(),
                               [&](const STextLine& line)
                               {
                                   return line.m_Position.x - overhang < clip.x + clip.width &&
                                       line.m_Position.y - overhang < clip.y + clip.height &&
                                       line.m_Position.x + line.m_Width + overhang > clip.x &&
                                       line.m_Position.y + line.m_Height + overhang > clip.y;
                               });
        }

        bool FitsInside(const STextBlock& block, const STextLayout& layout, const Rectangle& clip)
        {
            const float overhang = std::max(1.0f, block.m_FontSize * GLYPH_OVERHANG);
            return std::all_of(layout.m_vLines.begin(), layout.m_vLines.end(),
                               [&](const STextLine& line)
                               {
                                   return line.m_Position.x - overhang >= clip.x &&
                                       line.m_Position.y - overhang >= clip.y &&
                                       line.m_Position.x + line.m_Width + overhang <= clip.x + clip.width &&
                                       line.m_Position.y + line.m_Height + overhang <= clip.y + clip.height;
                               });
        }

        void DrawSelectionBackground(const STextBlock& block, const STextLayout& layout,
                                     const STextSelection& selection)
        {
            for (size_t i = 0; i < layout.m_vLines.size(); ++i)
            {
                const STextLine& line = layout.m_vLines[i];
                const int start = std::max(selection.m_Start, line.m_Start);
                const int end = std::min(selection.m_End, line.m_End);
                const bool continues =
                    i + 1 < layout.m_vLines.size() && selection.m_Start <= line.m_End && selection.m_End > line.m_End;
                if (start > end || (start == end && !continues))
                {
                    continue;
                }
                const float left = GetCaretPosition(block, layout, start).x;
                const float width =
                    MeasureTextSpan(block,
                                    block.m_Text.substr(static_cast<size_t>(start), static_cast<size_t>(end - start)),
                                    block.m_FontSize, block.m_FontStyle)
                        .x +
                    (continues ? block.m_FontSize * 0.3f : 0.0f);
                DrawRectangleRec(
                    { left - selection.m_Scroll.x, line.m_Position.y - selection.m_Scroll.y, width, line.m_Height },
                    selection.m_SelectionColor);
            }
        }
    } // anonymous

    int PreviousCharacter(const std::string& text, int position)
    {
        int previous = std::clamp(position, 0, static_cast<int>(text.size()));
        do
        {
            --previous;
        }
        while (previous > 0 && IsUtf8ContinuationByte(static_cast<unsigned char>(text[previous])));
        return std::max(0, previous);
    }

    int NextCharacter(const std::string& text, int position)
    {
        const int size = static_cast<int>(text.size());
        int next = std::clamp(position, 0, size);
        do
        {
            ++next;
        }
        while (next < size && IsUtf8ContinuationByte(static_cast<unsigned char>(text[next])));
        return std::min(size, next);
    }

    int CountCharacters(const std::string& text)
    {
        return static_cast<int>(std::count_if(text.begin(), text.end(),
                                              [](char value)
                                              {
                                                  return !IsUtf8ContinuationByte(static_cast<unsigned char>(value));
                                              }));
    }

    Vec2 MeasureTextBlock(const STextBlock& block, float maxWidth)
    {
        Vec2 size = { 0.0f, 0.0f };
        BuildTextLines(block, std::clamp(block.m_FontSize, MIN_FONT_SIZE, MAX_FONT_SIZE), std::max(1.0f, maxWidth),
                       maxWidth > 0.0f, size);
        return size;
    }

    STextLayout LayoutTextBlock(const STextBlock& block)
    {
        STextLayout layout;
        const bool wrap = block.m_HorizontalOverflow == EUiTextOverflow::WRAP;
        const float width = std::max(1.0f, block.m_Box.width);
        const float height = std::max(1.0f, block.m_Box.height);
        if (block.m_BestFit)
        {
            const int minSize = std::max(1, static_cast<int>(std::lround(block.m_BestFitMinSize)));
            const int maxSize =
                std::clamp(static_cast<int>(std::lround(block.m_BestFitMaxSize)), minSize, MAX_BEST_FIT_SIZE);
            for (int size = maxSize; size >= minSize; --size)
            {
                layout.m_vLines = BuildTextLines(block, static_cast<float>(size), width, wrap, layout.m_Size);
                if (layout.m_Size.x <= width + BEST_FIT_TOLERANCE && layout.m_Size.y <= height + BEST_FIT_TOLERANCE)
                {
                    break;
                }
            }
        }
        else
        {
            layout.m_vLines = BuildTextLines(block, std::clamp(block.m_FontSize, MIN_FONT_SIZE, MAX_FONT_SIZE), width,
                                             wrap, layout.m_Size);
        }

        float top =
            AlignText(block.m_Box.y, block.m_Box.height, layout.m_Size.y, static_cast<int>(block.m_VerticalAlignment));
        for (STextLine& line : layout.m_vLines)
        {
            float left = AlignText(block.m_Box.x, block.m_Box.width, line.m_Width,
                                   static_cast<int>(block.m_HorizontalAlignment));
            line.m_Position = { left, top };
            for (STextSpan& span : line.m_vSpans)
            {
                const Vec2 size = MeasureTextSpan(block, span.m_Text, span.m_FontSize, span.m_FontStyle);
                span.m_Position = { left, top + (line.m_Height - size.y) * 0.5f };
                left += size.x;
            }
            top += line.m_Height * std::clamp(block.m_LineSpacing, 0.1f, 10.0f);
        }
        return layout;
    }

    int FindTextLine(const STextLayout& layout, int position)
    {
        int lineIndex = 0;
        for (size_t i = 1; i < layout.m_vLines.size(); ++i)
        {
            if (layout.m_vLines[i].m_Start <= position)
            {
                lineIndex = static_cast<int>(i);
            }
        }
        return lineIndex;
    }

    Vec2 GetCaretPosition(const STextBlock& block, const STextLayout& layout, int position)
    {
        if (layout.m_vLines.empty())
        {
            return { block.m_Box.x, block.m_Box.y };
        }
        const STextLine& line = layout.m_vLines[static_cast<size_t>(FindTextLine(layout, position))];
        const int end = std::clamp(position, line.m_Start, line.m_End);
        const std::string text =
            block.m_Text.substr(static_cast<size_t>(line.m_Start), static_cast<size_t>(end - line.m_Start));
        return { line.m_Position.x + MeasureTextSpan(block, text, block.m_FontSize, block.m_FontStyle).x,
                 line.m_Position.y };
    }

    int FindCaretPosition(const STextBlock& block, const STextLayout& layout, const Vec2& point)
    {
        if (layout.m_vLines.empty())
        {
            return 0;
        }
        size_t lineIndex = 0;
        while (lineIndex + 1 < layout.m_vLines.size() && point.y >= layout.m_vLines[lineIndex + 1].m_Position.y)
        {
            ++lineIndex;
        }
        const STextLine& line = layout.m_vLines[lineIndex];
        float previousWidth = 0.0f;
        for (int position = line.m_Start; position < line.m_End;)
        {
            const int next = NextCharacter(block.m_Text, position);
            const std::string text =
                block.m_Text.substr(static_cast<size_t>(line.m_Start), static_cast<size_t>(next - line.m_Start));
            const float width = MeasureTextSpan(block, text, block.m_FontSize, block.m_FontStyle).x;
            if (point.x < line.m_Position.x + (previousWidth + width) * 0.5f)
            {
                return position;
            }
            previousWidth = width;
            position = next;
        }
        return line.m_End;
    }

    void DrawTextBlock(const STextBlock& block, const STextSelection* pSelection)
    {
        if (block.m_Text.empty() && !pSelection)
        {
            return;
        }
        const Rectangle clip = ResolveTextClip(block);
        if (block.m_ClipToBox && (clip.width < 1.0f || clip.height < 1.0f))
        {
            return;
        }
        const STextLayout layout = LayoutTextBlock(block);
        if (block.m_ClipToBox && !pSelection && !IsVisible(block, layout, clip))
        {
            return;
        }
        const bool clipped = block.m_ClipToBox && (pSelection || !FitsInside(block, layout, clip));
        if (clipped)
        {
            CUiClip::Get().BeginRect(clip);
        }
        if (pSelection && pSelection->m_Start < pSelection->m_End)
        {
            DrawSelectionBackground(block, layout, *pSelection);
        }
        const Vec2 offset = pSelection ? Vec2{ -pSelection->m_Scroll.x, -pSelection->m_Scroll.y } : Vec2{ 0.0f, 0.0f };
        for (const STextLine& line : layout.m_vLines)
        {
            for (const STextSpan& span : line.m_vSpans)
            {
                DrawTextSpan(block, span, offset);
            }
        }
        if (pSelection && pSelection->m_CaretVisible)
        {
            const Vec2 caret = GetCaretPosition(block, layout, pSelection->m_Caret);
            const float height =
                layout.m_vLines[static_cast<size_t>(FindTextLine(layout, pSelection->m_Caret))].m_Height;
            DrawRectangleRec({ std::round(caret.x + offset.x), caret.y + offset.y,
                               std::max(1.0f, std::round(pSelection->m_CaretWidth)), height },
                             pSelection->m_CaretColor);
        }
        if (clipped)
        {
            EndScissorMode();
        }
    }
} // quark::ui
