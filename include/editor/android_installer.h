#ifndef __EDITOR_ANDROID_INSTALLER_H__
#define __EDITOR_ANDROID_INSTALLER_H__

#include "editor/android_toolchain.h"

#include <cstdint>
#include <filesystem>
#include <future>
#include <mutex>
#include <string>
#include <vector>

struct SAndroidArchive
{
    std::string m_Url;
    std::string m_FileName;
    std::string m_Checksum;
    std::uint64_t m_Size = 0;
};

struct SAndroidRepository
{
    std::string m_LicenseText;
    SAndroidArchive m_CommandLineTools;
    int m_CommandLineToolsMajor = 0;
};

struct SAndroidInstallPlan
{
    std::filesystem::path m_SdkDirectory;
    std::filesystem::path m_CommandLineTool;
    bool m_InstallJdk = false;
    bool m_InstallCommandLineTools = false;
    bool m_InstallBundletool = false;
    std::vector<std::string> m_vPackages;
};

enum class EAndroidInstallState
{
    IDLE,
    FETCHING_LICENSE,
    WAITING_FOR_ACCEPT,
    INSTALLING,
    DONE,
    FAILED
};

enum class EAndroidInstallStep
{
    NONE,
    DOWNLOADING_JDK,
    EXTRACTING_JDK,
    DOWNLOADING_TOOLS,
    EXTRACTING_TOOLS,
    INSTALLING_PACKAGES,
    DOWNLOADING_BUNDLETOOL
};

struct SAndroidInstallProgress
{
    EAndroidInstallState m_State = EAndroidInstallState::IDLE;
    EAndroidInstallStep m_Step = EAndroidInstallStep::NONE;
    std::uint64_t m_DownloadedBytes = 0;
    std::uint64_t m_TotalBytes = 0;
    std::string m_LastLine;
    std::string m_Error;
};

class CAndroidInstaller
{
public:
    static constexpr const char* REPOSITORY_URL = "https://dl.google.com/android/repository/repository2-3.xml";
    static constexpr const char* REPOSITORY_BASE_URL = "https://dl.google.com/android/repository/";
    static constexpr const char* NDK_PACKAGE = "ndk/28.2.13676358";
    static constexpr const char* BUILD_TOOLS_PACKAGE = "build-tools/35.0.1";
    static constexpr const char* PLATFORM_PACKAGE = "platforms/android-35";
    static constexpr const char* PLATFORM_TOOLS_PACKAGE = "platform-tools";
    static constexpr const char* BUNDLETOOL_FILE_NAME = "bundletool-all-1.18.3.jar";
    static constexpr const char* BUNDLETOOL_URL =
        "https://github.com/google/bundletool/releases/download/1.18.3/bundletool-all-1.18.3.jar";
    static constexpr const char* BUNDLETOOL_SHA256 = "a099cfa1543f55593bc2ed16a70a7c67fe54b1747bb7301f37fdfd6d91028e29";
    static constexpr std::uint64_t BUNDLETOOL_SIZE = 32520401;

    CAndroidInstaller() = default;
    CAndroidInstaller(const CAndroidInstaller&) = delete;
    CAndroidInstaller& operator=(const CAndroidInstaller&) = delete;
    ~CAndroidInstaller();

    static SAndroidInstallPlan CreatePlan(const SAndroidToolchain& toolchain, bool needsBundletool = false);
    static bool NeedsSdkLicense(const SAndroidInstallPlan& plan);
    static bool ParseRepository(const std::string& xml, const std::string& hostOs, const std::string& hostArch,
                                SAndroidRepository& outRepository, std::string& errorMessage);
    static bool ParseJdkRelease(const std::string& json, SAndroidArchive& outArchive, std::string& errorMessage);

    void Start(const SAndroidInstallPlan& plan);
    void Accept();
    void Reset();
    bool IsBusy() const;
    SAndroidInstallProgress GetProgress() const;
    std::string GetLicenseText() const;
    SAndroidInstallPlan GetPlan() const;

private:
    void FetchLicense();
    void Install();
    bool Download(const std::string& url, const std::filesystem::path& path, std::uint64_t size,
                  std::string& errorMessage);
    bool RunCommand(const std::string& command, std::string& errorMessage);
    void SetStep(EAndroidInstallStep step);
    void Fail(const std::string& errorMessage);

    mutable std::mutex m_Mutex;
    std::future<void> m_Worker;
    SAndroidInstallPlan m_Plan;
    SAndroidRepository m_Repository;
    SAndroidInstallProgress m_Progress;
    std::filesystem::path m_DownloadPath;
};

#endif // __EDITOR_ANDROID_INSTALLER_H__
