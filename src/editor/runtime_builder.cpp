#include "editor/runtime_builder.h"
#include "editor/android_builder.h"
#include "scripting/script_builder.h"

#include "engine/bundled_devkit.h"
#include "engine/process_runner.h"
#include "engine/scene_package.h"
#include "input_map.h"
#include "nlohmann/json.hpp"
#include "project.h"
#include "text_mesh.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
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

namespace
{
    bool IsSafeRelativePath(const fs::path& path)
    {
        if (path.empty() || path.is_absolute() || path.has_root_name())
        {
            return false;
        }
        for (const fs::path& component : path)
        {
            if (component == ".." || component == ".")
            {
                return false;
            }
        }
        return true;
    }

    std::string MakeSafeName(const std::string& name)
    {
        std::string safeName = name;
        for (char& character : safeName)
        {
            if (character == '<' || character == '>' || character == ':' || character == '"' || character == '/' ||
                character == '\\' || character == '|' || character == '?' || character == '*' || character == ';' ||
                character == '$' || character == '\n' || character == '\r')
            {
                character = '_';
            }
        }
        return safeName.empty() ? "Game" : safeName;
    }

    bool RunCommand(const std::string& command, std::string& errorMessage,
                    const CRuntimeBuilder::FProgressCallback& progressCallback)
    {
        if (progressCallback)
        {
            progressCallback("> " + command);
        }
        int result = -1;
        const bool started = quark::CProcessRunner::Run(
            command,
            [&progressCallback](const std::string& line)
            {
                if (progressCallback)
                {
                    progressCallback(line);
                }
            },
            result);
        if (!started)
        {
            errorMessage = "Failed to start runtime project build command";
            return false;
        }
        if (result == 0)
        {
            return true;
        }
        errorMessage = "Runtime project build command failed with exit code " + std::to_string(result);
        return false;
    }

    std::string QuotePath(const fs::path& path)
    {
        return "\"" + path.generic_string() + "\"";
    }

    fs::path GetExecutableDirectory()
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

    bool CopyRuntimeFile(const fs::path& executableDirectory, const fs::path& outputDirectory,
                         const std::string& fileName, std::string& errorMessage, bool required = true)
    {
        const fs::path sourcePath = executableDirectory / fileName;
        std::error_code error;
        if (!fs::is_regular_file(sourcePath, error))
        {
            if (!required)
            {
                return true;
            }
            errorMessage = "The engine release is missing runtime dependency: " + fileName;
            return false;
        }
        fs::copy_file(sourcePath, outputDirectory / fileName, fs::copy_options::overwrite_existing, error);
        if (error)
        {
            errorMessage = "Failed to copy runtime dependency " + fileName + ": " + error.message();
            return false;
        }
        return true;
    }

    bool CopyRuntimeLicenses(const fs::path& executableDirectory, const fs::path& outputDirectory,
                             std::string& errorMessage)
    {
        for (const std::string& fileName : std::vector<std::string>{ "LICENSE", "THIRD_PARTY_NOTICES.md" })
        {
            if (!CopyRuntimeFile(executableDirectory, outputDirectory, fileName, errorMessage))
            {
                return false;
            }
        }
        std::error_code error;
        const fs::path licenseDirectory = executableDirectory / "licenses";
        if (!fs::is_directory(licenseDirectory, error))
        {
            errorMessage = "The engine release is missing the licenses folder";
            return false;
        }
        fs::copy(licenseDirectory, outputDirectory / "licenses",
                 fs::copy_options::recursive | fs::copy_options::overwrite_existing, error);
        if (error)
        {
            errorMessage = "Failed to copy third-party licenses: " + error.message();
            return false;
        }
        return true;
    }

    bool PackageRuntimeShaders(const fs::path& dataPath, const fs::path& executableDirectory, std::string& errorMessage)
    {
        const std::vector<std::string> vShaderNames = { "lighting.vs",
                                                        "lighting.fs",
                                                        "shadow_depth.vs",
                                                        "shadow_depth.fs",
                                                        "skybox.vs",
                                                        "skybox.fs",
                                                        "bloom.vs",
                                                        "bloom.fs",
                                                        "light_2d.vs",
                                                        "light_2d.fs",
                                                        "light_2d_vulkan.vs",
                                                        "light_2d_vulkan.fs",
                                                        "light_2d_d3d11.vs",
                                                        "light_2d_d3d11.fs",
                                                        "post_process.vs",
                                                        "post_process.fs",
                                                        "lighting_vulkan.vs",
                                                        "lighting_vulkan.fs",
                                                        "shadow_depth_vulkan.vs",
                                                        "shadow_depth_vulkan.fs",
                                                        "skybox_vulkan.vs",
                                                        "skybox_vulkan.fs",
                                                        "bloom_vulkan.vs",
                                                        "bloom_vulkan.fs",
                                                        "post_process_vulkan.vs",
                                                        "post_process_vulkan.fs",
                                                        "lighting_d3d11.vs",
                                                        "lighting_d3d11.fs",
                                                        "shadow_depth_d3d11.vs",
                                                        "shadow_depth_d3d11.fs",
                                                        "skybox_d3d11.vs",
                                                        "skybox_d3d11.fs",
                                                        "bloom_d3d11.vs",
                                                        "bloom_d3d11.fs",
                                                        "post_process_d3d11.vs",
                                                        "post_process_d3d11.fs" };
        std::vector<std::pair<std::string, std::string>> vShaderEntries;
        const fs::path shaderDirectory = executableDirectory / "assets" / "shader";
        const fs::path fallbackShaderDirectory = fs::current_path() / "assets" / "shader";
        for (const std::string& shaderName : vShaderNames)
        {
            fs::path shaderPath = shaderDirectory / shaderName;
            std::error_code ec;
            if (!fs::is_regular_file(shaderPath, ec) && fs::is_regular_file(fallbackShaderDirectory / shaderName, ec))
            {
                shaderPath = fallbackShaderDirectory / shaderName;
            }
            std::ifstream shaderFile(shaderPath, std::ios::binary);
            if (!shaderFile)
            {
                errorMessage = "The engine release is missing shader: " + shaderName;
                return false;
            }
            const std::string shaderSource{ std::istreambuf_iterator<char>{ shaderFile },
                                            std::istreambuf_iterator<char>{} };
            if (shaderSource.empty())
            {
                errorMessage = "Shader file is empty: " + shaderName;
                return false;
            }
            vShaderEntries.emplace_back(shaderName, shaderSource);
        }
        return quark::CScenePackage::WriteFiles(dataPath / "shaders.pak", vShaderEntries, errorMessage);
    }

