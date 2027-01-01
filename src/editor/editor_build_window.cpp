#include "editor/editor_build_window.h"

#include "editor/editor_android_settings.h"
#include "editor/editor_theme.h"
#include "imgui.h"
#include "language_manager.h"

#include <algorithm>
#include <array>
#include <cfloat>

#define lang CLanguageManager::Get()

namespace
{
    constexpr const char* WINDOWS_ICON = "\xef\x85\xba";
    constexpr const char* APPLE_ICON = "\xef\x85\xb9";
    constexpr const char* ANDROID_ICON = "\xef\x85\xbb";
    constexpr const char* LINUX_ICON = "\xef\x85\xbc";
    constexpr float LIST_WIDTH = 280.0f;
    constexpr float CARD_HEIGHT = 64.0f;
    constexpr float HEADER_ICON_SIZE = 72.0f;
    constexpr float ICON_GLYPH_SCALE = 0.56f;
    constexpr float TITLE_FONT_SCALE = 1.45f;
    constexpr float LABEL_WIDTH = 170.0f;
    constexpr float BUTTON_WIDTH = 130.0f;
    constexpr float BADGE_PADDING = 6.0f;
    constexpr std::array<EBuildPlatform, 2> PLATFORMS = { EBuildPlatform::PLATFORM_DESKTOP,
                                                          EBuildPlatform::PLATFORM_ANDROID };

    const char* GetPlatformIcon(EBuildPlatform platform)
    {
        if (platform == EBuildPlatform::PLATFORM_ANDROID)
        {
            return ANDROID_ICON;
        }
#if defined(_WIN32)
        return WINDOWS_ICON;
#elif defined(__APPLE__)
        return APPLE_ICON;
#else
        return LINUX_ICON;
#endif
    }

    const char* GetPlatformName(EBuildPlatform platform)
    {
        return platform == EBuildPlatform::PLATFORM_ANDROID ? lang.Word("platform_android")
                                                            : lang.Word("platform_desktop_name");
    }

    const char* GetPlatformDetail(EBuildPlatform platform, const SProjectBuildSettings& settings, bool shortText)
    {
        if (platform == EBuildPlatform::PLATFORM_ANDROID)
        {
            if (shortText)
            {
                return settings.m_AndroidAppBundle ? "AAB" : "APK";
            }
            return settings.m_AndroidAppBundle ? "Android App Bundle (.aab)" : "APK (.apk)";
        }
#if defined(_WIN32)
        return "Windows x64";
#elif defined(__APPLE__)
        return "macOS";
#else
        return "Linux x64";
#endif
    }

    void DrawIconBox(ImDrawList* pDrawList, const ImVec2& min, float size, EBuildPlatform platform)
    {
        const ImVec2 max(min.x + size, min.y + size);
        pDrawList->AddRectFilled(min, max, ImGui::GetColorU32(ImGuiCol_FrameBg), ImGui::GetStyle().FrameRounding);
        pDrawList->AddRect(min, max, ImGui::GetColorU32(ImGuiCol_Border), ImGui::GetStyle().FrameRounding);
        ImFont* pIconFont = CThemeManager::GetBrandIconFont();
        const float glyphSize = size * ICON_GLYPH_SCALE;
        const char* pGlyph = pIconFont != nullptr ? GetPlatformIcon(platform) : GetPlatformName(platform);
        ImFont* pFont = pIconFont != nullptr ? pIconFont : ImGui::GetFont();
        const char* pGlyphEnd = pIconFont != nullptr ? nullptr : pGlyph + 1;
        const ImVec2 glyphExtent = pFont->CalcTextSizeA(glyphSize, FLT_MAX, 0.0f, pGlyph, pGlyphEnd);
        const ImVec2 glyphPosition(min.x + (size - glyphExtent.x) * 0.5f, min.y + (size - glyphExtent.y) * 0.5f);
        pDrawList->AddText(pFont, glyphSize, glyphPosition, ImGui::GetColorU32(ImGuiCol_Text), pGlyph, pGlyphEnd);
    }

