#include "engine/canvas_builtin_sprites.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string>

namespace quark::ui
{
    namespace
    {
        constexpr int BUILTIN_SPRITE_SIZE = 32;
        constexpr float BUILTIN_SPRITE_BORDER = 10.0f;
        constexpr int BUILTIN_SPRITE_HIGH_RESOLUTION_SCALE = 4;

        float EdgeCoverage(float distance)
        {
            return std::clamp(0.5f - distance, 0.0f, 1.0f);
        }

        float RoundedBoxDistance(float x, float y, float halfExtent, float radius)
        {
            const float qx = std::fabs(x) - (halfExtent - radius);
            const float qy = std::fabs(y) - (halfExtent - radius);
            const float outsideX = std::max(qx, 0.0f);
            const float outsideY = std::max(qy, 0.0f);
            return std::sqrt(outsideX * outsideX + outsideY * outsideY) + std::min(std::max(qx, qy), 0.0f) - radius;
        }

        float SegmentDistance(float x, float y, float startX, float startY, float endX, float endY)
        {
            const float segmentX = endX - startX;
            const float segmentY = endY - startY;
            const float offsetX = x - startX;
            const float offsetY = y - startY;
            const float lengthSquared = segmentX * segmentX + segmentY * segmentY;
            const float t = lengthSquared > 0.0f
                ? std::clamp((offsetX * segmentX + offsetY * segmentY) / lengthSquared, 0.0f, 1.0f)
                : 0.0f;
            const float deltaX = offsetX - segmentX * t;
            const float deltaY = offsetY - segmentY * t;
            return std::sqrt(deltaX * deltaX + deltaY * deltaY);
        }

        Color BuiltinSpritePixel(const std::string& name, float x, float y, float texelsPerUnit)
        {
            if (name == "UIWhite")
            {
                return WHITE;
            }
            const auto toByte = [](float value)
            {
                return static_cast<unsigned char>(std::clamp(std::lround(value), 0l, 255l));
            };
            const auto coverage = [texelsPerUnit](float distance)
            {
                return EdgeCoverage(distance * texelsPerUnit);
            };
            if (name == "Checkmark")
            {
                const float distance = std::min(SegmentDistance(x, y, 6.5f, 16.5f, 13.5f, 23.0f),
                                                SegmentDistance(x, y, 13.5f, 23.0f, 26.0f, 9.0f)) -
                    2.0f;
                return { 255, 255, 255, toByte(coverage(distance) * 255.0f) };
            }

            if (name == "DropdownArrow")
            {
                const float distance = std::min(SegmentDistance(x, y, 9.0f, 13.0f, 16.0f, 20.0f),
                                                SegmentDistance(x, y, 16.0f, 20.0f, 23.0f, 13.0f)) -
                    1.6f;
                return { 255, 255, 255, toByte(coverage(distance) * 255.0f) };
            }

            const float half = static_cast<float>(BUILTIN_SPRITE_SIZE) * 0.5f;
            const float centeredX = x - half;
            const float centeredY = y - half;
            float distance = 0.0f;
            float edgeValue = 255.0f;
            float fillValue = 255.0f;
            if (name == "Knob")
            {
                distance = std::sqrt(centeredX * centeredX + centeredY * centeredY) - (half - 0.5f);
                edgeValue = 92.0f;
            }
            else
            {
                distance = RoundedBoxDistance(centeredX, centeredY, half - 0.5f, 5.0f);
                if (name == "UISprite")
                {
                    fillValue = 149.0f;
                }
            }
            const float inner = coverage(distance + 1.5f);
            const unsigned char value = toByte(edgeValue + (fillValue - edgeValue) * inner);
            return { value, value, value, toByte(coverage(distance) * 255.0f) };
        }
    } // anonymous

    bool IsBuiltinSpriteName(const std::string& name)
    {
        return name == "UISprite" || name == "Background" || name == "Knob" || name == "Checkmark" ||
            name == "UIMask" || name == "UIWhite" || name == "DropdownArrow";
    }

    std::array<float, 4> BuiltinSpriteBorder(const std::string& name)
    {
        if (name == "UISprite" || name == "Background" || name == "UIMask")
        {
            return { BUILTIN_SPRITE_BORDER, BUILTIN_SPRITE_BORDER, BUILTIN_SPRITE_BORDER, BUILTIN_SPRITE_BORDER };
        }
        return {};
    }

    bool HasHighResolutionBuiltinSprite(const std::string& name)
    {
        return name == "Knob" || name == "Checkmark" || name == "DropdownArrow";
    }

    Texture2D CreateBuiltinSpriteTexture(const std::string& name, bool highResolution)
    {
        const int resolution = highResolution && HasHighResolutionBuiltinSprite(name)
            ? BUILTIN_SPRITE_SIZE * BUILTIN_SPRITE_HIGH_RESOLUTION_SCALE
            : BUILTIN_SPRITE_SIZE;
        const float unitsPerTexel = static_cast<float>(BUILTIN_SPRITE_SIZE) / static_cast<float>(resolution);
        Image image = GenImageColor(resolution, resolution, Color{ 0, 0, 0, 0 });
        for (int y = 0; y < resolution; ++y)
        {
            for (int x = 0; x < resolution; ++x)
            {
                ImageDrawPixel(&image, x, y,
                               BuiltinSpritePixel(name, (static_cast<float>(x) + 0.5f) * unitsPerTexel,
                                                  (static_cast<float>(y) + 0.5f) * unitsPerTexel,
                                                  1.0f / unitsPerTexel));
            }
        }
        Texture2D texture = LoadTextureFromImage(image);
        UnloadImage(image);
        if (texture.id != 0)
        {
            SetTextureFilter(texture, TEXTURE_FILTER_BILINEAR);
        }
        return texture;
    }
} // quark::ui
