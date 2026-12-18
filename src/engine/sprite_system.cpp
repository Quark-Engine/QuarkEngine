#include "engine/sprite_system.h"

#include "component.h"
#include "engine/asset_paths.h"
#include "engine/loading_progress.h"

#include <algorithm>
#include <cmath>

namespace quark
{
    namespace
    {
        constexpr int BUILTIN_TEXTURE_SIZE = 256;

        Image CreateBuiltInImage(const std::string& name)
        {
            const bool isCircle = name == CSpriteSystem::BUILTIN_SPRITES[1];
            const bool isTriangle = name == CSpriteSystem::BUILTIN_SPRITES[2];
            Image image = GenImageColor(BUILTIN_TEXTURE_SIZE, BUILTIN_TEXTURE_SIZE, WHITE);
            if (!image.data || (!isCircle && !isTriangle))
            {
                return image;
            }
            auto* pPixels = static_cast<unsigned char*>(image.data);
            const float size = static_cast<float>(BUILTIN_TEXTURE_SIZE);
            const float center = size * 0.5f;
            const float edgeLength = std::sqrt(size * size + center * center);
            for (int y = 0; y < BUILTIN_TEXTURE_SIZE; ++y)
            {
                for (int x = 0; x < BUILTIN_TEXTURE_SIZE; ++x)
                {
                    const float pixelX = static_cast<float>(x) + 0.5f;
                    const float pixelY = static_cast<float>(y) + 0.5f;
                    const float inside = isCircle ? center - std::hypot(pixelX - center, pixelY - center)
                                                  : (pixelY * center - std::fabs(pixelX - center) * size) / edgeLength;
                    const float alpha = std::clamp(inside + 0.5f, 0.0f, 1.0f);
                    pPixels[(y * BUILTIN_TEXTURE_SIZE + x) * 4 + 3] =
                        static_cast<unsigned char>(std::lround(alpha * 255.0f));
                }
            }
            return image;
        }
    } // anonymous

    CSpriteSystem& CSpriteSystem::Get()
    {
        static CSpriteSystem s_Instance;
        return s_Instance;
    }

    bool CSpriteSystem::IsBuiltIn(const std::string& path)
    {
        return std::find(BUILTIN_SPRITES.begin(), BUILTIN_SPRITES.end(), path) != BUILTIN_SPRITES.end();
    }

    SSprite CSpriteSystem::GetSprite(const std::string& path, int spriteIndex)
    {
        if (path.empty())
        {
            return {};
        }
        const SEntry& entry = Acquire(path);
        return sprites::MakeSprite(entry.m_Texture, entry.m_Meta, spriteIndex);
    }

    SSprite CSpriteSystem::GetSprite(const CSpriteRendererComponent& renderer)
    {
        return GetSprite(renderer.m_Sprite, renderer.m_SpriteIndex);
    }

    int CSpriteSystem::GetSpriteCount(const std::string& path)
    {
        if (path.empty())
        {
            return 0;
        }
        const SEntry& entry = Acquire(path);
        return entry.m_Texture.id != 0
            ? sprites::CountSprites(entry.m_Meta, entry.m_Texture.width, entry.m_Texture.height)
            : 0;
    }

    int CSpriteSystem::GetSheetColumns(const std::string& path)
    {
        if (path.empty())
        {
            return 0;
        }
        const SEntry& entry = Acquire(path);
        if (entry.m_Texture.id == 0)
        {
            return 0;
        }
        const int spriteCount = sprites::CountSprites(entry.m_Meta, entry.m_Texture.width, entry.m_Texture.height);
        const int columns =
            sprites::ComputeSliceGrid(entry.m_Meta, entry.m_Texture.width, entry.m_Texture.height).m_Columns;
        return spriteCount > 1 ? std::max(1, columns) : 1;
    }

    void CSpriteSystem::Invalidate()
    {
        m_ReloadPending = true;
    }

    void CSpriteSystem::ApplyPendingReload()
    {
        if (m_ReloadPending.exchange(false))
        {
            Shutdown();
        }
    }

    const CSpriteSystem::SEntry& CSpriteSystem::Acquire(const std::string& path)
    {
        if (const auto it = m_RequestedEntries.find(path); it != m_RequestedEntries.end())
        {
            return *it->second;
        }
        const bool builtIn = IsBuiltIn(path);
        const std::string resolvedPath = builtIn ? path : CAssetPaths::Get().Resolve(path);
        if (const auto it = m_Entries.find(resolvedPath); it != m_Entries.end())
        {
            m_RequestedEntries.emplace(path, &it->second);
            return it->second;
        }
        SEntry entry;
        if (builtIn)
        {
            Image image = CreateBuiltInImage(path);
            entry.m_Texture = LoadTextureFromImage(image);
            UnloadImage(image);
            entry.m_Meta.m_PixelsPerUnit = static_cast<float>(BUILTIN_TEXTURE_SIZE);
            entry.m_Meta.m_EnableMipMap = true;
            entry.m_Meta.m_FilterMode = 1;
        }
        else
        {
            CLoadingProgress::Get().Report(resolvedPath);
            entry.m_Texture = LoadTexture(resolvedPath.c_str());
            CTextureMetadataStore::Load(resolvedPath, entry.m_Meta);
            if (entry.m_Texture.id == 0)
            {
                TraceLog(LogLevel::Error, "Sprites",
                         TextFormat("[Sprite Renderer] Failed to load sprite: %s", path.c_str()));
            }
        }
        CTextureMetadataStore::ApplyToTexture(entry.m_Texture, entry.m_Meta);
        const SEntry& stored = m_Entries.emplace(resolvedPath, std::move(entry)).first->second;
        m_RequestedEntries.emplace(path, &stored);
        return stored;
    }

    void CSpriteSystem::Shutdown()
    {
        for (auto& [path, entry] : m_Entries)
        {
            if (entry.m_Texture.id != 0)
            {
                UnloadTexture(entry.m_Texture);
            }
        }
        m_Entries.clear();
        m_RequestedEntries.clear();
        ++m_Generation;
    }
} // quark
