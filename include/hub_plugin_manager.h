#ifndef __HUB_PLUGIN_MANAGER_H__
#define __HUB_PLUGIN_MANAGER_H__

#include "QuarkCore/QuarkCore.hpp"

#include "imgui.h"

#include <string>
#include <vector>

struct SHubPlugin
{
    std::string m_Name;
    std::string m_Path;
    std::string m_Description;
    bool m_Enabled = false;
    Texture2D m_Icon = { 0 };
};

class CHubPluginManager
{
public:
    CHubPluginManager() = default;
    ~CHubPluginManager();

    CHubPluginManager(const CHubPluginManager&) = delete;
    CHubPluginManager& operator=(const CHubPluginManager&) = delete;

    void Open();
    void Draw();
    void Unload();

private:
    void Refresh();
    void DeletePlugin(const SHubPlugin& plugin);
    void DrawInstalled();
    void DrawExplore();
    void DrawPluginCard(int index);
    void DrawDetails(SHubPlugin& plugin);
    void DrawActions(SHubPlugin& plugin);
    void DrawDeletePopup(const SHubPlugin& plugin);

    bool m_IsOpen = false;
    bool m_ShowDelete = false;
    std::vector<SHubPlugin> m_vPlugins;
    int m_Selected = -1;
};

#endif // __HUB_PLUGIN_MANAGER_H__
