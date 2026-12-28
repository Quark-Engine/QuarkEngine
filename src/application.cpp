#include "application.h"
#include "scripting/script_builder.h"
#include "scripting/script_engine.h"
#include "qcImGui.h"
#include "imgui.h"
#include "plugins/plugin_manager.h"
#include "language_manager.h"
#include "editor/editor_preferences.h"
#include "text_mesh.h"
#include "editor/editor_theme.h"
#include "editor/editor_collider_gizmos.h"
#include "editor/editor_entity.h"
#include "editor/editor_prefab_stage.h"
#include "editor/editor_gizmo.h"
#include "editor/editor_grid.h"
#include "editor/editor_scene_picker.h"
#include "editor/editor_scene_view2d.h"
#include "editor/editor_viewers.h"
#include "project.h"
#include "hub.h"
#include "tex.h"
#include "engine/frustum.h"
#include "engine/transform.h"
#include "engine/scene_camera.h"
#include "engine/scene_document.h"
#include "engine/scene_runtime.h"
#include "editor/runtime_builder.h"
#include "engine/animation_assets.h"
#include "engine/asset_paths.h"
#include "engine/audio_system.h"
#include "engine/canvas_system.h"
#include "engine/light_2d_renderer.h"
#include "engine/log_level.h"
#include "engine/particle_system.h"
#include "engine/profiler.h"
#include "engine/sprite_system.h"
#include "engine/bundled_devkit.h"
#include "engine/loading_progress.h"
#include "engine/localization.h"
#include "engine/ui_clip.h"
#include "engine/ui_font_cache.h"
#include "project_loading_screen.h"
#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <fstream>
#include <iostream>
#include <mutex>
#include <optional>
#include <SDL3/SDL_filesystem.h>
#include <SDL3/SDL_video.h>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#include <dxgi1_4.h>
#undef CloseWindow
#undef ShowCursor
#undef DrawText
#undef LoadImage
#undef PlaySound
#endif
namespace fs = std::filesystem;

namespace
{
    struct SSystemMemoryGpuSample
    {
        float m_RamUsedMb = 0.0f;
        float m_RamPeakMb = 0.0f;
        float m_RamPrivateMb = 0.0f;
        float m_VramUsedMb = 0.0f;
        float m_VramBudgetMb = 0.0f;
        std::string m_GpuName;
    };

    const char* BackendDisplayName(RendererType backend)
    {
        switch (backend)
        {
            case RendererType::OpenGL:
                return "OpenGL";
            case RendererType::D3D11:
                return "Direct3D 11";
            case RendererType::D3D12:
                return "Direct3D 12";
            case RendererType::Vulkan:
                return "Vulkan";
            default:
                return "Unknown";
        }
    }

    const char* BackendShortName(RendererType backend)
    {
        switch (backend)
        {
            case RendererType::OpenGL:
                return "OGL";
            case RendererType::D3D11:
                return "DX11";
            case RendererType::D3D12:
                return "DX12";
            case RendererType::Vulkan:
                return "VK";
            default:
                return "FPS";
        }
    }

    SSystemMemoryGpuSample SampleSystemMemoryAndGpu()
    {
        static SSystemMemoryGpuSample s_CachedSample{};
        static auto s_LastSampleTime = std::chrono::steady_clock::time_point{};
        const auto now = std::chrono::steady_clock::now();
        if (s_LastSampleTime.time_since_epoch().count() != 0 &&
            std::chrono::duration_cast<std::chrono::milliseconds>(now - s_LastSampleTime).count() < 250)
        {
            return s_CachedSample;
        }
        s_LastSampleTime = now;

        constexpr float BYTES_TO_MB = 1.0f / (1024.0f * 1024.0f);
#ifdef _WIN32
        PROCESS_MEMORY_COUNTERS_EX pmc{};
        pmc.cb = sizeof(pmc);
        if (K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc)))
        {
            s_CachedSample.m_RamUsedMb = static_cast<float>(pmc.WorkingSetSize) * BYTES_TO_MB;
            s_CachedSample.m_RamPeakMb = static_cast<float>(pmc.PeakWorkingSetSize) * BYTES_TO_MB;
            s_CachedSample.m_RamPrivateMb = static_cast<float>(pmc.PrivateUsage) * BYTES_TO_MB;
        }

        using FCreateDxgiFactory1 = HRESULT(WINAPI*)(REFIID, void**);
        static HMODULE s_pDxgiModule = LoadLibraryA("dxgi.dll");
        static auto s_pfnCreateFactory1 = s_pDxgiModule
            ? reinterpret_cast<FCreateDxgiFactory1>(GetProcAddress(s_pDxgiModule, "CreateDXGIFactory1"))
            : nullptr;
        static IDXGIAdapter3* s_pPrimaryAdapter = nullptr;
        static std::string s_ProbedRendererGpu;
        static bool s_AdapterProbed = false;

        const std::string rendererGpu = GetRendererGpuName();
        if (!s_AdapterProbed || rendererGpu != s_ProbedRendererGpu)
        {
            s_AdapterProbed = true;
            s_ProbedRendererGpu = rendererGpu;
            if (s_pPrimaryAdapter != nullptr)
            {
                s_pPrimaryAdapter->Release();
                s_pPrimaryAdapter = nullptr;
            }
            s_CachedSample.m_GpuName = rendererGpu;
            s_CachedSample.m_VramUsedMb = 0.0f;
            s_CachedSample.m_VramBudgetMb = 0.0f;
            if (s_pfnCreateFactory1 != nullptr)
            {
                IDXGIFactory4* pFactory = nullptr;
                if (SUCCEEDED(s_pfnCreateFactory1(__uuidof(IDXGIFactory4), reinterpret_cast<void**>(&pFactory))) &&
                    pFactory != nullptr)
                {
                    IDXGIAdapter1* pAdapter1 = nullptr;
                    for (UINT idx = 0; pFactory->EnumAdapters1(idx, &pAdapter1) != DXGI_ERROR_NOT_FOUND; ++idx)
                    {
                        DXGI_ADAPTER_DESC1 desc{};
                        char aUtf8Name[256] = {};
                        bool matches = false;
                        if (SUCCEEDED(pAdapter1->GetDesc1(&desc)) && (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) == 0)
                        {
                            WideCharToMultiByte(CP_UTF8, 0, desc.Description, -1, aUtf8Name, sizeof(aUtf8Name), nullptr,
                                                nullptr);
                            matches = rendererGpu.empty() ? s_pPrimaryAdapter == nullptr
                                                          : rendererGpu.rfind(aUtf8Name, 0) == 0;
                        }
                        IDXGIAdapter3* pAdapter3 = nullptr;
                        if (matches &&
                            SUCCEEDED(pAdapter1->QueryInterface(__uuidof(IDXGIAdapter3),
                                                                reinterpret_cast<void**>(&pAdapter3))) &&
                            pAdapter3 != nullptr)
                        {
                            s_pPrimaryAdapter = pAdapter3;
                            s_CachedSample.m_GpuName = aUtf8Name;
                            pAdapter1->Release();
                            break;
                        }
                        pAdapter1->Release();
                    }
                    pFactory->Release();
                }
            }
        }

        if (s_pPrimaryAdapter != nullptr)
        {
            DXGI_QUERY_VIDEO_MEMORY_INFO memInfo{};
            if (SUCCEEDED(s_pPrimaryAdapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &memInfo)))
            {
                s_CachedSample.m_VramUsedMb = static_cast<float>(memInfo.CurrentUsage) * BYTES_TO_MB;
                s_CachedSample.m_VramBudgetMb = static_cast<float>(memInfo.Budget) * BYTES_TO_MB;
            }
        }
#endif
        return s_CachedSample;
    }
    static std::ofstream s_EngineLogFile;
    static std::mutex s_EngineLogMutex;

    void WriteEngineLog(LogLevel level, const char* pMessage)
    {
        if (pMessage == nullptr)
        {
            return;
        }

        {
            std::lock_guard<std::mutex> lock(s_EngineLogMutex);
            if (s_EngineLogFile.is_open())
            {
                s_EngineLogFile << pMessage << '\n';
                s_EngineLogFile.flush();
            }
        }

        quark::script::EScriptLogLevel scriptLevel = quark::script::EScriptLogLevel::INFO;
        if (level == LogLevel::Warn)
        {
            scriptLevel = quark::script::EScriptLogLevel::WARNING;
        }
        else if (level == LogLevel::Error)
        {
            scriptLevel = quark::script::EScriptLogLevel::ERR;
        }
        else if (level != LogLevel::Info)
        {
            return;
        }
        quark::script::CScriptEngine::Get().LogMessage(scriptLevel, pMessage, false);
    }

    void InitializeEngineLog()
    {
        s_EngineLogFile.open("engine_log.txt", std::ios::out | std::ios::trunc);
        if (!s_EngineLogFile.is_open())
        {
            std::cerr << "Failed to open engine_log.txt for writing\n";
        }
        SetTraceLogCallback(WriteEngineLog);
    }

    class CProjectGraphicsScope
    {
    public:
        CProjectGraphicsScope(CPreferences& preferences, const SProjectBuildSettings& settings)
            : m_Preferences(preferences), m_SkyboxEnabled(preferences.m_SkyboxEnabled),
              m_ToneMappingEnabled(preferences.m_ToneMappingEnabled), m_Exposure(preferences.m_Exposure),
              m_BloomStrength(preferences.m_BloomStrength)
        {
            preferences.m_SkyboxEnabled = settings.m_SkyboxEnabled;
            preferences.m_ToneMappingEnabled = settings.m_ToneMappingEnabled;
            preferences.m_Exposure = settings.m_Exposure;
            preferences.m_BloomStrength = settings.m_BloomStrength;
        }
        ~CProjectGraphicsScope()
        {
            m_Preferences.m_SkyboxEnabled = m_SkyboxEnabled;
            m_Preferences.m_ToneMappingEnabled = m_ToneMappingEnabled;
            m_Preferences.m_Exposure = m_Exposure;
            m_Preferences.m_BloomStrength = m_BloomStrength;
        }

        CProjectGraphicsScope(const CProjectGraphicsScope&) = delete;
        CProjectGraphicsScope& operator=(const CProjectGraphicsScope&) = delete;

    private:
        CPreferences& m_Preferences;
        bool m_SkyboxEnabled;
        bool m_ToneMappingEnabled;
        float m_Exposure;
        float m_BloomStrength;
    };

    float ElapsedMilliseconds(const std::chrono::steady_clock::time_point& start)
    {
        return std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
    }

    bool BuildEntityCamera(const CScene& scene, int entityIndex, Camera3D& camera,
                           SCameraRenderState* pOutState = nullptr)
    {
        if (entityIndex < 0 || entityIndex >= static_cast<int>(scene.m_vEntities.size()))
        {
            return false;
        }
        const CCameraComponent* pCamera = scene.m_vEntities[static_cast<size_t>(entityIndex)].GetCameraComponent();
        if (!pCamera || !pCamera->m_Enabled)
        {
            return false;
        }

        const Mat4 worldTransform = quark::ComposeWorld(scene, entityIndex);
        const Vec3 position = Vec3(worldTransform * Vec3{ 0.0f, 0.0f, 0.0f });
        Vec3 forward = Vec3(worldTransform * Vec3{ 0.0f, 0.0f, -1.0f }) - position;
        Vec3 up = Vec3(worldTransform * Vec3{ 0.0f, 1.0f, 0.0f }) - position;
        if (forward.length() <= 0.000001f || up.length() <= 0.000001f)
        {
            return false;
        }

        forward = forward.normalized();
        up = up.normalized();
        camera.position = position;
        camera.target = position + forward;
        camera.up = up;
        pCamera->ApplyProjection(camera);
        if (pOutState)
        {
            *pOutState = pCamera->GetRenderState();
        }
        return true;
    }

    bool FindSceneCamera(const CScene& scene, int display, Camera3D& camera, SCameraRenderState* pOutState = nullptr)
    {
        for (int entityIndex = 0; entityIndex < static_cast<int>(scene.m_vEntities.size()); ++entityIndex)
        {
            if (quark::CSceneCamera::IsActive(scene, entityIndex, display) &&
                BuildEntityCamera(scene, entityIndex, camera, pOutState))
            {
                return true;
            }
        }
        return false;
    }
} // anonymous

