#include "gui/gui_renderer_bridge.h"

#include "component.h"
#include "entity.h"
#include "scene.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_map>
#include <vector>

namespace quark
{
    namespace gui
    {
        namespace
        {
            struct SCachedFontEntry
            {
                Font m_Font = {};
                bool m_Valid = false;
            };

            struct SResolvedFontInfo
            {
                std::string m_StyledPath;
                bool m_FoundBold = false;
                bool m_FoundItalic = false;
            };

            static Font s_GuiFont = {};
            static bool s_GuiFontLoaded = false;
            static bool s_GuiFontAttempted = false;
            static std::unordered_map<std::string, SResolvedFontInfo> s_FontResolutionCache;
            static std::string s_DefaultFontPath;
            static std::unordered_map<std::string, SCachedFontEntry> s_FontCache;
            static std::unordered_map<std::string, Color> s_MaterialTintCache;
            static const Font* s_pActiveFont = nullptr;
            static std::string s_ActiveFontKey;
            static bool s_ActiveSyntheticBold = false;
            static Color s_ActiveMaterialTint = { 255, 255, 255, 255 };
            static bool s_BackendInstalled = false;
            static const Camera2D* s_pGuiScissorCamera2D = nullptr;

            constexpr int BASE_FONT_ATLAS_SIZE = 48;
            constexpr float EXACT_FONT_ATLAS_LIMIT = 40.0f;
            constexpr std::array<int, 4> LARGE_FONT_ATLAS_SIZES = { 44, 48, 56, 64 };

            float SnapFontSize(float fontSize)
            {
                return fontSize <= EXACT_FONT_ATLAS_LIMIT ? std::max(1.0f, std::round(fontSize)) : fontSize;
            }

            int PickFontAtlasSize(float fontSize)
            {
                if (fontSize <= EXACT_FONT_ATLAS_LIMIT)
                {
                    return static_cast<int>(SnapFontSize(fontSize));
                }
                const int requested = static_cast<int>(std::ceil(fontSize - 0.25f));
                for (int size : LARGE_FONT_ATLAS_SIZES)
                {
                    if (size >= requested)
                    {
                        return size;
                    }
                }
                return LARGE_FONT_ATLAS_SIZES.back();
            }

