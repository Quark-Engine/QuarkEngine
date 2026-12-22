#include "hub_plugin_manager.h"

#include "hub_widgets.h"
#include "language_manager.h"
#include "qcImGui.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;

#define lang CLanguageManager::Get()

namespace
{
    constexpr const char* PLUGINS_ROOT = "plugins";
#ifdef _WIN32
    constexpr const char* PLUGIN_EXTENSION = ".dll";
#elif __APPLE__
    constexpr const char* PLUGIN_EXTENSION = ".dylib";
#else
    constexpr const char* PLUGIN_EXTENSION = ".so";
#endif

    std::string ReadDescription(const fs::path& metaPath)
    {
        const std::string prefix = "description=";
        std::ifstream file(metaPath);
        std::string line;
        while (std::getline(file, line))
        {
            if (line.starts_with(prefix))
            {
                return line.substr(prefix.size());
            }
        }
        return "";
    }

    fs::path GetDisabledMark(const fs::path& pluginPath)
    {
        return pluginPath.parent_path() / (pluginPath.stem().string() + ".disabled");
    }

    std::vector<fs::path> ListDirectory(const fs::path& directory)
    {
        std::vector<fs::path> vPaths;
        std::error_code error;
        const fs::directory_iterator end;
        for (fs::directory_iterator it(directory, error); !error && it != end; it.increment(error))
        {
            vPaths.push_back(it->path());
        }
        return vPaths;
    }

    bool ReadPlugin(const fs::path& path, SHubPlugin& outPlugin)
    {
        std::error_code error;
        const bool isFolder = fs::is_directory(path, error);
        fs::path binary = path;
        if (isFolder)
        {
            const std::vector<fs::path> vFiles = ListDirectory(path);
            const auto it = std::find_if(vFiles.begin(), vFiles.end(),
                                         [](const fs::path& file)
                                         {
                                             return file.extension() == PLUGIN_EXTENSION;
                                         });
            binary = it != vFiles.end() ? *it : fs::path();
        }
        if (binary.extension() != PLUGIN_EXTENSION)
        {
            return false;
        }

        outPlugin.m_Path = binary.string();
        outPlugin.m_Name = isFolder ? path.filename().string() : path.stem().string();
        outPlugin.m_Enabled = !fs::exists(GetDisabledMark(binary), error);
        const fs::path directory = binary.parent_path();
        const fs::path iconPath = directory / (isFolder ? "icon.png" : outPlugin.m_Name + ".png");
        outPlugin.m_Description = ReadDescription(directory / (isFolder ? "meta.txt" : outPlugin.m_Name + ".meta"));
        if (outPlugin.m_Description.empty())
        {
            outPlugin.m_Description = lang.Word("no_description_provided");
        }
        if (fs::is_regular_file(iconPath, error))
        {
            outPlugin.m_Icon = LoadTexture(iconPath.string().c_str());
        }
        return true;
    }

    ImVec4 GetBadgeColor(const std::string& name)
    {
        constexpr std::array<ImVec4, 6> aPalette = {
            ImVec4(0.20f, 0.55f, 0.95f, 1.0f), ImVec4(0.18f, 0.72f, 0.56f, 1.0f), ImVec4(0.85f, 0.45f, 0.20f, 1.0f),
            ImVec4(0.65f, 0.35f, 0.90f, 1.0f), ImVec4(0.90f, 0.70f, 0.10f, 1.0f), ImVec4(0.85f, 0.25f, 0.35f, 1.0f),
        };
        size_t hash = 0;
        for (const char c : name)
        {
            hash = hash * 31 + static_cast<unsigned char>(c);
        }
        return aPalette[hash % aPalette.size()];
    }

    void DrawBadge(const SHubPlugin& plugin, const ImVec2& position, float size, float fontSize)
    {
        ImDrawList* pDrawList = ImGui::GetWindowDrawList();
        const ImVec2 end(position.x + size, position.y + size);
        if (plugin.m_Icon.id != 0)
        {
            QcImGuiAddImage(pDrawList, &plugin.m_Icon, position, end);
            return;
        }
        const std::string letter(1, static_cast<char>(std::toupper(static_cast<unsigned char>(plugin.m_Name.front()))));
        const ImVec2 textSize = ImGui::GetFont()->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, letter.c_str());
        pDrawList->AddRectFilled(position, end, ImGui::ColorConvertFloat4ToU32(GetBadgeColor(plugin.m_Name)),
                                 size * 0.125f);
        pDrawList->AddText(nullptr, fontSize,
                           ImVec2(position.x + (size - textSize.x) * 0.5f, position.y + (size - textSize.y) * 0.5f),
                           IM_COL32(255, 255, 255, 230), letter.c_str());
    }
} // anonymous