    std::string ToLowerAscii(std::string text)
    {
        std::transform(text.begin(), text.end(), text.begin(),
                       [](unsigned char c)
                       {
                           return static_cast<char>(std::tolower(c));
                       });
        return text;
    }

    bool IsProjectTextFile(const fs::path& filePath)
    {
        const std::string ext = ToLowerAscii(filePath.extension().string());
        return ext == ".json" || ext == ".prefab" || ext == ".quarkproj" || ext == ".cpp" || ext == ".hpp" ||
            ext == ".h" || ext == ".c" || ext == ".cc" || ext == ".cxx" || ext == ".hxx" || ext == ".inl";
    }

    std::string CollectProjectText(const fs::path& projectRoot)
    {
        constexpr std::uintmax_t MAX_TEXT_FILE_SIZE = 64ull * 1024ull * 1024ull;
        std::string text;
        std::error_code ec;
        fs::recursive_directory_iterator iterator(projectRoot, fs::directory_options::skip_permission_denied, ec);
        const fs::recursive_directory_iterator end;
        while (!ec && iterator != end)
        {
            const fs::directory_entry& entry = *iterator;
            const std::string name = entry.path().filename().string();
            if (entry.is_directory(ec) && (name == ".script_build" || name == "cmake-build" || name == ".git"))
            {
                iterator.disable_recursion_pending();
            }
            else if (entry.is_regular_file(ec) && IsProjectTextFile(entry.path()) &&
                     entry.file_size(ec) <= MAX_TEXT_FILE_SIZE)
            {
                std::ifstream file(entry.path(), std::ios::binary);
                text += ToLowerAscii({ std::istreambuf_iterator<char>{ file }, std::istreambuf_iterator<char>{} });
                text += '\n';
            }
            iterator.increment(ec);
        }
        return text;
    }

    bool IsRuntimeFontNeeded(const fs::path& fontPath, const std::string& projectText)
    {
        const std::string fileName = ToLowerAscii(fontPath.filename().string());
        if (fileName == "rubik-regular.ttf")
        {
            return true;
        }
        if (projectText.find("\"font_path\"") != std::string::npos &&
            fs::path(CFreetypeTextMesh::GetDefaultFontPath()).filename() == fontPath.filename())
        {
            return true;
        }
        return projectText.find(ToLowerAscii(fontPath.stem().string())) != std::string::npos;
    }

    bool PackageRuntimeFonts(const fs::path& dataPath, const fs::path& executableDirectory, const fs::path& projectRoot,
                             const std::string& sceneDocument, std::string& errorMessage)
    {
        const fs::path fontDirectory = executableDirectory / "assets" / "font";
        const std::string projectText = CollectProjectText(projectRoot) + ToLowerAscii(sceneDocument);
        std::error_code ec;
        std::vector<std::pair<std::string, std::string>> vFontEntries;
        if (fs::is_directory(fontDirectory, ec) && !ec)
        {
            for (const fs::directory_entry& entry : fs::directory_iterator(fontDirectory, ec))
            {
                if (ec || !entry.is_regular_file(ec))
                {
                    continue;
                }
                const std::string ext = ToLowerAscii(entry.path().extension().string());
                if ((ext != ".ttf" && ext != ".otf") || !IsRuntimeFontNeeded(entry.path(), projectText))
                {
                    continue;
                }
                std::ifstream fontFile(entry.path(), std::ios::binary);
                if (!fontFile)
                {
                    continue;
                }
                const std::string fontData{ std::istreambuf_iterator<char>{ fontFile },
                                            std::istreambuf_iterator<char>{} };
                vFontEntries.emplace_back(entry.path().filename().string(), fontData);
            }
        }
        return quark::CScenePackage::WriteFiles(dataPath / "fonts.pak", vFontEntries, errorMessage);
    }

