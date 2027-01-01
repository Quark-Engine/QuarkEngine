#ifndef __EDITOR_EDITOR_ANDROID_SETTINGS_H__
#define __EDITOR_EDITOR_ANDROID_SETTINGS_H__

#include "editor/android_installer.h"
#include "editor/android_toolchain.h"

#include <string>
#include <vector>

struct SProjectBuildSettings;

class CEditorAndroidSettings
{
public:
    void RefreshToolchain(const SProjectBuildSettings& settings, const std::string& projectPath);
    void DrawToolsStatus(const SProjectBuildSettings& settings, const std::string& projectPath);
    void DrawPlayerSettings(SProjectBuildSettings& settings, const std::string& projectPath, std::string& errorMessage);

private:
    void ApplyPasswords() const;
    void DrawInstallStatus();
    void DrawInstaller(const SProjectBuildSettings& settings, const std::string& projectPath);

    CAndroidInstaller m_Installer;
    SAndroidToolchain m_Toolchain;
    bool m_CanInstall = false;
    bool m_OpenInstaller = false;
    bool m_LicenseAccepted = false;
    std::vector<std::string> m_vMissingTools;
    std::string m_SdkDirectory;
    bool m_ToolchainChecked = false;
    std::string m_KeystorePassword;
    std::string m_KeyPassword;
};

#endif // __EDITOR_EDITOR_ANDROID_SETTINGS_H__