CApplication::CApplication(const SCommandLineOptions& options) : m_Options(options)
{
}

CApplication::~CApplication()
{
}

void CApplication::Initialize()
{
    InitializeEngineLog();
    quark::ApplyLogLevel(m_Options.m_LogLevel);

    if (m_Options.m_HelpRequested || m_Options.m_VersionRequested)
    {
        return;
    }

    fs::create_directories("projects");
    fs::create_directories("assets");

    if (m_Options.m_TestMode)
    {
        return;
    }

    const char* pBasePath = SDL_GetBasePath();
    if (pBasePath)
    {
        quark::CBundledDevkit::Get().StartExtraction(
            fs::path(std::u8string(reinterpret_cast<const char8_t*>(pBasePath))));
    }

    std::string langCode = LoadOrCreateConfig();
    if (!m_Options.m_LangOverride.empty())
    {
        langCode = m_Options.m_LangOverride;
    }
    m_Editor.m_Preferences.Load();
    CLanguageManager::Get().SetLang(langCode);

    RendererType rendererType = RendererType::Auto;
    if (m_Editor.m_Preferences.m_RendererBackend == 1)
    {
        rendererType = RendererType::OpenGL;
    }
    else if (m_Editor.m_Preferences.m_RendererBackend == 2)
    {
        rendererType = RendererType::Vulkan;
    }
    else if (m_Editor.m_Preferences.m_RendererBackend == 3)
    {
        rendererType = RendererType::D3D11;
    }
    else if (m_Editor.m_Preferences.m_RendererBackend == 4)
    {
        rendererType = RendererType::D3D12;
    }
    if (m_Options.m_RendererOverride == ERendererOverride::OPENGL)
    {
        rendererType = RendererType::OpenGL;
    }
    else if (m_Options.m_RendererOverride == ERendererOverride::VULKAN)
    {
        rendererType = RendererType::Vulkan;
    }
    else if (m_Options.m_RendererOverride == ERendererOverride::D3D11)
    {
        rendererType = RendererType::D3D11;
    }
    else if (m_Options.m_RendererOverride == ERendererOverride::D3D12)
    {
        rendererType = RendererType::D3D12;
    }

    SetMSAASamples(m_Editor.m_Preferences.m_MsaaSamples);
    SetGpuPreference(m_Editor.m_Preferences.m_GpuPreference);
    SetTextureFilterMode(m_Editor.m_Preferences.m_TextureFilter == 0 ? TEXTURE_FILTER_POINT : TEXTURE_FILTER_BILINEAR);

    SetConfigFlags(FLAG_WINDOW_MAXIMIZED);
    InitWindow(1280, 720, "Quark Engine", rendererType);
    m_WindowOpen = true;
    m_Camera.InitializeCursors();

    const bool vsyncEnabled = m_Options.m_VsyncOverride == ETriState::ON ? true
        : m_Options.m_VsyncOverride == ETriState::OFF                    ? false
                                                                         : m_Editor.m_Preferences.m_VsyncEnabled;
    SetVSync(vsyncEnabled);

    if (m_Options.m_FpsOverride >= 0)
    {
        SetTargetFPS(m_Options.m_FpsOverride);
    }
    else
    {
        SetTargetFPS(m_Editor.m_Preferences.m_LimitFps ? m_Editor.m_Preferences.ResolveTargetFps() : 0);
    }

    if (!vsyncEnabled)
    {
        SDL_GL_SetSwapInterval(0);
    }

    SetExitKey(KEY_NULL);

    m_Headless = m_Options.m_Headless;

    if (!m_Headless)
    {
        BeginDrawing();
        ClearBackground({ 24, 24, 28, 255 });
        EndDrawing();
        m_Editor.m_Text.Init();
        QcImGuiSetup(false);
        if (!CThemeManager::Apply(m_Editor.m_Preferences.m_ThemeName))
        {
            m_Editor.m_Preferences.m_ThemeName = "quark-dark";
            m_Editor.m_Preferences.m_LightTheme = false;
            CThemeManager::Apply(m_Editor.m_Preferences.m_ThemeName);
        }
        ImGui::GetStyle().ScaleAllSizes(m_Editor.m_Preferences.m_InterfaceScale);
        ImGui::GetStyle().FontScaleMain =
            m_Editor.m_Preferences.m_InterfaceScale * CThemeManager::GetAppliedFontScale();
        if (ImGui::GetStyle().WindowBorderHoverPadding <= 0.0f)
        {
            ImGui::GetStyle().WindowBorderHoverPadding = 1.0f;
        }
        if (ImGui::GetStyle().SeparatorSize <= 0.0f)
        {
            ImGui::GetStyle().SeparatorSize = 1.0f;
        }
    }

    if (!m_Headless)
    {
        m_UpdateNotice.Start(m_Editor.m_Preferences);
        m_Editor.m_pUpdateNotice = &m_UpdateNotice;
    }

    m_ProjectPath = m_Options.m_ProjectPath;

    if (m_ProjectPath.empty() && !m_Headless)
    {
        if (m_Editor.m_Preferences.m_OpenLastProject && !m_Editor.m_Preferences.m_LastProjectPath.empty() &&
            CProjectService::IsValid(m_Editor.m_Preferences.m_LastProjectPath))
        {
            m_ProjectPath = m_Editor.m_Preferences.m_LastProjectPath;
        }
        else
        {
            m_ProjectPath = m_Hub.Run(m_Editor.m_Preferences, m_UpdateNotice);
        }
        if (m_ProjectPath.empty())
        {
            Unload();
            return;
        }
    }

    if (m_ProjectPath.empty())
    {
        m_ProjectPath = (fs::path("projects") / "default").string();
    }

    m_ProjectPath = CProjectService::ResolveRoot(m_ProjectPath);
    m_Editor.m_Preferences.m_LastProjectPath = m_ProjectPath;
    CProjectLoadingScreen loadingScreen;
    if (!m_Headless)
    {
        m_Editor.m_Preferences.Save();
        loadingScreen.Begin(m_ProjectPath);
    }

    fs::create_directories(fs::path(m_ProjectPath) / "resources");

    m_Editor.m_ProjectPath = m_ProjectPath;
    if (!m_Headless)
    {
        quark::script::CScriptBuilder::UpdateIdeProject(m_ProjectPath);
    }
    quark::CAssetPaths::Get().SetProjectRoot(m_ProjectPath);
    quark::CLocalization::Get().Load(m_ProjectPath);
    quark::CLocalization::Get().SelectSystemLanguage();
    quark::CAnimationAssets::Get().Invalidate();
    m_Editor.m_Ui.m_AnimationUndo.Clear();
    m_Camera.m_Speed = m_Editor.m_Preferences.m_CameraSpeed;
    m_Camera.m_ZoomSensitivity = m_Editor.m_Preferences.m_CameraZoomSensitivity;
    m_Camera.m_Cam.fovy = m_Editor.m_Preferences.m_CameraFov;

    m_SceneRenderer.SetTaskPool(m_Editor.m_CpuTaskPool);
    quark::CLoadingProgress::Get().Report("Shaders");
    m_SceneRenderer.Initialize(m_Editor.m_Preferences.m_ShadowMapSize, m_Editor.m_Preferences.m_ShadowsEnabled,
                               m_Editor.m_Preferences.m_ShadowBias, m_Editor.m_Preferences.m_ShadowFilterQuality);
    m_PostProcess.Initialize("assets/shader");
    quark::CLight2DRenderer::Get().Initialize("assets/shader");

    m_PluginBridge.Initialize(m_Editor, m_PluginManager);
    m_PluginBridge.SetCamera(m_Camera);

    if (SProjectBuildSettings assetSettings; CProjectService::LoadBuildSettings(m_ProjectPath, assetSettings))
    {
        CProjectService::ApplyAssetSettings(assetSettings.m_Mode, assetSettings.m_SortingLayers);
    }
    m_Editor.m_Assets.Load(m_ProjectPath);
    m_Editor.m_Assets.Refresh(m_ProjectPath, m_Editor.m_Scene);

    if (CProjectService::IsValid(m_ProjectPath) && !m_Options.m_NewProject)
    {
        quark::CLoadingProgress::Get().Report(CProjectService::GetActiveScenePath(m_ProjectPath));
        CProjectService::Load(m_ProjectPath, m_Editor.m_Scene, m_Editor.m_Assets, m_Editor.m_Lights,
                              m_Editor.m_ComponentFactories);
    }
    else
    {
        CProjectService::CreateNew(m_ProjectPath, m_Editor.m_Scene, EProjectMode::MODE_3D, m_Options.m_NewProject);
        quark::CSceneRuntime::RestoreSceneEntityModels(m_Editor.m_Scene, m_Editor.m_Assets);
        quark::CSceneRuntime::ResetSceneLightRuntime(m_Editor.m_Scene, m_Editor.m_Lights);
    }
    if (CProjectService::LoadBuildSettings(m_ProjectPath, m_Editor.m_BuildSettings))
    {
        quark::script::CScriptEngine::Get().SetPhysicsLayers(m_Editor.m_BuildSettings.m_PhysicsLayers);
        m_Editor.SetScene2DMode(m_Camera, m_Editor.m_BuildSettings.m_Mode == EProjectMode::MODE_2D);
    }
    m_Editor.m_ActiveScenePath =
        std::filesystem::absolute(std::filesystem::path(CProjectService::GetActiveScenePath(m_ProjectPath)));

    if (m_Headless)
    {
        if (m_Options.m_BuildGame)
        {
            m_ExitCode = BuildGame() ? 0 : 1;
        }
        Unload();
        return;
    }

    if (!m_Options.m_NoPlugins)
    {
        m_Editor.m_pPluginManager = &m_PluginManager;
        m_PluginManager.SetDisabledPlugins(m_Editor.m_Preferences.m_vDisabledPlugins);
        m_PluginManager.LoadAll(m_Options.m_PluginsDir.c_str(), m_PluginBridge.GetContext());
    }
    DispatchPluginEvent(PLUGIN_EVENT_SCENE_LOADED);
    m_Editor.m_pPluginManager = &m_PluginManager;

    m_ActiveFontLanguage = CLanguageManager::Get().m_Current;
    m_LastAutosaveTime = GetTime();
    m_LastSelectedEntity = m_Editor.m_Scene.m_Selected;

#if defined(_DEBUG) || defined(QUARK_ENGINE_DEBUG_BUILD)
    EnableDebugInterface();
#endif

    loadingScreen.End();
    m_ReadyToRun = true;
}

