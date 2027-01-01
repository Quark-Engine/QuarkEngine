#ifndef __PROJECT_H__
#define __PROJECT_H__

#include <string>
#include <vector>
#include "scene.h"
#include "assets/asset_library.h"
#include "engine/physics_layers.h"
#include "engine/sorting_layers.h"
#include "engine/component_factory_registry.h"
#include "input_map.h"
#include "lighting.h"

enum class EProjectBuildProfile
{
    DEBUG,
    RELEASE
};

enum class EProjectMode
{
    MODE_3D,
    MODE_2D
};

enum class EBuildPlatform
{
    PLATFORM_DESKTOP,
    PLATFORM_ANDROID
};

enum class EAndroidOrientation
{
    LANDSCAPE,
    PORTRAIT,
    AUTO
};

struct SProjectBuildSettings
{
    EProjectMode m_Mode = EProjectMode::MODE_3D;
    std::string m_StartScene = "scene.json";
    std::string m_IconPath;
    EProjectBuildProfile m_Profile = EProjectBuildProfile::RELEASE;
    std::string m_ProductName;
    std::string m_CompanyName = "DefaultCompany";
    std::string m_Version = "1.0.0";
    int m_WindowWidth = 1280;
    int m_WindowHeight = 720;
    bool m_Fullscreen = false;
    bool m_ResizableWindow = true;
    Vec3 m_Gravity = { 0.0f, -9.81f, 0.0f };
    float m_FixedTimestep = 0.02f;
    quark::physics::SPhysicsLayerSettings m_PhysicsLayers;
    quark::SSortingLayerSettings m_SortingLayers;
    bool m_SkyboxEnabled = true;
    bool m_ToneMappingEnabled = true;
    float m_Exposure = 1.05f;
    float m_BloomStrength = 0.25f;
    bool m_ShadowsEnabled = true;
    float m_ShadowBias = 0.005f;
    int m_ShadowFilterQuality = 2;
    bool m_VsyncEnabled = false;
    int m_RendererBackend = 0;
    bool m_ConsoleEnabled = true;
    int m_ConsoleKey = KEY_GRAVE;
    bool m_BuiltinCommandsEnabled = true;
    bool m_ImGuiEnabled = true;
    std::vector<SInputAction> m_vInputActions = CInputMap::CreateDefaultActions();
    EBuildPlatform m_Platform = EBuildPlatform::PLATFORM_DESKTOP;
    std::string m_AndroidPackage;
    EAndroidOrientation m_AndroidOrientation = EAndroidOrientation::LANDSCAPE;
    std::string m_AndroidIconPath;
    int m_AndroidVersionCode = 1;
    bool m_AndroidArm64 = true;
    bool m_AndroidX86_64 = true;
    bool m_AndroidAppBundle = false;
    std::string m_AndroidKeystorePath;
    std::string m_AndroidKeyAlias;
};

class CProjectService
{
public:
    static std::string ResolveRoot(const std::string& path);
    static std::string GetVersion(const std::string& path);
    static bool IsValid(const std::string& path);
    static bool IsValidName(const std::string& name);
    static std::string GetActiveScenePath(const std::string& projectPath);
    static std::vector<std::string> GetSceneFiles(const std::string& projectPath);
    static bool LoadBuildSettings(const std::string& projectPath, SProjectBuildSettings& settings);
    static bool SaveBuildSettings(const std::string& projectPath, const SProjectBuildSettings& settings);
    static const char* GetModeName(EProjectMode mode);
    static std::string GetAndroidPackage(const SProjectBuildSettings& settings);
    static std::string GetAndroidOutputExtension(const SProjectBuildSettings& settings);
    static const char* GetAndroidOrientationName(EAndroidOrientation orientation);
    static bool IsValidAndroidPackage(const std::string& package);
    static EProjectMode ParseMode(const std::string& name);
    static void ApplyAssetSettings(EProjectMode mode, const quark::SSortingLayerSettings& sortingLayers);
    static void ApplyModeDefaults(EProjectMode mode, SProjectBuildSettings& settings);
    static bool CreateNew(const std::string& folderPath, CScene& scene, EProjectMode mode = EProjectMode::MODE_3D,
                          bool overwrite = false);
    static bool CreateFromTemplate(const std::string& folderPath, const std::string& contentPath, EProjectMode mode);
    static bool CreateEmptySceneFile(const std::string& sceneFilePath, EProjectMode mode = EProjectMode::MODE_3D);
    static void Save(const std::string& folderPath, const CScene& scene);
    static bool SaveSceneDocument(const std::string& sceneFilePath, const CScene& scene);
    static void SaveScene(const std::string& sceneFilePath, const CScene& scene);
    static bool LoadSceneFile(const std::string& projectPath, const std::string& sceneFilePath, CScene& scene,
                              CAssetLibrary& assets, CLightRegistry& lights,
                              const CComponentFactoryRegistry& factories);
    static bool Load(const std::string& folderPath, CScene& scene, CAssetLibrary& assets, CLightRegistry& lights,
                     const CComponentFactoryRegistry& factories);
};

#endif // __PROJECT_H__
