#include "scripting/script_builder.h"

#include "engine/bundled_devkit.h"
#include "engine/process_runner.h"
#include "QuarkCore/QuarkCore.hpp"
#include "QuarkEngine/SDK.h"
#include "scripting/script_field_accessors.h"
#include "scripting/script_ide_project.h"
#include "scripting/script_project_layout.h"

#include <cstddef>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <system_error>
#include <vector>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#ifdef near
#undef near
#endif
#ifdef far
#undef far
#endif
#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif
#undef CloseWindow
#undef ShowCursor
#undef Rectangle
#endif

namespace fs = std::filesystem;

namespace quark::script
{
    namespace
    {
        std::string GetScriptCompilerAbi()
        {
#if defined(_WIN32) && (defined(__MINGW32__) || defined(__MINGW64__))
            const std::string compiler = "mingw";
#elif defined(_WIN32) && defined(_MSC_VER)
            const std::string compiler = "msvc";
#elif defined(__APPLE__)
            const std::string compiler = "apple-clang";
#else
            const std::string compiler = "native";
#endif
            return compiler + "-sdk" + std::to_string(SDK_VERSION);
        }

        bool SourceIncludesImGui(const fs::path& path)
        {
            std::ifstream file(path, std::ios::binary);
            std::string line;
            while (std::getline(file, line))
            {
                const size_t start = line.find_first_not_of(" \t");
                if (start == std::string::npos || line[start] != '#')
                {
                    continue;
                }
                const size_t include = line.find("include", start + 1);
                if (include == std::string::npos)
                {
                    continue;
                }
                const size_t open = line.find_first_of("<\"", include + 7);
                if (open != std::string::npos && line.compare(open + 1, 5, "imgui") == 0)
                {
                    return true;
                }
            }
            return false;
        }

        std::string QuotePath(const fs::path& path)
        {
            return "\"" + path.generic_string() + "\"";
        }

        std::string ReadCacheValue(const fs::path& cachePath, const std::string& name)
        {
            std::ifstream cacheFile(cachePath);
            const std::string prefix = name + ":";
            std::string line;
            while (std::getline(cacheFile, line))
            {
                const size_t valueStart = line.find('=');
                if (line.rfind(prefix, 0) != 0 || valueStart == std::string::npos)
                {
                    continue;
                }
                return line.substr(valueStart + 1, line.find_last_not_of(" \r") - valueStart);
            }
            return {};
        }

        void ResetOutdatedCache(const fs::path& cmakeBuild, const fs::path& sourceDir, const fs::path& compiler)
        {
            const fs::path cachePath = cmakeBuild / "CMakeCache.txt";
            std::error_code ec;
            if (!fs::is_regular_file(cachePath, ec))
            {
                return;
            }
            const std::string cachedCompiler = ReadCacheValue(cachePath, "CMAKE_CXX_COMPILER");
            const bool sameCompiler =
                compiler.empty() || cachedCompiler.empty() || cachedCompiler == compiler.generic_string();
            const bool sameSource =
                fs::equivalent(ReadCacheValue(cachePath, "CMAKE_HOME_DIRECTORY"), sourceDir, ec) && !ec;
            const bool sameBuild =
                fs::equivalent(ReadCacheValue(cachePath, "CMAKE_CACHEFILE_DIR"), cmakeBuild, ec) && !ec;
            if (!sameCompiler || !sameSource || !sameBuild)
            {
                fs::remove(cachePath, ec);
                fs::remove_all(cmakeBuild / "CMakeFiles", ec);
            }
        }

        fs::path FindFirstExistingFile(const fs::path& directory, const std::vector<std::string>& vFileNames)
        {
            for (const std::string& fileName : vFileNames)
            {
                const fs::path candidate = directory / fileName;
                if (fs::is_regular_file(candidate))
                {
                    return candidate;
                }
            }
            return {};
        }

        bool RunBuildCommand(const std::string& command, std::string& errorMessage,
                             const CScriptBuilder::FProgressCallback& progressCallback)
        {
            if (progressCallback)
            {
                progressCallback("> " + command);
            }
            std::string fullOutput;
            int result = -1;
            const bool started = quark::CProcessRunner::Run(
                command,
                [&](const std::string& line)
                {
                    fullOutput += line;
                    fullOutput += '\n';
                    if (progressCallback)
                    {
                        progressCallback(line);
                    }
                },
                result);
            if (!started)
            {
                errorMessage = "Failed to start command: " + command;
                return false;
            }
            if (result == 0)
            {
                return true;
            }
            errorMessage =
                fullOutput.empty() ? ("Build command failed with exit code " + std::to_string(result)) : fullOutput;
            return false;
        }

