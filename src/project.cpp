#include "project.h"
#include "component.h"
#include "entity.h"
#include "lighting.h"
#include "version.h"
#include "assets/texture_metadata_store.h"
#include "engine/json_fields.h"
#include "engine/scene_document.h"
#include "engine/scene_files.h"
#include "engine/scene_runtime.h"
#include "QuarkCore/QuarkCore.hpp"
#include "nlohmann/json.hpp"
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string_view>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;
using Json = nlohmann::json;

namespace
{
    const char* QUARK_PROJECT_EXTENSION = ".quarkproj";

    fs::path ProjectManifestPathForRoot(const fs::path& rootPath)
    {
        const std::string rootName = rootPath.filename().string();
        const std::string manifestName =
            (rootName.empty() ? std::string("project") : rootName) + QUARK_PROJECT_EXTENSION;
        return rootPath / manifestName;
    }

    fs::path FindProjectManifest(const fs::path& rootPath)
    {
        std::error_code error;
        const fs::path preferredManifest = ProjectManifestPathForRoot(rootPath);
        if (fs::is_regular_file(preferredManifest, error))
        {
            return preferredManifest;
        }

        const fs::directory_iterator end;
        for (fs::directory_iterator it(rootPath, error); !error && it != end; it.increment(error))
        {
            std::error_code entryError;
            if (it->path().extension() == QUARK_PROJECT_EXTENSION && it->is_regular_file(entryError))
            {
                return it->path();
            }
        }
        return {};
    }

    Json ReadManifestFile(const fs::path& manifestPath)
    {
        std::ifstream file(manifestPath);
        if (!file.is_open())
        {
            return Json::object();
        }
        Json manifest = Json::parse(file, nullptr, false);
        return manifest.is_object() ? manifest : Json::object();
    }

    Json ReadProjectManifest(const fs::path& rootPath)
    {
        const fs::path manifestPath = FindProjectManifest(rootPath);
        return manifestPath.empty() ? Json::object() : ReadManifestFile(manifestPath);
    }

    fs::path ResolveProjectRootPath(const fs::path& inputPath)
    {
        std::error_code error;
        const fs::path path = inputPath.empty() ? fs::path() : fs::absolute(inputPath, error);
        return fs::is_regular_file(path, error) ? path.parent_path() : path;
    }

    CEntity MakeLight(int entityId)
    {
        CEntity light;
        light.m_Id = entityId;
        light.m_Name = "Directional Light";
        light.GetComponents()->RemoveComponent(1);
        light.GetTransformComponent()->m_Position = { -3.0f, 4.0f, 2.0f };
        light.GetTransformComponent()->m_Rotation = { -50.0f, -30.0f, 0.0f };
        auto pLight = std::make_shared<CLightComponent>();
        pLight->m_Light.m_Light.type = LIGHT_TYPE_DIRECTIONAL;
        light.GetComponents()->AddComponent(pLight);
        return light;
    }

    CEntity MakeCamera(int entityId, EProjectMode mode)
    {
        CEntity camera;
        camera.m_Id = entityId;
        camera.m_Name = "Camera";
        camera.GetComponents()->RemoveComponent(1);
        auto pCamera = std::make_shared<CCameraComponent>();
        if (mode == EProjectMode::MODE_2D)
        {
            camera.GetTransformComponent()->m_Position = { 0.0f, 0.0f, 10.0f };
            pCamera->m_Projection = ECameraProjection::ORTHOGRAPHIC;
            pCamera->m_ClearFlags = ECameraClearFlags::SOLID_COLOR;
        }
        else
        {
            camera.GetTransformComponent()->m_Position = { 0.0f, 1.5f, 6.0f };
            camera.GetTransformComponent()->m_Rotation = { -12.0f, 0.0f, 0.0f };
        }
        camera.GetComponents()->AddComponent(std::move(pCamera));
        return camera;
    }

    bool WriteProjectManifest(const fs::path& rootPath, const std::string& sceneFile = "scene.json")
    {
        std::error_code error;
        fs::create_directories(rootPath, error);

        Json manifest = ReadProjectManifest(rootPath);
        manifest["format"] = "quark-project";
        manifest["version"] = QUARK_ENGINE_VERSION;
        manifest["name"] = rootPath.filename().string();
        manifest["scene"] = sceneFile;
        manifest["resources"] = "resources";

        std::ofstream manifestFile(ProjectManifestPathForRoot(rootPath));
        manifestFile << manifest.dump(4);
        return static_cast<bool>(manifestFile);
    }