    bool BuildRuntimeProject(const fs::path& buildRoot, const std::string& gameName, const fs::path& projectRoot,
                             const SProjectBuildSettings& buildSettings, std::string& errorMessage,
                             const CRuntimeBuilder::FProgressCallback& progressCallback)
    {
        std::error_code error;
        const auto buildId = std::chrono::steady_clock::now().time_since_epoch().count();
        const fs::path generatedProject =
            fs::temp_directory_path() / "QuarkEngineRuntime" / (gameName + "-" + std::to_string(buildId));
        fs::create_directories(generatedProject, error);
        if (error)
        {
            errorMessage = "Failed to create temporary runtime project: " + error.message();
            return false;
        }
        [[maybe_unused]] const auto generatedProjectCleanup =
            std::shared_ptr<void>(nullptr,
                                  [generatedProject](void*)
                                  {
                                      std::error_code cleanupError;
                                      fs::remove_all(generatedProject, cleanupError);
                                  });

        {
            const auto escapeRcString = [](const std::string& input) -> std::string
            {
                std::string out;
                out.reserve(input.size());
                for (char c : input)
                {
                    if (c == '"' || c == '\\')
                    {
                        out.push_back('\\');
                    }
                    if (c != '\r' && c != '\n')
                    {
                        out.push_back(c);
                    }
                }
                return out;
            };

            int aVerNums[4] = { 1, 0, 0, 0 };
            {
                int idx = 0;
                int cur = 0;
                bool hasDigit = false;
                for (char c : buildSettings.m_Version)
                {
                    if (c >= '0' && c <= '9')
                    {
                        cur = cur * 10 + (c - '0');
                        hasDigit = true;
                    }
                    else if (c == '.' && idx < 3)
                    {
                        aVerNums[idx++] = hasDigit ? cur : 0;
                        cur = 0;
                        hasDigit = false;
                    }
                }
                if (hasDigit && idx < 4)
                {
                    aVerNums[idx] = cur;
                }
            }

            const std::string productLabel =
                escapeRcString(buildSettings.m_ProductName.empty() ? gameName : buildSettings.m_ProductName);
            const std::string companyLabel =
                escapeRcString(buildSettings.m_CompanyName.empty() ? "DefaultCompany" : buildSettings.m_CompanyName);
            const std::string versionLabel =
                escapeRcString(buildSettings.m_Version.empty() ? "1.0.0" : buildSettings.m_Version);
            const std::string exeFileName = escapeRcString(gameName + ".exe");

            std::ofstream rcFile(generatedProject / "game_icon.rc", std::ios::binary | std::ios::trunc);
            if (!buildSettings.m_IconPath.empty())
            {
                std::error_code iconError;
                fs::copy_file(projectRoot / buildSettings.m_IconPath, generatedProject / "game.ico",
                              fs::copy_options::overwrite_existing, iconError);
                if (iconError)
                {
                    errorMessage = "Failed to prepare the game icon: " + iconError.message();
                    return false;
                }
                rcFile << "IDI_ICON1 ICON \"game.ico\"\n";
            }
            rcFile << "#include <winver.h>\n"
                   << "VS_VERSION_INFO VERSIONINFO\n"
                   << " FILEVERSION " << aVerNums[0] << "," << aVerNums[1] << "," << aVerNums[2] << "," << aVerNums[3]
                   << "\n"
                   << " PRODUCTVERSION " << aVerNums[0] << "," << aVerNums[1] << "," << aVerNums[2] << ","
                   << aVerNums[3] << "\n"
                   << " FILEFLAGSMASK 0x3fL\n"
                   << " FILEFLAGS 0x0L\n"
                   << " FILEOS VOS_NT_WINDOWS32\n"
                   << " FILETYPE VFT_APP\n"
                   << " FILESUBTYPE VFT2_UNKNOWN\n"
                   << "BEGIN\n"
                   << "    BLOCK \"StringFileInfo\"\n"
                   << "    BEGIN\n"
                   << "        BLOCK \"040904b0\"\n"
                   << "        BEGIN\n"
                   << "            VALUE \"CompanyName\", \"" << companyLabel << "\\0\"\n"
                   << "            VALUE \"FileDescription\", \"" << productLabel << "\\0\"\n"
                   << "            VALUE \"FileVersion\", \"" << versionLabel << "\\0\"\n"
                   << "            VALUE \"InternalName\", \"" << productLabel << "\\0\"\n"
                   << "            VALUE \"OriginalFilename\", \"" << exeFileName << "\\0\"\n"
                   << "            VALUE \"ProductName\", \"" << productLabel << "\\0\"\n"
                   << "            VALUE \"ProductVersion\", \"" << versionLabel << "\\0\"\n"
                   << "        END\n"
                   << "    END\n"
                   << "    BLOCK \"VarFileInfo\"\n"
                   << "    BEGIN\n"
                   << "        VALUE \"Translation\", 0x0409, 1200\n"
                   << "    END\n"
                   << "END\n";
            if (!rcFile)
            {
                errorMessage = "Failed to generate the Windows version/icon resource";
                return false;
            }
        }

        const fs::path entryPath = generatedProject / "main.cpp";
        std::ofstream entryFile(entryPath, std::ios::binary | std::ios::trunc);
        entryFile << R"(#if defined(_WIN32)
                #define WIN32_LEAN_AND_MEAN
                #include <windows.h>
                #else
                extern "C" int QuarkEngineRunGame();
                #endif

                int main()
                {
                #if defined(_WIN32)
                    HMODULE pEngine = LoadLibraryW(L"QuarkEngine.dll");
                    if (!pEngine)
                    {
                        return static_cast<int>(GetLastError());
                    }
                    using FQuarkEngineRunGame = int (*)();
                    const auto pfnRunGame = reinterpret_cast<FQuarkEngineRunGame>(
                        GetProcAddress(pEngine, "QuarkEngineRunGame"));
                    if (!pfnRunGame)
                    {
                        return static_cast<int>(GetLastError());
                    }
                    return pfnRunGame();
                #else
                    return QuarkEngineRunGame();
                #endif
                }
                )";
        entryFile.close();
        if (!entryFile)
        {
            errorMessage = "Failed to generate the game entry point";
            return false;
        }

