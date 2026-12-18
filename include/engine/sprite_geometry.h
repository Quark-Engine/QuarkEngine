#ifndef __ENGINE_SPRITE_GEOMETRY_H__
#define __ENGINE_SPRITE_GEOMETRY_H__

#include "QuarkCore/QuarkCore.hpp"
#include "assets/texture_metadata_store.h"

#include <array>
#include <vector>

namespace quark
{
    struct SSprite
    {
        Texture2D m_Texture = {};
        Rectangle m_Source = { 0.0f, 0.0f, 0.0f, 0.0f };
        Vec2 m_Size = { 1.0f, 1.0f };
        Vec2 m_Pivot = { 0.5f, 0.5f };
        bool m_IsValid = false;
    };

    namespace sprites
    {
        struct SSliceGrid
        {
            int m_Columns = 0;
            int m_Rows = 0;
            int m_CellWidth = 0;
            int m_CellHeight = 0;
        };

        SSliceGrid ComputeSliceGrid(const STextureMeta& meta, int textureWidth, int textureHeight);
        int CountSprites(const STextureMeta& meta, int textureWidth, int textureHeight);
        Rectangle SpriteSource(const STextureMeta& meta, int textureWidth, int textureHeight, int spriteIndex);
        SSprite MakeSprite(const Texture2D& texture, const STextureMeta& meta, int spriteIndex);
        Rectangle LocalBounds(const SSprite& sprite, bool flipX, bool flipY);
        std::array<Vec3, 4> WorldCorners(const SSprite& sprite, bool flipX, bool flipY, const Mat4& world);
        void AppendQuad(const SSprite& sprite, bool flipX, bool flipY, Color color, const Mat4& world,
                        std::vector<ColoredVertex3D>& vOutVertices);
        void AppendQuad(const SSprite& sprite, const std::array<Vec3, 4>& aCorners, bool flipX, bool flipY, Color color,
                        std::vector<ColoredVertex3D>& vOutVertices);
    } // sprites
} // quark

#endif // __ENGINE_SPRITE_GEOMETRY_H__
