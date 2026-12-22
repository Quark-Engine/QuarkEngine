#ifndef __SCRIPTING_SCRIPT_IDE_PROJECT_H__
#define __SCRIPTING_SCRIPT_IDE_PROJECT_H__

#include "scripting/script_project_layout.h"

#include <filesystem>
#include <string>
#include <vector>

namespace quark::script
{
    class CScriptIdeProject
    {
    public:
        static bool Write(const std::filesystem::path& projectRoot, const std::filesystem::path& executableDirectory,
                          std::string& errorMessage);

        static std::string MakeCompileCommands(const std::filesystem::path& projectRoot,
                                               const std::filesystem::path& compiler, const SScriptSdkPaths& sdkPaths,
                                               const std::vector<std::filesystem::path>& vSources);
        static bool WriteEditorConfigs(const std::filesystem::path& projectRoot,
                                       const std::filesystem::path& devkitDirectory);
    };
} // quark::script

#endif // __SCRIPTING_SCRIPT_IDE_PROJECT_H__