            const std::vector<int>& GetGuiCodepoints()
            {
                static std::vector<int> s_vCodepoints;
                if (s_vCodepoints.empty())
                {
                    s_vCodepoints.reserve(450);
                    for (int cp = 32; cp <= 126; ++cp)
                    {
                        s_vCodepoints.push_back(cp);
                    }
                    for (int cp = 160; cp <= 255; ++cp)
                    {
                        s_vCodepoints.push_back(cp);
                    }
                    for (int cp = 0x0400; cp <= 0x04FF; ++cp)
                    {
                        s_vCodepoints.push_back(cp);
                    }
                }
                return s_vCodepoints;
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

            static std::string s_RuntimeFontDirectory;

            void EnsureGuiFontLoaded()
            {
                if (s_GuiFontAttempted || !IsWindowReady())
                {
                    return;
                }
                s_GuiFontAttempted = true;

                std::vector<std::string> vCandidatePaths;
                if (!s_RuntimeFontDirectory.empty())
                {
                    vCandidatePaths.push_back(
                        (std::filesystem::path(s_RuntimeFontDirectory) / "Rubik-Regular.ttf").string());
                }
                vCandidatePaths.push_back("assets/font/Rubik-Regular.ttf");
                vCandidatePaths.push_back("resources/Rubik-Regular.ttf");
                vCandidatePaths.push_back("font/Rubik-Regular.ttf");
                vCandidatePaths.push_back("../assets/font/Rubik-Regular.ttf");
                vCandidatePaths.push_back("../../assets/font/Rubik-Regular.ttf");
                vCandidatePaths.push_back("../../../assets/font/Rubik-Regular.ttf");

                std::string foundPath;
                std::error_code ec;
                for (const std::string& candidate : vCandidatePaths)
                {
                    if (std::filesystem::exists(candidate, ec) && !ec)
                    {
                        foundPath = candidate;
                        break;
                    }
                }

                if (foundPath.empty())
                {
                    return;
                }

                s_DefaultFontPath = foundPath;
                const std::vector<int>& vCodepoints = GetGuiCodepoints();
                s_GuiFont = LoadFontEx(foundPath.c_str(), BASE_FONT_ATLAS_SIZE, vCodepoints.data(),
                                       static_cast<int>(vCodepoints.size()));
                if (s_GuiFont.texture.id != 0 && s_GuiFont.glyphCount > 0)
                {
                    SetTextureFilter(s_GuiFont.texture, TEXTURE_FILTER_BILINEAR);
                    s_GuiFontLoaded = true;
                }
            }

            std::string ResolveBaseFontPath(const std::string& requestedFont)
            {
                EnsureGuiFontLoaded();
                const std::string lowerReq = ToLowerCopy(requestedFont);
                if (requestedFont.empty() || lowerReq == "default" || lowerReq == "default (rubik)" ||
                    lowerReq == "rubik-regular")
                {
                    return s_DefaultFontPath;
                }

                std::error_code ec;
                if (std::filesystem::exists(requestedFont, ec) && !ec)
                {
                    return requestedFont;
                }

                if (!s_RuntimeFontDirectory.empty())
                {
                    const std::filesystem::path runtimeCandidate =
                        std::filesystem::path(s_RuntimeFontDirectory) / requestedFont;
                    if (std::filesystem::exists(runtimeCandidate, ec) && !ec)
                    {
                        return runtimeCandidate.string();
                    }
                    const std::filesystem::path runtimeTtfCandidate =
                        std::filesystem::path(s_RuntimeFontDirectory) / (requestedFont + ".ttf");
                    if (std::filesystem::exists(runtimeTtfCandidate, ec) && !ec)
                    {
                        return runtimeTtfCandidate.string();
                    }
                }

                const char* aSearchPrefixes[] = { "assets/font/", "assets/fonts/",   "resources/",
                                                  "font/",        "../assets/font/", "../../assets/font/" };
                for (const char* pPrefix : aSearchPrefixes)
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

                return s_DefaultFontPath;
            }

            std::string FindStyledSiblingFontPath(const std::string& basePath, int fontStyle, bool& outFoundBold,
                                                  bool& outFoundItalic)
            {
                outFoundBold = false;
                outFoundItalic = false;
                if (basePath.empty() || fontStyle <= 0)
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

                auto tryCandidates = [&](const std::vector<std::string>& vSuffixes) -> std::string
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

                if (fontStyle == 3)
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
                else if (fontStyle == 1)
                {
                    const std::string boldOnly = tryCandidates({ "-Bold", "bd", "b", "_b" });
                    if (!boldOnly.empty())
                    {
                        outFoundBold = true;
                        return boldOnly;
                    }
                }
                else if (fontStyle == 2)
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

            const Font* GetOrLoadCachedFont(const std::string& fontPath, int atlasSize = BASE_FONT_ATLAS_SIZE)
            {
                if (fontPath.empty() || !IsWindowReady())
                {
                    return s_GuiFontLoaded ? &s_GuiFont : nullptr;
                }
                if (fontPath == s_DefaultFontPath && atlasSize == BASE_FONT_ATLAS_SIZE && s_GuiFontLoaded)
                {
                    return &s_GuiFont;
                }

                const std::string cacheKey =
                    atlasSize == BASE_FONT_ATLAS_SIZE ? fontPath : fontPath + "@" + std::to_string(atlasSize);
                auto it = s_FontCache.find(cacheKey);
                if (it != s_FontCache.end())
                {
                    return it->second.m_Valid ? &it->second.m_Font : (s_GuiFontLoaded ? &s_GuiFont : nullptr);
                }

                const std::vector<int>& vCodepoints = GetGuiCodepoints();
                SCachedFontEntry entry;
                entry.m_Font =
                    LoadFontEx(fontPath.c_str(), atlasSize, vCodepoints.data(), static_cast<int>(vCodepoints.size()));
                if (entry.m_Font.texture.id != 0 && entry.m_Font.glyphCount > 0)
                {
                    SetTextureFilter(entry.m_Font.texture, TEXTURE_FILTER_BILINEAR);
                    entry.m_Valid = true;
                }
                auto inserted = s_FontCache.emplace(cacheKey, entry);
                return inserted.first->second.m_Valid ? &inserted.first->second.m_Font
                                                      : (s_GuiFontLoaded ? &s_GuiFont : nullptr);
            }

            Color ResolveMaterialTint(const std::string& materialPath)
            {
                if (materialPath.empty() || materialPath == "None" || materialPath == "None (Material)")
                {
                    return { 255, 255, 255, 255 };
                }

                auto it = s_MaterialTintCache.find(materialPath);
                if (it != s_MaterialTintCache.end())
                {
                    return it->second;
                }

                Color tint = { 255, 255, 255, 255 };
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
                    tint.r =
                        static_cast<unsigned char>(std::clamp(static_cast<int>(std::lround(kdR * 255.0f)), 0, 255));
                    tint.g =
                        static_cast<unsigned char>(std::clamp(static_cast<int>(std::lround(kdG * 255.0f)), 0, 255));
                    tint.b =
                        static_cast<unsigned char>(std::clamp(static_cast<int>(std::lround(kdB * 255.0f)), 0, 255));
                    tint.a =
                        static_cast<unsigned char>(std::clamp(static_cast<int>(std::lround(alpha * 255.0f)), 0, 255));
                }

                s_MaterialTintCache.emplace(materialPath, tint);
                return tint;
            }

            void BridgeSetTextContext(const char* pFontPath, int fontStyle, const char* pMaterialPath)
            {
                EnsureGuiFontLoaded();
                const std::string fontKey = (pFontPath ? pFontPath : "") + std::string("#") + std::to_string(fontStyle);
                auto resIt = s_FontResolutionCache.find(fontKey);
                if (resIt == s_FontResolutionCache.end())
                {
                    const std::string basePath = ResolveBaseFontPath(pFontPath ? pFontPath : "");
                    bool foundBold = false;
                    bool foundItalic = false;
                    std::string styledPath = FindStyledSiblingFontPath(basePath, fontStyle, foundBold, foundItalic);
                    resIt = s_FontResolutionCache
                                .emplace(fontKey, SResolvedFontInfo{ std::move(styledPath), foundBold, foundItalic })
                                .first;
                }

                const std::string& styledPath = resIt->second.m_StyledPath;
                const bool foundBold = resIt->second.m_FoundBold;
                const bool foundItalic = resIt->second.m_FoundItalic;

                const bool wantsBold = (fontStyle == 1 || fontStyle == 3);
                const bool wantsItalic = (fontStyle == 2 || fontStyle == 3);
                s_ActiveSyntheticBold = wantsBold && !foundBold;

                if (wantsItalic && !foundItalic && !styledPath.empty())
                {
                    const Font* pItalicFont = GetOrLoadCachedFont(styledPath + "|italic");
                    if (pItalicFont != nullptr && pItalicFont != &s_GuiFont)
                    {
                        s_pActiveFont = pItalicFont;
                        s_ActiveFontKey = styledPath + "|italic";
                    }
                    else
                    {
                        s_pActiveFont = GetOrLoadCachedFont(styledPath);
                        s_ActiveFontKey = styledPath;
                    }
                }
                else
                {
                    s_pActiveFont = GetOrLoadCachedFont(styledPath);
                    s_ActiveFontKey = styledPath;
                }
                if (s_pActiveFont == &s_GuiFont)
                {
                    s_ActiveFontKey = s_DefaultFontPath;
                }

                s_ActiveMaterialTint = ResolveMaterialTint(pMaterialPath ? pMaterialPath : "");
            }

            const Font* ResolveSizedFont(float fontSize)
            {
                const Font* pBaseFont = (s_pActiveFont && s_pActiveFont->texture.id != 0)
                    ? s_pActiveFont
                    : ((s_GuiFontLoaded && s_GuiFont.texture.id != 0) ? &s_GuiFont : nullptr);
                const std::string& fontKey = s_pActiveFont == pBaseFont ? s_ActiveFontKey : s_DefaultFontPath;
                const int atlasSize = PickFontAtlasSize(fontSize);
                if (!pBaseFont || fontKey.empty() || atlasSize == BASE_FONT_ATLAS_SIZE)
                {
                    return pBaseFont;
                }
                const Font* pSizedFont = GetOrLoadCachedFont(fontKey, atlasSize);
                return (pSizedFont && pSizedFont->texture.id != 0) ? pSizedFont : pBaseFont;
            }

            void BridgeDrawText(const char* text, float x, float y, float fontSize, float lineSpacing, Color color)
            {
                (void)lineSpacing;
                if (!text || !text[0])
                {
                    return;
                }
                EnsureGuiFontLoaded();
                const Color finalColor = {
                    static_cast<unsigned char>((static_cast<int>(color.r) * static_cast<int>(s_ActiveMaterialTint.r)) /
                                               255),
                    static_cast<unsigned char>((static_cast<int>(color.g) * static_cast<int>(s_ActiveMaterialTint.g)) /
                                               255),
                    static_cast<unsigned char>((static_cast<int>(color.b) * static_cast<int>(s_ActiveMaterialTint.b)) /
                                               255),
                    static_cast<unsigned char>((static_cast<int>(color.a) * static_cast<int>(s_ActiveMaterialTint.a)) /
                                               255)
                };

                fontSize = SnapFontSize(fontSize);
                const Font* pFontToUse = ResolveSizedFont(fontSize);
                x = std::round(x);
                y = std::round(y);

                if (pFontToUse != nullptr)
                {
                    DrawTextEx(*pFontToUse, text, { x, y }, fontSize, 0.0f, finalColor);
                    if (s_ActiveSyntheticBold)
                    {
                        const float boldOffset = std::max(1.0f, std::round(fontSize * 0.045f));
                        DrawTextEx(*pFontToUse, text, { x + boldOffset, y }, fontSize, 0.0f, finalColor);
                    }
                }
                else
                {
                    DrawText(text, static_cast<int>(std::round(x)), static_cast<int>(std::round(y)),
                             static_cast<int>(std::round(fontSize)), finalColor);
                    if (s_ActiveSyntheticBold)
                    {
                        DrawText(text, static_cast<int>(std::round(x)) + 1, static_cast<int>(std::round(y)),
                                 static_cast<int>(std::round(fontSize)), finalColor);
                    }
                }
            }

            void BridgeDrawTextTransformed(const char* text, float x, float y, float fontSize, float rotation,
                                           float spacing, Color color)
            {
                if (!text || !text[0])
                {
                    return;
                }
                EnsureGuiFontLoaded();
                const Color finalColor = {
                    static_cast<unsigned char>((static_cast<int>(color.r) * static_cast<int>(s_ActiveMaterialTint.r)) /
                                               255),
                    static_cast<unsigned char>((static_cast<int>(color.g) * static_cast<int>(s_ActiveMaterialTint.g)) /
                                               255),
                    static_cast<unsigned char>((static_cast<int>(color.b) * static_cast<int>(s_ActiveMaterialTint.b)) /
                                               255),
                    static_cast<unsigned char>((static_cast<int>(color.a) * static_cast<int>(s_ActiveMaterialTint.a)) /
                                               255)
                };
                const Font* pFontToUse = ResolveSizedFont(fontSize);
                const Font defaultFont = pFontToUse ? *pFontToUse : GetFontDefault();

                DrawTextPro(defaultFont, text, { x, y }, { 0.0f, 0.0f }, rotation, fontSize, spacing, finalColor);
                if (s_ActiveSyntheticBold)
                {
                    const float boldOffset = std::max(1.0f, std::round(fontSize * 0.045f));
                    DrawTextPro(defaultFont, text, { x + boldOffset, y }, { 0.0f, 0.0f }, rotation, fontSize, spacing,
                                finalColor);
                }
            }

            Vec2 BridgeMeasureText(const char* text, float fontSize)
            {
                if (!text || !text[0])
                {
                    return { 0.0f, fontSize };
                }
                EnsureGuiFontLoaded();
                fontSize = SnapFontSize(fontSize);
                const Font* pFontToUse = ResolveSizedFont(fontSize);

                if (pFontToUse != nullptr)
                {
                    Vec2 measured = MeasureTextEx(*pFontToUse, text, fontSize, 0.0f);
                    if (s_ActiveSyntheticBold)
                    {
                        measured.x += std::max(1.0f, std::round(fontSize * 0.045f));
                    }
                    return measured;
                }
                const int width = MeasureText(text, static_cast<int>(std::round(fontSize)));
                return { static_cast<float>(width), fontSize };
            }

            void BridgeDrawRectangle(int posX, int posY, int width, int height, Color color)
            {
                DrawRectangle(static_cast<float>(posX), static_cast<float>(posY), static_cast<float>(width),
                              static_cast<float>(height), color);
            }

            void BridgeDrawRectangleRounded(Rectangle rec, float roundness, int segments, Color color)
            {
                DrawRectangleRounded(rec, roundness, segments, color);
            }

            void BridgeDrawTriangle(Vec2 v1, Vec2 v2, Vec2 v3, Color color)
            {
                DrawTriangle(v1, v2, v3, color);
            }

            void BridgeDrawLineEx(Vec2 startPos, Vec2 endPos, float thick, Color color)
            {
                DrawLineEx(startPos, endPos, thick, color);
            }

            void BridgeBeginScissorMode(int x, int y, int width, int height)
            {
                BeginGuiScissorRect({ static_cast<float>(x), static_cast<float>(y), static_cast<float>(width),
                                      static_cast<float>(height) });
            }

            void BridgeEndScissorMode()
            {
                EndScissorMode();
            }

            double BridgeGetTime()
            {
                return GetTime();
            }
        } // anonymous