void CApplication::UpdateFrame()
{
    const quark::SProfilerScope profilerScope("Editor Update", quark::EProfilerCategory::EDITOR);
    m_Editor.PollHistoryRestore();
    if (m_Editor.IsHistoryRestorePending())
    {
        return;
    }

    m_SceneRenderer.PrepareFrameCache(m_Editor.m_Scene);

    if (m_ActiveFontLanguage != CLanguageManager::Get().m_Current)
    {
        m_ActiveFontLanguage = CLanguageManager::Get().m_Current;
        CThemeManager::ReloadFonts(m_Editor.m_Preferences.m_ThemeName);
    }

    m_Camera.m_Speed = m_Editor.m_Preferences.m_CameraSpeed;
    m_Camera.m_Sensitivity = m_Editor.m_Preferences.m_CameraSensitivity;
    m_Camera.m_ZoomSensitivity = m_Editor.m_Preferences.m_CameraZoomSensitivity;
    const Vec2 mousePosition = GetMousePosition();
    const ImVec2 viewportPosition = m_Editor.m_Ui.m_Viewport.m_WindowPos;
    const ImVec2 viewportSize = m_Editor.m_Ui.m_Viewport.m_WindowSize;
    const bool buildSettingsOpen = m_Editor.m_BuildSettingsModalOpen;
    const bool anyPopupOpen = ImGui::GetCurrentContext() != nullptr &&
        ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    const bool imguiBlockingViewport =
        ImGui::GetCurrentContext() != nullptr && (ImGui::IsAnyItemHovered() || anyPopupOpen);
    const bool cursorOverSceneViewport = m_Editor.m_Ui.m_Viewport.m_Hovered && !imguiBlockingViewport &&
        mousePosition.x >= viewportPosition.x && mousePosition.x <= viewportPosition.x + viewportSize.x &&
        mousePosition.y >= viewportPosition.y && mousePosition.y <= viewportPosition.y + viewportSize.y;
    if (m_Editor.m_Preferences.m_FocusOnSelection && m_Editor.m_Scene.m_Selected != m_LastSelectedEntity)
    {
        CEntity* pSelectedEntity = m_Editor.m_Scene.GetSelected();
        CTransformComponent* pSelectedTransform = pSelectedEntity ? pSelectedEntity->GetTransformComponent() : nullptr;
        if (pSelectedTransform)
        {
            const int selectedIndex = m_Editor.m_Scene.m_Selected;
            const Vec3 worldPosition =
                Vec3Transform(Vec3{ 0.0f, 0.0f, 0.0f }, m_SceneRenderer.GetCachedWorldTransform(selectedIndex));
            if (m_Editor.m_Scene2DMode)
            {
                CSceneView2D::CenterOn(m_Editor, worldPosition);
            }
            else
            {
                m_Camera.FocusOn(worldPosition);
            }
        }
    }
    m_LastSelectedEntity = m_Editor.m_Scene.m_Selected;

    if (!m_Editor.m_IsPlaying && !m_Camera.m_Active && !ImGui::GetIO().WantTextInput &&
        (m_Editor.m_Ui.m_Viewport.m_Hovered || m_Editor.m_Ui.m_Viewport.m_Focused) && !IsKeyDown(KEY_LEFT_CONTROL) &&
        !IsKeyDown(KEY_RIGHT_CONTROL) && IsKeyPressed(KEY_F))
    {
        Vec3 focusSum = { 0.0f, 0.0f, 0.0f };
        int focusCount = 0;
        if (!m_Editor.m_Scene.m_vSelectedEntities.empty())
        {
            for (int selIdx : m_Editor.m_Scene.m_vSelectedEntities)
            {
                if (selIdx >= 0 && selIdx < static_cast<int>(m_Editor.m_Scene.m_vEntities.size()))
                {
                    const Vec3 wp =
                        Vec3Transform(Vec3{ 0.0f, 0.0f, 0.0f }, m_SceneRenderer.GetCachedWorldTransform(selIdx));
                    focusSum = focusSum + wp;
                    ++focusCount;
                }
            }
        }
        else if (m_Editor.m_Scene.m_Selected >= 0 &&
                 m_Editor.m_Scene.m_Selected < static_cast<int>(m_Editor.m_Scene.m_vEntities.size()))
        {
            focusSum = Vec3Transform(Vec3{ 0.0f, 0.0f, 0.0f },
                                     m_SceneRenderer.GetCachedWorldTransform(m_Editor.m_Scene.m_Selected));
            focusCount = 1;
        }
        if (m_Editor.m_Scene2DMode)
        {
            CSceneView2D::FrameSelection(m_Editor);
        }
        else if (focusCount > 0)
        {
            m_Camera.FocusOn(focusSum * (1.0f / static_cast<float>(focusCount)));
            m_Editor.RequestSceneRedraw();
        }
    }

    if (!m_Editor.m_IsPlaying && !m_Camera.m_Active && !m_Editor.m_Scene2DMode && !ImGui::GetIO().WantTextInput &&
        (IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL)) &&
        (IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT)) && IsKeyPressed(KEY_F))
    {
        CEntity* pSelectedEntity = m_Editor.m_Scene.GetSelected();
        CTransformComponent* pSelectedTransform = pSelectedEntity ? pSelectedEntity->GetTransformComponent() : nullptr;
        if (pSelectedEntity && pSelectedTransform)
        {
            const Camera3D& editorCam = m_Camera.GetCamera();
            const Mat4 viewMat = Mat4::lookAt(editorCam.position, editorCam.target, editorCam.up);
            Mat4 camWorld = Mat4::identity();
            if (quark::TryInvertAffine(viewMat, camWorld))
            {
                m_Editor.SaveState();
                const Vec3 savedScale = pSelectedTransform->m_Scale;
                const Mat4 parentWorld = quark::ParentWorld(m_Editor.m_Scene, *pSelectedEntity);
                pSelectedTransform->m_HasLocalMatrixOverride = false;
                quark::DecomposeLocal(parentWorld, camWorld, *pSelectedTransform);
                pSelectedTransform->m_Scale = savedScale;
                m_Editor.m_SceneDirty = true;
                m_Editor.RequestSceneRedraw();
                m_Editor.SetStatusMessage(TextFormat("Aligned '%s' with editor view", pSelectedEntity->m_Name.c_str()));
            }
        }
    }

    const bool gameViewportInteractive =
        (m_Editor.m_IsPlaying || m_Editor.m_GameViewActive ||
         (m_Editor.m_Ui.m_GameViewport.m_Visible && m_Editor.m_Ui.m_GameViewport.m_Hovered)) &&
        !m_Camera.m_Active;
    quark::script::CScriptEngine::Get().SetViewportHovered(gameViewportInteractive);
    if (m_Editor.m_Ui.m_GameViewport.m_WindowSize.x > 0.0f && m_Editor.m_Ui.m_GameViewport.m_WindowSize.y > 0.0f)
    {
        const quark::ui::SUiViewport gameUiViewport(m_Editor.m_Ui.m_GameViewport);
        quark::script::CScriptEngine::Get().SetActiveViewportRect(
            gameUiViewport.m_WindowPos, gameUiViewport.m_WindowSize, gameUiViewport.m_PointerScale);
    }

    quark::CAudioSystem::Get().SetEditorPaused(m_Editor.m_IsPlaying && m_Editor.m_IsPaused);
    quark::CAudioSystem::Get().SetEditorMuted(m_Editor.m_IsPlaying && m_Editor.m_Preferences.m_GameMuteAudio);
    if (m_Editor.m_IsPlaying)
    {
        const CViewportState& imguiView = m_Editor.m_Ui.m_GameViewport;
        const float imguiWidth = static_cast<float>(imguiView.m_RenderTexture.texture.width);
        const float imguiHeight = static_cast<float>(imguiView.m_RenderTexture.texture.height);
        const Vec2 rawMouse = GetMousePosition();
        quark::script::SScriptImGuiFrame imguiFrame;
        imguiFrame.m_DisplaySize = { imguiWidth, imguiHeight };
        imguiFrame.m_MousePosition = {
            (rawMouse.x - imguiView.m_WindowPos.x) *
                (imguiView.m_WindowSize.x > 0.0f ? imguiWidth / imguiView.m_WindowSize.x : 1.0f),
            (rawMouse.y - imguiView.m_WindowPos.y) *
                (imguiView.m_WindowSize.y > 0.0f ? imguiHeight / imguiView.m_WindowSize.y : 1.0f)
        };
        imguiFrame.m_InputEnabled = imguiView.m_Visible && (imguiView.m_Hovered || imguiView.m_Focused) &&
            !m_Camera.m_Active && !quark::script::CScriptEngine::Get().IsCursorLocked();
        quark::script::CScriptEngine::Get().BeginImGuiFrame(imguiFrame);
    }
    if (m_Editor.m_IsPlaying)
    {
        const bool shouldAdvance = !m_Editor.m_IsPaused || m_Editor.m_StepFrameRequested;
        if (shouldAdvance)
        {
            const float deltaTime = m_Editor.m_StepFrameRequested
                ? std::clamp(m_Editor.m_BuildSettings.m_FixedTimestep, 0.002f, 0.1f)
                : static_cast<float>(GetFrameTime());
            m_Editor.m_StepFrameRequested = false;
            quark::script::CScriptEngine::Get().UpdatePlay(m_Editor.m_Scene, deltaTime);
            m_SceneRenderer.PrepareFrameCache(m_Editor.m_Scene);
            if (quark::script::CScriptEngine::Get().ConsumeQuitRequested())
            {
                m_Camera.ReleaseCapture();
                m_Editor.StopPlayMode();
            }
        }
    }
    m_Editor.m_Ui.m_ParticlePreview.Update(m_Editor, static_cast<float>(GetFrameTime()));
    m_Editor.m_Ui.m_AnimatorPreview.Update(m_Editor, static_cast<float>(GetFrameTime()));

    if (m_Editor.m_Scene2DMode)
    {
        CSceneView2D::Update(m_Editor, m_Camera.m_Cam);
    }

    if (!m_Editor.m_Scene2DMode && !buildSettingsOpen && !m_Editor.m_GameViewActive && !m_GameCursorCaptured &&
        (m_Camera.m_Active ||
         (!ImGuizmo::IsOver() && !ImGuizmo::IsUsing() && !CGizmoController::IsCustomGizmoOver() &&
          !CGizmoController::IsCustomGizmoUsing() && cursorOverSceneViewport)))
    {
        const float previousSpeed = m_Editor.m_Preferences.m_CameraSpeed;
        const ImVec2 mainViewportPos = ImGui::GetMainViewport()->Pos;
        const ImVec2 sceneViewPos = m_Editor.m_Ui.m_Viewport.m_WindowPos;
        const ImVec2 sceneViewSize = m_Editor.m_Ui.m_Viewport.m_WindowSize;
        const Vec2 wrapMin = { sceneViewPos.x - mainViewportPos.x, sceneViewPos.y - mainViewportPos.y };
        m_Camera.SetCursorWrapBounds(wrapMin, { wrapMin.x + sceneViewSize.x, wrapMin.y + sceneViewSize.y });
        m_Camera.Update(m_Editor.m_Scene, m_Editor.m_Preferences);
        if (m_Editor.m_Preferences.m_CameraSpeed != previousSpeed)
        {
            m_Editor.SetStatusMessage(TextFormat("Camera speed: %.2f", m_Editor.m_Preferences.m_CameraSpeed));
        }
    }

    if (!m_Editor.m_Scene2DMode && !m_Editor.m_GameViewActive && m_Camera.UpdateFocusTransition(GetDeltaTime()))
    {
        m_Editor.RequestSceneRedraw();
    }

    if (!m_Options.m_NoAutosave && m_Editor.m_Preferences.m_AutosaveEnabled &&
        GetTime() - m_LastAutosaveTime >= m_Editor.m_Preferences.m_AutosaveIntervalMinutes * 60.0)
    {
        if (m_Editor.m_Preferences.m_AutosaveBackupEnabled)
        {
            std::error_code backupError;
            const fs::path activePath = m_Editor.m_ActiveScenePath.empty()
                ? (fs::path(m_Editor.m_ProjectPath) / "scene.json")
                : m_Editor.m_ActiveScenePath;
            fs::copy_file(activePath, fs::path(activePath.string() + ".bak"), fs::copy_options::overwrite_existing,
                          backupError);
        }
        m_Editor.SaveActiveScene();
        m_LastAutosaveTime = GetTime();
    }

    const double nowSeconds = GetTime();
    const int currentFps = GetFPS();
    const std::string sceneTitle =
        m_Editor.m_ActiveScenePath.empty() ? std::string("scene.json") : m_Editor.m_ActiveScenePath.filename().string();
    static std::string s_LastTitleScene;
    if (m_LastTitleUpdateTime < 0.0 || m_Editor.m_SceneDirty != m_LastTitleDirty || sceneTitle != s_LastTitleScene ||
        (nowSeconds - m_LastTitleUpdateTime >= 0.25 && currentFps != m_LastTitleFps))
    {
        const std::string projectTitle = fs::path(m_Editor.m_ProjectPath).filename().string();
        SetWindowTitle(TextFormat("Quark Engine | %s - %s%s | %s: %d", projectTitle.c_str(), sceneTitle.c_str(),
                                  m_Editor.m_SceneDirty ? " *" : "", BackendShortName(GetCurrentBackend()),
                                  currentFps));
        m_LastTitleUpdateTime = nowSeconds;
        m_LastTitleFps = currentFps;
        m_LastTitleDirty = m_Editor.m_SceneDirty;
        s_LastTitleScene = sceneTitle;
    }

    Camera3D gameCamera = m_Camera.GetCamera();
    m_Editor.m_GameCameraAvailable =
        FindSceneCamera(m_Editor.m_Scene, m_Editor.m_Ui.m_GameView.GetDisplay(), gameCamera);
}

