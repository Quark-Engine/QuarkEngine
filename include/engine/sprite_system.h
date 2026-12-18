#ifndef __ENGINE_SPRITE_SYSTEM_H__
#define __ENGINE_SPRITE_SYSTEM_H__

#include "QuarkCore/QuarkCore.hpp"
#include "assets/texture_metadata_store.h"
#include "engine/sprite_geometry.h"

#include <array>
#include <atomic>
#include <string>
#include <unordered_map>

class CSpriteRendererComponent;

namespace quark
{
    class CSpriteSystem
    {
    public:
        static constexpr std::array<const char*, 3> BUILTIN_SPRITES = { "Square", "Circle", "Triangle" };

        static CSpriteSystem& Get();
        static bool IsBuiltIn(const std::string& path);

        SSprite GetSprite(const std::string& path, int spriteIndex);
        SSprite GetSprite(const CSpriteRendererComponent& renderer);
        int GetSpriteCount(const std::string& path);
        int GetSheetColumns(const std::string& path);
        void Invalidate();
        void ApplyPendingReload();
        void Shutdown();

    private:
        struct SEntry
        {
            Texture2D m_Texture = {};
            STextureMeta m_Meta;
        };

        const SEntry& Acquire(const std::string& path);

        std::unordered_map<std::string, SEntry> m_Entries;
        std::atomic<bool> m_ReloadPending = false;
    };
} // quark

#endif // __ENGINE_SPRITE_SYSTEM_H__
