#include "editor/android_toolchain.h"

#include <algorithm>
#include <cstdlib>
#include <system_error>

namespace fs = std::filesystem;

namespace
{
    fs::path GetEnvironmentPath(const char* pName)
    {
        const char* pValue = std::getenv(pName);
        return pValue != nullptr && pValue[0] != '\0' ? fs::path(pValue) : fs::path{};
    }

    std::vector<int> ParseVersion(const std::string& text)
    {
        std::vector<int> vParts;
        int value = 0;
        bool hasDigit = false;
        for (const char character : text)
        {
            if (character >= '0' && character <= '9')
            {
                value = value * 10 + (character - '0');
                hasDigit = true;
            }
            else if (hasDigit)
            {
                vParts.push_back(value);
                value = 0;
                hasDigit = false;
            }
        }
        if (hasDigit)
        {
            vParts.push_back(value);
        }
        return vParts;
    }

    std::vector<fs::path> ListSubdirectoriesNewestFirst(const fs::path& directory)
    {
        std::vector<fs::path> vDirectories;
        std::error_code error;
        for (const fs::directory_entry& entry : fs::directory_iterator(directory, error))
        {
            if (entry.is_directory(error))
            {
                vDirectories.push_back(entry.path());
            }
        }
        std::sort(vDirectories.begin(), vDirectories.end(),
                  [](const fs::path& left, const fs::path& right)
                  {
                      return ParseVersion(left.filename().string()) > ParseVersion(right.filename().string());
                  });
        return vDirectories;
    }

    bool IsSdkDirectory(const fs::path& directory)
    {
        std::error_code error;
        return !directory.empty() &&
            (fs::is_directory(directory / "platforms", error) || fs::is_directory(directory / "build-tools", error));
    }

    bool IsNdkDirectory(const fs::path& directory)
    {
        std::error_code error;
        return !directory.empty() &&
            fs::is_regular_file(directory / "build" / "cmake" / "android.toolchain.cmake", error);
    }

    bool IsJavaDirectory(const fs::path& directory)
    {
        std::error_code error;
        return !directory.empty() &&
            fs::is_regular_file(CAndroidToolchain::GetToolPath(directory / "bin", "java"), error) &&
            fs::is_regular_file(CAndroidToolchain::GetToolPath(directory / "bin", "keytool"), error);
    }

    std::vector<fs::path> GetSdkCandidates()
    {
        return { GetEnvironmentPath("ANDROID_HOME"), GetEnvironmentPath("ANDROID_SDK_ROOT"),
                 CAndroidToolchain::GetDefaultSdkDirectory() };
    }

    std::vector<fs::path> GetJavaCandidates()
    {
        std::vector<fs::path> vCandidates = { GetEnvironmentPath("JAVA_HOME") };
#if defined(_WIN32)
        vCandidates.push_back(GetEnvironmentPath("ProgramFiles") / "Android" / "Android Studio" / "jbr");
#elif defined(__APPLE__)
        vCandidates.push_back("/Applications/Android Studio.app/Contents/jbr/Contents/Home");
#else
        vCandidates.push_back("/opt/android-studio/jbr");
#endif
        for (const fs::path& directory : ListSubdirectoriesNewestFirst(CAndroidToolchain::GetDataDirectory() / "jdk"))
        {
            vCandidates.push_back(directory);
            vCandidates.push_back(directory / "Contents" / "Home");
        }
        return vCandidates;
    }
} // anonymous

SAndroidToolchain CAndroidToolchain::Detect(const fs::path& executableDirectory)
{
    SAndroidToolchain toolchain;
    std::error_code error;
    for (const fs::path& candidate : GetSdkCandidates())
    {
        if (IsSdkDirectory(candidate))
        {
            toolchain.m_SdkDirectory = candidate;
            break;
        }
    }

    for (const char* pName : { "ANDROID_NDK_HOME", "ANDROID_NDK_ROOT" })
    {
        if (IsNdkDirectory(GetEnvironmentPath(pName)))
        {
            toolchain.m_NdkDirectory = GetEnvironmentPath(pName);
            break;
        }
    }

    if (!toolchain.m_SdkDirectory.empty())
    {
        const fs::path sdk = toolchain.m_SdkDirectory;
        if (toolchain.m_NdkDirectory.empty())
        {
            for (const fs::path& directory : ListSubdirectoriesNewestFirst(sdk / "ndk"))
            {
                if (IsNdkDirectory(directory))
                {
                    toolchain.m_NdkDirectory = directory;
                    break;
                }
            }
        }
        if (toolchain.m_NdkDirectory.empty() && IsNdkDirectory(sdk / "ndk-bundle"))
        {
            toolchain.m_NdkDirectory = sdk / "ndk-bundle";
        }
        for (const fs::path& directory : ListSubdirectoriesNewestFirst(sdk / "build-tools"))
        {
            if (fs::is_regular_file(GetToolPath(directory, "aapt2"), error) &&
                fs::is_regular_file(GetToolPath(directory, "zipalign"), error) &&
                fs::is_regular_file(directory / "lib" / "apksigner.jar", error))
            {
                toolchain.m_BuildToolsDirectory = directory;
                break;
            }
        }
        for (const fs::path& directory : ListSubdirectoriesNewestFirst(sdk / "platforms"))
        {
            const std::vector<int> vVersion = ParseVersion(directory.filename().string());
            if (!vVersion.empty() && vVersion.front() >= MIN_API_LEVEL &&
                fs::is_regular_file(directory / "android.jar", error))
            {
                toolchain.m_PlatformJar = directory / "android.jar";
                toolchain.m_PlatformApiLevel = vVersion.front();
                break;
            }
        }
    }

    for (const fs::path& candidate : GetJavaCandidates())
    {
        if (IsJavaDirectory(candidate))
        {
            toolchain.m_JavaDirectory = candidate;
            break;
        }
    }

    const fs::path dataDirectory = GetDataDirectory();
    const fs::path bundletoolDirectory = dataDirectory.empty() ? fs::path{} : dataDirectory / "bundletool";
    for (const fs::directory_entry& entry : fs::directory_iterator(bundletoolDirectory, error))
    {
        const std::string name = entry.path().filename().string();
        if (entry.is_regular_file(error) && name.rfind("bundletool", 0) == 0 && entry.path().extension() == ".jar" &&
            (toolchain.m_BundletoolJar.empty() ||
             ParseVersion(name) > ParseVersion(toolchain.m_BundletoolJar.filename().string())))
        {
            toolchain.m_BundletoolJar = entry.path();
        }
    }
    error.clear();

    const fs::path runtimeDirectory = executableDirectory / "toolchain" / "Android";
    if (fs::is_regular_file(runtimeDirectory / "classes.dex", error))
    {
        toolchain.m_RuntimeDirectory = runtimeDirectory;
    }
    return toolchain;
}

