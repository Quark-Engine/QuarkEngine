#include "hub.h"

#include "version.h"
#include "language_manager.h"
#include "editor/editor_desktop.h"
#include "editor/editor_preferences.h"
#include "engine/json_fields.h"
#include "hub_widgets.h"
#include "project.h"
#include "update_notice.h"
#include "nlohmann/json.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;

using Json = nlohmann::json;

#define lang CLanguageManager::Get()

namespace
{
    const char* const HUB_PROJECTS_ROOT = "projects";
    const char* const HUB_REGISTRY_FILE = "config.json";
    const char* const HUB_TEMPLATES_ROOT = "assets/templates";
    constexpr float TEMPLATE_ROW_HEIGHT = 52.0f;
    constexpr float TEMPLATE_PREVIEW_ASPECT = 9.0f / 16.0f;
    constexpr double HUB_FADE_SECONDS = 0.35;

    Json ReadRegistry()
    {
        std::ifstream file(HUB_REGISTRY_FILE);
        Json root = file.is_open() ? Json::parse(file, nullptr, false) : Json::object();
        return root.is_object() ? root : Json::object();
    }

    std::string GetErrorKey(quark::ECreateProjectResult result)
    {
        switch (result)
        {
            case quark::ECreateProjectResult::SUCCESS:
                return "";
            case quark::ECreateProjectResult::FOLDER_NOT_EMPTY:
                return "create_project_folder_not_empty";
            case quark::ECreateProjectResult::INVALID_NAME:
                return "project_name_invalid";
            default:
                return "create_project_write_failed";
        }
    }

    Color ToQuarkColor(const ImVec4& color)
    {
        return Color{ static_cast<unsigned char>(std::clamp(color.x, 0.0f, 1.0f) * 255.0f),
                      static_cast<unsigned char>(std::clamp(color.y, 0.0f, 1.0f) * 255.0f),
                      static_cast<unsigned char>(std::clamp(color.z, 0.0f, 1.0f) * 255.0f),
                      static_cast<unsigned char>(std::clamp(color.w, 0.0f, 1.0f) * 255.0f) };
    }
} // anonymous

CHubApp::~CHubApp()
{
    UnloadTemplates();
}

const char* CHubApp::ProjectsRoot()
{
    return HUB_PROJECTS_ROOT;
}

const char* CHubApp::RegistryFile()
{
    return HUB_REGISTRY_FILE;
}

void CHubApp::SaveRegistry()
{
    Json root = ReadRegistry();
    if (!root.contains("language"))
    {
        root["language"] = "english";
    }

    Json projects = Json::array();
    for (const SHubProject& project : m_State.m_vProjects)
    {
        projects.push_back({ { "name", project.m_Name }, { "path", project.m_Path } });
    }
    root["projects"] = std::move(projects);

    std::ofstream file(RegistryFile());
    file << root.dump(4);
}

void CHubApp::Refresh()
{
    m_State.m_vProjects.clear();
    for (const Json& entry : ReadRegistry().value("projects", Json::array()))
    {
        SHubProject project;
        quark::json_fields::Read(entry, "name", project.m_Name);
        quark::json_fields::Read(entry, "path", project.m_Path);
        if (CProjectService::IsValid(project.m_Path))
        {
            project.m_Path = CProjectService::ResolveRoot(project.m_Path);
            m_State.m_vProjects.push_back(std::move(project));
        }
    }

    std::sort(m_State.m_vProjects.begin(), m_State.m_vProjects.end(),
              [](const SHubProject& a, const SHubProject& b)
              {
                  return a.m_Name < b.m_Name;
              });
}

void CHubApp::RefreshTemplates()
{
    UnloadTemplates();
    for (quark::SProjectTemplate& projectTemplate : quark::CProjectTemplates::Find(HUB_TEMPLATES_ROOT))
    {
        SHubTemplate entry;
        std::error_code error;
        if (fs::is_regular_file(projectTemplate.m_PreviewPath, error))
        {
            entry.m_Preview = LoadTexture(projectTemplate.m_PreviewPath.string().c_str());
        }
        entry.m_Template = std::move(projectTemplate);
        m_State.m_vTemplates.push_back(std::move(entry));
    }
    m_State.m_SelectedTemplate = 0;
}

