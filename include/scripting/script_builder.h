#ifndef __SCRIPTING_SCRIPT_BUILDER_H__
#define __SCRIPTING_SCRIPT_BUILDER_H__

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace quark::script
{
    class CScriptBuilder
    {
    public:
        using FProgressCallback = std::function<void(const std::string&)>;

        static bool HasSources(const std::string& projectPath);
        static void UpdateIdeProject(const std::string& projectPath);
        static bool Build(const std::string& projectPath, const std::string& gameName, std::string& errorMessage,
                          const FProgressCallback& progressCallback = nullptr, bool releaseBuild = false);

        static std::filesystem::path GetExecutableDirectory();
        static std::string GetLibraryExtension();
        static std::vector<std::string> GetLibraryFileNames(const std::string& baseName);
        static bool HasMatchingCompilerAbi(const std::filesystem::path& projectPath);
        static bool IsReleaseBuild(const std::filesystem::path& projectPath);
    };
} // quark::script

#endif // __SCRIPTING_SCRIPT_BUILDER_H__