std::vector<std::string> CAndroidToolchain::FindMissing(const SAndroidToolchain& toolchain,
                                                        const std::vector<std::string>& vAbis, bool needsNdk,
                                                        bool needsBundletool)
{
    std::vector<std::string> vMissing;
    if (toolchain.m_SdkDirectory.empty())
    {
        vMissing.emplace_back("Android SDK");
    }
    else
    {
        if (toolchain.m_BuildToolsDirectory.empty())
        {
            vMissing.emplace_back("Android SDK Build-Tools");
        }
        if (toolchain.m_PlatformJar.empty())
        {
            vMissing.emplace_back("Android SDK Platform " + std::to_string(MIN_API_LEVEL) + "+");
        }
    }
    if (needsNdk && toolchain.m_NdkDirectory.empty())
    {
        vMissing.emplace_back("Android NDK");
    }
    if (toolchain.m_JavaDirectory.empty())
    {
        vMissing.emplace_back("JDK 17+");
    }
    if (needsBundletool && toolchain.m_BundletoolJar.empty())
    {
        vMissing.emplace_back("bundletool");
    }
    std::error_code error;
    for (const std::string& abi : vAbis)
    {
        if (toolchain.m_RuntimeDirectory.empty() ||
            !fs::is_regular_file(GetRuntimeLibraryDirectory(toolchain, abi) / "libQuarkEngine.so", error))
        {
            vMissing.push_back("Quark Engine Android runtime (" + abi + ")");
        }
    }
    return vMissing;
}

fs::path CAndroidToolchain::GetRuntimeLibraryDirectory(const SAndroidToolchain& toolchain, const std::string& abi)
{
    return toolchain.m_RuntimeDirectory / abi;
}

fs::path CAndroidToolchain::GetToolPath(const fs::path& directory, const std::string& name)
{
#if defined(_WIN32)
    return directory / (name + ".exe");
#else
    return directory / name;
#endif
}

fs::path CAndroidToolchain::GetAdbPath(const SAndroidToolchain& toolchain)
{
    return GetToolPath(toolchain.m_SdkDirectory / "platform-tools", "adb");
}

fs::path CAndroidToolchain::GetJavaPath(const SAndroidToolchain& toolchain, const std::string& name)
{
    return GetToolPath(toolchain.m_JavaDirectory / "bin", name);
}

fs::path CAndroidToolchain::GetDataDirectory()
{
#if defined(_WIN32)
    const fs::path appData = GetEnvironmentPath("LOCALAPPDATA");
#elif defined(__APPLE__)
    const fs::path appData = GetEnvironmentPath("HOME") / "Library" / "Application Support";
#else
    const fs::path appData = GetEnvironmentPath("HOME") / ".local" / "share";
#endif
    return appData.empty() ? fs::path{} : appData / "QuarkEngine" / "Android";
}

fs::path CAndroidToolchain::GetDefaultSdkDirectory()
{
#if defined(_WIN32)
    const fs::path base = GetEnvironmentPath("LOCALAPPDATA");
    return base.empty() ? fs::path{} : base / "Android" / "Sdk";
#elif defined(__APPLE__)
    const fs::path base = GetEnvironmentPath("HOME");
    return base.empty() ? fs::path{} : base / "Library" / "Android" / "sdk";
#else
    const fs::path base = GetEnvironmentPath("HOME");
    return base.empty() ? fs::path{} : base / "Android" / "Sdk";
#endif
}

fs::path CAndroidToolchain::FindCommandLineTool(const fs::path& sdkDirectory)
{
    std::error_code error;
    const fs::path latest = GetToolPath(sdkDirectory / "cmdline-tools" / "latest" / "bin", "android");
    if (fs::is_regular_file(latest, error))
    {
        return latest;
    }
    for (const fs::path& directory : ListSubdirectoriesNewestFirst(sdkDirectory / "cmdline-tools"))
    {
        const fs::path tool = GetToolPath(directory / "bin", "android");
        if (fs::is_regular_file(tool, error))
        {
            return tool;
        }
    }
    return {};
}