void CHubApp::UnloadTemplates()
{
    for (const SHubTemplate& entry : m_State.m_vTemplates)
    {
        if (entry.m_Preview.id != 0)
        {
            UnloadTexture(entry.m_Preview);
        }
    }
    m_State.m_vTemplates.clear();
}

std::string CHubApp::CreateProject(const std::string& name, const std::string& base,
                                   const quark::SProjectTemplate& projectTemplate)
{
    const std::string error = GetErrorKey(quark::CProjectTemplates::Create(projectTemplate, base, name));
    if (error.empty())
    {
        m_State.m_vProjects.push_back({ name, CProjectService::ResolveRoot((fs::path(base) / name).string()) });
        SaveRegistry();
    }
    return error;
}

bool CHubApp::DeleteProject(const std::string& path)
{
    std::error_code error;
    fs::remove_all(path, error);
    if (error)
    {
        TraceLog(LogLevel::Error, "HUB", TextFormat("Failed to delete the project: %s", error.message().c_str()));
        return false;
    }
    std::erase_if(m_State.m_vProjects,
                  [&path](const SHubProject& project)
                  {
                      return project.m_Path == path;
                  });
    SaveRegistry();
    return true;
}

std::string CHubApp::RenameProject(const std::string& oldPath, const std::string& newName)
{
    if (!CProjectService::IsValidName(newName))
    {
        return "project_name_invalid";
    }
    const fs::path oldProject(oldPath);
    const fs::path newProject = oldProject.parent_path() / newName;
    std::error_code error;
    if (fs::exists(newProject, error) && !fs::equivalent(oldProject, newProject, error))
    {
        return "project_rename_failed";
    }
    fs::rename(oldProject, newProject, error);
    if (error)
    {
        TraceLog(LogLevel::Error, "HUB", TextFormat("Failed to rename the project: %s", error.message().c_str()));
        return "project_rename_failed";
    }

    for (SHubProject& project : m_State.m_vProjects)
    {
        if (project.m_Path == oldPath)
        {
            project = { newName, newProject.string() };
        }
    }
    SaveRegistry();
    return "";
}

void CHubApp::ImportProject(const std::string& manifestOrPath)
{
    if (!CProjectService::IsValid(manifestOrPath))
    {
        return;
    }

    const std::string rootPath = CProjectService::ResolveRoot(manifestOrPath);
    const fs::path root(rootPath);
    const std::string name = root.filename().string().empty() ? root.stem().string() : root.filename().string();

    for (auto& existing : m_State.m_vProjects)
    {
        if (existing.m_Path == rootPath)
        {
            return;
        }
    }

    SHubProject project;
    project.m_Name = name;
    project.m_Path = rootPath;
    m_State.m_vProjects.push_back(project);
    SaveRegistry();
}

void CHubApp::OpenProject(const std::string& path)
{
    const std::string savedVersion = CProjectService::GetVersion(path);
    if (!savedVersion.empty() && savedVersion != QUARK_ENGINE_VERSION)
    {
        m_State.m_PendingOpenPath = path;
        m_State.m_SavedVersion = savedVersion;
        m_State.m_ShowVersionWarning = true;
        return;
    }
    m_PendingResult = path;
    m_ShouldExit = true;
}