    fs::path ResolveSceneJsonPath(const fs::path& inputPath)
    {
        const fs::path rootPath = ResolveProjectRootPath(inputPath);
        if (rootPath.empty())
        {
            return {};
        }

        std::error_code error;
        const bool isFile = fs::is_regular_file(inputPath, error);
        if (isFile && inputPath.extension() == ".json")
        {
            return fs::absolute(inputPath, error);
        }

        std::string sceneFile;
        if (isFile && inputPath.extension() == QUARK_PROJECT_EXTENSION)
        {
            quark::json_fields::Read(ReadManifestFile(inputPath), "scene", sceneFile);
        }
        if (sceneFile.empty())
        {
            quark::json_fields::Read(ReadProjectManifest(rootPath), "scene", sceneFile);
        }
        return rootPath / (sceneFile.empty() ? "scene.json" : sceneFile);
    }

    void ClampBuildSettings(SProjectBuildSettings& settings)
    {
        settings.m_WindowWidth = std::clamp(settings.m_WindowWidth, 320, 7680);
        settings.m_WindowHeight = std::clamp(settings.m_WindowHeight, 240, 4320);
        settings.m_FixedTimestep = std::clamp(settings.m_FixedTimestep, 0.002f, 0.1f);
        settings.m_Exposure = std::clamp(settings.m_Exposure, 0.2f, 3.0f);
        settings.m_BloomStrength = std::clamp(settings.m_BloomStrength, 0.0f, 1.5f);
        settings.m_ShadowBias = std::clamp(settings.m_ShadowBias, 0.0001f, 0.05f);
        settings.m_ShadowFilterQuality = std::clamp(settings.m_ShadowFilterQuality, 0, 2);
        settings.m_RendererBackend = std::clamp(settings.m_RendererBackend, 0, 4);
        settings.m_AndroidVersionCode = std::clamp(settings.m_AndroidVersionCode, 1, 2100000000);
    }

    EAndroidOrientation ParseOrientation(const std::string& name)
    {
        if (name == "Portrait")
        {
            return EAndroidOrientation::PORTRAIT;
        }
        if (name == "Auto")
        {
            return EAndroidOrientation::AUTO;
        }
        return EAndroidOrientation::LANDSCAPE;
    }

    std::string MakePackageSegment(const std::string& text)
    {
        std::string segment;
        for (const char character : text)
        {
            const unsigned char value = static_cast<unsigned char>(character);
            if (std::isalnum(value) != 0)
            {
                segment += static_cast<char>(std::tolower(value));
            }
        }
        if (segment.empty() || std::isdigit(static_cast<unsigned char>(segment.front())) != 0)
        {
            segment.insert(segment.begin(), 'q');
        }
        return segment;
    }

    const char* GetBindingTypeName(EInputBindingType type)
    {
        switch (type)
        {
            case EInputBindingType::MOUSE_BUTTON:
                return "mouse";
            case EInputBindingType::GAMEPAD_BUTTON:
                return "gamepad";
            default:
                return "key";
        }
    }

    EInputBindingType ParseBindingType(const std::string& name)
    {
        if (name == "mouse")
        {
            return EInputBindingType::MOUSE_BUTTON;
        }
        return name == "gamepad" ? EInputBindingType::GAMEPAD_BUTTON : EInputBindingType::KEY;
    }

    std::vector<SInputAction> ReadInputActions(const Json& actions)
    {
        using namespace quark::json_fields;
        std::vector<SInputAction> vActions;
        for (const Json& actionJson : actions)
        {
            if (!actionJson.is_object() || !actionJson.contains("name") || !actionJson["name"].is_string())
            {
                continue;
            }
            SInputAction action;
            Read(actionJson, "name", action.m_Name);
            for (const Json& bindingJson : actionJson.value("bindings", Json::array()))
            {
                if (!bindingJson.is_object() || !bindingJson.contains("code") ||
                    !bindingJson["code"].is_number_integer())
                {
                    continue;
                }
                SInputBinding binding;
                std::string typeName;
                Read(bindingJson, "type", typeName);
                binding.m_Type = ParseBindingType(typeName);
                Read(bindingJson, "code", binding.m_Code);
                Read(bindingJson, "gamepad", binding.m_GamepadIndex);
                action.m_vBindings.push_back(binding);
            }
            vActions.push_back(std::move(action));
        }
        return vActions;
    }