        void EnsureGuiBackendInstalled()
        {
            if (s_BackendInstalled)
            {
                return;
            }
            SGuiBackend backend;
            backend.pfnDrawRectangle = &BridgeDrawRectangle;
            backend.pfnDrawRectangleRounded = &BridgeDrawRectangleRounded;
            backend.pfnDrawTriangle = &BridgeDrawTriangle;
            backend.pfnDrawLineEx = &BridgeDrawLineEx;
            backend.pfnBeginScissorMode = &BridgeBeginScissorMode;
            backend.pfnEndScissorMode = &BridgeEndScissorMode;
            backend.pfnDrawText = &BridgeDrawText;
            backend.pfnMeasureText = &BridgeMeasureText;
            backend.pfnSetTextContext = &BridgeSetTextContext;
            backend.pfnGetTime = &BridgeGetTime;
            backend.pfnDrawTextTransformed = &BridgeDrawTextTransformed;

            CGuiSystem::Get().SetBackend(backend);
            s_BackendInstalled = true;
        }

        void ShutdownGuiBackend()
        {
            if (IsWindowReady())
            {
                for (auto& pair : s_FontCache)
                {
                    if (pair.second.m_Valid && pair.second.m_Font.texture.id != 0)
                    {
                        UnloadFont(pair.second.m_Font);
                    }
                }
                if (s_GuiFontLoaded)
                {
                    UnloadFont(s_GuiFont);
                }
            }
            s_FontCache.clear();
            s_FontResolutionCache.clear();
            s_MaterialTintCache.clear();
            s_pActiveFont = nullptr;
            s_ActiveFontKey.clear();
            s_ActiveSyntheticBold = false;
            s_ActiveMaterialTint = { 255, 255, 255, 255 };
            s_GuiFont = {};
            s_GuiFontLoaded = false;
            s_GuiFontAttempted = false;
            s_pGuiScissorCamera2D = nullptr;
        }