void CHubApp::DrawProjectCard(int index)
{
    ImGui::PushID(index);

    const bool isSelected = m_State.m_SelectedProject == index;
    const ImVec2 cardPos = ImGui::GetCursorScreenPos();
    const float cardWidth = ImGui::GetContentRegionAvail().x;
    const float cardHeight = 62.0f;
    const ImVec2 cardMax = ImVec2(cardPos.x + cardWidth, cardPos.y + cardHeight);

    ImGui::InvisibleButton("##card", ImVec2(cardWidth, cardHeight));
    const bool isHovered = ImGui::IsItemHovered() && !isSelected;
    CHubWidgets::DrawCard(cardPos, cardMax, isSelected, isHovered);

    if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
    {
        m_State.m_SelectedProject = index;
    }

    if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
    {
        OpenProject(m_State.m_vProjects[index].m_Path);
    }

    if (ImGui::BeginPopupContextItem("##ctx"))
    {
        if (ImGui::MenuItem(lang.Word("open")))
        {
            OpenProject(m_State.m_vProjects[index].m_Path);
        }

        ImGui::Separator();
        if (ImGui::MenuItem(lang.Word("rename")))
        {
            m_State.m_RenameProjectIndex = index;
            snprintf(m_State.m_aRenameBuffer, sizeof(m_State.m_aRenameBuffer), "%s",
                     m_State.m_vProjects[index].m_Name.c_str());
            m_State.m_RenameError.clear();
            m_State.m_ShowRename = true;
        }

        if (ImGui::MenuItem(lang.Word("delete")))
        {
            m_State.m_SelectedProject = index;
            m_State.m_DeleteError.clear();
            m_State.m_ShowDelete = true;
        }
        ImGui::EndPopup();
    }

    ImGui::SetCursorScreenPos(ImVec2(cardPos.x + 14, cardPos.y + 11));
    ImGui::Text("%s", m_State.m_vProjects[index].m_Name.c_str());

    ImGui::SetCursorScreenPos(ImVec2(cardPos.x + 14, cardPos.y + 36));
    ImGui::TextDisabled("%s", m_State.m_vProjects[index].m_Path.c_str());

    ImGui::SetCursorScreenPos(ImVec2(cardPos.x, cardPos.y + cardHeight + 4));
    ImGui::Dummy(ImVec2(cardWidth, 0));

    ImGui::PopID();
}

void CHubApp::DrawUpdateBanner()
{
    if (!m_pUpdateNotice || !m_pPreferences || !m_pUpdateNotice->IsBannerVisible(*m_pPreferences))
    {
        return;
    }
    const quark::SUpdateInfo& info = m_pUpdateNotice->Info();
    constexpr float PADDING = 10.0f;
    constexpr float ROUNDING = 6.0f;
    constexpr float ACCENT_WIDTH = 4.0f;
    const ImGuiStyle& style = ImGui::GetStyle();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    const float textLeft = PADDING + ACCENT_WIDTH;
    const float wrapWidth = std::max(1.0f, width - textLeft - PADDING);
    const char* pMessage = lang.Word("update_banner_message");
    const float titleHeight = ImGui::GetTextLineHeight();
    const float messageHeight = ImGui::CalcTextSize(pMessage, nullptr, false, wrapWidth).y;
    const float buttonHeight = ImGui::GetFrameHeight();
    const float lineGap = style.ItemSpacing.y * 0.5f;
    const float height = PADDING * 2.0f + titleHeight + lineGap + messageHeight + style.ItemSpacing.y + buttonHeight;
    const ImVec2 end(origin.x + width, origin.y + height);
    ImDrawList* pDrawList = ImGui::GetWindowDrawList();
    pDrawList->AddRectFilled(origin, end, IM_COL32(70, 150, 240, 38), ROUNDING);
    pDrawList->AddRect(origin, end, IM_COL32(70, 150, 240, 150), ROUNDING);
    pDrawList->AddRectFilled(origin, ImVec2(origin.x + ACCENT_WIDTH, end.y), IM_COL32(70, 150, 240, 230), ROUNDING,
                             ImDrawFlags_RoundTopLeft | ImDrawFlags_RoundBottomLeft);
    ImGui::SetCursorScreenPos(ImVec2(origin.x + textLeft, origin.y + PADDING));
    ImGui::TextColored(ImVec4(0.45f, 0.72f, 1.0f, 1.0f), "%s", lang.Word("update_banner_title"));
    ImGui::SameLine();
    ImGui::TextDisabled("%s -> %s", info.m_CurrentVersion.c_str(), info.m_LatestVersion.c_str());
    ImGui::SetCursorScreenPos(ImVec2(origin.x + textLeft, origin.y + PADDING + titleHeight + lineGap));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrapWidth);
    ImGui::TextUnformatted(pMessage);
    ImGui::PopTextWrapPos();
    ImGui::SetCursorScreenPos(ImVec2(origin.x + textLeft, end.y - PADDING - buttonHeight));
    if (!m_pUpdateNotice->DownloadUrl().empty())
    {
        const std::string label = std::string(lang.Word("update_download")) + "##hub_update_download";
        if (CHubWidgets::Button(label.c_str(), ImVec2(0.0f, 0.0f), "primary"))
        {
            m_pUpdateNotice->OpenDownload();
        }
        ImGui::SameLine();
    }
    if (!info.m_vChangelog.empty() || !info.m_ReleaseUrl.empty())
    {
        const std::string label = std::string(lang.Word("update_release_notes")) + "##hub_update_notes";
        if (ImGui::Button(label.c_str()))
        {
            m_pUpdateNotice->OpenChangelog();
        }
        ImGui::SameLine();
    }
    const std::string skipLabel = std::string(lang.Word("update_skip_version")) + "##hub_update_skip";
    if (ImGui::Button(skipLabel.c_str()))
    {
        m_pUpdateNotice->Skip(*m_pPreferences);
    }
    ImGui::SameLine();
    const std::string laterLabel = std::string(lang.Word("update_later")) + "##hub_update_later";
    if (ImGui::Button(laterLabel.c_str()))
    {
        m_pUpdateNotice->Dismiss();
    }
    ImGui::SetCursorScreenPos(ImVec2(origin.x, end.y));
    ImGui::Dummy(ImVec2(width, style.ItemSpacing.y));
}