        void WriteBridgeSource(const fs::path& bridgeCpp, bool usesImGui)
        {
            std::ofstream bridgeOut(bridgeCpp, std::ios::binary | std::ios::trunc);
            if (bridgeOut.is_open())
            {
                bridgeOut << "#include \"QuarkEngine/SDK.h\"\n\n";
                bridgeOut << "#if defined(__MINGW32__) && defined(__GLIBCXX__)\n";
                bridgeOut << "namespace __gnu_cxx\n{\n";
                bridgeOut << "    void __freeres() noexcept;\n";
                bridgeOut << "} // __gnu_cxx\n\n";
                bridgeOut << "namespace\n{\n";
                bridgeOut << "    struct SRuntimeCleanup\n    {\n";
                bridgeOut << "        ~SRuntimeCleanup()\n        {\n";
                bridgeOut << "            __gnu_cxx::__freeres();\n";
                bridgeOut << "        }\n    };\n\n";
                bridgeOut << "    SRuntimeCleanup g_RuntimeCleanup;\n";
                bridgeOut << "} // anonymous\n";
                bridgeOut << "#endif\n\n";
                bridgeOut << "namespace quark::script\n{\n";
                bridgeOut << "    SInputCallbacks g_InputCallbacks;\n";
                bridgeOut << "    STimeCallbacks g_TimeCallbacks;\n";
                bridgeOut << "    SSceneCallbacks g_SceneCallbacks;\n";
                bridgeOut << "    SPhysicsCallbacks g_PhysicsCallbacks;\n";
                bridgeOut << "    SRenderCallbacks g_RenderCallbacks;\n";
                bridgeOut << "    SDebugCallbacks g_DebugCallbacks;\n";
                bridgeOut << "} // quark::script\n\n";
                bridgeOut << "extern \"C\" QUARK_SCRIPT_API int GetScriptSdkVersion()\n";
                bridgeOut << "{\n";
                bridgeOut << "    return ::quark::script::SDK_VERSION;\n";
                bridgeOut << "}\n\n";
                bridgeOut << "extern \"C\" QUARK_SCRIPT_API void SetScriptInputCallbacks(const "
                             "::quark::script::SInputCallbacks* pCallbacks)\n";
                bridgeOut << "{\n";
                bridgeOut << "    if (pCallbacks)\n";
                bridgeOut << "    {\n";
                bridgeOut << "        ::quark::script::g_InputCallbacks = *pCallbacks;\n";
                bridgeOut << "    }\n";
                bridgeOut << "}\n\n";
                bridgeOut << "extern \"C\" QUARK_SCRIPT_API void SetScriptTimeCallbacks(const "
                             "::quark::script::STimeCallbacks* pCallbacks)\n";
                bridgeOut << "{\n";
                bridgeOut << "    if (pCallbacks)\n";
                bridgeOut << "    {\n";
                bridgeOut << "        ::quark::script::g_TimeCallbacks = *pCallbacks;\n";
                bridgeOut << "    }\n";
                bridgeOut << "}\n\n";
                bridgeOut << "extern \"C\" QUARK_SCRIPT_API void SetScriptSceneCallbacks(const "
                             "::quark::script::SSceneCallbacks* pCallbacks)\n";
                bridgeOut << "{\n";
                bridgeOut << "    if (pCallbacks)\n";
                bridgeOut << "    {\n";
                bridgeOut << "        ::quark::script::g_SceneCallbacks = *pCallbacks;\n";
                bridgeOut << "    }\n";
                bridgeOut << "}\n\n";
                bridgeOut << "extern \"C\" QUARK_SCRIPT_API void SetScriptPhysicsCallbacks(const "
                             "::quark::script::SPhysicsCallbacks* pCallbacks)\n";
                bridgeOut << "{\n";
                bridgeOut << "    if (pCallbacks)\n";
                bridgeOut << "    {\n";
                bridgeOut << "        ::quark::script::g_PhysicsCallbacks = *pCallbacks;\n";
                bridgeOut << "    }\n";
                bridgeOut << "}\n\n";
                bridgeOut << "extern \"C\" QUARK_SCRIPT_API void SetScriptRenderCallbacks(const "
                             "::quark::script::SRenderCallbacks* pCallbacks)\n";
                bridgeOut << "{\n";
                bridgeOut << "    if (pCallbacks)\n";
                bridgeOut << "    {\n";
                bridgeOut << "        ::quark::script::g_RenderCallbacks = *pCallbacks;\n";
                bridgeOut << "    }\n";
                bridgeOut << "}\n\n";
                bridgeOut << "extern \"C\" QUARK_SCRIPT_API void SetScriptDebugCallbacks(const "
                             "::quark::script::SDebugCallbacks* pCallbacks)\n";
                bridgeOut << "{\n";
                bridgeOut << "    if (pCallbacks)\n";
                bridgeOut << "    {\n";
                bridgeOut << "        ::quark::script::g_DebugCallbacks = *pCallbacks;\n";
                bridgeOut << "    }\n";
                bridgeOut << "}\n";
                if (usesImGui)
                {
                    bridgeOut << "\n#include \"QuarkEngine/ScriptImGuiBridge.inl\"\n";
                }
                bridgeOut.close();
            }
        }
    } // anonymous

    bool CScriptBuilder::HasSources(const std::string& projectPath)
    {
        return !CScriptProjectLayout::FindSources(projectPath).empty();
    }

    void CScriptBuilder::UpdateIdeProject(const std::string& projectPath)
    {
        std::string errorMessage;
        if (!CScriptIdeProject::Write(projectPath, GetExecutableDirectory(), errorMessage))
        {
            TraceLog(LogLevel::Warn, "SCRIPT", errorMessage.c_str());
        }
    }

