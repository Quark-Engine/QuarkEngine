#include "engine/ui_font_cache.h"

#include "engine/asset_paths.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string_view>
#include <system_error>

namespace quark::ui
{
    namespace
    {
        constexpr const char* DEFAULT_FONT_FILE = "Rubik-Regular.ttf";
        constexpr const char* ITALIC_SUFFIX = "|italic";
        constexpr int ALPHABET_BLOCK_SIZE = 128;
        constexpr int IDEOGRAPH_START = 0x2E80;
        constexpr float EXACT_FONT_ATLAS_LIMIT = 40.0f;
        constexpr std::array<int, 4> A_LARGE_FONT_ATLAS_SIZES = { 44, 48, 56, 64 };

        int PickFontAtlasSize(float fontSize)
        {
            if (fontSize <= EXACT_FONT_ATLAS_LIMIT)
            {
                return static_cast<int>(CUiFontCache::SnapFontSize(fontSize));
            }
            const int requested = static_cast<int>(std::ceil(fontSize - 0.25f));
            for (int size : A_LARGE_FONT_ATLAS_SIZES)
            {
                if (size >= requested)
                {
                    return size;
                }
            }
            return A_LARGE_FONT_ATLAS_SIZES.back();
        }

        std::string ToLowerCopy(const std::string& input)
        {
            std::string out = input;
            for (char& ch : out)
            {
                ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            }
            return out;
        }

        std::string FindResourcePath(const std::string& path)
        {
            constexpr std::string_view RESOURCES = "/resources/";
            const std::string normalized = std::filesystem::path(path).generic_string();
            const size_t position = normalized.rfind(RESOURCES);
            return position == std::string::npos ? normalized : normalized.substr(position + RESOURCES.size());
        }

        std::string FindFileName(const std::string& path)
        {
            const size_t position = path.find_last_of("/\\");
            return position == std::string::npos ? path : path.substr(position + 1);
        }

        std::string FindStyledSiblingFontPath(const std::string& basePath, EUiTextFontStyle style, bool& outFoundBold,
                                              bool& outFoundItalic)
        {
            outFoundBold = false;
            outFoundItalic = false;
            if (basePath.empty() || style == EUiTextFontStyle::NORMAL)
            {
                return basePath;
            }

            const std::filesystem::path fsBase(basePath);
            const std::filesystem::path parentDir = fsBase.parent_path();
            const std::string ext = fsBase.extension().string();
            std::string stem = fsBase.stem().string();
            const std::string lowerStem = ToLowerCopy(stem);
            if (lowerStem.size() > 8 && lowerStem.substr(lowerStem.size() - 8) == "-regular")
            {
                stem = stem.substr(0, stem.size() - 8);
            }

            const auto tryCandidates = [&](const std::vector<std::string>& vSuffixes) -> std::string
            {
                std::error_code ec;
                for (const std::string& suffix : vSuffixes)
                {
                    const std::filesystem::path candidate = parentDir / (stem + suffix + ext);
                    if (std::filesystem::exists(candidate, ec) && !ec)
                    {
                        return candidate.string();
                    }
                }
                return {};
            };

            if (style == EUiTextFontStyle::BOLD_ITALIC)
            {
                const std::string bi = tryCandidates({ "-BoldItalic", "bi", "z", "_bi" });
                if (!bi.empty())
                {
                    outFoundBold = true;
                    outFoundItalic = true;
                    return bi;
                }
                const std::string italicOnly = tryCandidates({ "-Italic", "-Oblique", "i", "_i" });
                if (!italicOnly.empty())
                {
                    outFoundItalic = true;
                    return italicOnly;
                }
                const std::string boldOnly = tryCandidates({ "-Bold", "bd", "b", "_b" });
                if (!boldOnly.empty())
                {
                    outFoundBold = true;
                    return boldOnly;
                }
            }
            else if (style == EUiTextFontStyle::BOLD)
            {
                const std::string boldOnly = tryCandidates({ "-Bold", "bd", "b", "_b" });
                if (!boldOnly.empty())
                {
                    outFoundBold = true;
                    return boldOnly;
                }
            }
            else if (style == EUiTextFontStyle::ITALIC)
            {
                const std::string italicOnly = tryCandidates({ "-Italic", "-Oblique", "i", "_i" });
                if (!italicOnly.empty())
                {
                    outFoundItalic = true;
                    return italicOnly;
                }
            }
            return basePath;
        }
    } // anonymous