void CHubApp::DrawBetaBanner()
{
    if (!quark::IsBetaVersion(QUARK_ENGINE_VERSION))
    {
        return;
    }
    constexpr float PADDING = 10.0f;
    constexpr float ROUNDING = 6.0f;
    constexpr float ACCENT_WIDTH = 4.0f;
    const ImGuiStyle& style = ImGui::GetStyle();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    const float textLeft = PADDING + ACCENT_WIDTH;
    const float wrapWidth = std::max(1.0f, width - textLeft - PADDING);
    const char* pTitle = lang.Word("beta_banner_title");
    const char* pMessage = lang.Word("beta_banner_message");
    const float titleHeight = ImGui::GetTextLineHeight();
    const float messageHeight = ImGui::CalcTextSize(pMessage, nullptr, false, wrapWidth).y;
    const float lineGap = style.ItemSpacing.y * 0.5f;
    const float height = PADDING * 2.0f + titleHeight + lineGap + messageHeight;
    const ImVec2 end(origin.x + width, origin.y + height);
    ImDrawList* pDrawList = ImGui::GetWindowDrawList();
    pDrawList->AddRectFilled(origin, end, IM_COL32(230, 160, 40, 38), ROUNDING);
    pDrawList->AddRect(origin, end, IM_COL32(230, 160, 40, 150), ROUNDING);
    pDrawList->AddRectFilled(origin, ImVec2(origin.x + ACCENT_WIDTH, end.y), IM_COL32(230, 160, 40, 230), ROUNDING,
                             ImDrawFlags_RoundTopLeft | ImDrawFlags_RoundBottomLeft);
    ImGui::SetCursorScreenPos(ImVec2(origin.x + textLeft, origin.y + PADDING));
    ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "%s", pTitle);
    ImGui::SameLine();
    ImGui::TextDisabled("%s", QUARK_ENGINE_VERSION);
    ImGui::SetCursorScreenPos(ImVec2(origin.x + textLeft, origin.y + PADDING + titleHeight + lineGap));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + wrapWidth);
    ImGui::TextUnformatted(pMessage);
    ImGui::PopTextWrapPos();
    ImGui::SetCursorScreenPos(ImVec2(origin.x, end.y));
    ImGui::Dummy(ImVec2(width, style.ItemSpacing.y));
}