    Json WriteInputActions(const std::vector<SInputAction>& vActions)
    {
        Json actions = Json::array();
        for (const SInputAction& action : vActions)
        {
            Json bindings = Json::array();
            for (const SInputBinding& binding : action.m_vBindings)
            {
                bindings.push_back({ { "type", GetBindingTypeName(binding.m_Type) },
                                     { "code", binding.m_Code },
                                     { "gamepad", binding.m_GamepadIndex } });
            }
            actions.push_back({ { "name", action.m_Name }, { "bindings", std::move(bindings) } });
        }
        return actions;
    }

    bool IsProjectFile(const fs::path& rootPath, const std::string& file)
    {
        const fs::path path(file);
        const bool isInside = !path.is_absolute() && !path.has_root_name() &&
            std::none_of(path.begin(), path.end(),
                         [](const fs::path& component)
                         {
                             return component == ".." || component == ".";
                         });
        std::error_code error;
        return isInside && fs::is_regular_file(rootPath / path, error);
    }

    std::string FindStartScene(const std::vector<std::string>& vSceneFiles, const std::string& preferred)
    {
        for (const std::string& scene : { preferred, std::string("scene.json") })
        {
            if (std::find(vSceneFiles.begin(), vSceneFiles.end(), scene) != vSceneFiles.end())
            {
                return scene;
            }
        }
        return vSceneFiles.empty() ? "scene.json" : vSceneFiles.front();
    }

    void CompleteEntities(CScene& scene)
    {
        for (CEntity& entity : scene.m_vEntities)
        {
            if (entity.HasUiComponent())
            {
                const bool isCanvas = entity.GetCanvasComponent() != nullptr;
                entity.GetComponents()->RemoveMeshAndMaterialForUi(isCanvas);
                continue;
            }
            if (!entity.GetTransformComponent())
            {
                entity.GetComponents()->AddComponent(std::make_shared<CTransformComponent>());
            }
            if (entity.GetMeshComponent() && !entity.GetMaterialComponent())
            {
                entity.GetComponents()->AddComponent(std::make_shared<CMaterialComponent>());
            }
        }
    }
} // anonymous

std::string CProjectService::ResolveRoot(const std::string& path)
{
    return ResolveProjectRootPath(fs::path(path)).string();
}

bool CProjectService::IsValid(const std::string& path)
{
    std::error_code error;
    const fs::path scenePath = ResolveSceneJsonPath(fs::path(path));
    return !scenePath.empty() && fs::exists(scenePath, error);
}

bool CProjectService::IsValidName(const std::string& name)
{
    constexpr std::string_view FORBIDDEN = "<>:\"/\\|?*";
    if (name.empty() || name.front() == ' ' || name.back() == ' ' || name.back() == '.')
    {
        return false;
    }
    const bool hasForbidden =
        std::any_of(name.begin(), name.end(),
                    [FORBIDDEN](char c)
                    {
                        return static_cast<unsigned char>(c) < ' ' || FORBIDDEN.find(c) != std::string_view::npos;
                    });
    if (hasForbidden)
    {
        return false;
    }

    std::string device = name.substr(0, name.find('.'));
    std::transform(device.begin(), device.end(), device.begin(),
                   [](unsigned char c)
                   {
                       return static_cast<char>(std::toupper(c));
                   });
    const bool isPort =
        device.size() == 4 && (device.starts_with("COM") || device.starts_with("LPT")) && std::isdigit(device[3]);
    return !isPort && device != "CON" && device != "PRN" && device != "AUX" && device != "NUL";
}

std::string CProjectService::GetActiveScenePath(const std::string& projectPath)
{
    const fs::path rootPath = ResolveProjectRootPath(fs::path(projectPath));
    if (rootPath.empty())
    {
        return {};
    }
    return ResolveSceneJsonPath(rootPath).string();
}

std::vector<std::string> CProjectService::GetSceneFiles(const std::string& projectPath)
{
    const fs::path rootPath = ResolveProjectRootPath(fs::path(projectPath));
    if (rootPath.empty())
    {
        return {};
    }
    std::error_code error;
    return quark::CSceneFiles::Find(rootPath, quark::ESceneSearch::PROJECT, error);
}