void CApplication::RenderFrame()
{
    m_Editor.m_CpuTaskPool.SetMainThreadTask("Render editor and submit GPU work");
    const auto renderStart = CTaskPool::CurrentThreadCpuTime();
    std::optional<CProjectGraphicsScope> projectGraphics;
    if (m_Editor.m_BuildSettings.m_Mode == EProjectMode::MODE_2D)
    {
        projectGraphics.emplace(m_Editor.m_Preferences, m_Editor.m_BuildSettings);
    }
    Camera3D gameCamera = m_Camera.GetCamera();
    SCameraRenderState gameCameraState;
    const SCameraBackground& gameBackground = gameCameraState.m_Background;
    m_Editor.m_GameCameraAvailable =
        FindSceneCamera(m_Editor.m_Scene, m_Editor.m_Ui.m_GameView.GetDisplay(), gameCamera, &gameCameraState);
    quark::ui::CCanvasSystem::Get().SetActiveDisplay(m_Editor.m_Ui.m_GameView.GetDisplay());
    const Camera3D& renderCamera = m_Camera.GetCamera();
    BeginDrawing();
    m_SceneRenderer.Update(m_Editor.m_Scene, m_Editor.m_Lights, m_Editor.m_Preferences.m_ShadowsEnabled,
                           m_Editor.m_Preferences.m_ShadowBias, m_Editor.m_Preferences.m_ShadowFilterQuality);
    ClearBackground(DARKGRAY);
    quark::ui::CCanvasSystem::Get().UpdateCanvasTextures(m_Editor.m_Scene);

    m_FrameTimings.m_Main3dPassMs = 0.0f;

    if (m_Editor.m_Ui.m_Viewport.m_Visible && m_Editor.m_Ui.m_Viewport.m_RenderTexture.id > 0 &&
        IsRenderTextureValid(m_Editor.m_Ui.m_Viewport.m_RenderTexture))
    {
        const quark::SProfilerScope sceneViewScope("Scene View", quark::EProfilerCategory::EDITOR);
        if (!m_Editor.m_Scene2DMode)
        {
            quark::ui::CCanvasSystem::Get().PrepareScreenSpaceCanvases(m_Editor.m_Scene, m_Editor.m_Ui.m_Viewport,
                                                                       EUiCanvasViewport::EDITOR_SCENE);
        }
        const ImVec2& sceneViewSize = m_Editor.m_Ui.m_Viewport.m_WindowSize;
        m_SceneRenderer.UpdateDirectionalShadows(m_Editor.m_Scene, renderCamera,
                                                 sceneViewSize.y > 0.0f ? sceneViewSize.x / sceneViewSize.y : 1.0f,
                                                 quark::EShadowView::SCENE);
        quark::CLight2DRenderer::Get().Prepare(m_Editor.m_Scene, renderCamera,
                                               m_Editor.m_Preferences.m_SceneVisibleLayers,
                                               m_Editor.m_Ui.m_Viewport.m_RenderTexture, quark::ELight2DView::SCENE);
        BeginTextureMode(m_Editor.m_Ui.m_Viewport.m_RenderTexture);
        ClearBackground(Color{ static_cast<unsigned char>(m_Editor.m_Preferences.m_BackgroundRed),
                               static_cast<unsigned char>(m_Editor.m_Preferences.m_BackgroundGreen),
                               static_cast<unsigned char>(m_Editor.m_Preferences.m_BackgroundBlue), 255 });
        const bool skyboxEnabled = m_Editor.m_Preferences.m_SkyboxEnabled;
        m_Editor.m_Preferences.m_SkyboxEnabled = skyboxEnabled && !m_Editor.m_Scene2DMode;
        {
            const auto main3dStart = std::chrono::steady_clock::now();
            BeginMode3D(renderCamera);
            if (m_Editor.m_Scene2DMode)
            {
                CSceneView2D::DrawGrid(m_Editor);
            }
            else if (m_Editor.m_Preferences.m_ShowGrid)
            {
                CInfiniteGrid::Draw(m_Camera.GetCamera(), (int)m_Editor.m_Ui.m_Viewport.m_WindowSize.x,
                                    (int)m_Editor.m_Ui.m_Viewport.m_WindowSize.y, 1.0f, GRAY);
            }
            if (m_Editor.m_Preferences.m_ShowAxes && !m_Editor.m_Scene2DMode)
            {
                DrawLine3D({ 0, 0, 0 }, { 3, 0, 0 }, RED);
                DrawLine3D({ 0, 0, 0 }, { 0, 3, 0 }, GREEN);
                DrawLine3D({ 0, 0, 0 }, { 0, 0, 3 }, BLUE);
            }
            const float viewportWidth = m_Editor.m_Ui.m_Viewport.m_WindowSize.x;
            const float viewportHeight = m_Editor.m_Ui.m_Viewport.m_WindowSize.y;
            const float aspectRatio = viewportHeight > 0.0f ? viewportWidth / viewportHeight : 1.0f;

            m_SceneRenderer.SetFogVisible(m_Editor.m_Preferences.m_ShowFog && !m_Editor.m_Scene2DMode);
            m_SceneRenderer.RenderSceneMeshes(m_Editor.m_Scene, renderCamera, aspectRatio, &m_Editor.m_Preferences,
                                              true, m_Editor.m_Preferences.m_SceneVisibleLayers);
            m_SceneRenderer.SetFogVisible(true);
            m_Editor.m_Preferences.m_SkyboxEnabled = skyboxEnabled;
            CSceneView2D::DrawSelection(m_Editor);

            if (m_Editor.m_Preferences.m_ShowSelectionVisualization || m_Editor.m_Preferences.m_ShowBoundingBoxes)
            {
                const quark::SFrustum viewFrustum = quark::BuildCameraFrustum(renderCamera, aspectRatio);
                for (int entityIndex = 0; entityIndex < static_cast<int>(m_Editor.m_Scene.m_vEntities.size());
                     ++entityIndex)
                {
                    const bool drawSelection =
                        m_Editor.m_Preferences.m_ShowSelectionVisualization && m_Editor.m_Scene.IsSelected(entityIndex);
                    if (!drawSelection && !m_Editor.m_Preferences.m_ShowBoundingBoxes)
                    {
                        continue;
                    }
                    auto& e = m_Editor.m_Scene.m_vEntities[entityIndex];
                    CMeshComponent* pMesh = e.GetMeshComponent();
                    CTransformComponent* pTransform = e.GetTransformComponent();
                    if (!pMesh || !pMesh->m_Enabled || !pTransform || pMesh->m_Model.meshCount <= 0 ||
                        (e.m_Layer >= 0 && e.m_Layer < 32 &&
                         (m_Editor.m_Preferences.m_SceneVisibleLayers >> e.m_Layer & 1u) == 0))
                    {
                        continue;
                    }
                    if (!m_SceneRenderer.IsMeshVisible(entityIndex, viewFrustum))
                    {
                        continue;
                    }
                    if (drawSelection)
                    {
                        PushMatrix();
                        MultMatrix(m_SceneRenderer.GetCachedMeshWorldTransform(entityIndex));
                        const bool primarySelection = entityIndex == m_Editor.m_Scene.m_Selected;
                        DrawBoundingBox(GetModelBoundingBox(pMesh->m_Model),
                                        Color{ static_cast<unsigned char>(m_Editor.m_Preferences.m_SelectionRed),
                                               static_cast<unsigned char>(m_Editor.m_Preferences.m_SelectionGreen),
                                               static_cast<unsigned char>(m_Editor.m_Preferences.m_SelectionBlue),
                                               static_cast<unsigned char>(primarySelection ? 255 : 150) });
                        PopMatrix();
                    }
                    if (m_Editor.m_Preferences.m_ShowBoundingBoxes)
                    {
                        PushMatrix();
                        MultMatrix(m_SceneRenderer.GetCachedMeshWorldTransform(entityIndex));
                        DrawBoundingBox(GetModelBoundingBox(pMesh->m_Model),
                                        Color{ static_cast<unsigned char>(m_Editor.m_Preferences.m_BoundsRed),
                                               static_cast<unsigned char>(m_Editor.m_Preferences.m_BoundsGreen),
                                               static_cast<unsigned char>(m_Editor.m_Preferences.m_BoundsBlue), 255 });
                        PopMatrix();
                    }
                }
            }
            if (m_Editor.m_Preferences.m_ShowLightHelpers)
            {
                for (int entityIndex = 0; entityIndex < static_cast<int>(m_Editor.m_Scene.m_vEntities.size());
                     ++entityIndex)
                {
                    auto& entity = m_Editor.m_Scene.m_vEntities[entityIndex];
                    CLightComponent* pLight = entity.GetLightComponent();
                    CTransformComponent* pTransform = entity.GetTransformComponent();
                    if (!pLight || !pTransform || !pLight->m_Enabled)
                    {
                        continue;
                    }
                    const Mat4& worldTransform = m_SceneRenderer.GetCachedWorldTransform(entityIndex);
                    const Vec3 worldPosition = Vec3(worldTransform * Vec3{ 0.0f, 0.0f, 0.0f });
                    DrawLine3D(worldPosition, pLight->m_Light.m_Target, pLight->m_Light.m_Color);
                }
            }
            if (m_Editor.m_Preferences.m_ShowCameras && !m_Editor.m_Scene2DMode)
            {
                const Camera3D& editorCamera = m_Camera.GetCamera();
                const Vec3 forward = (editorCamera.target - editorCamera.position).normalized();
                const Vec3 right = forward.cross(editorCamera.up).normalized();
                const Vec3 up = right.cross(forward).normalized();
                const float length = 1.5f;
                const float halfWidth = tanf(editorCamera.fovy * DEG2RAD * 0.5f) * length;
                const Vec3 center = editorCamera.position + forward * length;
                const Vec3 aCorners[4] = { center + up * halfWidth - right * halfWidth,
                                           center + up * halfWidth + right * halfWidth,
                                           center - up * halfWidth + right * halfWidth,
                                           center - up * halfWidth - right * halfWidth };
                for (int i = 0; i < 4; ++i)
                {
                    DrawLine3D(editorCamera.position, aCorners[i], YELLOW);
                    DrawLine3D(aCorners[i], aCorners[(i + 1) % 4], YELLOW);
                }
            }

            {
                const float frustumAspect = (m_Editor.m_Ui.m_GameViewport.m_WindowSize.x > 1.0f &&
                                             m_Editor.m_Ui.m_GameViewport.m_WindowSize.y > 1.0f)
                    ? (m_Editor.m_Ui.m_GameViewport.m_WindowSize.x / m_Editor.m_Ui.m_GameViewport.m_WindowSize.y)
                    : (16.0f / 9.0f);
                for (int entityIndex = 0; entityIndex < static_cast<int>(m_Editor.m_Scene.m_vEntities.size());
                     ++entityIndex)
                {
                    const bool isSelected = m_Editor.m_Scene.IsSelected(entityIndex);
                    if (!isSelected && !m_Editor.m_Preferences.m_ShowCameras)
                    {
                        continue;
                    }
                    const CEntity& entity = m_Editor.m_Scene.m_vEntities[entityIndex];
                    const CCameraComponent* pCamComp = entity.GetCameraComponent();
                    if (!pCamComp || !pCamComp->m_Enabled)
                    {
                        continue;
                    }
                    const Mat4& worldTransform = m_SceneRenderer.GetCachedWorldTransform(entityIndex);
                    const Vec3 camPos = Vec3(worldTransform * Vec3{ 0.0f, 0.0f, 0.0f });
                    Vec3 forward = Vec3(worldTransform * Vec3{ 0.0f, 0.0f, -1.0f }) - camPos;
                    Vec3 up = Vec3(worldTransform * Vec3{ 0.0f, 1.0f, 0.0f }) - camPos;
                    if (forward.length() <= 0.0001f || up.length() <= 0.0001f)
                    {
                        continue;
                    }
                    forward = forward.normalized();
                    up = up.normalized();
                    const Vec3 right = forward.cross(up).normalized();
                    up = right.cross(forward).normalized();

                    const float fovRad = std::clamp(pCamComp->m_FieldOfView, 10.0f, 160.0f) * DEG2RAD;
                    const float tanHalfFov = tanf(fovRad * 0.5f);
                    const bool orthographic = pCamComp->IsOrthographic();
                    const float orthoHalfH = std::max(pCamComp->m_OrthographicSize, 0.01f);
                    const float nearDist = 0.35f;
                    const float farDist = orthographic
                        ? nearDist + std::max(isSelected ? 5.0f : 2.5f, orthoHalfH * 2.0f)
                        : (isSelected ? 5.0f : 2.5f);
                    const float nearHalfH = pCamComp->IsOrthographic() ? orthoHalfH : tanHalfFov * nearDist;
                    const float nearHalfW = nearHalfH * frustumAspect;
                    const float farHalfH = pCamComp->IsOrthographic() ? orthoHalfH : tanHalfFov * farDist;
                    const float farHalfW = farHalfH * frustumAspect;

                    const Vec3 nearCenter = camPos + forward * nearDist;
                    const Vec3 farCenter = camPos + forward * farDist;
                    const Vec3 aNear[4] = { nearCenter + up * nearHalfH - right * nearHalfW,
                                            nearCenter + up * nearHalfH + right * nearHalfW,
                                            nearCenter - up * nearHalfH + right * nearHalfW,
                                            nearCenter - up * nearHalfH - right * nearHalfW };
                    const Vec3 aFar[4] = { farCenter + up * farHalfH - right * farHalfW,
                                           farCenter + up * farHalfH + right * farHalfW,
                                           farCenter - up * farHalfH + right * farHalfW,
                                           farCenter - up * farHalfH - right * farHalfW };

                    const Color frustumColor = isSelected ? Color{ 160, 230, 255, 255 } : Color{ 230, 210, 110, 190 };
                    for (int i = 0; i < 4; ++i)
                    {
                        if (!orthographic)
                        {
                            DrawLine3D(camPos, aNear[i], frustumColor);
                        }
                        DrawLine3D(aNear[i], aFar[i], frustumColor);
                        DrawLine3D(aNear[i], aNear[(i + 1) % 4], frustumColor);
                        DrawLine3D(aFar[i], aFar[(i + 1) % 4], frustumColor);
                    }
                    const Vec3 upTip = nearCenter + up * (nearHalfH + std::min(nearHalfH * 0.45f, nearHalfW * 0.45f));
                    DrawLine3D(aNear[0], upTip, frustumColor);
                    DrawLine3D(aNear[1], upTip, frustumColor);
                }
            }

            {
                for (int entityIndex = 0; entityIndex < static_cast<int>(m_Editor.m_Scene.m_vEntities.size());
                     ++entityIndex)
                {
                    if (!m_Editor.m_Scene.IsSelected(entityIndex))
                    {
                        continue;
                    }
                    const CEntity& entity = m_Editor.m_Scene.m_vEntities[entityIndex];
                    const CRigidbodyComponent* pBody = entity.GetRigidbodyComponent();
                    if (!pBody || !pBody->m_Enabled)
                    {
                        continue;
                    }

                    const Mat4& worldTransform = m_SceneRenderer.GetCachedWorldTransform(entityIndex);
                    const Vec3 bodyPos = Vec3(worldTransform * Vec3{ 0.0f, 0.0f, 0.0f });

                    const Color stateColor = pBody->m_IsKinematic
                        ? Color{ 195, 130, 255, 255 }
                        : (pBody->m_IsSleeping ? Color{ 130, 170, 230, 255 } : Color{ 70, 240, 120, 255 });

                    constexpr float STATE_RADIUS = 0.22f;
                    const Vec3 aDiamond[6] = {
                        bodyPos + Vec3{ STATE_RADIUS, 0.0f, 0.0f }, bodyPos + Vec3{ -STATE_RADIUS, 0.0f, 0.0f },
                        bodyPos + Vec3{ 0.0f, STATE_RADIUS, 0.0f }, bodyPos + Vec3{ 0.0f, -STATE_RADIUS, 0.0f },
                        bodyPos + Vec3{ 0.0f, 0.0f, STATE_RADIUS }, bodyPos + Vec3{ 0.0f, 0.0f, -STATE_RADIUS }
                    };
                    DrawLine3D(aDiamond[0], aDiamond[2], stateColor);
                    DrawLine3D(aDiamond[1], aDiamond[2], stateColor);
                    DrawLine3D(aDiamond[4], aDiamond[2], stateColor);
                    DrawLine3D(aDiamond[5], aDiamond[2], stateColor);
                    DrawLine3D(aDiamond[0], aDiamond[3], stateColor);
                    DrawLine3D(aDiamond[1], aDiamond[3], stateColor);
                    DrawLine3D(aDiamond[4], aDiamond[3], stateColor);
                    DrawLine3D(aDiamond[5], aDiamond[3], stateColor);

                    const float speed = pBody->m_Velocity.length();
                    if (speed > 0.05f)
                    {
                        const Vec3 dir = pBody->m_Velocity * (1.0f / speed);
                        const float arrowLen = std::clamp(speed * 0.35f, 0.35f, 5.0f);
                        const Vec3 tip = bodyPos + dir * arrowLen;
                        const Color velColor = Color{ 60, 225, 255, 255 };
                        DrawLine3D(bodyPos, tip, velColor);

                        const Vec3 refUp =
                            (std::fabs(dir.y) < 0.9f) ? Vec3{ 0.0f, 1.0f, 0.0f } : Vec3{ 1.0f, 0.0f, 0.0f };
                        const Vec3 side = dir.cross(refUp).normalized();
                        const Vec3 headBase = tip - dir * (arrowLen * 0.22f);
                        const float headSpread = arrowLen * 0.12f;
                        DrawLine3D(tip, headBase + side * headSpread, velColor);
                        DrawLine3D(tip, headBase - side * headSpread, velColor);
                    }
                }
            }
            m_Editor.m_Ui.m_ParticlePreview.DrawGizmos(m_Editor);
            if (!m_Editor.m_Scene2DMode)
            {
                quark::ui::CCanvasSystem::Get().RenderWorldSpaceCanvases(m_Editor.m_Scene, renderCamera);
                quark::ui::CCanvasSystem::Get().DrawCanvasGizmos(m_Editor.m_Scene, m_Editor.m_Scene.m_Selected,
                                                                 renderCamera);
            }
            if (m_Editor.m_IsPlaying)
            {
                quark::script::CScriptEngine::Get().RenderDebugDraw();
            }
            m_PluginBridge.RenderSceneDebugDraw();
            EndMode3D();
            if (m_Editor.m_IsPlaying)
            {
                quark::script::CScriptEngine::Get().RenderDebugTexts(
                    renderCamera, static_cast<int>(m_Editor.m_Ui.m_Viewport.m_WindowSize.x),
                    static_cast<int>(m_Editor.m_Ui.m_Viewport.m_WindowSize.y));
            }
            m_FrameTimings.m_Main3dPassMs = ElapsedMilliseconds(main3dStart);

            if (m_Editor.m_Preferences.m_ShowLightHelpers && m_Editor.m_Ui.m_Viewport.m_WindowSize.x > 0.0f &&
                m_Editor.m_Ui.m_Viewport.m_WindowSize.y > 0.0f)
            {
                const Texture2D* pLightHelper = m_Editor.m_Textures.Load("assets/img/light_helper.png");
                if (pLightHelper != nullptr)
                {
                    const Camera3D& editorCamera = m_Camera.GetCamera();
                    const float texW = static_cast<float>(pLightHelper->width);
                    const float texH = static_cast<float>(pLightHelper->height);
                    const float aspect = texH / texW;
                    const float helperWorldSize = 0.8f;
                    const float helperMaxPx = m_Editor.m_Ui.m_Viewport.m_WindowSize.y * 0.2f;
                    const float fovScale = tanf(editorCamera.fovy * DEG2RAD * 0.5f);

                    for (int entityIndex = 0; entityIndex < static_cast<int>(m_Editor.m_Scene.m_vEntities.size());
                         ++entityIndex)
                    {
                        auto& entity = m_Editor.m_Scene.m_vEntities[entityIndex];
                        const CLightComponent* pLight = entity.GetLightComponent();
                        const CLight2DComponent* pLight2D = entity.Get<CLight2DComponent>();
                        const bool isLight = (pLight && pLight->m_Enabled) || (pLight2D && pLight2D->m_Enabled);
                        if (!isLight || !entity.GetTransformComponent())
                        {
                            continue;
                        }
                        const Mat4& worldTransform = m_SceneRenderer.GetCachedWorldTransform(entityIndex);
                        const Vec3 worldPos = Vec3(worldTransform * Vec3{ 0.0f, 0.0f, 0.0f });

                        Vec2 screen;
                        if (!CScenePicker::WorldToVisibleScreen(m_Editor.m_Ui.m_Viewport, worldPos, editorCamera,
                                                                screen))
                        {
                            continue;
                        }
                        const float nx = (screen.x - m_Editor.m_Ui.m_Viewport.m_WindowPos.x) /
                            m_Editor.m_Ui.m_Viewport.m_WindowSize.x;
                        const float ny = (screen.y - m_Editor.m_Ui.m_Viewport.m_WindowPos.y) /
                            m_Editor.m_Ui.m_Viewport.m_WindowSize.y;
                        if (nx < -0.2f || nx > 1.2f || ny < -0.2f || ny > 1.2f)
                        {
                            continue;
                        }
                        const float sx =
                            nx * static_cast<float>(m_Editor.m_Ui.m_Viewport.m_RenderTexture.texture.width);
                        const float sy =
                            ny * static_cast<float>(m_Editor.m_Ui.m_Viewport.m_RenderTexture.texture.height);

                        const float viewHeight = m_Editor.m_Scene2DMode
                            ? editorCamera.fovy
                            : 2.0f * fovScale * std::max(0.0001f, (editorCamera.position - worldPos).length());
                        const float pixelsPerMeter = m_Editor.m_Ui.m_Viewport.m_WindowSize.y / viewHeight;
                        float helperH = helperWorldSize * pixelsPerMeter;
                        if (helperH > helperMaxPx)
                        {
                            helperH = helperMaxPx;
                        }
                        const float helperW = helperH / aspect;

                        DrawTexturePro(*pLightHelper, { 0.0f, 0.0f, texW, texH }, { sx, sy, helperW, helperH },
                                       { helperW * 0.5f, helperH * 0.5f }, 0.0f, WHITE);
                    }
                }
            }
        }
        {
            const CViewportState& sceneVp = m_Editor.m_Ui.m_Viewport;
            const Vec2 rawMouse = GetMousePosition();
            const float scaleX = sceneVp.m_WindowSize.x > 0.0f
                ? static_cast<float>(sceneVp.m_RenderTexture.texture.width) / sceneVp.m_WindowSize.x
                : 1.0f;
            const float scaleY = sceneVp.m_WindowSize.y > 0.0f
                ? static_cast<float>(sceneVp.m_RenderTexture.texture.height) / sceneVp.m_WindowSize.y
                : 1.0f;
            const Vec2 localMouse = { (rawMouse.x - sceneVp.m_WindowPos.x) * scaleX,
                                      (rawMouse.y - sceneVp.m_WindowPos.y) * scaleY };
            const bool sceneGuiInteractive = m_Editor.m_IsPlaying && !m_Editor.m_GameViewActive;
            const bool sceneGui2D = m_Editor.m_Scene2DMode;
            Camera2D guiCamera = {};
            if (sceneGui2D)
            {
                guiCamera.offset = { sceneVp.m_WindowSize.x * 0.5f, sceneVp.m_WindowSize.y * 0.5f };
                guiCamera.target = guiCamera.offset + m_Editor.m_Scene2DPan;
                guiCamera.zoom = m_Editor.m_Scene2DZoom;
                BeginMode2D(guiCamera);
                quark::ui::CUiClip::Get().SetCamera(&guiCamera);
                quark::ui::CCanvasSystem::Get().Render2DCanvases(m_Editor.m_Scene, m_Editor.m_Ui.m_Viewport,
                                                                 m_Editor.m_Scene.m_Selected);
                quark::ui::CUiClip::Get().SetCamera(nullptr);
                EndMode2D();
            }
            else
            {
                quark::ui::CCanvasSystem::Get().RenderScreenSpaceCanvases(m_Editor.m_Scene, m_Editor.m_Ui.m_Viewport,
                                                                          localMouse, sceneGuiInteractive, renderCamera,
                                                                          EUiCanvasViewport::EDITOR_SCENE);
                quark::ui::CCanvasSystem::Get().UpdateInteraction(m_Editor.m_Scene, m_Editor.m_Ui.m_Viewport,
                                                                  renderCamera, sceneGuiInteractive);
            }
        }
        EndTextureMode();
        if (!m_Editor.m_Scene2DMode)
        {
            m_SceneRenderer.ApplyBloom(m_Editor.m_Ui.m_Viewport.m_RenderTexture, &m_Editor.m_Preferences);
        }
    }

    CViewportState& cameraPreview = m_Editor.m_Ui.m_CameraPreview;
    cameraPreview.m_Visible = false;
    const CViewportState& sceneViewport = m_Editor.m_Ui.m_Viewport;
    Camera3D previewCamera = renderCamera;
    SCameraRenderState previewState;
    const SCameraBackground& previewBackground = previewState.m_Background;
    if (!m_Editor.m_IsPlaying && sceneViewport.m_Visible && sceneViewport.m_WindowSize.x > 200.0f &&
        sceneViewport.m_WindowSize.y > 150.0f &&
        BuildEntityCamera(m_Editor.m_Scene, m_Editor.m_Scene.m_Selected, previewCamera, &previewState))
    {
        const ImVec2& gameSize = m_Editor.m_Ui.m_GameViewport.m_WindowSize;
        const float previewAspect = gameSize.x > 1.0f && gameSize.y > 1.0f ? gameSize.x / gameSize.y : 16.0f / 9.0f;
        const float maxWidth = std::clamp(sceneViewport.m_WindowSize.x * 0.25f, 120.0f, 360.0f);
        const float previewHeight = std::min(maxWidth / previewAspect, sceneViewport.m_WindowSize.y * 0.35f);
        const int textureWidth = std::max(static_cast<int>(previewHeight * previewAspect), 1);
        const int textureHeight = std::max(static_cast<int>(previewHeight), 1);
        if (cameraPreview.m_RenderTexture.id == 0 || cameraPreview.m_RenderTexture.texture.width != textureWidth ||
            cameraPreview.m_RenderTexture.texture.height != textureHeight)
        {
            cameraPreview.Release();
            cameraPreview.m_RenderTexture = LoadRenderTexture(textureWidth, textureHeight);
        }
        if (cameraPreview.m_RenderTexture.id > 0 && IsRenderTextureValid(cameraPreview.m_RenderTexture))
        {
            cameraPreview.m_WindowSize = ImVec2(static_cast<float>(textureWidth), static_cast<float>(textureHeight));
            m_SceneRenderer.UpdateDirectionalShadows(m_Editor.m_Scene, previewCamera, previewAspect,
                                                     quark::EShadowView::PREVIEW);
            quark::CLight2DRenderer::Get().Prepare(m_Editor.m_Scene, previewCamera, quark::ALL_LIGHT_2D_LAYERS,
                                                   cameraPreview.m_RenderTexture, quark::ELight2DView::PREVIEW);
            BeginTextureMode(cameraPreview.m_RenderTexture);
            ClearBackground(previewBackground.m_SolidColor
                                ? previewBackground.m_Color
                                : Color{ static_cast<unsigned char>(m_Editor.m_Preferences.m_BackgroundRed),
                                         static_cast<unsigned char>(m_Editor.m_Preferences.m_BackgroundGreen),
                                         static_cast<unsigned char>(m_Editor.m_Preferences.m_BackgroundBlue), 255 });
            const bool skyboxPreference = m_Editor.m_Preferences.m_SkyboxEnabled;
            m_Editor.m_Preferences.m_SkyboxEnabled = skyboxPreference && !previewBackground.m_SolidColor;
            BeginMode3D(previewCamera);
            m_SceneRenderer.SetToneMapping(previewState.m_PostProcess.GetToneMapping());
            m_SceneRenderer.RenderSceneMeshes(m_Editor.m_Scene, previewCamera, previewAspect, &m_Editor.m_Preferences,
                                              false);
            m_SceneRenderer.SetToneMapping(quark::EToneMappingMode::PROJECT);
            m_Editor.m_Preferences.m_SkyboxEnabled = skyboxPreference;
            quark::ui::CCanvasSystem::Get().RenderWorldSpaceCanvases(m_Editor.m_Scene, previewCamera);
            EndMode3D();
            EndTextureMode();
            m_PostProcess.Apply(cameraPreview.m_RenderTexture, m_PreviewPostTarget, previewState.m_PostProcess);
            cameraPreview.m_Visible = true;
        }
    }

    CViewportState& gameViewport = m_Editor.m_Ui.m_GameViewport;
    if (m_Editor.m_ShowGameView && gameViewport.m_Visible && gameViewport.m_RenderTexture.id > 0 &&
        IsRenderTextureValid(gameViewport.m_RenderTexture))
    {
        const quark::SProfilerScope gameViewScope("Game View", quark::EProfilerCategory::RENDERING);
        const auto game3dStart = std::chrono::steady_clock::now();
        const SRenderStats renderStatsBefore = GetRenderStats();
        const CPreferences& gamePreferences = m_Editor.m_Preferences;
        const bool drawDebugShapes =
            m_Editor.m_IsPlaying && gamePreferences.m_GameGizmos && gamePreferences.m_GameDebugDraw;
        const bool drawColliders = gamePreferences.m_GameGizmos && gamePreferences.m_GameColliders;
        SGameViewStats gameStats;
        const int gameTextureWidth = gameViewport.m_RenderTexture.texture.width;
        const int gameTextureHeight = gameViewport.m_RenderTexture.texture.height;
        const CPixelPerfectCameraComponent* pPixelPerfect = m_Editor.m_GameCameraAvailable
            ? quark::CPixelPerfectRenderer::FindActiveCamera(m_Editor.m_Scene, m_Editor.m_Ui.m_GameView.GetDisplay())
            : nullptr;
        const SPixelPerfectFrame pixelFrame =
            pPixelPerfect ? pPixelPerfect->ComputeFrame(gameTextureWidth, gameTextureHeight) : SPixelPerfectFrame{};
        if (pPixelPerfect)
        {
            gameCamera = pPixelPerfect->FitCamera(gameCamera, pixelFrame);
        }
        const auto renderGameScene = [&](int targetWidth, int targetHeight)
        {
            ClearBackground(gameBackground.m_SolidColor
                                ? gameBackground.m_Color
                                : Color{ static_cast<unsigned char>(m_Editor.m_Preferences.m_BackgroundRed),
                                         static_cast<unsigned char>(m_Editor.m_Preferences.m_BackgroundGreen),
                                         static_cast<unsigned char>(m_Editor.m_Preferences.m_BackgroundBlue), 255 });
            const float aspectRatio =
                targetHeight > 0 ? static_cast<float>(targetWidth) / static_cast<float>(targetHeight) : 1.0f;
            const bool skyboxPreference = m_Editor.m_Preferences.m_SkyboxEnabled;
            m_Editor.m_Preferences.m_SkyboxEnabled = skyboxPreference && !gameBackground.m_SolidColor;
            BeginMode3D(gameCamera);
            m_SceneRenderer.SetToneMapping(gameCameraState.m_PostProcess.GetToneMapping());
            m_SceneRenderer.RenderSceneMeshes(m_Editor.m_Scene, gameCamera, aspectRatio, &m_Editor.m_Preferences,
                                              false);
            m_SceneRenderer.SetToneMapping(quark::EToneMappingMode::PROJECT);
            m_Editor.m_Preferences.m_SkyboxEnabled = skyboxPreference;
            const SRenderBatchStats batchStats = m_SceneRenderer.GetLastBatchStats();
            gameStats.m_SavedByBatching = std::max(0, batchStats.m_SubmittedCommands - batchStats.m_DrawCalls);
            gameStats.m_VisibleMeshCount = batchStats.m_VisibleMeshCount;
            gameStats.m_CulledMeshCount = batchStats.m_CulledMeshCount;
            gameStats.m_LightCount =
                m_SceneRenderer.GetActiveLightCount() + quark::CLight2DRenderer::Get().GetLightCount();
            quark::ui::CCanvasSystem::Get().RenderWorldSpaceCanvases(m_Editor.m_Scene, gameCamera);
            if (drawColliders)
            {
                CColliderGizmos::DrawScene3D(m_Editor.m_Scene, gamePreferences);
                CColliderGizmos::DrawScene2D(m_Editor.m_Scene, 0xFFFFFFFFu, false);
            }
            if (drawDebugShapes)
            {
                quark::script::CScriptEngine::Get().RenderDebugDraw();
            }
            EndMode3D();
            if (drawDebugShapes)
            {
                quark::script::CScriptEngine::Get().RenderDebugTexts(gameCamera, targetWidth, targetHeight);
            }
        };
        quark::ui::CCanvasSystem::Get().PrepareScreenSpaceCanvases(m_Editor.m_Scene, gameViewport,
                                                                   EUiCanvasViewport::EDITOR_GAME);
        const auto renderGameTarget = [&](RenderTexture2D& target)
        {
            m_SceneRenderer.UpdateDirectionalShadows(m_Editor.m_Scene, gameCamera,
                                                     static_cast<float>(target.texture.width) /
                                                         static_cast<float>(std::max(target.texture.height, 1)),
                                                     quark::EShadowView::GAME);
            quark::CLight2DRenderer::Get().Prepare(m_Editor.m_Scene, gameCamera, quark::ALL_LIGHT_2D_LAYERS, target,
                                                   quark::ELight2DView::GAME);
            BeginTextureMode(target);
            renderGameScene(target.texture.width, target.texture.height);
            EndTextureMode();
            m_SceneRenderer.ApplyBloom(target, &m_Editor.m_Preferences);
            m_PostProcess.Apply(target, m_GamePostTarget, gameCameraState.m_PostProcess);
        };
        bool pixelPerfectActive = pPixelPerfect &&
            quark::CPostProcessRenderer::EnsureTarget(m_GameSceneTarget, pixelFrame.m_TargetWidth,
                                                      pixelFrame.m_TargetHeight);
        if (pixelPerfectActive)
        {
            renderGameTarget(m_GameSceneTarget);
            pixelPerfectActive = m_GamePixelPerfect.BeginFrame(pixelFrame);
        }
        if (pixelPerfectActive)
        {
            ClearBackground(BLACK);
            quark::CPostProcessRenderer::DrawTarget(m_GameSceneTarget, pixelFrame.m_TargetWidth,
                                                    pixelFrame.m_TargetHeight);
            EndTextureMode();
        }
        else if (m_Editor.m_GameCameraAvailable)
        {
            renderGameTarget(gameViewport.m_RenderTexture);
        }
        BeginTextureMode(gameViewport.m_RenderTexture);
        if (!m_Editor.m_GameCameraAvailable)
        {
            ClearBackground(Color{ 35, 35, 35, 255 });
        }
        else if (pixelPerfectActive)
        {
            m_GamePixelPerfect.Present(pixelFrame);
        }
        {
            const Vec2 rawMouse = GetMousePosition();
            const float scaleX = gameViewport.m_WindowSize.x > 0.0f
                ? static_cast<float>(gameViewport.m_RenderTexture.texture.width) / gameViewport.m_WindowSize.x
                : 1.0f;
            const float scaleY = gameViewport.m_WindowSize.y > 0.0f
                ? static_cast<float>(gameViewport.m_RenderTexture.texture.height) / gameViewport.m_WindowSize.y
                : 1.0f;
            const Vec2 localMouse = { (rawMouse.x - gameViewport.m_WindowPos.x) * scaleX,
                                      (rawMouse.y - gameViewport.m_WindowPos.y) * scaleY };
            const bool gameGuiInteractive = m_Editor.m_IsPlaying;
            quark::ui::CCanvasSystem::Get().SetKeyboardEnabled(!ImGui::GetIO().WantTextInput);
            quark::ui::CCanvasSystem::Get().RenderScreenSpaceCanvases(m_Editor.m_Scene, gameViewport, localMouse,
                                                                      gameGuiInteractive, gameCamera,
                                                                      EUiCanvasViewport::EDITOR_GAME);
            const quark::ui::SUiViewport gameUiViewport(gameViewport);
            const quark::ui::SUiViewport worldUiViewport = pixelPerfectActive
                ? quark::CPixelPerfectRenderer::MakeUiViewport(pixelFrame, gameUiViewport)
                : gameUiViewport;
            quark::ui::CCanvasSystem::Get().UpdateInteraction(m_Editor.m_Scene, gameUiViewport, gameCamera,
                                                              gameGuiInteractive, &worldUiViewport);
        }
        EndTextureMode();
        if (quark::script::CScriptEngine::Get().HasImGuiFrame())
        {
            BeginTextureMode(gameViewport.m_RenderTexture);
            quark::script::CScriptEngine::Get().RenderImGui();
            EndTextureMode();
        }
        const SRenderStats renderStatsAfter = GetRenderStats();
        gameStats.m_DrawCalls = renderStatsAfter.m_DrawCalls - renderStatsBefore.m_DrawCalls;
        gameStats.m_Vertices = renderStatsAfter.m_Vertices - renderStatsBefore.m_Vertices;
        m_Editor.m_Ui.m_GameView.SetStats(gameStats);
        m_FrameTimings.m_Main3dPassMs += ElapsedMilliseconds(game3dStart);
    }

    projectGraphics.reset();
    quark::CProfiler& profiler = quark::CProfiler::Get();
    const int editorUiSample = profiler.BeginSample("Editor UI", quark::EProfilerCategory::EDITOR);
    const auto imguiStart = std::chrono::steady_clock::now();
    QcImGuiBegin();
    const bool buildSettingsOpen = m_Editor.m_BuildSettingsModalOpen;
    if (m_Editor.m_IsPlaying)
    {
        const CViewportState& gameViewport = m_Editor.m_Ui.m_GameViewport;
        const ImVec2 mousePos = ImGui::GetIO().MousePos;
        const bool anyPopupOpen =
            ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
        const bool mouseOverGameViewport = gameViewport.m_Visible && gameViewport.m_Hovered && !anyPopupOpen &&
            !ImGui::IsAnyItemHovered() && mousePos.x >= gameViewport.m_WindowPos.x &&
            mousePos.x <= gameViewport.m_WindowPos.x + gameViewport.m_WindowSize.x &&
            mousePos.y >= gameViewport.m_WindowPos.y &&
            mousePos.y <= gameViewport.m_WindowPos.y + gameViewport.m_WindowSize.y;

        const bool hasSceneUi = quark::ui::CCanvasSystem::HasActiveUi(m_Editor.m_Scene);
        if ((!gameViewport.m_Visible || m_Camera.m_Active || m_Editor.m_IsPaused || IsKeyPressed(KEY_ESCAPE)) &&
            quark::script::CScriptEngine::Get().IsCursorLocked())
        {
            quark::script::CScriptEngine::Get().SetCursorLocked(false);
        }
        else if (!hasSceneUi && !m_Camera.m_Active && !m_Editor.m_IsPaused &&
                 !quark::script::CScriptEngine::Get().IsImGuiCapturingMouse() &&
                 !quark::script::CScriptEngine::Get().IsCursorLocked() && mouseOverGameViewport &&
                 IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
        {
            quark::script::CScriptEngine::Get().SetCursorLocked(true);
        }

        if (buildSettingsOpen && quark::script::CScriptEngine::Get().IsCursorLocked())
        {
            quark::script::CScriptEngine::Get().SetCursorLocked(false);
        }
        m_GameCursorCaptured = quark::script::CScriptEngine::Get().IsCursorLocked();
    }
    else
    {
        m_GameCursorCaptured = false;
    }

    if (m_Camera.m_Active && (m_Editor.m_GameViewActive || m_GameCursorCaptured))
    {
        m_Camera.ReleaseCapture();
    }

    const bool scriptCursorCaptured = m_Editor.m_IsPlaying && quark::script::CScriptEngine::Get().IsCursorLocked();

    ImGuiIO& io = ImGui::GetIO();
    if (scriptCursorCaptured)
    {
        io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange | ImGuiConfigFlags_NoMouse;
        if (!IsCursorHidden())
        {
            DisableCursor();
        }
        if (SDL_Window* pWin = GetNativeWindow())
        {
            if (!SDL_GetWindowRelativeMouseMode(pWin))
            {
                SDL_SetWindowRelativeMouseMode(pWin, true);
            }
        }
    }
    else
    {
        io.ConfigFlags &= ~(ImGuiConfigFlags_NoMouseCursorChange | ImGuiConfigFlags_NoMouse);
    }

    if (!scriptCursorCaptured && (!m_Camera.m_Active || m_Editor.m_Preferences.m_OrbitCamera))
    {
        if (SDL_Window* pWindow = GetNativeWindow())
        {
            if (SDL_GetWindowMouseRect(pWindow) != nullptr && !SDL_SetWindowMouseRect(pWindow, nullptr))
            {
                TraceLog(LogLevel::Error, "APPLICATION",
                         TextFormat("Failed to release mouse confinement: %s", SDL_GetError()));
            }
        }
    }
    if (!m_Editor.m_IsPlaying && !m_Editor.m_GameViewActive)
    {
        m_Camera.ApplyActiveCursor();
    }
    m_Editor.HandleInput();

    m_Editor.DrawUi(m_SceneRenderer.GetLightingShader(), m_Camera, m_PluginBridge.GetContext());

    if (m_Camera.m_Active &&
        (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) ||
         m_Editor.m_BuildSettingsModalOpen))
    {
        m_Camera.ReleaseCapture();
    }

    if (SDL_Window* pWindow = GetNativeWindow())
    {
        const bool editorCameraCaptured = !m_Editor.m_IsPlaying && !m_Editor.m_GameViewActive && m_Camera.m_Active &&
            !m_Editor.m_Preferences.m_OrbitCamera;
        if (scriptCursorCaptured || editorCameraCaptured)
        {
            const CViewportState& viewport = (m_Editor.m_IsPlaying && !m_Editor.m_GameViewActive)
                ? m_Editor.m_Ui.m_Viewport
                : (scriptCursorCaptured ? m_Editor.m_Ui.m_GameViewport : m_Editor.m_Ui.m_Viewport);
            const ImGuiViewport* pMainViewport = ImGui::GetMainViewport();
            const ImVec4 bounds = &viewport == &m_Editor.m_Ui.m_GameViewport
                ? m_Editor.m_Ui.m_GameView.GetVisibleRect(viewport)
                : ImVec4(viewport.m_WindowPos.x, viewport.m_WindowPos.y, viewport.m_WindowSize.x,
                         viewport.m_WindowSize.y);
            const SDL_Rect mouseRect = { static_cast<int>(bounds.x - pMainViewport->Pos.x),
                                         static_cast<int>(bounds.y - pMainViewport->Pos.y), static_cast<int>(bounds.z),
                                         static_cast<int>(bounds.w) };
            const SDL_Rect* pCurrentMouseRect = SDL_GetWindowMouseRect(pWindow);
            if (mouseRect.w > 0 && mouseRect.h > 0 &&
                (pCurrentMouseRect == nullptr || pCurrentMouseRect->x != mouseRect.x ||
                 pCurrentMouseRect->y != mouseRect.y || pCurrentMouseRect->w != mouseRect.w ||
                 pCurrentMouseRect->h != mouseRect.h) &&
                !SDL_SetWindowMouseRect(pWindow, &mouseRect))
            {
                TraceLog(LogLevel::Error, "APPLICATION",
                         TextFormat("Failed to confine mouse for Play mode: %s", SDL_GetError()));
            }
        }
    }

    const SEditorUiTimings editorUiTimings = m_Editor.GetUiTimings();
    m_FrameTimings.m_HierarchyMs = editorUiTimings.m_HierarchyMs;
    m_FrameTimings.m_InspectorMs = editorUiTimings.m_InspectorMs;
    m_FrameTimings.m_ScenePanelMs = editorUiTimings.m_ScenePanelMs;
    m_FrameTimings.m_AssetsMs = editorUiTimings.m_AssetsMs;
    m_FrameTimings.m_ModelViewerMs = editorUiTimings.m_ModelViewerMs;

    if (!m_Editor.IsHistoryRestorePending())
    {
        const quark::SProfilerScope pluginsScope("Plugins", quark::EProfilerCategory::EDITOR);
        const auto pluginUpdateStart = std::chrono::steady_clock::now();
        m_PluginBridge.Update(m_Editor, m_PluginManager);
        m_FrameTimings.m_PluginUpdateMs = ElapsedMilliseconds(pluginUpdateStart);
    }

    {
        const quark::SProfilerScope imguiScope("ImGui Render", quark::EProfilerCategory::EDITOR);
        QcImGuiEnd();
    }
    profiler.EndSample(editorUiSample);
    m_FrameTimings.m_ImguiEditorMs = ElapsedMilliseconds(imguiStart);
    m_Editor.m_CpuTaskPool.RecordMainThreadBusy(CTaskPool::CurrentThreadCpuTime() - renderStart);
    m_Editor.m_CpuTaskPool.SetMainThreadTask("");
    const auto endDrawingStart = std::chrono::steady_clock::now();
    {
        const quark::SProfilerScope presentScope("Present", quark::EProfilerCategory::PRESENT);
        EndDrawing();
    }
    m_FrameTimings.m_EndDrawingMs = ElapsedMilliseconds(endDrawingStart);
    m_PluginBridge.SetFrameTimings(m_FrameTimings);

    if (profiler.IsCapturing())
    {
        RecordProfilerCounters();
    }
}