        void SetGuiFontSearchDirectory(const std::string& directory)
        {
            s_RuntimeFontDirectory = directory;
            s_GuiFontAttempted = false;
        }

        void SetGuiScissorCamera2D(const Camera2D* pCamera)
        {
            s_pGuiScissorCamera2D = pCamera;
        }

        void BeginGuiScissorRect(const Rectangle& rect)
        {
            Vec2 topLeft = { rect.x, rect.y };
            Vec2 bottomRight = { rect.x + rect.width, rect.y + rect.height };
            if (s_pGuiScissorCamera2D != nullptr)
            {
                topLeft = GetWorldToScreen2D(topLeft, *s_pGuiScissorCamera2D);
                bottomRight = GetWorldToScreen2D(bottomRight, *s_pGuiScissorCamera2D);
            }
            const int left = static_cast<int>(std::ceil(std::min(topLeft.x, bottomRight.x) - 0.01f));
            const int top = static_cast<int>(std::ceil(std::min(topLeft.y, bottomRight.y) - 0.01f));
            const int right = static_cast<int>(std::floor(std::max(topLeft.x, bottomRight.x) + 0.01f));
            const int bottom = static_cast<int>(std::floor(std::max(topLeft.y, bottomRight.y) + 0.01f));
            BeginScissorMode(left, top, std::max(0, right - left), std::max(0, bottom - top));
        }

