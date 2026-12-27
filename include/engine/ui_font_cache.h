#ifndef __ENGINE_UI_FONT_CACHE_H__
#define __ENGINE_UI_FONT_CACHE_H__

#include "QuarkCore/QuarkCore.hpp"
#include "component.h"

#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace quark::ui
{
    struct SUiFontFace
    {
        const Font* m_pFont = nullptr;
        bool m_SyntheticBold = false;
    };

    class CUiFontCache
    {
    public:
        static CUiFontCache& Get();
        static float SnapFontSize(float fontSize);

        void SetSearchDirectory(const std::string& directory);
        const std::string& GetSearchDirectory() const
        {
            return m_SearchDirectory;
        }
        std::string ResolvePath(const std::string& requestedFont);
        SUiFontFace Acquire(const std::string& font, EUiTextFontStyle style, float fontSize);
        Color GetMaterialTint(const std::string& materialPath);
        void RequireGlyphs(const std::string& text);
        void ReloadOutdated();
        void Unload();

    private:
        struct SResolvedFont
        {
            std::string m_Path;
            bool m_SyntheticBold = false;
            bool m_SyntheticItalic = false;
        };

        CUiFontCache() = default;

        const std::vector<int>& GetCodepoints();
        void AddCodepointRange(int first, int last);
        const std::string& GetDefaultPath();
        const SResolvedFont& Resolve(const std::string& font, EUiTextFontStyle style);
        const Font* Load(const std::string& path, int atlasSize);
        void UnloadFonts();

        std::string m_SearchDirectory;
        std::string m_DefaultPath;
        std::string m_ResolvedProject;
        std::unordered_map<std::string, Font> m_Fonts;
        std::unordered_map<std::string, SResolvedFont> m_ResolvedFonts;
        std::unordered_map<std::string, Color> m_MaterialTints;
        std::vector<int> m_vCodepoints;
        std::unordered_set<int> m_KnownCodepoints;
        bool m_FontsOutdated = false;
    };
} // quark::ui

#endif // __ENGINE_UI_FONT_CACHE_H__