void CApplication::RecordProfilerCounters()
{
    const SSystemMemoryGpuSample memSample = SampleSystemMemoryAndGpu();
    const SRenderBatchStats batchStats = m_SceneRenderer.GetLastBatchStats();
    quark::SProfilerCounters counters;
    counters.m_RamUsedMb = memSample.m_RamUsedMb;
    counters.m_RamPeakMb = memSample.m_RamPeakMb;
    counters.m_RamPrivateMb = memSample.m_RamPrivateMb;
    counters.m_VramUsedMb = memSample.m_VramUsedMb;
    counters.m_VramBudgetMb = memSample.m_VramBudgetMb;
    counters.m_EntityCount = static_cast<int>(m_Editor.m_Scene.m_vEntities.size());
    counters.m_VisibleMeshCount = batchStats.m_VisibleMeshCount;
    counters.m_CulledMeshCount = batchStats.m_CulledMeshCount;
    counters.m_TriangleCount = batchStats.m_TriangleCount;
    counters.m_CulledTriangleCount = batchStats.m_CulledTriangleCount;
    counters.m_ActiveLightCount = m_SceneRenderer.GetActiveLightCount();
    counters.m_DrawCalls = batchStats.m_DrawCalls;
    if (m_Editor.m_Preferences.m_ShadowsEnabled && counters.m_ActiveLightCount > 0)
    {
        counters.m_DrawCalls += counters.m_VisibleMeshCount * counters.m_ActiveLightCount;
    }
    quark::CProfiler::Get().SetCounters(counters);
    m_Editor.m_Ui.m_ProfilerWindow.SetDevice(BackendDisplayName(GetCurrentBackend()), memSample.m_GpuName);
}