        void BeginGuiSoftClipRect(const Rectangle& rect, float softnessX, float softnessY)
        {
            Vec2 topLeft = { rect.x, rect.y };
            Vec2 bottomRight = { rect.x + rect.width, rect.y + rect.height };
            float zoom = 1.0f;
            if (s_pGuiScissorCamera2D != nullptr)
            {
                topLeft = GetWorldToScreen2D(topLeft, *s_pGuiScissorCamera2D);
                bottomRight = GetWorldToScreen2D(bottomRight, *s_pGuiScissorCamera2D);
                zoom = s_pGuiScissorCamera2D->zoom;
            }
            const float left = std::min(topLeft.x, bottomRight.x);
            const float top = std::min(topLeft.y, bottomRight.y);
            const Rectangle screenRect = { left, top, std::max(topLeft.x, bottomRight.x) - left,
                                           std::max(topLeft.y, bottomRight.y) - top };
            BeginSoftClipMode(screenRect, softnessX * zoom, softnessY * zoom);
        }

        SGuiInputState GatherGuiInputState(Vec2 mousePosInViewport)
        {
            SGuiInputState input;
            input.m_MousePosition = mousePosInViewport;
            input.m_MouseDown = IsMouseButtonDown(MOUSE_BUTTON_LEFT);
            input.m_MousePressed = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
            input.m_MouseReleased = IsMouseButtonReleased(MOUSE_BUTTON_LEFT);
            input.m_MouseWheelMove = GetMouseWheelMove();

            input.m_KeyBackspacePressed = IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE);
            input.m_KeyDeletePressed = IsKeyPressed(KEY_DELETE) || IsKeyPressedRepeat(KEY_DELETE);
            input.m_KeyLeftPressed = IsKeyPressed(KEY_LEFT) || IsKeyPressedRepeat(KEY_LEFT);
            input.m_KeyRightPressed = IsKeyPressed(KEY_RIGHT) || IsKeyPressedRepeat(KEY_RIGHT);
            input.m_KeyHomePressed = IsKeyPressed(KEY_HOME);
            input.m_KeyEndPressed = IsKeyPressed(KEY_END);
            input.m_KeyEnterPressed = IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER);
            input.m_KeyEscapePressed = IsKeyPressed(KEY_ESCAPE);