        const fs::path cmakePath = generatedProject / "CMakeLists.txt";
        std::ofstream cmakeFile(cmakePath, std::ios::binary | std::ios::trunc);
        cmakeFile << R"CMAKE(cmake_minimum_required(VERSION 3.16)
                    project(QuarkGame LANGUAGES CXX)

                    set(CMAKE_CXX_STANDARD 20)
                    set(CMAKE_CXX_STANDARD_REQUIRED ON)

                    if(WIN32 AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/game_icon.rc")
                        enable_language(RC)
                        set(GAME_ICON_SOURCE game_icon.rc)
                    endif()

                    if(APPLE)
                        find_library(QUARK_ENGINE_LOC NAMES QuarkEngine libQuarkEngine PATHS "${ENGINE_SDK_DIR}" NO_DEFAULT_PATH)
                        if(NOT QUARK_ENGINE_LOC)
                            set(QUARK_ENGINE_LOC "${ENGINE_SDK_DIR}/QuarkEngine.dylib")
                        endif()
                        add_library(QuarkEngine SHARED IMPORTED GLOBAL)
                        set_target_properties(QuarkEngine PROPERTIES
                            IMPORTED_LOCATION "${QUARK_ENGINE_LOC}"
                        )
                    else()
                        find_library(QUARK_ENGINE_LOC NAMES QuarkEngine libQuarkEngine PATHS "${ENGINE_SDK_DIR}" NO_DEFAULT_PATH)
                        if(NOT QUARK_ENGINE_LOC)
                            set(QUARK_ENGINE_LOC "${ENGINE_SDK_DIR}/QuarkEngine.so")
                        endif()
                        add_library(QuarkEngine SHARED IMPORTED GLOBAL)
                        set_target_properties(QuarkEngine PROPERTIES
                            IMPORTED_LOCATION "${QUARK_ENGINE_LOC}"
                        )
                    endif()

                    add_executable(QuarkGame main.cpp ${GAME_ICON_SOURCE})
                    if(NOT WIN32)
                        target_link_libraries(QuarkGame PRIVATE QuarkEngine)
                    else()
                        target_link_options(QuarkGame PRIVATE
                            -static
                            -static-libgcc
                            -static-libstdc++
                        )
                    endif()
                    set_target_properties(QuarkGame PROPERTIES
                        OUTPUT_NAME "${GAME_EXECUTABLE_NAME}"
                        RUNTIME_OUTPUT_DIRECTORY "${GAME_OUTPUT_DIR}/$<0:>"
                    )

                    if(MSVC)
                        target_compile_options(QuarkGame PRIVATE $<$<CONFIG:Release>:/O2 /Ob2 /Oi /Ot /GL /DNDEBUG>)
                        target_link_options(QuarkGame PRIVATE $<$<CONFIG:Release>:/LTCG /OPT:REF /OPT:ICF /DEBUG:NONE>)
                    else()
                        target_compile_options(QuarkGame PRIVATE
                            "$<$<CONFIG:Release>:-O2>"
                            "$<$<CONFIG:Release>:-fvisibility=hidden>"
                            "$<$<CONFIG:Release>:-fno-ident>"
                            "$<$<CONFIG:Release>:-DNDEBUG>"
                        )
                        if(NOT WIN32)
                            target_compile_options(QuarkGame PRIVATE "$<$<CONFIG:Release>:-flto>")
                        endif()
                        if(WIN32)
                            target_link_options(QuarkGame PRIVATE
                                "$<$<CONFIG:Release>:-s>"
                                "$<$<CONFIG:Release>:-Wl,--strip-all>"
                            )
                        elseif(APPLE)
                            target_link_options(QuarkGame PRIVATE
                                "$<$<CONFIG:Release>:-flto>"
                                "$<$<CONFIG:Release>:-Wl,-x>"
                            )
                        else()
                            target_link_options(QuarkGame PRIVATE
                                "$<$<CONFIG:Release>:-flto>"
                                "$<$<CONFIG:Release>:-s>"
                                "$<$<CONFIG:Release>:-Wl,--strip-all>"
                            )
                        endif()
                    endif()

                    if(APPLE)
                        set_target_properties(QuarkGame PROPERTIES
                            BUILD_RPATH "@loader_path"
                            INSTALL_RPATH "@loader_path"
                        )
                    elseif(UNIX)
                        set_target_properties(QuarkGame PROPERTIES
                            BUILD_RPATH "$ORIGIN"
                            INSTALL_RPATH "$ORIGIN"
                        )
                    endif()
                    )CMAKE";
        cmakeFile.close();
        if (!cmakeFile)
        {
            errorMessage = "Failed to generate the game CMake project";
            return false;
        }

