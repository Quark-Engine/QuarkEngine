#ifndef __EDITOR_ANDROID_TOOLCHAIN_H__
#define __EDITOR_ANDROID_TOOLCHAIN_H__

#include <filesystem>
#include <string>
#include <vector>

struct SAndroidToolchain
{
    std::filesystem::path m_SdkDirectory;
    std::filesystem::path m_NdkDirectory;
    std::filesystem::path m_BuildToolsDirectory;
    std::filesystem::path m_PlatformJar;
    std::filesystem::path m_JavaDirectory;
    std::filesystem::path m_RuntimeDirectory;
    std::filesystem::path m_BundletoolJar;
    int m_PlatformApiLevel = 0;
};

class CAndroidToolchain
{
public:
    static constexpr int MIN_API_LEVEL = 26;

    static SAndroidToolchain Detect(const std::filesystem::path& executableDirectory);
    static std::vector<std::string> FindMissing(const SAndroidToolchain& toolchain,
                                                const std::vector<std::string>& vAbis, bool needsNdk,
                                                bool needsBundletool = false);
    static std::filesystem::path GetRuntimeLibraryDirectory(const SAndroidToolchain& toolchain, const std::string& abi);
    static std::filesystem::path GetToolPath(const std::filesystem::path& directory, const std::string& name);
    static std::filesystem::path GetAdbPath(const SAndroidToolchain& toolchain);
    static std::filesystem::path GetJavaPath(const SAndroidToolchain& toolchain, const std::string& name);
    static std::filesystem::path GetDataDirectory();
    static std::filesystem::path GetDefaultSdkDirectory();
    static std::filesystem::path FindCommandLineTool(const std::filesystem::path& sdkDirectory);
};

#endif // __EDITOR_ANDROID_TOOLCHAIN_H__
