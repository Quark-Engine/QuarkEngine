#include "update_notice.h"

#include "QuarkCore/QuarkCore.hpp"
#include "editor/editor_preferences.h"
#include "editor/editor_theme.h"
#include "language_manager.h"
#include "version.h"

#include "imgui.h"

#include <algorithm>

#define lang CLanguageManager::Get()

namespace
{
    const ImVec4 UPDATE_ACCENT_COLOR(0.45f, 0.72f, 1.0f, 1.0f);

    std::string WordWithId(const char* pKey, const char* pId)
    {
        return std::string(lang.Word(pKey)) + "##" + pId;
    }

    std::string VersionLabel(const std::string& version, const std::string& build)
    {
        return build.empty() ? version : version + " (" + build + ")";
    }

    bool PrimaryButton(const char* pLabel)
    {
        if (!CThemeManager::PushVariant("button", "primary"))
        {
            return ImGui::Button(pLabel);
        }
        const bool clicked = ImGui::Button(pLabel);
        CThemeManager::PopVariant();
        return clicked;
    }
} // anonymous

void CUpdateNotice::Start(const CPreferences& preferences)
{
    if (!preferences.m_CheckForUpdates)
    {
        return;
    }
    m_Checker.Start(quark::CUpdateChecker::ApiUrl(), QUARK_ENGINE_VERSION, QUARK_ENGINE_BUILD_NUMBER,
                    quark::CUpdateChecker::CurrentPlatform());
}

void CUpdateNotice::Poll()
{
    m_Checker.Poll();
}

bool CUpdateNotice::HasUpdate(const CPreferences& preferences) const
{
    return preferences.m_CheckForUpdates && m_Checker.State() == quark::EUpdateCheckState::UPDATE_AVAILABLE &&
        LatestLabel() != preferences.m_SkippedUpdateVersion;
}

bool CUpdateNotice::IsBuildUpdate() const
{
    return !m_Checker.Info().m_LatestBuild.empty();
}

std::string CUpdateNotice::CurrentLabel() const
{
    const quark::SUpdateInfo& info = m_Checker.Info();
    return VersionLabel(info.m_CurrentVersion, IsBuildUpdate() ? info.m_CurrentBuild : std::string());
}

std::string CUpdateNotice::LatestLabel() const
{
    const quark::SUpdateInfo& info = m_Checker.Info();
    return VersionLabel(info.m_LatestVersion, info.m_LatestBuild);
}

bool CUpdateNotice::IsBannerVisible(const CPreferences& preferences) const
{
    return !m_Dismissed && HasUpdate(preferences);
}

void CUpdateNotice::Dismiss()
{
    m_Dismissed = true;
}

void CUpdateNotice::Skip(CPreferences& preferences)
{
    preferences.m_SkippedUpdateVersion = LatestLabel();
    preferences.Save();
}

const std::string& CUpdateNotice::DownloadUrl() const
{
    const quark::SUpdateInfo& info = m_Checker.Info();
    return info.m_DownloadUrl.empty() ? info.m_ReleaseUrl : info.m_DownloadUrl;
}

void CUpdateNotice::OpenDownload() const
{
    if (!DownloadUrl().empty())
    {
        OpenURL(DownloadUrl().c_str());
    }
}

void CUpdateNotice::OpenReleasePage() const
{
    if (!m_Checker.Info().m_ReleaseUrl.empty())
    {
        OpenURL(m_Checker.Info().m_ReleaseUrl.c_str());
    }
}

void CUpdateNotice::OpenChangelog()
{
    m_OpenChangelog = true;
}

void CUpdateNotice::DrawChangelogPopup()
{
    const std::string popupId = WordWithId("update_release_notes", "update_changelog");
    if (m_OpenChangelog)
    {
        ImGui::OpenPopup(popupId.c_str());
        m_OpenChangelog = false;
    }

    const ImVec2 screen(static_cast<float>(GetScreenWidth()), static_cast<float>(GetScreenHeight()));
    ImGui::SetNextWindowSize(ImVec2(std::min(680.0f, screen.x - 40.0f), std::min(540.0f, screen.y - 40.0f)),
                             ImGuiCond_Appearing);
    ImGui::SetNextWindowPos(ImVec2(screen.x * 0.5f, screen.y * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(popupId.c_str()))
    {
        return;
    }

    const quark::SUpdateInfo& info = m_Checker.Info();
    const ImGuiStyle& style = ImGui::GetStyle();
    ImGui::TextColored(UPDATE_ACCENT_COLOR, "Quark Engine %s", LatestLabel().c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("(%s)", CurrentLabel().c_str());
    ImGui::Separator();

    const float footerHeight = ImGui::GetFrameHeight() + style.ItemSpacing.y * 2.0f + 1.0f;
    ImGui::BeginChild("##update_changelog_text", ImVec2(0.0f, -footerHeight), false);
    if (info.m_vChangelog.empty())
    {
        ImGui::TextDisabled("%s", lang.Word("update_changelog_empty"));
    }
    for (const quark::SChangelogLine& line : info.m_vChangelog)
    {
        switch (line.m_Kind)
        {
            case quark::EChangelogLineKind::HEADING:
                ImGui::TextColored(UPDATE_ACCENT_COLOR, "%s", line.m_Text.c_str());
                break;
            case quark::EChangelogLineKind::BULLET:
                ImGui::Bullet();
                ImGui::TextWrapped("%s", line.m_Text.c_str());
                break;
            case quark::EChangelogLineKind::TEXT:
                ImGui::TextWrapped("%s", line.m_Text.c_str());
                break;
            case quark::EChangelogLineKind::BLANK:
                ImGui::Spacing();
                break;
        }
    }
    ImGui::EndChild();
    ImGui::Separator();

    if (!DownloadUrl().empty())
    {
        if (PrimaryButton(WordWithId("update_download", "update_changelog_download").c_str()))
        {
            OpenDownload();
        }
        ImGui::SameLine();
    }
    if (!info.m_ReleaseUrl.empty())
    {
        if (ImGui::Button(WordWithId("update_open_on_github", "update_changelog_github").c_str()))
        {
            OpenReleasePage();
        }
        ImGui::SameLine();
    }
    if (ImGui::Button(WordWithId("close", "update_changelog_close").c_str()) || ImGui::IsKeyPressed(ImGuiKey_Escape))
    {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}