        const fs::path executableDirectory = GetExecutableDirectory();
        const fs::path cmakeBuild = generatedProject / "cmake-build";
        std::string cmakeCommand = "cmake";
        std::string configureCommand = cmakeCommand + " -S " + QuotePath(generatedProject) + " -B " +
            QuotePath(cmakeBuild) + " -DENGINE_SDK_DIR=" + QuotePath(executableDirectory) +
            " -DGAME_OUTPUT_DIR=" + QuotePath(buildRoot) + " -DGAME_EXECUTABLE_NAME=" + QuotePath(gameName);
#ifdef _WIN32
        if (progressCallback)
        {
            progressCallback("Preparing bundled Windows runtime toolchain...");
        }
        if (!quark::CBundledDevkit::Get().Extract(executableDirectory, errorMessage))
        {
            return false;
        }

        const fs::path devkitPath = quark::CBundledDevkit::Directory(executableDirectory);
        const fs::path toolchainBin = devkitPath / "bin";
        const fs::path toolchainAr = toolchainBin / "ar.exe";
        const fs::path toolchainRanlib = toolchainBin / "ranlib.exe";
        if (!fs::is_regular_file(toolchainBin / "g++.exe") || !fs::is_regular_file(toolchainBin / "ninja.exe") ||
            !fs::is_regular_file(toolchainBin / "windres.exe") || !fs::is_regular_file(toolchainAr) ||
            !fs::is_regular_file(toolchainRanlib) || !fs::is_regular_file(toolchainBin / "cmake.exe"))
        {
            errorMessage = "The bundled Windows runtime toolchain is incomplete: " + devkitPath.string();
            return false;
        }
        cmakeCommand = QuotePath(toolchainBin / "cmake.exe");
        configureCommand = cmakeCommand + " -G Ninja -S " + QuotePath(generatedProject) + " -B " +
            QuotePath(cmakeBuild) + " -DENGINE_SDK_DIR=" + QuotePath(executableDirectory) +
            " -DGAME_OUTPUT_DIR=" + QuotePath(buildRoot) + " -DGAME_EXECUTABLE_NAME=" + QuotePath(gameName) +
            " -DCMAKE_BUILD_TYPE=" + (buildSettings.m_Profile == EProjectBuildProfile::DEBUG ? "Debug" : "Release") +
            " -DCMAKE_AR=" + QuotePath(toolchainAr) + " -DCMAKE_RANLIB=" + QuotePath(toolchainRanlib) +
            " -DCMAKE_MAKE_PROGRAM=" + QuotePath(toolchainBin / "ninja.exe") +
            " -DCMAKE_CXX_COMPILER=" + QuotePath(toolchainBin / "g++.exe") +
            " -DCMAKE_RC_COMPILER=" + QuotePath(toolchainBin / "windres.exe");
#endif
        if (progressCallback)
        {
            progressCallback("Configuring generated runtime project...");
        }
        if (!RunCommand(configureCommand, errorMessage, progressCallback))
        {
            return false;
        }
        const std::string buildCommand = cmakeCommand + " --build " + QuotePath(cmakeBuild) + " --config " +
            (buildSettings.m_Profile == EProjectBuildProfile::DEBUG ? "Debug" : "Release") + " --target QuarkGame";
        if (progressCallback)
        {
            progressCallback("Compiling game executable...");
        }
        if (!RunCommand(buildCommand, errorMessage, progressCallback))
        {
            return false;
        }

#if defined(_WIN32)
        std::error_code dllError;
        for (const fs::directory_entry& entry : fs::directory_iterator(executableDirectory, dllError))
        {
            if (dllError)
            {
                errorMessage = "Failed to enumerate engine runtime dependencies: " + dllError.message();
                return false;
            }
            if (!entry.is_regular_file(dllError) || entry.path().extension() != ".dll")
            {
                continue;
            }
            fs::copy_file(entry.path(), buildRoot / entry.path().filename(), fs::copy_options::overwrite_existing,
                          dllError);
            if (dllError)
            {
                errorMessage =
                    "Failed to copy runtime dependency " + entry.path().filename().string() + ": " + dllError.message();
                return false;
            }
        }
#elif defined(__APPLE__)
        for (const std::string& fileName : std::vector<std::string>{
                 "QuarkCore.dylib", "QuarkEngine.dylib", "libSDL3.dylib", "libfreetype.dylib", "libassimp.dylib",
                 "libopenal.dylib", "libcurl.dylib", "libssl.dylib", "libcrypto.dylib", "libnghttp2.dylib" })
        {
            CopyRuntimeFile(executableDirectory, buildRoot, fileName, errorMessage, false);
        }
#else
        for (const std::string& fileName :
             std::vector<std::string>{ "QuarkCore.so", "QuarkEngine.so", "libSDL3.so", "libSDL3.so.0", "libfreetype.so",
                                       "libfreetype.so.6", "libassimp.so", "libassimp.so.6", "libopenal.so",
                                       "libopenal.so.1", "libcurl.so", "libssl.so", "libcrypto.so" })
        {
            CopyRuntimeFile(executableDirectory, buildRoot, fileName, errorMessage, false);
        }
#endif
        if (!CopyRuntimeLicenses(executableDirectory, buildRoot, errorMessage))
        {
            return false;
        }

        if (quark::script::CScriptBuilder::HasSources(projectRoot.string()))
        {
            const bool isReleaseProfile = (buildSettings.m_Profile == EProjectBuildProfile::RELEASE);
            std::string scriptBuildError;
            if (!quark::script::CScriptBuilder::Build(projectRoot.string(), gameName, scriptBuildError,
                                                      progressCallback, isReleaseProfile))
            {
                errorMessage = "Failed to build game scripts: " + scriptBuildError;
                return false;
            }
        }
        else if (progressCallback)
        {
            progressCallback("No game scripts found, skipping script build");
        }

