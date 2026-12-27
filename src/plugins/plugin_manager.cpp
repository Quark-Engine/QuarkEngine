#include "QuarkCore/QuarkCore.hpp"
#include "plugins/plugin_manager.h"
#include "engine/loading_progress.h"
#include <filesystem>
#include <iostream>
#include <string>
#include <system_error>
#include <imgui.h>
namespace fs = std::filesystem;

namespace
{
    std::string NormalizePluginPath(const std::string& path)
    {
        return fs::path(path).lexically_normal().string();
    }

    bool IsPluginLibrary(const fs::path& path)
    {
#ifdef _WIN32
        return path.extension() == ".dll";
#elif __APPLE__
        return path.extension() == ".dylib";
#else
        return path.extension() == ".so";
#endif
    }

    fs::path FindPluginLibrary(const fs::directory_entry& entry)
    {
        std::error_code error;
        if (entry.is_regular_file(error))
        {
            return IsPluginLibrary(entry.path()) ? entry.path() : fs::path();
        }
        if (!entry.is_directory(error))
        {
            return {};
        }

        const fs::directory_iterator end;
        fs::directory_iterator iterator(entry.path(), error);
        for (; !error && iterator != end; iterator.increment(error))
        {
            if (IsPluginLibrary(iterator->path()))
            {
                return iterator->path();
            }
        }
        return {};
    }
} // anonymous

void CPluginManager::Reject(const std::string& filepath, EPluginLoadStatus status, const std::string& details,
                            const std::string& reason)
{
    m_vFailedPlugins.push_back({ filepath, status, details });
    TraceLog(LogLevel::Error, "PLUGIN", ("Failed to load '" + filepath + "': " + reason).c_str());
}

void CPluginManager::ForgetFailedPlugin(const std::string& filepath)
{
    const std::string path = NormalizePluginPath(filepath);
    std::erase_if(m_vFailedPlugins,
                  [&path](const SFailedPlugin& plugin)
                  {
                      return NormalizePluginPath(plugin.m_FilePath) == path;
                  });
}

void CPluginManager::LoadOne(const std::string& filepath, SPluginContext* pCtx)
{
    ForgetFailedPlugin(filepath);
    CDynamicLibrary library;
    if (!library.Open(filepath))
    {
        Reject(filepath, EPluginLoadStatus::LIBRARY_ERROR, library.GetError(), library.GetError());
        return;
    }

    using FGetPluginFunc = SPlugin* (*)();
    using FGetApiVersionFunc = int (*)();
    const FGetPluginFunc pfnGetPlugin = reinterpret_cast<FGetPluginFunc>(library.GetSymbol("GetPlugin"));
    const FGetApiVersionFunc pfnGetApiVersion =
        reinterpret_cast<FGetApiVersionFunc>(library.GetSymbol("GetPluginApiVersion"));
    if (!pfnGetPlugin)
    {
        Reject(filepath, EPluginLoadStatus::NO_ENTRY_POINT, "", "missing 'GetPlugin' entry point");
        return;
    }

    const std::string hostVersion = quark::plugin_api::FormatVersion(PLUGIN_API_VERSION);
    if (!pfnGetApiVersion)
    {
        Reject(
            filepath, EPluginLoadStatus::API_MISSING, "",
            "it does not report a plugin API version, so it was built for an older version of the engine. Rebuild it "
            "with the plugins/plugin.h of this version (plugin API " +
                hostVersion + ") and QUARK_PLUGIN");
        return;
    }

    const int apiVersion = pfnGetApiVersion();
    const std::string pluginVersion = quark::plugin_api::FormatVersion(apiVersion);
    const EPluginLoadStatus status = quark::plugin_api::CheckVersion(apiVersion);
    if (status != EPluginLoadStatus::LOADED)
    {
        Reject(filepath, status, pluginVersion,
               "it was built for plugin API " + pluginVersion + ", this version of the engine has " + hostVersion +
                   (status == EPluginLoadStatus::API_TOO_NEW
                        ? ". Update the engine or get a build of the plugin for this version"
                        : ". Rebuild it with the plugins/plugin.h of this version"));
        return;
    }

    SPlugin* pPlugin = pfnGetPlugin();
    if (!pPlugin)
    {
        Reject(filepath, EPluginLoadStatus::NO_ENTRY_POINT, "", "'GetPlugin' returned no plugin");
        return;
    }

    m_vPlugins.push_back({ std::move(library), pPlugin, filepath });
    TraceLog(LogLevel::Info, "PLUGIN", TextFormat("Loaded '%s' v%s", pPlugin->m_pName, pPlugin->m_pVersion));

    if (pCtx != nullptr && pPlugin->pfnOnLoad)
    {
        m_pRegisteringPlugin = pPlugin;
        pCtx->m_DeltaTime = 0.0f;
        pCtx->m_EntityCount = 0;
        pCtx->m_pSelected = nullptr;
        pPlugin->pfnOnLoad(pCtx);
        m_pRegisteringPlugin = nullptr;
    }
}

void CPluginManager::SetDisabledPlugins(const std::vector<std::string>& vPluginPaths)
{
    m_vDisabledPlugins.clear();
    for (const std::string& path : vPluginPaths)
    {
        m_vDisabledPlugins.push_back(NormalizePluginPath(path));
    }
}