bool CProjectService::LoadBuildSettings(const std::string& projectPath, SProjectBuildSettings& settings)
{
    using namespace quark::json_fields;
    const fs::path rootPath = ResolveProjectRootPath(fs::path(projectPath));
    if (rootPath.empty())
    {
        return false;
    }

    const Json manifest = ReadProjectManifest(rootPath);
    settings = {};
    settings.m_StartScene = ResolveSceneJsonPath(rootPath).lexically_relative(rootPath).generic_string();
    Read(manifest, "build_start_scene", settings.m_StartScene);
    settings.m_StartScene = FindStartScene(GetSceneFiles(rootPath.string()), settings.m_StartScene);
    Read(manifest, "build_icon", settings.m_IconPath);
    std::string profile;
    Read(manifest, "build_profile", profile);
    settings.m_Profile = profile == "Debug" ? EProjectBuildProfile::DEBUG : EProjectBuildProfile::RELEASE;
    Read(manifest, "product_name", settings.m_ProductName);
    if (settings.m_ProductName.empty())
    {
        settings.m_ProductName = rootPath.filename().string();
    }
    Read(manifest, "company_name", settings.m_CompanyName);
    Read(manifest, "product_version", settings.m_Version);
    Read(manifest, "window_width", settings.m_WindowWidth);
    Read(manifest, "window_height", settings.m_WindowHeight);
    Read(manifest, "fullscreen", settings.m_Fullscreen);
    Read(manifest, "resizable_window", settings.m_ResizableWindow);
    Read(manifest, "physics_gravity", settings.m_Gravity);
    Read(manifest, "physics_fixed_timestep", settings.m_FixedTimestep);
    if (const auto it = manifest.find("physics_layers"); it != manifest.end() && it->is_object())
    {
        settings.m_PhysicsLayers.FromJson(*it);
    }
    std::string modeName;
    Read(manifest, "project_mode", modeName);
    settings.m_Mode = ParseMode(modeName);
    settings.m_SortingLayers.FromJson(manifest.value("sorting_layers", Json::array()));
    Read(manifest, "graphics_skybox_enabled", settings.m_SkyboxEnabled);
    Read(manifest, "graphics_tone_mapping_enabled", settings.m_ToneMappingEnabled);
    Read(manifest, "graphics_exposure", settings.m_Exposure);
    Read(manifest, "graphics_bloom_strength", settings.m_BloomStrength);
    Read(manifest, "graphics_shadows_enabled", settings.m_ShadowsEnabled);
    Read(manifest, "graphics_shadow_bias", settings.m_ShadowBias);
    Read(manifest, "graphics_shadow_filter_quality", settings.m_ShadowFilterQuality);
    Read(manifest, "graphics_vsync_enabled", settings.m_VsyncEnabled);
    Read(manifest, "graphics_backend", settings.m_RendererBackend);
    Read(manifest, "runtime_console_enabled", settings.m_ConsoleEnabled);
    Read(manifest, "runtime_console_key", settings.m_ConsoleKey);
    Read(manifest, "runtime_console_builtin_commands", settings.m_BuiltinCommandsEnabled);
    Read(manifest, "runtime_imgui_enabled", settings.m_ImGuiEnabled);
    std::vector<SInputAction> vActions = ReadInputActions(manifest.value("input_actions", Json::array()));
    if (!vActions.empty())
    {
        settings.m_vInputActions = std::move(vActions);
    }
    std::string platformName;
    Read(manifest, "build_platform", platformName);
    settings.m_Platform =
        platformName == "Android" ? EBuildPlatform::PLATFORM_ANDROID : EBuildPlatform::PLATFORM_DESKTOP;
    Read(manifest, "android_package", settings.m_AndroidPackage);
    std::string orientationName;
    Read(manifest, "android_orientation", orientationName);
    settings.m_AndroidOrientation = ParseOrientation(orientationName);
    Read(manifest, "android_icon", settings.m_AndroidIconPath);
    Read(manifest, "android_version_code", settings.m_AndroidVersionCode);
    Read(manifest, "android_abi_arm64", settings.m_AndroidArm64);
    Read(manifest, "android_abi_x86_64", settings.m_AndroidX86_64);
    Read(manifest, "android_app_bundle", settings.m_AndroidAppBundle);
    Read(manifest, "android_keystore", settings.m_AndroidKeystorePath);
    Read(manifest, "android_key_alias", settings.m_AndroidKeyAlias);
    ClampBuildSettings(settings);
    return true;
}