    CUiFontCache& CUiFontCache::Get()
    {
        static CUiFontCache s_Instance;
        return s_Instance;
    }

    float CUiFontCache::SnapFontSize(float fontSize)
    {
        return fontSize <= EXACT_FONT_ATLAS_LIMIT ? std::max(1.0f, std::round(fontSize)) : fontSize;
    }

    void CUiFontCache::SetSearchDirectory(const std::string& directory)
    {
        m_SearchDirectory = directory;
        m_DefaultPath.clear();
        m_ResolvedFonts.clear();
    }

    void CUiFontCache::AddCodepointRange(int first, int last)
    {
        for (int codepoint = first; codepoint <= last; ++codepoint)
        {
            if (m_KnownCodepoints.insert(codepoint).second)
            {
                m_vCodepoints.push_back(codepoint);
            }
        }
    }

    const std::vector<int>& CUiFontCache::GetCodepoints()
    {
        if (m_vCodepoints.empty())
        {
            AddCodepointRange(32, 126);
            AddCodepointRange(160, 255);
            AddCodepointRange(0x0400, 0x04FF);
        }
        return m_vCodepoints;
    }

    const std::string& CUiFontCache::GetDefaultPath()
    {
        if (!m_DefaultPath.empty())
        {
            return m_DefaultPath;
        }
        std::vector<std::string> vCandidates;
        if (!m_SearchDirectory.empty())
        {
            vCandidates.push_back((std::filesystem::path(m_SearchDirectory) / DEFAULT_FONT_FILE).string());
        }
        for (const char* pDirectory : { "assets/font/", "resources/", "font/", "../assets/font/", "../../assets/font/",
                                        "../../../assets/font/" })
        {
            vCandidates.push_back(std::string(pDirectory) + DEFAULT_FONT_FILE);
        }
        std::error_code error;
        for (const std::string& candidate : vCandidates)
        {
            if (std::filesystem::exists(candidate, error) && !error)
            {
                m_DefaultPath = candidate;
                break;
            }
        }
        return m_DefaultPath;
    }