bool CApplication::BuildGame()
{
    if (!CProjectService::LoadBuildSettings(m_ProjectPath, m_Editor.m_BuildSettings))
    {
        std::cerr << "Build failed: could not load project build settings\n";
        return false;
    }

    const CRuntimeBuilder::FProgressCallback pfnProgressCallback = [](const std::string& line)
    {
        std::cout << line << '\n';
    };
    std::string outputPath;
    std::string errorMessage;
    const std::string sceneDocument = quark::CSceneDocument::Serialize(m_Editor.m_Scene);
    if (!CRuntimeBuilder::Build(m_ProjectPath, sceneDocument, m_Editor.m_Preferences, m_Editor.m_BuildSettings,
                                outputPath, errorMessage, pfnProgressCallback))
    {
        std::cerr << "Build failed: " << errorMessage << '\n';
        return false;
    }
    std::cout << "Build succeeded: " << outputPath << '\n';
    return true;
}

void CApplication::Run()
{
    if (!m_ReadyToRun)
    {
        return;
    }

    constexpr auto USAGE_SAMPLE_INTERVAL = std::chrono::milliseconds(100);
    auto lastUsageSample = std::chrono::steady_clock::now();
    while (true)
    {
        if (WindowShouldClose())
        {
            if (!m_Editor.m_ForceExit && m_Editor.m_Preferences.m_ConfirmExit &&
                (m_Editor.m_SceneDirty || CPrefabStage::HasUnsavedSceneChanges(m_Editor)))
            {
                CancelWindowClose();
                m_Editor.m_Ui.m_Modal.m_ShowExitConfirmation = true;
            }
            else
            {
                break;
            }
        }
        quark::CProfiler& profiler = quark::CProfiler::Get();
        profiler.SetRecording(m_Editor.m_Ui.m_ProfilerWindow.IsRecording());
        profiler.BeginFrame();
        m_Editor.m_CpuTaskPool.SetMainThreadTask("Update editor and scene");
        const auto updateFrameStart = std::chrono::steady_clock::now();
        const auto frameStart = CTaskPool::CurrentThreadCpuTime();
        UpdateFrame();
        m_FrameTimings.m_UpdateFrameMs = ElapsedMilliseconds(updateFrameStart);
        const SSceneRendererTimings rendererTimings = m_SceneRenderer.GetTimings();
        m_FrameTimings.m_SceneRendererUpdateMs = rendererTimings.m_UpdateMs;
        m_FrameTimings.m_ShadowPassMs = rendererTimings.m_ShadowPassMs;
        m_Editor.m_CpuTaskPool.RecordMainThreadBusy(CTaskPool::CurrentThreadCpuTime() - frameStart);
        m_Editor.m_CpuTaskPool.SetMainThreadTask("");
        RenderFrame();

        const auto sampleTime = std::chrono::steady_clock::now();
        const auto sampleElapsed = sampleTime - lastUsageSample;
        if (sampleElapsed >= USAGE_SAMPLE_INTERVAL)
        {
            m_Editor.m_CpuTaskPool.SampleUsage(std::chrono::duration_cast<std::chrono::nanoseconds>(sampleElapsed));
            lastUsageSample = sampleTime;
        }
    }
}

