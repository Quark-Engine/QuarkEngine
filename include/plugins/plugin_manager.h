#ifndef __PLUGIN_MANAGER_H__
#define __PLUGIN_MANAGER_H__

#include "plugin.h"
#include "plugins/plugin_api.h"
#include "dynamic_library.h"
#include <vector>
#include <algorithm>
#include <string>

struct SLoadedPlugin
{
    CDynamicLibrary m_Library;
    SPlugin* m_pPlugin;
    std::string m_FilePath;
};

struct SFailedPlugin
{
    std::string m_FilePath;
    EPluginLoadStatus m_Status;
    std::string m_Details;
};

struct SRegisteredUICallback
{
    SPlugin* m_pPlugin;
    EUIRegion m_Region;
    FPluginUICallback pfnCallback;
};

struct SRegisteredEventCallback
{
    SPlugin* m_pPlugin;
    EPluginEvent m_Event;
    FPluginEventCallback pfnCallback;
};

class CPluginManager
{
public:
    void LoadAll(const std::string& pluginDir, SPluginContext* pCtx);
    void LoadOne(const std::string& filepath, SPluginContext* pCtx);
    void SetDisabledPlugins(const std::vector<std::string>& vPluginPaths);
    void UnloadPlugin(int index);
    void ForgetFailedPlugin(const std::string& filepath);
    void UnloadAll();
    void UpdateAll(SPluginContext& ctx);
    void DrawUiAll(SPluginContext& ctx);

    void RegisterUiCallback(EUIRegion region, FPluginUICallback callback);
    void DrawUiRegion(EUIRegion region, SPluginContext& ctx);
    void RegisterEventCallback(EPluginEvent event, FPluginEventCallback callback);
    void UnregisterEventCallback(EPluginEvent event, FPluginEventCallback callback);
    void DispatchEvent(EPluginEvent event, SPluginContext& ctx, int entityIndex);

    const std::vector<SLoadedPlugin>& GetPlugins() const
    {
        return m_vPlugins;
    }

    const std::vector<SFailedPlugin>& GetFailedPlugins() const
    {
        return m_vFailedPlugins;
    }

private:
    void Reject(const std::string& filepath, EPluginLoadStatus status, const std::string& details,
                const std::string& reason);
    void RemoveCallbacksForPlugin(SPlugin* pPlugin);

    std::vector<SLoadedPlugin> m_vPlugins;
    std::vector<SFailedPlugin> m_vFailedPlugins;
    std::vector<SRegisteredUICallback> m_vUiCallbacks;
    std::vector<SRegisteredEventCallback> m_vEventCallbacks;
    std::vector<std::string> m_vDisabledPlugins;
    SPlugin* m_pRegisteringPlugin = nullptr;
};

#endif // __PLUGIN_MANAGER_H__
