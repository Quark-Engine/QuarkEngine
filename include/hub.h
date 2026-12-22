#ifndef __HUB_H__
#define __HUB_H__

#include "QuarkCore/QuarkCore.hpp"
#include "editor/editor_preferences.h"
#include "engine/project_templates.h"
#include "hub_plugin_manager.h"
#include "project.h"
#include "qcImGui.h"

#include "imgui.h"

#include <string>
#include <vector>

class CUpdateNotice;

struct SHubProject
{
    std::string m_Name;
    std::string m_Path;
};

struct SHubTemplate
{
    quark::SProjectTemplate m_Template;
    Texture2D m_Preview = { 0 };
};

struct SHubState
{
    std::vector<SHubProject> m_vProjects;
    int m_SelectedProject = -1;

    bool m_ShowCreate = false;
    char m_aCreateName[256] = "";
    char m_aCreatePath[512] = "";
    std::vector<SHubTemplate> m_vTemplates;
    int m_SelectedTemplate = 0;
    std::string m_CreateError;

    bool m_ShowRename = false;
    int m_RenameProjectIndex = -1;
    char m_aRenameBuffer[256] = "";
    std::string m_RenameError;

    bool m_ShowDelete = false;
    std::string m_DeleteError;

    bool m_ShowVersionWarning = false;
    std::string m_PendingOpenPath;
    std::string m_SavedVersion;
};

class CHubApp
{
public:
    CHubApp() = default;
    ~CHubApp();

    CHubApp(const CHubApp&) = delete;
    CHubApp& operator=(const CHubApp&) = delete;

    std::string Run(CPreferences& preferences, CUpdateNotice& updateNotice);

    const SHubState& State() const
    {
        return m_State;
    }

private:
    static const char* ProjectsRoot();
    static const char* RegistryFile();

    void SaveRegistry();
    void Refresh();
    void RefreshTemplates();
    void UnloadTemplates();

    std::string CreateProject(const std::string& name, const std::string& base,
                              const quark::SProjectTemplate& projectTemplate);
    bool DeleteProject(const std::string& path);
    std::string RenameProject(const std::string& oldPath, const std::string& newName);
    void ImportProject(const std::string& manifestOrPath);
    void OpenProject(const std::string& path);

    void DrawFadeOverlay(float fade);
    void DrawProjectCard(int index);
    void DrawProjectList();
    void DrawUpdateBanner();
    void DrawBetaBanner();
    void DrawHeader();
    void DrawTemplateList(const ImVec2& size);
    void DrawTemplateDetails(const ImVec2& size);
    void DrawCreatePopup();
    void DrawRenamePopup();
    void DrawDeletePopup();
    void DrawVersionWarningPopup();

    SHubState m_State;
    CHubPluginManager m_PluginManager;

    std::string m_PendingResult;
    bool m_ShouldExit = false;

    CPreferences* m_pPreferences = nullptr;

    CUpdateNotice* m_pUpdateNotice = nullptr;
};

#endif // __HUB_H__