    bool CScriptBuilder::Build(const std::string& projectPath, const std::string& gameName, std::string& errorMessage,
                               const FProgressCallback& progressCallback, bool releaseBuild)
    {
        static std::mutex s_BuildMutex;
        std::unique_lock<std::mutex> lock(s_BuildMutex, std::try_to_lock);
        if (!lock.owns_lock())
        {
            if (progressCallback)
            {
                progressCallback("Waiting for the current script build to finish...");
            }
            lock.lock();
        }

        const fs::path projectRoot(projectPath);
        std::error_code ec;

#if defined(_DEBUG) || defined(DEBUG) || defined(QUARK_ENGINE_DEBUG_BUILD)
        const std::string buildConfig = "Debug";
#else
        const std::string buildConfig = "Release";
#endif
        const std::string buildProfile = buildConfig + (releaseBuild ? "-release" : "-debug");

        std::vector<fs::path> vScriptSources;
        bool usesImGui = false;
        fs::file_time_type newestScriptInputTime{};
        bool hasScriptInputTime = false;
        for (const fs::path& path : CScriptProjectLayout::FindScriptFiles(projectRoot))
        {
            if (path.extension() == ".cpp")
            {
                vScriptSources.push_back(path);
            }
            if (!usesImGui && SourceIncludesImGui(path))
            {
                usesImGui = true;
            }
            const fs::file_time_type writeTime = fs::last_write_time(path, ec);
            if (!ec && (!hasScriptInputTime || writeTime > newestScriptInputTime))
            {
                newestScriptInputTime = writeTime;
                hasScriptInputTime = true;
            }
            ec.clear();
        }

        if (vScriptSources.empty())
        {
            errorMessage = "No script source files (.cpp) found in project";
            return false;
        }

        if (!releaseBuild)
        {
            UpdateIdeProject(projectPath);
        }

        const fs::path buildDir = projectRoot / ".script_build";
        fs::create_directories(buildDir, ec);
        const fs::path scriptOutputDir = buildDir / "output";
        const fs::path primaryDllPath = projectRoot / ("GameScripts" + GetLibraryExtension());
        const fs::path namedDllPath = projectRoot / (gameName + GetLibraryExtension());

        std::ifstream abiFile(buildDir / "compiler-abi.txt");
        std::ifstream profileFile(buildDir / "script-build-profile.txt");
        std::string builtCompilerAbi;
        std::string builtProfile;
        std::getline(abiFile, builtCompilerAbi);
        std::getline(profileFile, builtProfile);
        std::error_code freshnessError;
        if (builtCompilerAbi == GetScriptCompilerAbi() &&
            (releaseBuild ? builtProfile == buildProfile : !IsReleaseBuild(projectRoot)) && hasScriptInputTime &&
            fs::is_regular_file(primaryDllPath, freshnessError) && !freshnessError &&
            fs::is_regular_file(namedDllPath, freshnessError) && !freshnessError)
        {
            const fs::file_time_type primaryDllWriteTime = fs::last_write_time(primaryDllPath, freshnessError);
            if (!freshnessError && primaryDllWriteTime >= newestScriptInputTime)
            {
                const fs::file_time_type namedDllWriteTime = fs::last_write_time(namedDllPath, freshnessError);
                if (!freshnessError && namedDllWriteTime >= newestScriptInputTime)
                {
                    return true;
                }
            }
        }

        const fs::path executableDir = GetExecutableDirectory();
        SScriptSdkPaths sdkPaths;
        if (!CScriptProjectLayout::FindSdk(executableDir, sdkPaths, errorMessage))
        {
            return false;
        }

        CScriptFieldAccessors::Write(projectPath, buildDir, vScriptSources);

        std::vector<fs::path> vImGuiSources;
        if (usesImGui)
        {
            for (const char* pName :
                 { "imgui.cpp", "imgui_demo.cpp", "imgui_draw.cpp", "imgui_tables.cpp", "imgui_widgets.cpp" })
            {
                const fs::path source = sdkPaths.m_ImGuiSourceDir / pName;
                if (!fs::is_regular_file(source, ec))
                {
                    errorMessage = "The script SDK is missing the ImGui source " + source.string();
                    return false;
                }
                vImGuiSources.push_back(source);
            }
            sdkPaths.m_vIncludeDirs.insert(sdkPaths.m_vIncludeDirs.begin(),
                                           { sdkPaths.m_ImGuiSourceDir.parent_path(), sdkPaths.m_ImGuiSourceDir });
        }

        fs::path quarkCoreLib;
        fs::path quarkEngineLib;
        fs::path sdl3Lib;
#if defined(_WIN32) && (defined(__MINGW32__) || defined(__MINGW64__))
        quarkCoreLib = FindFirstExistingFile(
            executableDir,
            { "libQuarkCore.dll.a", "QuarkCore.dll.a", "libQuarkCoreRuntime.dll.a", "QuarkCoreRuntime.dll.a" });
        quarkEngineLib = FindFirstExistingFile(
            executableDir,
            { "libQuarkEngineRuntime.dll.a", "QuarkEngineRuntime.dll.a", "libQuarkEngine.dll.a", "QuarkEngine.dll.a" });
        sdl3Lib = FindFirstExistingFile(executableDir,
                                        { "libSDL3.dll.a", "SDL3.dll.a", "libSDL3-static.a", "SDL3-static.a" });
        if (quarkCoreLib.empty() || quarkEngineLib.empty())
        {
            errorMessage = "The MinGW engine is missing its QuarkCore or QuarkEngine import library "
                           "next to the executable";
            return false;
        }
#else
        quarkCoreLib = executableDir / "QuarkCore.lib";
        if (!fs::is_regular_file(quarkCoreLib))
        {
            quarkCoreLib = executableDir / "QuarkCoreRuntime.lib";
        }

        quarkEngineLib = executableDir / "QuarkEngineRuntime.lib";
        if (!fs::is_regular_file(quarkEngineLib))
        {
            quarkEngineLib = executableDir / "QuarkEngine.lib";
        }

        sdl3Lib = executableDir / "SDL3.lib";
        if (!fs::is_regular_file(sdl3Lib))
        {
            sdl3Lib = executableDir / "SDL3-static.lib";
        }
#endif

        const fs::path bridgeCpp = buildDir / "script_bridge.cpp";
        WriteBridgeSource(bridgeCpp, usesImGui);

        const fs::path cmakeFile = buildDir / "CMakeLists.txt";
        std::ofstream cmakeOut(cmakeFile, std::ios::binary | std::ios::trunc);
        if (!cmakeOut.is_open())
        {
            errorMessage = "Failed to create CMakeLists.txt for script DLL";
            return false;
        }

        const std::string targetName = "GameScripts";

        cmakeOut << "cmake_minimum_required(VERSION 3.16)\n";
        cmakeOut << "project(" << targetName << " LANGUAGES CXX)\n\n";
        cmakeOut << "set(CMAKE_CXX_STANDARD 20)\n";
        cmakeOut << "set(CMAKE_CXX_STANDARD_REQUIRED ON)\n\n";

        cmakeOut << "set(CMAKE_RUNTIME_OUTPUT_DIRECTORY " << QuotePath(scriptOutputDir) << ")\n";
        cmakeOut << "set(CMAKE_LIBRARY_OUTPUT_DIRECTORY " << QuotePath(scriptOutputDir) << ")\n";
        cmakeOut << "set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY " << QuotePath(scriptOutputDir) << ")\n";
        cmakeOut << "foreach(OUTPUTCONFIG ${CMAKE_CONFIGURATION_TYPES})\n";
        cmakeOut << "    string(TOUPPER ${OUTPUTCONFIG} OUTPUTCONFIG)\n";
        cmakeOut << "    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${OUTPUTCONFIG} " << QuotePath(scriptOutputDir) << ")\n";
        cmakeOut << "    set(CMAKE_LIBRARY_OUTPUT_DIRECTORY_${OUTPUTCONFIG} " << QuotePath(scriptOutputDir) << ")\n";
        cmakeOut << "    set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY_${OUTPUTCONFIG} " << QuotePath(scriptOutputDir) << ")\n";
        cmakeOut << "endforeach()\n\n";

        cmakeOut << "add_library(" << targetName << " SHARED\n";
        cmakeOut << "    " << QuotePath(bridgeCpp) << "\n";
        for (const auto& src : vScriptSources)
        {
            cmakeOut << "    " << QuotePath(src) << "\n";
        }
        for (const fs::path& source : vImGuiSources)
        {
            cmakeOut << "    " << QuotePath(source) << "\n";
        }
        cmakeOut << ")\n\n";

        cmakeOut << "set_target_properties(" << targetName << " PROPERTIES\n";
        cmakeOut << "    PREFIX \"\"\n";
        cmakeOut << "    OUTPUT_NAME \"" << targetName << "\"\n";
        cmakeOut << "    RUNTIME_OUTPUT_DIRECTORY " << QuotePath(scriptOutputDir) << "\n";
        cmakeOut << "    LIBRARY_OUTPUT_DIRECTORY " << QuotePath(scriptOutputDir) << "\n";
        cmakeOut << "    RUNTIME_OUTPUT_DIRECTORY_DEBUG " << QuotePath(scriptOutputDir) << "\n";
        cmakeOut << "    RUNTIME_OUTPUT_DIRECTORY_RELEASE " << QuotePath(scriptOutputDir) << "\n";
        cmakeOut << "    RUNTIME_OUTPUT_DIRECTORY_RELWITHDEBINFO " << QuotePath(scriptOutputDir) << "\n";
        cmakeOut << "    LIBRARY_OUTPUT_DIRECTORY_DEBUG " << QuotePath(scriptOutputDir) << "\n";
        cmakeOut << "    LIBRARY_OUTPUT_DIRECTORY_RELEASE " << QuotePath(scriptOutputDir) << "\n";
        cmakeOut << "    LIBRARY_OUTPUT_DIRECTORY_RELWITHDEBINFO " << QuotePath(scriptOutputDir) << "\n";
        cmakeOut << ")\n\n";

        cmakeOut << "target_compile_definitions(" << targetName
                 << " PRIVATE QUARK_SCRIPT_BUILD_DLL QUARKENGINE_RUNTIME_USE)\n";
        if (usesImGui)
        {
            cmakeOut << "target_compile_definitions(" << targetName
                     << " PRIVATE \"IMGUI_USER_CONFIG=\\\"QuarkEngine/ScriptImGuiConfig.h\\\"\")\n";
            cmakeOut << "if(NOT WIN32)\n";
            cmakeOut << "    target_compile_definitions(" << targetName
                     << " PRIVATE \"IMGUI_API=__attribute__((visibility(\\\"hidden\\\")))\")\n";
            cmakeOut << "endif()\n";
        }
        if (releaseBuild)
        {
            cmakeOut << "if(MSVC)\n";
#if defined(_DEBUG) || defined(DEBUG)
            cmakeOut << "    string(REPLACE \"/RTC1\" \"\" CMAKE_CXX_FLAGS_DEBUG \"${CMAKE_CXX_FLAGS_DEBUG}\")\n";
            cmakeOut << "    string(REPLACE \"/Od\" \"\" CMAKE_CXX_FLAGS_DEBUG \"${CMAKE_CXX_FLAGS_DEBUG}\")\n";
            cmakeOut << "    target_compile_options(" << targetName << " PRIVATE /O2 /Ob2 /Oi /Ot)\n";
            cmakeOut << "    target_link_options(" << targetName << " PRIVATE /OPT:REF /OPT:ICF /DEBUG:NONE)\n";
#else
            cmakeOut << "    target_compile_options(" << targetName << " PRIVATE /O2 /Ob2 /Oi /Ot /GL /DNDEBUG)\n";
            cmakeOut << "    target_link_options(" << targetName << " PRIVATE /LTCG /OPT:REF /OPT:ICF /DEBUG:NONE)\n";
#endif
            cmakeOut << "elseif(MINGW)\n";
            cmakeOut << "    target_compile_options(" << targetName
                     << " PRIVATE -O2 -fvisibility=hidden -fno-ident -DNDEBUG)\n";
            cmakeOut << "    target_link_options(" << targetName << " PRIVATE -s -Wl,--strip-all)\n";
            cmakeOut << "else()\n";
            cmakeOut << "    target_compile_options(" << targetName
                     << " PRIVATE -O3 -flto -fvisibility=hidden -fno-ident -DNDEBUG)\n";
            cmakeOut << "    if(APPLE)\n";
            cmakeOut << "        target_link_options(" << targetName << " PRIVATE -flto -Wl,-x)\n";
            cmakeOut << "    else()\n";
            cmakeOut << "        target_link_options(" << targetName << " PRIVATE -flto -s -Wl,--strip-all)\n";
            cmakeOut << "    endif()\n";
            cmakeOut << "endif()\n";
        }
        else
        {
            cmakeOut << "if(NOT MSVC)\n";
            cmakeOut << "    target_compile_options(" << targetName << " PRIVATE -g1)\n";
            cmakeOut << "endif()\n";
        }
        cmakeOut << "\n";

        cmakeOut << "target_include_directories(" << targetName << " PRIVATE\n";
        for (const fs::path& includeDir : sdkPaths.m_vIncludeDirs)
        {
            cmakeOut << "    " << QuotePath(includeDir) << "\n";
        }
        cmakeOut << "    " << QuotePath(projectRoot) << "\n";
        cmakeOut << "    " << QuotePath(projectRoot / "resources") << "\n";
        cmakeOut << ")\n\n";

        cmakeOut << "if(WIN32)\n";
        cmakeOut << "    add_library(QuarkCore SHARED IMPORTED GLOBAL)\n";
        cmakeOut << "    set_target_properties(QuarkCore PROPERTIES\n";
        cmakeOut << "        IMPORTED_IMPLIB " << QuotePath(quarkCoreLib) << "\n";
        cmakeOut << "        IMPORTED_LOCATION " << QuotePath(executableDir / "QuarkCore.dll") << "\n";
        cmakeOut << "    )\n\n";

        cmakeOut << "    add_library(QuarkEngine SHARED IMPORTED GLOBAL)\n";
        cmakeOut << "    set_target_properties(QuarkEngine PROPERTIES\n";
        cmakeOut << "        IMPORTED_IMPLIB " << QuotePath(quarkEngineLib) << "\n";
        cmakeOut << "        IMPORTED_LOCATION " << QuotePath(executableDir / "QuarkEngine.dll") << "\n";
        cmakeOut << "    )\n\n";

        if (fs::is_regular_file(sdl3Lib))
        {
            cmakeOut << "    add_library(SDL3 SHARED IMPORTED GLOBAL)\n";
            cmakeOut << "    set_target_properties(SDL3 PROPERTIES\n";
            cmakeOut << "        IMPORTED_IMPLIB " << QuotePath(sdl3Lib) << "\n";
            cmakeOut << "        IMPORTED_LOCATION " << QuotePath(executableDir / "SDL3.dll") << "\n";
            cmakeOut << "    )\n";
            cmakeOut << "    target_link_libraries(" << targetName << " PRIVATE QuarkEngine QuarkCore SDL3)\n";
        }
        else
        {
            cmakeOut << "    target_link_libraries(" << targetName << " PRIVATE QuarkEngine QuarkCore)\n";
        }
        cmakeOut << "else()\n";
        cmakeOut << "    set(CMAKE_POSITION_INDEPENDENT_CODE ON)\n";
        cmakeOut << "    if(APPLE)\n";
        cmakeOut << "        set(QC_PLATFORM_EXT \".dylib\")\n";
        cmakeOut << "    else()\n";
        cmakeOut << "        set(QC_PLATFORM_EXT \".so\")\n";
        cmakeOut << "    endif()\n\n";

        cmakeOut << "    find_library(QUARK_CORE_LOC NAMES QuarkCore libQuarkCore PATHS " << QuotePath(executableDir)
                 << " NO_DEFAULT_PATH)\n";
        cmakeOut << "    if(NOT QUARK_CORE_LOC)\n";
        cmakeOut << "        set(QUARK_CORE_LOC \"" << executableDir.generic_string()
                 << "/QuarkCore${QC_PLATFORM_EXT}\")\n";
        cmakeOut << "    endif()\n";
        cmakeOut << "    add_library(QuarkCore SHARED IMPORTED GLOBAL)\n";
        cmakeOut << "    set_target_properties(QuarkCore PROPERTIES IMPORTED_LOCATION \"${QUARK_CORE_LOC}\")\n\n";

        cmakeOut << "    find_library(QUARK_ENGINE_LOC NAMES QuarkEngine libQuarkEngine PATHS "
                 << QuotePath(executableDir) << " NO_DEFAULT_PATH)\n";
        cmakeOut << "    if(NOT QUARK_ENGINE_LOC)\n";
        cmakeOut << "        set(QUARK_ENGINE_LOC \"" << executableDir.generic_string()
                 << "/QuarkEngine${QC_PLATFORM_EXT}\")\n";
        cmakeOut << "    endif()\n";
        cmakeOut << "    add_library(QuarkEngine SHARED IMPORTED GLOBAL)\n";
        cmakeOut << "    set_target_properties(QuarkEngine PROPERTIES IMPORTED_LOCATION \"${QUARK_ENGINE_LOC}\")\n\n";

        cmakeOut << "    target_link_libraries(" << targetName << " PRIVATE QuarkEngine QuarkCore)\n";
        cmakeOut << "    find_library(SDL3_LOC NAMES SDL3 libSDL3 PATHS " << QuotePath(executableDir)
                 << " NO_DEFAULT_PATH)\n";
        cmakeOut << "    if(SDL3_LOC)\n";
        cmakeOut << "        add_library(SDL3 SHARED IMPORTED GLOBAL)\n";
        cmakeOut << "        set_target_properties(SDL3 PROPERTIES IMPORTED_LOCATION \"${SDL3_LOC}\")\n";
        cmakeOut << "        target_link_libraries(" << targetName << " PRIVATE SDL3)\n";
        cmakeOut << "    endif()\n\n";

        cmakeOut << "    if(APPLE)\n";
        cmakeOut << "        set_target_properties(" << targetName << " PROPERTIES\n";
        cmakeOut << "            BUILD_RPATH \"@loader_path;" << executableDir.generic_string() << "\"\n";
        cmakeOut << "            INSTALL_RPATH \"@loader_path;" << executableDir.generic_string() << "\"\n";
        cmakeOut << "        )\n";
        cmakeOut << "    elseif(UNIX)\n";
        cmakeOut << "        set_target_properties(" << targetName << " PROPERTIES\n";
        cmakeOut << "            BUILD_RPATH \"$ORIGIN;" << executableDir.generic_string() << "\"\n";
        cmakeOut << "            INSTALL_RPATH \"$ORIGIN;" << executableDir.generic_string() << "\"\n";
        cmakeOut << "        )\n";
        cmakeOut << "    endif()\n";
        cmakeOut << "endif()\n";
        cmakeOut.close();

        const fs::path cmakeBuild = buildDir /
#if defined(_WIN32) && (defined(__MINGW32__) || defined(__MINGW64__))
            "build-mingw";
#elif defined(_WIN32) && defined(_MSC_VER)
            "build-msvc";
#else
            "build-native";
#endif
        std::string cmakeCommand = "cmake";
        std::string configureCmd;
#if defined(_WIN32) && (defined(__MINGW32__) || defined(__MINGW64__))
        if (progressCallback)
        {
            progressCallback("Preparing bundled MinGW toolchain for script compilation...");
        }
        if (!quark::CBundledDevkit::Get().Extract(executableDir, errorMessage))
        {
            return false;
        }
        const fs::path toolchainRoot = quark::CBundledDevkit::Directory(executableDir);
        const fs::path toolchainBin = toolchainRoot / "bin";
        const fs::path toolchainCmake = toolchainBin / "cmake.exe";
        const fs::path toolchainCompiler = toolchainBin / "g++.exe";
        const fs::path toolchainCCompiler = toolchainBin / "gcc.exe";
        const fs::path toolchainNinja = toolchainBin / "ninja.exe";
        const fs::path toolchainWindres = toolchainBin / "windres.exe";

        cmakeCommand = QuotePath(toolchainCmake);
        const fs::path toolchainAr = toolchainCmake.parent_path() / "ar.exe";
        const fs::path toolchainRanlib = toolchainCmake.parent_path() / "ranlib.exe";
        if (!fs::is_regular_file(toolchainAr) || !fs::is_regular_file(toolchainRanlib))
        {
            errorMessage = "The bundled MinGW toolchain archive is missing ar.exe or ranlib.exe";
            return false;
        }
        ResetOutdatedCache(cmakeBuild, buildDir, toolchainCompiler);
        configureCmd = cmakeCommand + " -G Ninja -S " + QuotePath(buildDir) + " -B " + QuotePath(cmakeBuild) +
            " -DCMAKE_BUILD_TYPE=" + buildConfig + " -DCMAKE_AR=" + QuotePath(toolchainAr) +
            " -DCMAKE_RANLIB=" + QuotePath(toolchainRanlib) + " -DCMAKE_MAKE_PROGRAM=" + QuotePath(toolchainNinja) +
            " -DCMAKE_C_COMPILER=" + QuotePath(toolchainCCompiler) +
            " -DCMAKE_CXX_COMPILER=" + QuotePath(toolchainCompiler) +
            " -DCMAKE_RC_COMPILER=" + QuotePath(toolchainWindres);
#else
        ResetOutdatedCache(cmakeBuild, buildDir, {});
        configureCmd = "cmake -S " + QuotePath(buildDir) + " -B " + QuotePath(cmakeBuild);
#endif

        if (progressCallback)
        {
            progressCallback("Configuring script project...");
        }
        if (!RunBuildCommand(configureCmd, errorMessage, progressCallback))
        {
            return false;
        }

        const std::string ext = GetLibraryExtension();
        const std::string buildCmd = cmakeCommand + " --build " + QuotePath(cmakeBuild) + " --config " + buildConfig +
            " --target " + targetName +
            " --parallel 2"
#if defined(_WIN32) && (defined(__MINGW32__) || defined(__MINGW64__))
            " -- -k 0"
#endif
            ;
        if (progressCallback)
        {
            progressCallback("Compiling " + targetName + ext + " (" + buildConfig + ")...");
        }
        if (!RunBuildCommand(buildCmd, errorMessage, progressCallback))
        {
            return false;
        }

        std::vector<fs::path> vOutputs;
        for (const auto& name : GetLibraryFileNames(targetName))
        {
            vOutputs.push_back(scriptOutputDir / name);
            vOutputs.push_back(scriptOutputDir / buildConfig / name);
            vOutputs.push_back(cmakeBuild / buildConfig / name);
            vOutputs.push_back(cmakeBuild / name);
            vOutputs.push_back(cmakeBuild / "Debug" / name);
            vOutputs.push_back(cmakeBuild / "Release" / name);
        }

        std::error_code copyEc;
        bool copiedOutput = false;
        for (const auto& outPath : vOutputs)
        {
            if (fs::is_regular_file(outPath, copyEc))
            {
                fs::copy_file(outPath, fs::path(projectPath) / ("GameScripts" + ext),
                              fs::copy_options::overwrite_existing, copyEc);
                if (copyEc)
                {
                    errorMessage = "Failed to install built script library: " + copyEc.message();
                    return false;
                }
                fs::copy_file(outPath, fs::path(projectPath) / (gameName + ext), fs::copy_options::overwrite_existing,
                              copyEc);
                if (copyEc)
                {
                    errorMessage = "Failed to install built script library: " + copyEc.message();
                    return false;
                }
                copiedOutput = true;
                break;
            }
        }

        if (!copiedOutput)
        {
            errorMessage = "Script build succeeded but its output library was not found";
            return false;
        }

        std::ofstream abiMarkerFile(buildDir / "compiler-abi.txt", std::ios::trunc);
        abiMarkerFile << GetScriptCompilerAbi() << '\n';
        if (!abiMarkerFile)
        {
            errorMessage = "Failed to write script compiler ABI marker";
            return false;
        }

        std::ofstream profileMarkerFile(buildDir / "script-build-profile.txt", std::ios::trunc);
        profileMarkerFile << buildProfile << '\n';
        if (!profileMarkerFile)
        {
            errorMessage = "Failed to write script build profile marker";
            return false;
        }

        return true;
    }