CHubPluginManager::~CHubPluginManager()
{
    Unload();
}

void CHubPluginManager::Unload()
{
    for (const SHubPlugin& plugin : m_vPlugins)
    {
        if (plugin.m_Icon.id != 0)
        {
            UnloadTexture(plugin.m_Icon);
        }
    }
    m_vPlugins.clear();
    m_Selected = -1;
}

void CHubPluginManager::Open()
{
    Refresh();
    m_IsOpen = true;
}

void CHubPluginManager::Refresh()
{
    Unload();
    for (const fs::path& path : ListDirectory(PLUGINS_ROOT))
    {
        SHubPlugin plugin;
        if (ReadPlugin(path, plugin))
        {
            m_vPlugins.push_back(std::move(plugin));
        }
    }
    std::sort(m_vPlugins.begin(), m_vPlugins.end(),
              [](const SHubPlugin& a, const SHubPlugin& b)
              {
                  return a.m_Name < b.m_Name;
              });
}

void CHubPluginManager::DeletePlugin(const SHubPlugin& plugin)
{
    std::error_code error;
    const fs::path binary(plugin.m_Path);
    const bool isInRoot = fs::equivalent(binary.parent_path(), PLUGINS_ROOT, error);
    if (!error && !isInRoot)
    {
        fs::remove_all(binary.parent_path(), error);
    }
    else
    {
        fs::remove(binary, error);
        fs::remove(GetDisabledMark(binary), error);
    }
    if (error)
    {
        TraceLog(LogLevel::Error, "HUB", TextFormat("Failed to delete the plugin: %s", error.message().c_str()));
    }
}