    std::string CUiFontCache::ResolvePath(const std::string& requestedFont)
    {
        const std::string lowerReq = ToLowerCopy(requestedFont);
        if (requestedFont.empty() || lowerReq == "default" || lowerReq == "default (rubik)" ||
            lowerReq == "rubik-regular")
        {
            return GetDefaultPath();
        }

        std::error_code ec;
        if (std::filesystem::exists(requestedFont, ec) && !ec)
        {
            return requestedFont;
        }

        const std::string projectFont = CAssetPaths::Get().Resolve(FindResourcePath(requestedFont));
        if (std::filesystem::is_regular_file(projectFont, ec))
        {
            return projectFont;
        }

        if (!m_SearchDirectory.empty())
        {
            const std::filesystem::path packagedFont =
                std::filesystem::path(m_SearchDirectory) / FindFileName(requestedFont);
            if (std::filesystem::is_regular_file(packagedFont, ec))
            {
                return packagedFont.string();
            }
            const std::filesystem::path runtimeCandidate = std::filesystem::path(m_SearchDirectory) / requestedFont;
            if (std::filesystem::exists(runtimeCandidate, ec) && !ec)
            {
                return runtimeCandidate.string();
            }
            const std::filesystem::path runtimeTtfCandidate =
                std::filesystem::path(m_SearchDirectory) / (requestedFont + ".ttf");
            if (std::filesystem::exists(runtimeTtfCandidate, ec) && !ec)
            {
                return runtimeTtfCandidate.string();
            }
        }

        const char* apSearchPrefixes[] = { "assets/font/", "assets/fonts/",   "resources/",
                                           "font/",        "../assets/font/", "../../assets/font/" };
        for (const char* pPrefix : apSearchPrefixes)
        {
            const std::string candidate = std::string(pPrefix) + requestedFont;
            if (std::filesystem::exists(candidate, ec) && !ec)
            {
                return candidate;
            }
            const std::string ttfCandidate = candidate + ".ttf";
            if (std::filesystem::exists(ttfCandidate, ec) && !ec)
            {
                return ttfCandidate;
            }
            const std::string otfCandidate = candidate + ".otf";
            if (std::filesystem::exists(otfCandidate, ec) && !ec)
            {
                return otfCandidate;
            }
        }

#ifdef _WIN32
        const char* pWinDir = std::getenv("WINDIR");
        const std::string winFontsDir =
            (pWinDir && pWinDir[0] != '\0') ? (std::string(pWinDir) + "\\Fonts\\") : "C:\\Windows\\Fonts\\";
        const std::string winCandidate = winFontsDir + requestedFont;
        if (std::filesystem::exists(winCandidate, ec) && !ec)
        {
            return winCandidate;
        }
        if (std::filesystem::exists(winCandidate + ".ttf", ec) && !ec)
        {
            return winCandidate + ".ttf";
        }
        if (std::filesystem::exists(winCandidate + ".otf", ec) && !ec)
        {
            return winCandidate + ".otf";
        }
#endif

        return GetDefaultPath();
    }

    const CUiFontCache::SResolvedFont& CUiFontCache::Resolve(const std::string& font, EUiTextFontStyle style)
    {
        if (m_ResolvedProject != CAssetPaths::Get().GetProjectRoot())
        {
            m_ResolvedProject = CAssetPaths::Get().GetProjectRoot();
            m_ResolvedFonts.clear();
        }
        const std::string key = font + "#" + std::to_string(static_cast<int>(style));
        const auto it = m_ResolvedFonts.find(key);
        if (it != m_ResolvedFonts.end())
        {
            return it->second;
        }
        const bool wantsBold = style == EUiTextFontStyle::BOLD || style == EUiTextFontStyle::BOLD_ITALIC;
        const bool wantsItalic = style == EUiTextFontStyle::ITALIC || style == EUiTextFontStyle::BOLD_ITALIC;
        bool foundBold = false;
        bool foundItalic = false;
        SResolvedFont resolved;
        resolved.m_Path = FindStyledSiblingFontPath(ResolvePath(font), style, foundBold, foundItalic);
        resolved.m_SyntheticBold = wantsBold && !foundBold;
        resolved.m_SyntheticItalic = wantsItalic && !foundItalic;
        return m_ResolvedFonts.emplace(key, std::move(resolved)).first->second;
    }

    const Font* CUiFontCache::Load(const std::string& path, int atlasSize)
    {
        if (path.empty() || !IsWindowReady())
        {
            return nullptr;
        }
        const std::string key = path + "@" + std::to_string(atlasSize);
        auto it = m_Fonts.find(key);
        if (it == m_Fonts.end())
        {
            const std::vector<int>& vCodepoints = GetCodepoints();
            const Font font =
                LoadFontEx(path.c_str(), atlasSize, vCodepoints.data(), static_cast<int>(vCodepoints.size()));
            if (font.texture.id != 0)
            {
                SetTextureFilter(font.texture, TEXTURE_FILTER_BILINEAR);
            }
            it = m_Fonts.emplace(key, font).first;
        }
        return it->second.texture.id != 0 && it->second.glyphCount > 0 ? &it->second : nullptr;
    }