        const std::string libExt =
#if defined(_WIN32)
            ".dll";
#elif defined(__APPLE__)
            ".dylib";
#else
            ".so";
#endif

        std::vector<std::string> vScriptNames = { "GameScripts" + libExt, "libGameScripts" + libExt, gameName + libExt,
                                                  "lib" + gameName + libExt };
#if !defined(_WIN32)
        if (libExt != ".so")
        {
            vScriptNames.push_back("GameScripts.so");
            vScriptNames.push_back("libGameScripts.so");
            vScriptNames.push_back(gameName + ".so");
            vScriptNames.push_back("lib" + gameName + ".so");
        }
        if (libExt != ".dylib")
        {
            vScriptNames.push_back("GameScripts.dylib");
            vScriptNames.push_back("libGameScripts.dylib");
            vScriptNames.push_back(gameName + ".dylib");
            vScriptNames.push_back("lib" + gameName + ".dylib");
        }
#endif

        std::vector<fs::path> vCandidateDlls;
        for (const auto& name : vScriptNames)
        {
            vCandidateDlls.push_back(projectRoot / name);
            vCandidateDlls.push_back(projectRoot / ".script_build" / "build" / "Debug" / name);
            vCandidateDlls.push_back(projectRoot / ".script_build" / "build" / "Release" / name);
            vCandidateDlls.push_back(projectRoot / ".script_build" / "build" / name);
        }

        for (const auto& srcDll : vCandidateDlls)
        {
            if (fs::is_regular_file(srcDll))
            {
                fs::copy_file(srcDll, buildRoot / (gameName + libExt), fs::copy_options::overwrite_existing, error);
                break;
            }
        }

        std::error_code cleanupEc;
        for (const fs::directory_entry& outEntry : fs::directory_iterator(buildRoot, cleanupEc))
        {
            if (cleanupEc || !outEntry.is_regular_file(cleanupEc))
            {
                continue;
            }
            const std::string ext = outEntry.path().extension().string();
            if (ext == ".pdb" || ext == ".ilk" || ext == ".lib" || ext == ".exp" || ext == ".obj")
            {
                fs::remove(outEntry.path(), cleanupEc);
            }
        }

        return true;
    }

    bool LaunchGame(const fs::path& executablePath, const fs::path& dataPath, std::string& errorMessage)
    {
#ifdef _WIN32
        const std::string command = "start \"\" " + QuotePath(executablePath) + " " + QuotePath(dataPath);
#else
        const std::string command = QuotePath(executablePath) + " " + QuotePath(dataPath) + " >/dev/null 2>&1 &";
#endif
        if (std::system(command.c_str()) == 0)
        {
            return true;
        }
        errorMessage = "Failed to launch the built game";
        return false;
    }

    bool IsExcludedScriptOrBuildFile(const fs::path& filePath)
    {
        std::string ext = filePath.extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c)
                       {
                           return static_cast<char>(std::tolower(c));
                       });
        if (ext == ".cpp" || ext == ".hpp" || ext == ".h" || ext == ".c" || ext == ".cc" || ext == ".cxx" ||
            ext == ".hxx" || ext == ".inl" || ext == ".ipp" || ext == ".pdb" || ext == ".lib" || ext == ".exp" ||
            ext == ".obj" || ext == ".ilk" || ext == ".idb" || ext == ".cmake")
        {
            return true;
        }
        const std::string fileName = filePath.filename().string();
        return fileName == "CMakeLists.txt";
    }

    bool CopyFilteredDirectory(const fs::path& srcDir, const fs::path& dstDir, std::error_code& error)
    {
        fs::create_directories(dstDir, error);
        if (error)
        {
            return false;
        }
        for (const fs::directory_entry& entry : fs::directory_iterator(srcDir, error))
        {
            if (error)
            {
                return false;
            }
            const fs::path entryPath = entry.path();
            const std::string name = entryPath.filename().string();
            if (name == ".script_build" || name == "cmake-build")
            {
                continue;
            }
            if (entry.is_directory(error))
            {
                if (!CopyFilteredDirectory(entryPath, dstDir / name, error))
                {
                    return false;
                }
            }
            else if (entry.is_regular_file(error))
            {
                if (IsExcludedScriptOrBuildFile(entryPath))
                {
                    continue;
                }
                fs::copy_file(entryPath, dstDir / name, fs::copy_options::overwrite_existing, error);
                if (error)
                {
                    return false;
                }
            }
        }
        return true;
    }
} // anonymous