    void DrawActiveBadge(ImDrawList* pDrawList, const ImVec2& rightCenter)
    {
        const char* pLabel = lang.Word("active_platform");
        const ImVec2 labelSize = ImGui::CalcTextSize(pLabel);
        const ImVec2 min(rightCenter.x - labelSize.x - BADGE_PADDING * 2.0f,
                         rightCenter.y - labelSize.y * 0.5f - BADGE_PADDING * 0.5f);
        const ImVec2 max(rightCenter.x, rightCenter.y + labelSize.y * 0.5f + BADGE_PADDING * 0.5f);
        ImVec4 accent = ImGui::GetStyleColorVec4(ImGuiCol_CheckMark);
        accent.w = 0.25f;
        pDrawList->AddRectFilled(min, max, ImGui::GetColorU32(accent), ImGui::GetStyle().FrameRounding);
        pDrawList->AddText(ImVec2(min.x + BADGE_PADDING, min.y + BADGE_PADDING * 0.5f),
                           ImGui::GetColorU32(ImGuiCol_Text), pLabel);
    }

    void BeginOptionRow(const char* pLabel)
    {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(pLabel);
        ImGui::TableSetColumnIndex(1);
        ImGui::SetNextItemWidth(-FLT_MIN);
    }

    struct SFooterButton
    {
        const char* m_pLabel = nullptr;
        EBuildWindowAction m_Action = EBuildWindowAction::NONE;
        bool m_Accent = false;
        bool m_Disabled = false;
    };

    float GetButtonWidth(const char* pLabel)
    {
        return std::max(BUTTON_WIDTH, ImGui::CalcTextSize(pLabel).x + ImGui::GetStyle().FramePadding.x * 4.0f);
    }
} // anonymous

void CEditorBuildWindow::Open(const SProjectBuildSettings& settings)
{
    m_SelectedPlatform = settings.m_Platform;
}

EBuildWindowAction CEditorBuildWindow::Draw(SProjectBuildSettings& settings,
                                            const std::vector<std::string>& vSceneFiles, const std::string& projectPath,
                                            CEditorAndroidSettings& androidSettings, const std::string& errorMessage,
                                            bool buildInProgress)
{
    const float footerHeight = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y * 2.0f +
        (errorMessage.empty() ? 0.0f : ImGui::GetTextLineHeightWithSpacing() * 2.0f);
    const float bodyHeight = ImGui::GetContentRegionAvail().y - footerHeight;
    DrawPlatformList(settings, bodyHeight);
    ImGui::SameLine();
    DrawDetails(settings, vSceneFiles, projectPath, androidSettings, bodyHeight);
    if (!errorMessage.empty())
    {
        ImGui::TextWrapped("%s", errorMessage.c_str());
    }
    ImGui::Separator();
    return DrawFooter(settings, projectPath, androidSettings, buildInProgress);
}

bool CEditorBuildWindow::DrawPlatformCard(EBuildPlatform platform, const SProjectBuildSettings& settings)
{
    ImGui::PushID(static_cast<int>(platform));
    const bool selected = m_SelectedPlatform == platform;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const bool clicked =
        ImGui::Selectable("##platform", selected, ImGuiSelectableFlags_None, ImVec2(0.0f, CARD_HEIGHT));
    const ImVec2 itemMin = ImGui::GetItemRectMin();
    const ImVec2 itemMax = ImGui::GetItemRectMax();
    ImDrawList* pDrawList = ImGui::GetWindowDrawList();
    const ImGuiStyle& style = ImGui::GetStyle();
    if (selected)
    {
        pDrawList->AddRect(itemMin, itemMax, ImGui::GetColorU32(ImGuiCol_CheckMark), style.FrameRounding);
    }
    const float iconSize = CARD_HEIGHT - style.FramePadding.y * 2.0f;
    const ImVec2 iconMin(origin.x + style.FramePadding.x, origin.y + style.FramePadding.y);
    DrawIconBox(pDrawList, iconMin, iconSize, platform);

    const float textX = iconMin.x + iconSize + style.FramePadding.x * 2.0f;
    const float lineHeight = ImGui::GetTextLineHeightWithSpacing();
    const float textY = origin.y + (CARD_HEIGHT - lineHeight * 2.0f) * 0.5f;
    pDrawList->AddText(ImVec2(textX, textY), ImGui::GetColorU32(ImGuiCol_Text), GetPlatformName(platform));
    pDrawList->AddText(ImVec2(textX, textY + lineHeight), ImGui::GetColorU32(ImGuiCol_TextDisabled),
                       GetPlatformDetail(platform, settings, true));
    if (settings.m_Platform == platform)
    {
        DrawActiveBadge(pDrawList, ImVec2(itemMax.x - style.FramePadding.x, textY + ImGui::GetTextLineHeight() * 0.5f));
    }
    ImGui::PopID();
    return clicked;
}