bool CProjectService::SaveBuildSettings(const std::string& projectPath, const SProjectBuildSettings& settings)
{
    const fs::path rootPath = ResolveProjectRootPath(fs::path(projectPath));
    if (rootPath.empty())
    {
        return false;
    }

    const std::vector<std::string> vSceneFiles = GetSceneFiles(rootPath.string());
    if (std::find(vSceneFiles.begin(), vSceneFiles.end(), settings.m_StartScene) == vSceneFiles.end() ||
        (!settings.m_IconPath.empty() && !IsProjectFile(rootPath, settings.m_IconPath)) ||
        (!settings.m_AndroidIconPath.empty() && !IsProjectFile(rootPath, settings.m_AndroidIconPath)))
    {
        return false;
    }

    SProjectBuildSettings saved = settings;
    ClampBuildSettings(saved);
    const std::string projectName = rootPath.filename().string();
    Json manifest = ReadProjectManifest(rootPath);
    manifest["format"] = "quark-project";
    manifest["version"] = QUARK_ENGINE_VERSION;
    manifest["name"] = projectName;
    manifest["scene"] = ResolveSceneJsonPath(rootPath).lexically_relative(rootPath).generic_string();
    manifest["resources"] = "resources";
    manifest["build_start_scene"] = saved.m_StartScene;
    manifest["build_icon"] = saved.m_IconPath;
    manifest["build_profile"] = saved.m_Profile == EProjectBuildProfile::DEBUG ? "Debug" : "Release";
    manifest["product_name"] = saved.m_ProductName.empty() ? projectName : saved.m_ProductName;
    manifest["company_name"] = saved.m_CompanyName;
    manifest["product_version"] = saved.m_Version;
    manifest["window_width"] = saved.m_WindowWidth;
    manifest["window_height"] = saved.m_WindowHeight;
    manifest["fullscreen"] = saved.m_Fullscreen;
    manifest["resizable_window"] = saved.m_ResizableWindow;
    manifest["physics_gravity"] = { saved.m_Gravity.x, saved.m_Gravity.y, saved.m_Gravity.z };
    manifest["physics_fixed_timestep"] = saved.m_FixedTimestep;
    manifest["physics_layers"] = saved.m_PhysicsLayers.ToJson();
    manifest["project_mode"] = GetModeName(saved.m_Mode);
    manifest["sorting_layers"] = saved.m_SortingLayers.ToJson();
    manifest["graphics_skybox_enabled"] = saved.m_SkyboxEnabled;
    manifest["graphics_tone_mapping_enabled"] = saved.m_ToneMappingEnabled;
    manifest["graphics_exposure"] = saved.m_Exposure;
    manifest["graphics_bloom_strength"] = saved.m_BloomStrength;
    manifest["graphics_shadows_enabled"] = saved.m_ShadowsEnabled;
    manifest["graphics_shadow_bias"] = saved.m_ShadowBias;
    manifest["graphics_shadow_filter_quality"] = saved.m_ShadowFilterQuality;
    manifest["graphics_vsync_enabled"] = saved.m_VsyncEnabled;
    manifest["graphics_backend"] = saved.m_RendererBackend;
    manifest["runtime_console_enabled"] = saved.m_ConsoleEnabled;
    manifest["runtime_console_key"] = saved.m_ConsoleKey;
    manifest["runtime_console_builtin_commands"] = saved.m_BuiltinCommandsEnabled;
    manifest["runtime_imgui_enabled"] = saved.m_ImGuiEnabled;
    manifest["input_actions"] = WriteInputActions(saved.m_vInputActions);
    manifest["build_platform"] = saved.m_Platform == EBuildPlatform::PLATFORM_ANDROID ? "Android" : "Desktop";
    manifest["android_package"] = saved.m_AndroidPackage;
    manifest["android_orientation"] = GetAndroidOrientationName(saved.m_AndroidOrientation);
    manifest["android_icon"] = saved.m_AndroidIconPath;
    manifest["android_version_code"] = saved.m_AndroidVersionCode;
    manifest["android_abi_arm64"] = saved.m_AndroidArm64;
    manifest["android_abi_x86_64"] = saved.m_AndroidX86_64;
    manifest["android_app_bundle"] = saved.m_AndroidAppBundle;
    manifest["android_keystore"] = saved.m_AndroidKeystorePath;
    manifest["android_key_alias"] = saved.m_AndroidKeyAlias;

    std::ofstream manifestFile(ProjectManifestPathForRoot(rootPath), std::ios::trunc);
    manifestFile << manifest.dump(4);
    return static_cast<bool>(manifestFile);
}

std::string CProjectService::GetAndroidOutputExtension(const SProjectBuildSettings& settings)
{
    return settings.m_AndroidAppBundle ? ".aab" : ".apk";
}

