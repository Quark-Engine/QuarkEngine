#ifndef __ENGINE_BITMAP_FONT_H__
#define __ENGINE_BITMAP_FONT_H__

#include "QuarkCore/QuarkCore.hpp"

#include <string>
#include <unordered_map>

namespace quark
{
    class CBitmapFont
    {
    public:
        static bool IsBitmapFontPath(const std::string& path);

        bool Load(const std::string& metaPath);
        void Unload();

        bool IsLoaded() const
        {
            return m_Texture.id != 0;
        }
        float GetLineHeight() const
        {
            return m_LineHeight;
        }

        float MeasureLine(const std::string& line, float scale) const;
        void DrawLine(const std::string& line, Vec2 position, float scale, Color tint) const;

    private:
        Texture2D m_Texture = {};
        float m_LineHeight = 0.0f;
        std::unordered_map<int, Rectangle> m_Glyphs;
    };
} // quark

#endif // __ENGINE_BITMAP_FONT_H__