void CEditorBuildWindow::DrawPlatformList(const SProjectBuildSettings& settings, float height)
{
    if (ImGui::BeginChild("##build_platforms", ImVec2(LIST_WIDTH, height), ImGuiChildFlags_Borders))
    {
        ImGui::TextDisabled("%s", lang.Word("platforms"));
        ImGui::Spacing();
        for (const EBuildPlatform platform : PLATFORMS)
        {
            if (DrawPlatformCard(platform, settings))
            {
                m_SelectedPlatform = platform;
            }
        }
    }
    ImGui::EndChild();
}

void CEditorBuildWindow::DrawDetails(SProjectBuildSettings& settings, const std::vector<std::string>& vSceneFiles,
                                     const std::string& projectPath, CEditorAndroidSettings& androidSettings,
                                     float height)
{
    if (!ImGui::BeginChild("##build_details", ImVec2(0.0f, height), ImGuiChildFlags_Borders))
    {
        ImGui::EndChild();
        return;
    }
    const ImGuiStyle& style = ImGui::GetStyle();
    const ImVec2 headerOrigin = ImGui::GetCursorScreenPos();
    DrawIconBox(ImGui::GetWindowDrawList(), headerOrigin, HEADER_ICON_SIZE, m_SelectedPlatform);
    const float titleSize = ImGui::GetFontSize() * TITLE_FONT_SCALE;
    const float headerTextX = headerOrigin.x + HEADER_ICON_SIZE + style.ItemSpacing.x * 2.0f;
    const float headerTextY =
        headerOrigin.y + (HEADER_ICON_SIZE - titleSize - ImGui::GetTextLineHeightWithSpacing()) * 0.5f;
    ImGui::GetWindowDrawList()->AddText(ImGui::GetFont(), titleSize, ImVec2(headerTextX, headerTextY),
                                        ImGui::GetColorU32(ImGuiCol_Text), GetPlatformName(m_SelectedPlatform));
    ImGui::GetWindowDrawList()->AddText(ImVec2(headerTextX, headerTextY + titleSize + style.ItemSpacing.y),
                                        ImGui::GetColorU32(ImGuiCol_TextDisabled),
                                        GetPlatformDetail(m_SelectedPlatform, settings, false));
    ImGui::Dummy(ImVec2(HEADER_ICON_SIZE, HEADER_ICON_SIZE));
    ImGui::Spacing();

    const bool active = settings.m_Platform == m_SelectedPlatform;
    if (!active)
    {
        ImGui::TextDisabled("%s", lang.Word("switch_platform_hint"));
        ImGui::Spacing();
    }

    ImGui::SeparatorText(lang.Word("build_options"));
    if (ImGui::BeginTable("##build_options", 2, ImGuiTableFlags_SizingStretchProp))
    {
        ImGui::TableSetupColumn("##label", ImGuiTableColumnFlags_WidthFixed, LABEL_WIDTH);
        ImGui::TableSetupColumn("##value", ImGuiTableColumnFlags_WidthStretch);

        BeginOptionRow(lang.Word("start_scene"));
        if (ImGui::BeginCombo("##build_start_scene", settings.m_StartScene.c_str()))
        {
            for (const std::string& sceneFile : vSceneFiles)
            {
                const bool selected = sceneFile == settings.m_StartScene;
                if (ImGui::Selectable(sceneFile.c_str(), selected))
                {
                    settings.m_StartScene = sceneFile;
                }
                if (selected)
                {
                    ImGui::SetItemDefaultFocus();
                }
            }
            ImGui::EndCombo();
        }

        BeginOptionRow(lang.Word("build_profile"));
        const bool debug = settings.m_Profile == EProjectBuildProfile::DEBUG;
        if (ImGui::BeginCombo("##build_profile", debug ? lang.Word("debug") : lang.Word("release")))
        {
            if (ImGui::Selectable(lang.Word("debug"), debug))
            {
                settings.m_Profile = EProjectBuildProfile::DEBUG;
            }
            if (ImGui::Selectable(lang.Word("release"), !debug))
            {
                settings.m_Profile = EProjectBuildProfile::RELEASE;
            }
            ImGui::EndCombo();
        }

        if (m_SelectedPlatform == EBuildPlatform::PLATFORM_ANDROID)
        {
            BeginOptionRow(lang.Word("android_output_format"));
            bool formatChanged = ImGui::RadioButton("APK", !settings.m_AndroidAppBundle);
            if (formatChanged)
            {
                settings.m_AndroidAppBundle = false;
            }
            if (ImGui::RadioButton("Android App Bundle (.aab)", settings.m_AndroidAppBundle))
            {
                settings.m_AndroidAppBundle = true;
                formatChanged = true;
            }
            if (formatChanged)
            {
                androidSettings.RefreshToolchain(settings, projectPath);
            }
            if (settings.m_AndroidAppBundle)
            {
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextDisabled("%s", lang.Word("android_aab_hint"));
                ImGui::PopTextWrapPos();
            }
        }
        ImGui::EndTable();
    }

    if (m_SelectedPlatform == EBuildPlatform::PLATFORM_ANDROID)
    {
        ImGui::Spacing();
        ImGui::SeparatorText(lang.Word("android_tools"));
        ImGui::PushTextWrapPos(0.0f);
        androidSettings.DrawToolsStatus(settings, projectPath);
        ImGui::PopTextWrapPos();
    }
    ImGui::EndChild();
}