void CHubApp::DrawProjectList()
{
    const float bannerTop = ImGui::GetCursorPosY();
    DrawUpdateBanner();
    DrawBetaBanner();
    const float bannerHeight = ImGui::GetCursorPosY() - bannerTop;
    ImGui::BeginChild("##list", ImVec2(0, static_cast<float>(GetScreenHeight()) - 90 - bannerHeight), false);

    if (m_State.m_vProjects.empty())
    {
        CHubWidgets::DrawCenteredHint(lang.Word("no_projects"));
    }

    for (int index = 0; index < static_cast<int>(m_State.m_vProjects.size()); index++)
    {
        DrawProjectCard(index);
    }

    ImGui::EndChild();

    if (m_State.m_SelectedProject < 0 || m_State.m_SelectedProject >= static_cast<int>(m_State.m_vProjects.size()))
    {
        return;
    }

    if (CHubWidgets::Button(lang.Word("open_selected"), ImVec2(140, 30), "secondary"))
    {
        OpenProject(m_State.m_vProjects[m_State.m_SelectedProject].m_Path);
    }
}

void CHubApp::DrawHeader()
{
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4);
    ImGui::Text("QUARK HUB");
    ImGui::SameLine();
    ImGui::TextDisabled("  %s", lang.Word("project_manager"));

    constexpr float BUTTON_HEIGHT = 28.0f;
    const std::string createLabel = std::string("+ ") + lang.Word("create_project");
    const float importWidth = CHubWidgets::GetButtonWidth(lang.Word("import_project"), 120.0f);
    const float createWidth = CHubWidgets::GetButtonWidth(createLabel.c_str(), 134.0f);
    const float pluginsWidth = CHubWidgets::GetButtonWidth(lang.Word("plugins"), 80.0f);
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    ImGui::SameLine(ImGui::GetWindowWidth() - ImGui::GetStyle().WindowPadding.x - importWidth - createWidth -
                    pluginsWidth - spacing * 2.0f);
    if (ImGui::Button(lang.Word("import_project"), ImVec2(importWidth, BUTTON_HEIGHT)))
    {
        const std::string picked = CDesktopIntegration::OpenFileDialog(
            "*.quarkproj", "Quark Project (*.quarkproj)\0*.quarkproj\0All Files (*.*)\0*.*\0");
        if (!picked.empty())
        {
            ImportProject(picked);
            Refresh();
        }
    }

    ImGui::SameLine();
    if (CHubWidgets::Button(createLabel.c_str(), ImVec2(createWidth, BUTTON_HEIGHT), "secondary"))
    {
        m_State.m_aCreateName[0] = '\0';
        snprintf(m_State.m_aCreatePath, sizeof(m_State.m_aCreatePath), "%s", ProjectsRoot());
        m_State.m_CreateError.clear();
        RefreshTemplates();
        m_State.m_ShowCreate = true;
    }

    ImGui::SameLine();
    if (ImGui::Button(lang.Word("plugins"), ImVec2(pluginsWidth, BUTTON_HEIGHT)))
    {
        m_PluginManager.Open();
    }

    ImGui::Separator();
    ImGui::Spacing();
}

