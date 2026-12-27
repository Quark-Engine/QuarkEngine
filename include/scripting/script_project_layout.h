#ifndef __SCRIPTING_SCRIPT_PROJECT_LAYOUT_H__
#define __SCRIPTING_SCRIPT_PROJECT_LAYOUT_H__

#include <filesystem>
#include <string>
#include <vector>

namespace quark::script
{
    struct SScriptSdkPaths
    {
        std::vector<std::filesystem::path> m_vIncludeDirs;
        std::filesystem::path m_ImGuiSourceDir;
    };

    class CScriptProjectLayout
    {
    public:
        static constexpr const char* BUILD_DIRECTORY = ".script_build";

        static bool IsIgnoredDirectory(const std::filesystem::path& path);
        static std::vector<std::filesystem::path> FindScriptFiles(const std::filesystem::path& projectRoot);
        static std::vector<std::filesystem::path> FindSources(const std::filesystem::path& projectRoot);
        static bool FindSdk(const std::filesystem::path& executableDirectory, SScriptSdkPaths& outPaths,
                            std::string& errorMessage);
    };
} // quark::script

#endif // __SCRIPTING_SCRIPT_PROJECT_LAYOUT_H__