std::string CProjectService::GetAndroidPackage(const SProjectBuildSettings& settings)
{
    if (!settings.m_AndroidPackage.empty())
    {
        return settings.m_AndroidPackage;
    }
    return "com." + MakePackageSegment(settings.m_CompanyName) + "." + MakePackageSegment(settings.m_ProductName);
}

const char* CProjectService::GetAndroidOrientationName(EAndroidOrientation orientation)
{
    switch (orientation)
    {
        case EAndroidOrientation::PORTRAIT:
            return "Portrait";
        case EAndroidOrientation::AUTO:
            return "Auto";
        default:
            return "Landscape";
    }
}

bool CProjectService::IsValidAndroidPackage(const std::string& package)
{
    int segmentCount = 0;
    size_t segmentStart = 0;
    while (segmentStart <= package.size())
    {
        const size_t segmentEnd = std::min(package.find('.', segmentStart), package.size());
        if (segmentEnd == segmentStart || std::isalpha(static_cast<unsigned char>(package[segmentStart])) == 0)
        {
            return false;
        }
        for (size_t i = segmentStart; i < segmentEnd; ++i)
        {
            const unsigned char value = static_cast<unsigned char>(package[i]);
            if (std::isalnum(value) == 0 && value != '_')
            {
                return false;
            }
        }
        ++segmentCount;
        segmentStart = segmentEnd + 1;
    }
    return segmentCount >= 2;
}

const char* CProjectService::GetModeName(EProjectMode mode)
{
    return mode == EProjectMode::MODE_2D ? "2D" : "3D";
}

EProjectMode CProjectService::ParseMode(const std::string& name)
{
    return name == "2D" ? EProjectMode::MODE_2D : EProjectMode::MODE_3D;
}

void CProjectService::ApplyAssetSettings(EProjectMode mode, const quark::SSortingLayerSettings& sortingLayers)
{
    CTextureMetadataStore::SetDefaultTextureType(mode == EProjectMode::MODE_2D
                                                     ? CTextureMetadataStore::TEXTURE_TYPE_SPRITE
                                                     : CTextureMetadataStore::TEXTURE_TYPE_SINGLE_CHANNEL);
    quark::CSortingLayers::Get().SetSettings(sortingLayers);
}

void CProjectService::ApplyModeDefaults(EProjectMode mode, SProjectBuildSettings& settings)
{
    const bool is2D = mode == EProjectMode::MODE_2D;
    const SProjectBuildSettings defaults;
    settings.m_Mode = mode;
    settings.m_SkyboxEnabled = !is2D;
    settings.m_ToneMappingEnabled = !is2D;
    settings.m_BloomStrength = is2D ? 0.0f : defaults.m_BloomStrength;
}

bool CProjectService::CreateNew(const std::string& folderPath, CScene& scene, EProjectMode mode, bool overwrite)
{
    std::error_code error;
    const fs::path rootPath = ResolveProjectRootPath(fs::path(folderPath));
    const fs::path scenePath = rootPath / "scene.json";
    if (rootPath.empty() || (!overwrite && fs::exists(scenePath, error)))
    {
        TraceLog(LogLevel::Error, "PROJECT",
                 TextFormat("Cannot create a project over an existing one: %s", folderPath.c_str()));
        return false;
    }
    fs::create_directories(rootPath / "resources", error);

    scene.ReleaseResources();
    scene.m_vEntities.clear();

    if (mode == EProjectMode::MODE_3D)
    {
        CEntity cube;
        cube.m_Id = 0;
        cube.m_Name = "Cube";
        cube.GetMeshComponent()->m_Type = OBJECT_CUBE;
        cube.GetMeshComponent()->m_AssetName = "Cube";
        cube.GetComponents()->AddComponent(std::make_shared<CMaterialComponent>());
        scene.m_vEntities.push_back(std::move(cube));
        scene.m_vEntities.push_back(MakeLight(1));
    }
    scene.m_vEntities.push_back(MakeCamera(static_cast<int>(scene.m_vEntities.size()), mode));
    scene.m_Selected = 0;
    scene.m_vSelectedEntities = { 0 };

    if (!SaveSceneDocument(scenePath.string(), scene) || !WriteProjectManifest(rootPath))
    {
        return false;
    }
    if (mode == EProjectMode::MODE_3D)
    {
        return true;
    }
    SProjectBuildSettings settings;
    if (!LoadBuildSettings(rootPath.string(), settings))
    {
        return false;
    }
    ApplyModeDefaults(mode, settings);
    return SaveBuildSettings(rootPath.string(), settings);
}