            int cp = GetCharPressed();
            while (cp > 0)
            {
                input.m_vTypedCodepoints.push_back(static_cast<uint32_t>(cp));
                cp = GetCharPressed();
            }

            return input;
        }

        void RenderSceneGui(CScene& scene, Vec2 mousePosInViewport, bool interactive)
        {
            EnsureGuiBackendInstalled();

            std::vector<CUiComponent*> vUiComponents;
            std::vector<CTextComponent*> vTextComponents;
            std::vector<SGuiWidgetDesc*> vWidgetDescs;

            for (CEntity& entity : scene.m_vEntities)
            {
                CUiComponent* pUi = entity.GetUiComponent();
                if (!pUi || !pUi->m_Enabled)
                {
                    continue;
                }
                CComponentManager* pComponents = entity.GetComponents();
                auto pRectTransform = pComponents->GetComponentOfType<CUiRectTransformComponent>();
                auto pText = pComponents->GetComponentOfType<CTextComponent>();
                pUi->SyncToRuntimeDesc(pRectTransform.get(), pText.get());
                vUiComponents.push_back(pUi);
                vTextComponents.push_back(pText.get());
                vWidgetDescs.push_back(&pUi->m_RuntimeDesc);
            }

            if (vWidgetDescs.empty())
            {
                return;
            }

            SGuiInputState input;
            if (interactive)
            {
                input = GatherGuiInputState(mousePosInViewport);
            }
            else
            {
                input.m_MousePosition = mousePosInViewport;
            }

            if (interactive)
            {
                CGuiSystem::Get().UpdateAndRender(vWidgetDescs, input, true);

                for (size_t componentIndex = 0; componentIndex < vUiComponents.size(); ++componentIndex)
                {
                    vUiComponents[componentIndex]->SyncFromRuntimeDesc(vTextComponents[componentIndex]);
                }
            }
            else
            {
                std::vector<SGuiWidgetDesc> vPassiveWidgets;
                vPassiveWidgets.reserve(vWidgetDescs.size());
                for (const SGuiWidgetDesc* pWidget : vWidgetDescs)
                {
                    vPassiveWidgets.push_back(*pWidget);
                }

                vWidgetDescs.clear();
                vWidgetDescs.reserve(vPassiveWidgets.size());
                for (SGuiWidgetDesc& widget : vPassiveWidgets)
                {
                    vWidgetDescs.push_back(&widget);
                }
                CGuiSystem::Get().RenderOnly(vWidgetDescs);
            }
        }

