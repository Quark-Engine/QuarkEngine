#include "scripting/script_project_layout.h"

#include "engine/bundled_devkit.h"

#include <algorithm>
#include <iterator>
#include <system_error>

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

    std::vector<fs::path> CScriptProjectLayout::FindSources(const fs::path& projectRoot)
    {
        std::vector<fs::path> vSources;
        std::error_code ec;
        for (fs::recursive_directory_iterator iterator(projectRoot, fs::directory_options::skip_permission_denied, ec),
             end;
             !ec && iterator != end; iterator.increment(ec))
        {
            std::error_code entryError;
            if (iterator->is_directory(entryError))
            {
                if (IsIgnoredDirectory(iterator->path()))
                {
                    iterator.disable_recursion_pending();
                }
            }
            else if (iterator->is_regular_file(entryError) && iterator->path().extension() == ".cpp")
            {
                vSources.push_back(iterator->path());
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