bool CProjectService::CreateFromTemplate(const std::string& folderPath, const std::string& contentPath,
                                         EProjectMode mode)
{
    const fs::path rootPath = ResolveProjectRootPath(fs::path(folderPath));
    std::error_code ec;
    fs::create_directories(rootPath / "resources", ec);
    fs::copy(contentPath, rootPath, fs::copy_options::recursive, ec);
    if (ec)
    {
        TraceLog(LogLevel::Error, "PROJECT", TextFormat("Failed to copy the template: %s", ec.message().c_str()));
        return false;
    }

    const fs::path templateManifest = FindProjectManifest(rootPath);
    const fs::path projectManifest = ProjectManifestPathForRoot(rootPath);
    if (!templateManifest.empty() && templateManifest != projectManifest)
    {
        fs::rename(templateManifest, projectManifest, ec);
        if (ec)
        {
            return false;
        }
    }
    const fs::path scenePath = ResolveSceneJsonPath(rootPath);
    if (!fs::is_regular_file(scenePath, ec) ||
        !WriteProjectManifest(rootPath, scenePath.lexically_relative(rootPath).generic_string()))
    {
        return false;
    }

    SProjectBuildSettings settings;
    if (!LoadBuildSettings(rootPath.string(), settings))
    {
        return false;
    }
    if (templateManifest.empty())
    {
        ApplyModeDefaults(mode, settings);
    }
    settings.m_ProductName = rootPath.filename().string();
    return SaveBuildSettings(rootPath.string(), settings);
}

bool CProjectService::CreateEmptySceneFile(const std::string& sceneFilePath, EProjectMode mode)
{
    if (sceneFilePath.empty())
    {
        return false;
    }

    const fs::path targetPath = fs::absolute(fs::path(sceneFilePath));
    std::error_code ec;
    if (!targetPath.parent_path().empty())
    {
        fs::create_directories(targetPath.parent_path(), ec);
    }

    CScene defaultScene;
    if (mode == EProjectMode::MODE_3D)
    {
        defaultScene.m_vEntities.push_back(MakeLight(0));
    }
    defaultScene.m_vEntities.push_back(MakeCamera(static_cast<int>(defaultScene.m_vEntities.size()), mode));
    defaultScene.m_Selected = -1;

    return SaveSceneDocument(targetPath.string(), defaultScene);
}

void CProjectService::Save(const std::string& folderPath, const CScene& scene)
{
    const fs::path rootPath = ResolveProjectRootPath(fs::path(folderPath));
    if (rootPath.empty())
    {
        return;
    }
    SaveScene((rootPath / "scene.json").string(), scene);
}

void CProjectService::SaveScene(const std::string& sceneFilePath, const CScene& scene)
{
    const fs::path scenePath = fs::absolute(fs::path(sceneFilePath));
    const fs::path rootPath = scenePath.parent_path();
    if (rootPath.empty())
    {
        TraceLog(LogLevel::Error, "PROJECT", "Failed to save scene: empty parent directory");
        return;
    }
    std::error_code error;
    fs::create_directories(rootPath / "resources", error);

    if (!SaveSceneDocument(scenePath.string(), scene))
    {
        return;
    }
    WriteProjectManifest(rootPath, scenePath.filename().string());
}

bool CProjectService::SaveSceneDocument(const std::string& sceneFilePath, const CScene& scene)
{
    const fs::path scenePath = fs::absolute(fs::path(sceneFilePath));
    const fs::path rootPath = scenePath.parent_path();
    if (rootPath.empty())
    {
        TraceLog(LogLevel::Error, "PROJECT", "Failed to save scene: empty parent directory");
        return false;
    }

    std::ofstream f(scenePath);
    if (!f.is_open())
    {
        TraceLog(LogLevel::Error, "PROJECT",
                 TextFormat("Failed to open scene file for writing: %s", sceneFilePath.c_str()));
        return false;
    }
    f << quark::CSceneDocument::Serialize(scene);
    f.close();
    if (!f)
    {
        TraceLog(LogLevel::Error, "PROJECT", TextFormat("Failed to write scene file: %s", sceneFilePath.c_str()));
        return false;
    }
    return true;
}