bool CRuntimeBuilder::Build(const std::string& projectPath, const std::string& sceneDocument,
                            const CPreferences& preferences, const SProjectBuildSettings& buildSettings,
                            std::string& outputPath, std::string& errorMessage,
                            const FProgressCallback& progressCallback)
{
    const fs::path projectRoot = CProjectService::ResolveRoot(projectPath);
    if (projectRoot.empty())
    {
        errorMessage = "Could not locate the open project";
        return false;
    }
    if (progressCallback)
    {
        progressCallback("Preparing game build...");
    }
    const std::string rawProductName =
        buildSettings.m_ProductName.empty() ? projectRoot.filename().string() : buildSettings.m_ProductName;
    const std::string gameName = MakeSafeName(rawProductName);
    const std::vector<std::string> vSceneFiles = CProjectService::GetSceneFiles(projectRoot.string());
    if (std::find(vSceneFiles.begin(), vSceneFiles.end(), buildSettings.m_StartScene) == vSceneFiles.end())
    {
        errorMessage = "The selected start scene does not exist in the project";
        return false;
    }
    if (!buildSettings.m_IconPath.empty() &&
        (!IsSafeRelativePath(buildSettings.m_IconPath) || fs::path(buildSettings.m_IconPath).extension() != ".ico" ||
         !fs::is_regular_file(projectRoot / buildSettings.m_IconPath)))
    {
        errorMessage = "The selected game icon is missing or is not an ICO file";
        return false;
    }
    const bool androidBuild = buildSettings.m_Platform == EBuildPlatform::PLATFORM_ANDROID;
    const fs::path buildRoot = projectRoot / "Build" / (androidBuild ? gameName + "-Android" : gameName);
    const fs::path androidStaging = buildRoot / "android_staging";
    const fs::path dataPath = androidBuild ? androidStaging / "assets" / "data" : buildRoot / "data";
    std::error_code error;
    if (fs::exists(buildRoot, error))
    {
        fs::remove_all(buildRoot, error);
        if (error)
        {
            errorMessage = "Failed to clear the previous game build: " + error.message();
            return false;
        }
    }
    fs::create_directories(dataPath, error);
    if (error)
    {
        errorMessage = "Failed to create the game output directory: " + error.message();
        return false;
    }

    const fs::path projectResources = projectRoot / "resources";
    const bool hasProjectResources = fs::exists(projectResources, error) && fs::is_directory(projectResources, error);
    if (error)
    {
        errorMessage = "Failed to inspect game resources: " + error.message();
        return false;
    }
    if (hasProjectResources)
    {
        for (const fs::directory_entry& entry : fs::directory_iterator(projectResources, error))
        {
            if (error)
            {
                break;
            }
            const std::string resourceName = entry.path().filename().string();
            if (resourceName == "scenes.pak" || resourceName == "settings.pak" || resourceName == "shaders.pak" ||
                resourceName == "fonts.pak")
            {
                errorMessage = "Project resources cannot use reserved package name: " + resourceName;
                return false;
            }
            if (entry.is_directory(error))
            {
                if (!CopyFilteredDirectory(entry.path(), dataPath / entry.path().filename(), error))
                {
                    break;
                }
            }
            else if (entry.is_regular_file(error) && !IsExcludedScriptOrBuildFile(entry.path()))
            {
                fs::copy_file(entry.path(), dataPath / entry.path().filename(), fs::copy_options::overwrite_existing,
                              error);
                if (error)
                {
                    break;
                }
            }
        }
    }
    if (error)
    {
        errorMessage = "Failed to copy game resources: " + error.message();
        return false;
    }

    const fs::path currentScenePath = CProjectService::GetActiveScenePath(projectRoot.string());
    const fs::path currentSceneRelativePath = currentScenePath.lexically_relative(projectRoot);
    if (!quark::CScenePackage::Write(dataPath / "scenes.pak", sceneDocument, projectRoot, currentSceneRelativePath,
                                     errorMessage))
    {
        return false;
    }

    nlohmann::json runtimeConfig;
    runtimeConfig["editor_preferences"] = { { "renderer_backend", preferences.m_RendererBackend },
                                            { "msaa_samples", preferences.m_MsaaSamples },
                                            { "gpu_preference", preferences.m_GpuPreference },
                                            { "texture_filter", preferences.m_TextureFilter },
                                            { "vsync_enabled", buildSettings.m_VsyncEnabled },
                                            { "limit_fps", preferences.m_LimitFps },
                                            { "target_fps", preferences.m_TargetFps },
                                            { "background_red", preferences.m_BackgroundRed },
                                            { "background_green", preferences.m_BackgroundGreen },
                                            { "background_blue", preferences.m_BackgroundBlue },
                                            { "shadows_enabled", buildSettings.m_ShadowsEnabled },
                                            { "shadow_map_size", preferences.m_ShadowMapSize },
                                            { "shadow_bias", std::clamp(buildSettings.m_ShadowBias, 0.0001f, 0.05f) },
                                            { "shadow_filter_quality",
                                              std::clamp(buildSettings.m_ShadowFilterQuality, 0, 2) },
                                            { "skybox_enabled", buildSettings.m_SkyboxEnabled },
                                            { "tone_mapping_enabled", buildSettings.m_ToneMappingEnabled },
                                            { "exposure", std::clamp(buildSettings.m_Exposure, 0.2f, 3.0f) },
                                            { "bloom_strength", std::clamp(buildSettings.m_BloomStrength, 0.0f, 1.5f) },
                                            { "frustum_culling_enabled", preferences.m_FrustumCullingEnabled } };
    runtimeConfig["start_scene"] = buildSettings.m_StartScene;
    {
        nlohmann::json actionsJson = nlohmann::json::array();
        for (const auto& action : buildSettings.m_vInputActions)
        {
            nlohmann::json actionObj = nlohmann::json::object();
            actionObj["name"] = action.m_Name;
            nlohmann::json bindingsArr = nlohmann::json::array();
            for (const auto& binding : action.m_vBindings)
            {
                nlohmann::json bObj = nlohmann::json::object();
                switch (binding.m_Type)
                {
                    case EInputBindingType::KEY:
                        bObj["type"] = "key";
                        break;
                    case EInputBindingType::MOUSE_BUTTON:
                        bObj["type"] = "mouse";
                        break;
                    case EInputBindingType::GAMEPAD_BUTTON:
                        bObj["type"] = "gamepad_button";
                        break;
                }
                bObj["code"] = binding.m_Code;
                bObj["gamepad"] = binding.m_GamepadIndex;
                bindingsArr.push_back(std::move(bObj));
            }
            actionObj["bindings"] = std::move(bindingsArr);
            actionsJson.push_back(std::move(actionObj));
        }
        runtimeConfig["input_actions"] = std::move(actionsJson);
    }
    runtimeConfig["project_settings"] = {
        { "product_name", rawProductName },
        { "company_name", buildSettings.m_CompanyName },
        { "version", buildSettings.m_Version },
        { "window_width", std::clamp(buildSettings.m_WindowWidth, 320, 7680) },
        { "window_height", std::clamp(buildSettings.m_WindowHeight, 240, 4320) },
        { "fullscreen", buildSettings.m_Fullscreen },
        { "resizable_window", buildSettings.m_ResizableWindow },
        { "renderer_backend", buildSettings.m_RendererBackend },
        { "console_enabled", buildSettings.m_ConsoleEnabled },
        { "console_key", buildSettings.m_ConsoleKey },
        { "console_builtin_commands", buildSettings.m_BuiltinCommandsEnabled },
        { "imgui_enabled", buildSettings.m_ImGuiEnabled },
        { "physics_gravity", { buildSettings.m_Gravity.x, buildSettings.m_Gravity.y, buildSettings.m_Gravity.z } },
        { "physics_fixed_timestep", std::clamp(buildSettings.m_FixedTimestep, 0.002f, 0.1f) },
        { "physics_layers", buildSettings.m_PhysicsLayers.ToJson() },
        { "project_mode", CProjectService::GetModeName(buildSettings.m_Mode) },
        { "android_orientation", CProjectService::GetAndroidOrientationName(buildSettings.m_AndroidOrientation) },
        { "sorting_layers", buildSettings.m_SortingLayers.ToJson() }
    };
    std::vector<std::pair<std::string, std::string>> vSettingsEntries = { { "settings.json", runtimeConfig.dump(4) } };
    if (!buildSettings.m_IconPath.empty())
    {
        std::ifstream iconFile(projectRoot / buildSettings.m_IconPath, std::ios::binary);
        if (!iconFile)
        {
            errorMessage = "Failed to read the selected game icon";
            return false;
        }
        const std::string iconData{ std::istreambuf_iterator<char>{ iconFile }, std::istreambuf_iterator<char>{} };
        vSettingsEntries.emplace_back("game.ico", iconData);
    }
    if (!quark::CScenePackage::WriteFiles(dataPath / "settings.pak", vSettingsEntries, errorMessage))
    {
        return false;
    }
    if (!PackageRuntimeShaders(dataPath, GetExecutableDirectory(), errorMessage))
    {
        return false;
    }
    if (!PackageRuntimeFonts(dataPath, GetExecutableDirectory(), projectRoot, sceneDocument, errorMessage))
    {
        return false;
    }

    if (androidBuild)
    {
        if (!CopyRuntimeLicenses(GetExecutableDirectory(), androidStaging / "assets", errorMessage))
        {
            return false;
        }
        if (!CAndroidBuilder::Build(projectRoot, androidStaging, buildSettings,
                                    buildRoot / (gameName + CProjectService::GetAndroidOutputExtension(buildSettings)),
                                    errorMessage, progressCallback))
        {
            return false;
        }
        fs::remove_all(androidStaging, error);
        outputPath = buildRoot.string();
        return true;
    }
    if (progressCallback)
    {
        progressCallback("Preparing standalone runtime...");
    }
    if (!BuildRuntimeProject(buildRoot, gameName, projectRoot, buildSettings, errorMessage, progressCallback))
    {
        return false;
    }
    outputPath = buildRoot.string();
    return true;
}

