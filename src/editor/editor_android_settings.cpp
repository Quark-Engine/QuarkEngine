#include "editor/editor_android_settings.h"

#include "editor/android_builder.h"
#include "editor/android_toolchain.h"
#include "editor/editor_desktop.h"
#include "imgui.h"
#include "language_manager.h"
#include "project.h"
#include "scripting/script_builder.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cfloat>
#include <cstdlib>
#include <filesystem>
#include <system_error>

#define lang CLanguageManager::Get()

namespace fs = std::filesystem;

namespace
{
    constexpr ImVec4 WARNING_COLOR = ImVec4(1.0f, 0.65f, 0.3f, 1.0f);
    constexpr ImVec4 READY_COLOR = ImVec4(0.45f, 0.85f, 0.45f, 1.0f);
    constexpr const char* INSTALLER_POPUP_ID = "android_installer";
    constexpr double BYTES_PER_MEGABYTE = 1024.0 * 1024.0;
    constexpr float PROGRESS_WIDTH = 420.0f;
    constexpr float LICENSE_WIDTH = 640.0f;
    constexpr float LICENSE_HEIGHT = 300.0f;
    constexpr float BUTTON_WIDTH = 120.0f;

    const char* GetStepLabel(EAndroidInstallStep step)
    {
        switch (step)
        {
            case EAndroidInstallStep::DOWNLOADING_JDK:
                return lang.Word("android_step_download_jdk");
            case EAndroidInstallStep::EXTRACTING_JDK:
                return lang.Word("android_step_extract_jdk");
            case EAndroidInstallStep::DOWNLOADING_TOOLS:
                return lang.Word("android_step_download_tools");
            case EAndroidInstallStep::EXTRACTING_TOOLS:
                return lang.Word("android_step_extract_tools");
            case EAndroidInstallStep::INSTALLING_PACKAGES:
                return lang.Word("android_step_packages");
            case EAndroidInstallStep::DOWNLOADING_BUNDLETOOL:
                return lang.Word("android_step_download_bundletool");
            case EAndroidInstallStep::NONE:
                break;
        }
        return lang.Word("android_installing");
    }

    void SetEnvironmentValue(const char* pName, const std::string& value)
    {
#if defined(_WIN32)
        _putenv_s(pName, value.c_str());
#else
        if (value.empty())
        {
            unsetenv(pName);
        }
        else
        {
            setenv(pName, value.c_str(), 1);
        }
#endif
    }

    bool InputString(const char* pLabel, std::string& value, ImGuiInputTextFlags flags = 0, const char* pHint = nullptr)
    {
        std::array<char, 256> aBuffer{};
        std::snprintf(aBuffer.data(), aBuffer.size(), "%s", value.c_str());
        const bool changed = pHint != nullptr
            ? ImGui::InputTextWithHint(pLabel, pHint, aBuffer.data(), aBuffer.size(), flags)
            : ImGui::InputText(pLabel, aBuffer.data(), aBuffer.size(), flags);
        if (changed)
        {
            value = aBuffer.data();
        }
        return changed;
    }

    bool CopyIntoProject(const std::string& selectedPath, const fs::path& projectRoot, const std::string& fileName,
                         std::string& errorMessage)
    {
        const fs::path destination = projectRoot / fileName;
        std::error_code error;
        if (fs::absolute(selectedPath).lexically_normal() != fs::absolute(destination).lexically_normal())
        {
            fs::copy_file(selectedPath, destination, fs::copy_options::overwrite_existing, error);
        }
        if (error)
        {
            errorMessage = "Could not copy " + fileName + ": " + error.message();
            return false;
        }
        return true;
    }
} // anonymous

void CEditorAndroidSettings::RefreshToolchain(const SProjectBuildSettings& settings, const std::string& projectPath)
{
    m_Toolchain = CAndroidToolchain::Detect(quark::script::CScriptBuilder::GetExecutableDirectory());
    const bool hasScripts = quark::script::CScriptBuilder::HasSources(CProjectService::ResolveRoot(projectPath));
    m_vMissingTools = CAndroidToolchain::FindMissing(m_Toolchain, CAndroidBuilder::GetAbis(settings), hasScripts,
                                                     settings.m_AndroidAppBundle);
    m_SdkDirectory = m_Toolchain.m_SdkDirectory.string();
    const SAndroidInstallPlan plan = CAndroidInstaller::CreatePlan(m_Toolchain, settings.m_AndroidAppBundle);
    m_CanInstall = plan.m_InstallJdk || plan.m_InstallBundletool || !plan.m_vPackages.empty();
    m_ToolchainChecked = true;
}