void CApplication::Shutdown()
{
    if (!m_ReadyToRun)
    {
        return;
    }

    if (!m_Editor.m_Scene2DMode)
    {
        m_Editor.m_Preferences.m_CameraFov = m_Camera.GetCamera().fovy;
    }
    m_Editor.m_Preferences.Save();

    Unload();
}

void CApplication::Unload()
{
    m_ReadyToRun = false;

    m_PluginManager.UnloadAll();
    m_Editor.Unload();
    m_SceneRenderer.Unload();
    m_GamePixelPerfect.Unload();
    m_PostProcess.Unload();
    quark::CLight2DRenderer::Get().Unload();
    for (RenderTexture2D* pTarget : { &m_GameSceneTarget, &m_GamePostTarget, &m_PreviewPostTarget })
    {
        quark::CPostProcessRenderer::UnloadTarget(*pTarget);
    }
    quark::CAudioSystem::Get().Shutdown();
    quark::CParticleSystem::Get().Shutdown();
    quark::CSpriteSystem::Get().Shutdown();
    quark::ui::CUiFontCache::Get().Unload();
    QcImGuiShutdown();

    m_PluginBridge.Reset();
    m_Editor.m_pPluginManager = nullptr;
    m_Editor.m_pUpdateNotice = nullptr;

    if (m_WindowOpen)
    {
        m_WindowOpen = false;
        CloseWindow();
    }
}