    SUiFontFace CUiFontCache::Acquire(const std::string& font, EUiTextFontStyle style, float fontSize)
    {
        const SResolvedFont& resolved = Resolve(font, style);
        const int atlasSize = PickFontAtlasSize(fontSize);
        SUiFontFace face;
        face.m_SyntheticBold = resolved.m_SyntheticBold;
        if (resolved.m_SyntheticItalic)
        {
            face.m_pFont = Load(resolved.m_Path + ITALIC_SUFFIX, atlasSize);
        }
        if (!face.m_pFont)
        {
            face.m_pFont = Load(resolved.m_Path, atlasSize);
        }
        if (!face.m_pFont)
        {
            face.m_pFont = Load(GetDefaultPath(), atlasSize);
        }
        return face;
    }

    Color CUiFontCache::GetMaterialTint(const std::string& materialPath)
    {
        if (materialPath.empty() || materialPath == "None" || materialPath == "None (Material)")
        {
            return WHITE;
        }

        auto it = m_MaterialTints.find(materialPath);
        if (it != m_MaterialTints.end())
        {
            return it->second;
        }

        Color tint = WHITE;
        std::error_code ec;
        if (std::filesystem::exists(materialPath, ec) && !ec)
        {
            std::ifstream file(materialPath);
            std::string line;
            float kdR = 1.0f;
            float kdG = 1.0f;
            float kdB = 1.0f;
            float alpha = 1.0f;
            while (std::getline(file, line))
            {
                std::istringstream iss(line);
                std::string token;
                if (!(iss >> token))
                {
                    continue;
                }
                if (token == "Kd")
                {
                    iss >> kdR >> kdG >> kdB;
                }
                else if (token == "d")
                {
                    iss >> alpha;
                }
            }
            tint.r = static_cast<unsigned char>(std::clamp(static_cast<int>(std::lround(kdR * 255.0f)), 0, 255));
            tint.g = static_cast<unsigned char>(std::clamp(static_cast<int>(std::lround(kdG * 255.0f)), 0, 255));
            tint.b = static_cast<unsigned char>(std::clamp(static_cast<int>(std::lround(kdB * 255.0f)), 0, 255));
            tint.a = static_cast<unsigned char>(std::clamp(static_cast<int>(std::lround(alpha * 255.0f)), 0, 255));
        }

        m_MaterialTints.emplace(materialPath, tint);
        return tint;
    }

    void CUiFontCache::RequireGlyphs(const std::string& text)
    {
        GetCodepoints();
        size_t position = 0;
        while (position < text.size())
        {
            if (static_cast<unsigned char>(text[position]) < 0x80)
            {
                ++position;
                continue;
            }
            int byteCount = 1;
            const int codepoint = GetCodepointNext(text.c_str() + position, &byteCount);
            position += static_cast<size_t>(std::max(1, byteCount));
            if (m_KnownCodepoints.contains(codepoint))
            {
                continue;
            }
            const bool alphabet = codepoint < IDEOGRAPH_START;
            const int first = alphabet ? codepoint - codepoint % ALPHABET_BLOCK_SIZE : codepoint;
            AddCodepointRange(std::max(160, first), alphabet ? first + ALPHABET_BLOCK_SIZE - 1 : codepoint);
            m_KnownCodepoints.insert(codepoint);
            m_FontsOutdated = true;
        }
    }

    void CUiFontCache::ReloadOutdated()
    {
        if (m_FontsOutdated)
        {
            m_FontsOutdated = false;
            UnloadFonts();
        }
    }

    void CUiFontCache::UnloadFonts()
    {
        if (IsWindowReady())
        {
            for (const auto& [key, font] : m_Fonts)
            {
                if (font.texture.id != 0)
                {
                    UnloadFont(font);
                }
            }
        }
        m_Fonts.clear();
    }

    void CUiFontCache::Unload()
    {
        UnloadFonts();
        m_ResolvedFonts.clear();
        m_MaterialTints.clear();
    }
} // quark::ui