void CEditorAndroidSettings::DrawToolsStatus(const SProjectBuildSettings& settings, const std::string& projectPath)
{
    if (!m_ToolchainChecked)
    {
        RefreshToolchain(settings, projectPath);
    }
    if (m_vMissingTools.empty())
    {
        ImGui::TextColored(READY_COLOR, "%s", lang.Word("android_tools_ready"));
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + PROGRESS_WIDTH);
        ImGui::TextDisabled("%s", m_SdkDirectory.c_str());
        ImGui::PopTextWrapPos();
    }
    else
    {
        ImGui::TextColored(WARNING_COLOR, "%s", lang.Word("android_tools_missing"));
        for (const std::string& missing : m_vMissingTools)
        {
            ImGui::BulletText("%s", missing.c_str());
        }
    }
    if (m_Installer.GetProgress().m_State == EAndroidInstallState::DONE && !m_OpenInstaller &&
        !ImGui::IsPopupOpen(INSTALLER_POPUP_ID, ImGuiPopupFlags_AnyPopupId))
    {
        m_Installer.Reset();
        RefreshToolchain(settings, projectPath);
    }
    DrawInstallStatus();
    if (m_CanInstall && !m_Installer.IsBusy())
    {
        if (ImGui::Button(lang.Word("install_android_tools")))
        {
            m_LicenseAccepted = false;
            m_Installer.Start(CAndroidInstaller::CreatePlan(m_Toolchain, settings.m_AndroidAppBundle));
            m_OpenInstaller = true;
        }
        ImGui::SameLine();
    }
    if (ImGui::Button(lang.Word("refresh")))
    {
        RefreshToolchain(settings, projectPath);
    }
    DrawInstaller(settings, projectPath);
}

void CEditorAndroidSettings::DrawInstallStatus()
{
    const SAndroidInstallProgress progress = m_Installer.GetProgress();
    if (progress.m_State != EAndroidInstallState::INSTALLING)
    {
        return;
    }
    ImGui::TextUnformatted(GetStepLabel(progress.m_Step));
    if (progress.m_TotalBytes > 0)
    {
        const float fraction = static_cast<float>(static_cast<double>(progress.m_DownloadedBytes) /
                                                  static_cast<double>(progress.m_TotalBytes));
        std::array<char, 64> aOverlay{};
        std::snprintf(aOverlay.data(), aOverlay.size(), "%.0f / %.0f MB",
                      static_cast<double>(progress.m_DownloadedBytes) / BYTES_PER_MEGABYTE,
                      static_cast<double>(progress.m_TotalBytes) / BYTES_PER_MEGABYTE);
        ImGui::ProgressBar(fraction, ImVec2(PROGRESS_WIDTH, 0.0f), aOverlay.data());
    }
    else if (progress.m_DownloadedBytes > 0)
    {
        ImGui::Text("%.0f MB", static_cast<double>(progress.m_DownloadedBytes) / BYTES_PER_MEGABYTE);
    }
    if (!progress.m_LastLine.empty())
    {
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + PROGRESS_WIDTH);
        ImGui::TextDisabled("%s", progress.m_LastLine.c_str());
        ImGui::PopTextWrapPos();
    }
}