void CHubPluginManager::Draw()
{
    if (!m_IsOpen)
    {
        return;
    }
    const ImVec2 screenSize = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowSize(ImVec2(720.0f, 480.0f), ImGuiCond_Always);
    ImGui::SetNextWindowPos(ImVec2(screenSize.x * 0.5f, screenSize.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    if (ImGui::Begin(TextFormat("%s###pmgr", lang.Word("plugin_manager")), &m_IsOpen) &&
        ImGui::BeginTabBar("##pmgr_tabs"))
    {
        if (ImGui::BeginTabItem(lang.Word("installed")))
        {
            DrawInstalled();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem(lang.Word("explore")))
        {
            DrawExplore();
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::End();
}

void CHubPluginManager::DrawInstalled()
{
    if (ImGui::BeginChild("##pmgr_list", ImVec2(220.0f, -1.0f), ImGuiChildFlags_Borders))
    {
        if (m_vPlugins.empty())
        {
            CHubWidgets::DrawCenteredHint(lang.Word("no_plugins_installed"));
        }
        for (int index = 0; index < static_cast<int>(m_vPlugins.size()); ++index)
        {
            DrawPluginCard(index);
        }
    }
    ImGui::EndChild();

    ImGui::SameLine();
    if (ImGui::BeginChild("##pmgr_detail", ImVec2(-1.0f, -1.0f)))
    {
        if (m_Selected >= 0 && m_Selected < static_cast<int>(m_vPlugins.size()))
        {
            DrawDetails(m_vPlugins[static_cast<size_t>(m_Selected)]);
        }
        else
        {
            CHubWidgets::DrawCenteredHint(lang.Word("select_a_plugin_to_view_details"));
        }
    }
    ImGui::EndChild();
}

void CHubPluginManager::DrawExplore()
{
    const char* pTitle = lang.Word("browse_online_plugins");
    const char* pSubtitle = lang.Word("coming_soon");
    const ImVec2 available = ImGui::GetContentRegionAvail();
    const ImVec2 titleSize = ImGui::CalcTextSize(pTitle);
    const ImVec2 subtitleSize = ImGui::CalcTextSize(pSubtitle);
    const float height = titleSize.y + ImGui::GetStyle().ItemSpacing.y + subtitleSize.y;
    ImGui::SetCursorPos(ImVec2((available.x - titleSize.x) * 0.5f, (available.y - height) * 0.5f));
    ImGui::Text("%s", pTitle);
    ImGui::SetCursorPosX((available.x - subtitleSize.x) * 0.5f);
    ImGui::TextDisabled("%s", pSubtitle);
}

void CHubPluginManager::DrawPluginCard(int index)
{
    constexpr float CARD_HEIGHT = 46.0f;
    constexpr float BADGE_SIZE = 26.0f;
    const SHubPlugin& plugin = m_vPlugins[static_cast<size_t>(index)];
    ImGui::PushID(index);
    const ImVec2 position = ImGui::GetCursorScreenPos();
    const float width = ImGui::GetContentRegionAvail().x;
    if (ImGui::InvisibleButton("##card", ImVec2(width, CARD_HEIGHT)))
    {
        m_Selected = index;
    }
    CHubWidgets::DrawCard(position, ImVec2(position.x + width, position.y + CARD_HEIGHT), m_Selected == index,
                          ImGui::IsItemHovered());

    const ImVec2 badge(position.x + 8.0f, position.y + 10.0f);
    DrawBadge(plugin, badge, BADGE_SIZE, ImGui::GetFontSize());
    if (!plugin.m_Enabled)
    {
        ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(badge.x + BADGE_SIZE - 2.0f, badge.y + 2.0f), 5.0f,
                                                    IM_COL32(200, 60, 60, 255));
    }

    ImGui::SetCursorScreenPos(ImVec2(position.x + 44.0f, position.y + 14.0f));
    ImGui::BeginDisabled(!plugin.m_Enabled);
    ImGui::Text("%s", plugin.m_Name.c_str());
    ImGui::EndDisabled();
    ImGui::SetCursorScreenPos(ImVec2(position.x, position.y + CARD_HEIGHT + 3.0f));
    ImGui::Dummy(ImVec2(width, 0.0f));
    ImGui::PopID();
}

void CHubPluginManager::DrawDetails(SHubPlugin& plugin)
{
    constexpr float MARGIN = 8.0f;
    constexpr float ICON_SIZE = 64.0f;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 icon(origin.x + MARGIN, origin.y + MARGIN);
    const float textX = icon.x + ICON_SIZE + 14.0f;
    DrawBadge(plugin, icon, ICON_SIZE, 28.0f);

    ImGui::SetCursorScreenPos(ImVec2(textX, icon.y + 4.0f));
    ImGui::Text("%s", plugin.m_Name.c_str());
    ImGui::SetCursorScreenPos(ImVec2(textX, icon.y + 26.0f));
    ImGui::TextColored(plugin.m_Enabled ? ImVec4(0.3f, 0.8f, 0.4f, 1.0f) : ImVec4(0.7f, 0.3f, 0.3f, 1.0f), "%s",
                       lang.Word(plugin.m_Enabled ? "enabled" : "disabled"));

    ImGui::SetCursorScreenPos(ImVec2(origin.x, icon.y + ICON_SIZE + 18.0f));
    ImGui::Separator();
    ImGui::Spacing();
    ImGui::TextWrapped("%s", plugin.m_Description.c_str());
    ImGui::Spacing();
    ImGui::TextDisabled(lang.Word("path_n"), plugin.m_Path.c_str());

    ImGui::SetCursorScreenPos(ImVec2(origin.x, ImGui::GetWindowPos().y + ImGui::GetWindowHeight() - 44.0f));
    ImGui::Separator();
    ImGui::Spacing();
    DrawActions(plugin);
}

void CHubPluginManager::DrawActions(SHubPlugin& plugin)
{
    const ImVec4 color = plugin.m_Enabled ? ImVec4(0.70f, 0.30f, 0.30f, 1.0f) : ImVec4(0.20f, 0.60f, 0.30f, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_Button, color);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(color.x + 0.1f, color.y + 0.1f, color.z + 0.1f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(color.x - 0.05f, color.y - 0.05f, color.z - 0.05f, 1.0f));
    if (ImGui::Button(lang.Word(plugin.m_Enabled ? "disable" : "enable"), ImVec2(110.0f, 28.0f)))
    {
        const fs::path mark = GetDisabledMark(plugin.m_Path);
        std::error_code error;
        if (plugin.m_Enabled)
        {
            std::ofstream file(mark);
        }
        else
        {
            fs::remove(mark, error);
        }
        plugin.m_Enabled = !fs::exists(mark, error);
    }
    ImGui::PopStyleColor(3);

    ImGui::SameLine();
    if (CHubWidgets::Button(lang.Word("delete"), ImVec2(90.0f, 28.0f), "danger"))
    {
        m_ShowDelete = true;
    }
    DrawDeletePopup(plugin);
}

void CHubPluginManager::DrawDeletePopup(const SHubPlugin& plugin)
{
    if (!CHubWidgets::BeginModal(lang.Word("confirm_delete_title"), m_ShowDelete, ImVec2(320.0f, 0.0f)))
    {
        return;
    }
    ImGui::Text(lang.Word("delete_plugin_n"), plugin.m_Name.c_str());
    ImGui::TextDisabled("%s", lang.Word("this_removes_the_file_from_disk"));
    CHubWidgets::DrawSeparator();

    const bool isConfirmed = CHubWidgets::Button(lang.Word("delete"), ImVec2(90.0f, 26.0f), "danger");
    ImGui::SameLine();
    if (ImGui::Button(lang.Word("cancel"), ImVec2(80.0f, 26.0f)) || isConfirmed)
    {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
    if (isConfirmed)
    {
        DeletePlugin(plugin);
        Refresh();
    }
}