    bool CScriptBuilder::BuildAndroid(const std::string& projectPath, const SAndroidScriptTarget& target,
                                      fs::path& outLibrary, std::string& errorMessage,
                                      const FProgressCallback& progressCallback)
    {
        const fs::path projectRoot(projectPath);
        std::error_code ec;
        std::vector<fs::path> vScriptSources;
        bool usesImGui = false;
        for (const fs::path& path : CScriptProjectLayout::FindScriptFiles(projectRoot))
        {
            if (path.extension() == ".cpp")
            {
                vScriptSources.push_back(path);
            }
            if (!usesImGui && SourceIncludesImGui(path))
            {
                usesImGui = true;
            }
        }
        if (vScriptSources.empty())
        {
            errorMessage = "No script source files (.cpp) found in project";
            return false;
        }

        const fs::path toolchainFile = target.m_NdkDirectory / "build" / "cmake" / "android.toolchain.cmake";
        if (!fs::is_regular_file(toolchainFile, ec))
        {
            errorMessage = "The Android NDK is missing its CMake toolchain file: " + toolchainFile.string();
            return false;
        }
        const fs::path engineLibrary = target.m_RuntimeLibraryDirectory / "libQuarkEngine.so";
        const fs::path coreLibrary = target.m_RuntimeLibraryDirectory / "libQuarkCore.so";
        const fs::path sdlLibrary = target.m_RuntimeLibraryDirectory / "libSDL3.so";
        if (!fs::is_regular_file(engineLibrary, ec) || !fs::is_regular_file(coreLibrary, ec))
        {
            errorMessage = "The Android engine libraries are missing in " + target.m_RuntimeLibraryDirectory.string();
            return false;
        }

        const fs::path executableDir = GetExecutableDirectory();
        SScriptSdkPaths sdkPaths;
        if (!CScriptProjectLayout::FindSdk(executableDir, sdkPaths, errorMessage))
        {
            return false;
        }

        const fs::path buildDir = projectRoot / CScriptProjectLayout::BUILD_DIRECTORY / "android" / target.m_Abi;
        fs::create_directories(buildDir, ec);
        if (ec)
        {
            errorMessage = "Failed to create the Android script build directory: " + ec.message();
            return false;
        }
        CScriptFieldAccessors::Write(projectPath, buildDir, vScriptSources);

        std::vector<fs::path> vImGuiSources;
        if (usesImGui)
        {
            for (const char* pName :
                 { "imgui.cpp", "imgui_demo.cpp", "imgui_draw.cpp", "imgui_tables.cpp", "imgui_widgets.cpp" })
            {
                const fs::path source = sdkPaths.m_ImGuiSourceDir / pName;
                if (!fs::is_regular_file(source, ec))
                {
                    errorMessage = "The script SDK is missing the ImGui source " + source.string();
                    return false;
                }
                vImGuiSources.push_back(source);
            }
            sdkPaths.m_vIncludeDirs.insert(sdkPaths.m_vIncludeDirs.begin(),
                                           { sdkPaths.m_ImGuiSourceDir.parent_path(), sdkPaths.m_ImGuiSourceDir });
        }

        const fs::path bridgeCpp = buildDir / "script_bridge.cpp";
        WriteBridgeSource(bridgeCpp, usesImGui);
        const fs::path outputDir = buildDir / "output";
        const fs::path cmakeFile = buildDir / "CMakeLists.txt";
        std::ofstream cmakeOut(cmakeFile, std::ios::binary | std::ios::trunc);
        if (!cmakeOut.is_open())
        {
            errorMessage = "Failed to create CMakeLists.txt for the Android script library";
            return false;
        }
        cmakeOut << "cmake_minimum_required(VERSION 3.16)\n";
        cmakeOut << "project(GameScripts LANGUAGES CXX)\n\n";
        cmakeOut << "set(CMAKE_CXX_STANDARD 20)\n";
        cmakeOut << "set(CMAKE_CXX_STANDARD_REQUIRED ON)\n";
        cmakeOut << "set(CMAKE_LIBRARY_OUTPUT_DIRECTORY " << QuotePath(outputDir) << ")\n\n";
        cmakeOut << "add_library(GameScripts SHARED\n";
        cmakeOut << "    " << QuotePath(bridgeCpp) << "\n";
        for (const fs::path& source : vScriptSources)
        {
            cmakeOut << "    " << QuotePath(source) << "\n";
        }
        for (const fs::path& source : vImGuiSources)
        {
            cmakeOut << "    " << QuotePath(source) << "\n";
        }
        cmakeOut << ")\n\n";
        cmakeOut << "target_compile_definitions(GameScripts PRIVATE QUARK_SCRIPT_BUILD_DLL QUARKENGINE_RUNTIME_USE)\n";
        if (usesImGui)
        {
            cmakeOut << "target_compile_definitions(GameScripts PRIVATE "
                        "\"IMGUI_USER_CONFIG=\\\"QuarkEngine/ScriptImGuiConfig.h\\\"\" "
                        "\"IMGUI_API=__attribute__((visibility(\\\"hidden\\\")))\")\n";
        }
        cmakeOut << "target_include_directories(GameScripts PRIVATE\n";
        for (const fs::path& includeDir : sdkPaths.m_vIncludeDirs)
        {
            cmakeOut << "    " << QuotePath(includeDir) << "\n";
        }
        cmakeOut << "    " << QuotePath(projectRoot) << "\n";
        cmakeOut << "    " << QuotePath(projectRoot / "resources") << "\n";
        cmakeOut << ")\n";
        if (target.m_ReleaseBuild)
        {
            cmakeOut << "target_compile_options(GameScripts PRIVATE -O2 -fvisibility=hidden -DNDEBUG)\n";
            cmakeOut << "target_link_options(GameScripts PRIVATE -s)\n";
        }
        else
        {
            cmakeOut << "target_compile_options(GameScripts PRIVATE -O1 -g1 -fvisibility=hidden)\n";
        }
        cmakeOut << "target_link_libraries(GameScripts PRIVATE " << QuotePath(engineLibrary) << " "
                 << QuotePath(coreLibrary);
        if (fs::is_regular_file(sdlLibrary, ec))
        {
            cmakeOut << " " << QuotePath(sdlLibrary);
        }
        cmakeOut << ")\n";
        cmakeOut.close();
        if (!cmakeOut)
        {
            errorMessage = "Failed to write CMakeLists.txt for the Android script library";
            return false;
        }

        std::string cmakeCommand = "cmake";
        std::string ninjaOption;
#if defined(_WIN32) && (defined(__MINGW32__) || defined(__MINGW64__))
        if (!quark::CBundledDevkit::Get().Extract(executableDir, errorMessage))
        {
            return false;
        }
        const fs::path toolchainBin = quark::CBundledDevkit::Directory(executableDir) / "bin";
        cmakeCommand = QuotePath(toolchainBin / "cmake.exe");
        ninjaOption = " -DCMAKE_MAKE_PROGRAM=" + QuotePath(toolchainBin / "ninja.exe");
#endif
        const fs::path cmakeBuild = buildDir / "build";
        const std::string configureCommand = cmakeCommand + " -G Ninja -S " + QuotePath(buildDir) + " -B " +
            QuotePath(cmakeBuild) + ninjaOption + " -DCMAKE_TOOLCHAIN_FILE=" + QuotePath(toolchainFile) +
            " -DANDROID_ABI=" + target.m_Abi + " -DANDROID_PLATFORM=android-" + std::to_string(target.m_ApiLevel) +
            " -DANDROID_STL=c++_shared -DCMAKE_BUILD_TYPE=" + (target.m_ReleaseBuild ? "Release" : "Debug");
        if (progressCallback)
        {
            progressCallback("Configuring Android scripts (" + target.m_Abi + ")...");
        }
        if (!RunBuildCommand(configureCommand, errorMessage, progressCallback))
        {
            return false;
        }
        if (progressCallback)
        {
            progressCallback("Compiling libGameScripts.so (" + target.m_Abi + ")...");
        }
        if (!RunBuildCommand(cmakeCommand + " --build " + QuotePath(cmakeBuild) + " --parallel 2", errorMessage,
                             progressCallback))
        {
            return false;
        }
        outLibrary = outputDir / "libGameScripts.so";
        if (!fs::is_regular_file(outLibrary, ec))
        {
            errorMessage = "The Android script build succeeded but libGameScripts.so was not found";
            return false;
        }
        return true;
    }

