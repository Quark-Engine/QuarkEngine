#include "engine/canvas_draw.h"

#include "assets/texture_metadata_store.h"
#include "component.h"
#include "engine/canvas_geometry.h"
#include "entity.h"
#include "QuarkCore/QuarkCore.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace quark::ui
{
    namespace
    {
        constexpr float MIN_ROUNDED_RADIUS = 2.0f;

        bool NeedsCanvasQuad(const Mat4& transform)
        {
            const float dot = transform.m[0] * transform.m[4] + transform.m[1] * transform.m[5];
            const float cross = transform.m[0] * transform.m[5] - transform.m[1] * transform.m[4];
            const float lengths = std::sqrt(transform.m[0] * transform.m[0] + transform.m[1] * transform.m[1]) *
                std::sqrt(transform.m[4] * transform.m[4] + transform.m[5] * transform.m[5]);
            return cross <= 0.0f || std::fabs(dot) > 1e-4f * lengths;
        }

        Rectangle SnapScreenBounds(const Vec2* pCorners)
        {
            float minX = pCorners[0].x;
            float minY = pCorners[0].y;
            float maxX = pCorners[0].x;
            float maxY = pCorners[0].y;
            for (int cornerIndex = 1; cornerIndex < 4; ++cornerIndex)
            {
                minX = std::min(minX, pCorners[cornerIndex].x);
                minY = std::min(minY, pCorners[cornerIndex].y);
                maxX = std::max(maxX, pCorners[cornerIndex].x);
                maxY = std::max(maxY, pCorners[cornerIndex].y);
            }
            const float width = maxX > minX ? std::max(1.0f, std::round(maxX - minX)) : 0.0f;
            const float height = maxY > minY ? std::max(1.0f, std::round(maxY - minY)) : 0.0f;
            const float left = std::round((minX + maxX - width) * 0.5f);
            const float top = std::round((minY + maxY - height) * 0.5f);
            return { left, top, width, height };
        }

        float RoundedRadius(const Rectangle& bounds, float roundness)
        {
            return std::clamp(roundness, 0.0f, 1.0f) * std::min(bounds.width, bounds.height) * 0.5f;
        }

        void DrawUiButtonRoundedOutline(Rectangle rec, float roundness, float thick, Color color)
        {
            const float radius = std::clamp(roundness * std::min(rec.width, rec.height) * 0.5f, 0.0f,
                                            std::min(rec.width, rec.height) * 0.5f);
            if (radius <= 0.0f)
            {
                DrawRectangleLinesEx(rec, thick, color);
                return;
            }

            DrawLineEx(Vec2{ rec.x + radius, rec.y }, Vec2{ rec.x + rec.width - radius, rec.y }, thick, color);
            DrawLineEx(Vec2{ rec.x + rec.width, rec.y + radius },
                       Vec2{ rec.x + rec.width, rec.y + rec.height - radius }, thick, color);
            DrawLineEx(Vec2{ rec.x + rec.width - radius, rec.y + rec.height },
                       Vec2{ rec.x + radius, rec.y + rec.height }, thick, color);
            DrawLineEx(Vec2{ rec.x, rec.y + rec.height - radius }, Vec2{ rec.x, rec.y + radius }, thick, color);

            auto drawCornerArc = [&](Vec2 center, float startAngle, float endAngle)
            {
                constexpr int kSegments = 8;
                Vec2 last = Vec2{ center.x + std::cos(startAngle * DEG2RAD) * radius,
                                  center.y + std::sin(startAngle * DEG2RAD) * radius };
                for (int i = 1; i <= kSegments; ++i)
                {
                    const float a =
                        (startAngle + (endAngle - startAngle) * static_cast<float>(i) / kSegments) * DEG2RAD;
                    const Vec2 cur = Vec2{ center.x + std::cos(a) * radius, center.y + std::sin(a) * radius };
                    DrawLineEx(last, cur, thick, color);
                    last = cur;
                }
            };

            drawCornerArc(Vec2{ rec.x + radius, rec.y + radius }, 180.0f, 270.0f);
            drawCornerArc(Vec2{ rec.x + rec.width - radius, rec.y + radius }, 270.0f, 360.0f);
            drawCornerArc(Vec2{ rec.x + rec.width - radius, rec.y + rec.height - radius }, 0.0f, 90.0f);
            drawCornerArc(Vec2{ rec.x + radius, rec.y + rec.height - radius }, 90.0f, 180.0f);
        }

        void DrawCanvasTextureRegion(const Mat4& transform, float localX, float localY, float localWidth,
                                     float localHeight, float canvasHeight, float originX, float originY,
                                     const Texture2D& texture, const Rectangle& source, Color tint, bool pixelPerfect)
        {
            if (texture.id == 0 || localWidth <= 0.0f || localHeight <= 0.0f || source.width <= 0.0f ||
                source.height <= 0.0f)
            {
                return;
            }

            const float scaleX = std::sqrt(transform.m[0] * transform.m[0] + transform.m[1] * transform.m[1]);
            const float scaleY = std::sqrt(transform.m[4] * transform.m[4] + transform.m[5] * transform.m[5]);
            if (scaleX <= 0.000001f || scaleY <= 0.000001f)
            {
                return;
            }

            if (NeedsCanvasQuad(transform))
            {
                const auto toScreen = [&](float x, float y)
                {
                    return TransformCanvasPointToScreen(transform, { x, y }, canvasHeight, originX, originY);
                };
                const float textureWidth = static_cast<float>(texture.width);
                const float textureHeight = static_cast<float>(texture.height);
                const float left = source.x / textureWidth;
                const float right = (source.x + source.width) / textureWidth;
                const float top = source.y / textureHeight;
                const float bottom = (source.y + source.height) / textureHeight;
                const Vec2 aPositions[4] = { toScreen(localX, localY + localHeight), toScreen(localX, localY),
                                             toScreen(localX + localWidth, localY),
                                             toScreen(localX + localWidth, localY + localHeight) };
                const Vec2 aTexCoords[4] = { { left, top }, { left, bottom }, { right, bottom }, { right, top } };
                DrawTextureQuad(texture, aPositions, aTexCoords, tint);
                return;
            }

            const Vec2 localCenter = { localX + localWidth * 0.5f, localY + localHeight * 0.5f };
            Vec2 screenCenter = TransformCanvasPointToScreen(transform, localCenter, canvasHeight, originX, originY);
            if (pixelPerfect)
            {
                screenCenter.x = std::round(screenCenter.x);
                screenCenter.y = std::round(screenCenter.y);
            }

            const float screenWidth = localWidth * scaleX;
            const float screenHeight = localHeight * scaleY;
            const Rectangle destination = { screenCenter.x, screenCenter.y, screenWidth, screenHeight };
            const Vec2 rotationPivot = { screenWidth * 0.5f, screenHeight * 0.5f };
            const float rotation = std::atan2(-transform.m[1], transform.m[0]) / DEG2RAD;
            DrawTexturePro(texture, source, destination, rotationPivot, rotation, tint);
        }

        Vec2 RadialBoundaryPoint(const Vec2& pivot, float angle)
        {
            const float directionX = std::cos(angle * DEG2RAD);
            const float directionY = std::sin(angle * DEG2RAD);
            float distance = std::numeric_limits<float>::max();
            if (directionX > 0.000001f)
            {
                distance = std::min(distance, (1.0f - pivot.x) / directionX);
            }
            else if (directionX < -0.000001f)
            {
                distance = std::min(distance, -pivot.x / directionX);
            }
            if (directionY > 0.000001f)
            {
                distance = std::min(distance, (1.0f - pivot.y) / directionY);
            }
            else if (directionY < -0.000001f)
            {
                distance = std::min(distance, -pivot.y / directionY);
            }
            return { std::clamp(pivot.x + directionX * distance, 0.0f, 1.0f),
                     std::clamp(pivot.y + directionY * distance, 0.0f, 1.0f) };
        }

        void DrawRadialFill(const Mat4& transform, const Rectangle& content, float canvasHeight, float originX,
                            float originY, const Texture2D& texture, const Rectangle& source, Color tint,
                            const SImageDrawDesc& desc)
        {
            float range = 360.0f;
            float lowerBound = -90.0f;
            Vec2 pivot = { 0.5f, 0.5f };
            const int origin = std::clamp(desc.m_FillOrigin, 0, 3);
            if (desc.m_FillMethod == EUiFillMethod::RADIAL_90)
            {
                static constexpr float A_LOWER_BOUNDS[4] = { 0.0f, -90.0f, 180.0f, 90.0f };
                static constexpr float A_PIVOT_X[4] = { 0.0f, 0.0f, 1.0f, 1.0f };
                static constexpr float A_PIVOT_Y[4] = { 0.0f, 1.0f, 1.0f, 0.0f };
                range = 90.0f;
                lowerBound = A_LOWER_BOUNDS[origin];
                pivot = { A_PIVOT_X[origin], A_PIVOT_Y[origin] };
            }
            else if (desc.m_FillMethod == EUiFillMethod::RADIAL_180)
            {
                static constexpr float A_LOWER_BOUNDS[4] = { 0.0f, -90.0f, 180.0f, 90.0f };
                static constexpr float A_PIVOT_X[4] = { 0.5f, 0.0f, 0.5f, 1.0f };
                static constexpr float A_PIVOT_Y[4] = { 0.0f, 0.5f, 1.0f, 0.5f };
                range = 180.0f;
                lowerBound = A_LOWER_BOUNDS[origin];
                pivot = { A_PIVOT_X[origin], A_PIVOT_Y[origin] };
            }
            else
            {
                static constexpr float A_LOWER_BOUNDS[4] = { -90.0f, 0.0f, 90.0f, 180.0f };
                lowerBound = A_LOWER_BOUNDS[origin];
            }

            const float limit = std::clamp(desc.m_FillAmount, 0.0f, 1.0f) * range;
            if (limit <= 0.0f || texture.width <= 0 || texture.height <= 0)
            {
                return;
            }
            const float startAngle = desc.m_FillClockwise ? lowerBound + range - limit : lowerBound;
            std::vector<std::pair<float, Vec2>> vBoundary = { { 0.0f, RadialBoundaryPoint(pivot, startAngle) },
                                                              { limit,
                                                                RadialBoundaryPoint(pivot, startAngle + limit) } };
            const Vec2 aCorners[4] = { { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f } };
            for (const Vec2& corner : aCorners)
            {
                if (corner.x == pivot.x && corner.y == pivot.y)
                {
                    continue;
                }
                float offset =
                    std::fmod(std::atan2(corner.y - pivot.y, corner.x - pivot.x) / DEG2RAD - startAngle, 360.0f);
                if (offset < 0.0f)
                {
                    offset += 360.0f;
                }
                if (offset > 0.0f && offset < limit)
                {
                    vBoundary.push_back({ offset, corner });
                }
            }
            std::sort(vBoundary.begin(), vBoundary.end(),
                      [](const auto& left, const auto& right)
                      {
                          return left.first < right.first;
                      });

            const float textureWidth = static_cast<float>(texture.width);
            const float textureHeight = static_cast<float>(texture.height);
            const auto toScreen = [&](const Vec2& unit)
            {
                return TransformCanvasPointToScreen(
                    transform, { content.x + unit.x * content.width, content.y + unit.y * content.height },
                    canvasHeight, originX, originY);
            };
            const auto toTexCoord = [&](const Vec2& unit)
            {
                return Vec2{ (source.x + unit.x * source.width) / textureWidth,
                             (source.y + (1.0f - unit.y) * source.height) / textureHeight };
            };
            const Vec2 pivotScreen = toScreen(pivot);
            const Vec2 pivotTexCoord = toTexCoord(pivot);
            for (size_t index = 0; index + 1 < vBoundary.size(); ++index)
            {
                const Vec2& first = vBoundary[index].second;
                const Vec2& second = vBoundary[index + 1].second;
                const Vec2 aPositions[4] = { pivotScreen, toScreen(first), toScreen(second), toScreen(second) };
                const Vec2 aTexCoords[4] = { pivotTexCoord, toTexCoord(first), toTexCoord(second), toTexCoord(second) };
                DrawTextureQuad(texture, aPositions, aTexCoords, tint);
            }
        }
    } // anonymous

    void DrawCanvasRect(const Mat4& transform, const Rectangle& rect, float canvasHeight, float originX, float originY,
                        Color color, bool rounded, float roundness, bool pixelPerfect)
    {
        Vec2 aCorners[4] = {
            TransformCanvasPointToScreen(transform, { 0.0f, 0.0f }, canvasHeight, originX, originY),
            TransformCanvasPointToScreen(transform, { rect.width, 0.0f }, canvasHeight, originX, originY),
            TransformCanvasPointToScreen(transform, { rect.width, rect.height }, canvasHeight, originX, originY),
            TransformCanvasPointToScreen(transform, { 0.0f, rect.height }, canvasHeight, originX, originY)
        };
        if (pixelPerfect)
        {
            for (Vec2& corner : aCorners)
            {
                corner.x = std::round(corner.x);
                corner.y = std::round(corner.y);
            }
        }
        const bool axisAligned = std::fabs(transform.m[1]) <= 1e-5f && std::fabs(transform.m[4]) <= 1e-5f;

        if (axisAligned)
        {
            const Rectangle bounds = SnapScreenBounds(aCorners);
            if (rounded && RoundedRadius(bounds, roundness) >= MIN_ROUNDED_RADIUS)
            {
                DrawRectangleRounded(bounds, roundness, 4, color);
            }
            else
            {
                DrawRectangleRec(bounds, color);
            }
            return;
        }

        DrawTriangle(aCorners[0], aCorners[1], aCorners[2], color);
        DrawTriangle(aCorners[0], aCorners[2], aCorners[3], color);
    }

    void DrawCanvasRectOutline(const Mat4& transform, const Rectangle& rect, float canvasHeight, float originX,
                               float originY, float thickness, Color color, bool rounded, bool pixelPerfect)
    {
        Vec2 aCorners[4] = {
            TransformCanvasPointToScreen(transform, { 0.0f, 0.0f }, canvasHeight, originX, originY),
            TransformCanvasPointToScreen(transform, { rect.width, 0.0f }, canvasHeight, originX, originY),
            TransformCanvasPointToScreen(transform, { rect.width, rect.height }, canvasHeight, originX, originY),
            TransformCanvasPointToScreen(transform, { 0.0f, rect.height }, canvasHeight, originX, originY)
        };
        if (pixelPerfect)
        {
            for (Vec2& corner : aCorners)
            {
                corner.x = std::round(corner.x);
                corner.y = std::round(corner.y);
            }
        }
        const bool axisAligned = std::fabs(transform.m[1]) <= 1e-5f && std::fabs(transform.m[4]) <= 1e-5f;

        if (axisAligned)
        {
            const Rectangle bounds = SnapScreenBounds(aCorners);
            const float stroke =
                std::min(std::max(1.0f, std::floor(thickness + 0.25f)), std::min(bounds.width, bounds.height) * 0.5f);
            if (stroke <= 0.0f)
            {
                return;
            }
            if (rounded && RoundedRadius(bounds, 0.2f) >= MIN_ROUNDED_RADIUS)
            {
                const float inset = stroke * 0.5f;
                DrawUiButtonRoundedOutline(
                    Rectangle{ bounds.x + inset, bounds.y + inset, bounds.width - stroke, bounds.height - stroke },
                    0.2f, stroke, color);
                return;
            }
            DrawRectangleRec({ bounds.x, bounds.y, bounds.width, stroke }, color);
            DrawRectangleRec({ bounds.x, bounds.y + bounds.height - stroke, bounds.width, stroke }, color);
            DrawRectangleRec({ bounds.x, bounds.y + stroke, stroke, bounds.height - stroke * 2.0f }, color);
            DrawRectangleRec(
                { bounds.x + bounds.width - stroke, bounds.y + stroke, stroke, bounds.height - stroke * 2.0f }, color);
            return;
        }

        for (int cornerIndex = 0; cornerIndex < 4; ++cornerIndex)
        {
            DrawLineEx(aCorners[cornerIndex], aCorners[(cornerIndex + 1) % 4], thickness, color);
        }
    }

    void DrawCanvasTexture(const Mat4& transform, const Rectangle& rect, float canvasHeight, float originX,
                           float originY, const Texture2D& texture, Color tint, const SImageDrawDesc& desc,
                           bool pixelPerfect)
    {
        if (texture.id == 0 || texture.width <= 0 || texture.height <= 0 || rect.width <= 0.0f || rect.height <= 0.0f)
        {
            return;
        }

        const float textureWidth = static_cast<float>(texture.width);
        const float textureHeight = static_cast<float>(texture.height);
        const float pixelsPerUnit = std::max(0.01f, desc.m_PixelsPerUnitMultiplier);
        const std::array<float, 4>& border = desc.m_aBorder;
        const bool hasBorder = border[0] > 0.0f || border[1] > 0.0f || border[2] > 0.0f || border[3] > 0.0f;
        if ((desc.m_ImageType == EUiImageType::SLICED || desc.m_ImageType == EUiImageType::TILED) && hasBorder)
        {
            const float leftSource = std::clamp(border[0], 0.0f, textureWidth);
            const float topSource = std::clamp(border[1], 0.0f, textureHeight);
            const float rightSource = std::clamp(border[2], 0.0f, textureWidth - leftSource);
            const float bottomSource = std::clamp(border[3], 0.0f, textureHeight - topSource);
            const float left = leftSource / pixelsPerUnit;
            const float right = rightSource / pixelsPerUnit;
            const float top = topSource / pixelsPerUnit;
            const float bottom = bottomSource / pixelsPerUnit;
            const float horizontalScale = left + right > rect.width ? rect.width / (left + right) : 1.0f;
            const float verticalScale = top + bottom > rect.height ? rect.height / (top + bottom) : 1.0f;
            const float aDestinationX[4] = { 0.0f, left * horizontalScale, rect.width - right * horizontalScale,
                                             rect.width };
            const float aDestinationY[4] = { 0.0f, bottom * verticalScale, rect.height - top * verticalScale,
                                             rect.height };
            const float aSourceX[4] = { 0.0f, leftSource, textureWidth - rightSource, textureWidth };
            const float aSourceY[4] = { textureHeight, textureHeight - bottomSource, topSource, 0.0f };

            for (int row = 0; row < 3; ++row)
            {
                for (int column = 0; column < 3; ++column)
                {
                    if (!desc.m_FillCenter && row == 1 && column == 1)
                    {
                        continue;
                    }
                    const float localWidth = aDestinationX[column + 1] - aDestinationX[column];
                    const float localHeight = aDestinationY[row + 1] - aDestinationY[row];
                    const Rectangle source = { aSourceX[column], aSourceY[row + 1],
                                               aSourceX[column + 1] - aSourceX[column],
                                               aSourceY[row] - aSourceY[row + 1] };
                    DrawCanvasTextureRegion(transform, aDestinationX[column], aDestinationY[row], localWidth,
                                            localHeight, canvasHeight, originX, originY, texture, source, tint,
                                            pixelPerfect);
                }
            }
            return;
        }

        if (desc.m_ImageType == EUiImageType::TILED)
        {
            const float tileWidth = textureWidth / pixelsPerUnit;
            const float tileHeight = textureHeight / pixelsPerUnit;
            for (float localY = 0.0f; localY < rect.height; localY += tileHeight)
            {
                const float height = std::min(tileHeight, rect.height - localY);
                for (float localX = 0.0f; localX < rect.width; localX += tileWidth)
                {
                    const float width = std::min(tileWidth, rect.width - localX);
                    const Rectangle source = { 0.0f, textureHeight - height * pixelsPerUnit, width * pixelsPerUnit,
                                               height * pixelsPerUnit };
                    DrawCanvasTextureRegion(transform, localX, localY, width, height, canvasHeight, originX, originY,
                                            texture, source, tint, pixelPerfect);
                }
            }
            return;
        }

        Rectangle content = { 0.0f, 0.0f, rect.width, rect.height };
        if (desc.m_PreserveAspect &&
            (desc.m_ImageType == EUiImageType::SIMPLE || desc.m_ImageType == EUiImageType::FILLED))
        {
            const float aspectScale = std::min(rect.width / textureWidth, rect.height / textureHeight);
            content.width = textureWidth * aspectScale;
            content.height = textureHeight * aspectScale;
            content.x = (rect.width - content.width) * 0.5f;
            content.y = (rect.height - content.height) * 0.5f;
        }

        Rectangle source = { 0.0f, 0.0f, textureWidth, textureHeight };
        if (desc.m_ImageType != EUiImageType::FILLED)
        {
            DrawCanvasTextureRegion(transform, content.x, content.y, content.width, content.height, canvasHeight,
                                    originX, originY, texture, source, tint, pixelPerfect);
            return;
        }

        const float amount = std::clamp(desc.m_FillAmount, 0.0f, 1.0f);
        if (amount <= 0.0f)
        {
            return;
        }
        if (desc.m_FillMethod == EUiFillMethod::HORIZONTAL)
        {
            const float width = content.width * amount;
            const float sourceWidth = textureWidth * amount;
            if (desc.m_FillOrigin == 1)
            {
                content.x += content.width - width;
                source.x = textureWidth - sourceWidth;
            }
            content.width = width;
            source.width = sourceWidth;
        }
        else if (desc.m_FillMethod == EUiFillMethod::VERTICAL)
        {
            const float height = content.height * amount;
            const float sourceHeight = textureHeight * amount;
            if (desc.m_FillOrigin == 1)
            {
                content.y += content.height - height;
            }
            else
            {
                source.y = textureHeight - sourceHeight;
            }
            content.height = height;
            source.height = sourceHeight;
        }
        else
        {
            DrawRadialFill(transform, content, canvasHeight, originX, originY, texture, source, tint, desc);
            return;
        }
        DrawCanvasTextureRegion(transform, content.x, content.y, content.width, content.height, canvasHeight, originX,
                                originY, texture, source, tint, pixelPerfect);
    }

    bool EnsureUiTexture(Texture2D& runtimeTexture, bool& textureLoaded, std::string& loadedTexturePath,
                         const std::string& texturePath)
    {
        if (loadedTexturePath == texturePath)
        {
            return textureLoaded && runtimeTexture.id != 0;
        }

        if (runtimeTexture.id != 0)
        {
            UnloadTexture(runtimeTexture);
            runtimeTexture = {};
        }
        textureLoaded = false;
        loadedTexturePath = texturePath;
        if (texturePath.empty())
        {
            return false;
        }

        runtimeTexture = LoadTexture(texturePath.c_str());
        if (runtimeTexture.id == 0)
        {
            TraceLog(LogLevel::Error, "UI",
                     TextFormat("[Canvas UI] Failed to load image texture: %s", texturePath.c_str()));
            return false;
        }
        STextureMeta meta;
        if (CTextureMetadataStore::Load(texturePath, meta))
        {
            CTextureMetadataStore::ApplyToTexture(runtimeTexture, meta);
        }

        textureLoaded = true;
        return true;
    }

    void CollectEffectPasses(const CEntity& entity, const Color& graphicColor, std::vector<SEffectPass>& vOutPasses)
    {
        const auto effectColor = [&graphicColor](const Color& color, bool useGraphicAlpha)
        {
            Color result = color;
            if (useGraphicAlpha)
            {
                result.a = static_cast<unsigned char>(static_cast<int>(color.a) * graphicColor.a / 255);
            }
            return result;
        };
        if (const CShadowComponent* pShadow = entity.Get<CShadowComponent>(); pShadow && pShadow->m_Enabled)
        {
            vOutPasses.push_back(
                { pShadow->m_EffectDistance, effectColor(pShadow->m_EffectColor, pShadow->m_UseGraphicAlpha) });
        }
        if (const COutlineComponent* pOutline = entity.Get<COutlineComponent>(); pOutline && pOutline->m_Enabled)
        {
            const Color color = effectColor(pOutline->m_EffectColor, pOutline->m_UseGraphicAlpha);
            const Vec2 distance = pOutline->m_EffectDistance;
            vOutPasses.push_back({ { distance.x, distance.y }, color });
            vOutPasses.push_back({ { distance.x, -distance.y }, color });
            vOutPasses.push_back({ { -distance.x, distance.y }, color });
            vOutPasses.push_back({ { -distance.x, -distance.y }, color });
            vOutPasses.push_back({ { distance.x, 0.0f }, color });
            vOutPasses.push_back({ { -distance.x, 0.0f }, color });
            vOutPasses.push_back({ { 0.0f, distance.y }, color });
            vOutPasses.push_back({ { 0.0f, -distance.y }, color });
        }
    }

    Mat4 OffsetTextPassInScreenPixels(const Mat4& transform, const Vec2& offset)
    {
        const auto snap = [](float value)
        {
            if (std::fabs(value) < 0.001f)
            {
                return 0.0f;
            }
            return std::copysign(std::max(1.0f, std::round(std::fabs(value))), value);
        };
        const float screenX = transform.m[0] * offset.x + transform.m[4] * offset.y;
        const float screenY = transform.m[1] * offset.x + transform.m[5] * offset.y;
        return Mat4::translation(snap(screenX), snap(screenY), 0.0f) * transform;
    }
} // quark::ui