bool CProjectService::Load(const std::string& folderPath, CScene& scene, CAssetLibrary& assets, CLightRegistry& lights,
                           const CComponentFactoryRegistry& factories)
{
    TraceLog(LogLevel::Info, "PROJECT", TextFormat("Loading project: %s", folderPath.c_str()));
    const fs::path rootPath = ResolveProjectRootPath(fs::path(folderPath));
    const fs::path jsonPath = ResolveSceneJsonPath(fs::path(folderPath));
    std::error_code error;
    if (!fs::exists(jsonPath, error))
    {
        return false;
    }
    const Json manifest = ReadProjectManifest(rootPath);
    std::string projectName = rootPath.filename().string();
    std::string projectVersion = "unknown";
    quark::json_fields::Read(manifest, "name", projectName);
    quark::json_fields::Read(manifest, "version", projectVersion);

    TraceLog(LogLevel::Info, "PROJECT", "=== Loading project ===");
    TraceLog(LogLevel::Info, "PROJECT", TextFormat("  Name:    %s", projectName.c_str()));
    TraceLog(LogLevel::Info, "PROJECT", TextFormat("  Version: %s", projectVersion.c_str()));
    TraceLog(LogLevel::Info, "PROJECT", TextFormat("  Scene:   %s", jsonPath.string().c_str()));
    TraceLog(LogLevel::Info, "PROJECT", TextFormat("  Engine:  %s", QUARK_ENGINE_VERSION));
    TraceLog(LogLevel::Info, "PROJECT", TextFormat("  Root:    %s", rootPath.string().c_str()));
    TraceLog(LogLevel::Info, "PROJECT", "======================");

    scene.ReleaseResources();
    lights.Reset();
    assets.Refresh(rootPath.string(), &scene);

    std::ifstream f(jsonPath);
    std::stringstream document;
    document << f.rdbuf();
    if (!quark::CSceneDocument::Deserialize(document.str(), scene, factories))
    {
        TraceLog(LogLevel::Error, "PROJECT", TextFormat("Malformed scene file: %s", jsonPath.string().c_str()));
        return false;
    }

    CompleteEntities(scene);
    quark::CSceneRuntime::RestoreSceneEntityModels(scene, assets);
    quark::CSceneRuntime::ResetSceneLightRuntime(scene, lights);

    return true;
}

bool CProjectService::LoadSceneFile(const std::string& projectPath, const std::string& sceneFilePath, CScene& scene,
                                    CAssetLibrary& assets, CLightRegistry& lights,
                                    const CComponentFactoryRegistry& factories)
{
    const fs::path rootPath = ResolveProjectRootPath(fs::path(projectPath));
    const fs::path jsonPath = fs::path(sceneFilePath);
    std::error_code error;
    if (!fs::is_regular_file(jsonPath, error))
    {
        TraceLog(LogLevel::Error, "PROJECT", TextFormat("Scene file not found: %s", sceneFilePath.c_str()));
        return false;
    }

    std::ifstream file(jsonPath);
    if (!file.is_open())
    {
        TraceLog(LogLevel::Error, "PROJECT", TextFormat("Failed to open scene file: %s", sceneFilePath.c_str()));
        return false;
    }

    std::stringstream document;
    document << file.rdbuf();

    CScene loadedScene;
    loadedScene.m_pComponentRegistry = scene.m_pComponentRegistry;
    if (!quark::CSceneDocument::Deserialize(document.str(), loadedScene, factories))
    {
        TraceLog(LogLevel::Error, "PROJECT", TextFormat("Malformed scene file: %s", jsonPath.string().c_str()));
        return false;
    }

    scene.ReleaseResources();
    lights.Reset();
    scene.m_vEntities = std::move(loadedScene.m_vEntities);
    scene.m_Fog = loadedScene.m_Fog;
    scene.m_Selected = -1;
    scene.m_vSelectedEntities.clear();
    if (!rootPath.empty())
    {
        assets.Refresh(rootPath.string(), &scene);
    }

    CompleteEntities(scene);
    quark::CSceneRuntime::RestoreSceneEntityModels(scene, assets);
    quark::CSceneRuntime::ResetSceneLightRuntime(scene, lights);
    scene.BumpTransformRevision();

    TraceLog(LogLevel::Info, "PROJECT", TextFormat("Loaded scene: %s", jsonPath.string().c_str()));
    return true;
}

std::string CProjectService::GetVersion(const std::string& path)
{
    const Json manifest = ReadProjectManifest(ResolveProjectRootPath(fs::path(path)));
    const auto it = manifest.find("version");
    if (it == manifest.end())
    {
        return "";
    }
    return it->is_string() ? it->get<std::string>() : it->dump();
}