void CEditorAndroidSettings::DrawInstaller(const SProjectBuildSettings& settings, const std::string& projectPath)
{
    if (m_OpenInstaller)
    {
        ImGui::OpenPopup(INSTALLER_POPUP_ID);
        m_OpenInstaller = false;
    }
    const std::string title = std::string(lang.Word("android_install_title")) + "###" + INSTALLER_POPUP_ID;
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(LICENSE_WIDTH, 0.0f), ImVec2(LICENSE_WIDTH + 40.0f, FLT_MAX));
    if (!ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        return;
    }
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + LICENSE_WIDTH);
    const SAndroidInstallProgress progress = m_Installer.GetProgress();
    bool close = false;
    switch (progress.m_State)
    {
        case EAndroidInstallState::FETCHING_LICENSE:
            ImGui::TextUnformatted(lang.Word("android_install_loading"));
            break;
        case EAndroidInstallState::WAITING_FOR_ACCEPT:
        {
            const SAndroidInstallPlan plan = m_Installer.GetPlan();
            ImGui::TextUnformatted(lang.Word("android_install_will_download"));
            if (plan.m_InstallJdk)
            {
                const std::string jdk =
                    "Eclipse Temurin JDK 17: " + (CAndroidToolchain::GetDataDirectory() / "jdk").string();
                ImGui::Bullet();
                ImGui::TextUnformatted(jdk.c_str());
            }
            if (plan.m_InstallCommandLineTools)
            {
                ImGui::BulletText("Android SDK Command-line Tools");
            }
            if (plan.m_InstallBundletool)
            {
                const std::string bundletool = "bundletool 1.18.3 (Apache-2.0): " +
                    (CAndroidToolchain::GetDataDirectory() / "bundletool").string();
                ImGui::Bullet();
                ImGui::TextUnformatted(bundletool.c_str());
            }
            for (const std::string& package : plan.m_vPackages)
            {
                ImGui::BulletText("%s", package.c_str());
            }
            const bool needsLicense = CAndroidInstaller::NeedsSdkLicense(plan);
            if (needsLicense)
            {
                ImGui::TextDisabled("%s", plan.m_SdkDirectory.string().c_str());
            }
            if (plan.m_InstallJdk)
            {
                ImGui::TextDisabled("%s", lang.Word("android_jdk_license_note"));
            }
            if (needsLicense)
            {
                ImGui::Spacing();
                ImGui::TextUnformatted(lang.Word("android_sdk_license"));
                const std::string license = m_Installer.GetLicenseText();
                if (ImGui::BeginChild("##android_license", ImVec2(LICENSE_WIDTH, LICENSE_HEIGHT),
                                      ImGuiChildFlags_Borders))
                {
                    ImGui::PushTextWrapPos(0.0f);
                    ImGui::TextUnformatted(license.c_str(), license.c_str() + license.size());
                    ImGui::PopTextWrapPos();
                }
                ImGui::EndChild();
                ImGui::Checkbox(lang.Word("android_license_accept"), &m_LicenseAccepted);
            }
            ImGui::Spacing();
            ImGui::BeginDisabled(needsLicense && !m_LicenseAccepted);
            if (ImGui::Button(lang.Word("install"), ImVec2(BUTTON_WIDTH, 0.0f)))
            {
                m_Installer.Accept();
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            if (ImGui::Button(lang.Word("cancel"), ImVec2(BUTTON_WIDTH, 0.0f)))
            {
                m_Installer.Reset();
                close = true;
            }
            break;
        }
        case EAndroidInstallState::INSTALLING:
            DrawInstallStatus();
            ImGui::Spacing();
            if (ImGui::Button(lang.Word("close"), ImVec2(BUTTON_WIDTH, 0.0f)))
            {
                close = true;
            }
            break;
        case EAndroidInstallState::DONE:
            ImGui::TextColored(READY_COLOR, "%s", lang.Word("android_install_done"));
            if (ImGui::Button(lang.Word("close"), ImVec2(BUTTON_WIDTH, 0.0f)))
            {
                m_Installer.Reset();
                RefreshToolchain(settings, projectPath);
                close = true;
            }
            break;
        case EAndroidInstallState::FAILED:
        case EAndroidInstallState::IDLE:
            ImGui::TextColored(WARNING_COLOR, "%s", lang.Word("android_install_failed"));
            ImGui::TextUnformatted(progress.m_Error.c_str());
            if (ImGui::Button(lang.Word("close"), ImVec2(BUTTON_WIDTH, 0.0f)))
            {
                m_Installer.Reset();
                close = true;
            }
            break;
    }
    ImGui::PopTextWrapPos();
    if (close)
    {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void CEditorAndroidSettings::DrawPlayerSettings(SProjectBuildSettings& settings, const std::string& projectPath,
                                                std::string& errorMessage)
{
    if (!ImGui::CollapsingHeader(lang.Word("android_settings")))
    {
        return;
    }
    const fs::path projectRoot = CProjectService::ResolveRoot(projectPath);
    SProjectBuildSettings defaults = settings;
    defaults.m_AndroidPackage.clear();
    const std::string defaultPackage = CProjectService::GetAndroidPackage(defaults);
    InputString(lang.Word("package_name"), settings.m_AndroidPackage, ImGuiInputTextFlags_CharsNoBlank,
                defaultPackage.c_str());
    if (!CProjectService::IsValidAndroidPackage(CProjectService::GetAndroidPackage(settings)))
    {
        ImGui::TextColored(WARNING_COLOR, "%s", lang.Word("package_name_invalid"));
    }
    ImGui::InputInt(lang.Word("version_code"), &settings.m_AndroidVersionCode);
    settings.m_AndroidVersionCode = std::clamp(settings.m_AndroidVersionCode, 1, 2100000000);

    const std::array<EAndroidOrientation, 3> aOrientations = { EAndroidOrientation::LANDSCAPE,
                                                               EAndroidOrientation::PORTRAIT,
                                                               EAndroidOrientation::AUTO };
    const std::array<const char*, 3> apOrientationNames = { lang.Word("landscape"), lang.Word("portrait"),
                                                            lang.Word("auto") };
    const size_t selectedOrientation = static_cast<size_t>(
        std::find(aOrientations.begin(), aOrientations.end(), settings.m_AndroidOrientation) - aOrientations.begin());
    if (ImGui::BeginCombo(lang.Word("screen_orientation"), apOrientationNames[selectedOrientation]))
    {
        for (size_t i = 0; i < aOrientations.size(); ++i)
        {
            if (ImGui::Selectable(apOrientationNames[i], i == selectedOrientation))
            {
                settings.m_AndroidOrientation = aOrientations[i];
            }
        }
        ImGui::EndCombo();
    }

    ImGui::TextUnformatted(lang.Word("android_icon_png"));
    ImGui::SameLine();
    ImGui::TextDisabled("%s",
                        settings.m_AndroidIconPath.empty() ? lang.Word("none") : settings.m_AndroidIconPath.c_str());
    if (ImGui::Button((std::string(lang.Word("choose_icon")) + "##android_icon").c_str()))
    {
        static constexpr char s_aPngFilter[] = "PNG Files\0*.png\0\0";
        const std::string selected = CDesktopIntegration::OpenFileDialog("PNG Files", s_aPngFilter);
        if (!selected.empty() && CopyIntoProject(selected, projectRoot, "android_icon.png", errorMessage))
        {
            settings.m_AndroidIconPath = "android_icon.png";
            errorMessage.clear();
        }
    }
    ImGui::SameLine();
    if (ImGui::Button((std::string(lang.Word("clear_icon")) + "##android_icon").c_str()))
    {
        settings.m_AndroidIconPath.clear();
    }

    ImGui::Spacing();
    ImGui::TextUnformatted(lang.Word("target_architectures"));
    ImGui::Checkbox("ARM64 (arm64-v8a)", &settings.m_AndroidArm64);
    ImGui::Checkbox("x86_64", &settings.m_AndroidX86_64);

    ImGui::Spacing();
    ImGui::TextUnformatted(lang.Word("keystore"));
    ImGui::SameLine();
    ImGui::TextDisabled("%s",
                        settings.m_AndroidKeystorePath.empty() ? lang.Word("keystore_debug_hint")
                                                               : settings.m_AndroidKeystorePath.c_str());
    if (ImGui::Button(lang.Word("choose_keystore")))
    {
        static constexpr char s_aKeystoreFilter[] = "Keystore Files\0*.keystore;*.jks\0All Files\0*.*\0\0";
        const std::string selected = CDesktopIntegration::OpenFileDialog("Keystore Files", s_aKeystoreFilter);
        if (!selected.empty())
        {
            const fs::path relative = fs::path(selected).lexically_relative(projectRoot);
            const bool insideProject = !relative.empty() && *relative.begin() != "..";
            settings.m_AndroidKeystorePath =
                insideProject ? relative.generic_string() : fs::path(selected).generic_string();
        }
    }
    ImGui::SameLine();
    if (ImGui::Button((std::string(lang.Word("clear")) + "##android_keystore").c_str()))
    {
        settings.m_AndroidKeystorePath.clear();
    }
    ImGui::BeginDisabled(settings.m_AndroidKeystorePath.empty());
    InputString(lang.Word("key_alias"), settings.m_AndroidKeyAlias);
    bool passwordChanged =
        InputString(lang.Word("keystore_password"), m_KeystorePassword, ImGuiInputTextFlags_Password);
    passwordChanged =
        InputString(lang.Word("key_password"), m_KeyPassword, ImGuiInputTextFlags_Password) || passwordChanged;
    ImGui::TextDisabled("%s", lang.Word("passwords_not_saved"));
    ImGui::EndDisabled();
    if (passwordChanged)
    {
        ApplyPasswords();
    }
}

void CEditorAndroidSettings::ApplyPasswords() const
{
    SetEnvironmentValue(CAndroidBuilder::KEYSTORE_PASSWORD_VARIABLE, m_KeystorePassword);
    SetEnvironmentValue(CAndroidBuilder::KEY_PASSWORD_VARIABLE, m_KeyPassword);
}
