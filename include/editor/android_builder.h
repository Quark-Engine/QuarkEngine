#ifndef __EDITOR_ANDROID_BUILDER_H__
#define __EDITOR_ANDROID_BUILDER_H__

#include "project.h"

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

class CAndroidBuilder
{
public:
    using FProgressCallback = std::function<void(const std::string&)>;

    static constexpr const char* KEYSTORE_PASSWORD_VARIABLE = "QUARK_ANDROID_KEYSTORE_PASSWORD";
    static constexpr const char* KEY_PASSWORD_VARIABLE = "QUARK_ANDROID_KEY_PASSWORD";

    static std::vector<std::string> GetAbis(const SProjectBuildSettings& settings);
    static bool Build(const std::filesystem::path& projectRoot, const std::filesystem::path& stagingRoot,
                      const SProjectBuildSettings& settings, const std::filesystem::path& outputPath,
                      std::string& errorMessage, const FProgressCallback& progressCallback = {});
    static bool InstallAndRun(const std::filesystem::path& apkPath, const std::string& package,
                              std::string& errorMessage, const FProgressCallback& progressCallback = {});
};

#endif // __EDITOR_ANDROID_BUILDER_H__