bool CRuntimeBuilder::BuildAndRun(const std::string& projectPath, const std::string& sceneDocument,
                                  const CPreferences& preferences, const SProjectBuildSettings& buildSettings,
                                  std::string& outputPath, std::string& errorMessage,
                                  const FProgressCallback& progressCallback)
{
    if (!Build(projectPath, sceneDocument, preferences, buildSettings, outputPath, errorMessage, progressCallback))
    {
        return false;
    }
    const std::string rawProductName =
        buildSettings.m_ProductName.empty() ? fs::path(projectPath).filename().string() : buildSettings.m_ProductName;
    if (buildSettings.m_Platform == EBuildPlatform::PLATFORM_ANDROID)
    {
        return CAndroidBuilder::InstallAndRun(
            fs::path(outputPath) /
                (MakeSafeName(rawProductName) + CProjectService::GetAndroidOutputExtension(buildSettings)),
            CProjectService::GetAndroidPackage(buildSettings), errorMessage, progressCallback);
    }
#ifdef _WIN32
    const fs::path executablePath = fs::path(outputPath) / (MakeSafeName(rawProductName) + ".exe");
#else
    const fs::path executablePath = fs::path(outputPath) / MakeSafeName(rawProductName);
#endif
    if (progressCallback)
    {
        progressCallback("Launching game...");
    }
    return LaunchGame(executablePath, fs::path(outputPath) / "data", errorMessage);
}
