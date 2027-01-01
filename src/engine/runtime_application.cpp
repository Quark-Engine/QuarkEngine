#include "application_scene_renderer.h"
#include "assets/asset_library.h"
#include "editor/editor_preferences.h"
#include "engine/asset_paths.h"
#include "engine/audio_system.h"
#include "engine/canvas_system.h"
#include "engine/cpu_task_pool.h"
#include "engine/json_fields.h"
#include "engine/localization.h"
#include "engine/light_2d_renderer.h"
#include "engine/log_level.h"
#include "engine/particle_system.h"
#include "engine/sprite_system.h"
#include "engine/pixel_perfect_renderer.h"
#include "engine/post_process_renderer.h"
#include "engine/runtime_console.h"
#include "engine/scene_camera.h"
#include "engine/scene_package.h"
#include "engine/scene_runtime.h"
#include "engine/transform.h"
#include "engine/ui_clip.h"
#include "engine/ui_font_cache.h"
#include "input_map.h"
#include "nlohmann/json.hpp"
#include "project.h"
#include "scene.h"
#include "scripting/script_engine.h"
#include "tex.h"
#include "text_mesh.h"

#include <SDL3/SDL_video.h>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

#if defined(__ANDROID__)
#include "engine/android_platform.h"
#endif

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#ifdef near
#undef near
#endif
#ifdef far
#undef far
#endif
#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif
#undef CloseWindow
#undef ShowCursor
#undef Rectangle
#elif defined(__linux__)
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace
{
    bool FindSceneCamera(const CScene& scene, Camera3D& camera, SCameraRenderState* pOutState = nullptr)
    {
        for (int entityIndex = 0; entityIndex < static_cast<int>(scene.m_vEntities.size()); ++entityIndex)
        {
            const CEntity& entity = scene.m_vEntities[entityIndex];
            const CCameraComponent* pCamera = entity.GetCameraComponent();
            if (!quark::CSceneCamera::IsActive(scene, entityIndex, 0))
            {
                continue;
            }
            const Mat4 worldTransform = quark::ComposeWorld(scene, entityIndex);
            const Vec3 position = Vec3(worldTransform * Vec3{ 0.0f, 0.0f, 0.0f });
            Vec3 forward = Vec3(worldTransform * Vec3{ 0.0f, 0.0f, -1.0f }) - position;
            Vec3 up = Vec3(worldTransform * Vec3{ 0.0f, 1.0f, 0.0f }) - position;
            if (forward.length() <= 0.000001f || up.length() <= 0.000001f)
            {
                continue;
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
        return false;
    }
} // anonymous

extern "C"
{
#ifdef _WIN32
    __declspec(dllexport)
#else
    __attribute__((visibility("default")))
#endif
    int QuarkEngineRunGame()
    {
        quark::ApplyLogLevel({});
        fs::path executablePath;
#ifdef _WIN32
        std::wstring executableBuffer(32768, L'\0');
        const DWORD executableLength =
            GetModuleFileNameW(nullptr, executableBuffer.data(), static_cast<DWORD>(executableBuffer.size()));
        if (executableLength == 0 || executableLength >= executableBuffer.size())
        {
            std::cerr << "Could not locate the game executable\n";
            return 1;
        }
        executableBuffer.resize(executableLength);
        executablePath = fs::path(executableBuffer);
#elif defined(__APPLE__)
        uint32_t executableSize = 0;
        _NSGetExecutablePath(nullptr, &executableSize);
        std::string executableBuffer(executableSize, '\0');
        if (_NSGetExecutablePath(&executableBuffer[0], &executableSize) == 0)
        {
            executablePath = fs::canonical(executableBuffer.c_str());
        }
        else
        {
            executablePath = fs::current_path() / "QuarkRuntime";
        }
#elif defined(__ANDROID__)
        std::string androidError;
        if (!quark::CAndroidPlatform::PrepareRuntime(executablePath, androidError))
        {
            TraceLog(LogLevel::Error, "RUNTIME", androidError.c_str());
            return 1;
        }
#elif defined(__linux__) || defined(__unix__)
        std::string executableBuffer(4096, '\0');
        const ssize_t executableLength =
            readlink("/proc/self/exe", executableBuffer.data(), executableBuffer.size() - 1);
        if (executableLength <= 0)
        {
            std::cerr << "Could not locate the game executable\n";
            return 1;
        }
        executableBuffer.resize(static_cast<size_t>(executableLength));
        executablePath = fs::path(executableBuffer);
#else
        executablePath = fs::current_path() / "QuarkRuntime";
#endif
        executablePath = fs::absolute(executablePath);
        fs::current_path(executablePath.parent_path());
        const fs::path dataPath = executablePath.parent_path() / "data";
        const auto runId = std::chrono::steady_clock::now().time_since_epoch().count();
        const fs::path projectPath = fs::temp_directory_path() /
            ("QuarkRuntime-" + executablePath.stem().string() + "-" + std::to_string(runId));
        if (!quark::CScenePackage::Extract(dataPath / "scenes.pak", projectPath))
        {
            std::cerr << "Could not load data/scenes.pak\n";
            std::error_code cleanupError;
            fs::remove_all(projectPath, cleanupError);
            return 1;
        }
        std::error_code error;
        const fs::path resourcePath = projectPath / "resources";
        fs::create_directories(resourcePath, error);
        quark::CAssetPaths::Get().SetProjectRoot(projectPath.string());
        quark::CLocalization::Get().Load(projectPath.string());
        quark::CLocalization::Get().SelectSystemLanguage();
        if (error)
        {
            std::cerr << "Could not prepare project resources\n";
            fs::remove_all(projectPath, error);
            return 1;
        }
        for (const fs::directory_entry& entry : fs::directory_iterator(dataPath, error))
        {
            if (error)
            {
                break;
            }
            const std::string entryName = entry.path().filename().string();
            if (entryName == "scenes.pak" || entryName == "settings.pak" || entryName == "shaders.pak" ||
                entryName == "fonts.pak")
            {
                continue;
            }
            fs::copy(entry.path(), resourcePath / entry.path().filename(),
                     fs::copy_options::recursive | fs::copy_options::overwrite_existing, error);
            if (error)
            {
                break;
            }
        }
        if (error)
        {
            std::cerr << "Could not load packaged project resources\n";
            fs::remove_all(projectPath, error);
            return 1;
        }

        const fs::path settingsPath = projectPath / "__settings";
        const fs::path shaderPath = projectPath / "__shaders";
        const fs::path fontsPath = projectPath / "__fonts";
        if (!quark::CScenePackage::Extract(dataPath / "settings.pak", settingsPath) ||
            !quark::CScenePackage::Extract(dataPath / "shaders.pak", shaderPath))
        {
            std::cerr << "Could not load packaged runtime settings or shaders\n";
            fs::remove_all(projectPath, error);
            return 1;
        }
        if (fs::is_regular_file(dataPath / "fonts.pak", error) &&
            quark::CScenePackage::Extract(dataPath / "fonts.pak", fontsPath))
        {
            quark::ui::CUiFontCache::Get().SetSearchDirectory(fontsPath.string());
        }

        nlohmann::json runtimeSettings;
        std::ifstream settingsFile(settingsPath / "settings.json");
        try
        {
            settingsFile >> runtimeSettings;
        }
        catch (...)
        {
            std::cerr << "Could not read packaged runtime settings\n";
            fs::remove_all(projectPath, error);
            return 1;
        }
        std::string startScene = "scene.json";
        if (runtimeSettings.is_object() && runtimeSettings.contains("start_scene") &&
            runtimeSettings["start_scene"].is_string())
        {
            startScene = runtimeSettings["start_scene"].get<std::string>();
        }
        const fs::path startSceneRelativePath(startScene);
        if (startSceneRelativePath.empty() || startSceneRelativePath.is_absolute() ||
            startSceneRelativePath.has_root_name())
        {
            std::cerr << "Invalid packaged start scene path\n";
            fs::remove_all(projectPath, error);
            return 1;
        }
        for (const fs::path& component : startSceneRelativePath)
        {
            if (component == ".." || component == ".")
            {
                std::cerr << "Invalid packaged start scene path\n";
                fs::remove_all(projectPath, error);
                return 1;
            }
        }
        const fs::path startScenePath = projectPath / startSceneRelativePath;
        if (!fs::is_regular_file(startScenePath, error) || error)
        {
            std::cerr << "Packaged start scene is missing\n";
            fs::remove_all(projectPath, error);
            return 1;
        }

        CPreferences preferences;
        preferences.LoadFromPath(settingsPath / "settings.json");
        int projectBackend = preferences.m_RendererBackend;
        bool consoleEnabled = true;
        bool builtinCommandsEnabled = true;
        int consoleKey = KEY_GRAVE;
        bool imguiEnabled = true;
        if (runtimeSettings.contains("project_settings") && runtimeSettings["project_settings"].is_object())
        {
            const auto& proj = runtimeSettings["project_settings"];
            if (proj.contains("renderer_backend") && proj["renderer_backend"].is_number_integer())
            {
                projectBackend = std::clamp(proj["renderer_backend"].get<int>(), 0, 4);
            }
            if (proj.contains("console_enabled") && proj["console_enabled"].is_boolean())
            {
                consoleEnabled = proj["console_enabled"].get<bool>();
            }
            if (proj.contains("console_builtin_commands") && proj["console_builtin_commands"].is_boolean())
            {
                builtinCommandsEnabled = proj["console_builtin_commands"].get<bool>();
            }
            if (proj.contains("console_key") && proj["console_key"].is_number_integer())
            {
                consoleKey = proj["console_key"].get<int>();
            }
            if (proj.contains("imgui_enabled") && proj["imgui_enabled"].is_boolean())
            {
                imguiEnabled = proj["imgui_enabled"].get<bool>();
            }
        }
        SetMSAASamples(preferences.m_MsaaSamples);
        SetGpuPreference(preferences.m_GpuPreference);
        SetTextureFilterMode(preferences.m_TextureFilter == 0 ? TEXTURE_FILTER_POINT : TEXTURE_FILTER_BILINEAR);
        RendererType rendererType = RendererType::Auto;
        if (projectBackend == 1)
        {
            rendererType = RendererType::OpenGL;
        }
        else if (projectBackend == 2)
        {
            rendererType = RendererType::Vulkan;
        }
#ifdef _WIN32
        if (projectBackend == 3)
        {
            rendererType = RendererType::D3D11;
        }
        else if (projectBackend == 4)
        {
            rendererType = RendererType::D3D12;
        }
#endif
        std::string windowTitle = dataPath.parent_path().filename().string();
        int windowWidth = 1280;
        int windowHeight = 720;
        bool fullscreen = false;
        bool resizableWindow = true;
        Vec3 physicsGravity = { 0.0f, -9.81f, 0.0f };
        float physicsFixedTimestep = 0.02f;
        quark::physics::SPhysicsLayerSettings physicsLayers;
        if (runtimeSettings.contains("project_settings") && runtimeSettings["project_settings"].is_object())
        {
            const nlohmann::json& proj = runtimeSettings["project_settings"];
            if (proj.contains("product_name") && proj["product_name"].is_string())
            {
                const std::string product = proj["product_name"].get<std::string>();
                if (!product.empty())
                {
                    windowTitle = product;
                }
            }
            if (proj.contains("window_width") && proj["window_width"].is_number_integer())
            {
                windowWidth = std::clamp(proj["window_width"].get<int>(), 320, 7680);
            }
            if (proj.contains("window_height") && proj["window_height"].is_number_integer())
            {
                windowHeight = std::clamp(proj["window_height"].get<int>(), 240, 4320);
            }
            if (proj.contains("fullscreen") && proj["fullscreen"].is_boolean())
            {
                fullscreen = proj["fullscreen"].get<bool>();
            }
            if (proj.contains("resizable_window") && proj["resizable_window"].is_boolean())
            {
                resizableWindow = proj["resizable_window"].get<bool>();
            }
#if defined(__ANDROID__)
            quark::CAndroidPlatform::ApplyOrientation(proj.value("android_orientation", std::string("Landscape")));
#endif
            if (proj.contains("physics_gravity") && proj["physics_gravity"].is_array() &&
                proj["physics_gravity"].size() == 3)
            {
                physicsGravity.x = proj["physics_gravity"][0].get<float>();
                physicsGravity.y = proj["physics_gravity"][1].get<float>();
                physicsGravity.z = proj["physics_gravity"][2].get<float>();
            }
            if (proj.contains("physics_fixed_timestep") && proj["physics_fixed_timestep"].is_number())
            {
                physicsFixedTimestep = std::clamp(proj["physics_fixed_timestep"].get<float>(), 0.002f, 0.1f);
            }
            if (proj.contains("physics_layers") && proj["physics_layers"].is_object())
            {
                physicsLayers.FromJson(proj["physics_layers"]);
            }
            std::string modeName;
            quark::json_fields::Read(proj, "project_mode", modeName);
            quark::SSortingLayerSettings sortingLayers;
            sortingLayers.FromJson(proj.value("sorting_layers", nlohmann::json::array()));
            CProjectService::ApplyAssetSettings(CProjectService::ParseMode(modeName), sortingLayers);
        }
#if defined(__ANDROID__)
        fullscreen = true;
#endif
        unsigned int configFlags = 0u;
        if (resizableWindow)
        {
            configFlags |= FLAG_WINDOW_RESIZABLE;
        }
        if (fullscreen)
        {
            configFlags |= FLAG_FULLSCREEN_MODE;
        }
        if (configFlags != 0u)
        {
            SetConfigFlags(configFlags);
        }
        InitWindow(windowWidth, windowHeight, windowTitle.c_str(), rendererType);
        CRuntimeConsole runtimeConsole;
        runtimeConsole.Initialize(builtinCommandsEnabled);
        SetWindowResizable(resizableWindow);
        SetExitKey(KEY_NULL);
#ifdef _WIN32
        HICON pGameIcon = nullptr;
        const fs::path gameIconPath = settingsPath / "game.ico";
        if (fs::is_regular_file(gameIconPath))
        {
            pGameIcon = static_cast<HICON>(
                LoadImageW(nullptr, gameIconPath.c_str(), IMAGE_ICON, 0, 0, LR_LOADFROMFILE | LR_DEFAULTSIZE));
            if (pGameIcon != nullptr)
            {
                const SDL_PropertiesID windowProperties = SDL_GetWindowProperties(GetNativeWindow());
                HWND pWindowHandle = static_cast<HWND>(
                    SDL_GetPointerProperty(windowProperties, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
                if (pWindowHandle != nullptr)
                {
                    SendMessageW(pWindowHandle, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(pGameIcon));
                    SendMessageW(pWindowHandle, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(pGameIcon));
                }
            }
        }
#endif
        SetVSync(preferences.m_VsyncEnabled);
        SetTargetFPS(preferences.m_LimitFps ? preferences.ResolveTargetFps() : 0);

        CFreetypeTextMesh textMesh;
        textMesh.Init();
        CTaskPool taskPool;
        CAssetLibrary assets;
        assets.SetTextMesh(textMesh);
        assets.SetTaskPool(taskPool);
        assets.Load(projectPath.string());

        CScene scene;
        CLightRegistry lights;
        CComponentFactoryRegistry factories;
        if (!CProjectService::Load(startScenePath.string(), scene, assets, lights, factories))
        {
            std::cerr << "Could not load the packaged scene\n";
            assets.Unload();
            textMesh.Unload();
#ifdef _WIN32
            if (pGameIcon != nullptr)
            {
                DestroyIcon(pGameIcon);
            }
#endif
            fs::remove_all(projectPath, error);
            runtimeConsole.Unload();
            CloseWindow();
            return 1;
        }

        CSceneRenderer renderer;
        renderer.SetTaskPool(taskPool);
        renderer.Initialize(preferences.m_ShadowMapSize, preferences.m_ShadowsEnabled, preferences.m_ShadowBias,
                            preferences.m_ShadowFilterQuality, shaderPath);
        runtimeConsole.SetStatsSource(
            [&renderer, &scene]()
            {
                const SRenderBatchStats batchStats = renderer.GetLastBatchStats();
                SRuntimeConsoleStats stats;
                stats.m_DrawCalls = batchStats.m_DrawCalls;
                stats.m_Triangles = batchStats.m_TriangleCount;
                stats.m_Entities = static_cast<int>(scene.m_vEntities.size());
#ifdef _WIN32
                PROCESS_MEMORY_COUNTERS counters{};
                counters.cb = sizeof(counters);
                if (K32GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters)))
                {
                    stats.m_MemoryMb = static_cast<float>(counters.WorkingSetSize) / (1024.0f * 1024.0f);
                }
#endif
                return stats;
            });
        Camera3D camera{};
        camera.position = { 0.0f, 2.0f, 6.0f };
        camera.target = { 0.0f, 0.0f, 0.0f };
        camera.up = { 0.0f, 1.0f, 0.0f };
        camera.fovy = 45.0f;
        camera.projection = CAMERA_PERSPECTIVE;

        const std::string gameName = executablePath.stem().string();
        const std::string libExt =
#if defined(_WIN32)
            ".dll";
#elif defined(__APPLE__)
            ".dylib";
#else
            ".so";
#endif

        const std::vector<std::string> vScriptNames = { gameName + libExt, "lib" + gameName + libExt,
                                                        "GameScripts" + libExt, "libGameScripts" + libExt,
                                                        "GameName" + libExt };

        std::vector<fs::path> vDllCandidates;
        for (const auto& name : vScriptNames)
        {
            vDllCandidates.push_back(executablePath.parent_path() / name);
        }
#if !defined(_WIN32)
        vDllCandidates.push_back(executablePath.parent_path() / (gameName + ".so"));
        vDllCandidates.push_back(executablePath.parent_path() / ("lib" + gameName + ".so"));
        vDllCandidates.push_back(executablePath.parent_path() / "GameScripts.so");
        vDllCandidates.push_back(executablePath.parent_path() / "libGameScripts.so");
        vDllCandidates.push_back(executablePath.parent_path() / (gameName + ".dylib"));
        vDllCandidates.push_back(executablePath.parent_path() / ("lib" + gameName + ".dylib"));
        vDllCandidates.push_back(executablePath.parent_path() / "GameScripts.dylib");
        vDllCandidates.push_back(executablePath.parent_path() / "libGameScripts.dylib");
#endif

#if defined(__ANDROID__)
        vDllCandidates.insert(vDllCandidates.begin(),
                              quark::CAndroidPlatform::GetNativeLibraryDirectory() / "libGameScripts.so");
#endif

        fs::path foundDllPath;
        for (const auto& cand : vDllCandidates)
        {
            if (fs::is_regular_file(cand))
            {
                foundDllPath = cand;
                break;
            }
        }

        if (!foundDllPath.empty())
        {
            quark::script::CScriptEngine::Get().LoadScriptDll(foundDllPath.string());
        }

        quark::script::CScriptEngine::Get().SetPhysicsSettings(physicsGravity, physicsFixedTimestep);
        quark::script::CScriptEngine::Get().SetPhysicsLayers(physicsLayers);
        SProjectBuildSettings runtimeInputSettings;
        if (CProjectService::LoadBuildSettings(projectPath.string(), runtimeInputSettings))
        {
            quark::script::CScriptEngine::Get().SetInputActions(runtimeInputSettings.m_vInputActions);
            quark::script::CScriptEngine::Get().SetPhysicsLayers(runtimeInputSettings.m_PhysicsLayers);
            CProjectService::ApplyAssetSettings(runtimeInputSettings.m_Mode, runtimeInputSettings.m_SortingLayers);
        }
        else
        {
            CInputMap packagedInputMap;
            if (packagedInputMap.LoadFromFile((settingsPath / "settings.json").string()))
            {
                quark::script::CScriptEngine::Get().SetInputActions(packagedInputMap.GetActions());
            }
        }
        quark::script::CScriptEngine::Get().SetRuntimeHost(true, gameName);
        quark::script::CScriptEngine::Get().SetImGuiEnabled(imguiEnabled);
        quark::script::CScriptEngine::Get().SetDisplaySettings(
            preferences.m_LimitFps ? preferences.ResolveTargetFps() : 0, preferences.m_VsyncEnabled);
        quark::script::CScriptEngine::Get().StartPlay(
            scene, projectPath.string(), nullptr, startScenePath.string(),
            [&assets, &lights](CScene& loadedScene)
            {
                quark::CSceneRuntime::ResetSceneLightRuntime(loadedScene, lights);
                quark::script::CScriptEngine::Get().SetCursorLocked(
                    !quark::ui::CCanvasSystem::HasActiveUi(loadedScene));
            },
            [&assets](CEntity& entity)
            {
                quark::CSceneRuntime::RestoreEntityModel(entity, assets);
            });
        quark::script::CScriptEngine::Get().LoadRuntimeInputBindings();
        quark::script::CScriptEngine::Get().SetCursorLocked(!quark::ui::CCanvasSystem::HasActiveUi(scene));

        RenderTexture2D runtimeTarget{};
        RenderTexture2D postTarget{};
        quark::CPostProcessRenderer postProcess;
        postProcess.Initialize(shaderPath);
        quark::CLight2DRenderer::Get().Initialize(shaderPath);
        quark::CPixelPerfectRenderer pixelPerfectRenderer;

        while (!WindowShouldClose())
        {
            if (consoleEnabled && consoleKey > 0 && IsKeyPressed(static_cast<KeyboardKey>(consoleKey)))
            {
                runtimeConsole.Toggle();
                if (runtimeConsole.IsOpen())
                {
                    quark::script::CScriptEngine::Get().SetCursorLocked(false);
                }
            }
            runtimeConsole.Update();
            const bool hasSceneUi = quark::ui::CCanvasSystem::HasActiveUi(scene);
            if (IsKeyPressed(KEY_ESCAPE) && quark::script::CScriptEngine::Get().IsCursorLocked())
            {
                quark::script::CScriptEngine::Get().SetCursorLocked(false);
            }
            else if (!runtimeConsole.IsOpen() && !hasSceneUi &&
                     !quark::script::CScriptEngine::Get().IsImGuiCapturingMouse() &&
                     !quark::script::CScriptEngine::Get().IsCursorLocked() && IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
            {
                quark::script::CScriptEngine::Get().SetCursorLocked(true);
            }

            const float deltaTime = static_cast<float>(GetFrameTime());
            quark::script::CScriptEngine::Get().SetActiveViewportRect(
                { 0.0f, 0.0f },
                { static_cast<float>(std::max(1, GetScreenWidth())),
                  static_cast<float>(std::max(1, GetScreenHeight())) });
            quark::script::SScriptImGuiFrame imguiFrame;
            imguiFrame.m_DisplaySize = { static_cast<float>(std::max(1, GetScreenWidth())),
                                         static_cast<float>(std::max(1, GetScreenHeight())) };
            imguiFrame.m_MousePosition = GetMousePosition();
            imguiFrame.m_InputEnabled =
                !runtimeConsole.IsOpen() && IsWindowFocused() && !quark::script::CScriptEngine::Get().IsCursorLocked();
            imguiFrame.m_Standalone = true;
            quark::script::CScriptEngine::Get().BeginImGuiFrame(imguiFrame);
            if (!runtimeConsole.IsOpen())
            {
                quark::script::CScriptEngine::Get().UpdatePlay(scene, deltaTime);
            }
            if (quark::script::CScriptEngine::Get().ConsumeQuitRequested())
            {
                RequestWindowClose();
            }

            SCameraRenderState cameraState;
            const bool hasCamera = FindSceneCamera(scene, camera, &cameraState);
            const SCameraBackground& cameraBackground = cameraState.m_Background;
            renderer.PrepareFrameCache(scene);
            BeginDrawing();
            renderer.Update(scene, lights, preferences.m_ShadowsEnabled, preferences.m_ShadowBias,
                            preferences.m_ShadowFilterQuality);
            quark::ui::CCanvasSystem::Get().UpdateCanvasTextures(scene);

            const int windowWidth = std::max(1, GetScreenWidth());
            const int windowHeight = std::max(1, GetScreenHeight());
            const CPixelPerfectCameraComponent* pPixelPerfect = quark::CPixelPerfectRenderer::FindActiveCamera(scene);
            const SPixelPerfectFrame pixelFrame =
                pPixelPerfect ? pPixelPerfect->ComputeFrame(windowWidth, windowHeight) : SPixelPerfectFrame{};
            if (hasCamera && pPixelPerfect)
            {
                camera = pPixelPerfect->FitCamera(camera, pixelFrame);
            }
            const bool pixelPerfectActive = pPixelPerfect != nullptr;
            const int screenWidth = pixelPerfectActive ? pixelFrame.m_TargetWidth : windowWidth;
            const int screenHeight = pixelPerfectActive ? pixelFrame.m_TargetHeight : windowHeight;
            const float runtimeAspect = static_cast<float>(screenWidth) / static_cast<float>(screenHeight);
            const Color clearColor = cameraBackground.m_SolidColor
                ? cameraBackground.m_Color
                : Color{ static_cast<unsigned char>(preferences.m_BackgroundRed),
                         static_cast<unsigned char>(preferences.m_BackgroundGreen),
                         static_cast<unsigned char>(preferences.m_BackgroundBlue), 255 };
            const bool skyboxPreference = preferences.m_SkyboxEnabled;
            preferences.m_SkyboxEnabled = skyboxPreference && !cameraBackground.m_SolidColor;
            const bool useSceneTarget =
                (preferences.m_BloomStrength > 0.001f || cameraState.m_PostProcess.HasEffects()) &&
                quark::CPostProcessRenderer::EnsureTarget(runtimeTarget, screenWidth, screenHeight);
            renderer.SetToneMapping(cameraState.m_PostProcess.GetToneMapping());

            renderer.UpdateDirectionalShadows(scene, camera, runtimeAspect, quark::EShadowView::GAME);
            if (hasCamera)
            {
                quark::CLight2DRenderer::Get().Prepare(scene, camera, quark::ALL_LIGHT_2D_LAYERS, screenWidth,
                                                       screenHeight, quark::ELight2DView::GAME);
            }
            if (useSceneTarget)
            {
                BeginTextureMode(runtimeTarget);
                ClearBackground(clearColor);
                BeginMode3D(camera);
                renderer.RenderSceneMeshes(scene, camera, runtimeAspect, &preferences, false);
                quark::ui::CCanvasSystem::Get().RenderWorldSpaceCanvases(scene, camera);
                quark::script::CScriptEngine::Get().RenderDebugDraw();
                EndMode3D();
                quark::script::CScriptEngine::Get().RenderDebugTexts(camera, screenWidth, screenHeight);
                EndTextureMode();

                renderer.ApplyBloom(runtimeTarget, &preferences);
                postProcess.Apply(runtimeTarget, postTarget, cameraState.m_PostProcess);

                if (pixelPerfectActive)
                {
                    pixelPerfectRenderer.BeginFrame(pixelFrame);
                }
                ClearBackground(BLACK);
                quark::CPostProcessRenderer::DrawTarget(runtimeTarget, screenWidth, screenHeight);
            }
            else
            {
                if (pixelPerfectActive)
                {
                    pixelPerfectRenderer.BeginFrame(pixelFrame);
                }
                ClearBackground(clearColor);
                BeginMode3D(camera);
                renderer.RenderSceneMeshes(scene, camera, runtimeAspect, &preferences, false);
                quark::ui::CCanvasSystem::Get().RenderWorldSpaceCanvases(scene, camera);
                quark::script::CScriptEngine::Get().RenderDebugDraw();
                EndMode3D();
                quark::script::CScriptEngine::Get().RenderDebugTexts(camera, screenWidth, screenHeight);
            }

            preferences.m_SkyboxEnabled = skyboxPreference;

            if (pixelPerfectActive)
            {
                pixelPerfectRenderer.EndFrame(pixelFrame);
            }
            const Vec2 mousePosition = GetMousePosition();
            {
                const quark::ui::SUiViewport windowViewport(
                    { 0.0f, 0.0f }, { static_cast<float>(windowWidth), static_cast<float>(windowHeight) });
                quark::ui::CCanvasSystem::Get().PrepareScreenSpaceCanvases(scene, windowViewport,
                                                                           EUiCanvasViewport::RUNTIME);
                quark::ui::CCanvasSystem::Get().RenderScreenSpaceCanvases(scene, windowViewport, mousePosition, true,
                                                                          camera, EUiCanvasViewport::RUNTIME);
                const quark::ui::SUiViewport worldViewport = pixelPerfectActive
                    ? quark::CPixelPerfectRenderer::MakeUiViewport(pixelFrame, windowViewport)
                    : windowViewport;
                quark::ui::CCanvasSystem::Get().SetKeyboardEnabled(!runtimeConsole.IsOpen());
                quark::ui::CCanvasSystem::Get().UpdateInteraction(scene, windowViewport, camera, true, &worldViewport);
                quark::script::CScriptEngine::Get().RenderImGui();
                if (runtimeConsole.IsOpen())
                {
                    runtimeConsole.Draw();
                }
            }
            EndDrawing();
        }

        quark::script::CScriptEngine::Get().StopPlay(scene);
        runtimeConsole.Unload();

        quark::CPostProcessRenderer::UnloadTarget(runtimeTarget);
        quark::CPostProcessRenderer::UnloadTarget(postTarget);
        postProcess.Unload();
        quark::CLight2DRenderer::Get().Unload();
        pixelPerfectRenderer.Unload();
        renderer.Unload();
        scene.ReleaseResources();
        quark::CAudioSystem::Get().Shutdown();
        quark::CParticleSystem::Get().Shutdown();
        quark::CSpriteSystem::Get().Shutdown();
        assets.Unload();
        textMesh.Unload();
        quark::ui::CUiFontCache::Get().Unload();
        CloseWindow();
#ifdef _WIN32
        if (pGameIcon != nullptr)
        {
            DestroyIcon(pGameIcon);
        }
#endif
        fs::remove_all(projectPath, error);
        return 0;
    }
} // extern "C"