    fs::path CScriptBuilder::GetExecutableDirectory()
    {
#ifdef _WIN32
        std::wstring executablePath(MAX_PATH, L'\0');
        DWORD pathLength =
            GetModuleFileNameW(nullptr, executablePath.data(), static_cast<DWORD>(executablePath.size()));
        while (pathLength == executablePath.size())
        {
            executablePath.resize(executablePath.size() * 2);
            pathLength = GetModuleFileNameW(nullptr, executablePath.data(), static_cast<DWORD>(executablePath.size()));
        }
        executablePath.resize(pathLength);
        return fs::path(executablePath).parent_path();
#elif defined(__APPLE__)
        uint32_t size = 0;
        _NSGetExecutablePath(nullptr, &size);
        std::string path(size, '\0');
        if (_NSGetExecutablePath(&path[0], &size) == 0)
        {
            return fs::canonical(path.c_str()).parent_path();
        }
        return fs::current_path();
#else
        return fs::canonical("/proc/self/exe").parent_path();
#endif
    }

    std::string CScriptBuilder::GetLibraryExtension()
    {
#if defined(_WIN32)
        return ".dll";
#elif defined(__APPLE__)
        return ".dylib";
#else
        return ".so";
#endif
    }

    std::vector<std::string> CScriptBuilder::GetLibraryFileNames(const std::string& baseName)
    {
        const std::string ext = GetLibraryExtension();
        std::vector<std::string> vNames;
        vNames.push_back(baseName + ext);
        vNames.push_back("lib" + baseName + ext);
#if !defined(_WIN32)
        if (ext != ".so")
        {
            vNames.push_back(baseName + ".so");
            vNames.push_back("lib" + baseName + ".so");
        }
        if (ext != ".dylib")
        {
            vNames.push_back(baseName + ".dylib");
            vNames.push_back("lib" + baseName + ".dylib");
        }
#endif
        return vNames;
    }

    bool CScriptBuilder::HasMatchingCompilerAbi(const fs::path& projectPath)
    {
        std::ifstream abiFile(projectPath / ".script_build" / "compiler-abi.txt");
        std::string compilerAbi;
        std::getline(abiFile, compilerAbi);
        return compilerAbi == GetScriptCompilerAbi();
    }

    bool CScriptBuilder::IsReleaseBuild(const fs::path& projectPath)
    {
        std::ifstream profileFile(projectPath / ".script_build" / "script-build-profile.txt");
        std::string profile;
        std::getline(profileFile, profile);
        return profile.ends_with("-release");
    }
} // quark::script
