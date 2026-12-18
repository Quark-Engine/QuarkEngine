#include "engine/sprite_geometry.h"

#include <algorithm>

namespace quark::sprites
{
    namespace
    {
        constexpr int SPRITE_MODE_MULTIPLE = 2;
        constexpr int SLICE_BY_CELL_COUNT = 1;
        constexpr float TEXEL_INSET = 0.01f;

        int CountCells(int length, int cellSize, int padding)
        {
            return length >= cellSize ? (length + padding) / (cellSize + padding) : 0;
        }

        int SplitLength(int length, int count, int padding)
        {
            return std::max(0, (length - padding * (count - 1)) / count);
        }
    } // anonymous

    SSliceGrid ComputeSliceGrid(const STextureMeta& meta, int textureWidth, int textureHeight)
    {
        SSliceGrid grid;
        const int width = textureWidth - std::max(0, meta.m_SliceOffsetX);
        const int height = textureHeight - std::max(0, meta.m_SliceOffsetY);
        const int paddingX = std::max(0, meta.m_SlicePaddingX);
        const int paddingY = std::max(0, meta.m_SlicePaddingY);
        if (meta.m_SliceType == SLICE_BY_CELL_COUNT)
        {
            grid.m_Columns = std::max(1, meta.m_SliceColumns);
            grid.m_Rows = std::max(1, meta.m_SliceRows);
            grid.m_CellWidth = SplitLength(width, grid.m_Columns, paddingX);
            grid.m_CellHeight = SplitLength(height, grid.m_Rows, paddingY);
        }
        else
        {
            grid.m_CellWidth = std::max(1, meta.m_CellWidth);
            grid.m_CellHeight = std::max(1, meta.m_CellHeight);
            grid.m_Columns = CountCells(width, grid.m_CellWidth, paddingX);
            grid.m_Rows = CountCells(height, grid.m_CellHeight, paddingY);
        }
        if (grid.m_Columns <= 0 || grid.m_Rows <= 0 || grid.m_CellWidth <= 0 || grid.m_CellHeight <= 0)
        {
            return {};
        }
        return grid;
    }

    int CountSprites(const STextureMeta& meta, int textureWidth, int textureHeight)
    {
        if (meta.m_SpriteMode != SPRITE_MODE_MULTIPLE)
        {
            return 1;
        }
        const SSliceGrid grid = ComputeSliceGrid(meta, textureWidth, textureHeight);
        return std::max(1, grid.m_Columns * grid.m_Rows);
    }

    Rectangle SpriteSource(const STextureMeta& meta, int textureWidth, int textureHeight, int spriteIndex)
    {
        const Rectangle whole = { 0.0f, 0.0f, static_cast<float>(textureWidth), static_cast<float>(textureHeight) };
        if (meta.m_SpriteMode != SPRITE_MODE_MULTIPLE)
        {
            return whole;
        }
        const SSliceGrid grid = ComputeSliceGrid(meta, textureWidth, textureHeight);
        const int count = grid.m_Columns * grid.m_Rows;
        if (count <= 0)
        {
            return whole;
        }
        const int index = std::clamp(spriteIndex, 0, count - 1);
        const int stepX = grid.m_CellWidth + std::max(0, meta.m_SlicePaddingX);
        const int stepY = grid.m_CellHeight + std::max(0, meta.m_SlicePaddingY);
        return { static_cast<float>(std::max(0, meta.m_SliceOffsetX) + index % grid.m_Columns * stepX),
                 static_cast<float>(std::max(0, meta.m_SliceOffsetY) + index / grid.m_Columns * stepY),
                 static_cast<float>(grid.m_CellWidth), static_cast<float>(grid.m_CellHeight) };
    }

    SSprite MakeSprite(const Texture2D& texture, const STextureMeta& meta, int spriteIndex)
    {
        SSprite sprite;
        if (texture.id == 0 || texture.width <= 0 || texture.height <= 0)
        {
            return sprite;
        }
        const float pixelsPerUnit = std::max(0.001f, meta.m_PixelsPerUnit);
        sprite.m_Texture = texture;
        sprite.m_Source = SpriteSource(meta, texture.width, texture.height, spriteIndex);
        sprite.m_Size = { sprite.m_Source.width / pixelsPerUnit, sprite.m_Source.height / pixelsPerUnit };
        sprite.m_Pivot = { meta.m_PivotX, meta.m_PivotY };
        sprite.m_IsValid = true;
        return sprite;
    }

    Rectangle LocalBounds(const SSprite& sprite, bool flipX, bool flipY)
    {
        const float pivotX = flipX ? 1.0f - sprite.m_Pivot.x : sprite.m_Pivot.x;
        const float pivotY = flipY ? 1.0f - sprite.m_Pivot.y : sprite.m_Pivot.y;
        return { -pivotX * sprite.m_Size.x, -pivotY * sprite.m_Size.y, sprite.m_Size.x, sprite.m_Size.y };
    }

    std::array<Vec3, 4> WorldCorners(const SSprite& sprite, bool flipX, bool flipY, const Mat4& world)
    {
        const Rectangle bounds = LocalBounds(sprite, flipX, flipY);
        const float right = bounds.x + bounds.width;
        const float top = bounds.y + bounds.height;
        return { Vec3(world * Vec3{ bounds.x, bounds.y, 0.0f }), Vec3(world * Vec3{ right, bounds.y, 0.0f }),
                 Vec3(world * Vec3{ right, top, 0.0f }), Vec3(world * Vec3{ bounds.x, top, 0.0f }) };
    }

    void AppendQuad(const SSprite& sprite, bool flipX, bool flipY, Color color, const Mat4& world,
                    std::vector<ColoredVertex3D>& vOutVertices)
    {
        if (sprite.m_IsValid)
        {
            AppendQuad(sprite, WorldCorners(sprite, flipX, flipY, world), flipX, flipY, color, vOutVertices);
        }
    }

    void AppendQuad(const SSprite& sprite, const std::array<Vec3, 4>& aCorners, bool flipX, bool flipY, Color color,
                    std::vector<ColoredVertex3D>& vOutVertices)
    {
        if (!sprite.m_IsValid)
        {
            return;
        }
        const float textureWidth = static_cast<float>(sprite.m_Texture.width);
        const float textureHeight = static_cast<float>(sprite.m_Texture.height);
        float left = (sprite.m_Source.x + TEXEL_INSET) / textureWidth;
        float right = (sprite.m_Source.x + sprite.m_Source.width - TEXEL_INSET) / textureWidth;
        float top = (sprite.m_Source.y + TEXEL_INSET) / textureHeight;
        float bottom = (sprite.m_Source.y + sprite.m_Source.height - TEXEL_INSET) / textureHeight;
        if (flipX)
        {
            std::swap(left, right);
        }
        if (flipY)
        {
            std::swap(top, bottom);
        }
        const std::array<Vec2, 4> aTexCoords = { Vec2{ left, bottom }, Vec2{ right, bottom }, Vec2{ right, top },
                                                 Vec2{ left, top } };
        for (const size_t corner : { 0, 1, 2, 0, 2, 3 })
        {
            vOutVertices.push_back({ aCorners[corner], aTexCoords[corner], color });
        }
    }
} // quark::sprites