void CPluginManager::LoadAll(const std::string& pluginDir, SPluginContext* pCtx)
{
    std::error_code error;
    if (!fs::exists(pluginDir, error))
    {
        fs::create_directories(pluginDir, error);
        return;
    }

    const fs::directory_iterator end;
    fs::directory_iterator iterator(pluginDir, error);
    for (; !error && iterator != end; iterator.increment(error))
    {
        const fs::path bin = FindPluginLibrary(*iterator);
        if (bin.empty())
        {
            continue;
        }

        const std::string normalizedPath = NormalizePluginPath(bin.string());
        if (std::find(m_vDisabledPlugins.begin(), m_vDisabledPlugins.end(), normalizedPath) != m_vDisabledPlugins.end())
        {
            TraceLog(LogLevel::Info, "PLUGIN",
                     TextFormat("Skipping disabled plugin '%s'", bin.filename().string().c_str()));
            continue;
        }

        const fs::path sentinel = bin.parent_path() / (bin.stem().string() + ".disabled");
        std::error_code sentinelError;
        if (fs::exists(sentinel, sentinelError))
        {
            TraceLog(LogLevel::Info, "PLUGIN",
                     TextFormat("Skipping disabled plugin '%s'", bin.filename().string().c_str()));
            continue;
        }

        quark::CLoadingProgress::Get().Report(bin.string());
        LoadOne(bin.string(), pCtx);
    }
    if (error)
    {
        TraceLog(LogLevel::Warn, "PLUGIN", ("Could not read '" + pluginDir + "': " + error.message()).c_str());
    }
}

void CPluginManager::UnloadAll()
{
    for (auto& lp : m_vPlugins)
    {
        if (lp.m_pPlugin->pfnOnUnload)
        {
            lp.m_pPlugin->pfnOnUnload();
        }
    }
    m_vEventCallbacks.clear();
    m_vUiCallbacks.clear();
    m_vPlugins.clear();
    m_vFailedPlugins.clear();
}

void CPluginManager::RemoveCallbacksForPlugin(SPlugin* pPlugin)
{
    m_vUiCallbacks.erase(std::remove_if(m_vUiCallbacks.begin(), m_vUiCallbacks.end(),
                                        [pPlugin](const SRegisteredUICallback& callback)
                                        {
                                            return callback.m_pPlugin == pPlugin;
                                        }),
                         m_vUiCallbacks.end());
    m_vEventCallbacks.erase(std::remove_if(m_vEventCallbacks.begin(), m_vEventCallbacks.end(),
                                           [pPlugin](const SRegisteredEventCallback& callback)
                                           {
                                               return callback.m_pPlugin == pPlugin;
                                           }),
                            m_vEventCallbacks.end());
}

void CPluginManager::UnloadPlugin(int index)
{
    if (index < 0 || index >= static_cast<int>(m_vPlugins.size()))
    {
        return;
    }

    SLoadedPlugin& plugin = m_vPlugins[index];
    SPlugin* pPlugin = plugin.m_pPlugin;
    if (pPlugin->pfnOnUnload)
    {
        pPlugin->pfnOnUnload();
    }
    RemoveCallbacksForPlugin(pPlugin);
    m_vPlugins.erase(m_vPlugins.begin() + index);
}

void CPluginManager::UpdateAll(SPluginContext& ctx)
{
    for (auto& lp : m_vPlugins)
    {
        if (lp.m_pPlugin->pfnOnUpdate)
        {
            lp.m_pPlugin->pfnOnUpdate(&ctx);
        }
    }
}

void CPluginManager::DrawUiAll(SPluginContext& ctx)
{
    for (auto& lp : m_vPlugins)
    {
        if (lp.m_pPlugin->pfnOnDrawUI)
        {
            lp.m_pPlugin->pfnOnDrawUI(&ctx);
        }
    }
}

void CPluginManager::RegisterUiCallback(EUIRegion region, FPluginUICallback callback)
{
    m_vUiCallbacks.push_back({ m_pRegisteringPlugin, region, callback });
}

void CPluginManager::DrawUiRegion(EUIRegion region, SPluginContext& ctx)
{
    for (size_t callbackIndex = 0; callbackIndex < m_vUiCallbacks.size(); ++callbackIndex)
    {
        const SRegisteredUICallback cb = m_vUiCallbacks[callbackIndex];
        if (cb.m_Region == region)
        {
            cb.pfnCallback(&ctx);
        }
    }
}

void CPluginManager::RegisterEventCallback(EPluginEvent event, FPluginEventCallback callback)
{
    if (callback)
    {
        m_vEventCallbacks.push_back({ m_pRegisteringPlugin, event, callback });
    }
}

void CPluginManager::UnregisterEventCallback(EPluginEvent event, FPluginEventCallback callback)
{
    m_vEventCallbacks.erase(std::remove_if(m_vEventCallbacks.begin(), m_vEventCallbacks.end(),
                                           [event, callback](const SRegisteredEventCallback& registered)
                                           {
                                               return registered.m_Event == event && registered.pfnCallback == callback;
                                           }),
                            m_vEventCallbacks.end());
}

void CPluginManager::DispatchEvent(EPluginEvent event, SPluginContext& ctx, int entityIndex)
{
    const std::vector<SRegisteredEventCallback> vCallbacks = m_vEventCallbacks;
    for (const SRegisteredEventCallback& registered : vCallbacks)
    {
        if (registered.m_Event == event && registered.pfnCallback)
        {
            registered.pfnCallback(&ctx, event, entityIndex);
        }
    }
}