        bool SceneHasActiveUiWidgets(const CScene& scene)
        {
            for (const CEntity& entity : scene.m_vEntities)
            {
                const CUiComponent* pUi = entity.GetUiComponent();
                if (pUi && pUi->m_Enabled)
                {
                    return true;
                }
                const CCanvasComponent* pCanvas = entity.GetCanvasComponent();
                if (pCanvas && pCanvas->m_Enabled)
                {
                    return true;
                }
                const CButtonComponent* pBtn = entity.GetButtonComponent();
                if (pBtn && pBtn->m_Enabled)
                {
                    return true;
                }
            }
            return false;
        }

        bool IsPointOverSceneGui(CScene& scene, Vec2 mousePosInViewport)
        {
            std::vector<SGuiWidgetDesc*> vWidgetDescs;
            for (CEntity& entity : scene.m_vEntities)
            {
                CUiComponent* pUi = entity.GetUiComponent();
                if (!pUi || !pUi->m_Enabled)
                {
                    continue;
                }
                CComponentManager* pComponents = entity.GetComponents();
                pUi->SyncToRuntimeDesc(pComponents->GetComponentOfType<CUiRectTransformComponent>().get(),
                                       pComponents->GetComponentOfType<CTextComponent>().get());
                vWidgetDescs.push_back(&pUi->m_RuntimeDesc);
            }
            if (vWidgetDescs.empty())
            {
                return false;
            }
            return CGuiSystem::Get().IsPointOverAnyWidget(vWidgetDescs, mousePosInViewport);
        }

        void DrawUiText(const char* text, float x, float y, float fontSize, const char* pFontPath, int fontStyle,
                        Color color)
        {
            BridgeSetTextContext(pFontPath, fontStyle, nullptr);
            BridgeDrawText(text, x, y, fontSize, 1.0f, color);
        }

        void DrawUiTextTransformed(const char* text, float x, float y, float fontSize, const char* pFontPath,
                                   int fontStyle, Color color, float rotation, float spacing)
        {
            BridgeSetTextContext(pFontPath, fontStyle, nullptr);
            if (!text || !text[0])
            {
                return;
            }

            const Font* pFontToUse = ResolveSizedFont(fontSize);
            if (rotation == 0.0f)
            {
                x = std::round(x);
                y = std::round(y);
            }
            const Color finalColor = {
                static_cast<unsigned char>((static_cast<int>(color.r) * static_cast<int>(s_ActiveMaterialTint.r)) /
                                           255),
                static_cast<unsigned char>((static_cast<int>(color.g) * static_cast<int>(s_ActiveMaterialTint.g)) /
                                           255),
                static_cast<unsigned char>((static_cast<int>(color.b) * static_cast<int>(s_ActiveMaterialTint.b)) /
                                           255),
                static_cast<unsigned char>((static_cast<int>(color.a) * static_cast<int>(s_ActiveMaterialTint.a)) / 255)
            };

            if (pFontToUse)
            {
                DrawTextPro(*pFontToUse, text, { x, y }, { 0.0f, 0.0f }, rotation, fontSize, spacing, finalColor);
                if (s_ActiveSyntheticBold)
                {
                    const float boldOffset = std::max(1.0f, std::round(fontSize * 0.045f));
                    const Vec2 offset = Vec2{ boldOffset, 0.0f }.rotate(rotation * DEG2RAD);
                    DrawTextPro(*pFontToUse, text, { x + offset.x, y + offset.y }, { 0.0f, 0.0f }, rotation, fontSize,
                                spacing, finalColor);
                }
                return;
            }

            BridgeDrawText(text, x, y, fontSize, 1.0f, finalColor);
        }

        Vec2 MeasureUiText(const char* text, float fontSize, const char* pFontPath, int fontStyle)
        {
            BridgeSetTextContext(pFontPath, fontStyle, nullptr);
            return BridgeMeasureText(text, fontSize);
        }
    } // gui
} // quark
