#include "engine/bitmap_font.h"

#include "nlohmann/json.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <string_view>

namespace quark
{
    bool CBitmapFont::IsBitmapFontPath(const std::string& path)
    {
        constexpr std::string_view EXTENSION = ".json";
        return path.size() > EXTENSION.size() &&
            std::equal(EXTENSION.begin(), EXTENSION.end(), path.end() - static_cast<std::ptrdiff_t>(EXTENSION.size()),
                       [](char expected, char character)
                       {
                           return expected == std::tolower(static_cast<unsigned char>(character));
                       });
    }

    bool CBitmapFont::Load(const std::string& metaPath)
    {
        Unload();
        std::ifstream file(metaPath);
        nlohmann::json json;
        try
        {
            file >> json;
        }
        catch (...)
        {
            TraceLog(LogLevel::Error, "UI", TextFormat("[Bitmap Font] Could not read %s", metaPath.c_str()));
            return false;
        }
        if (!json.is_object() || !json.contains("chars") || !json["chars"].is_object())
        {
            TraceLog(LogLevel::Error, "UI", TextFormat("[Bitmap Font] %s has no chars table", metaPath.c_str()));
            return false;
        }

        std::filesystem::path atlasPath(metaPath);
        atlasPath.replace_extension(".png");
        if (json.contains("texture") && json["texture"].is_string())
        {
            atlasPath = std::filesystem::path(metaPath).parent_path() / json["texture"].get<std::string>();
        }
        m_Texture = LoadTexture(atlasPath.string().c_str());
        if (m_Texture.id == 0)
        {
            TraceLog(LogLevel::Error, "UI",
                     TextFormat("[Bitmap Font] Could not load atlas %s", atlasPath.string().c_str()));
            return false;
        }
        SetTextureFilter(m_Texture, TEXTURE_FILTER_POINT);
        SetTextureWrap(m_Texture, TEXTURE_WRAP_CLAMP);

        m_LineHeight = json.value("lineHeight", 0.0f);
        for (const auto& [key, glyph] : json["chars"].items())
        {
            int codepointSize = 0;
            const int codepoint = GetCodepointNext(key.c_str(), &codepointSize);
            if (codepointSize <= 0 || !glyph.is_object())
            {
                continue;
            }
            m_Glyphs[codepoint] = Rectangle{ glyph.value("x", 0.0f), glyph.value("y", 0.0f), glyph.value("width", 0.0f),
                                             glyph.value("height", 0.0f) };
        }
        return true;
    }

    void CBitmapFont::Unload()
    {
        if (m_Texture.id != 0)
        {
            UnloadTexture(m_Texture);
        }
        m_Texture = {};
        m_LineHeight = 0.0f;
        m_Glyphs.clear();
    }

    float CBitmapFont::MeasureLine(const std::string& line, float scale) const
    {
        float width = 0.0f;
        for (size_t offset = 0; offset < line.size();)
        {
            int codepointSize = 0;
            const int codepoint = GetCodepointNext(line.c_str() + offset, &codepointSize);
            offset += static_cast<size_t>(std::max(1, codepointSize));
            const auto it = m_Glyphs.find(codepoint);
            if (it != m_Glyphs.end())
            {
                width += it->second.width * scale;
            }
        }
        return width;
    }

    void CBitmapFont::DrawLine(const std::string& line, Vec2 position, float scale, Color tint) const
    {
        Vec2 pen = position;
        for (size_t offset = 0; offset < line.size();)
        {
            int codepointSize = 0;
            const int codepoint = GetCodepointNext(line.c_str() + offset, &codepointSize);
            offset += static_cast<size_t>(std::max(1, codepointSize));
            const auto it = m_Glyphs.find(codepoint);
            if (it == m_Glyphs.end())
            {
                continue;
            }
            const Rectangle& source = it->second;
            const Rectangle destination = { pen.x, pen.y, source.width * scale, source.height * scale };
            DrawTexturePro(m_Texture, source, destination, Vec2{ 0.0f, 0.0f }, 0.0f, tint);
            pen.x += source.width * scale;
        }
    }
} // quark