void CHubApp::DrawTemplateList(const ImVec2& size)
{
    if (ImGui::BeginChild("##templates", size, ImGuiChildFlags_Borders))
    {
        const ImVec2 padding = ImGui::GetStyle().FramePadding;
        const float previewHeight = TEMPLATE_ROW_HEIGHT - padding.y * 2.0f;
        const float previewWidth = previewHeight / TEMPLATE_PREVIEW_ASPECT;
        for (int i = 0; i < static_cast<int>(m_State.m_vTemplates.size()); ++i)
        {
            const SHubTemplate& entry = m_State.m_vTemplates[static_cast<size_t>(i)];
            ImGui::PushID(i);
            const ImVec2 rowPosition = ImGui::GetCursorScreenPos();
            if (ImGui::Selectable("##template", m_State.m_SelectedTemplate == i, ImGuiSelectableFlags_None,
                                  ImVec2(0.0f, TEMPLATE_ROW_HEIGHT)))
            {
                m_State.m_SelectedTemplate = i;
            }

            ImDrawList* pDrawList = ImGui::GetWindowDrawList();
            if (m_State.m_SelectedTemplate == i)
            {
                pDrawList->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
                                   ImGui::GetColorU32(ImGuiCol_CheckMark), ImGui::GetStyle().FrameRounding);
            }
            const ImVec2 previewMin(rowPosition.x + padding.x, rowPosition.y + padding.y);
            const ImVec2 previewMax(previewMin.x + previewWidth, previewMin.y + previewHeight);
            pDrawList->AddRectFilled(previewMin, previewMax, ImGui::GetColorU32(ImGuiCol_FrameBg));
            if (entry.m_Preview.id != 0)
            {
                QcImGuiAddImage(pDrawList, &entry.m_Preview, previewMin, previewMax);
            }

            const float textX = previewMax.x + padding.x * 2.0f;
            const float lineHeight = ImGui::GetTextLineHeightWithSpacing();
            const float textY = rowPosition.y + (TEMPLATE_ROW_HEIGHT - lineHeight * 2.0f) * 0.5f;
            pDrawList->AddText(ImVec2(textX, textY), ImGui::GetColorU32(ImGuiCol_Text),
                               lang.Word(entry.m_Template.m_Name));
            pDrawList->AddText(ImVec2(textX, textY + lineHeight), ImGui::GetColorU32(ImGuiCol_TextDisabled),
                               CProjectService::GetModeName(entry.m_Template.m_Mode));
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
}

void CHubApp::DrawTemplateDetails(const ImVec2& size)
{
    if (ImGui::BeginChild("##template_details", size))
    {
        const SHubTemplate& entry = m_State.m_vTemplates[static_cast<size_t>(m_State.m_SelectedTemplate)];
        const float width = ImGui::GetContentRegionAvail().x;
        const ImVec2 previewSize(width, width * TEMPLATE_PREVIEW_ASPECT);
        const ImVec2 previewMin = ImGui::GetCursorScreenPos();
        const ImVec2 previewMax(previewMin.x + previewSize.x, previewMin.y + previewSize.y);
        ImDrawList* pDrawList = ImGui::GetWindowDrawList();
        pDrawList->AddRectFilled(previewMin, previewMax, ImGui::GetColorU32(ImGuiCol_FrameBg));
        if (entry.m_Preview.id != 0)
        {
            QcImGuiAddImage(pDrawList, &entry.m_Preview, previewMin, previewMax);
        }
        ImGui::Dummy(previewSize);
        ImGui::Spacing();
        ImGui::Text("%s", lang.Word(entry.m_Template.m_Name));
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped("%s", lang.Word(entry.m_Template.m_Description));
        ImGui::PopStyleColor();
    }
    ImGui::EndChild();
}

void CHubApp::DrawCreatePopup()
{
    if (!CHubWidgets::BeginModal(lang.Word("create_project"), m_State.m_ShowCreate, ImVec2(780.0f, 478.0f)))
    {
        return;
    }

    constexpr float LIST_WIDTH = 300.0f;
    constexpr float TEMPLATES_HEIGHT = 336.0f;
    constexpr float BROWSE_WIDTH = 90.0f;
    DrawTemplateList(ImVec2(LIST_WIDTH, TEMPLATES_HEIGHT));
    ImGui::SameLine();
    DrawTemplateDetails(ImVec2(0.0f, TEMPLATES_HEIGHT));

    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float locationX = ImGui::GetCursorPosX() + LIST_WIDTH + spacing;
    ImGui::Spacing();
    ImGui::Text("%s", lang.Word("project_name"));
    ImGui::SameLine(locationX);
    ImGui::Text("%s", lang.Word("location"));
    ImGui::SetNextItemWidth(LIST_WIDTH);
    if (ImGui::InputText("##cname", m_State.m_aCreateName, sizeof(m_State.m_aCreateName)))
    {
        m_State.m_CreateError.clear();
    }
    ImGui::SameLine(locationX);
    ImGui::SetNextItemWidth(-(BROWSE_WIDTH + spacing));
    if (ImGui::InputText("##cpath", m_State.m_aCreatePath, sizeof(m_State.m_aCreatePath)))
    {
        m_State.m_CreateError.clear();
    }
    ImGui::SameLine();
    if (ImGui::Button(lang.Word("browse"), ImVec2(BROWSE_WIDTH, 0.0f)))
    {
        const std::string picked = CDesktopIntegration::SelectFolderDialog(lang.Word("select_project_loc"));
        if (!picked.empty())
        {
            snprintf(m_State.m_aCreatePath, sizeof(m_State.m_aCreatePath), "%s", picked.c_str());
            m_State.m_CreateError.clear();
        }
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    const bool canCreate = m_State.m_aCreateName[0] != '\0' && m_State.m_aCreatePath[0] != '\0';
    ImGui::BeginDisabled(!canCreate);
    if (CHubWidgets::Button(lang.Word("create"), ImVec2(110.0f, 30.0f), "primary", !canCreate))
    {
        const SHubTemplate& entry = m_State.m_vTemplates[static_cast<size_t>(m_State.m_SelectedTemplate)];
        m_State.m_CreateError = CreateProject(m_State.m_aCreateName, m_State.m_aCreatePath, entry.m_Template);
        if (m_State.m_CreateError.empty())
        {
            Refresh();
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::EndDisabled();

    ImGui::SameLine();
    if (ImGui::Button(lang.Word("cancel"), ImVec2(110.0f, 30.0f)))
    {
        ImGui::CloseCurrentPopup();
    }
    if (!m_State.m_CreateError.empty())
    {
        ImGui::SameLine();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (30.0f - ImGui::GetFrameHeight()) * 0.5f);
        CHubWidgets::DrawError(m_State.m_CreateError);
    }

    ImGui::EndPopup();
}

void CHubApp::DrawRenamePopup()
{
    if (!CHubWidgets::BeginModal(lang.Word("rename_project"), m_State.m_ShowRename, ImVec2(380.0f, 0.0f)))
    {
        return;
    }

    ImGui::Text("%s", lang.Word("new_name"));
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::InputText("##rname", m_State.m_aRenameBuffer, sizeof(m_State.m_aRenameBuffer)))
    {
        m_State.m_RenameError.clear();
    }
    CHubWidgets::DrawError(m_State.m_RenameError);
    CHubWidgets::DrawSeparator();

    if (ImGui::Button(lang.Word("rename"), ImVec2(110.0f, 28.0f)))
    {
        const SHubProject& project = m_State.m_vProjects[static_cast<size_t>(m_State.m_RenameProjectIndex)];
        m_State.m_RenameError = RenameProject(std::string(project.m_Path), m_State.m_aRenameBuffer);
        if (m_State.m_RenameError.empty())
        {
            Refresh();
            m_State.m_SelectedProject = -1;
            ImGui::CloseCurrentPopup();
        }
    }

    ImGui::SameLine();
    if (ImGui::Button(lang.Word("cancel"), ImVec2(110.0f, 28.0f)))
    {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void CHubApp::DrawDeletePopup()
{
    if (!CHubWidgets::BeginModal(lang.Word("delete_project"), m_State.m_ShowDelete, ImVec2(380.0f, 0.0f)))
    {
        return;
    }

    const std::string path = m_State.m_vProjects[static_cast<size_t>(m_State.m_SelectedProject)].m_Path;
    ImGui::Text(lang.Word("delete_project_ask"),
                m_State.m_vProjects[static_cast<size_t>(m_State.m_SelectedProject)].m_Name.c_str());
    CHubWidgets::DrawError(m_State.m_DeleteError);
    CHubWidgets::DrawSeparator();

    if (CHubWidgets::Button(lang.Word("delete"), ImVec2(110.0f, 28.0f), "danger"))
    {
        if (DeleteProject(path))
        {
            Refresh();
            m_State.m_SelectedProject = -1;
            ImGui::CloseCurrentPopup();
        }
        else
        {
            m_State.m_DeleteError = "project_delete_failed";
        }
    }

    ImGui::SameLine();
    if (ImGui::Button(lang.Word("cancel"), ImVec2(110.0f, 28.0f)))
    {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void CHubApp::DrawVersionWarningPopup()
{
    if (!CHubWidgets::BeginModal(lang.Word("version_mismatch"), m_State.m_ShowVersionWarning, ImVec2(480.0f, 0.0f)))
    {
        return;
    }

    ImGui::TextWrapped(lang.Word("version_mismatch_msg"), m_State.m_SavedVersion.c_str(), QUARK_ENGINE_VERSION);
    CHubWidgets::DrawSeparator();

    if (ImGui::Button(lang.Word("open_anyway"), ImVec2(130.0f, 28.0f)))
    {
        m_PendingResult = m_State.m_PendingOpenPath;
        m_ShouldExit = true;
        ImGui::CloseCurrentPopup();
    }

    ImGui::SameLine();
    if (ImGui::Button(lang.Word("cancel"), ImVec2(110.0f, 28.0f)))
    {
        m_State.m_PendingOpenPath.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

std::string CHubApp::Run(CPreferences& preferences, CUpdateNotice& updateNotice)
{
    m_pPreferences = &preferences;
    m_pUpdateNotice = &updateNotice;

    std::error_code error;
    fs::create_directories(ProjectsRoot(), error);
    Refresh();
    snprintf(m_State.m_aCreatePath, sizeof(m_State.m_aCreatePath), "%s", ProjectsRoot());

    m_PendingResult.clear();
    m_ShouldExit = false;
    double fadeStartTime = -1.0;

    while (!WindowShouldClose())
    {
        if (m_ShouldExit && fadeStartTime < 0.0)
        {
            fadeStartTime = GetTime();
        }
        const float fade =
            fadeStartTime < 0.0 ? 0.0f : static_cast<float>((GetTime() - fadeStartTime) / HUB_FADE_SECONDS);
        if (fade >= 1.0f)
        {
            break;
        }
        m_pUpdateNotice->Poll();
        BeginDrawing();
        ClearBackground(ToQuarkColor(ImGui::GetStyle().Colors[ImGuiCol_WindowBg]));
        QcImGuiBegin();

        const bool rtl = CLanguageManager::Get().m_Current == "arabic";
        if (rtl)
        {
            ImGui::PushStyleVar(ImGuiStyleVar_WindowTitleAlign, ImVec2(1.0f, 0.5f));
            ImGui::PushStyleVar(ImGuiStyleVar_ButtonTextAlign, ImVec2(1.0f, 0.5f));
            ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, ImVec2(1.0f, 0.5f));
        }

        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(ImVec2(static_cast<float>(GetScreenWidth()), static_cast<float>(GetScreenHeight())));
        ImGui::Begin("##hub", nullptr,
                     ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar |
                         ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoBringToFrontOnFocus);

        DrawHeader();
        DrawProjectList();
        ImGui::End();

        DrawCreatePopup();
        DrawRenamePopup();
        DrawDeletePopup();
        DrawVersionWarningPopup();
        m_pUpdateNotice->DrawChangelogPopup();
        m_PluginManager.Draw();
        if (fadeStartTime >= 0.0)
        {
            DrawFadeOverlay(fade);
        }

        if (rtl)
        {
            ImGui::PopStyleVar(3);
        }

        QcImGuiEnd();
        EndDrawing();
    }

    UnloadTemplates();
    m_PluginManager.Unload();
    m_pPreferences = nullptr;
    m_pUpdateNotice = nullptr;
    return m_PendingResult;
}

void CHubApp::DrawFadeOverlay(float fade)
{
    const ImVec2 size(static_cast<float>(GetScreenWidth()), static_cast<float>(GetScreenHeight()));
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
    ImGui::SetNextWindowSize(size);
    ImGui::SetNextWindowFocus();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::Begin("##HubFade", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNav);
    ImGui::PopStyleVar();
    const int alpha = static_cast<int>(std::clamp(fade, 0.0f, 1.0f) * 255.0f);
    ImGui::GetForegroundDrawList()->AddRectFilled(ImVec2(0.0f, 0.0f), size, IM_COL32(0, 0, 0, alpha));
    ImGui::End();
}