EBuildWindowAction CEditorBuildWindow::DrawFooter(SProjectBuildSettings& settings, const std::string& projectPath,
                                                  CEditorAndroidSettings& androidSettings, bool buildInProgress)
{
    EBuildWindowAction action = EBuildWindowAction::NONE;
    const char* pPlayerSettings = lang.Word("player_settings_ellipsis");
    if (ImGui::Button(pPlayerSettings, ImVec2(GetButtonWidth(pPlayerSettings), 0.0f)))
    {
        action = EBuildWindowAction::PLAYER_SETTINGS;
    }

    std::vector<SFooterButton> vButtons;
    if (settings.m_Platform == m_SelectedPlatform)
    {
        vButtons.push_back({ lang.Word("build"), EBuildWindowAction::BUILD, false, buildInProgress });
        vButtons.push_back({ lang.Word("build_and_run"), EBuildWindowAction::BUILD_AND_RUN, true, buildInProgress });
    }
    else
    {
        vButtons.push_back({ lang.Word("switch_platform"), EBuildWindowAction::NONE, true, false });
    }
    vButtons.push_back({ lang.Word("save"), EBuildWindowAction::SAVE, false, false });
    vButtons.push_back({ lang.Word("cancel"), EBuildWindowAction::CANCEL, false, false });

    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    float total = spacing * static_cast<float>(vButtons.size() - 1);
    for (const SFooterButton& button : vButtons)
    {
        total += GetButtonWidth(button.m_pLabel);
    }
    ImGui::SameLine(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - total);
    for (size_t i = 0; i < vButtons.size(); ++i)
    {
        const SFooterButton& button = vButtons[i];
        if (i > 0)
        {
            ImGui::SameLine();
        }
        ImGui::BeginDisabled(button.m_Disabled);
        if (button.m_Accent)
        {
            CThemeManager::PushAccentButton();
        }
        const bool pressed = ImGui::Button(button.m_pLabel, ImVec2(GetButtonWidth(button.m_pLabel), 0.0f));
        if (button.m_Accent)
        {
            CThemeManager::PopVariant();
        }
        ImGui::EndDisabled();
        if (!pressed)
        {
            continue;
        }
        action = button.m_Action;
        if (button.m_Action == EBuildWindowAction::NONE)
        {
            settings.m_Platform = m_SelectedPlatform;
            if (m_SelectedPlatform == EBuildPlatform::PLATFORM_ANDROID)
            {
                androidSettings.RefreshToolchain(settings, projectPath);
            }
        }
    }
    return action;
}
