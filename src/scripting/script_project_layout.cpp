#include "scripting/script_project_layout.h"

#include "engine/bundled_devkit.h"
#include "engine/directory_scanner.h"

#include <algorithm>
#include <iterator>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;

namespace quark::script
{
    bool CScriptProjectLayout::IsIgnoredDirectory(const fs::path& path)
    {
        static constexpr const char* IGNORED_NAMES[] = { BUILD_DIRECTORY, ".git",        "build",     "Build",
                                                         "cmake-build",   "build-mingw", "build-msvc" };
        const std::string name = path.filename().string();
        return std::find(std::begin(IGNORED_NAMES), std::end(IGNORED_NAMES), name) != std::end(IGNORED_NAMES);
    }

    std::vector<fs::path> CScriptProjectLayout::FindScriptFiles(const fs::path& projectRoot)
    {
        std::vector<fs::path> vFiles;
        for (quark::SScannedEntry& entry : quark::CDirectoryScanner::Scan(projectRoot, IsIgnoredDirectory))
        {
            const fs::path extension = entry.m_Path.extension();
            if (!entry.m_IsDirectory && (extension == ".cpp" || extension == ".hpp" || extension == ".h"))
            {
                vFiles.push_back(std::move(entry.m_Path));
            }
        }
        return vFiles;
    }

    std::vector<fs::path> CScriptProjectLayout::FindSources(const fs::path& projectRoot)
    {
        std::vector<fs::path> vSources;
        for (fs::path& path : FindScriptFiles(projectRoot))
        {
            if (path.extension() == ".cpp")
            {
                vSources.push_back(std::move(path));
            }
        }
        std::sort(vSources.begin(), vSources.end());
        return vSources;
    }

    bool CScriptProjectLayout::FindSdk(const fs::path& executableDirectory, SScriptSdkPaths& outPaths,
                                       std::string& errorMessage)
    {
        std::error_code ec;
        const fs::path sdkIncludeDir = quark::CBundledDevkit::SdkIncludeDirectory(executableDirectory);
        if (fs::is_regular_file(sdkIncludeDir / "QuarkEngine" / "SDK.h", ec))
        {
            outPaths.m_vIncludeDirs = { sdkIncludeDir };
            outPaths.m_ImGuiSourceDir = sdkIncludeDir.parent_path() / "script-imgui" / "imgui";
            return true;
        }

#if defined(QUARK_ENGINE_SOURCE_DIR)
        fs::path engineSourceDir = QUARK_ENGINE_SOURCE_DIR;
        if (!fs::is_regular_file(engineSourceDir / "include" / "QuarkEngine" / "SDK.h", ec))
        {
            engineSourceDir = fs::current_path(ec);
        }
#else
        const fs::path engineSourceDir = fs::current_path(ec);
#endif
        if (!fs::is_regular_file(engineSourceDir / "include" / "QuarkEngine" / "SDK.h", ec))
        {
            errorMessage = "The script SDK is missing: " + (sdkIncludeDir / "QuarkEngine" / "SDK.h").string();
            return false;
        }
        const fs::path quarkCoreDir = engineSourceDir / "quark-libs" / "QuarkCore";
        outPaths.m_vIncludeDirs = { engineSourceDir / "include",
                                    quarkCoreDir / "include",
                                    quarkCoreDir / "external" / "SDL3" / "include",
                                    quarkCoreDir / "external" / "Vulkan" / "include",
                                    quarkCoreDir / "external" / "OpenAL" / "include",
                                    engineSourceDir / "quark-libs" / "imgui" / "include",
                                    engineSourceDir / "src" };
        outPaths.m_ImGuiSourceDir = engineSourceDir / "quark-libs" / "script-imgui" / "imgui";
        return true;
    }
} // quark::script
