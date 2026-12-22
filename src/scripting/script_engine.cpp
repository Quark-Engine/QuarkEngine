#include "scripting/script_engine.h"
#include "scripting/script_build_diagnostics.h"
#include "scripting/script_ide_project.h"
#include "scripting/script_project_layout.h"
#include "QuarkEngine/SDK.h"
#include "editor/editor_hierarchy_utils.h"
#include "engine/animation_assets.h"
#include "engine/animator.h"
#include "engine/asset_paths.h"
#include "engine/audio_system.h"
#include "engine/process_runner.h"
#include "engine/bundled_devkit.h"
#include "engine/canvas_system.h"
#include "engine/localization.h"
#include "engine/component_factory_registry.h"
#include "engine/console_commands.h"
#include "engine/entity_resources.h"
#include "engine/particle_emitter.h"
#include "engine/particle_settings.h"
#include "engine/particle_system.h"
#include "engine/scene_document.h"
#include "engine/scene_files.h"
#include "engine/sprite_geometry.h"
#include "engine/sprite_system.h"
#include "engine/tilemap_rules.h"
#include "engine/transform.h"
#include "entity.h"
#include "project.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string_view>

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
        CCanvasGroupComponent* AcquireCanvasGroup(CScriptEntity* pEntity)
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            if (!pRaw || !pRaw->GetComponents())
            {
                return nullptr;
            }
            if (CCanvasGroupComponent* pGroup = pRaw->GetCanvasGroupComponent())
            {
                return pGroup;
            }
            auto pGroup = std::make_shared<CCanvasGroupComponent>();
            CCanvasGroupComponent* pResult = pGroup.get();
            pRaw->GetComponents()->AddComponent(std::move(pGroup));
            return pResult;
        }

        const char* GetScriptCompilerAbi()
        {
#if defined(_WIN32) && (defined(__MINGW32__) || defined(__MINGW64__))
            return "mingw";
#elif defined(_WIN32) && defined(_MSC_VER)
            return "msvc";
#elif defined(__APPLE__)
            return "apple-clang";
#else
            return "native";
#endif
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

        bool HasMatchingScriptCompilerAbi(const fs::path& projectPath)
        {
            std::ifstream abiFile(projectPath / ".script_build" / "compiler-abi.txt");
            std::string compilerAbi;
            std::getline(abiFile, compilerAbi);
            return compilerAbi == GetScriptCompilerAbi();
        }

        bool IsReleaseScriptBuild(const fs::path& projectPath)
        {
            std::ifstream profileFile(projectPath / ".script_build" / "script-build-profile.txt");
            std::string profile;
            std::getline(profileFile, profile);
            return profile.ends_with("-release");
        }

        std::string Trim(const std::string& str)
        {
            size_t first = str.find_first_not_of(" \t\r\n");
            if (first == std::string::npos)
            {
                return "";
            }
            size_t last = str.find_last_not_of(" \t\r\n");
            return str.substr(first, (last - first + 1));
        }

        std::string StripComments(const std::string& source)
        {
            std::string result;
            result.reserve(source.size());

            bool inBlockComment = false;
            bool inLineComment = false;
            bool inString = false;

            for (size_t i = 0; i < source.size(); ++i)
            {
                char c = source[i];
                char next = (i + 1 < source.size()) ? source[i + 1] : '\0';

                if (inBlockComment)
                {
                    if (c == '*' && next == '/')
                    {
                        inBlockComment = false;
                        ++i;
                    }
                    continue;
                }

                if (inLineComment)
                {
                    if (c == '\n' || c == '\r')
                    {
                        inLineComment = false;
                        result += c;
                    }
                    continue;
                }

                if (inString)
                {
                    result += c;
                    if (c == '\\' && next != '\0')
                    {
                        result += next;
                        ++i;
                    }
                    else if (c == '"')
                    {
                        inString = false;
                    }
                    continue;
                }

                if (c == '/' && next == '*')
                {
                    inBlockComment = true;
                    ++i;
                    continue;
                }

                if (c == '/' && next == '/')
                {
                    inLineComment = true;
                    ++i;
                    continue;
                }

                if (c == '"')
                {
                    inString = true;
                    result += c;
                    continue;
                }

                result += c;
            }

            return result;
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
                pathLength =
                    GetModuleFileNameW(nullptr, executablePath.data(), static_cast<DWORD>(executablePath.size()));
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

        std::string QuotePath(const fs::path& path)
        {
            return "\"" + path.generic_string() + "\"";
        }

#if defined(_WIN32) && (defined(__MINGW32__) || defined(__MINGW64__))
        void ResetCacheForOtherCompiler(const fs::path& cmakeBuild, const fs::path& compiler)
        {
            std::ifstream cacheFile(cmakeBuild / "CMakeCache.txt");
            if (!cacheFile)
            {
                return;
            }
            const std::string prefix = "CMAKE_CXX_COMPILER:";
            std::string line;
            while (std::getline(cacheFile, line))
            {
                if (line.rfind(prefix, 0) != 0)
                {
                    continue;
                }
                const size_t valueStart = line.find('=');
                std::string cachedCompiler =
                    valueStart == std::string::npos ? std::string() : line.substr(valueStart + 1);
                while (!cachedCompiler.empty() && (cachedCompiler.back() == '\r' || cachedCompiler.back() == ' '))
                {
                    cachedCompiler.pop_back();
                }
                cacheFile.close();
                if (cachedCompiler != compiler.generic_string())
                {
                    std::error_code ec;
                    fs::remove(cmakeBuild / "CMakeCache.txt", ec);
                    fs::remove_all(cmakeBuild / "CMakeFiles", ec);
                }
                return;
            }
        }
#endif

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

        std::string GetScriptLibraryExtension()
        {
#if defined(_WIN32)
            return ".dll";
#elif defined(__APPLE__)
            return ".dylib";
#else
            return ".so";
#endif
        }

        std::vector<std::string> GetScriptLibraryFileNames(const std::string& baseName)
        {
            const std::string ext = GetScriptLibraryExtension();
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

        bool RunBuildCommand(const std::string& command, std::string& errorMessage,
                             const CScriptEngine::FProgressCallback& progressCallback)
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

        template <typename TComponent> TComponent* FindOptionalComponent(CScriptEntity* pEntity)
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            return pRaw ? pRaw->Get<TComponent>() : nullptr;
        }

        template <typename TComponent> TComponent* FindScriptComponent(CScriptEntity* pEntity)
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            if (!pRaw)
            {
                return nullptr;
            }
            TComponent* pComponent = pRaw->Get<TComponent>();
            if (!pComponent)
            {
                static const std::string s_TypeName = TComponent().GetTypeName();
                CScriptEngine::Get().WarnOnce("'" + pRaw->m_Name + "' has no " + s_TypeName +
                                              " component; the call was ignored");
            }
            return pComponent;
        }

        CAudioSourceComponent* FindAudioSource(CScriptEntity* pEntity)
        {
            return FindScriptComponent<CAudioSourceComponent>(pEntity);
        }

        CParticleSystemComponent* FindParticleSystem(CScriptEntity* pEntity)
        {
            return FindScriptComponent<CParticleSystemComponent>(pEntity);
        }

        std::string ShortFunctionName(const char* pSignature)
        {
            const std::string signature = pSignature ? pSignature : "";
            std::string name = signature.substr(0, signature.find('('));
            const size_t space = name.find_last_of(" *&");
            if (space != std::string::npos)
            {
                name.erase(0, space + 1);
            }
            constexpr std::string_view NAMESPACE = "quark::script::";
            if (name.compare(0, NAMESPACE.size(), NAMESPACE) == 0)
            {
                name.erase(0, NAMESPACE.size());
            }
            return name.empty() ? "SDK" : name;
        }

        quark::CParticleEmitter* FindParticleEmitter(CScriptEntity* pEntity)
        {
            CParticleSystemComponent* pParticles = FindParticleSystem(pEntity);
            return pParticles && pParticles->m_Enabled ? &quark::CParticleSystem::Get().Awake(*pParticles) : nullptr;
        }

        bool IsSameOrDescendant(const CScene& scene, int entityIndex, int ancestorIndex)
        {
            constexpr int MAX_DEPTH = 64;
            const int entityCount = static_cast<int>(scene.m_vEntities.size());
            int current = entityIndex;
            for (int depth = 0; depth < MAX_DEPTH && current >= 0 && current < entityCount; ++depth)
            {
                if (current == ancestorIndex)
                {
                    return true;
                }
                current = scene.m_vEntities[static_cast<size_t>(current)].m_ParentId;
            }
            return false;
        }

        template <typename TAction>
        void ForEachParticleSystem(CScriptEntity* pEntity, bool withChildren, const TAction& action)
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            const int rootIndex = pScene && pRaw ? quark::IndexOfEntity(*pScene, *pRaw) : -1;
            if (rootIndex < 0)
            {
                return;
            }
            for (int i = 0; i < static_cast<int>(pScene->m_vEntities.size()); ++i)
            {
                CParticleSystemComponent* pParticles =
                    pScene->m_vEntities[static_cast<size_t>(i)].Get<CParticleSystemComponent>();
                if (pParticles && pParticles->m_Enabled &&
                    (i == rootIndex || (withChildren && IsSameOrDescendant(*pScene, i, rootIndex))))
                {
                    action(*pParticles, quark::CParticleSystem::Get().Awake(*pParticles));
                }
            }
        }

        void SetParticleProperty(quark::SParticleSettings& settings, quark::script::EParticleSystemProperty property,
                                 float value)
        {
            using quark::script::EParticleSystemProperty;
            quark::SParticleMainModule& main = settings.m_Main;
            const float bounded = std::clamp(value, -quark::particles::VALUE_LIMIT, quark::particles::VALUE_LIMIT);
            switch (property)
            {
                case EParticleSystemProperty::DURATION:
                    main.m_Duration = bounded;
                    break;
                case EParticleSystemProperty::LOOP:
                    main.m_Loop = bounded != 0.0f;
                    break;
                case EParticleSystemProperty::START_DELAY:
                    main.m_StartDelay.SetConstant(bounded);
                    break;
                case EParticleSystemProperty::START_LIFETIME:
                    main.m_StartLifetime.SetConstant(bounded);
                    break;
                case EParticleSystemProperty::START_SPEED:
                    main.m_StartSpeed.SetConstant(bounded);
                    break;
                case EParticleSystemProperty::START_SIZE:
                    main.m_StartSize.SetConstant(bounded);
                    break;
                case EParticleSystemProperty::START_ROTATION:
                    main.m_StartRotation.SetConstant(bounded);
                    break;
                case EParticleSystemProperty::GRAVITY_MODIFIER:
                    main.m_GravityModifier = bounded;
                    break;
                case EParticleSystemProperty::SIMULATION_SPEED:
                    main.m_SimulationSpeed = bounded;
                    break;
                case EParticleSystemProperty::MAX_PARTICLES:
                    main.m_MaxParticles = static_cast<int>(bounded);
                    break;
                case EParticleSystemProperty::PLAY_ON_AWAKE:
                    main.m_PlayOnAwake = bounded != 0.0f;
                    break;
                case EParticleSystemProperty::EMISSION_ENABLED:
                    settings.m_Emission.m_Enabled = bounded != 0.0f;
                    break;
                case EParticleSystemProperty::RATE_OVER_TIME:
                    settings.m_Emission.m_RateOverTime = bounded;
                    break;
                case EParticleSystemProperty::RATE_OVER_DISTANCE:
                    settings.m_Emission.m_RateOverDistance = bounded;
                    break;
                case EParticleSystemProperty::SHAPE_RADIUS:
                    settings.m_Shape.m_Radius = bounded;
                    break;
                case EParticleSystemProperty::SHAPE_ANGLE:
                    settings.m_Shape.m_Angle = bounded;
                    break;
            }
            quark::particles::Sanitize(settings);
        }

        float GetParticleProperty(const quark::SParticleSettings& settings,
                                  quark::script::EParticleSystemProperty property)
        {
            using quark::script::EParticleSystemProperty;
            const quark::SParticleMainModule& main = settings.m_Main;
            switch (property)
            {
                case EParticleSystemProperty::DURATION:
                    return main.m_Duration;
                case EParticleSystemProperty::LOOP:
                    return main.m_Loop ? 1.0f : 0.0f;
                case EParticleSystemProperty::START_DELAY:
                    return main.m_StartDelay.m_Min;
                case EParticleSystemProperty::START_LIFETIME:
                    return main.m_StartLifetime.m_Min;
                case EParticleSystemProperty::START_SPEED:
                    return main.m_StartSpeed.m_Min;
                case EParticleSystemProperty::START_SIZE:
                    return main.m_StartSize.m_Min;
                case EParticleSystemProperty::START_ROTATION:
                    return main.m_StartRotation.m_Min;
                case EParticleSystemProperty::GRAVITY_MODIFIER:
                    return main.m_GravityModifier;
                case EParticleSystemProperty::SIMULATION_SPEED:
                    return main.m_SimulationSpeed;
                case EParticleSystemProperty::MAX_PARTICLES:
                    return static_cast<float>(main.m_MaxParticles);
                case EParticleSystemProperty::PLAY_ON_AWAKE:
                    return main.m_PlayOnAwake ? 1.0f : 0.0f;
                case EParticleSystemProperty::EMISSION_ENABLED:
                    return settings.m_Emission.m_Enabled ? 1.0f : 0.0f;
                case EParticleSystemProperty::RATE_OVER_TIME:
                    return settings.m_Emission.m_RateOverTime;
                case EParticleSystemProperty::RATE_OVER_DISTANCE:
                    return settings.m_Emission.m_RateOverDistance;
                case EParticleSystemProperty::SHAPE_RADIUS:
                    return settings.m_Shape.m_Radius;
                case EParticleSystemProperty::SHAPE_ANGLE:
                    return settings.m_Shape.m_Angle;
            }
            return 0.0f;
        }

        Vec3 AudioSourcePosition(CScriptEntity* pEntity)
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            if (!pScene || !pRaw)
            {
                return { 0.0f, 0.0f, 0.0f };
            }
            const int index = quark::IndexOfEntity(*pScene, *pRaw);
            if (index < 0)
            {
                return { 0.0f, 0.0f, 0.0f };
            }
            const Mat4 world = quark::ComposeWorld(*pScene, index);
            return { world.m[12], world.m[13], world.m[14] };
        }

        void SetAudioProperty(CAudioSourceComponent& source, quark::script::EAudioSourceProperty property, float value)
        {
            using quark::script::EAudioSourceProperty;
            switch (property)
            {
                case EAudioSourceProperty::VOLUME:
                    source.m_Volume = std::clamp(value, 0.0f, 1.0f);
                    break;
                case EAudioSourceProperty::PITCH:
                    source.m_Pitch =
                        std::clamp(value, CAudioSourceComponent::MIN_PITCH, CAudioSourceComponent::MAX_PITCH);
                    break;
                case EAudioSourceProperty::STEREO_PAN:
                    source.m_StereoPan = std::clamp(value, -1.0f, 1.0f);
                    break;
                case EAudioSourceProperty::SPATIAL_BLEND:
                    source.m_SpatialBlend = std::clamp(value, 0.0f, 1.0f);
                    break;
                case EAudioSourceProperty::MIN_DISTANCE:
                    source.m_MinDistance = std::max(value, 0.0f);
                    source.m_MaxDistance = std::max(source.m_MaxDistance, source.m_MinDistance);
                    break;
                case EAudioSourceProperty::MAX_DISTANCE:
                    source.m_MaxDistance = std::max(value, source.m_MinDistance);
                    break;
                case EAudioSourceProperty::ROLLOFF_MODE:
                    source.m_RolloffMode =
                        static_cast<int>(value) == 1 ? ::EAudioRolloffMode::LINEAR : ::EAudioRolloffMode::LOGARITHMIC;
                    break;
                case EAudioSourceProperty::LOOP:
                    source.m_Loop = value != 0.0f;
                    break;
                case EAudioSourceProperty::MUTE:
                    source.m_Mute = value != 0.0f;
                    break;
                case EAudioSourceProperty::PLAY_ON_AWAKE:
                    source.m_PlayOnAwake = value != 0.0f;
                    break;
                case EAudioSourceProperty::TIME:
                    quark::CAudioSystem::Get().SetTime(source, value);
                    break;
            }
        }

        float GetAudioProperty(const CAudioSourceComponent& source, quark::script::EAudioSourceProperty property)
        {
            using quark::script::EAudioSourceProperty;
            switch (property)
            {
                case EAudioSourceProperty::VOLUME:
                    return source.m_Volume;
                case EAudioSourceProperty::PITCH:
                    return source.m_Pitch;
                case EAudioSourceProperty::STEREO_PAN:
                    return source.m_StereoPan;
                case EAudioSourceProperty::SPATIAL_BLEND:
                    return source.m_SpatialBlend;
                case EAudioSourceProperty::MIN_DISTANCE:
                    return source.m_MinDistance;
                case EAudioSourceProperty::MAX_DISTANCE:
                    return source.m_MaxDistance;
                case EAudioSourceProperty::ROLLOFF_MODE:
                    return static_cast<float>(source.m_RolloffMode);
                case EAudioSourceProperty::LOOP:
                    return source.m_Loop ? 1.0f : 0.0f;
                case EAudioSourceProperty::MUTE:
                    return source.m_Mute ? 1.0f : 0.0f;
                case EAudioSourceProperty::PLAY_ON_AWAKE:
                    return source.m_PlayOnAwake ? 1.0f : 0.0f;
                case EAudioSourceProperty::TIME:
                    return quark::CAudioSystem::Get().GetTime(source);
            }
            return 0.0f;
        }

        int CopyToBuffer(const std::string& text, char* pOutBuffer, int bufferSize)
        {
            if (pOutBuffer && bufferSize > 0)
            {
                std::snprintf(pOutBuffer, static_cast<size_t>(bufferSize), "%s", text.c_str());
            }
            return static_cast<int>(text.size());
        }

        std::vector<std::string> ReadArguments(const char* const* apArguments, int argumentCount)
        {
            std::vector<std::string> vArguments;
            for (int i = 0; apArguments && i < argumentCount; ++i)
            {
                vArguments.emplace_back(apArguments[i] ? apArguments[i] : "");
            }
            return vArguments;
        }
    } // anonymous

    bool CScriptHeaderParser::ParseHeader(const std::string& filePath, SParsedScriptInfo& outInfo)
    {
        std::ifstream file(filePath);
        if (!file.is_open())
        {
            return false;
        }

        std::stringstream buffer;
        buffer << file.rdbuf();
        std::string content = StripComments(buffer.str());

        size_t classPos = content.find("class ");
        std::string className;
        size_t classBodyStart = std::string::npos;

        while (classPos != std::string::npos)
        {
            size_t nameStart = content.find_first_not_of(" \t\r\n", classPos + 6);
            if (nameStart == std::string::npos)
            {
                break;
            }

            size_t nameEnd = content.find_first_of(" \t\r\n:{", nameStart);
            if (nameEnd == std::string::npos)
            {
                break;
            }

            std::string candidateName = content.substr(nameStart, nameEnd - nameStart);

            size_t colonPos = content.find(':', nameEnd);
            size_t openBrace = content.find('{', nameEnd);

            if (colonPos != std::string::npos && colonPos < openBrace)
            {
                std::string inheritance = content.substr(colonPos + 1, openBrace - (colonPos + 1));
                if (inheritance.find("IScript") != std::string::npos)
                {
                    className = candidateName;
                    classBodyStart = openBrace + 1;
                    break;
                }
            }

            classPos = content.find("class ", classPos + 6);
        }

        if (className.empty() || classBodyStart == std::string::npos)
        {
            return false;
        }

        outInfo.m_ClassName = className;
        outInfo.m_HeaderPath = filePath;
        outInfo.m_vFields.clear();

        int braceDepth = 1;
        size_t classBodyEnd = std::string::npos;
        for (size_t i = classBodyStart; i < content.size(); ++i)
        {
            if (content[i] == '{')
            {
                ++braceDepth;
            }
            else if (content[i] == '}')
            {
                --braceDepth;
                if (braceDepth == 0)
                {
                    classBodyEnd = i;
                    break;
                }
            }
        }

        if (classBodyEnd == std::string::npos)
        {
            return false;
        }

        std::string body = content.substr(classBodyStart, classBodyEnd - classBodyStart);

        bool isPublic = false;
        size_t pos = 0;
        while (pos < body.size())
        {
            size_t nextSemicolon = body.find(';', pos);
            size_t nextColon = body.find(':', pos);

            if (nextColon != std::string::npos && (nextSemicolon == std::string::npos || nextColon < nextSemicolon))
            {
                std::string label = Trim(body.substr(pos, nextColon - pos));
                if (label == "public" || label.find("public") != std::string::npos)
                {
                    isPublic = true;
                }
                else if (label == "private" || label == "protected" || label.find("private") != std::string::npos ||
                         label.find("protected") != std::string::npos)
                {
                    isPublic = false;
                }
                pos = nextColon + 1;
                continue;
            }

            if (nextSemicolon == std::string::npos)
            {
                break;
            }

            std::string statement = Trim(body.substr(pos, nextSemicolon - pos));
            pos = nextSemicolon + 1;

            if (!isPublic || statement.empty())
            {
                continue;
            }

            if (statement.find('(') != std::string::npos || statement.find(')') != std::string::npos)
            {
                continue;
            }
            if (statement.rfind("using ", 0) == 0 || statement.rfind("typedef ", 0) == 0 ||
                statement.rfind("struct ", 0) == 0 || statement.rfind("class ", 0) == 0 ||
                statement.rfind("enum ", 0) == 0 || statement.rfind("friend ", 0) == 0)
            {
                continue;
            }

            std::string decl = statement;
            std::string defaultValStr;
            size_t eqPos = decl.find('=');
            if (eqPos != std::string::npos)
            {
                defaultValStr = Trim(decl.substr(eqPos + 1));
                decl = Trim(decl.substr(0, eqPos));
            }

            std::istringstream iss(decl);
            std::string typeToken;
            std::string nameToken;
            iss >> typeToken;
            if (typeToken == "unsigned" || typeToken == "signed" || typeToken == "std::")
            {
                std::string subType;
                iss >> subType;
                typeToken += " " + subType;
            }
            iss >> nameToken;

            nameToken = Trim(nameToken);
            if (nameToken.empty())
            {
                continue;
            }

            SScriptField field;
            field.m_Name = nameToken;

            if (typeToken == "float" || typeToken == "double")
            {
                field.m_Type = EScriptFieldType::FLOAT;
                if (!defaultValStr.empty())
                {
                    try
                    {
                        std::string num = defaultValStr;
                        if (!num.empty() && (num.back() == 'f' || num.back() == 'F'))
                        {
                            num.pop_back();
                        }
                        field.m_FloatValue = std::stof(num);
                    }
                    catch (...)
                    {
                        field.m_FloatValue = 0.0f;
                    }
                }
            }
            else if (typeToken == "int" || typeToken == "int32_t" || typeToken == "long")
            {
                field.m_Type = EScriptFieldType::INT;
                if (!defaultValStr.empty())
                {
                    try
                    {
                        field.m_IntValue = std::stoi(defaultValStr);
                    }
                    catch (...)
                    {
                        field.m_IntValue = 0;
                    }
                }
            }
            else if (typeToken == "bool")
            {
                field.m_Type = EScriptFieldType::BOOL;
                if (!defaultValStr.empty())
                {
                    field.m_BoolValue = (defaultValStr == "true" || defaultValStr == "1");
                }
            }
            else if (typeToken == "std::string" || typeToken == "string")
            {
                field.m_Type = EScriptFieldType::STRING;
                if (!defaultValStr.empty())
                {
                    if (defaultValStr.size() >= 2 && defaultValStr.front() == '"' && defaultValStr.back() == '"')
                    {
                        field.m_StringValue = defaultValStr.substr(1, defaultValStr.size() - 2);
                    }
                    else
                    {
                        field.m_StringValue = defaultValStr;
                    }
                }
            }
            else if (typeToken == "Vec3" || typeToken == "Vector3" || typeToken == "qc::Vec3")
            {
                field.m_Type = EScriptFieldType::VEC3;
                if (!defaultValStr.empty())
                {
                    size_t braceStart = defaultValStr.find('{');
                    size_t braceEnd = defaultValStr.find('}');
                    if (braceStart != std::string::npos && braceEnd != std::string::npos)
                    {
                        std::string coords = defaultValStr.substr(braceStart + 1, braceEnd - braceStart - 1);
                        std::replace(coords.begin(), coords.end(), ',', ' ');
                        std::istringstream ciss(coords);
                        ciss >> field.m_Vec3Value.x >> field.m_Vec3Value.y >> field.m_Vec3Value.z;
                    }
                }
            }
            else if (typeToken == "Color" || typeToken == "qc::Color")
            {
                field.m_Type = EScriptFieldType::COLOR;
                if (!defaultValStr.empty())
                {
                    size_t braceStart = defaultValStr.find('{');
                    size_t braceEnd = defaultValStr.find('}');
                    if (braceStart != std::string::npos && braceEnd != std::string::npos)
                    {
                        std::string channels = defaultValStr.substr(braceStart + 1, braceEnd - braceStart - 1);
                        std::replace(channels.begin(), channels.end(), ',', ' ');
                        std::istringstream ciss(channels);
                        int r = 255;
                        int g = 255;
                        int b = 255;
                        int a = 255;
                        ciss >> r >> g >> b;
                        if (!(ciss >> a))
                        {
                            a = 255;
                        }
                        field.m_ColorValue = { static_cast<unsigned char>(std::clamp(r, 0, 255)),
                                               static_cast<unsigned char>(std::clamp(g, 0, 255)),
                                               static_cast<unsigned char>(std::clamp(b, 0, 255)),
                                               static_cast<unsigned char>(std::clamp(a, 0, 255)) };
                    }
                }
            }
            else if (typeToken == "SEntityRef" || typeToken == "EntityRef" || typeToken == "quark::script::SEntityRef")
            {
                field.m_Type = EScriptFieldType::ENTITY_REF;
                if (!defaultValStr.empty())
                {
                    try
                    {
                        field.m_EntityIdValue = std::stoi(defaultValStr);
                    }
                    catch (...)
                    {
                        field.m_EntityIdValue = -1;
                    }
                }
            }
            else if (typeToken == "SAssetRef" || typeToken == "AssetRef" || typeToken == "quark::script::SAssetRef" ||
                     typeToken == "SPrefabRef" || typeToken == "PrefabRef" || typeToken == "quark::script::SPrefabRef")
            {
                field.m_Type = EScriptFieldType::ASSET_REF;
                if (typeToken.find("PrefabRef") != std::string::npos)
                {
                    field.m_AssetFilter = ".prefab";
                }
                if (!defaultValStr.empty())
                {
                    size_t firstQuote = defaultValStr.find('"');
                    size_t lastQuote = defaultValStr.rfind('"');
                    if (firstQuote != std::string::npos && lastQuote != std::string::npos && lastQuote > firstQuote)
                    {
                        field.m_AssetPathValue = defaultValStr.substr(firstQuote + 1, lastQuote - firstQuote - 1);
                    }
                }
            }
            else
            {
                continue;
            }

            outInfo.m_vFields.push_back(field);
        }

        return true;
    }

    std::vector<SParsedScriptInfo> CScriptHeaderParser::ScanProjectScripts(const std::string& projectPath)
    {
        std::vector<SParsedScriptInfo> vResults;
        const fs::path root(projectPath);
        std::error_code ec;

        if (!fs::exists(root, ec))
        {
            return vResults;
        }

        for (fs::recursive_directory_iterator iterator(root, fs::directory_options::skip_permission_denied, ec), end;
             !ec && iterator != end; iterator.increment(ec))
        {
            const fs::directory_entry& entry = *iterator;
            if (entry.is_directory(ec) && CScriptProjectLayout::IsIgnoredDirectory(entry.path()))
            {
                iterator.disable_recursion_pending();
                continue;
            }
            if (ec || !entry.is_regular_file(ec))
            {
                ec.clear();
                continue;
            }

            const fs::path path = entry.path();
            const std::string filename = path.filename().string();
            if (filename.rfind(".", 0) == 0)
            {
                continue;
            }

            const std::string ext = path.extension().string();
            if (ext == ".hpp" || ext == ".h")
            {
                SParsedScriptInfo info;
                if (ParseHeader(path.string(), info))
                {
                    vResults.push_back(info);
                }
            }
        }

        return vResults;
    }

    SInputCallbacks g_InputCallbacks;
    STimeCallbacks g_TimeCallbacks;
    SSceneCallbacks g_SceneCallbacks;
    SPhysicsCallbacks g_PhysicsCallbacks;
    SRenderCallbacks g_RenderCallbacks;
    SDebugCallbacks g_DebugCallbacks;

    static float s_ScriptTimeScale = 1.0f;
    static float s_ScriptDeltaTime = 0.0166667f;
    static float s_ScriptFixedDeltaTime = 0.02f;
    static double s_ScriptAccumulatedTime = 0.0;
    static int s_DiscardMouseDeltaFrames = 0;
    static std::unordered_map<int, std::unique_ptr<CScriptEntity>> s_EntityWrappers;
    static std::vector<std::unique_ptr<CScriptEntity>> s_vRetiredWrappers;

    namespace
    {
        const char* PhysicsCallbackName(quark::physics::EPhysicsEventType type, bool is2D)
        {
            using quark::physics::EPhysicsEventType;
            switch (type)
            {
                case EPhysicsEventType::COLLISION_ENTER:
                    return is2D ? "OnCollisionEnter2D" : "OnCollisionEnter";
                case EPhysicsEventType::COLLISION_STAY:
                    return is2D ? "OnCollisionStay2D" : "OnCollisionStay";
                case EPhysicsEventType::COLLISION_EXIT:
                    return is2D ? "OnCollisionExit2D" : "OnCollisionExit";
                case EPhysicsEventType::TRIGGER_ENTER:
                    return is2D ? "OnTriggerEnter2D" : "OnTriggerEnter";
                case EPhysicsEventType::TRIGGER_STAY:
                    return is2D ? "OnTriggerStay2D" : "OnTriggerStay";
                case EPhysicsEventType::TRIGGER_EXIT:
                    return is2D ? "OnTriggerExit2D" : "OnTriggerExit";
            }
            return nullptr;
        }

        void EnsureRuntimeEntityModel(CEntity& entity)
        {
            CMeshComponent* pMesh = entity.GetMeshComponent();
            if (!pMesh || (pMesh->m_Model.meshCount > 0 && pMesh->m_Model.meshes != nullptr))
            {
                return;
            }

            if (pMesh->m_pAsset && pMesh->m_pAsset->m_IsProcedural && pMesh->m_pAsset->pfnGenerator)
            {
                if (::IsWindowReady())
                {
                    CSharedModelCache::Acquire(*pMesh->m_pAsset, std::max(3, pMesh->m_Segments), pMesh->m_Model);
                    pMesh->m_OwnsModelInstance = true;
                    pMesh->m_BoundsDirty = true;
                    pMesh->m_ShaderAssigned = false;
                }
                return;
            }

            if (!::IsWindowReady())
            {
                return;
            }

            const int seg = std::clamp(pMesh->m_Segments, 3, 64);
            switch (pMesh->m_Type)
            {
                case OBJECT_SPHERE:
                    pMesh->m_Model = ::LoadModelFromMesh(::GenMeshSphere(1.0f, seg, seg));
                    pMesh->m_OwnsModelInstance = true;
                    break;
                case OBJECT_CONE:
                    pMesh->m_Model = ::LoadModelFromMesh(::GenMeshCone(1.0f, 1.0f, seg));
                    pMesh->m_OwnsModelInstance = true;
                    break;
                case OBJECT_CYLINDER:
                    pMesh->m_Model = ::LoadModelFromMesh(::GenMeshCylinder(1.0f, 1.0f, seg));
                    pMesh->m_OwnsModelInstance = true;
                    break;
                case OBJECT_TORUS:
                    pMesh->m_Model = ::LoadModelFromMesh(::GenMeshTorus(1.0f, 1.0f, seg, seg));
                    pMesh->m_OwnsModelInstance = true;
                    break;
                case OBJECT_HEMISPHERE:
                    pMesh->m_Model = ::LoadModelFromMesh(::GenMeshHemiSphere(1.0f, seg, seg));
                    pMesh->m_OwnsModelInstance = true;
                    break;
                case OBJECT_CUBE:
                case OBJECT_CAPSULE:
                default:
                    pMesh->m_Model = ::LoadModelFromMesh(::GenMeshCube(1.0f, 1.0f, 1.0f));
                    pMesh->m_OwnsModelInstance = true;
                    break;
            }
            pMesh->m_BoundsDirty = true;
            pMesh->m_ShaderAssigned = false;
        }

        CScriptEntity* GetOrCreateScriptEntityWrapper(CEntity& entity)
        {
            CTransformComponent* pTransform = entity.GetTransformComponent();
            Vec3* pPos = pTransform ? &pTransform->m_Position : nullptr;
            Vec3* pRot = pTransform ? &pTransform->m_Rotation : nullptr;
            Vec3* pScale = pTransform ? &pTransform->m_Scale : nullptr;
            bool* pHasOverride = pTransform ? &pTransform->m_HasLocalMatrixOverride : nullptr;

            CScriptComponent* pScriptComp = entity.GetScriptComponent();
            if (pScriptComp && pScriptComp->m_pScriptEntity)
            {
                pScriptComp->m_pScriptEntity->SetRawEntity(&entity);
                pScriptComp->m_pScriptEntity->SetTransformPointers(pPos, pRot, pScale, pHasOverride);
                return pScriptComp->m_pScriptEntity.get();
            }

            auto& pWrapper = s_EntityWrappers[entity.m_Id];
            if (!pWrapper)
            {
                pWrapper = std::make_unique<CScriptEntity>(&entity, pPos, pRot, pScale, pHasOverride);
            }
            else
            {
                pWrapper->SetRawEntity(&entity);
                pWrapper->SetTransformPointers(pPos, pRot, pScale, pHasOverride);
            }
            return pWrapper.get();
        }

        std::string MakeUniqueEntityNameInScene(const CScene& scene, const std::string& baseName)
        {
            auto isNameTaken = [&scene](const std::string& candidate)
            {
                for (const auto& entity : scene.m_vEntities)
                {
                    if (entity.m_Name == candidate)
                    {
                        return true;
                    }
                }
                return false;
            };
            if (!isNameTaken(baseName))
            {
                return baseName;
            }
            for (int suffix = 1;; ++suffix)
            {
                const std::string candidate = baseName + " (" + std::to_string(suffix) + ")";
                if (!isNameTaken(candidate))
                {
                    return candidate;
                }
            }
        }

        void BindWrapperToEntity(CScriptEntity& wrapper, CEntity& entity)
        {
            CTransformComponent* pTransform = entity.GetTransformComponent();
            Vec3* pPos = pTransform ? &pTransform->m_Position : nullptr;
            Vec3* pRot = pTransform ? &pTransform->m_Rotation : nullptr;
            Vec3* pScale = pTransform ? &pTransform->m_Scale : nullptr;
            bool* pHasOverride = pTransform ? &pTransform->m_HasLocalMatrixOverride : nullptr;
            wrapper.SetRawEntity(&entity);
            wrapper.SetTransformPointers(pPos, pRot, pScale, pHasOverride);
        }

        void RetireWrapper(std::unique_ptr<CScriptEntity>& pWrapper)
        {
            if (!pWrapper)
            {
                return;
            }
            pWrapper->SetRawEntity(nullptr);
            pWrapper->SetTransformPointers(nullptr, nullptr, nullptr, nullptr);
            s_vRetiredWrappers.push_back(std::move(pWrapper));
        }

        void RetireAllEntityWrappers()
        {
            for (auto& pair : s_EntityWrappers)
            {
                RetireWrapper(pair.second);
            }
            s_EntityWrappers.clear();
        }

        void ResetEntityWrappers()
        {
            s_EntityWrappers.clear();
            s_vRetiredWrappers.clear();
        }

        void RemapEntityWrappers(const std::unordered_map<int, int>& oldIdToNewId)
        {
            std::unordered_map<int, std::unique_ptr<CScriptEntity>> remapped;
            for (auto& pair : s_EntityWrappers)
            {
                const auto it = oldIdToNewId.find(pair.first);
                if (it != oldIdToNewId.end())
                {
                    remapped[it->second] = std::move(pair.second);
                }
                else
                {
                    RetireWrapper(pair.second);
                }
            }
            s_EntityWrappers = std::move(remapped);
        }

        void SetEntityComponentsEnabled(CEntity* pRaw, bool active)
        {
            if (CMeshComponent* pMesh = pRaw->GetMeshComponent())
            {
                pMesh->m_Enabled = active;
            }
            if (CLightComponent* pLight = pRaw->GetLightComponent())
            {
                pLight->m_Enabled = active;
            }
            if (CCollisionComponent* pCol = pRaw->GetCollisionComponent())
            {
                pCol->m_Enabled = active;
            }
            if (CRigidbodyComponent* pRb = pRaw->GetRigidbodyComponent())
            {
                pRb->m_Enabled = active;
            }
            if (CScriptComponent* pSc = pRaw->GetScriptComponent())
            {
                pSc->m_Enabled = active;
            }
            if (CCanvasComponent* pCanvas = pRaw->GetCanvasComponent())
            {
                pCanvas->m_Enabled = active;
            }
            if (CInputFieldComponent* pField = pRaw->Get<CInputFieldComponent>())
            {
                pField->m_Enabled = active;
            }
            if (CDropdownComponent* pDropdown = pRaw->Get<CDropdownComponent>())
            {
                pDropdown->m_Enabled = active;
            }
            if (CTextComponent* pText = pRaw->GetTextComponent())
            {
                pText->m_Enabled = active;
            }
            if (CImageComponent* pImg = pRaw->GetImageComponent())
            {
                pImg->m_Enabled = active;
            }
            if (CPanelComponent* pPanel = pRaw->GetPanelComponent())
            {
                pPanel->m_Enabled = active;
            }
            if (CButtonComponent* pBtn = pRaw->GetButtonComponent())
            {
                pBtn->m_Enabled = active;
            }
            if (CSliderComponent* pSlider = pRaw->GetSliderComponent())
            {
                pSlider->m_Enabled = active;
            }
            if (CToggleComponent* pToggle = pRaw->GetToggleComponent())
            {
                pToggle->m_Enabled = active;
            }
            if (CProgressBarComponent* pProg = pRaw->GetProgressBarComponent())
            {
                pProg->m_Enabled = active;
            }
        }

        std::vector<int> CollectEntitySubtree(const CScene& scene, const std::vector<int>& vRootIndices)
        {
            const int entityCount = static_cast<int>(scene.m_vEntities.size());
            std::vector<bool> vVisited(scene.m_vEntities.size(), false);
            std::vector<int> vStack = vRootIndices;
            std::vector<int> vResult;
            while (!vStack.empty())
            {
                const int current = vStack.back();
                vStack.pop_back();
                if (current < 0 || current >= entityCount || vVisited[static_cast<size_t>(current)])
                {
                    continue;
                }
                vVisited[static_cast<size_t>(current)] = true;
                vResult.push_back(current);
                const int currentId = scene.m_vEntities[static_cast<size_t>(current)].m_Id;
                for (int childIndex = 0; childIndex < entityCount; ++childIndex)
                {
                    const int parentId = scene.m_vEntities[static_cast<size_t>(childIndex)].m_ParentId;
                    if (parentId >= 0 && (parentId == current || parentId == currentId))
                    {
                        vStack.push_back(childIndex);
                    }
                }
            }
            return vResult;
        }

        void RefreshSceneScriptEntityPointers(CScene& scene)
        {
            for (auto& entity : scene.m_vEntities)
            {
                CScriptComponent* pScriptComp = entity.GetScriptComponent();
                if (pScriptComp && pScriptComp->m_pScriptEntity)
                {
                    BindWrapperToEntity(*pScriptComp->m_pScriptEntity, entity);
                    if (pScriptComp->m_pInstance)
                    {
                        pScriptComp->m_pInstance->m_Entity = pScriptComp->m_pScriptEntity.get();
                    }
                }
            }
            for (auto it = s_EntityWrappers.begin(); it != s_EntityWrappers.end();)
            {
                if (it->first >= 0 && it->first < static_cast<int>(scene.m_vEntities.size()))
                {
                    BindWrapperToEntity(*it->second, scene.m_vEntities[static_cast<size_t>(it->first)]);
                    ++it;
                }
                else
                {
                    RetireWrapper(it->second);
                    it = s_EntityWrappers.erase(it);
                }
            }
        }

        struct SScriptCameraView
        {
            Vec3 m_Position = { 0.0f, 0.0f, 0.0f };
            Vec3 m_Right = { 1.0f, 0.0f, 0.0f };
            Vec3 m_Up = { 0.0f, 1.0f, 0.0f };
            Vec3 m_Forward = { 0.0f, 0.0f, -1.0f };
            Vec2 m_ViewportPos = { 0.0f, 0.0f };
            Vec2 m_ViewportSize = { 1.0f, 1.0f };
            float m_Aspect = 1.0f;
            bool m_Orthographic = false;
            float m_HalfHeight = 1.0f;
        };

        bool ResolveMainCameraView(SScriptCameraView& outView)
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene)
            {
                return false;
            }
            for (int i = 0; i < static_cast<int>(pScene->m_vEntities.size()); ++i)
            {
                const CCameraComponent* pCamera = pScene->m_vEntities[static_cast<size_t>(i)].GetCameraComponent();
                if (!pCamera || !pCamera->m_Enabled)
                {
                    continue;
                }
                const Mat4 world = quark::ComposeWorld(*pScene, i);
                outView.m_Position = { world.m[12], world.m[13], world.m[14] };
                outView.m_Right = Vec3{ world.m[0], world.m[1], world.m[2] }.normalized();
                outView.m_Up = Vec3{ world.m[4], world.m[5], world.m[6] }.normalized();
                outView.m_Forward = Vec3{ -world.m[8], -world.m[9], -world.m[10] }.normalized();
                outView.m_ViewportPos = CScriptEngine::Get().GetActiveViewportPos();
                const Vec2 viewportSize = CScriptEngine::Get().GetActiveViewportSize();
                outView.m_ViewportSize = { std::max(1.0f, viewportSize.x), std::max(1.0f, viewportSize.y) };
                outView.m_Aspect = outView.m_ViewportSize.x / outView.m_ViewportSize.y;
                outView.m_Orthographic = pCamera->IsOrthographic();
                outView.m_HalfHeight = outView.m_Orthographic
                    ? std::max(pCamera->m_OrthographicSize, 0.01f)
                    : std::tan(std::clamp(pCamera->m_FieldOfView, 1.0f, 179.0f) * DEG2RAD * 0.5f);
                return true;
            }
            return false;
        }

        Vec2 ScreenToNdc(const SScriptCameraView& view, Vec2 screenPoint)
        {
            const float localX = screenPoint.x - view.m_ViewportPos.x;
            const float localY = screenPoint.y - view.m_ViewportPos.y;
            return { (localX / view.m_ViewportSize.x) * 2.0f - 1.0f, 1.0f - (localY / view.m_ViewportSize.y) * 2.0f };
        }

        CCameraComponent* GetScriptCameraComponent(CScriptEntity* pCamera)
        {
            CEntity* pRaw = pCamera ? pCamera->GetRawEntity() : nullptr;
            return pRaw ? pRaw->GetCameraComponent() : nullptr;
        }

        quark::SPostProcessSettings ToEnginePostProcess(const SCameraPostProcess& settings)
        {
            quark::SPostProcessSettings result;
            result.m_ToneMapping = static_cast<quark::EToneMappingMode>(settings.m_ToneMapping);
            result.m_Enabled = settings.m_Enabled;
            result.m_PostExposure = settings.m_PostExposure;
            result.m_Contrast = settings.m_Contrast;
            result.m_ColorFilter = settings.m_ColorFilter;
            result.m_HueShift = settings.m_HueShift;
            result.m_Saturation = settings.m_Saturation;
            result.m_Temperature = settings.m_Temperature;
            result.m_Tint = settings.m_Tint;
            result.m_VignetteColor = settings.m_VignetteColor;
            result.m_VignetteIntensity = settings.m_VignetteIntensity;
            result.m_VignetteSmoothness = settings.m_VignetteSmoothness;
            result.m_ChromaticAberration = settings.m_ChromaticAberration;
            result.Sanitize();
            return result;
        }

        SCameraPostProcess ToScriptPostProcess(const quark::SPostProcessSettings& settings)
        {
            SCameraPostProcess result;
            result.m_ToneMapping = static_cast<EToneMapping>(settings.m_ToneMapping);
            result.m_Enabled = settings.m_Enabled;
            result.m_PostExposure = settings.m_PostExposure;
            result.m_Contrast = settings.m_Contrast;
            result.m_ColorFilter = settings.m_ColorFilter;
            result.m_HueShift = settings.m_HueShift;
            result.m_Saturation = settings.m_Saturation;
            result.m_Temperature = settings.m_Temperature;
            result.m_Tint = settings.m_Tint;
            result.m_VignetteColor = settings.m_VignetteColor;
            result.m_VignetteIntensity = settings.m_VignetteIntensity;
            result.m_VignetteSmoothness = settings.m_VignetteSmoothness;
            result.m_ChromaticAberration = settings.m_ChromaticAberration;
            return result;
        }

        quark::SParticleCurve ToEngineCurve(const SParticleCurveKey* pKeys, int count, bool smooth)
        {
            quark::SParticleCurve curve;
            curve.m_Smooth = smooth;
            float maxValue = 1.0f;
            for (int i = 0; i < count; ++i)
            {
                maxValue = std::isfinite(pKeys[i].m_Value) ? std::max(maxValue, pKeys[i].m_Value) : maxValue;
            }
            for (int i = 0; i < count; ++i)
            {
                curve.m_vKeys.push_back({ pKeys[i].m_Time, pKeys[i].m_Value / maxValue });
            }
            curve.m_Multiplier = maxValue;
            return curve;
        }

        quark::SFogSettings ToEngineFog(const SFog& fog)
        {
            quark::SFogSettings result;
            result.m_Enabled = fog.m_Enabled;
            result.m_Color = fog.m_Color;
            result.m_Type = static_cast<quark::EFogType>(fog.m_Mode);
            result.m_Density = fog.m_Density;
            result.m_Start = fog.m_Start;
            result.m_End = fog.m_End;
            result.Sanitize();
            return result;
        }

        SFog ToScriptFog(const quark::SFogSettings& fog)
        {
            SFog result;
            result.m_Enabled = fog.m_Enabled;
            result.m_Color = fog.m_Color;
            result.m_Mode = static_cast<EFogMode>(fog.m_Type);
            result.m_Density = fog.m_Density;
            result.m_Start = fog.m_Start;
            result.m_End = fog.m_End;
            return result;
        }

        fs::path ResolvePrefabPath(const std::string& prefabPath)
        {
            fs::path requested(prefabPath);
            if (!requested.has_extension())
            {
                requested.replace_extension(".prefab");
            }
            std::vector<fs::path> vCandidates = { requested };
            const std::string& projectPath = CScriptEngine::Get().GetActiveProjectPath();
            if (!projectPath.empty() && requested.is_relative())
            {
                vCandidates.push_back(fs::path(projectPath) / requested);
                vCandidates.push_back(fs::path(projectPath) / "resources" / requested);
            }
            if (requested.is_relative())
            {
                vCandidates.push_back(fs::current_path() / "resources" / requested);
            }
            std::error_code ec;
            for (const fs::path& candidate : vCandidates)
            {
                if (fs::is_regular_file(candidate, ec))
                {
                    return candidate;
                }
            }
            return requested;
        }

        bool IsScriptLayerInMask(std::uint32_t layerMask, int layer)
        {
            return !quark::physics::SPhysicsLayerSettings::IsValidLayer(layer) || (layerMask >> layer & 1u) != 0;
        }

        bool HasRequiredScriptExports(CDynamicLibrary& library)
        {
            using FGetScriptSdkVersion = int (*)();
            const auto pfnGetVersion = reinterpret_cast<FGetScriptSdkVersion>(library.GetSymbol("GetScriptSdkVersion"));
            return library.GetSymbol("SetScriptInputCallbacks") && library.GetSymbol("SetScriptRenderCallbacks") &&
                pfnGetVersion && pfnGetVersion() == SDK_VERSION;
        }

        int ScriptQuery2D(const SPhysicsQuery2D* pQuery, SRaycastHit2D* pOutHits, int maxHits)
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene || !pQuery)
            {
                return 0;
            }
            using namespace quark::physics2d;
            const bool isBox = pQuery->m_Size.x != 0.0f || pQuery->m_Size.y != 0.0f;
            const SShape shape = isBox ? MakeBox(pQuery->m_Origin, pQuery->m_Size, pQuery->m_Angle * DEG2RAD)
                                       : MakeCircle(pQuery->m_Origin, std::max(0.0f, pQuery->m_Radius));
            const float length = std::sqrt(Dot(pQuery->m_Direction, pQuery->m_Direction));
            const bool isCast = length > 0.0f && pQuery->m_Distance > 0.0f;
            if (!isCast && pQuery->m_Distance > 0.0f)
            {
                return 0;
            }
            const Vec2 translation = isCast ? pQuery->m_Direction * (pQuery->m_Distance / length) : Vec2{ 0.0f, 0.0f };
            const std::vector<SQueryHit> vHits =
                CPhysicsWorld2D::Query(*pScene, shape, translation,
                                       { pQuery->m_IncludeTriggers, pQuery->m_IgnoreEntityId, pQuery->m_LayerMask });
            for (int i = 0; pOutHits && i < std::min(maxHits, static_cast<int>(vHits.size())); ++i)
            {
                const SQueryHit& hit = vHits[static_cast<size_t>(i)];
                const int index = pScene->FindEntityIndexById(hit.m_EntityId);
                CScriptEntity* pEntity = index >= 0
                    ? GetOrCreateScriptEntityWrapper(pScene->m_vEntities[static_cast<size_t>(index)])
                    : nullptr;
                pOutHits[i] = { true, pEntity, hit.m_EntityId, hit.m_Point, hit.m_Normal, hit.m_Distance };
            }
            return static_cast<int>(vHits.size());
        }

        void ApplyRigidbody2D(CRigidbody2DComponent& body, ERigidbody2DAction action, const Vec2& value)
        {
            switch (action)
            {
                case ERigidbody2DAction::FORCE:
                    body.AddForce(value);
                    break;
                case ERigidbody2DAction::IMPULSE:
                    body.AddImpulse(value);
                    break;
                case ERigidbody2DAction::TORQUE:
                    body.AddTorque(value.x);
                    break;
                case ERigidbody2DAction::ANGULAR_IMPULSE:
                    body.AddAngularImpulse(value.x);
                    break;
                case ERigidbody2DAction::VELOCITY:
                    body.SetVelocity(value);
                    break;
                case ERigidbody2DAction::ANGULAR_VELOCITY:
                    body.SetAngularVelocity(value.x);
                    break;
                case ERigidbody2DAction::MOVE_POSITION:
                    body.MovePosition(value);
                    break;
                case ERigidbody2DAction::MOVE_ROTATION:
                    body.MoveRotation(value.x);
                    break;
            }
        }

        void SetRigidbody2DProperty(CRigidbody2DComponent& body, ERigidbody2DProperty property, float value)
        {
            switch (property)
            {
                case ERigidbody2DProperty::BODY_TYPE:
                    body.m_BodyType = static_cast<ERigidbody2DType>(std::clamp(static_cast<int>(value), 0, 2));
                    break;
                case ERigidbody2DProperty::MASS:
                    body.m_Mass = std::max(value, 0.0001f);
                    break;
                case ERigidbody2DProperty::LINEAR_DRAG:
                    body.m_LinearDrag = std::max(value, 0.0f);
                    break;
                case ERigidbody2DProperty::ANGULAR_DRAG:
                    body.m_AngularDrag = std::max(value, 0.0f);
                    break;
                case ERigidbody2DProperty::GRAVITY_SCALE:
                    body.m_GravityScale = value;
                    break;
                case ERigidbody2DProperty::FREEZE_ROTATION:
                    body.m_FreezeRotation = value != 0.0f;
                    break;
                default:
                    return;
            }
            body.WakeUp();
        }

        float GetRigidbody2DProperty(const CRigidbody2DComponent& body, ERigidbody2DProperty property)
        {
            switch (property)
            {
                case ERigidbody2DProperty::BODY_TYPE:
                    return static_cast<float>(body.m_BodyType);
                case ERigidbody2DProperty::MASS:
                    return body.m_Mass;
                case ERigidbody2DProperty::LINEAR_DRAG:
                    return body.m_LinearDrag;
                case ERigidbody2DProperty::ANGULAR_DRAG:
                    return body.m_AngularDrag;
                case ERigidbody2DProperty::GRAVITY_SCALE:
                    return body.m_GravityScale;
                case ERigidbody2DProperty::ANGULAR_VELOCITY:
                    return body.m_AngularVelocity;
                case ERigidbody2DProperty::FREEZE_ROTATION:
                    return body.m_FreezeRotation ? 1.0f : 0.0f;
                case ERigidbody2DProperty::IS_GROUNDED:
                    return body.m_IsGrounded ? 1.0f : 0.0f;
                case ERigidbody2DProperty::IS_SLEEPING:
                    return body.m_IsSleeping ? 1.0f : 0.0f;
                default:
                    return 0.0f;
            }
        }

        bool ScriptRaycast(Vec3 origin, Vec3 direction, float maxDistance, bool includeTriggers, int ignoreEntityId,
                           std::uint32_t layerMask, SRaycastHit* pOutHit)
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene || !pOutHit)
            {
                return false;
            }
            quark::physics::SPhysicsRaycastHit rawHit;
            if (!CScriptEngine::Get().GetPhysicsWorld().Raycast(*pScene, origin, direction, maxDistance, rawHit,
                                                                includeTriggers, ignoreEntityId, layerMask))
            {
                *pOutHit = {};
                return false;
            }

            pOutHit->m_Hit = true;
            pOutHit->m_EntityId = rawHit.m_EntityId;
            pOutHit->m_Point = rawHit.m_Point;
            pOutHit->m_Normal = rawHit.m_Normal;
            pOutHit->m_Distance = rawHit.m_Distance;
            const int hitIndex = pScene->FindEntityIndexById(rawHit.m_EntityId);
            if (hitIndex >= 0 && hitIndex < static_cast<int>(pScene->m_vEntities.size()))
            {
                pOutHit->m_pEntity = GetOrCreateScriptEntityWrapper(pScene->m_vEntities[static_cast<size_t>(hitIndex)]);
            }
            return true;
        }

        bool ScriptSphereCast(Vec3 origin, float radius, Vec3 direction, float maxDistance, bool includeTriggers,
                              int ignoreEntityId, std::uint32_t layerMask, SRaycastHit* pOutHit)
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene || !pOutHit)
            {
                return false;
            }
            quark::physics::SPhysicsRaycastHit rawHit;
            if (!CScriptEngine::Get().GetPhysicsWorld().SphereCast(*pScene, origin, radius, direction, maxDistance,
                                                                   rawHit, includeTriggers, ignoreEntityId, layerMask))
            {
                *pOutHit = {};
                return false;
            }
            pOutHit->m_Hit = true;
            pOutHit->m_EntityId = rawHit.m_EntityId;
            pOutHit->m_Point = rawHit.m_Point;
            pOutHit->m_Normal = rawHit.m_Normal;
            pOutHit->m_Distance = rawHit.m_Distance;
            const int hitIndex = pScene->FindEntityIndexById(rawHit.m_EntityId);
            if (hitIndex >= 0 && hitIndex < static_cast<int>(pScene->m_vEntities.size()))
            {
                pOutHit->m_pEntity = GetOrCreateScriptEntityWrapper(pScene->m_vEntities[static_cast<size_t>(hitIndex)]);
            }
            return true;
        }

        bool ScriptBoxCast(Vec3 origin, Vec3 halfExtents, Vec3 direction, float maxDistance, bool includeTriggers,
                           int ignoreEntityId, std::uint32_t layerMask, SRaycastHit* pOutHit)
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene || !pOutHit)
            {
                return false;
            }
            quark::physics::SPhysicsRaycastHit rawHit;
            if (!CScriptEngine::Get().GetPhysicsWorld().BoxCast(*pScene, origin, halfExtents, direction, maxDistance,
                                                                rawHit, includeTriggers, ignoreEntityId, layerMask))
            {
                *pOutHit = {};
                return false;
            }
            pOutHit->m_Hit = true;
            pOutHit->m_EntityId = rawHit.m_EntityId;
            pOutHit->m_Point = rawHit.m_Point;
            pOutHit->m_Normal = rawHit.m_Normal;
            pOutHit->m_Distance = rawHit.m_Distance;
            const int hitIndex = pScene->FindEntityIndexById(rawHit.m_EntityId);
            if (hitIndex >= 0 && hitIndex < static_cast<int>(pScene->m_vEntities.size()))
            {
                pOutHit->m_pEntity = GetOrCreateScriptEntityWrapper(pScene->m_vEntities[static_cast<size_t>(hitIndex)]);
            }
            return true;
        }

        int ScriptRaycastAll(Vec3 origin, Vec3 direction, float maxDistance, bool includeTriggers, int ignoreEntityId,
                             std::uint32_t layerMask, SRaycastHit* pOutHits, int maxHits)
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene || maxDistance <= 0.0f || direction.lengthSquared() <= 1e-12f)
            {
                return 0;
            }
            const Vec3 normDir = direction.normalized();
            std::vector<SRaycastHit> vHits;
            float currentDist = 0.0f;
            Vec3 currentOrigin = origin;
            int lastHitId = ignoreEntityId;
            for (int iter = 0; iter < 64 && currentDist < maxDistance; ++iter)
            {
                quark::physics::SPhysicsRaycastHit rawHit;
                if (!CScriptEngine::Get().GetPhysicsWorld().Raycast(*pScene, currentOrigin, normDir,
                                                                    maxDistance - currentDist, rawHit, includeTriggers,
                                                                    lastHitId, layerMask))
                {
                    break;
                }
                SRaycastHit hit{};
                hit.m_Hit = true;
                hit.m_EntityId = rawHit.m_EntityId;
                hit.m_Point = rawHit.m_Point;
                hit.m_Normal = rawHit.m_Normal;
                hit.m_Distance = currentDist + rawHit.m_Distance;
                const int hitIndex = pScene->FindEntityIndexById(rawHit.m_EntityId);
                if (hitIndex >= 0 && hitIndex < static_cast<int>(pScene->m_vEntities.size()))
                {
                    hit.m_pEntity = GetOrCreateScriptEntityWrapper(pScene->m_vEntities[static_cast<size_t>(hitIndex)]);
                }
                vHits.push_back(hit);
                lastHitId = rawHit.m_EntityId;
                const float advance = std::max(rawHit.m_Distance + 0.005f, 0.005f);
                currentDist += advance;
                currentOrigin = origin + normDir * currentDist;
            }
            if (pOutHits && maxHits > 0)
            {
                const int toWrite = std::min(static_cast<int>(vHits.size()), maxHits);
                for (int i = 0; i < toWrite; ++i)
                {
                    pOutHits[i] = vHits[static_cast<size_t>(i)];
                }
                return toWrite;
            }
            return static_cast<int>(vHits.size());
        }

        int ScriptOverlapSphere(Vec3 center, float radius, bool includeTriggers, int ignoreEntityId,
                                std::uint32_t layerMask, CScriptEntity** ppOutEntities, int maxCount)
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene || radius < 0.0f)
            {
                return 0;
            }
            int foundCount = 0;
            const int entityCount = static_cast<int>(pScene->m_vEntities.size());
            for (int i = 0; i < entityCount; ++i)
            {
                CEntity& entity = pScene->m_vEntities[static_cast<size_t>(i)];
                if (entity.m_Id == ignoreEntityId || !IsScriptLayerInMask(layerMask, entity.m_Layer))
                {
                    continue;
                }
                const CCollisionComponent* pCol = entity.GetCollisionComponent();
                const CTransformComponent* pTr = entity.GetTransformComponent();
                if (!pCol || !pCol->m_Enabled || !pTr || (!includeTriggers && pCol->m_IsTrigger))
                {
                    continue;
                }
                const Mat4 worldMat = quark::ComposeWorld(*pScene, i);
                const Vec3 colCenter = Vec3(worldMat * pCol->m_Center);
                const Vec3 s = pTr->m_Scale;
                float colRadius = 0.5f;
                if (pCol->m_ColliderType == COLLIDER_SPHERE)
                {
                    colRadius = pCol->m_Radius * std::max({ std::fabs(s.x), std::fabs(s.y), std::fabs(s.z) });
                }
                else if (pCol->m_ColliderType == COLLIDER_CAPSULE)
                {
                    colRadius = std::max(pCol->m_Radius, pCol->m_Height * 0.5f) *
                        std::max({ std::fabs(s.x), std::fabs(s.y), std::fabs(s.z) });
                }
                else
                {
                    const Vec3 half = { std::fabs(pCol->m_Size.x * s.x) * 0.5f, std::fabs(pCol->m_Size.y * s.y) * 0.5f,
                                        std::fabs(pCol->m_Size.z * s.z) * 0.5f };
                    const Vec3 clamped = { std::clamp(center.x, colCenter.x - half.x, colCenter.x + half.x),
                                           std::clamp(center.y, colCenter.y - half.y, colCenter.y + half.y),
                                           std::clamp(center.z, colCenter.z - half.z, colCenter.z + half.z) };
                    if ((clamped - center).lengthSquared() <= radius * radius)
                    {
                        if (ppOutEntities && foundCount < maxCount)
                        {
                            ppOutEntities[foundCount] = GetOrCreateScriptEntityWrapper(entity);
                        }
                        ++foundCount;
                    }
                    continue;
                }
                const float totalR = radius + colRadius;
                if ((colCenter - center).lengthSquared() <= totalR * totalR)
                {
                    if (ppOutEntities && foundCount < maxCount)
                    {
                        ppOutEntities[foundCount] = GetOrCreateScriptEntityWrapper(entity);
                    }
                    ++foundCount;
                }
            }
            return foundCount;
        }

        int ScriptOverlapBox(Vec3 center, Vec3 halfExtents, bool includeTriggers, int ignoreEntityId,
                             std::uint32_t layerMask, CScriptEntity** ppOutEntities, int maxCount)
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene)
            {
                return 0;
            }
            const Vec3 qHalf = { std::fabs(halfExtents.x), std::fabs(halfExtents.y), std::fabs(halfExtents.z) };
            int foundCount = 0;
            const int entityCount = static_cast<int>(pScene->m_vEntities.size());
            for (int i = 0; i < entityCount; ++i)
            {
                CEntity& entity = pScene->m_vEntities[static_cast<size_t>(i)];
                if (entity.m_Id == ignoreEntityId || !IsScriptLayerInMask(layerMask, entity.m_Layer))
                {
                    continue;
                }
                const CCollisionComponent* pCol = entity.GetCollisionComponent();
                const CTransformComponent* pTr = entity.GetTransformComponent();
                if (!pCol || !pCol->m_Enabled || !pTr || (!includeTriggers && pCol->m_IsTrigger))
                {
                    continue;
                }
                const Mat4 worldMat = quark::ComposeWorld(*pScene, i);
                const Vec3 colCenter = Vec3(worldMat * pCol->m_Center);
                const Vec3 s = pTr->m_Scale;
                Vec3 cHalf = { std::fabs(pCol->m_Size.x * s.x) * 0.5f, std::fabs(pCol->m_Size.y * s.y) * 0.5f,
                               std::fabs(pCol->m_Size.z * s.z) * 0.5f };
                if (pCol->m_ColliderType == COLLIDER_SPHERE)
                {
                    const float r = pCol->m_Radius * std::max({ std::fabs(s.x), std::fabs(s.y), std::fabs(s.z) });
                    cHalf = { r, r, r };
                }
                else if (pCol->m_ColliderType == COLLIDER_CAPSULE)
                {
                    const float r = pCol->m_Radius * std::max(std::fabs(s.x), std::fabs(s.z));
                    const float h = pCol->m_Height * std::fabs(s.y) * 0.5f;
                    cHalf = { r, std::max(r, h), r };
                }
                if (std::fabs(colCenter.x - center.x) <= (qHalf.x + cHalf.x) &&
                    std::fabs(colCenter.y - center.y) <= (qHalf.y + cHalf.y) &&
                    std::fabs(colCenter.z - center.z) <= (qHalf.z + cHalf.z))
                {
                    if (ppOutEntities && foundCount < maxCount)
                    {
                        ppOutEntities[foundCount] = GetOrCreateScriptEntityWrapper(entity);
                    }
                    ++foundCount;
                }
            }
            return foundCount;
        }

        bool IsRendererInView(const SScriptCameraView& view, const std::array<Vec3, 4>& aCorners)
        {
            float minX = 1e30f;
            float maxX = -1e30f;
            float minY = 1e30f;
            float maxY = -1e30f;
            for (const Vec3& corner : aCorners)
            {
                const Vec3 relative = corner - view.m_Position;
                const float depth = relative.dot(view.m_Forward);
                if (!view.m_Orthographic && depth <= 1e-4f)
                {
                    return true;
                }
                const float extent = view.m_Orthographic ? view.m_HalfHeight : view.m_HalfHeight * depth;
                const float x = relative.dot(view.m_Right) / (extent * view.m_Aspect);
                const float y = relative.dot(view.m_Up) / extent;
                minX = std::min(minX, x);
                maxX = std::max(maxX, x);
                minY = std::min(minY, y);
                maxY = std::max(maxY, y);
            }
            return maxX >= -1.0f && minX <= 1.0f && maxY >= -1.0f && minY <= 1.0f;
        }

        bool IsAnimatorCulled(const CScene& scene, int entityIndex, const SScriptCameraView& view)
        {
            const CSpriteRendererComponent* pRenderer =
                scene.m_vEntities[static_cast<size_t>(entityIndex)].Get<CSpriteRendererComponent>();
            if (!pRenderer)
            {
                return false;
            }
            if (!pRenderer->m_Enabled)
            {
                return true;
            }
            if (pRenderer->m_Sprite.empty())
            {
                return false;
            }
            const quark::SSprite sprite = quark::CSpriteSystem::Get().GetSprite(*pRenderer);
            if (!sprite.m_IsValid)
            {
                return false;
            }
            return !IsRendererInView(view,
                                     quark::sprites::WorldCorners(sprite, pRenderer->m_FlipX, pRenderer->m_FlipY,
                                                                  quark::ComposeWorld(scene, entityIndex)));
        }

        void UpdateAnimators(CScene& scene, float deltaTime, EAnimatorUpdateMode mode)
        {
            struct SPendingEvent
            {
                int m_EntityId = 0;
                quark::SAnimatorFiredEvent m_Event;
            };
            std::vector<SPendingEvent> vPending;
            std::vector<quark::SAnimatorFiredEvent> vEvents;
            SScriptCameraView view;
            int viewState = 0;
            for (size_t i = 0; i < scene.m_vEntities.size(); ++i)
            {
                CEntity& entity = scene.m_vEntities[i];
                CAnimatorComponent* pAnimator = entity.Get<CAnimatorComponent>();
                if (!pAnimator || !pAnimator->m_Enabled || pAnimator->m_UpdateMode != mode)
                {
                    continue;
                }
                if (pAnimator->m_CullingMode == EAnimatorCullingMode::CULL_COMPLETELY)
                {
                    if (viewState == 0)
                    {
                        viewState = ResolveMainCameraView(view) ? 1 : -1;
                    }
                    if (viewState > 0 && IsAnimatorCulled(scene, static_cast<int>(i), view))
                    {
                        continue;
                    }
                }
                vEvents.clear();
                pAnimator->Update(deltaTime, &vEvents);
                pAnimator->Apply(scene, static_cast<int>(i));
                for (quark::SAnimatorFiredEvent& event : vEvents)
                {
                    vPending.push_back({ entity.m_Id, std::move(event) });
                }
            }
            for (const SPendingEvent& pending : vPending)
            {
                const int entityIndex = scene.FindEntityIndexById(pending.m_EntityId);
                if (entityIndex < 0)
                {
                    continue;
                }
                CScriptComponent* pScriptComp =
                    scene.m_vEntities[static_cast<size_t>(entityIndex)].GetScriptComponent();
                if (!pScriptComp || !pScriptComp->m_pInstance || !pScriptComp->m_Enabled)
                {
                    continue;
                }
                SAnimationEventInfo info;
                info.m_Function = pending.m_Event.m_Event.m_Function;
                info.m_Float = pending.m_Event.m_Event.m_Float;
                info.m_Int = pending.m_Event.m_Event.m_Int;
                info.m_String = pending.m_Event.m_Event.m_String;
                info.m_Clip = pending.m_Event.m_Clip;
                info.m_Time = pending.m_Event.m_Event.m_Time;
                info.m_Layer = pending.m_Event.m_Layer;
                CScriptCallGuard::Run(pScriptComp->m_pInstance, "OnAnimationEvent",
                                      [&]()
                                      {
                                          pScriptComp->m_pInstance->OnAnimationEvent(info);
                                      });
            }
        }
    } // anonymous

    CScriptEngine::CScriptEngine()
    {
        g_InputCallbacks.pfnIsKeyDown = [](int key) -> bool
        {
            if (!CScriptEngine::Get().IsCursorLocked() && !CScriptEngine::Get().IsViewportHovered())
            {
                return false;
            }
            if (CScriptEngine::Get().IsImGuiCapturingKeyboard())
            {
                return false;
            }
            return ::IsKeyDown(static_cast<KeyboardKey>(key));
        };
        g_InputCallbacks.pfnIsKeyPressed = [](int key) -> bool
        {
            if (!CScriptEngine::Get().IsCursorLocked() && !CScriptEngine::Get().IsViewportHovered())
            {
                return false;
            }
            if (CScriptEngine::Get().IsImGuiCapturingKeyboard())
            {
                return false;
            }
            return ::IsKeyPressed(static_cast<KeyboardKey>(key));
        };
        g_InputCallbacks.pfnIsKeyReleased = [](int key) -> bool
        {
            if (!CScriptEngine::Get().IsCursorLocked() && !CScriptEngine::Get().IsViewportHovered())
            {
                return false;
            }
            if (CScriptEngine::Get().IsImGuiCapturingKeyboard())
            {
                return false;
            }
            return ::IsKeyReleased(static_cast<KeyboardKey>(key));
        };
        g_InputCallbacks.pfnIsKeyUp = [](int key) -> bool
        {
            if (!CScriptEngine::Get().IsCursorLocked() && !CScriptEngine::Get().IsViewportHovered())
            {
                return true;
            }
            if (CScriptEngine::Get().IsImGuiCapturingKeyboard())
            {
                return true;
            }
            return ::IsKeyUp(static_cast<KeyboardKey>(key));
        };
        g_InputCallbacks.pfnIsMouseButtonDown = [](int button) -> bool
        {
            if (!CScriptEngine::Get().IsCursorLocked() && !CScriptEngine::Get().IsViewportHovered())
            {
                return false;
            }
            if (CScriptEngine::Get().IsImGuiCapturingMouse())
            {
                return false;
            }
            return ::IsMouseButtonDown(static_cast<MouseButton>(button));
        };
        g_InputCallbacks.pfnIsMouseButtonPressed = [](int button) -> bool
        {
            if (!CScriptEngine::Get().IsCursorLocked() && !CScriptEngine::Get().IsViewportHovered())
            {
                return false;
            }
            if (CScriptEngine::Get().IsImGuiCapturingMouse())
            {
                return false;
            }
            return ::IsMouseButtonPressed(static_cast<MouseButton>(button));
        };
        g_InputCallbacks.pfnIsMouseButtonReleased = [](int button) -> bool
        {
            if (!CScriptEngine::Get().IsCursorLocked() && !CScriptEngine::Get().IsViewportHovered())
            {
                return false;
            }
            if (CScriptEngine::Get().IsImGuiCapturingMouse())
            {
                return false;
            }
            return ::IsMouseButtonReleased(static_cast<MouseButton>(button));
        };
        g_InputCallbacks.pfnIsMouseButtonUp = [](int button) -> bool
        {
            if (!CScriptEngine::Get().IsCursorLocked() && !CScriptEngine::Get().IsViewportHovered())
            {
                return true;
            }
            if (CScriptEngine::Get().IsImGuiCapturingMouse())
            {
                return true;
            }
            return ::IsMouseButtonUp(static_cast<MouseButton>(button));
        };
        g_InputCallbacks.pfnGetMousePosition = []() -> Vec2
        {
            return CScriptEngine::Get().ToViewportPointer(::GetMousePosition());
        };
        g_InputCallbacks.pfnGetMouseDelta = []() -> Vec2
        {
            if (!CScriptEngine::Get().IsCursorLocked())
            {
                return Vec2{ 0.0f, 0.0f };
            }
            if (s_DiscardMouseDeltaFrames > 0)
            {
                ::GetMouseDelta();
                return Vec2{ 0.0f, 0.0f };
            }
            Vec2 delta = ::GetMouseDelta();
            if (delta.x * delta.x + delta.y * delta.y > 40000.0f)
            {
                return Vec2{ 0.0f, 0.0f };
            }
            return delta;
        };
        g_InputCallbacks.pfnGetMouseWheelMove = []() -> float
        {
            if (!CScriptEngine::Get().IsCursorLocked() && !CScriptEngine::Get().IsViewportHovered())
            {
                return 0.0f;
            }
            if (CScriptEngine::Get().IsImGuiCapturingMouse())
            {
                return 0.0f;
            }
            return ::GetMouseWheelMove();
        };
        g_InputCallbacks.pfnSetCursorLocked = [](bool locked)
        {
            CScriptEngine::Get().SetCursorLocked(locked);
        };
        g_InputCallbacks.pfnIsCursorLocked = []() -> bool
        {
            return CScriptEngine::Get().IsCursorLocked();
        };
        g_InputCallbacks.pfnSetCursorVisible = [](bool visible)
        {
            try
            {
                if (visible)
                {
                    ::ShowCursor();
                }
                else
                {
                    ::HideCursor();
                }
            }
            catch (...)
            {
            }
        };
        g_InputCallbacks.pfnIsCursorVisible = []() -> bool
        {
            try
            {
                return !::IsCursorHidden();
            }
            catch (...)
            {
                return true;
            }
        };
        g_InputCallbacks.pfnIsViewportHovered = []() -> bool
        {
            return CScriptEngine::Get().IsViewportHovered();
        };
        g_InputCallbacks.pfnIsActionDown = [](const char* pAction) -> bool
        {
            if (!pAction || !CScriptEngine::Get().IsViewportHovered() ||
                CScriptEngine::Get().IsImGuiCapturingKeyboard() || CScriptEngine::Get().IsImGuiCapturingMouse())
            {
                return false;
            }
            return CScriptEngine::Get().GetInputMap().IsActionDown(pAction);
        };
        g_InputCallbacks.pfnIsActionPressed = [](const char* pAction) -> bool
        {
            if (!pAction || !CScriptEngine::Get().IsViewportHovered() ||
                CScriptEngine::Get().IsImGuiCapturingKeyboard() || CScriptEngine::Get().IsImGuiCapturingMouse())
            {
                return false;
            }
            return CScriptEngine::Get().GetInputMap().IsActionPressed(pAction);
        };
        g_InputCallbacks.pfnIsActionReleased = [](const char* pAction) -> bool
        {
            if (!pAction || !CScriptEngine::Get().IsViewportHovered() ||
                CScriptEngine::Get().IsImGuiCapturingKeyboard() || CScriptEngine::Get().IsImGuiCapturingMouse())
            {
                return false;
            }
            return CScriptEngine::Get().GetInputMap().IsActionReleased(pAction);
        };
        g_InputCallbacks.pfnGetActionAxis = [](const char* pNegAction, const char* pPosAction) -> float
        {
            if (!pNegAction || !pPosAction || !CScriptEngine::Get().IsViewportHovered() ||
                CScriptEngine::Get().IsImGuiCapturingKeyboard() || CScriptEngine::Get().IsImGuiCapturingMouse())
            {
                return 0.0f;
            }
            return CScriptEngine::Get().GetInputMap().GetActionAxis(pNegAction, pPosAction);
        };
        g_InputCallbacks.pfnRebindAction = [](const char* pAction, int bindingType, int code, int gamepadIndex,
                                              int slotIndex) -> bool
        {
            if (!pAction)
            {
                return false;
            }
            SInputBinding binding;
            if (bindingType == 1)
            {
                binding.m_Type = EInputBindingType::MOUSE_BUTTON;
            }
            else if (bindingType == 2)
            {
                binding.m_Type = EInputBindingType::GAMEPAD_BUTTON;
            }
            else
            {
                binding.m_Type = EInputBindingType::KEY;
            }
            binding.m_Code = code;
            binding.m_GamepadIndex = gamepadIndex;
            return CScriptEngine::Get().GetInputMap().RebindAction(pAction, binding, slotIndex);
        };
        g_InputCallbacks.pfnGetActionBindingName = [](const char* pAction, char* pOutBuf, int bufSize)
        {
            if (!pOutBuf || bufSize <= 0)
            {
                return;
            }
            pOutBuf[0] = '\0';
            if (!pAction)
            {
                return;
            }
            const std::string display = CScriptEngine::Get().GetInputMap().GetActionBindingsDisplay(pAction);
            const size_t copyLen = std::min(display.size(), static_cast<size_t>(bufSize - 1));
            std::memcpy(pOutBuf, display.data(), copyLen);
            pOutBuf[copyLen] = '\0';
        };
        g_InputCallbacks.pfnSaveBindings = []() -> bool
        {
            return CScriptEngine::Get().SaveRuntimeInputBindings();
        };
        g_InputCallbacks.pfnLoadBindings = []() -> bool
        {
            return CScriptEngine::Get().LoadRuntimeInputBindings();
        };
        g_InputCallbacks.pfnResetBindings = []()
        {
            CScriptEngine::Get().GetInputMap().ResetToDefaults();
        };
        g_InputCallbacks.pfnIsGamepadAvailable = [](int gamepad) -> bool
        {
            return ::IsGamepadAvailable(gamepad);
        };
        g_InputCallbacks.pfnGetGamepadCount = []() -> int
        {
            return ::GetGamepadCount();
        };
        g_InputCallbacks.pfnIsGamepadButtonDown = [](int gamepad, int button) -> bool
        {
            if (!CScriptEngine::Get().IsViewportHovered())
            {
                return false;
            }
            return ::IsGamepadAvailable(gamepad) && ::IsGamepadButtonDown(gamepad, button);
        };
        g_InputCallbacks.pfnIsGamepadButtonPressed = [](int gamepad, int button) -> bool
        {
            if (!CScriptEngine::Get().IsViewportHovered())
            {
                return false;
            }
            return ::IsGamepadAvailable(gamepad) && ::IsGamepadButtonPressed(gamepad, button);
        };
        g_InputCallbacks.pfnIsGamepadButtonReleased = [](int gamepad, int button) -> bool
        {
            if (!CScriptEngine::Get().IsViewportHovered())
            {
                return false;
            }
            return ::IsGamepadAvailable(gamepad) && ::IsGamepadButtonReleased(gamepad, button);
        };
        g_InputCallbacks.pfnGetGamepadAxis = [](int gamepad, int axis) -> float
        {
            if (!CScriptEngine::Get().IsViewportHovered() || !::IsGamepadAvailable(gamepad))
            {
                return 0.0f;
            }
            return ::GetGamepadAxisMovement(gamepad, axis);
        };
        g_InputCallbacks.pfnSetGamepadVibration = [](int gamepad, float lowFreq, float highFreq, float durationSeconds)
        {
            if (::IsGamepadAvailable(gamepad))
            {
                ::SetGamepadVibration(gamepad, lowFreq, highFreq, durationSeconds);
            }
        };

        m_InputMap.ResetToDefaults();

        g_TimeCallbacks.pfnGetDeltaTime = []() -> float
        {
            return s_ScriptDeltaTime * s_ScriptTimeScale;
        };
        g_TimeCallbacks.pfnGetUnscaledDeltaTime = []() -> float
        {
            return s_ScriptDeltaTime;
        };
        g_TimeCallbacks.pfnGetFixedDeltaTime = []() -> float
        {
            return s_ScriptFixedDeltaTime;
        };
        g_TimeCallbacks.pfnSetFixedDeltaTime = [](float fixedStep)
        {
            s_ScriptFixedDeltaTime = std::clamp(fixedStep, 0.001f, 1.0f);
        };
        g_TimeCallbacks.pfnGetTime = []() -> double
        {
            return s_ScriptAccumulatedTime;
        };
        g_TimeCallbacks.pfnGetTimeScale = []() -> float
        {
            return s_ScriptTimeScale;
        };
        g_TimeCallbacks.pfnSetTimeScale = [](float scale)
        {
            s_ScriptTimeScale = std::max(0.0f, scale);
        };

        g_SceneCallbacks.pfnFindEntityByName = [](const char* pName) -> CScriptEntity*
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene || !pName)
            {
                return nullptr;
            }
            for (auto& entity : pScene->m_vEntities)
            {
                if (entity.m_Name == pName && !CScriptEngine::Get().IsEntityPendingDestroy(entity.m_Id))
                {
                    return GetOrCreateScriptEntityWrapper(entity);
                }
            }
            return nullptr;
        };

        g_SceneCallbacks.pfnFindEntityById = [](int entityId) -> CScriptEntity*
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene || entityId < 0 || CScriptEngine::Get().IsEntityPendingDestroy(entityId))
            {
                return nullptr;
            }
            for (auto& entity : pScene->m_vEntities)
            {
                if (entity.m_Id == entityId)
                {
                    return GetOrCreateScriptEntityWrapper(entity);
                }
            }
            if (entityId < static_cast<int>(pScene->m_vEntities.size()))
            {
                return GetOrCreateScriptEntityWrapper(pScene->m_vEntities[entityId]);
            }
            return nullptr;
        };

        g_SceneCallbacks.pfnFindEntitiesWithTag = [](const char* pTag, CScriptEntity** ppOutEntities,
                                                     int maxCount) -> int
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene || !pTag || pTag[0] == '\0')
            {
                return 0;
            }
            int foundCount = 0;
            for (auto& entity : pScene->m_vEntities)
            {
                const bool hasTag =
                    std::find(entity.m_vTags.begin(), entity.m_vTags.end(), pTag) != entity.m_vTags.end();
                if (!hasTag || CScriptEngine::Get().IsEntityPendingDestroy(entity.m_Id))
                {
                    continue;
                }
                if (ppOutEntities && foundCount < maxCount)
                {
                    ppOutEntities[foundCount] = GetOrCreateScriptEntityWrapper(entity);
                }
                ++foundCount;
            }
            return foundCount;
        };

        g_SceneCallbacks.pfnInstantiateEntity = [](CScriptEntity* pSourceEntity) -> CScriptEntity*
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene || !pSourceEntity || !pSourceEntity->GetRawEntity())
            {
                return nullptr;
            }
            const int sourceId = pSourceEntity->GetId();
            int sourceIndex = -1;
            for (int i = 0; i < static_cast<int>(pScene->m_vEntities.size()); ++i)
            {
                if (pScene->m_vEntities[i].m_Id == sourceId || &pScene->m_vEntities[i] == pSourceEntity->GetRawEntity())
                {
                    sourceIndex = i;
                    break;
                }
            }
            if (sourceIndex < 0)
            {
                return nullptr;
            }

            CEntity cloned = pScene->m_vEntities[sourceIndex];
            cloned.m_Id = static_cast<int>(pScene->m_vEntities.size());
            auto isNameTaken = [pScene](const std::string& candidate)
            {
                for (const auto& entity : pScene->m_vEntities)
                {
                    if (entity.m_Name == candidate)
                    {
                        return true;
                    }
                }
                return false;
            };
            std::string uniqueName = cloned.m_Name;
            for (int suffix = 1; isNameTaken(uniqueName); ++suffix)
            {
                uniqueName = cloned.m_Name + " (" + std::to_string(suffix) + ")";
            }
            cloned.m_Name = uniqueName;
            pScene->m_vEntities.push_back(std::move(cloned));
            RefreshSceneScriptEntityPointers(*pScene);

            CEntity& spawned = pScene->m_vEntities.back();
            EnsureRuntimeEntityModel(spawned);
            if (CScriptEngine::Get().CreateEntityScript(spawned))
            {
                CScriptEngine::Get().StartEntityScript(spawned);
            }
            return GetOrCreateScriptEntityWrapper(spawned);
        };

        g_SceneCallbacks.pfnInstantiatePrefab = [](const char* pPrefabPath) -> CScriptEntity*
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene || !pPrefabPath || pPrefabPath[0] == '\0')
            {
                return nullptr;
            }

            const fs::path resolvedPath = ResolvePrefabPath(pPrefabPath);
            std::ifstream prefabFile(resolvedPath);
            if (!prefabFile.is_open())
            {
                CScriptEngine::Get().LogMessage(
                    EScriptLogLevel::ERR, "Scene::Instantiate: prefab not found '" + std::string(pPrefabPath) + "'");
                return nullptr;
            }
            std::stringstream buffer;
            buffer << prefabFile.rdbuf();

            CComponentFactoryRegistry defaultFactories;
            const CComponentFactoryRegistry* pFactories =
                pScene->m_pComponentRegistry ? pScene->m_pComponentRegistry : &defaultFactories;
            std::vector<int> vCreatedIndices;
            if (!quark::CSceneDocument::InstantiatePrefab(buffer.str(), *pScene, *pFactories, -1, &vCreatedIndices) ||
                vCreatedIndices.empty())
            {
                return nullptr;
            }

            RefreshSceneScriptEntityPointers(*pScene);
            for (int createdIdx : vCreatedIndices)
            {
                if (createdIdx < 0 || createdIdx >= static_cast<int>(pScene->m_vEntities.size()))
                {
                    continue;
                }
                CEntity& spawned = pScene->m_vEntities[createdIdx];
                EnsureRuntimeEntityModel(spawned);
                if (CScriptEngine::Get().CreateEntityScript(spawned))
                {
                    CScriptEngine::Get().StartEntityScript(spawned);
                }
            }

            return GetOrCreateScriptEntityWrapper(pScene->m_vEntities[vCreatedIndices.front()]);
        };

        g_SceneCallbacks.pfnCreateEntity = [](const char* pName, Vec3 position) -> CScriptEntity*
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene)
            {
                return nullptr;
            }

            const int newId = static_cast<int>(pScene->m_vEntities.size());
            CEntity entity(newId);
            const std::string baseName = (pName && pName[0] != '\0') ? pName : "Entity";
            entity.m_Name = MakeUniqueEntityNameInScene(*pScene, baseName);
            if (CTransformComponent* pTransform = entity.GetTransformComponent())
            {
                pTransform->m_Position = position;
                pTransform->ClearLocalMatrixOverride();
            }
            if (CMeshComponent* pMesh = entity.GetMeshComponent())
            {
                pMesh->m_Enabled = false;
            }
            pScene->m_vEntities.push_back(std::move(entity));
            RefreshSceneScriptEntityPointers(*pScene);
            pScene->BumpTransformRevision();
            return GetOrCreateScriptEntityWrapper(pScene->m_vEntities.back());
        };

        g_SceneCallbacks.pfnCreatePrimitive = [](int primitiveType, const char* pName, Vec3 position,
                                                 Vec3 scale) -> CScriptEntity*
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene)
            {
                return nullptr;
            }

            const int newId = static_cast<int>(pScene->m_vEntities.size());
            CEntity entity(newId);
            const EObjectType objType = static_cast<EObjectType>(std::clamp(primitiveType, 0, 6));
            const std::string defaultName = ObjectTypeName(objType);
            const std::string baseName = (pName && pName[0] != '\0') ? pName : defaultName;
            entity.m_Name = MakeUniqueEntityNameInScene(*pScene, baseName);

            if (CTransformComponent* pTransform = entity.GetTransformComponent())
            {
                pTransform->m_Position = position;
                pTransform->m_Scale = scale;
                pTransform->ClearLocalMatrixOverride();
            }
            if (CMeshComponent* pMesh = entity.GetMeshComponent())
            {
                pMesh->m_Enabled = true;
                pMesh->m_Type = objType;
                pMesh->m_AssetName = defaultName;
                pMesh->m_Segments = 16;
                for (const auto& existing : pScene->m_vEntities)
                {
                    if (const CMeshComponent* pExistingMesh = existing.GetMeshComponent())
                    {
                        if (pExistingMesh->m_pAsset && pExistingMesh->m_AssetName == defaultName)
                        {
                            pMesh->m_pAsset = pExistingMesh->m_pAsset;
                            break;
                        }
                    }
                }
            }

            if (!entity.GetMaterialComponent())
            {
                entity.GetComponents()->AddComponent(std::make_shared<CMaterialComponent>());
            }

            auto pCollider = std::make_shared<CCollisionComponent>();
            if (objType == OBJECT_SPHERE)
            {
                pCollider->m_ColliderType = COLLIDER_SPHERE;
                pCollider->m_Radius = 0.5f;
            }
            else if (objType == OBJECT_CAPSULE)
            {
                pCollider->m_ColliderType = COLLIDER_CAPSULE;
                pCollider->m_Radius = 0.5f;
                pCollider->m_Height = 2.0f;
            }
            else
            {
                pCollider->m_ColliderType = COLLIDER_BOX;
                pCollider->m_Size = { 1.0f, 1.0f, 1.0f };
            }
            entity.GetComponents()->AddComponent(pCollider);

            EnsureRuntimeEntityModel(entity);
            pScene->m_vEntities.push_back(std::move(entity));
            RefreshSceneScriptEntityPointers(*pScene);
            pScene->BumpTransformRevision();
            return GetOrCreateScriptEntityWrapper(pScene->m_vEntities.back());
        };

        g_SceneCallbacks.pfnDestroyEntity = [](CScriptEntity* pEntity)
        {
            if (pEntity)
            {
                g_SceneCallbacks.pfnDestroyEntityById(pEntity->GetId());
            }
        };

        g_SceneCallbacks.pfnDestroyEntityById = [](int entityId)
        {
            CScriptEngine::Get().RequestDestroyEntity(entityId);
        };

        g_SceneCallbacks.pfnLoadScene = [](const char* pScenePath) -> bool
        {
            if (!pScenePath || pScenePath[0] == '\0')
            {
                return false;
            }
            return CScriptEngine::Get().RequestLoadScene(pScenePath);
        };

        g_SceneCallbacks.pfnReloadScene = []() -> bool
        {
            return CScriptEngine::Get().ReloadActiveScene();
        };

        g_SceneCallbacks.pfnGetActiveSceneName = []() -> const char*
        {
            return CScriptEngine::Get().GetActiveSceneName().c_str();
        };

        g_SceneCallbacks.pfnGetActiveScenePath = []() -> const char*
        {
            return CScriptEngine::Get().GetActiveScenePath().c_str();
        };

        g_SceneCallbacks.pfnGetSceneCount = []() -> int
        {
            const std::string& projectPath = CScriptEngine::Get().GetActiveProjectPath();
            if (projectPath.empty())
            {
                return 0;
            }
            std::error_code ec;
            return static_cast<int>(
                quark::CSceneFiles::Find(projectPath, quark::ESceneSearch::PROJECT_AND_RESOURCES, ec).size());
        };

        g_SceneCallbacks.pfnGetScenePath = [](int index) -> const char*
        {
            const std::string& projectPath = CScriptEngine::Get().GetActiveProjectPath();
            if (projectPath.empty() || index < 0)
            {
                return nullptr;
            }
            std::error_code ec;
            const std::vector<std::string> vScenes =
                quark::CSceneFiles::Find(projectPath, quark::ESceneSearch::PROJECT_AND_RESOURCES, ec);
            if (index >= static_cast<int>(vScenes.size()))
            {
                return nullptr;
            }
            static thread_local std::string s_LastScenePath;
            s_LastScenePath = vScenes[static_cast<size_t>(index)];
            return s_LastScenePath.c_str();
        };

        g_SceneCallbacks.pfnDontDestroyOnLoad = [](CScriptEntity* pEntity)
        {
            if (pEntity && pEntity->GetId() >= 0)
            {
                CScriptEngine::Get().MarkDontDestroyOnLoad(pEntity->GetId());
            }
        };

        g_SceneCallbacks.pfnSetPersistentString = [](const char* pKey, const char* pValue)
        {
            if (pKey && pKey[0] != '\0')
            {
                CScriptEngine::Get().SetPersistentString(pKey, pValue ? pValue : "");
            }
        };

        g_SceneCallbacks.pfnGetPersistentString = [](const char* pKey, char* pOutBuffer, int bufferSize) -> bool
        {
            if (!pKey || !pOutBuffer || bufferSize <= 0)
            {
                return false;
            }
            std::string value;
            if (!CScriptEngine::Get().GetPersistentString(pKey, value))
            {
                return false;
            }
            std::snprintf(pOutBuffer, static_cast<size_t>(bufferSize), "%s", value.c_str());
            return true;
        };

        g_SceneCallbacks.pfnSetPersistentInt = [](const char* pKey, int value)
        {
            if (pKey && pKey[0] != '\0')
            {
                CScriptEngine::Get().SetPersistentInt(pKey, value);
            }
        };

        g_SceneCallbacks.pfnGetPersistentInt = [](const char* pKey, int defaultValue) -> int
        {
            if (!pKey || pKey[0] == '\0')
            {
                return defaultValue;
            }
            return CScriptEngine::Get().GetPersistentInt(pKey, defaultValue);
        };

        g_SceneCallbacks.pfnSetPersistentFloat = [](const char* pKey, float value)
        {
            if (pKey && pKey[0] != '\0')
            {
                CScriptEngine::Get().SetPersistentFloat(pKey, value);
            }
        };

        g_SceneCallbacks.pfnGetPersistentFloat = [](const char* pKey, float defaultValue) -> float
        {
            if (!pKey || pKey[0] == '\0')
            {
                return defaultValue;
            }
            return CScriptEngine::Get().GetPersistentFloat(pKey, defaultValue);
        };

        g_SceneCallbacks.pfnSetPersistentBool = [](const char* pKey, bool value)
        {
            if (pKey && pKey[0] != '\0')
            {
                CScriptEngine::Get().SetPersistentBool(pKey, value);
            }
        };

        g_SceneCallbacks.pfnGetPersistentBool = [](const char* pKey, bool defaultValue) -> bool
        {
            if (!pKey || pKey[0] == '\0')
            {
                return defaultValue;
            }
            return CScriptEngine::Get().GetPersistentBool(pKey, defaultValue);
        };

        g_SceneCallbacks.pfnHasPersistentKey = [](const char* pKey) -> bool
        {
            if (!pKey || pKey[0] == '\0')
            {
                return false;
            }
            return CScriptEngine::Get().HasPersistentKey(pKey);
        };

        g_SceneCallbacks.pfnRemovePersistentKey = [](const char* pKey)
        {
            if (pKey && pKey[0] != '\0')
            {
                CScriptEngine::Get().RemovePersistentKey(pKey);
            }
        };

        g_SceneCallbacks.pfnClearPersistentData = []()
        {
            CScriptEngine::Get().ClearPersistentData();
        };

        g_PhysicsCallbacks.pfnRaycast = [](Vec3 origin, Vec3 direction, float maxDistance, bool includeTriggers,
                                           int ignoreEntityId, SRaycastHit* pOutHit) -> bool
        {
            return ScriptRaycast(origin, direction, maxDistance, includeTriggers, ignoreEntityId,
                                 quark::physics::DEFAULT_RAYCAST_LAYERS, pOutHit);
        };
        g_PhysicsCallbacks.pfnRaycastMasked = &ScriptRaycast;
        g_PhysicsCallbacks.pfnSphereCast = [](Vec3 origin, float radius, Vec3 direction, float maxDistance,
                                              bool includeTriggers, int ignoreEntityId, SRaycastHit* pOutHit) -> bool
        {
            return ScriptSphereCast(origin, radius, direction, maxDistance, includeTriggers, ignoreEntityId,
                                    quark::physics::DEFAULT_RAYCAST_LAYERS, pOutHit);
        };
        g_PhysicsCallbacks.pfnSphereCastMasked = &ScriptSphereCast;
        g_PhysicsCallbacks.pfnBoxCast = [](Vec3 origin, Vec3 halfExtents, Vec3 direction, float maxDistance,
                                           bool includeTriggers, int ignoreEntityId, SRaycastHit* pOutHit) -> bool
        {
            return ScriptBoxCast(origin, halfExtents, direction, maxDistance, includeTriggers, ignoreEntityId,
                                 quark::physics::DEFAULT_RAYCAST_LAYERS, pOutHit);
        };
        g_PhysicsCallbacks.pfnBoxCastMasked = &ScriptBoxCast;
        g_PhysicsCallbacks.pfnRaycastAll = [](Vec3 origin, Vec3 direction, float maxDistance, bool includeTriggers,
                                              int ignoreEntityId, SRaycastHit* pOutHits, int maxHits) -> int
        {
            return ScriptRaycastAll(origin, direction, maxDistance, includeTriggers, ignoreEntityId,
                                    quark::physics::DEFAULT_RAYCAST_LAYERS, pOutHits, maxHits);
        };
        g_PhysicsCallbacks.pfnRaycastAllMasked = &ScriptRaycastAll;
        g_PhysicsCallbacks.pfnOverlapSphere = [](Vec3 center, float radius, bool includeTriggers, int ignoreEntityId,
                                                 CScriptEntity** ppOutEntities, int maxCount) -> int
        {
            return ScriptOverlapSphere(center, radius, includeTriggers, ignoreEntityId, quark::physics::ALL_LAYERS,
                                       ppOutEntities, maxCount);
        };
        g_PhysicsCallbacks.pfnOverlapSphereMasked = &ScriptOverlapSphere;
        g_PhysicsCallbacks.pfnOverlapBox = [](Vec3 center, Vec3 halfExtents, bool includeTriggers, int ignoreEntityId,
                                              CScriptEntity** ppOutEntities, int maxCount) -> int
        {
            return ScriptOverlapBox(center, halfExtents, includeTriggers, ignoreEntityId, quark::physics::ALL_LAYERS,
                                    ppOutEntities, maxCount);
        };
        g_PhysicsCallbacks.pfnOverlapBoxMasked = &ScriptOverlapBox;
        g_PhysicsCallbacks.pfnAddForce = [](CScriptEntity* pEntity, Vec3 force)
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            if (CRigidbodyComponent* pBody = pEntity->GetRawEntity()->GetRigidbodyComponent())
            {
                pBody->AddForce(force);
            }
        };
        g_PhysicsCallbacks.pfnAddImpulse = [](CScriptEntity* pEntity, Vec3 impulse)
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            if (CRigidbodyComponent* pBody = pEntity->GetRawEntity()->GetRigidbodyComponent())
            {
                pBody->AddImpulse(impulse);
            }
        };
        g_PhysicsCallbacks.pfnAddTorque = [](CScriptEntity* pEntity, Vec3 torque)
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            if (CRigidbodyComponent* pBody = pEntity->GetRawEntity()->GetRigidbodyComponent())
            {
                pBody->AddTorque(torque);
            }
        };
        g_PhysicsCallbacks.pfnSetVelocity = [](CScriptEntity* pEntity, Vec3 velocity)
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            if (CRigidbodyComponent* pBody = pEntity->GetRawEntity()->GetRigidbodyComponent())
            {
                pBody->SetVelocity(velocity);
            }
        };
        g_PhysicsCallbacks.pfnGetVelocity = [](CScriptEntity* pEntity) -> Vec3
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return { 0.0f, 0.0f, 0.0f };
            }
            if (const CRigidbodyComponent* pBody = pEntity->GetRawEntity()->GetRigidbodyComponent())
            {
                return pBody->m_Velocity;
            }
            return { 0.0f, 0.0f, 0.0f };
        };
        g_PhysicsCallbacks.pfnSetAngularVelocity = [](CScriptEntity* pEntity, Vec3 angularVelocity)
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            if (CRigidbodyComponent* pBody = pEntity->GetRawEntity()->GetRigidbodyComponent())
            {
                pBody->SetAngularVelocity(angularVelocity);
            }
        };
        g_PhysicsCallbacks.pfnGetAngularVelocity = [](CScriptEntity* pEntity) -> Vec3
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return { 0.0f, 0.0f, 0.0f };
            }
            if (const CRigidbodyComponent* pBody = pEntity->GetRawEntity()->GetRigidbodyComponent())
            {
                return pBody->m_AngularVelocity;
            }
            return { 0.0f, 0.0f, 0.0f };
        };
        g_PhysicsCallbacks.pfnIsGrounded = [](CScriptEntity* pEntity) -> bool
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return false;
            }
            if (const CRigidbodyComponent* pBody = pEntity->GetRawEntity()->GetRigidbodyComponent())
            {
                return pBody->m_IsGrounded;
            }
            return false;
        };
        g_PhysicsCallbacks.pfnSetTrigger = [](CScriptEntity* pEntity, bool isTrigger)
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            if (CCollisionComponent* pCol = pEntity->GetRawEntity()->GetCollisionComponent())
            {
                pCol->m_IsTrigger = isTrigger;
            }
        };
        g_PhysicsCallbacks.pfnIsTrigger = [](CScriptEntity* pEntity) -> bool
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return false;
            }
            if (const CCollisionComponent* pCol = pEntity->GetRawEntity()->GetCollisionComponent())
            {
                return pCol->m_IsTrigger;
            }
            return false;
        };
        g_PhysicsCallbacks.pfnSetGravity = [](Vec3 gravity)
        {
            CScriptEngine::Get().GetPhysicsWorld().SetGravity(gravity);
        };
        g_PhysicsCallbacks.pfnGetGravity = []() -> Vec3
        {
            return CScriptEngine::Get().GetPhysicsWorld().GetGravity();
        };

        g_PhysicsCallbacks.pfnLayerNameToIndex = [](const char* pName) -> int
        {
            return pName ? CScriptEngine::Get().GetPhysicsWorld().GetLayerSettings().NameToLayer(pName) : -1;
        };

        g_PhysicsCallbacks.pfnLayerIndexToName = [](int layer, char* pOutBuffer, int bufferSize) -> int
        {
            const std::string name = CScriptEngine::Get().GetPhysicsWorld().GetLayerSettings().LayerToName(layer);
            if (pOutBuffer && bufferSize > 0)
            {
                const size_t copyCount = std::min(name.size(), static_cast<size_t>(bufferSize - 1));
                name.copy(pOutBuffer, copyCount);
                pOutBuffer[copyCount] = '\0';
            }
            return static_cast<int>(name.size());
        };

        g_PhysicsCallbacks.pfnIgnoreLayerCollision = [](int layerA, int layerB, bool ignore)
        {
            quark::physics::CPhysicsWorld& world = CScriptEngine::Get().GetPhysicsWorld();
            world.SetLayerCollision(layerA, layerB, !ignore);
            CScriptEngine::Get().GetPhysicsWorld2D().SetLayerSettings(world.GetLayerSettings());
        };

        g_PhysicsCallbacks.pfnQuery2D = &ScriptQuery2D;
        g_PhysicsCallbacks.pfnRigidbody2DApply = [](CScriptEntity* pEntity, int action, Vec2 value)
        {
            CRigidbody2DComponent* pBody = FindScriptComponent<CRigidbody2DComponent>(pEntity);
            if (pBody && std::isfinite(value.x) && std::isfinite(value.y))
            {
                ApplyRigidbody2D(*pBody, static_cast<ERigidbody2DAction>(action), value);
            }
        };
        g_PhysicsCallbacks.pfnRigidbody2DGetVelocity = [](CScriptEntity* pEntity) -> Vec2
        {
            const CRigidbody2DComponent* pBody = FindScriptComponent<CRigidbody2DComponent>(pEntity);
            return pBody ? pBody->m_Velocity : Vec2{ 0.0f, 0.0f };
        };
        g_PhysicsCallbacks.pfnRigidbody2DSetProperty = [](CScriptEntity* pEntity, int property, float value)
        {
            if (static_cast<ERigidbody2DProperty>(property) == ERigidbody2DProperty::IS_TRIGGER)
            {
                for (CCollider2DComponent* pCollider :
                     { static_cast<CCollider2DComponent*>(FindOptionalComponent<CBoxCollider2DComponent>(pEntity)),
                       static_cast<CCollider2DComponent*>(FindOptionalComponent<CCircleCollider2DComponent>(pEntity)) })
                {
                    if (pCollider)
                    {
                        pCollider->m_IsTrigger = value != 0.0f;
                    }
                }
                return;
            }
            if (CRigidbody2DComponent* pBody = FindScriptComponent<CRigidbody2DComponent>(pEntity);
                pBody && std::isfinite(value))
            {
                SetRigidbody2DProperty(*pBody, static_cast<ERigidbody2DProperty>(property), value);
            }
        };
        g_PhysicsCallbacks.pfnRigidbody2DGetProperty = [](CScriptEntity* pEntity, int property) -> float
        {
            if (static_cast<ERigidbody2DProperty>(property) == ERigidbody2DProperty::IS_TRIGGER)
            {
                const CCollider2DComponent* pCollider = FindOptionalComponent<CBoxCollider2DComponent>(pEntity);
                pCollider = pCollider ? pCollider : FindOptionalComponent<CCircleCollider2DComponent>(pEntity);
                return pCollider && pCollider->m_IsTrigger ? 1.0f : 0.0f;
            }
            const CRigidbody2DComponent* pBody = FindScriptComponent<CRigidbody2DComponent>(pEntity);
            return pBody ? GetRigidbody2DProperty(*pBody, static_cast<ERigidbody2DProperty>(property)) : 0.0f;
        };
        g_PhysicsCallbacks.pfnSetGravity2D = [](Vec2 gravity)
        {
            if (std::isfinite(gravity.x) && std::isfinite(gravity.y))
            {
                CScriptEngine::Get().GetPhysicsWorld2D().SetGravity(gravity);
            }
        };
        g_PhysicsCallbacks.pfnGetGravity2D = []() -> Vec2
        {
            return CScriptEngine::Get().GetPhysicsWorld2D().GetGravity();
        };

        g_PhysicsCallbacks.pfnGetIgnoreLayerCollision = [](int layerA, int layerB) -> bool
        {
            return !CScriptEngine::Get().GetPhysicsWorld().GetLayerSettings().CanCollide(layerA, layerB);
        };

        g_RenderCallbacks.pfnSetMaterialColor = [](CScriptEntity* pEntity, Color color)
        {
            if (pEntity)
            {
                pEntity->SetMaterialColor(color);
            }
        };
        g_RenderCallbacks.pfnGetMaterialColor = [](CScriptEntity* pEntity) -> Color
        {
            return pEntity ? pEntity->GetMaterialColor() : WHITE;
        };
        g_RenderCallbacks.pfnSetEmissionColor = [](CScriptEntity* pEntity, Color color)
        {
            if (pEntity && pEntity->GetRawEntity())
            {
                if (CMaterialComponent* pMat = pEntity->GetRawEntity()->GetMaterialComponent())
                {
                    pMat->m_EmissionColor = color;
                }
            }
        };
        g_RenderCallbacks.pfnGetEmissionColor = [](CScriptEntity* pEntity) -> Color
        {
            if (pEntity && pEntity->GetRawEntity())
            {
                if (const CMaterialComponent* pMat = pEntity->GetRawEntity()->GetMaterialComponent())
                {
                    return pMat->m_EmissionColor;
                }
            }
            return Color{ 0, 0, 0, 255 };
        };
        g_RenderCallbacks.pfnSetEmissionIntensity = [](CScriptEntity* pEntity, float intensity)
        {
            if (pEntity && pEntity->GetRawEntity())
            {
                if (CMaterialComponent* pMat = pEntity->GetRawEntity()->GetMaterialComponent())
                {
                    pMat->m_EmissionIntensity = std::clamp(intensity, 0.0f, 20.0f);
                }
            }
        };
        g_RenderCallbacks.pfnGetEmissionIntensity = [](CScriptEntity* pEntity) -> float
        {
            if (pEntity && pEntity->GetRawEntity())
            {
                if (const CMaterialComponent* pMat = pEntity->GetRawEntity()->GetMaterialComponent())
                {
                    return pMat->m_EmissionIntensity;
                }
            }
            return 0.0f;
        };
        g_RenderCallbacks.pfnSetMetallic = [](CScriptEntity* pEntity, float metallic)
        {
            if (pEntity && pEntity->GetRawEntity())
            {
                if (CMaterialComponent* pMat = pEntity->GetRawEntity()->GetMaterialComponent())
                {
                    pMat->m_Metallic = std::clamp(metallic, 0.0f, 1.0f);
                }
            }
        };
        g_RenderCallbacks.pfnGetMetallic = [](CScriptEntity* pEntity) -> float
        {
            if (pEntity && pEntity->GetRawEntity())
            {
                if (const CMaterialComponent* pMat = pEntity->GetRawEntity()->GetMaterialComponent())
                {
                    return pMat->m_Metallic;
                }
            }
            return 0.0f;
        };
        g_RenderCallbacks.pfnSetRoughness = [](CScriptEntity* pEntity, float roughness)
        {
            if (pEntity && pEntity->GetRawEntity())
            {
                if (CMaterialComponent* pMat = pEntity->GetRawEntity()->GetMaterialComponent())
                {
                    pMat->m_Roughness = std::clamp(roughness, 0.04f, 1.0f);
                }
            }
        };
        g_RenderCallbacks.pfnGetRoughness = [](CScriptEntity* pEntity) -> float
        {
            if (pEntity && pEntity->GetRawEntity())
            {
                if (const CMaterialComponent* pMat = pEntity->GetRawEntity()->GetMaterialComponent())
                {
                    return pMat->m_Roughness;
                }
            }
            return 0.5f;
        };
        g_RenderCallbacks.pfnSetMaterialTexture = [](CScriptEntity* pEntity, const char* pTexturePath)
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            if (CMaterialComponent* pMat = pEntity->GetRawEntity()->GetMaterialComponent())
            {
                pMat->m_TextureName = pTexturePath ? pTexturePath : "";
                pMat->m_AlbedoTextureName = pMat->m_TextureName;
                pMat->m_TextureSource = pMat->m_TextureName.empty() ? TEXTURE_NONE : TEXTURE_EXTERNAL;
            }
        };
        g_RenderCallbacks.pfnGetMaterialTexture = [](CScriptEntity* pEntity) -> const char*
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return "";
            }
            if (const CMaterialComponent* pMat = pEntity->GetRawEntity()->GetMaterialComponent())
            {
                return pMat->m_TextureName.c_str();
            }
            return "";
        };
        g_RenderCallbacks.pfnSetMaterialUVScale = [](CScriptEntity* pEntity, Vec2 uvScale)
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            if (CMaterialComponent* pMat = pEntity->GetRawEntity()->GetMaterialComponent())
            {
                pMat->m_UvScale = uvScale;
            }
        };
        g_RenderCallbacks.pfnGetMaterialUVScale = [](CScriptEntity* pEntity) -> Vec2
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return { 1.0f, 1.0f };
            }
            if (const CMaterialComponent* pMat = pEntity->GetRawEntity()->GetMaterialComponent())
            {
                return pMat->m_UvScale;
            }
            return { 1.0f, 1.0f };
        };
        g_RenderCallbacks.pfnSetLightEnabled = [](CScriptEntity* pEntity, bool enabled)
        {
            if (pEntity)
            {
                pEntity->SetLightEnabled(enabled);
            }
        };
        g_RenderCallbacks.pfnIsLightEnabled = [](CScriptEntity* pEntity) -> bool
        {
            return pEntity ? pEntity->IsLightEnabled() : false;
        };
        g_RenderCallbacks.pfnSetLightColor = [](CScriptEntity* pEntity, Color color)
        {
            if (pEntity)
            {
                pEntity->SetLightColor(color);
            }
        };
        g_RenderCallbacks.pfnGetLightColor = [](CScriptEntity* pEntity) -> Color
        {
            return pEntity ? pEntity->GetLightColor() : WHITE;
        };
        g_RenderCallbacks.pfnSetLightIntensity = [](CScriptEntity* pEntity, float intensity)
        {
            if (pEntity)
            {
                pEntity->SetLightIntensity(intensity);
            }
        };
        g_RenderCallbacks.pfnGetLightIntensity = [](CScriptEntity* pEntity) -> float
        {
            return pEntity ? pEntity->GetLightIntensity() : 1.0f;
        };
        g_RenderCallbacks.pfnSetLightRange = [](CScriptEntity* pEntity, float range)
        {
            if (pEntity)
            {
                pEntity->SetLightRange(range);
            }
        };
        g_RenderCallbacks.pfnGetLightRange = [](CScriptEntity* pEntity) -> float
        {
            return pEntity ? pEntity->GetLightRange() : 10.0f;
        };
        g_RenderCallbacks.pfnSetLightSpotAngle = [](CScriptEntity* pEntity, float spotAngle)
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            if (CLightComponent* pLight = pEntity->GetRawEntity()->GetLightComponent())
            {
                pLight->m_Light.m_SpotAngle = spotAngle;
            }
        };
        g_RenderCallbacks.pfnGetLightSpotAngle = [](CScriptEntity* pEntity) -> float
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return 45.0f;
            }
            if (const CLightComponent* pLight = pEntity->GetRawEntity()->GetLightComponent())
            {
                return pLight->m_Light.m_SpotAngle;
            }
            return 45.0f;
        };
        g_RenderCallbacks.pfnSetLightType = [](CScriptEntity* pEntity, int lightType)
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            if (CLightComponent* pLight = pEntity->GetRawEntity()->GetLightComponent())
            {
                pLight->m_Light.m_Light.type = std::clamp(lightType, 0, 3);
            }
        };
        g_RenderCallbacks.pfnGetLightType = [](CScriptEntity* pEntity) -> int
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return 1;
            }
            if (const CLightComponent* pLight = pEntity->GetRawEntity()->GetLightComponent())
            {
                return pLight->m_Light.m_Light.type;
            }
            return 1;
        };

        g_DebugCallbacks.pfnLog = [](int level, const char* pMessage, const char* pFile, int line)
        {
            if (!pMessage)
            {
                return;
            }
            EScriptLogLevel logLevel = EScriptLogLevel::INFO;
            if (level == 1)
            {
                logLevel = EScriptLogLevel::WARNING;
            }
            else if (level >= 2)
            {
                logLevel = EScriptLogLevel::ERR;
            }
            CScriptEngine::Get().LogMessageAt(logLevel, pMessage, pFile, line);
        };

        g_DebugCallbacks.pfnDrawLine = [](Vec3 start, Vec3 end, Color color, float duration)
        {
            quark::SSceneDebugShape shape;
            shape.m_Shape = quark::ESceneDebugShape::LINE;
            shape.m_A = start;
            shape.m_B = end;
            shape.m_Color = color;
            shape.m_RemainingSeconds = duration;
            CScriptEngine::Get().AddDebugDrawShape(shape);
        };
        g_DebugCallbacks.pfnDrawRay = [](Vec3 origin, Vec3 direction, Color color, float duration)
        {
            quark::SSceneDebugShape shape;
            shape.m_Shape = quark::ESceneDebugShape::LINE;
            shape.m_A = origin;
            shape.m_B = origin + direction;
            shape.m_Color = color;
            shape.m_RemainingSeconds = duration;
            CScriptEngine::Get().AddDebugDrawShape(shape);
        };
        g_DebugCallbacks.pfnDrawWireBox = [](Vec3 center, Vec3 size, Color color, float duration)
        {
            quark::SSceneDebugShape shape;
            shape.m_Shape = quark::ESceneDebugShape::WIRE_BOX;
            shape.m_A = center;
            shape.m_B = size;
            shape.m_Color = color;
            shape.m_RemainingSeconds = duration;
            CScriptEngine::Get().AddDebugDrawShape(shape);
        };
        g_DebugCallbacks.pfnDrawWireSphere = [](Vec3 center, float radius, Color color, float duration)
        {
            quark::SSceneDebugShape shape;
            shape.m_Shape = quark::ESceneDebugShape::WIRE_SPHERE;
            shape.m_A = center;
            shape.m_Radius = std::max(0.01f, radius);
            shape.m_Color = color;
            shape.m_RemainingSeconds = duration;
            CScriptEngine::Get().AddDebugDrawShape(shape);
        };

        g_DebugCallbacks.pfnDrawText = [](Vec3 position, const char* pText, Color color, int fontSize, float duration)
        {
            quark::SSceneDebugText text;
            text.m_Position = position;
            text.m_Text = pText ? pText : "";
            text.m_Color = color;
            text.m_FontSize = fontSize;
            text.m_RemainingSeconds = duration;
            CScriptEngine::Get().AddDebugDrawText(text);
        };
        g_DebugCallbacks.pfnReportMisuse = [](const char* pFunction, const char* pProblem)
        {
            CScriptEngine::Get().WarnOnce(ShortFunctionName(pFunction) + ": " + (pProblem ? pProblem : "") +
                                          "; the call was ignored");
        };
        g_DebugCallbacks.pfnReportException = [](void (*pfnDescribe)(std::string&))
        {
            CScriptEngine& engine = CScriptEngine::Get();
            SScriptFailure failure;
            failure.m_vAddresses = CScriptCallGuard::GetThrowStack();
            pfnDescribe(failure.m_Message);
            engine.HandleScriptFailure(engine.GetCurrentScript(), failure);
        };

        g_SceneCallbacks.pfnGetEntityScript = [](CScriptEntity* pEntity) -> IScript*
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return nullptr;
            }
            CScriptComponent* pComp = pEntity->GetRawEntity()->GetScriptComponent();
            return pComp ? pComp->m_pInstance : nullptr;
        };

        g_SceneCallbacks.pfnGetWorldPosition = [](CScriptEntity* pEntity) -> Vec3
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene || !pEntity || !pEntity->GetRawEntity())
            {
                return Vec3{ 0.0f, 0.0f, 0.0f };
            }
            const int entityIdx = quark::IndexOfEntity(*pScene, *pEntity->GetRawEntity());
            if (entityIdx < 0)
            {
                CTransformComponent* pTr = pEntity->GetRawEntity()->GetTransformComponent();
                return pTr ? pTr->m_Position : Vec3{ 0.0f, 0.0f, 0.0f };
            }
            const Mat4 world = quark::ComposeWorld(*pScene, entityIdx);
            return Vec3{ world.m[12], world.m[13], world.m[14] };
        };

        g_SceneCallbacks.pfnSetParent = [](CScriptEntity* pEntity, CScriptEntity* pParent, bool keepWorldTransform)
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene || !pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            const int childIdx = quark::IndexOfEntity(*pScene, *pEntity->GetRawEntity());
            if (childIdx < 0)
            {
                return;
            }
            CEntity& childEntity = pScene->m_vEntities[static_cast<size_t>(childIdx)];
            const int newParentId = (pParent && pParent->GetRawEntity()) ? pParent->GetRawEntity()->m_Id : -1;
            if (newParentId == childEntity.m_Id)
            {
                return;
            }
            if (keepWorldTransform)
            {
                const Mat4 childWorld = quark::ComposeWorld(*pScene, childIdx);
                childEntity.m_ParentId = newParentId;
                const Mat4 parentWorld = quark::ParentWorld(*pScene, childEntity);
                if (CTransformComponent* pTr = childEntity.GetTransformComponent())
                {
                    quark::DecomposeLocal(parentWorld, childWorld, *pTr);
                    pTr->m_HasLocalMatrixOverride = false;
                }
            }
            else
            {
                childEntity.m_ParentId = newParentId;
            }
            pScene->BumpTransformRevision();
        };

        g_SceneCallbacks.pfnGetParent = [](CScriptEntity* pEntity) -> CScriptEntity*
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene || !pEntity || !pEntity->GetRawEntity())
            {
                return nullptr;
            }
            const int parentId = pEntity->GetRawEntity()->m_ParentId;
            if (parentId < 0)
            {
                return nullptr;
            }
            const int parentIdx = pScene->FindEntityIndexById(parentId);
            if (parentIdx < 0)
            {
                return nullptr;
            }
            return GetOrCreateScriptEntityWrapper(pScene->m_vEntities[static_cast<size_t>(parentIdx)]);
        };

        g_SceneCallbacks.pfnGetChildren = [](CScriptEntity* pEntity, CScriptEntity** ppOutChildren, int maxCount) -> int
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene || !pEntity || !pEntity->GetRawEntity())
            {
                return 0;
            }
            const int myId = pEntity->GetRawEntity()->m_Id;
            int count = 0;
            for (auto& candidate : pScene->m_vEntities)
            {
                if (candidate.m_ParentId == myId && !CScriptEngine::Get().IsEntityPendingDestroy(candidate.m_Id))
                {
                    if (ppOutChildren && count < maxCount)
                    {
                        ppOutChildren[count] = GetOrCreateScriptEntityWrapper(candidate);
                    }
                    ++count;
                }
            }
            return count;
        };

        g_SceneCallbacks.pfnSetEntityActive = [](CScriptEntity* pEntity, bool active)
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            SetEntityComponentsEnabled(pEntity->GetRawEntity(), active);
        };

        g_SceneCallbacks.pfnIsEntityActive = [](CScriptEntity* pEntity) -> bool
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return false;
            }
            CEntity* pRaw = pEntity->GetRawEntity();
            if (CMeshComponent* pMesh = pRaw->GetMeshComponent())
            {
                return pMesh->m_Enabled;
            }
            if (CScriptComponent* pSc = pRaw->GetScriptComponent())
            {
                return pSc->m_Enabled;
            }
            if (CLightComponent* pLight = pRaw->GetLightComponent())
            {
                return pLight->m_Enabled;
            }
            if (CTextComponent* pText = pRaw->GetTextComponent())
            {
                return pText->m_Enabled;
            }
            if (CPanelComponent* pPanel = pRaw->GetPanelComponent())
            {
                return pPanel->m_Enabled;
            }
            if (CCanvasComponent* pCanvas = pRaw->GetCanvasComponent())
            {
                return pCanvas->m_Enabled;
            }
            return true;
        };

        g_SceneCallbacks.pfnInvokeTimer = [](IScript* pOwner, float delay, float repeatInterval,
                                             void (*pfnInvoke)(void*), void (*pfnDestroy)(void*),
                                             void* pUserData) -> std::uint64_t
        {
            return CScriptEngine::Get().AddTimer(pOwner, delay, repeatInterval, pfnInvoke, pfnDestroy, pUserData);
        };
        g_SceneCallbacks.pfnCancelTimer = [](std::uint64_t timerId)
        {
            CScriptEngine::Get().CancelTimer(timerId);
        };
        g_SceneCallbacks.pfnCancelOwnerTimers = [](IScript* pOwner)
        {
            CScriptEngine::Get().CancelOwnerTimers(pOwner, false);
        };

        g_SceneCallbacks.pfnSubscribeEvent = [](const char* pEventName, void (*pfnInvoke)(const char*, void*),
                                                void (*pfnDestroy)(void*), void* pUserData) -> std::uint64_t
        {
            return CScriptEngine::Get().SubscribeEvent(pEventName, pfnInvoke, pfnDestroy, pUserData);
        };
        g_SceneCallbacks.pfnUnsubscribeEvent = [](std::uint64_t subscriptionId)
        {
            CScriptEngine::Get().UnsubscribeEvent(subscriptionId);
        };
        g_SceneCallbacks.pfnEmitEvent = [](const char* pEventName, const char* pPayload)
        {
            CScriptEngine::Get().EmitEvent(pEventName, pPayload);
        };
        g_SceneCallbacks.pfnLoadSceneAsync = [](const char* pScenePath, ESceneLoadMode mode) -> std::uint64_t
        {
            return pScenePath ? CScriptEngine::Get().RequestLoadSceneAsync(pScenePath, mode) : 0;
        };
        g_SceneCallbacks.pfnGetSceneLoadState = [](std::uint64_t operationId, float* pOutProgress) -> ESceneLoadState
        {
            float progress = 0.0f;
            const ESceneLoadState state = CScriptEngine::Get().GetSceneLoader().GetState(operationId, progress);
            if (pOutProgress)
            {
                *pOutProgress = progress;
            }
            return state;
        };
        g_SceneCallbacks.pfnSetSceneActivationAllowed = [](std::uint64_t operationId, bool allowed)
        {
            CScriptEngine::Get().GetSceneLoader().SetActivationAllowed(operationId, allowed);
        };
        g_SceneCallbacks.pfnLoadSceneAdditive = [](const char* pScenePath) -> bool
        {
            return pScenePath && CScriptEngine::Get().RequestLoadSceneAdditive(pScenePath);
        };
        g_SceneCallbacks.pfnUnloadScene = [](const char* pScenePath) -> bool
        {
            return pScenePath && CScriptEngine::Get().RequestUnloadScene(pScenePath);
        };
        g_SceneCallbacks.pfnGetLoadedScenePath = [](int index) -> const char*
        {
            return CScriptEngine::Get().GetLoadedScenePath(index);
        };
        g_SceneCallbacks.pfnEmitEventData = [](const char* pEventName, const void* pData)
        {
            CScriptEngine::Get().EmitEventData(pEventName, pData);
        };
        g_SceneCallbacks.pfnUnsubscribeEventName = [](const char* pEventName)
        {
            CScriptEngine::Get().UnsubscribeEventName(pEventName);
        };
        g_SceneCallbacks.pfnGetEventSubscriberCount = [](const char* pEventName) -> int
        {
            return CScriptEngine::Get().GetEventSubscriberCount(pEventName);
        };
        g_SceneCallbacks.pfnStartTween = [](const STweenDescription* pDescription) -> std::uint64_t
        {
            CScriptEngine& engine = CScriptEngine::Get();
            if (!pDescription)
            {
                return 0;
            }
            const std::uint64_t tweenId = engine.GetTweens().Start(engine.GetCurrentScript(), *pDescription);
            if (tweenId == 0)
            {
                engine.WarnOnce("A tween was not started: its entity is null or destroyed, or it has no steps");
            }
            return tweenId;
        };
        g_SceneCallbacks.pfnControlTween = [](std::uint64_t tweenId, ETweenAction action) -> bool
        {
            return CScriptEngine::Get().GetTweens().Control(tweenId, action);
        };
        g_SceneCallbacks.pfnKillEntityTweens = [](CScriptEntity* pEntity) -> int
        {
            return pEntity ? CScriptEngine::Get().GetTweens().KillEntity(pEntity->GetRawEntity()) : 0;
        };
        g_SceneCallbacks.pfnClearEvents = []()
        {
            CScriptEngine::Get().ClearEvents();
        };

        g_SceneCallbacks.pfnGetMainCamera = []() -> CScriptEntity*
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene)
            {
                return nullptr;
            }
            for (auto& entity : pScene->m_vEntities)
            {
                if (CCameraComponent* pCam = entity.GetCameraComponent())
                {
                    if (pCam->m_Enabled)
                    {
                        return GetOrCreateScriptEntityWrapper(entity);
                    }
                }
            }
            return nullptr;
        };

        g_SceneCallbacks.pfnScreenPointToRay = [](Vec2 screenPos) -> SRay
        {
            SRay ray{};
            SScriptCameraView view;
            if (!ResolveMainCameraView(view))
            {
                return ray;
            }
            const Vec2 ndc = ScreenToNdc(view, screenPos);
            const Vec3 offset =
                view.m_Right * (ndc.x * view.m_Aspect * view.m_HalfHeight) + view.m_Up * (ndc.y * view.m_HalfHeight);
            if (view.m_Orthographic)
            {
                ray.m_Origin = view.m_Position + offset;
                ray.m_Direction = view.m_Forward;
                return ray;
            }
            ray.m_Origin = view.m_Position;
            ray.m_Direction = (view.m_Forward + offset).normalized();
            return ray;
        };

        g_SceneCallbacks.pfnCameraWorldToScreenPoint = [](Vec3 worldPoint) -> Vec3
        {
            SScriptCameraView view;
            if (!ResolveMainCameraView(view))
            {
                return Vec3{ 0.0f, 0.0f, 0.0f };
            }
            const Vec3 relative = worldPoint - view.m_Position;
            const float depth = relative.dot(view.m_Forward);
            float extent = view.m_HalfHeight;
            if (!view.m_Orthographic)
            {
                const float safeDepth = std::fabs(depth) < 1e-6f ? (depth < 0.0f ? -1e-6f : 1e-6f) : depth;
                extent = view.m_HalfHeight * safeDepth;
            }
            const float ndcX = relative.dot(view.m_Right) / (extent * view.m_Aspect);
            const float ndcY = relative.dot(view.m_Up) / extent;
            return Vec3{ view.m_ViewportPos.x + (ndcX + 1.0f) * 0.5f * view.m_ViewportSize.x,
                         view.m_ViewportPos.y + (1.0f - ndcY) * 0.5f * view.m_ViewportSize.y, depth };
        };

        g_SceneCallbacks.pfnCameraScreenToWorldPoint = [](Vec3 screenPoint) -> Vec3
        {
            SScriptCameraView view;
            if (!ResolveMainCameraView(view))
            {
                return Vec3{ 0.0f, 0.0f, 0.0f };
            }
            const Vec2 ndc = ScreenToNdc(view, Vec2{ screenPoint.x, screenPoint.y });
            const float extent = view.m_Orthographic ? view.m_HalfHeight : view.m_HalfHeight * screenPoint.z;
            return view.m_Position + view.m_Forward * screenPoint.z + view.m_Right * (ndc.x * view.m_Aspect * extent) +
                view.m_Up * (ndc.y * extent);
        };

        g_SceneCallbacks.pfnSetCameraOrthographic = [](CScriptEntity* pCamera, bool orthographic)
        {
            if (CCameraComponent* pCam = GetScriptCameraComponent(pCamera))
            {
                pCam->m_Projection = orthographic ? ECameraProjection::ORTHOGRAPHIC : ECameraProjection::PERSPECTIVE;
            }
        };

        g_SceneCallbacks.pfnIsCameraOrthographic = [](CScriptEntity* pCamera) -> bool
        {
            const CCameraComponent* pCam = GetScriptCameraComponent(pCamera);
            return pCam && pCam->IsOrthographic();
        };

        g_SceneCallbacks.pfnSetCameraOrthographicSize = [](CScriptEntity* pCamera, float size)
        {
            if (CCameraComponent* pCam = GetScriptCameraComponent(pCamera))
            {
                pCam->m_OrthographicSize = std::max(size, 0.01f);
            }
        };

        g_SceneCallbacks.pfnGetCameraOrthographicSize = [](CScriptEntity* pCamera) -> float
        {
            const CCameraComponent* pCam = GetScriptCameraComponent(pCamera);
            return pCam ? pCam->m_OrthographicSize : 5.0f;
        };

        g_SceneCallbacks.pfnSetCameraBackgroundColor = [](CScriptEntity* pCamera, Color color)
        {
            if (CCameraComponent* pCam = GetScriptCameraComponent(pCamera))
            {
                pCam->m_BackgroundColor = color;
            }
        };

        g_SceneCallbacks.pfnGetCameraBackgroundColor = [](CScriptEntity* pCamera) -> Color
        {
            const CCameraComponent* pCam = GetScriptCameraComponent(pCamera);
            return pCam ? pCam->m_BackgroundColor : Color{ 0, 0, 0, 255 };
        };

        g_SceneCallbacks.pfnSetCameraSolidColor = [](CScriptEntity* pCamera, bool solidColor)
        {
            if (CCameraComponent* pCam = GetScriptCameraComponent(pCamera))
            {
                pCam->m_ClearFlags = solidColor ? ECameraClearFlags::SOLID_COLOR : ECameraClearFlags::SKYBOX;
            }
        };

        g_SceneCallbacks.pfnIsCameraSolidColor = [](CScriptEntity* pCamera) -> bool
        {
            const CCameraComponent* pCam = GetScriptCameraComponent(pCamera);
            return pCam && pCam->m_ClearFlags == ECameraClearFlags::SOLID_COLOR;
        };

        g_SceneCallbacks.pfnSetCameraPostProcess = [](CScriptEntity* pCamera, const SCameraPostProcess& settings)
        {
            if (CCameraComponent* pCam = GetScriptCameraComponent(pCamera))
            {
                pCam->m_PostProcess = ToEnginePostProcess(settings);
            }
        };

        g_SceneCallbacks.pfnGetCameraPostProcess = [](CScriptEntity* pCamera, SCameraPostProcess& settings)
        {
            if (const CCameraComponent* pCam = GetScriptCameraComponent(pCamera))
            {
                settings = ToScriptPostProcess(pCam->m_PostProcess);
            }
        };

        g_SceneCallbacks.pfnSetFog = [](const SFog& fog)
        {
            if (CScene* pScene = CScriptEngine::Get().GetActiveScene())
            {
                pScene->m_Fog = ToEngineFog(fog);
            }
        };

        g_SceneCallbacks.pfnGetFog = [](SFog& fog)
        {
            if (const CScene* pScene = CScriptEngine::Get().GetActiveScene())
            {
                fog = ToScriptFog(pScene->m_Fog);
            }
        };

        g_SceneCallbacks.pfnGetCameraFov = [](CScriptEntity* pCamera) -> float
        {
            if (pCamera && pCamera->GetRawEntity())
            {
                if (CCameraComponent* pCam = pCamera->GetRawEntity()->GetCameraComponent())
                {
                    return pCam->m_FieldOfView;
                }
            }
            return 60.0f;
        };

        g_SceneCallbacks.pfnSetCameraFov = [](CScriptEntity* pCamera, float fov)
        {
            if (pCamera && pCamera->GetRawEntity())
            {
                if (CCameraComponent* pCam = pCamera->GetRawEntity()->GetCameraComponent())
                {
                    pCam->m_FieldOfView = std::clamp(fov, 1.0f, 179.0f);
                }
            }
        };

        g_SceneCallbacks.pfnApplicationQuit = []()
        {
            CScriptEngine::Get().RequestApplicationQuit();
        };

        g_SceneCallbacks.pfnUiSetText = [](CScriptEntity* pEntity, const char* pText)
        {
            if (!pEntity || !pEntity->GetRawEntity() || !pText)
            {
                return;
            }
            CEntity* pRaw = pEntity->GetRawEntity();
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (pScene && pRaw->Get<CInputFieldComponent>())
            {
                quark::ui::CCanvasSystem::Get().SetInputText(*pScene, pScene->FindEntityIndexById(pRaw->m_Id), pText);
                return;
            }
            if (CTextComponent* pTextComp = pRaw->GetTextComponent())
            {
                pTextComp->m_Text = pText;
                pTextComp->m_LocalizationKey.clear();
            }
        };

        g_SceneCallbacks.pfnUiGetText = [](CScriptEntity* pEntity, char* pOutBuffer, int bufferSize) -> bool
        {
            if (!pEntity || !pEntity->GetRawEntity() || !pOutBuffer || bufferSize <= 0)
            {
                return false;
            }
            CEntity* pRaw = pEntity->GetRawEntity();
            if (const CInputFieldComponent* pField = pRaw->Get<CInputFieldComponent>())
            {
                std::snprintf(pOutBuffer, static_cast<size_t>(bufferSize), "%s", pField->m_Text.c_str());
                return true;
            }
            if (CTextComponent* pTextComp = pRaw->GetTextComponent())
            {
                std::snprintf(pOutBuffer, static_cast<size_t>(bufferSize), "%s", pTextComp->GetDisplayText().c_str());
                return true;
            }
            return false;
        };

        g_SceneCallbacks.pfnUiSetProgress = [](CScriptEntity* pEntity, float value)
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            CEntity* pRaw = pEntity->GetRawEntity();
            if (CProgressBarComponent* pProg = pRaw->GetProgressBarComponent())
            {
                pProg->m_Value = std::clamp(value, pProg->m_MinValue, pProg->m_MaxValue);
                return;
            }
            if (CSliderComponent* pSlider = pRaw->GetSliderComponent())
            {
                pSlider->m_Value = std::clamp(value, pSlider->m_MinValue, pSlider->m_MaxValue);
            }
        };

        g_SceneCallbacks.pfnUiGetProgress = [](CScriptEntity* pEntity) -> float
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return 0.0f;
            }
            CEntity* pRaw = pEntity->GetRawEntity();
            if (CProgressBarComponent* pProg = pRaw->GetProgressBarComponent())
            {
                return pProg->m_Value;
            }
            if (CSliderComponent* pSlider = pRaw->GetSliderComponent())
            {
                return pSlider->m_Value;
            }
            return 0.0f;
        };

        g_SceneCallbacks.pfnUiSetSliderValue = [](CScriptEntity* pEntity, float value)
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            if (CSliderComponent* pSlider = pEntity->GetRawEntity()->GetSliderComponent())
            {
                pSlider->m_Value = std::clamp(value, pSlider->m_MinValue, pSlider->m_MaxValue);
            }
        };

        g_SceneCallbacks.pfnUiGetSliderValue = [](CScriptEntity* pEntity) -> float
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return 0.0f;
            }
            if (CSliderComponent* pSlider = pEntity->GetRawEntity()->GetSliderComponent())
            {
                return pSlider->m_Value;
            }
            return 0.0f;
        };

        g_SceneCallbacks.pfnUiSetToggleValue = [](CScriptEntity* pEntity, bool checked)
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            if (CToggleComponent* pToggle = pEntity->GetRawEntity()->GetToggleComponent())
            {
                pToggle->m_IsOn = checked;
            }
        };

        g_SceneCallbacks.pfnUiGetToggleValue = [](CScriptEntity* pEntity) -> bool
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return false;
            }
            if (CToggleComponent* pToggle = pEntity->GetRawEntity()->GetToggleComponent())
            {
                return pToggle->m_IsOn;
            }
            return false;
        };

        g_SceneCallbacks.pfnUiSetVisible = [](CScriptEntity* pEntity, bool visible)
        {
            if (g_SceneCallbacks.pfnSetEntityActive)
            {
                g_SceneCallbacks.pfnSetEntityActive(pEntity, visible);
            }
        };

        g_SceneCallbacks.pfnUiIsVisible = [](CScriptEntity* pEntity) -> bool
        {
            return g_SceneCallbacks.pfnIsEntityActive ? g_SceneCallbacks.pfnIsEntityActive(pEntity) : false;
        };

        g_SceneCallbacks.pfnUiSetColor = [](CScriptEntity* pEntity, Color color)
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            CEntity* pRaw = pEntity->GetRawEntity();
            if (CTextComponent* pText = pRaw->GetTextComponent())
            {
                pText->m_Color = color;
            }
            if (CImageComponent* pImg = pRaw->GetImageComponent())
            {
                pImg->m_Color = color;
            }
            if (CPanelComponent* pPanel = pRaw->GetPanelComponent())
            {
                pPanel->m_BackgroundColor = color;
            }
            if (CProgressBarComponent* pProg = pRaw->GetProgressBarComponent())
            {
                pProg->m_FillColor = color;
            }
        };

        g_SceneCallbacks.pfnUiSetAlpha = [](CScriptEntity* pEntity, float alpha)
        {
            if (CCanvasGroupComponent* pGroup = AcquireCanvasGroup(pEntity))
            {
                pGroup->m_Alpha = std::isfinite(alpha) ? std::clamp(alpha, 0.0f, 1.0f) : 1.0f;
            }
        };

        g_SceneCallbacks.pfnUiGetAlpha = [](CScriptEntity* pEntity) -> float
        {
            const CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            const CCanvasGroupComponent* pGroup = pRaw ? pRaw->GetCanvasGroupComponent() : nullptr;
            return pGroup ? pGroup->m_Alpha : 1.0f;
        };

        g_SceneCallbacks.pfnUiSetInteractable = [](CScriptEntity* pEntity, bool interactable)
        {
            if (CCanvasGroupComponent* pGroup = AcquireCanvasGroup(pEntity))
            {
                pGroup->m_Interactable = interactable;
            }
        };

        g_SceneCallbacks.pfnUiIsInteractable = [](CScriptEntity* pEntity) -> bool
        {
            const CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            const CCanvasGroupComponent* pGroup = pRaw ? pRaw->GetCanvasGroupComponent() : nullptr;
            return pGroup ? pGroup->m_Interactable : true;
        };

        g_SceneCallbacks.pfnUiSetBlocksRaycasts = [](CScriptEntity* pEntity, bool blocks)
        {
            if (CCanvasGroupComponent* pGroup = AcquireCanvasGroup(pEntity))
            {
                pGroup->m_BlocksRaycasts = blocks;
            }
        };

        g_SceneCallbacks.pfnUiSetAnchoredPosition = [](CScriptEntity* pEntity, Vec2 position)
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            CUiRectTransformComponent* pRect = pRaw ? pRaw->GetRectTransformComponent() : nullptr;
            if (pRect && std::isfinite(position.x) && std::isfinite(position.y))
            {
                pRect->SetAnchoredPosition(position);
            }
        };

        g_SceneCallbacks.pfnUiGetAnchoredPosition = [](CScriptEntity* pEntity) -> Vec2
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            const CUiRectTransformComponent* pRect = pRaw ? pRaw->GetRectTransformComponent() : nullptr;
            return pRect ? pRect->m_AnchoredPosition : Vec2{ 0.0f, 0.0f };
        };

        g_SceneCallbacks.pfnUiGetPreferredSize = [](CScriptEntity* pEntity) -> Vec2
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            const CTextComponent* pText = pRaw ? pRaw->GetTextComponent() : nullptr;
            if (!pText || pText->GetDisplayText().empty())
            {
                return Vec2{ 0.0f, 0.0f };
            }
            return quark::ui::CCanvasSystem::Get().MeasureTextComponent(*pText, 0.0f);
        };

        g_SceneCallbacks.pfnUiSetSelected = [](CScriptEntity* pEntity)
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene)
            {
                return;
            }
            const CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            const int entityIndex = pRaw ? pScene->FindEntityIndexById(pRaw->m_Id) : -1;
            quark::ui::CCanvasSystem& canvasSystem = quark::ui::CCanvasSystem::Get();
            canvasSystem.SetSelected(*pScene, entityIndex);
            canvasSystem.ScrollIntoView(*pScene, canvasSystem.GetSelectedIndex(),
                                        CScriptEngine::Get().GetActiveViewportSize());
        };

        g_SceneCallbacks.pfnUiGetSelected = []() -> CScriptEntity*
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            const int entityIndex = quark::ui::CCanvasSystem::Get().GetSelectedIndex();
            if (!pScene || entityIndex < 0 || entityIndex >= static_cast<int>(pScene->m_vEntities.size()))
            {
                return nullptr;
            }
            return GetOrCreateScriptEntityWrapper(pScene->m_vEntities[entityIndex]);
        };

        g_SceneCallbacks.pfnUiSetLocalizedText =
            [](CScriptEntity* pEntity, const char* pKey, const char* const* apArguments, int argumentCount)
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            CTextComponent* pText = pRaw ? pRaw->GetTextComponent() : nullptr;
            if (!pText || !pKey)
            {
                return;
            }
            if (!quark::CLocalization::Get().HasKey(pKey))
            {
                TraceLog(LogLevel::Warn, "UI", TextFormat("The localization table has no key '%s'", pKey));
            }
            pText->m_LocalizationKey = pKey;
            pText->m_vLocalizationArguments = ReadArguments(apArguments, argumentCount);
        };

        g_SceneCallbacks.pfnLocalizationSetLanguage = [](const char* pLanguage) -> bool
        {
            return pLanguage && quark::CLocalization::Get().SetLanguage(pLanguage);
        };

        g_SceneCallbacks.pfnLocalizationGetLanguage = [](char* pOutBuffer, int bufferSize) -> int
        {
            return CopyToBuffer(quark::CLocalization::Get().GetLanguage(), pOutBuffer, bufferSize);
        };

        g_SceneCallbacks.pfnLocalizationGetLanguageCount = []() -> int
        {
            return static_cast<int>(quark::CLocalization::Get().GetLanguages().size());
        };

        g_SceneCallbacks.pfnLocalizationGetLanguageAt = [](int index, bool nativeName, char* pOutBuffer,
                                                           int bufferSize) -> int
        {
            const std::vector<std::string>& vLanguages = quark::CLocalization::Get().GetLanguages();
            if (index < 0 || index >= static_cast<int>(vLanguages.size()))
            {
                return 0;
            }
            const std::string code = vLanguages[static_cast<size_t>(index)];
            const std::string name = nativeName ? quark::CLocalization::GetLanguageName(code) : "";
            return CopyToBuffer(name.empty() ? code : name, pOutBuffer, bufferSize);
        };

        g_SceneCallbacks.pfnLocalizationHasKey = [](const char* pKey) -> bool
        {
            return pKey && quark::CLocalization::Get().HasKey(pKey);
        };

        g_SceneCallbacks.pfnLocalizationGetText = [](const char* pKey, const char* const* apArguments,
                                                     int argumentCount, char* pOutBuffer, int bufferSize) -> int
        {
            const std::string key = pKey ? pKey : "";
            const std::string* pText = quark::CLocalization::Get().Find(key);
            return CopyToBuffer(
                quark::CLocalization::Format(pText ? *pText : key, ReadArguments(apArguments, argumentCount)),
                pOutBuffer, bufferSize);
        };

        g_SceneCallbacks.pfnUiAddClickListener = [](CScriptEntity* pEntity, void (*pfnInvoke)(void*),
                                                    void (*pfnDestroy)(void*), void* pUserData) -> std::uint64_t
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            const int entityId = pRaw && pRaw->GetButtonComponent() ? pRaw->m_Id : -1;
            return CScriptEngine::Get().AddUiClickListener(entityId, pfnInvoke, pfnDestroy, pUserData);
        };

        g_SceneCallbacks.pfnUiRemoveClickListener = [](std::uint64_t listenerId)
        {
            CScriptEngine::Get().RemoveUiClickListener(listenerId);
        };

        g_SceneCallbacks.pfnConsoleRegisterCommand = [](const char* pName, const char* pHelp,
                                                        void (*pfnInvoke)(const char* const*, int, void*),
                                                        void (*pfnDestroy)(void*), void* pUserData) -> bool
        {
            std::shared_ptr<void> pData(pUserData,
                                        [pfnDestroy](void* pValue)
                                        {
                                            if (pfnDestroy && pValue)
                                            {
                                                pfnDestroy(pValue);
                                            }
                                        });
            if (!pName || !pfnInvoke)
            {
                return false;
            }
            IScript* pOwner = CScriptEngine::Get().GetCurrentScript();
            const std::string commandName = pName;
            quark::FConsoleHandler handler = [pfnInvoke, pData, pOwner, commandName](const quark::TConsoleArgs& vArgs)
            {
                std::vector<const char*> vRawArgs;
                vRawArgs.reserve(vArgs.size());
                for (const std::string& arg : vArgs)
                {
                    vRawArgs.push_back(arg.c_str());
                }
                CScriptCallGuard::Run(pOwner, "Console command",
                                      [&]()
                                      {
                                          pfnInvoke(vRawArgs.data(), static_cast<int>(vRawArgs.size()), pData.get());
                                      });
            };
            return quark::CConsoleCommands::Get().RegisterCommand(pName, pHelp ? pHelp : "", std::move(handler), pOwner,
                                                                  true);
        };

        g_SceneCallbacks.pfnConsoleUnregisterCommand = [](const char* pName)
        {
            if (pName)
            {
                quark::CConsoleCommands::Get().UnregisterCommand(pName);
            }
        };

        g_SceneCallbacks.pfnConsoleExecute = [](const char* pCommandLine) -> bool
        {
            return pCommandLine && quark::CConsoleCommands::Get().Execute(pCommandLine);
        };

        g_SceneCallbacks.pfnConsolePrint = [](const char* pText)
        {
            if (pText)
            {
                quark::CConsoleCommands::Get().Print(pText);
            }
        };

        g_SceneCallbacks.pfnConsoleRegisterVariable = [](const char* pName, const char* pDefaultValue,
                                                         const char* pHelp) -> bool
        {
            return pName &&
                quark::CConsoleCommands::Get().RegisterVariable(pName, pDefaultValue ? pDefaultValue : "",
                                                                pHelp ? pHelp : "", true);
        };

        g_SceneCallbacks.pfnConsoleSetVariable = [](const char* pName, const char* pValue) -> bool
        {
            return pName && quark::CConsoleCommands::Get().SetVariable(pName, pValue ? pValue : "");
        };

        g_SceneCallbacks.pfnConsoleGetVariable = [](const char* pName) -> const char*
        {
            const quark::SConsoleVariable* pVariable =
                pName ? quark::CConsoleCommands::Get().FindVariable(pName) : nullptr;
            return pVariable ? pVariable->m_Value.c_str() : nullptr;
        };

        g_SceneCallbacks.pfnConsoleIsOpen = []() -> bool
        {
            return quark::CConsoleCommands::Get().IsOpen();
        };

        g_SceneCallbacks.pfnUiSetSizeDelta = [](CScriptEntity* pEntity, Vec2 sizeDelta)
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            if (CUiRectTransformComponent* pRect = pRaw ? pRaw->GetRectTransformComponent() : nullptr)
            {
                pRect->m_Size = sizeDelta;
            }
        };

        g_SceneCallbacks.pfnUiGetSizeDelta = [](CScriptEntity* pEntity) -> Vec2
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            const CUiRectTransformComponent* pRect = pRaw ? pRaw->GetRectTransformComponent() : nullptr;
            return pRect ? pRect->m_Size : Vec2{ 0.0f, 0.0f };
        };

        g_SceneCallbacks.pfnUiSetImage = [](CScriptEntity* pEntity, const char* pSprite)
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            CImageComponent* pImage = pRaw ? pRaw->GetImageComponent() : nullptr;
            if (!pImage)
            {
                return;
            }
            std::string sprite = pSprite ? pSprite : "";
            const std::string& projectPath = CScriptEngine::Get().GetActiveProjectPath();
            if (!sprite.empty() && !projectPath.empty() && fs::path(sprite).is_relative())
            {
                std::error_code error;
                const fs::path projectFile = fs::path(projectPath) / fs::path(sprite);
                if (fs::is_regular_file(projectFile, error))
                {
                    sprite = projectFile.lexically_normal().generic_string();
                }
            }
            pImage->m_SourceTexture = sprite;
        };

        g_SceneCallbacks.pfnUiGetImage = [](CScriptEntity* pEntity) -> const char*
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            const CImageComponent* pImage = pRaw ? pRaw->GetImageComponent() : nullptr;
            return pImage ? pImage->m_SourceTexture.c_str() : nullptr;
        };

        g_SceneCallbacks.pfnUiSetFontSize = [](CScriptEntity* pEntity, float fontSize)
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            if (CTextComponent* pText = pRaw ? pRaw->GetTextComponent() : nullptr)
            {
                pText->m_FontSize = std::max(1.0f, fontSize);
            }
        };

        g_SceneCallbacks.pfnUiGetFontSize = [](CScriptEntity* pEntity) -> float
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            const CTextComponent* pText = pRaw ? pRaw->GetTextComponent() : nullptr;
            return pText ? pText->m_FontSize : 0.0f;
        };

        g_SceneCallbacks.pfnUiSetScrollPosition = [](CScriptEntity* pEntity, Vec2 normalizedPosition)
        {
            CScriptEngine& engine = CScriptEngine::Get();
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            CScene* pScene = engine.GetActiveScene();
            if (!pRaw || !pScene || !pRaw->GetScrollViewComponent())
            {
                return;
            }
            const int entityIndex = pScene->FindEntityIndexById(pRaw->m_Id);
            quark::ui::CCanvasSystem::Get().SetScrollPosition(*pScene, entityIndex, normalizedPosition,
                                                              engine.GetActiveViewportSize());
        };

        g_SceneCallbacks.pfnUiGetScrollPosition = [](CScriptEntity* pEntity) -> Vec2
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            const CScrollViewComponent* pScroll = pRaw ? pRaw->GetScrollViewComponent() : nullptr;
            return pScroll ? pScroll->m_NormalizedPosition : Vec2{ 0.0f, 1.0f };
        };

        g_SceneCallbacks.pfnUiSetDropdownValue = [](CScriptEntity* pEntity, int index)
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (pRaw && pScene)
            {
                quark::ui::CCanvasSystem::Get().SetDropdownValue(*pScene, pScene->FindEntityIndexById(pRaw->m_Id),
                                                                 index);
            }
        };

        g_SceneCallbacks.pfnUiGetDropdownValue = [](CScriptEntity* pEntity) -> int
        {
            const CDropdownComponent* pDropdown = FindScriptComponent<CDropdownComponent>(pEntity);
            return pDropdown && !pDropdown->m_vOptions.empty() ? pDropdown->ClampValue(pDropdown->m_Value) : -1;
        };

        g_SceneCallbacks.pfnUiSetDropdownOptions =
            [](CScriptEntity* pEntity, const char* const* apOptions, int optionCount)
        {
            CDropdownComponent* pDropdown = FindScriptComponent<CDropdownComponent>(pEntity);
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pDropdown || !pScene)
            {
                return;
            }
            if (pDropdown->m_IsOpen)
            {
                quark::ui::CCanvasSystem::Get().CloseDropdown(*pScene);
            }
            pDropdown->m_vOptions.clear();
            for (const std::string& option : ReadArguments(apOptions, optionCount))
            {
                pDropdown->m_vOptions.push_back({ option, "" });
            }
            pDropdown->m_Value = pDropdown->ClampValue(pDropdown->m_Value);
        };

        g_SceneCallbacks.pfnUiGetDropdownOptionCount = [](CScriptEntity* pEntity) -> int
        {
            const CDropdownComponent* pDropdown = FindScriptComponent<CDropdownComponent>(pEntity);
            return pDropdown ? static_cast<int>(pDropdown->m_vOptions.size()) : 0;
        };

        g_SceneCallbacks.pfnUiGetDropdownOption = [](CScriptEntity* pEntity, int index, char* pOutBuffer,
                                                     int bufferSize) -> int
        {
            const CDropdownComponent* pDropdown = FindScriptComponent<CDropdownComponent>(pEntity);
            const bool valid = pDropdown && index >= 0 && index < static_cast<int>(pDropdown->m_vOptions.size());
            return CopyToBuffer(valid ? pDropdown->m_vOptions[static_cast<size_t>(index)].m_Text : std::string(),
                                pOutBuffer, bufferSize);
        };

        g_SceneCallbacks.pfnUiSetInputFieldActive = [](CScriptEntity* pEntity, bool active)
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pRaw || !pScene)
            {
                return;
            }
            const int entityIndex = pScene->FindEntityIndexById(pRaw->m_Id);
            if (active)
            {
                quark::ui::CCanvasSystem::Get().ActivateInputField(*pScene, entityIndex);
                return;
            }
            quark::ui::CCanvasSystem::Get().DeactivateInputField(*pScene, entityIndex);
        };

        g_SceneCallbacks.pfnUiIsInputFieldFocused = [](CScriptEntity* pEntity) -> bool
        {
            const CInputFieldComponent* pField = FindScriptComponent<CInputFieldComponent>(pEntity);
            return pField && pField->m_IsFocused;
        };

        g_SceneCallbacks.pfnScreenGetSize = []() -> Vec2
        {
            return CScriptEngine::Get().GetActiveViewportSize();
        };

        g_SceneCallbacks.pfnScreenSetFullscreen = [](bool fullscreen)
        {
            CScriptEngine::Get().SetFullscreen(fullscreen);
        };

        g_SceneCallbacks.pfnScreenIsFullscreen = []() -> bool
        {
            return CScriptEngine::Get().IsFullscreen();
        };
        g_SceneCallbacks.pfnScreenSetResolution = [](int width, int height)
        {
            CScriptEngine::Get().SetResolution(width, height);
        };
        g_SceneCallbacks.pfnScreenSetWindowMode = [](EWindowMode mode)
        {
            CScriptEngine::Get().SetWindowMode(mode);
        };
        g_SceneCallbacks.pfnScreenGetWindowMode = []() -> EWindowMode
        {
            return CScriptEngine::Get().GetWindowMode();
        };
        g_SceneCallbacks.pfnScreenGetDisplay = []() -> Vec3
        {
            return CScriptEngine::Get().GetDisplayInfo();
        };
        g_InputCallbacks.pfnSetCursorShape = [](ECursorShape shape)
        {
            CScriptEngine::Get().SetCursorShape(shape);
        };

        g_SceneCallbacks.pfnApplicationIsEditor = []() -> bool
        {
            return !CScriptEngine::Get().IsStandaloneRuntime();
        };

        g_SceneCallbacks.pfnApplicationSetTargetFrameRate = [](int framesPerSecond)
        {
            CScriptEngine::Get().SetTargetFrameRate(framesPerSecond);
        };

        g_SceneCallbacks.pfnApplicationGetTargetFrameRate = []() -> int
        {
            return CScriptEngine::Get().GetTargetFrameRate();
        };

        g_SceneCallbacks.pfnApplicationSetVSync = [](bool enabled)
        {
            CScriptEngine::Get().SetVSyncEnabled(enabled);
        };

        g_SceneCallbacks.pfnApplicationIsVSyncEnabled = []() -> bool
        {
            return CScriptEngine::Get().IsVSyncEnabled();
        };

        g_SceneCallbacks.pfnApplicationGetPersistentDataPath = [](char* pOutBuffer, int bufferSize) -> int
        {
            const std::string path = CScriptEngine::Get().GetPersistentDataPath();
            if (pOutBuffer && bufferSize > 0)
            {
                std::snprintf(pOutBuffer, static_cast<size_t>(bufferSize), "%s", path.c_str());
            }
            return static_cast<int>(path.size());
        };

        g_SceneCallbacks.pfnPrefsSetInt = [](const char* pKey, int value)
        {
            if (pKey)
            {
                CScriptEngine::Get().GetPlayerPrefs().SetInt(pKey, value);
            }
        };

        g_SceneCallbacks.pfnPrefsGetInt = [](const char* pKey, int defaultValue) -> int
        {
            return pKey ? CScriptEngine::Get().GetPlayerPrefs().GetInt(pKey, defaultValue) : defaultValue;
        };

        g_SceneCallbacks.pfnPrefsSetFloat = [](const char* pKey, float value)
        {
            if (pKey)
            {
                CScriptEngine::Get().GetPlayerPrefs().SetFloat(pKey, value);
            }
        };

        g_SceneCallbacks.pfnPrefsGetFloat = [](const char* pKey, float defaultValue) -> float
        {
            return pKey ? CScriptEngine::Get().GetPlayerPrefs().GetFloat(pKey, defaultValue) : defaultValue;
        };

        g_SceneCallbacks.pfnPrefsSetString = [](const char* pKey, const char* pValue)
        {
            if (pKey)
            {
                CScriptEngine::Get().GetPlayerPrefs().SetString(pKey, pValue ? pValue : "");
            }
        };

        g_SceneCallbacks.pfnPrefsGetString = [](const char* pKey, const char* pDefaultValue, char* pOutBuffer,
                                                int bufferSize) -> int
        {
            const std::string defaultValue = pDefaultValue ? pDefaultValue : "";
            const std::string value =
                pKey ? CScriptEngine::Get().GetPlayerPrefs().GetString(pKey, defaultValue) : defaultValue;
            if (pOutBuffer && bufferSize > 0)
            {
                std::snprintf(pOutBuffer, static_cast<size_t>(bufferSize), "%s", value.c_str());
            }
            return static_cast<int>(value.size());
        };

        g_SceneCallbacks.pfnPrefsHasKey = [](const char* pKey) -> bool
        {
            return pKey && CScriptEngine::Get().GetPlayerPrefs().HasKey(pKey);
        };

        g_SceneCallbacks.pfnPrefsDeleteKey = [](const char* pKey)
        {
            if (pKey)
            {
                CScriptEngine::Get().GetPlayerPrefs().DeleteKey(pKey);
            }
        };

        g_SceneCallbacks.pfnPrefsDeleteAll = []()
        {
            CScriptEngine::Get().GetPlayerPrefs().DeleteAll();
        };

        g_SceneCallbacks.pfnPrefsSave = []() -> bool
        {
            return CScriptEngine::Get().GetPlayerPrefs().Save();
        };

        g_SceneCallbacks.pfnCoroutineTimer = [](IScript* pOwner, float delay, bool unscaled, void (*pfnInvoke)(void*),
                                                void (*pfnDestroy)(void*), void* pUserData) -> std::uint64_t
        {
            return CScriptEngine::Get().AddCoroutineTimer(pOwner, delay, unscaled, pfnInvoke, pfnDestroy, pUserData);
        };

        g_SceneCallbacks.pfnStopOwnerCoroutines = [](IScript* pOwner)
        {
            CScriptEngine::Get().StopOwnerCoroutines(pOwner);
        };

        g_SceneCallbacks.pfnGetCoroutineEpoch = [](IScript* pOwner) -> std::uint64_t
        {
            return CScriptEngine::Get().GetCoroutineEpoch(pOwner);
        };

        g_SceneCallbacks.pfnApplicationGetDataPath = [](char* pOutBuffer, int bufferSize) -> int
        {
            const std::string root = CScriptEngine::Get().GetActiveProjectPath();
            const std::string path =
                root.empty() ? std::string() : (fs::path(root) / "resources").lexically_normal().generic_string();
            if (pOutBuffer && bufferSize > 0)
            {
                std::snprintf(pOutBuffer, static_cast<size_t>(bufferSize), "%s", path.c_str());
            }
            return static_cast<int>(path.size());
        };

        g_SceneCallbacks.pfnApplicationGetSystemLanguage = [](char* pOutBuffer, int bufferSize) -> int
        {
            return CopyToBuffer(quark::CLocalization::GetSystemLanguage().substr(0, 2), pOutBuffer, bufferSize);
        };

        g_SceneCallbacks.pfnParticlePlay = [](CScriptEntity* pEntity, bool withChildren)
        {
            ForEachParticleSystem(pEntity, withChildren,
                                  [](CParticleSystemComponent& particles, quark::CParticleEmitter& emitter)
                                  {
                                      emitter.Play(particles.m_Settings);
                                  });
        };

        g_SceneCallbacks.pfnParticleStop = [](CScriptEntity* pEntity, bool withChildren, bool clear)
        {
            ForEachParticleSystem(pEntity, withChildren,
                                  [clear](CParticleSystemComponent&, quark::CParticleEmitter& emitter)
                                  {
                                      emitter.Stop(clear);
                                  });
        };

        g_SceneCallbacks.pfnParticlePause = [](CScriptEntity* pEntity, bool withChildren)
        {
            ForEachParticleSystem(pEntity, withChildren,
                                  [](CParticleSystemComponent&, quark::CParticleEmitter& emitter)
                                  {
                                      emitter.Pause();
                                  });
        };

        g_SceneCallbacks.pfnParticleClear = [](CScriptEntity* pEntity, bool withChildren)
        {
            ForEachParticleSystem(pEntity, withChildren,
                                  [](CParticleSystemComponent&, quark::CParticleEmitter& emitter)
                                  {
                                      emitter.Clear();
                                  });
        };

        g_SceneCallbacks.pfnParticleEmit = [](CScriptEntity* pEntity, int count)
        {
            const CScene* pScene = CScriptEngine::Get().GetActiveScene();
            quark::CParticleEmitter* pEmitter = FindParticleEmitter(pEntity);
            if (pScene && pEmitter)
            {
                pEmitter->Emit(FindParticleSystem(pEntity)->m_Settings,
                               quark::ComposeWorld(*pScene, *pEntity->GetRawEntity()), count);
            }
        };

        g_SceneCallbacks.pfnParticleGetState = [](CScriptEntity* pEntity) -> int
        {
            const quark::CParticleEmitter* pEmitter = FindParticleEmitter(pEntity);
            if (!pEmitter)
            {
                return 0;
            }
            return (pEmitter->IsPlaying() ? quark::script::PARTICLE_STATE_PLAYING : 0) |
                (pEmitter->IsPaused() ? quark::script::PARTICLE_STATE_PAUSED : 0) |
                (pEmitter->IsEmitting() ? quark::script::PARTICLE_STATE_EMITTING : 0) |
                (pEmitter->IsAlive() ? quark::script::PARTICLE_STATE_ALIVE : 0);
        };

        g_SceneCallbacks.pfnParticleGetCount = [](CScriptEntity* pEntity) -> int
        {
            const quark::CParticleEmitter* pEmitter = FindParticleEmitter(pEntity);
            return pEmitter ? static_cast<int>(pEmitter->GetParticles().size()) : 0;
        };

        g_SceneCallbacks.pfnParticleGetTime = [](CScriptEntity* pEntity) -> float
        {
            const quark::CParticleEmitter* pEmitter = FindParticleEmitter(pEntity);
            return pEmitter ? pEmitter->GetTime() : 0.0f;
        };

        g_SceneCallbacks.pfnParticleSetProperty = [](CScriptEntity* pEntity, int property, float value)
        {
            if (CParticleSystemComponent* pParticles = FindParticleSystem(pEntity); pParticles && std::isfinite(value))
            {
                SetParticleProperty(pParticles->m_Settings,
                                    static_cast<quark::script::EParticleSystemProperty>(property), value);
            }
        };

        g_SceneCallbacks.pfnParticleGetProperty = [](CScriptEntity* pEntity, int property) -> float
        {
            const CParticleSystemComponent* pParticles = FindParticleSystem(pEntity);
            return pParticles ? GetParticleProperty(pParticles->m_Settings,
                                                    static_cast<quark::script::EParticleSystemProperty>(property))
                              : 0.0f;
        };

        g_SceneCallbacks.pfnParticleSetStartColor = [](CScriptEntity* pEntity, Color color)
        {
            if (CParticleSystemComponent* pParticles = FindParticleSystem(pEntity))
            {
                pParticles->m_Settings.m_Main.m_StartColor = { color, color, false };
            }
        };

        g_SceneCallbacks.pfnParticleGetStartColor = [](CScriptEntity* pEntity) -> Color
        {
            const CParticleSystemComponent* pParticles = FindParticleSystem(pEntity);
            return pParticles ? pParticles->m_Settings.m_Main.m_StartColor.m_Min : WHITE;
        };

        g_SceneCallbacks.pfnParticleSetTexture = [](CScriptEntity* pEntity, const char* pTexture)
        {
            if (CParticleSystemComponent* pParticles = FindParticleSystem(pEntity); pParticles && pTexture)
            {
                pParticles->m_Settings.m_Renderer.m_Texture = pTexture;
            }
        };

        g_SceneCallbacks.pfnParticleSetCurve =
            [](CScriptEntity* pEntity, int curve, const SParticleCurveKey* pKeys, int count, bool smooth)
        {
            CParticleSystemComponent* pParticles = FindParticleSystem(pEntity);
            if (!pParticles || count < 0 || (count > 0 && !pKeys))
            {
                return;
            }
            quark::SParticleSettings& settings = pParticles->m_Settings;
            const quark::SParticleCurve engineCurve = ToEngineCurve(pKeys, count, smooth);
            switch (static_cast<EParticleSystemCurve>(curve))
            {
                case EParticleSystemCurve::SIZE_OVER_LIFETIME:
                    settings.m_SizeOverLifetime.m_Enabled = count > 0;
                    settings.m_SizeOverLifetime.m_Curve = engineCurve;
                    break;
                case EParticleSystemCurve::SPEED_OVER_LIFETIME:
                    settings.m_Velocity.m_Enabled = settings.m_Velocity.m_Enabled || count > 0;
                    settings.m_Velocity.m_SpeedModifier = engineCurve;
                    break;
            }
            quark::particles::Sanitize(settings);
        };

        g_SceneCallbacks.pfnParticleSetGradient = [](CScriptEntity* pEntity, const SParticleColorKey* pKeys, int count)
        {
            CParticleSystemComponent* pParticles = FindParticleSystem(pEntity);
            if (!pParticles || count < 0 || (count > 0 && !pKeys))
            {
                return;
            }
            quark::SParticleColorModule& color = pParticles->m_Settings.m_ColorOverLifetime;
            color.m_Enabled = count > 0;
            color.m_vKeys.clear();
            for (int i = 0; i < count; ++i)
            {
                color.m_vKeys.push_back({ pKeys[i].m_Time, pKeys[i].m_Color });
            }
            quark::particles::Sanitize(pParticles->m_Settings);
        };

        g_SceneCallbacks.pfnSpriteSetImage = [](CScriptEntity* pEntity, const char* pSprite, int spriteIndex)
        {
            CSpriteRendererComponent* pRenderer = FindScriptComponent<CSpriteRendererComponent>(pEntity);
            if (pRenderer && pSprite)
            {
                pRenderer->m_Sprite = pSprite;
                pRenderer->m_SpriteIndex = std::max(0, spriteIndex);
            }
        };

        g_SceneCallbacks.pfnSpriteGetImage = [](CScriptEntity* pEntity) -> const char*
        {
            const CSpriteRendererComponent* pRenderer = FindScriptComponent<CSpriteRendererComponent>(pEntity);
            return pRenderer ? pRenderer->m_Sprite.c_str() : "";
        };

        g_SceneCallbacks.pfnSpriteSetProperty = [](CScriptEntity* pEntity, int property, int value)
        {
            CSpriteRendererComponent* pRenderer = FindScriptComponent<CSpriteRendererComponent>(pEntity);
            if (!pRenderer)
            {
                return;
            }
            switch (static_cast<ESpriteProperty>(property))
            {
                case ESpriteProperty::SPRITE_INDEX:
                    pRenderer->m_SpriteIndex = std::max(0, value);
                    break;
                case ESpriteProperty::FLIP_X:
                    pRenderer->m_FlipX = value != 0;
                    break;
                case ESpriteProperty::FLIP_Y:
                    pRenderer->m_FlipY = value != 0;
                    break;
                case ESpriteProperty::ORDER_IN_LAYER:
                    pRenderer->m_OrderInLayer = value;
                    break;
                case ESpriteProperty::SPRITE_COUNT:
                    break;
            }
        };

        g_SceneCallbacks.pfnSpriteGetProperty = [](CScriptEntity* pEntity, int property) -> int
        {
            const CSpriteRendererComponent* pRenderer = FindScriptComponent<CSpriteRendererComponent>(pEntity);
            if (!pRenderer)
            {
                return 0;
            }
            switch (static_cast<ESpriteProperty>(property))
            {
                case ESpriteProperty::SPRITE_INDEX:
                    return pRenderer->m_SpriteIndex;
                case ESpriteProperty::SPRITE_COUNT:
                    return quark::CSpriteSystem::Get().GetSpriteCount(pRenderer->m_Sprite);
                case ESpriteProperty::FLIP_X:
                    return pRenderer->m_FlipX ? 1 : 0;
                case ESpriteProperty::FLIP_Y:
                    return pRenderer->m_FlipY ? 1 : 0;
                case ESpriteProperty::ORDER_IN_LAYER:
                    return pRenderer->m_OrderInLayer;
            }
            return 0;
        };

        g_SceneCallbacks.pfnSpriteSetColor = [](CScriptEntity* pEntity, Color color)
        {
            if (CSpriteRendererComponent* pRenderer = FindScriptComponent<CSpriteRendererComponent>(pEntity))
            {
                pRenderer->m_Color = color;
            }
        };

        g_SceneCallbacks.pfnSpriteGetColor = [](CScriptEntity* pEntity) -> Color
        {
            const CSpriteRendererComponent* pRenderer = FindScriptComponent<CSpriteRendererComponent>(pEntity);
            return pRenderer ? pRenderer->m_Color : WHITE;
        };

        g_SceneCallbacks.pfnSpriteSetSortingLayer = [](CScriptEntity* pEntity, const char* pLayer)
        {
            CSpriteRendererComponent* pRenderer = FindScriptComponent<CSpriteRendererComponent>(pEntity);
            const quark::SSortingLayerSettings& layers = quark::CSortingLayers::Get().GetSettings();
            const int layer = pLayer ? layers.FindLayer(pLayer) : -1;
            if (pRenderer && layer >= 0)
            {
                pRenderer->m_SortingLayerId = layers.m_vLayers[static_cast<size_t>(layer)].m_Id;
            }
        };

        g_SceneCallbacks.pfnTilemapSetTile = [](CScriptEntity* pEntity, Vec2i cell, int tileset, int sprite)
        {
            CTilemapComponent* pTilemap = FindScriptComponent<CTilemapComponent>(pEntity);
            quark::STile tile;
            if (tileset < 0)
            {
                tile.m_RuleTile = sprite;
            }
            else
            {
                tile.m_Sprite = { tileset, sprite };
            }
            return pTilemap && pTilemap->SetTile({ cell.x, cell.y }, tile);
        };

        g_SceneCallbacks.pfnTilemapClearTile = [](CScriptEntity* pEntity, Vec2i cell)
        {
            CTilemapComponent* pTilemap = FindScriptComponent<CTilemapComponent>(pEntity);
            return pTilemap && pTilemap->EraseTile({ cell.x, cell.y });
        };

        g_SceneCallbacks.pfnTilemapGetTile = [](CScriptEntity* pEntity, Vec2i cell, int property) -> int
        {
            const CTilemapComponent* pTilemap = FindScriptComponent<CTilemapComponent>(pEntity);
            const quark::STile* pTile = pTilemap ? pTilemap->FindTile({ cell.x, cell.y }) : nullptr;
            if (!pTile)
            {
                return -1;
            }
            switch (static_cast<ETilemapTileProperty>(property))
            {
                case ETilemapTileProperty::SPRITE:
                    return pTile->m_Sprite.m_Sprite;
                case ETilemapTileProperty::TILESET:
                    return pTile->m_Sprite.m_Tileset;
                case ETilemapTileProperty::RULE_TILE:
                    return pTile->m_RuleTile;
                case ETilemapTileProperty::TRANSFORM:
                    return pTile->m_Sprite.m_Transform;
            }
            return -1;
        };

        g_SceneCallbacks.pfnTilemapFindRuleTile = [](CScriptEntity* pEntity, const char* pName) -> int
        {
            const CTilemapComponent* pTilemap = FindScriptComponent<CTilemapComponent>(pEntity);
            if (!pTilemap || !pName)
            {
                return -1;
            }
            const auto it = std::find_if(pTilemap->m_vRuleTiles.begin(), pTilemap->m_vRuleTiles.end(),
                                         [pName](const quark::SRuleTile& ruleTile)
                                         {
                                             return ruleTile.m_Name == pName;
                                         });
            return it != pTilemap->m_vRuleTiles.end() ? static_cast<int>(it - pTilemap->m_vRuleTiles.begin()) : -1;
        };

        g_SceneCallbacks.pfnTilemapWorldToCell = [](CScriptEntity* pEntity, Vec3 position) -> Vec2i
        {
            const CScene* pScene = CScriptEngine::Get().GetActiveScene();
            const CTilemapComponent* pTilemap = FindScriptComponent<CTilemapComponent>(pEntity);
            if (!pScene || !pTilemap)
            {
                return { 0, 0 };
            }
            const Mat4 inverse = MatrixInvert(quark::ComposeWorld(*pScene, *pEntity->GetRawEntity()));
            const Vec3 local = Vec3(inverse * position);
            const quark::STileCoord cell = quark::tilemaps::CellFromLocal({ local.x, local.y }, pTilemap->m_CellSize);
            return { cell.m_X, cell.m_Y };
        };

        g_SceneCallbacks.pfnTilemapCellToWorld = [](CScriptEntity* pEntity, Vec2i cell) -> Vec3
        {
            const CScene* pScene = CScriptEngine::Get().GetActiveScene();
            const CTilemapComponent* pTilemap = FindScriptComponent<CTilemapComponent>(pEntity);
            if (!pScene || !pTilemap)
            {
                return { 0.0f, 0.0f, 0.0f };
            }
            const Vec2 size = quark::tilemaps::ClampCellSize(pTilemap->m_CellSize);
            const Vec2 center = quark::tilemaps::CellMin({ cell.x, cell.y }, size) + size * 0.5f;
            return Vec3(quark::ComposeWorld(*pScene, *pEntity->GetRawEntity()) * Vec3{ center.x, center.y, 0.0f });
        };

        g_SceneCallbacks.pfnTilemapClearAll = [](CScriptEntity* pEntity)
        {
            if (CTilemapComponent* pTilemap = FindScriptComponent<CTilemapComponent>(pEntity))
            {
                pTilemap->ClearTiles();
            }
        };

        g_SceneCallbacks.pfnTilemapGetTileCount = [](CScriptEntity* pEntity) -> int
        {
            const CTilemapComponent* pTilemap = FindScriptComponent<CTilemapComponent>(pEntity);
            return pTilemap ? static_cast<int>(pTilemap->m_Tiles.size()) : 0;
        };

        g_SceneCallbacks.pfnTilemapSetTransformedTile =
            [](CScriptEntity* pEntity, Vec2i cell, int tileset, int sprite, int transform)
        {
            CTilemapComponent* pTilemap = FindScriptComponent<CTilemapComponent>(pEntity);
            quark::STile tile;
            tile.m_Sprite = { tileset, sprite, transform };
            return pTilemap && pTilemap->SetTile({ cell.x, cell.y }, tile);
        };

        g_SceneCallbacks.pfnTilemapSetAnimation =
            [](CScriptEntity* pEntity, int tileset, int sprite, const int* pFrames, int frameCount, float fps)
        {
            CTilemapComponent* pTilemap = FindScriptComponent<CTilemapComponent>(pEntity);
            if (!pTilemap || tileset < 0 || tileset >= static_cast<int>(pTilemap->m_vTilesets.size()) || sprite < 0 ||
                sprite > quark::tilemaps::MAX_TILE_INDEX || frameCount <= 0)
            {
                return false;
            }
            quark::STileAnimation animation;
            animation.m_First = { tileset, sprite };
            animation.m_FrameCount = frameCount;
            animation.m_FramesPerSecond = fps;
            if (pFrames)
            {
                const int count = std::min(frameCount, quark::tilemaps::MAX_ANIMATION_FRAMES);
                animation.m_vFrames.assign(pFrames, pFrames + count);
            }
            animation = quark::tilemaps::ClampAnimation(animation);
            if (pFrames && animation.m_vFrames.empty())
            {
                return false;
            }
            const int existing = quark::tilemaps::FindAnimation(pTilemap->m_vAnimations, animation.m_First);
            if (existing < 0)
            {
                pTilemap->m_vAnimations.push_back(std::move(animation));
                return true;
            }
            quark::STileAnimation& current = pTilemap->m_vAnimations[static_cast<size_t>(existing)];
            if (current == animation)
            {
                return false;
            }
            current = std::move(animation);
            return true;
        };

        g_SceneCallbacks.pfnTilemapClearAnimation = [](CScriptEntity* pEntity, int tileset, int sprite)
        {
            CTilemapComponent* pTilemap = FindScriptComponent<CTilemapComponent>(pEntity);
            const int existing =
                pTilemap ? quark::tilemaps::FindAnimation(pTilemap->m_vAnimations, { tileset, sprite }) : -1;
            if (existing < 0)
            {
                return false;
            }
            pTilemap->m_vAnimations.erase(pTilemap->m_vAnimations.begin() + existing);
            return true;
        };

        g_SceneCallbacks.pfnTilemapGetAnimationCount = [](CScriptEntity* pEntity) -> int
        {
            const CTilemapComponent* pTilemap = FindScriptComponent<CTilemapComponent>(pEntity);
            return pTilemap ? static_cast<int>(pTilemap->m_vAnimations.size()) : 0;
        };

        g_SceneCallbacks.pfnAnimatorPlay = [](CScriptEntity* pEntity, const char* pClip)
        {
            return g_SceneCallbacks.pfnAnimatorPlayState(pEntity, pClip, -1, 0.0f);
        };

        g_SceneCallbacks.pfnAnimatorPlayState =
            [](CScriptEntity* pEntity, const char* pState, int layer, float normalizedTime)
        {
            CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity);
            const quark::SAnimatorController* pController = pAnimator ? pAnimator->GetController() : nullptr;
            return pController && pState &&
                quark::animator::Play(*pController, pAnimator->m_Runtime, pState, layer, normalizedTime,
                                      CAnimatorComponent::GetResolver());
        };

        g_SceneCallbacks.pfnAnimatorCrossFade =
            [](CScriptEntity* pEntity, const char* pState, float duration, int layer, bool fixedDuration)
        {
            CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity);
            const quark::SAnimatorController* pController = pAnimator ? pAnimator->GetController() : nullptr;
            return pController && pState &&
                quark::animator::CrossFade(*pController, pAnimator->m_Runtime, pState, duration, layer, fixedDuration,
                                           CAnimatorComponent::GetResolver());
        };

        g_SceneCallbacks.pfnAnimatorSetParameter = [](CScriptEntity* pEntity, const char* pName, float value)
        {
            CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity);
            const quark::SAnimatorController* pController = pAnimator ? pAnimator->GetController() : nullptr;
            return pController && pName &&
                quark::animator::SetParameter(*pController, pAnimator->m_Runtime,
                                              quark::animator::FindParameter(*pController, pName), value);
        };

        g_SceneCallbacks.pfnAnimatorGetParameter = [](CScriptEntity* pEntity, const char* pName) -> float
        {
            const CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity);
            const quark::SAnimatorController* pController = pAnimator ? pAnimator->GetController() : nullptr;
            return pController && pName
                ? quark::animator::GetParameter(*pController, pAnimator->m_Runtime,
                                                quark::animator::FindParameter(*pController, pName))
                : 0.0f;
        };

        g_SceneCallbacks.pfnAnimatorGetClip = [](CScriptEntity* pEntity) -> const char*
        {
            const CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity);
            const quark::SAnimatorController* pController = pAnimator ? pAnimator->GetController() : nullptr;
            const quark::SAnimatorState* pState =
                pController ? quark::animator::GetCurrentState(*pController, pAnimator->m_Runtime, 0) : nullptr;
            if (!pState)
            {
                return "";
            }
            const quark::SAnimationClip* pClip = quark::animator::FindEmbeddedClip(*pController, pState->m_Motion);
            if (!pClip)
            {
                pClip = CAnimatorComponent::GetResolver()(pState->m_Motion);
            }
            return pClip ? pClip->m_Name.c_str() : "";
        };

        g_SceneCallbacks.pfnAnimatorGetProperty = [](CScriptEntity* pEntity, int property) -> float
        {
            const CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity);
            if (!pAnimator)
            {
                return 0.0f;
            }
            switch (static_cast<EAnimatorProperty>(property))
            {
                case EAnimatorProperty::SPEED:
                    return pAnimator->m_Speed;
                case EAnimatorProperty::NORMALIZED_TIME:
                    return g_SceneCallbacks.pfnAnimatorGetLayerProperty(
                        pEntity, 0, static_cast<int>(EAnimatorLayerProperty::NORMALIZED_TIME));
                case EAnimatorProperty::FINISHED:
                    return g_SceneCallbacks.pfnAnimatorGetLayerProperty(
                        pEntity, 0, static_cast<int>(EAnimatorLayerProperty::FINISHED));
            }
            return 0.0f;
        };

        g_SceneCallbacks.pfnAnimatorGetLayerProperty = [](CScriptEntity* pEntity, int layer, int property) -> float
        {
            const CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity);
            const quark::SAnimatorController* pController = pAnimator ? pAnimator->GetController() : nullptr;
            if (!pController)
            {
                return 0.0f;
            }
            const quark::SAnimatorRuntime& runtime = pAnimator->m_Runtime;
            const quark::FAnimationClipResolver& fnResolve = CAnimatorComponent::GetResolver();
            switch (static_cast<EAnimatorLayerProperty>(property))
            {
                case EAnimatorLayerProperty::NORMALIZED_TIME:
                    return quark::animator::GetStateNormalizedTime(*pController, runtime, layer, fnResolve);
                case EAnimatorLayerProperty::LENGTH:
                {
                    const quark::SAnimatorState* pState =
                        quark::animator::GetCurrentState(*pController, runtime, layer);
                    return pState ? quark::animator::GetStateLength(*pController, *pState, fnResolve) : 0.0f;
                }
                case EAnimatorLayerProperty::FINISHED:
                    return quark::animator::IsStateFinished(*pController, runtime, layer, fnResolve) ? 1.0f : 0.0f;
                case EAnimatorLayerProperty::IN_TRANSITION:
                    return quark::animator::IsInTransition(runtime, layer) ? 1.0f : 0.0f;
                case EAnimatorLayerProperty::TRANSITION_PROGRESS:
                    return quark::animator::GetTransitionProgress(runtime, layer);
                case EAnimatorLayerProperty::WEIGHT:
                    return quark::animator::GetLayerWeight(*pController, runtime, layer);
                case EAnimatorLayerProperty::COUNT:
                    break;
            }
            return 0.0f;
        };

        g_SceneCallbacks.pfnAnimatorGetState = [](CScriptEntity* pEntity, int layer, int which) -> const char*
        {
            const CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity);
            const quark::SAnimatorController* pController = pAnimator ? pAnimator->GetController() : nullptr;
            if (!pController)
            {
                return "";
            }
            const quark::SAnimatorState* pState = which == 1
                ? quark::animator::GetNextState(*pController, pAnimator->m_Runtime, layer)
                : quark::animator::GetCurrentState(*pController, pAnimator->m_Runtime, layer);
            if (!pState)
            {
                return "";
            }
            return which == 2 ? pState->m_Tag.c_str() : pState->m_Name.c_str();
        };

        g_SceneCallbacks.pfnAnimatorSetLayerWeight = [](CScriptEntity* pEntity, int layer, float weight)
        {
            CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity);
            if (const quark::SAnimatorController* pController = pAnimator ? pAnimator->GetController() : nullptr)
            {
                quark::animator::SetLayerWeight(*pController, pAnimator->m_Runtime, layer, weight);
            }
        };

        g_SceneCallbacks.pfnAnimatorGetLayerIndex = [](CScriptEntity* pEntity, const char* pLayer)
        {
            const CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity);
            const quark::SAnimatorController* pController = pAnimator ? pAnimator->GetController() : nullptr;
            return pController && pLayer ? quark::animator::FindLayer(*pController, pLayer) : -1;
        };

        g_SceneCallbacks.pfnAnimatorSetController = [](CScriptEntity* pEntity, const char* pPath)
        {
            CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity);
            if (!pAnimator || !pPath)
            {
                return false;
            }
            const std::string path = pPath;
            if (!path.empty() && !quark::CAnimationAssets::Get().GetController(path))
            {
                return false;
            }
            pAnimator->m_ControllerPath = path;
            pAnimator->m_Runtime = {};
            return true;
        };

        g_SceneCallbacks.pfnAnimatorSetSpeed = [](CScriptEntity* pEntity, float speed)
        {
            if (CAnimatorComponent* pAnimator = FindScriptComponent<CAnimatorComponent>(pEntity))
            {
                pAnimator->m_Speed =
                    std::isfinite(speed) ? std::clamp(speed, 0.0f, quark::animator::MAX_SPEED) : pAnimator->m_Speed;
            }
        };

        g_SceneCallbacks.pfnSpriteGetSortingLayer = [](CScriptEntity* pEntity) -> const char*
        {
            const CSpriteRendererComponent* pRenderer = FindScriptComponent<CSpriteRendererComponent>(pEntity);
            const std::string* pName =
                pRenderer ? quark::CSortingLayers::Get().FindName(pRenderer->m_SortingLayerId) : nullptr;
            return pName ? pName->c_str() : "";
        };

        g_SceneCallbacks.pfnAudioSetClip = [](CScriptEntity* pEntity, const char* pClip)
        {
            if (CAudioSourceComponent* pSource = FindAudioSource(pEntity); pSource && pClip)
            {
                quark::CAudioSystem::Get().Stop(*pSource);
                pSource->m_Clip = pClip;
            }
        };

        g_SceneCallbacks.pfnAudioPlay = [](CScriptEntity* pEntity)
        {
            if (CAudioSourceComponent* pSource = FindAudioSource(pEntity))
            {
                quark::CAudioSystem::Get().Play(*pSource, AudioSourcePosition(pEntity));
            }
        };

        g_SceneCallbacks.pfnAudioStop = [](CScriptEntity* pEntity)
        {
            if (CAudioSourceComponent* pSource = FindAudioSource(pEntity))
            {
                quark::CAudioSystem::Get().Stop(*pSource);
            }
        };

        g_SceneCallbacks.pfnAudioIsPlaying = [](CScriptEntity* pEntity) -> bool
        {
            const CAudioSourceComponent* pSource = FindAudioSource(pEntity);
            return pSource && quark::CAudioSystem::Get().IsPlaying(*pSource);
        };

        g_SceneCallbacks.pfnAudioSetVolume = [](CScriptEntity* pEntity, float volume)
        {
            if (CAudioSourceComponent* pSource = FindAudioSource(pEntity))
            {
                pSource->m_Volume = std::clamp(volume, 0.0f, 1.0f);
            }
        };

        g_SceneCallbacks.pfnAudioSetProperty = [](CScriptEntity* pEntity, int property, float value)
        {
            if (CAudioSourceComponent* pSource = FindAudioSource(pEntity); pSource && std::isfinite(value))
            {
                SetAudioProperty(*pSource, static_cast<quark::script::EAudioSourceProperty>(property), value);
            }
        };

        g_SceneCallbacks.pfnAudioGetProperty = [](CScriptEntity* pEntity, int property) -> float
        {
            const CAudioSourceComponent* pSource = FindAudioSource(pEntity);
            return pSource ? GetAudioProperty(*pSource, static_cast<quark::script::EAudioSourceProperty>(property))
                           : 0.0f;
        };

        g_SceneCallbacks.pfnAudioGetClip = [](CScriptEntity* pEntity, char* pOutBuffer, int bufferSize) -> int
        {
            const CAudioSourceComponent* pSource = FindAudioSource(pEntity);
            const std::string clip = pSource ? pSource->m_Clip : std::string();
            if (pOutBuffer && bufferSize > 0)
            {
                std::snprintf(pOutBuffer, static_cast<size_t>(bufferSize), "%s", clip.c_str());
            }
            return static_cast<int>(clip.size());
        };

        g_SceneCallbacks.pfnAudioPause = [](CScriptEntity* pEntity)
        {
            if (CAudioSourceComponent* pSource = FindAudioSource(pEntity))
            {
                quark::CAudioSystem::Get().Pause(*pSource);
            }
        };

        g_SceneCallbacks.pfnAudioUnPause = [](CScriptEntity* pEntity)
        {
            if (CAudioSourceComponent* pSource = FindAudioSource(pEntity))
            {
                quark::CAudioSystem::Get().UnPause(*pSource);
            }
        };

        g_SceneCallbacks.pfnAudioPlayDelayed = [](CScriptEntity* pEntity, float delay)
        {
            if (CAudioSourceComponent* pSource = FindAudioSource(pEntity))
            {
                quark::CAudioSystem::Get().PlayDelayed(*pSource, std::isfinite(delay) ? delay : 0.0f);
            }
        };

        g_SceneCallbacks.pfnAudioPlayOneShot = [](CScriptEntity* pEntity, const char* pClip, float volumeScale)
        {
            if (CAudioSourceComponent* pSource = FindAudioSource(pEntity))
            {
                quark::CAudioSystem::Get().PlayOneShot(*pSource, pClip ? pClip : "", volumeScale,
                                                       AudioSourcePosition(pEntity));
            }
        };

        g_SceneCallbacks.pfnAudioPlayClipAtPoint = [](const char* pClip, Vec3 position, float volume)
        {
            if (pClip && *pClip)
            {
                quark::CAudioSystem::Get().PlayClipAtPoint(pClip, position, volume);
            }
        };

        g_SceneCallbacks.pfnAudioGetClipLength = [](CScriptEntity* pEntity) -> float
        {
            const CAudioSourceComponent* pSource = FindAudioSource(pEntity);
            return pSource ? quark::CAudioSystem::Get().GetClipLength(pSource->m_Clip) : 0.0f;
        };

        g_SceneCallbacks.pfnAudioIsPaused = [](CScriptEntity* pEntity) -> bool
        {
            const CAudioSourceComponent* pSource = FindAudioSource(pEntity);
            return pSource && quark::CAudioSystem::Get().GetState(*pSource) == quark::EAudioVoiceState::PAUSED;
        };

        g_SceneCallbacks.pfnAudioListenerSetVolume = [](float volume)
        {
            if (std::isfinite(volume))
            {
                quark::CAudioSystem::Get().SetListenerVolume(volume);
            }
        };

        g_SceneCallbacks.pfnAudioListenerGetVolume = []() -> float
        {
            return quark::CAudioSystem::Get().GetListenerVolume();
        };

        g_SceneCallbacks.pfnAudioListenerSetPause = [](bool paused)
        {
            quark::CAudioSystem::Get().SetListenerPaused(paused);
        };

        g_SceneCallbacks.pfnAudioListenerGetPause = []() -> bool
        {
            return quark::CAudioSystem::Get().IsListenerPaused();
        };

        m_pActiveDll = &m_Dll;
    }

    CScriptEngine& CScriptEngine::Get()
    {
        static CScriptEngine s_Instance;
        return s_Instance;
    }

    CScriptEngine::~CScriptEngine()
    {
        m_CursorLocked = false;
        UnloadScriptDll();
    }

    void CScriptEngine::SetCursorLocked(bool locked)
    {
        m_CursorLocked = locked;
        try
        {
            SDL_Window* pWin = ::GetNativeWindow();
            if (locked)
            {
                if (pWin)
                {
                    SDL_SetWindowRelativeMouseMode(pWin, true);
                    float dummyX = 0.0f, dummyY = 0.0f;
                    SDL_GetRelativeMouseState(&dummyX, &dummyY);
                }
                ::DisableCursor();
                s_DiscardMouseDeltaFrames = 2;
            }
            else
            {
                if (pWin)
                {
                    SDL_SetWindowRelativeMouseMode(pWin, false);
                }
                ::EnableCursor();
                ::ShowCursor();
            }
        }
        catch (...)
        {
        }
    }

    bool CScriptEngine::HasScriptSources(const std::string& projectPath) const
    {
        std::error_code ec;
        for (fs::recursive_directory_iterator
                 iterator(fs::path(projectPath), fs::directory_options::skip_permission_denied, ec),
             end;
             !ec && iterator != end; iterator.increment(ec))
        {
            const fs::directory_entry& entry = *iterator;
            if (entry.is_directory(ec) && CScriptProjectLayout::IsIgnoredDirectory(entry.path()))
            {
                iterator.disable_recursion_pending();
                continue;
            }
            if (!ec && entry.is_regular_file(ec) && entry.path().extension() == ".cpp")
            {
                return true;
            }
            ec.clear();
        }
        return false;
    }

    void CScriptEngine::UpdateIdeProject(const std::string& projectPath)
    {
        std::string errorMessage;
        if (!CScriptIdeProject::Write(projectPath, GetExecutableDirectory(), errorMessage))
        {
            TraceLog(LogLevel::Warn, "SCRIPT", errorMessage.c_str());
        }
    }

    bool CScriptEngine::BuildScriptDll(const std::string& projectPath, const std::string& gameName,
                                       std::string& errorMessage, const FProgressCallback& progressCallback,
                                       bool releaseBuild)
    {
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
        for (fs::recursive_directory_iterator iterator(projectRoot, fs::directory_options::skip_permission_denied, ec),
             end;
             !ec && iterator != end; iterator.increment(ec))
        {
            const fs::directory_entry& entry = *iterator;
            if (entry.is_directory(ec) && CScriptProjectLayout::IsIgnoredDirectory(entry.path()))
            {
                iterator.disable_recursion_pending();
                continue;
            }
            if (ec || !entry.is_regular_file(ec))
            {
                ec.clear();
                continue;
            }

            const fs::path p = entry.path();
            const std::string ext = p.extension().string();
            if (ext == ".cpp")
            {
                vScriptSources.push_back(p);
            }
            if (ext == ".cpp" || ext == ".hpp" || ext == ".h")
            {
                if (!usesImGui && SourceIncludesImGui(p))
                {
                    usesImGui = true;
                }
                const fs::file_time_type writeTime = entry.last_write_time(ec);
                if (!ec && (!hasScriptInputTime || writeTime > newestScriptInputTime))
                {
                    newestScriptInputTime = writeTime;
                    hasScriptInputTime = true;
                }
                ec.clear();
            }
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
        const fs::path primaryDllPath = projectRoot / ("GameScripts" + GetScriptLibraryExtension());
        const fs::path namedDllPath = projectRoot / (gameName + GetScriptLibraryExtension());

        std::ifstream abiFile(buildDir / "compiler-abi.txt");
        std::ifstream profileFile(buildDir / "script-build-profile.txt");
        std::string builtCompilerAbi;
        std::string builtProfile;
        std::getline(abiFile, builtCompilerAbi);
        std::getline(profileFile, builtProfile);
        std::error_code freshnessError;
        if (builtCompilerAbi == GetScriptCompilerAbi() &&
            (releaseBuild ? builtProfile == buildProfile : !IsReleaseScriptBuild(projectRoot)) && hasScriptInputTime &&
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
        std::ofstream bridgeOut(bridgeCpp, std::ios::binary | std::ios::trunc);
        if (bridgeOut.is_open())
        {
            bridgeOut << "#include \"QuarkEngine/SDK.h\"\n\n";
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
        ResetCacheForOtherCompiler(cmakeBuild, toolchainCompiler);
        configureCmd = cmakeCommand + " -G Ninja -S " + QuotePath(buildDir) + " -B " + QuotePath(cmakeBuild) +
            " -DCMAKE_BUILD_TYPE=" + buildConfig + " -DCMAKE_AR=" + QuotePath(toolchainAr) +
            " -DCMAKE_RANLIB=" + QuotePath(toolchainRanlib) + " -DCMAKE_MAKE_PROGRAM=" + QuotePath(toolchainNinja) +
            " -DCMAKE_C_COMPILER=" + QuotePath(toolchainCCompiler) +
            " -DCMAKE_CXX_COMPILER=" + QuotePath(toolchainCompiler) +
            " -DCMAKE_RC_COMPILER=" + QuotePath(toolchainWindres);
#else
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

        const std::string ext = GetScriptLibraryExtension();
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
        for (const auto& name : GetScriptLibraryFileNames(targetName))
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

    std::string CScriptEngine::GetInputBindingsFilePath() const
    {
        if (m_StandaloneRuntime)
        {
            return (fs::path(GetPersistentDataPath()) / "input_bindings.json").string();
        }
        if (!m_ActiveProjectPath.empty())
        {
            return (fs::path(m_ActiveProjectPath) / "input_bindings.json").string();
        }
        return (fs::current_path() / "input_bindings.json").string();
    }

    bool CScriptEngine::SaveRuntimeInputBindings() const
    {
        return m_InputMap.SaveToFile(GetInputBindingsFilePath());
    }

    bool CScriptEngine::LoadRuntimeInputBindings()
    {
        return m_InputMap.LoadFromFile(GetInputBindingsFilePath());
    }

    bool CScriptEngine::LoadScriptDll(const std::string& dllPath)
    {
        UnloadScriptDll();

        std::string loadTargetPath = dllPath;
        std::error_code ec;
        const fs::path srcDll(dllPath);
        if (fs::is_regular_file(srcDll, ec) && !ec)
        {
            const fs::path hotDir = srcDll.parent_path() / ".script_build" / "hot_reload";
            fs::create_directories(hotDir, ec);
            if (!ec)
            {
                const std::string shadowName = srcDll.stem().string() + "_hot_" + std::to_string(++m_ShadowDllCounter) +
                    srcDll.extension().string();
                const fs::path shadowPath = hotDir / shadowName;
                if (fs::copy_file(srcDll, shadowPath, fs::copy_options::overwrite_existing, ec) && !ec)
                {
                    loadTargetPath = shadowPath.string();
                    m_ShadowDllPath = loadTargetPath;
                }
            }
        }

        if (!m_Dll.Open(loadTargetPath))
        {
            TraceLog(
                LogLevel::Error, "SCRIPT",
                TextFormat("Failed to load script DLL '%s': %s", loadTargetPath.c_str(), m_Dll.GetError().c_str()));
            return false;
        }

        m_LoadedDllPath = dllPath;
        if (!m_StandaloneRuntime)
        {
            m_pScriptDebugInfo =
                std::make_shared<CScriptDebugInfo>(loadTargetPath, dllPath, srcDll.parent_path().string());
            m_ScriptImageBase = CScriptCallGuard::GetImageBase(m_Dll.GetSymbol("SetScriptInputCallbacks"));
        }

        using FSetScriptInputCallbacks = void (*)(const SInputCallbacks*);
        auto pfnSetInput = reinterpret_cast<FSetScriptInputCallbacks>(m_Dll.GetSymbol("SetScriptInputCallbacks"));
        if (pfnSetInput)
        {
            pfnSetInput(&g_InputCallbacks);
            TraceLog(LogLevel::Info, "SCRIPT", "Configured script input callbacks bridge");
        }
        else
        {
            TraceLog(LogLevel::Warn, "SCRIPT", "Script DLL does not export SetScriptInputCallbacks");
        }

        using FSetScriptTimeCallbacks = void (*)(const STimeCallbacks*);
        auto pfnSetTime = reinterpret_cast<FSetScriptTimeCallbacks>(m_Dll.GetSymbol("SetScriptTimeCallbacks"));
        if (pfnSetTime)
        {
            pfnSetTime(&g_TimeCallbacks);
            TraceLog(LogLevel::Info, "SCRIPT", "Configured script time callbacks bridge");
        }

        using FSetScriptSceneCallbacks = void (*)(const SSceneCallbacks*);
        auto pfnSetScene = reinterpret_cast<FSetScriptSceneCallbacks>(m_Dll.GetSymbol("SetScriptSceneCallbacks"));
        if (pfnSetScene)
        {
            pfnSetScene(&g_SceneCallbacks);
            TraceLog(LogLevel::Info, "SCRIPT", "Configured script scene callbacks bridge");
        }

        using FSetScriptPhysicsCallbacks = void (*)(const SPhysicsCallbacks*);
        auto pfnSetPhysics = reinterpret_cast<FSetScriptPhysicsCallbacks>(m_Dll.GetSymbol("SetScriptPhysicsCallbacks"));
        if (pfnSetPhysics)
        {
            pfnSetPhysics(&g_PhysicsCallbacks);
            TraceLog(LogLevel::Info, "SCRIPT", "Configured script physics callbacks bridge");
        }

        using FSetScriptRenderCallbacks = void (*)(const SRenderCallbacks*);
        auto pfnSetRender = reinterpret_cast<FSetScriptRenderCallbacks>(m_Dll.GetSymbol("SetScriptRenderCallbacks"));
        if (pfnSetRender)
        {
            pfnSetRender(&g_RenderCallbacks);
            TraceLog(LogLevel::Info, "SCRIPT", "Configured script render callbacks bridge");
        }

        using FSetScriptDebugCallbacks = void (*)(const SDebugCallbacks*);
        auto pfnSetDebug = reinterpret_cast<FSetScriptDebugCallbacks>(m_Dll.GetSymbol("SetScriptDebugCallbacks"));
        if (pfnSetDebug)
        {
            pfnSetDebug(&g_DebugCallbacks);
            TraceLog(LogLevel::Info, "SCRIPT", "Configured script debug callbacks bridge");
        }

        TraceLog(LogLevel::Info, "SCRIPT", TextFormat("Loaded script DLL '%s'", dllPath.c_str()));
        return true;
    }

    void CScriptEngine::UnloadScriptDll()
    {
        if (m_pActiveDll == &m_Dll)
        {
            m_ImGuiLayer.Unbind();
        }
        if (m_Dll.IsOpen())
        {
            m_Dll.Close();
            m_LoadedDllPath.clear();
            m_pScriptDebugInfo.reset();
            m_ScriptImageBase = 0;
        }
        if (!m_ShadowDllPath.empty())
        {
            std::error_code ec;
            fs::remove(m_ShadowDllPath, ec);
            m_ShadowDllPath.clear();
        }
    }

    bool CScriptEngine::IsDllLoaded() const
    {
        return m_Dll.IsOpen();
    }

    IScript* CScriptEngine::CreateScript(const std::string& scriptName)
    {
        CDynamicLibrary* pDll = m_pActiveDll ? m_pActiveDll : &m_Dll;
        if (pDll->IsOpen())
        {
            std::string symbol = "Create_" + scriptName;
            auto pfnCreate = reinterpret_cast<FScriptCreator>(pDll->GetSymbol(symbol.c_str()));
            if (pfnCreate)
            {
                return pfnCreate();
            }
        }

        return CScriptRegistry::Get().Create(scriptName);
    }

    bool CScriptEngine::CreateEntityScript(CEntity& entity)
    {
        CScriptComponent* pScriptComp = entity.GetScriptComponent();
        if (!pScriptComp || pScriptComp->m_ScriptName.empty())
        {
            return false;
        }
        IScript* pInstance = CreateScript(pScriptComp->m_ScriptName);
        if (!pInstance)
        {
            LogMessage(EScriptLogLevel::WARNING,
                       "Script '" + pScriptComp->m_ScriptName + "' on '" + entity.m_Name + "' could not be created");
            return false;
        }
        pScriptComp->m_pInstance = pInstance;
        CTransformComponent* pTransform = entity.GetTransformComponent();
        Vec3* pPosition = pTransform ? &pTransform->m_Position : nullptr;
        Vec3* pRotation = pTransform ? &pTransform->m_Rotation : nullptr;
        Vec3* pScale = pTransform ? &pTransform->m_Scale : nullptr;
        bool* pHasOverride = pTransform ? &pTransform->m_HasLocalMatrixOverride : nullptr;
        pScriptComp->m_pScriptEntity =
            std::make_unique<CScriptEntity>(&entity, pPosition, pRotation, pScale, pHasOverride);
        pInstance->m_Entity = pScriptComp->m_pScriptEntity.get();
        ApplyScriptFields(*pScriptComp);
        CScriptCallGuard::Run(pInstance, "OnCreate",
                              [&]()
                              {
                                  pInstance->OnCreate();
                              });
        return true;
    }

    void CScriptEngine::StartEntityScript(const CEntity& entity)
    {
        const CScriptComponent* pScriptComp = entity.GetScriptComponent();
        if (!pScriptComp || !pScriptComp->m_pInstance || !pScriptComp->m_Enabled)
        {
            return;
        }
        IScript* pInstance = pScriptComp->m_pInstance;
        CScriptCallGuard::Run(pInstance, "OnStart",
                              [&]()
                              {
                                  pInstance->OnStart();
                              });
    }

    void CScriptEngine::StartEntityScripts(CScene& scene, size_t firstIndex, size_t lastIndex)
    {
        for (size_t i = firstIndex; i < lastIndex && i < scene.m_vEntities.size(); ++i)
        {
            CTransformComponent* pTransform = scene.m_vEntities[i].GetTransformComponent();
            if (pTransform && scene.m_vEntities[i].GetScriptComponent())
            {
                pTransform->ClearLocalMatrixOverride();
            }
            CreateEntityScript(scene.m_vEntities[i]);
        }
        for (size_t i = firstIndex; i < lastIndex && i < scene.m_vEntities.size(); ++i)
        {
            StartEntityScript(scene.m_vEntities[i]);
        }
    }

    void CScriptEngine::DestroyScript(const std::string& scriptName, IScript* pScript)
    {
        if (!pScript)
        {
            return;
        }
        CancelOwnerTimers(pScript);
        m_CoroutineEpochs.erase(pScript);
        UnsubscribeOwnerEvents(pScript);
        m_Tweens.KillOwner(pScript);
        RemoveOwnerUiClickListeners(pScript);
        quark::CConsoleCommands::Get().RemoveOwner(pScript);
        m_PendingDestroyScripts.erase(pScript);
        if (m_pCurrentScript == pScript)
        {
            m_pCurrentScript = nullptr;
        }

        CDynamicLibrary* pDll = m_pActiveDll ? m_pActiveDll : &m_Dll;
        if (pDll->IsOpen())
        {
            std::string symbol = "Destroy_" + scriptName;
            auto pfnDestroy = reinterpret_cast<FScriptDestroyer>(pDll->GetSymbol(symbol.c_str()));
            if (pfnDestroy)
            {
                CScriptCallGuard::Run(pScript, "destructor",
                                      [&]()
                                      {
                                          pfnDestroy(pScript);
                                      });
                return;
            }
        }

        CScriptRegistry::Get().Destroy(scriptName, pScript);
    }

    void CScriptEngine::ApplyScriptFields(CScriptComponent& scriptComponent)
    {
        scriptComponent.ApplyFieldsToInstance();
        IScript* pInstance = scriptComponent.m_pInstance;
        if (!pInstance)
        {
            return;
        }
        for (const SScriptField& field : scriptComponent.m_vFields)
        {
            bool listed = false;
            switch (field.m_Type)
            {
                case EScriptFieldType::FLOAT:
                {
                    float value = 0.0f;
                    listed = pInstance->GetPropertyFloat(field.m_Name, value);
                    break;
                }
                case EScriptFieldType::INT:
                {
                    int value = 0;
                    listed = pInstance->GetPropertyInt(field.m_Name, value);
                    break;
                }
                case EScriptFieldType::BOOL:
                {
                    bool value = false;
                    listed = pInstance->GetPropertyBool(field.m_Name, value);
                    break;
                }
                case EScriptFieldType::VEC3:
                {
                    Vec3 value{};
                    listed = pInstance->GetPropertyVec3(field.m_Name, value);
                    break;
                }
                case EScriptFieldType::STRING:
                {
                    std::string value;
                    listed = pInstance->GetPropertyString(field.m_Name, value);
                    break;
                }
                case EScriptFieldType::COLOR:
                {
                    Color value{};
                    listed = pInstance->GetPropertyColor(field.m_Name, value);
                    break;
                }
                case EScriptFieldType::ENTITY_REF:
                {
                    SEntityRef value{};
                    listed = pInstance->GetPropertyEntityRef(field.m_Name, value);
                    break;
                }
                case EScriptFieldType::ASSET_REF:
                {
                    SAssetRef value{};
                    listed = pInstance->GetPropertyAssetRef(field.m_Name, value);
                    break;
                }
            }
            if (listed)
            {
                continue;
            }
            const std::string key = scriptComponent.m_ScriptName + "::" + field.m_Name;
            if (!m_WarnedUnlistedFields.insert(key).second)
            {
                continue;
            }
            LogMessage(EScriptLogLevel::WARNING,
                       "Field '" + field.m_Name + "' of '" + scriptComponent.m_ScriptName +
                           "' is not listed in QUARK_PROPERTIES; the inspector value is written by a guessed "
                           "memory offset and may not reach the field");
        }
    }

    void CScriptEngine::StartPlay(CScene& scene, const std::string& projectPath, CDynamicLibrary* pExternalDll,
                                  const std::string& activeScenePath, FSceneLoadedCallback onSceneLoaded,
                                  CScriptSceneLoader::FRestoreEntity restoreEntity)
    {
        if (m_IsPlaying)
        {
            return;
        }

        const bool hasPreloadedDll = (pExternalDll && pExternalDll->IsOpen()) || m_Dll.IsOpen();
        if (!hasPreloadedDll)
        {
            RefreshAvailableScripts(projectPath);
        }

        std::string gameName = fs::path(projectPath).filename().string();
        if (gameName.empty())
        {
            gameName = "Game";
        }

        s_ScriptTimeScale = 1.0f;
        s_ScriptDeltaTime = 0.0166667f;
        s_ScriptFixedDeltaTime = m_ConfiguredFixedTimestep;
        s_ScriptAccumulatedTime = 0.0;
        s_DiscardMouseDeltaFrames = 2;
        m_WarnedUnlistedFields.clear();
        ResetEntityWrappers();
        m_vPendingDestroyIds.clear();
        m_PendingDestroyScripts.clear();
        m_pCurrentScript = nullptr;
        m_EventDispatchDepth = 0;
        for (CEntity& entity : scene.m_vEntities)
        {
            if (CAnimatorComponent* pAnimator = entity.Get<CAnimatorComponent>())
            {
                pAnimator->ResetRuntime();
                pAnimator->m_Previewing = false;
            }
        }
        m_UiClickDispatchDepth = 0;
        ClearAllTimers();
        ClearEvents();
        ClearUiClickListeners();
        quark::CConsoleCommands::Get().RemoveScriptEntries();
        m_Tweens.Clear();
        m_ShownWarnings.clear();
        ClearDebugDraw();
        m_QuitRequested = false;
        m_RequestedWindowMode = EWindowMode::WINDOWED;
        m_vPendingSceneRequests.clear();
        m_SceneLoader.Clear();
        m_vAdditiveScenes.clear();
        m_DontDestroyEntityIds.clear();
        ClearPersistentData();
        m_OnSceneLoaded = std::move(onSceneLoaded);
        m_RestoreEntity = std::move(restoreEntity);
        m_PhysicsWorld.Reset();
        m_PhysicsWorld.SetLayerSettings(m_PhysicsLayers);
        m_PhysicsWorld2D.Reset();
        m_PhysicsWorld2D.SetLayerSettings(m_PhysicsLayers);
        quark::CParticleSystem::Get().StopAll(scene);
        for (auto& entity : scene.m_vEntities)
        {
            if (CRigidbodyComponent* pBody = entity.GetRigidbodyComponent())
            {
                pBody->ResetRuntimeState();
            }
            if (CRigidbody2DComponent* pBody = entity.Get<CRigidbody2DComponent>())
            {
                pBody->ResetRuntimeState();
            }
        }
        m_pActiveScene = &scene;
        m_ActiveProjectPath = projectPath;
        if (!projectPath.empty())
        {
            quark::CAssetPaths::Get().SetProjectRoot(projectPath);
        }
        quark::CLocalization::Get().ReloadIfChanged();
        m_LanguageBeforePlay = quark::CLocalization::Get().GetLanguage();
        if (!activeScenePath.empty())
        {
            UpdateActiveSceneIdentity(activeScenePath);
        }
        else if (!projectPath.empty())
        {
            const std::string defaultScene = ResolveSceneFilePath("scene.json");
            UpdateActiveSceneIdentity(defaultScene.empty() ? "scene.json" : defaultScene);
        }
        else
        {
            m_ActiveScenePath.clear();
            m_ActiveSceneName.clear();
        }
        m_FixedAccumulator = 0.0f;
        m_InUpdatePlay = false;
        if (!m_StandaloneRuntime)
        {
            CScriptCallGuard::InstallFaultHandlers();
        }

        if (pExternalDll && pExternalDll->IsOpen())
        {
            m_pActiveDll = pExternalDll;
            using FSetScriptInputCallbacks = void (*)(const SInputCallbacks*);
            auto pfnSetInput =
                reinterpret_cast<FSetScriptInputCallbacks>(m_pActiveDll->GetSymbol("SetScriptInputCallbacks"));
            if (pfnSetInput)
            {
                pfnSetInput(&g_InputCallbacks);
            }
            using FSetScriptTimeCallbacks = void (*)(const STimeCallbacks*);
            auto pfnSetTime =
                reinterpret_cast<FSetScriptTimeCallbacks>(m_pActiveDll->GetSymbol("SetScriptTimeCallbacks"));
            if (pfnSetTime)
            {
                pfnSetTime(&g_TimeCallbacks);
            }
            using FSetScriptSceneCallbacks = void (*)(const SSceneCallbacks*);
            auto pfnSetScene =
                reinterpret_cast<FSetScriptSceneCallbacks>(m_pActiveDll->GetSymbol("SetScriptSceneCallbacks"));
            if (pfnSetScene)
            {
                pfnSetScene(&g_SceneCallbacks);
            }
            using FSetScriptPhysicsCallbacks = void (*)(const SPhysicsCallbacks*);
            auto pfnSetPhysics =
                reinterpret_cast<FSetScriptPhysicsCallbacks>(m_pActiveDll->GetSymbol("SetScriptPhysicsCallbacks"));
            if (pfnSetPhysics)
            {
                pfnSetPhysics(&g_PhysicsCallbacks);
            }
            using FSetScriptRenderCallbacks = void (*)(const SRenderCallbacks*);
            auto pfnSetRender =
                reinterpret_cast<FSetScriptRenderCallbacks>(m_pActiveDll->GetSymbol("SetScriptRenderCallbacks"));
            if (pfnSetRender)
            {
                pfnSetRender(&g_RenderCallbacks);
            }
            using FSetScriptDebugCallbacks = void (*)(const SDebugCallbacks*);
            auto pfnSetDebug =
                reinterpret_cast<FSetScriptDebugCallbacks>(m_pActiveDll->GetSymbol("SetScriptDebugCallbacks"));
            if (pfnSetDebug)
            {
                pfnSetDebug(&g_DebugCallbacks);
            }
        }
        else if (m_Dll.IsOpen())
        {
            m_pActiveDll = &m_Dll;
        }
        else
        {
            m_pActiveDll = &m_Dll;
            const std::string libExt = GetScriptLibraryExtension();
            const fs::path primaryDllPath = fs::path(projectPath) / ("GameScripts" + libExt);
            const fs::path namedDllPath = fs::path(projectPath) / (gameName + libExt);
            std::error_code ec;

            std::vector<fs::path> vSearchPaths;
            auto addSearchDir = [&](const fs::path& dir)
            {
                for (const auto& name : GetScriptLibraryFileNames("GameScripts"))
                {
                    vSearchPaths.push_back(dir / name);
                }
                for (const auto& name : GetScriptLibraryFileNames(gameName))
                {
                    vSearchPaths.push_back(dir / name);
                }
            };

            addSearchDir(fs::path(projectPath));
            addSearchDir(GetExecutableDirectory());
            addSearchDir(fs::path(projectPath) / "Debug");
            addSearchDir(fs::path(projectPath) / "Release");
            addSearchDir(fs::path(projectPath) / "Build" / gameName);
            addSearchDir(fs::current_path());

            const bool isStandaloneRuntime = fs::exists(fs::path(projectPath) / "__settings") ||
                (fs::path(projectPath).filename().string().rfind("QuarkRuntime-", 0) == 0);

            bool needsBuild = false;
            if (!isStandaloneRuntime &&
                (!HasMatchingScriptCompilerAbi(projectPath) || IsReleaseScriptBuild(projectPath)))
            {
                needsBuild = true;
            }
            fs::path activeDllPath;
            for (const auto& path : vSearchPaths)
            {
                if (fs::is_regular_file(path, ec))
                {
                    activeDllPath = path;
                    break;
                }
            }

            if (activeDllPath.empty())
            {
                if (!isStandaloneRuntime)
                {
                    needsBuild = true;
                }
                else
                {
                    TraceLog(LogLevel::Warn, "SCRIPT", "Standalone runtime: no script DLL found in search paths");
                }
            }
            else if (!isStandaloneRuntime)
            {
                auto dllWriteTime = fs::last_write_time(activeDllPath, ec);
                if (!ec)
                {
                    for (fs::recursive_directory_iterator
                             iterator(fs::path(projectPath), fs::directory_options::skip_permission_denied, ec),
                         end;
                         !ec && iterator != end; iterator.increment(ec))
                    {
                        const fs::directory_entry& entry = *iterator;
                        if (entry.is_directory(ec) && CScriptProjectLayout::IsIgnoredDirectory(entry.path()))
                        {
                            iterator.disable_recursion_pending();
                            continue;
                        }
                        if (ec || !entry.is_regular_file(ec))
                        {
                            ec.clear();
                            continue;
                        }
                        const std::string ext = entry.path().extension().string();
                        if (ext == ".cpp" || ext == ".hpp" || ext == ".h")
                        {
                            if (fs::last_write_time(entry.path(), ec) > dllWriteTime)
                            {
                                needsBuild = true;
                                break;
                            }
                        }
                    }
                }
            }

            bool loaded = false;
            if (!needsBuild && !activeDllPath.empty())
            {
                if (LoadScriptDll(activeDllPath.string()))
                {
                    if (HasRequiredScriptExports(m_Dll))
                    {
                        loaded = true;
                    }
                    else if (!isStandaloneRuntime)
                    {
                        UnloadScriptDll();
                        needsBuild = true;
                    }
                    else
                    {
                        loaded = true;
                    }
                }
            }

            if (!loaded && needsBuild && !isStandaloneRuntime)
            {
                std::string buildError;
                std::error_code removeEc;
                fs::remove(primaryDllPath, removeEc);
                fs::remove(namedDllPath, removeEc);

                if (BuildScriptDll(projectPath, gameName, buildError))
                {
                    if (!fs::is_regular_file(primaryDllPath, ec))
                    {
                        TraceLog(LogLevel::Error, "SCRIPT",
                                 "Script build succeeded but GameScripts.dll was not installed in the project");
                    }
                    else if (LoadScriptDll(primaryDllPath.string()))
                    {
                        if (HasRequiredScriptExports(m_Dll))
                        {
                            loaded = true;
                        }
                        else
                        {
                            UnloadScriptDll();
                            TraceLog(LogLevel::Error, "SCRIPT",
                                     "Freshly built script DLL is missing required callback exports");
                        }
                    }
                }
                else
                {
                    LogBuildErrors("Failed to build the scripts of '" + gameName + "'", buildError);
                }
            }
        }

        if (m_pActiveDll)
        {
            m_ImGuiLayer.Bind(*m_pActiveDll);
        }

        const size_t sceneEntityCount = scene.m_vEntities.size();
        StartEntityScripts(scene, 0, sceneEntityCount);

        FlushPendingDestroys(scene);
        m_IsPlaying = true;
    }

    void CScriptEngine::BeginImGuiFrame(const SScriptImGuiFrame& frame)
    {
        if (!m_IsPlaying)
        {
            return;
        }
        SScriptImGuiFrame activeFrame = frame;
        activeFrame.m_InputEnabled = frame.m_InputEnabled && m_ImGuiEnabled;
        m_ImGuiLayer.BeginFrame(activeFrame, static_cast<float>(GetFrameTime()));
    }

    void CScriptEngine::RenderImGui()
    {
        if (!m_IsPlaying || !m_ImGuiLayer.IsFrameOpen())
        {
            return;
        }
        if (!m_ImGuiEnabled)
        {
            m_ImGuiLayer.EndFrame();
            return;
        }
        if (m_pActiveScene)
        {
            CScene& scene = *m_pActiveScene;
            for (size_t i = 0; i < scene.m_vEntities.size(); ++i)
            {
                CScriptComponent* pScriptComp = scene.m_vEntities[i].GetScriptComponent();
                if (pScriptComp && pScriptComp->m_pInstance && pScriptComp->m_Enabled)
                {
                    CScriptCallGuard::Run(pScriptComp->m_pInstance, "OnImGui",
                                          [&]()
                                          {
                                              pScriptComp->m_pInstance->OnImGui();
                                          });
                }
            }
        }
        m_ImGuiLayer.Render();
    }

    void CScriptEngine::UpdatePlay(CScene& scene, float deltaTime)
    {
        if (!m_IsPlaying)
        {
            return;
        }

        m_pActiveScene = &scene;
        m_InUpdatePlay = true;
        ++m_TimerFrame;
        deltaTime = std::clamp(std::isfinite(deltaTime) ? deltaTime : 0.0f, 0.0f, 0.1f);
        s_ScriptDeltaTime = deltaTime;
        const float scaledDelta = deltaTime * s_ScriptTimeScale;
        s_ScriptAccumulatedTime += static_cast<double>(scaledDelta);

        const float fixedStep = std::max(0.001f, s_ScriptFixedDeltaTime);
        m_PhysicsWorld.SyncBeforeFixedSteps(scene);
        m_PhysicsWorld2D.SyncBeforeFixedSteps(scene);
        int fixedIterations = 0;
        constexpr int MAX_FIXED_STEPS_PER_FRAME = 8;
        m_FixedAccumulator =
            std::min(m_FixedAccumulator + scaledDelta, fixedStep * static_cast<float>(MAX_FIXED_STEPS_PER_FRAME));
        while (m_FixedAccumulator >= fixedStep && fixedIterations < MAX_FIXED_STEPS_PER_FRAME)
        {
            m_FixedAccumulator -= fixedStep;
            ++fixedIterations;
            for (size_t i = 0; i < scene.m_vEntities.size(); ++i)
            {
                CScriptComponent* pScriptComp = scene.m_vEntities[i].GetScriptComponent();
                if (pScriptComp && pScriptComp->m_pInstance && pScriptComp->m_Enabled)
                {
                    CScriptCallGuard::Run(pScriptComp->m_pInstance, "OnFixedUpdate",
                                          [&]()
                                          {
                                              pScriptComp->m_pInstance->OnFixedUpdate(fixedStep);
                                          });
                }
            }
            UpdateAnimators(scene, fixedStep, EAnimatorUpdateMode::ANIMATE_PHYSICS);

            std::vector<quark::physics::SPhysicsEvent> vPhysicsEvents;
            m_PhysicsWorld.Step(scene, fixedStep, vPhysicsEvents);

            const auto dispatchToEntity =
                [&](int targetId, int otherId, const quark::physics::SPhysicsEvent& ev, const Vec3& normalForTarget)
            {
                const int targetIdx = scene.FindEntityIndexById(targetId);
                const int otherIdx = scene.FindEntityIndexById(otherId);
                if (targetIdx < 0 || otherIdx < 0 || IsEntityPendingDestroy(targetId) ||
                    IsEntityPendingDestroy(otherId))
                {
                    return;
                }
                CEntity& targetEntity = scene.m_vEntities[static_cast<size_t>(targetIdx)];
                CScriptComponent* pScriptComp = targetEntity.GetScriptComponent();
                if (!pScriptComp || !pScriptComp->m_pInstance || !pScriptComp->m_Enabled)
                {
                    return;
                }
                CScriptEntity* pOtherWrapper =
                    GetOrCreateScriptEntityWrapper(scene.m_vEntities[static_cast<size_t>(otherIdx)]);
                if (!pOtherWrapper)
                {
                    return;
                }

                using quark::physics::EPhysicsEventType;
                CScriptCallGuard::Run(pScriptComp->m_pInstance, PhysicsCallbackName(ev.m_Type, false),
                                      [&]()
                                      {
                                          switch (ev.m_Type)
                                          {
                                              case EPhysicsEventType::COLLISION_ENTER:
                                                  pScriptComp->m_pInstance->OnCollisionEnter(
                                                      { pOtherWrapper, ev.m_Point, normalForTarget, ev.m_Penetration });
                                                  break;
                                              case EPhysicsEventType::COLLISION_STAY:
                                                  pScriptComp->m_pInstance->OnCollisionStay(
                                                      { pOtherWrapper, ev.m_Point, normalForTarget, ev.m_Penetration });
                                                  break;
                                              case EPhysicsEventType::COLLISION_EXIT:
                                                  pScriptComp->m_pInstance->OnCollisionExit(pOtherWrapper);
                                                  break;
                                              case EPhysicsEventType::TRIGGER_ENTER:
                                                  pScriptComp->m_pInstance->OnTriggerEnter(pOtherWrapper);
                                                  break;
                                              case EPhysicsEventType::TRIGGER_STAY:
                                                  pScriptComp->m_pInstance->OnTriggerStay(pOtherWrapper);
                                                  break;
                                              case EPhysicsEventType::TRIGGER_EXIT:
                                                  pScriptComp->m_pInstance->OnTriggerExit(pOtherWrapper);
                                                  break;
                                          }
                                      });
            };

            for (const quark::physics::SPhysicsEvent& ev : vPhysicsEvents)
            {
                dispatchToEntity(ev.m_EntityA, ev.m_EntityB, ev, ev.m_Normal * -1.0f);
                dispatchToEntity(ev.m_EntityB, ev.m_EntityA, ev, ev.m_Normal);
            }

            std::vector<quark::physics2d::SPhysicsEvent> vPhysicsEvents2D;
            m_PhysicsWorld2D.Step(scene, fixedStep, vPhysicsEvents2D);
            DispatchPhysicsEvents2D(scene, vPhysicsEvents2D);
        }

        const float interpAlpha = std::clamp(m_FixedAccumulator / fixedStep, 0.0f, 1.0f);
        m_PhysicsWorld.ApplyInterpolation(scene, interpAlpha, m_FixedAccumulator);
        m_PhysicsWorld2D.ApplyInterpolation(scene, interpAlpha, m_FixedAccumulator);

        for (size_t i = 0; i < scene.m_vEntities.size(); ++i)
        {
            CScriptComponent* pScriptComp = scene.m_vEntities[i].GetScriptComponent();
            if (pScriptComp && pScriptComp->m_pInstance && pScriptComp->m_Enabled)
            {
                CScriptCallGuard::Run(pScriptComp->m_pInstance, "OnUpdate",
                                      [&]()
                                      {
                                          pScriptComp->m_pInstance->OnUpdate(scaledDelta);
                                      });
            }
        }

        UpdateAnimators(scene, scaledDelta, EAnimatorUpdateMode::NORMAL);
        UpdateAnimators(scene, deltaTime, EAnimatorUpdateMode::UNSCALED_TIME);

        UpdateTimers(scaledDelta, deltaTime);
        m_Tweens.Update(scaledDelta, deltaTime,
                        [this](IScript* pOwner)
                        {
                            return m_PendingDestroyScripts.count(pOwner) == 0;
                        });
        UpdateDebugDraw(deltaTime);

        for (size_t i = 0; i < scene.m_vEntities.size(); ++i)
        {
            CScriptComponent* pScriptComp = scene.m_vEntities[i].GetScriptComponent();
            if (pScriptComp && pScriptComp->m_pInstance && pScriptComp->m_Enabled)
            {
                CScriptCallGuard::Run(pScriptComp->m_pInstance, "OnLateUpdate",
                                      [&]()
                                      {
                                          pScriptComp->m_pInstance->OnLateUpdate(scaledDelta);
                                      });
            }
        }

        m_InUpdatePlay = false;
        if (s_DiscardMouseDeltaFrames > 0)
        {
            --s_DiscardMouseDeltaFrames;
        }
        quark::CAudioSystem::Get().Update(scene, deltaTime);
        quark::CParticleSystem::Get().Update(scene, m_PhysicsWorld.GetGravity(), scaledDelta);
        FlushPendingDestroys(scene);
        FlushPendingSceneLoad(scene);
        scene.BumpTransformRevision();
    }

    void CScriptEngine::DispatchPhysicsEvents2D(CScene& scene,
                                                const std::vector<quark::physics2d::SPhysicsEvent>& vEvents)
    {
        const auto dispatch = [&](int targetId, int otherId, const quark::physics2d::SPhysicsEvent& event, float side)
        {
            const int targetIndex = scene.FindEntityIndexById(targetId);
            const int otherIndex = scene.FindEntityIndexById(otherId);
            if (targetIndex < 0 || otherIndex < 0 || IsEntityPendingDestroy(targetId) ||
                IsEntityPendingDestroy(otherId))
            {
                return;
            }
            const CScriptComponent* pScript = scene.m_vEntities[static_cast<size_t>(targetIndex)].GetScriptComponent();
            if (!pScript || !pScript->m_pInstance || !pScript->m_Enabled)
            {
                return;
            }
            CScriptEntity* pOther = GetOrCreateScriptEntityWrapper(scene.m_vEntities[static_cast<size_t>(otherIndex)]);
            if (!pOther)
            {
                return;
            }
            IScript& script = *pScript->m_pInstance;
            const SCollisionInfo2D collision = { pOther, event.m_Point, event.m_Normal * side,
                                                 event.m_RelativeVelocity * -side, event.m_Impulse };
            CScriptCallGuard::Run(&script, PhysicsCallbackName(event.m_Type, true),
                                  [&]()
                                  {
                                      using quark::physics::EPhysicsEventType;
                                      switch (event.m_Type)
                                      {
                                          case EPhysicsEventType::COLLISION_ENTER:
                                              script.OnCollisionEnter2D(collision);
                                              break;
                                          case EPhysicsEventType::COLLISION_STAY:
                                              script.OnCollisionStay2D(collision);
                                              break;
                                          case EPhysicsEventType::COLLISION_EXIT:
                                              script.OnCollisionExit2D(pOther);
                                              break;
                                          case EPhysicsEventType::TRIGGER_ENTER:
                                              script.OnTriggerEnter2D(pOther);
                                              break;
                                          case EPhysicsEventType::TRIGGER_STAY:
                                              script.OnTriggerStay2D(pOther);
                                              break;
                                          case EPhysicsEventType::TRIGGER_EXIT:
                                              script.OnTriggerExit2D(pOther);
                                              break;
                                      }
                                  });
        };
        for (const quark::physics2d::SPhysicsEvent& event : vEvents)
        {
            dispatch(event.m_EntityA, event.m_EntityB, event, -1.0f);
            if (event.m_BodyA != event.m_EntityA)
            {
                dispatch(event.m_BodyA, event.m_EntityB, event, -1.0f);
            }
            dispatch(event.m_EntityB, event.m_EntityA, event, 1.0f);
            if (event.m_BodyB != event.m_EntityB)
            {
                dispatch(event.m_BodyB, event.m_EntityA, event, 1.0f);
            }
        }
    }

    void CScriptEngine::StopPlay(CScene& scene)
    {
        if (!m_IsPlaying)
        {
            return;
        }

        for (auto& entity : scene.m_vEntities)
        {
            CScriptComponent* pScriptComp = entity.GetScriptComponent();
            if (pScriptComp && pScriptComp->m_pInstance)
            {
                CScriptCallGuard::Run(pScriptComp->m_pInstance, "OnDestroy",
                                      [&]()
                                      {
                                          pScriptComp->m_pInstance->OnDestroy();
                                      });
                DestroyScript(pScriptComp->m_ScriptName, pScriptComp->m_pInstance);
                pScriptComp->m_pInstance = nullptr;
                pScriptComp->m_pScriptEntity.reset();
            }
        }

        CScriptCallGuard::RemoveFaultHandlers();
        m_ImGuiLayer.Unbind();
        quark::CLocalization::Get().SetLanguage(m_LanguageBeforePlay);
        SetCursorLocked(false);
        quark::CAudioSystem::Get().StopAll(scene);
        quark::CParticleSystem::Get().StopAll(scene);
        m_PhysicsWorld.Reset();
        m_PhysicsWorld2D.Reset();
        for (auto& entity : scene.m_vEntities)
        {
            if (CRigidbodyComponent* pBody = entity.GetRigidbodyComponent())
            {
                pBody->ResetRuntimeState();
            }
            if (CRigidbody2DComponent* pBody = entity.Get<CRigidbody2DComponent>())
            {
                pBody->ResetRuntimeState();
            }
        }
        s_ScriptTimeScale = 1.0f;
        s_DiscardMouseDeltaFrames = 0;
        ResetEntityWrappers();
        m_vPendingDestroyIds.clear();
        m_PendingDestroyScripts.clear();
        m_pCurrentScript = nullptr;
        ClearAllTimers();
        ClearEvents();
        ClearUiClickListeners();
        quark::CConsoleCommands::Get().RemoveScriptEntries();
        m_Tweens.Clear();
        m_ShownWarnings.clear();
        ClearDebugDraw();
        m_QuitRequested = false;
        m_RequestedWindowMode = EWindowMode::WINDOWED;
        m_PlayerPrefs.Save();
        m_vPendingSceneRequests.clear();
        m_SceneLoader.Clear();
        m_vAdditiveScenes.clear();
        m_DontDestroyEntityIds.clear();
        ClearPersistentData();
        m_OnSceneLoaded = nullptr;
        m_RestoreEntity = nullptr;
        m_InUpdatePlay = false;
        m_pActiveScene = nullptr;
        m_FixedAccumulator = 0.0f;

        UnloadScriptDll();
        m_pActiveDll = &m_Dll;
        m_IsPlaying = false;
    }

    void CScriptEngine::FillLogContext(SScriptLogEntry& entry) const
    {
        if (m_pCurrentCallback)
        {
            entry.m_Callback = m_pCurrentCallback;
        }
        if (!m_pCurrentScript || !m_pCurrentScript->m_Entity)
        {
            return;
        }
        const CEntity* pEntity = m_pCurrentScript->m_Entity->GetRawEntity();
        if (!pEntity)
        {
            return;
        }
        entry.m_EntityId = pEntity->m_Id;
        entry.m_EntityName = pEntity->m_Name;
        if (const CScriptComponent* pScript = pEntity->GetScriptComponent())
        {
            entry.m_ScriptName = pScript->m_ScriptName;
        }
    }

    void CScriptEngine::AddLogEntry(SScriptLogEntry entry, bool emitToTraceLog)
    {
        static thread_local bool s_InLogMessage = false;
        if (s_InLogMessage)
        {
            return;
        }
        s_InLogMessage = true;

        const EScriptLogLevel level = entry.m_Level;
        const std::string message = emitToTraceLog ? entry.m_Message : std::string();
        entry.m_Timestamp = s_ScriptAccumulatedTime;
        {
            std::lock_guard<std::mutex> lock(m_LogMutex);
            entry.m_Id = m_NextLogId++;
            m_Logs.push_back(std::move(entry));
            while (m_Logs.size() > m_LogLimit)
            {
                m_Logs.pop_front();
            }
        }

        if (emitToTraceLog)
        {
            LogLevel coreLevel = LogLevel::Info;
            if (level == EScriptLogLevel::WARNING)
            {
                coreLevel = LogLevel::Warn;
            }
            else if (level == EScriptLogLevel::ERR)
            {
                coreLevel = LogLevel::Error;
            }
            TraceLog(coreLevel, "SCRIPT", message.c_str());
        }

        s_InLogMessage = false;
    }

    void CScriptEngine::LogMessage(EScriptLogLevel level, const std::string& message, bool emitToTraceLog)
    {
        SScriptLogEntry entry;
        entry.m_Level = level;
        entry.m_Message = message;
        FillLogContext(entry);
        AddLogEntry(std::move(entry), emitToTraceLog);
    }

    std::shared_ptr<CScriptStackTrace>
    CScriptEngine::MakeStackTrace(const std::vector<std::uintptr_t>& vAddresses) const
    {
        if (!m_pScriptDebugInfo || m_ScriptImageBase == 0)
        {
            return nullptr;
        }
        std::vector<std::uint64_t> vOffsets;
        for (const std::uintptr_t address : vAddresses)
        {
            if (CScriptCallGuard::GetImageBase(reinterpret_cast<const void*>(address)) == m_ScriptImageBase)
            {
                vOffsets.push_back(address - m_ScriptImageBase);
            }
        }
        return vOffsets.empty() ? nullptr
                                : std::make_shared<CScriptStackTrace>(m_pScriptDebugInfo, std::move(vOffsets));
    }

    void CScriptEngine::DisableFailedScript(IScript* pScript)
    {
        if (!pScript)
        {
            return;
        }
        if (m_pActiveScene)
        {
            for (CEntity& entity : m_pActiveScene->m_vEntities)
            {
                CScriptComponent* pScriptComp = entity.GetScriptComponent();
                if (pScriptComp && pScriptComp->m_pInstance == pScript)
                {
                    pScriptComp->m_Enabled = false;
                }
            }
        }
        CancelOwnerTimers(pScript);
        StopOwnerCoroutines(pScript);
        UnsubscribeOwnerEvents(pScript);
        m_Tweens.KillOwner(pScript);
        RemoveOwnerUiClickListeners(pScript);
    }

    void CScriptEngine::HandleScriptFailure(IScript* pScript, const SScriptFailure& failure)
    {
        SScriptLogEntry entry;
        entry.m_Level = EScriptLogLevel::ERR;
        entry.m_Message = failure.m_Message;
        if (m_pCurrentCallback)
        {
            entry.m_Message += std::string(" in ") + m_pCurrentCallback;
        }
        if (const std::shared_ptr<CScriptStackTrace> pTrace = MakeStackTrace(failure.m_vAddresses))
        {
            for (const SScriptStackFrame& frame : pTrace->GetFrames())
            {
                if (frame.m_Line > 0)
                {
                    entry.m_SourceFile = frame.m_File;
                    entry.m_SourceLine = frame.m_Line;
                    break;
                }
            }
            const std::string stackText = pTrace->Format();
            if (!stackText.empty())
            {
                entry.m_Message += '\n' + stackText;
            }
        }
        FillLogContext(entry);
        if (failure.m_Kind == EScriptFailureKind::FAULT)
        {
            entry.m_Message += "\nThe script is disabled until Play mode restarts.";
            DisableFailedScript(pScript);
        }
        AddLogEntry(std::move(entry), true);
    }

    void CScriptEngine::LogBuildErrors(const std::string& summary, const std::string& buildOutput)
    {
        const std::vector<SScriptBuildDiagnostic> vDiagnostics = CScriptBuildDiagnostics::Parse(buildOutput);
        if (!CScriptBuildDiagnostics::HasErrors(vDiagnostics))
        {
            LogMessage(EScriptLogLevel::ERR, summary + ": " + buildOutput);
            return;
        }
        LogMessage(EScriptLogLevel::ERR, summary);
        for (const SScriptBuildDiagnostic& diagnostic : vDiagnostics)
        {
            SScriptLogEntry entry;
            entry.m_Level = diagnostic.m_IsError ? EScriptLogLevel::ERR : EScriptLogLevel::WARNING;
            entry.m_SourceFile = diagnostic.m_File;
            entry.m_SourceLine = diagnostic.m_Line;
            if (!diagnostic.m_File.empty() && diagnostic.m_Line > 0)
            {
                entry.m_Message =
                    fs::path(diagnostic.m_File).filename().string() + ":" + std::to_string(diagnostic.m_Line) + ": ";
            }
            entry.m_Message += diagnostic.m_Message;
            AddLogEntry(std::move(entry), true);
        }
    }

    void CScriptEngine::LogMessageAt(EScriptLogLevel level, const std::string& message, const char* pSourceFile,
                                     int sourceLine)
    {
        SScriptLogEntry entry;
        entry.m_Level = level;
        entry.m_Message = message;
        if (pSourceFile)
        {
            entry.m_SourceFile = pSourceFile;
            entry.m_SourceLine = sourceLine;
        }
        if (level == EScriptLogLevel::ERR && m_pScriptDebugInfo)
        {
            entry.m_pStackTrace = MakeStackTrace(CScriptCallGuard::CaptureStack());
            if (entry.m_pStackTrace && pSourceFile)
            {
                entry.m_pStackTrace->SetCallSite(entry.m_SourceFile, sourceLine);
            }
        }
        FillLogContext(entry);
        AddLogEntry(std::move(entry), true);
    }

    std::vector<SScriptLogEntry> CScriptEngine::GetLogs() const
    {
        std::lock_guard<std::mutex> lock(m_LogMutex);
        return std::vector<SScriptLogEntry>(m_Logs.begin(), m_Logs.end());
    }

    std::uint64_t CScriptEngine::CopyLogsAfter(std::uint64_t lastId, std::vector<SScriptLogEntry>& vOut) const
    {
        std::lock_guard<std::mutex> lock(m_LogMutex);
        auto it = std::upper_bound(m_Logs.begin(), m_Logs.end(), lastId,
                                   [](std::uint64_t id, const SScriptLogEntry& entry)
                                   {
                                       return id < entry.m_Id;
                                   });
        vOut.insert(vOut.end(), it, m_Logs.end());
        return m_LogEpoch;
    }

    void CScriptEngine::ClearLogs()
    {
        std::lock_guard<std::mutex> lock(m_LogMutex);
        m_Logs.clear();
        ++m_LogEpoch;
    }

    void CScriptEngine::SetLogLimit(size_t limit)
    {
        std::lock_guard<std::mutex> lock(m_LogMutex);
        m_LogLimit = std::max<size_t>(limit, 1);
        while (m_Logs.size() > m_LogLimit)
        {
            m_Logs.pop_front();
        }
    }

    size_t CScriptEngine::GetLogLimit() const
    {
        std::lock_guard<std::mutex> lock(m_LogMutex);
        return m_LogLimit;
    }

    void CScriptEngine::RefreshAvailableScripts(const std::string& projectPath)
    {
        m_vAvailableScripts = CScriptHeaderParser::ScanProjectScripts(projectPath);
    }

    std::string CScriptEngine::FindScriptHeaderPath(const std::string& scriptName) const
    {
        for (const auto& info : m_vAvailableScripts)
        {
            if (info.m_ClassName == scriptName)
            {
                return info.m_HeaderPath;
            }
        }
        return "";
    }

    std::string CScriptEngine::ResolveSceneFilePath(const std::string& scenePath) const
    {
        if (scenePath.empty())
        {
            return "";
        }

        std::error_code ec;
        auto tryCandidate = [&](const fs::path& candidate) -> std::string
        {
            if (fs::is_regular_file(candidate, ec))
            {
                return candidate.string();
            }
            if (!candidate.has_extension())
            {
                fs::path withJson = candidate;
                withJson.replace_extension(".json");
                if (fs::is_regular_file(withJson, ec))
                {
                    return withJson.string();
                }
            }
            return "";
        };

        if (std::string direct = tryCandidate(fs::path(scenePath)); !direct.empty())
        {
            return direct;
        }

        if (!m_ActiveProjectPath.empty())
        {
            const fs::path projectRoot(m_ActiveProjectPath);
            for (const fs::path& candidate :
                 { projectRoot / scenePath, projectRoot / "resources" / scenePath, projectRoot / "scenes" / scenePath })
            {
                if (std::string found = tryCandidate(candidate); !found.empty())
                {
                    return found;
                }
            }
        }

        for (const fs::path& candidate :
             { fs::current_path() / scenePath, fs::current_path() / "resources" / scenePath })
        {
            if (std::string found = tryCandidate(candidate); !found.empty())
            {
                return found;
            }
        }

        return "";
    }

    void CScriptEngine::UpdateActiveSceneIdentity(const std::string& resolvedScenePath)
    {
        if (resolvedScenePath.empty())
        {
            m_ActiveScenePath.clear();
            m_ActiveSceneName.clear();
            return;
        }

        m_ActiveSceneName = fs::path(resolvedScenePath).stem().string();
        m_ActiveScenePath = MakeSceneDisplayPath(resolvedScenePath);
    }

    std::string CScriptEngine::MakeSceneDisplayPath(const std::string& resolvedScenePath) const
    {
        const fs::path scenePath(resolvedScenePath);
        if (!m_ActiveProjectPath.empty())
        {
            std::error_code ec;
            const fs::path relative = fs::relative(scenePath, fs::path(m_ActiveProjectPath), ec);
            if (!ec && !relative.empty() && relative.string().rfind("..", 0) != 0)
            {
                return relative.generic_string();
            }
        }
        return scenePath.generic_string();
    }

    bool CScriptEngine::RequestLoadScene(const std::string& scenePath)
    {
        return SubmitSceneRequest({ ESceneRequestType::LOAD_SINGLE, scenePath });
    }

    bool CScriptEngine::RequestLoadSceneAdditive(const std::string& scenePath)
    {
        return SubmitSceneRequest({ ESceneRequestType::LOAD_ADDITIVE, scenePath });
    }

    bool CScriptEngine::RequestUnloadScene(const std::string& scenePath)
    {
        const std::string displayPath = MakeSceneDisplayPath(ResolveSceneFilePath(scenePath));
        const bool isLoaded = std::any_of(m_vAdditiveScenes.begin(), m_vAdditiveScenes.end(),
                                          [&displayPath](const SAdditiveScene& loaded)
                                          {
                                              return loaded.m_Path == displayPath;
                                          });
        if (!isLoaded)
        {
            LogMessage(EScriptLogLevel::WARNING,
                       "SceneManager::UnloadScene: '" + scenePath + "' is not an additively loaded scene");
            return false;
        }
        return SubmitSceneRequest({ ESceneRequestType::UNLOAD, scenePath });
    }

    std::uint64_t CScriptEngine::RequestLoadSceneAsync(const std::string& scenePath, ESceneLoadMode mode)
    {
        const std::string resolved = m_pActiveScene ? ResolveSceneFilePath(scenePath) : "";
        if (resolved.empty())
        {
            LogMessage(EScriptLogLevel::ERR, "SceneManager: scene not found '" + scenePath + "'");
            return 0;
        }
        return m_SceneLoader.Start(resolved, mode, m_pActiveScene->m_pComponentRegistry);
    }

    const char* CScriptEngine::GetLoadedScenePath(int index) const
    {
        if (index == 0 && !m_ActiveScenePath.empty())
        {
            return m_ActiveScenePath.c_str();
        }
        const size_t additiveIndex = static_cast<size_t>(index) - 1;
        return index > 0 && additiveIndex < m_vAdditiveScenes.size() ? m_vAdditiveScenes[additiveIndex].m_Path.c_str()
                                                                     : nullptr;
    }

    bool CScriptEngine::SubmitSceneRequest(SSceneRequest request)
    {
        if (!m_pActiveScene || request.m_Path.empty())
        {
            return false;
        }
        const std::string resolved = ResolveSceneFilePath(request.m_Path);
        if (resolved.empty())
        {
            LogMessage(EScriptLogLevel::ERR, "SceneManager: scene not found '" + request.m_Path + "'");
            return false;
        }
        request.m_Path = resolved;
        if (!m_InUpdatePlay && !m_pCurrentScript)
        {
            return ExecuteSceneRequest(*m_pActiveScene, request);
        }
        if (request.m_Type == ESceneRequestType::LOAD_SINGLE)
        {
            m_vPendingSceneRequests.clear();
        }
        m_vPendingSceneRequests.push_back(std::move(request));
        return true;
    }

    bool CScriptEngine::ReloadActiveScene()
    {
        if (m_ActiveScenePath.empty())
        {
            return false;
        }
        return RequestLoadScene(m_ActiveScenePath);
    }

    void CScriptEngine::RequestDestroyEntity(int entityId)
    {
        if (!m_pActiveScene || entityId < 0)
        {
            return;
        }
        CScene& scene = *m_pActiveScene;
        const int entityIndex = scene.FindEntityIndexById(entityId);
        if (entityIndex < 0)
        {
            return;
        }
        if (!m_InUpdatePlay && !m_pCurrentScript)
        {
            DestroyEntitiesNow(scene, { entityId });
            return;
        }
        if (IsEntityPendingDestroy(entityId))
        {
            return;
        }
        m_vPendingDestroyIds.push_back(entityId);
        for (int index : CollectEntitySubtree(scene, { entityIndex }))
        {
            CEntity& entity = scene.m_vEntities[static_cast<size_t>(index)];
            SetEntityComponentsEnabled(&entity, false);
            if (CScriptComponent* pScriptComp = entity.GetScriptComponent(); pScriptComp && pScriptComp->m_pInstance)
            {
                m_PendingDestroyScripts.insert(pScriptComp->m_pInstance);
            }
        }
    }

    bool CScriptEngine::IsEntityPendingDestroy(int entityId) const
    {
        return std::find(m_vPendingDestroyIds.begin(), m_vPendingDestroyIds.end(), entityId) !=
            m_vPendingDestroyIds.end();
    }

    void CScriptEngine::FlushPendingDestroys(CScene& scene)
    {
        constexpr int MAX_FLUSH_PASSES = 16;
        for (int pass = 0; pass < MAX_FLUSH_PASSES && !m_vPendingDestroyIds.empty(); ++pass)
        {
            const std::vector<int> vEntityIds = std::move(m_vPendingDestroyIds);
            m_vPendingDestroyIds.clear();
            DestroyEntitiesNow(scene, vEntityIds);
        }
        m_vPendingDestroyIds.clear();
        m_PendingDestroyScripts.clear();
    }

    void CScriptEngine::DestroyEntitiesNow(CScene& scene, const std::vector<int>& vEntityIds)
    {
        std::vector<int> vRootIndices;
        for (int entityId : vEntityIds)
        {
            const int entityIndex = scene.FindEntityIndexById(entityId);
            if (entityIndex >= 0)
            {
                vRootIndices.push_back(entityIndex);
            }
        }
        std::vector<int> vEraseIndices = CollectEntitySubtree(scene, vRootIndices);
        if (vEraseIndices.empty())
        {
            return;
        }
        std::sort(vEraseIndices.begin(), vEraseIndices.end());

        for (int index : vEraseIndices)
        {
            CScriptComponent* pScriptComp = scene.m_vEntities[static_cast<size_t>(index)].GetScriptComponent();
            if (!pScriptComp || !pScriptComp->m_pInstance)
            {
                continue;
            }
            IScript* pInstance = pScriptComp->m_pInstance;
            {
                CScriptCallGuard::Run(pInstance, "OnDestroy",
                                      [&]()
                                      {
                                          pInstance->OnDestroy();
                                      });
            }
            pScriptComp = scene.m_vEntities[static_cast<size_t>(index)].GetScriptComponent();
            if (pScriptComp && pScriptComp->m_pInstance == pInstance)
            {
                DestroyScript(pScriptComp->m_ScriptName, pInstance);
                pScriptComp->m_pInstance = nullptr;
                RetireWrapper(pScriptComp->m_pScriptEntity);
            }
        }

        std::vector<bool> vErase(scene.m_vEntities.size(), false);
        for (int index : vEraseIndices)
        {
            vErase[static_cast<size_t>(index)] = true;
        }

        std::unordered_map<int, int> oldIdToNewId;
        std::vector<CEntity> vKept;
        vKept.reserve(scene.m_vEntities.size() - vEraseIndices.size());
        for (size_t index = 0; index < scene.m_vEntities.size(); ++index)
        {
            if (vErase[index])
            {
                quark::ReleaseEntityResources(scene.m_vEntities[index]);
                continue;
            }
            oldIdToNewId[scene.m_vEntities[index].m_Id] = static_cast<int>(vKept.size());
            vKept.push_back(std::move(scene.m_vEntities[index]));
        }
        scene.m_vEntities = std::move(vKept);

        for (size_t index = 0; index < scene.m_vEntities.size(); ++index)
        {
            CEntity& entity = scene.m_vEntities[index];
            entity.m_Id = static_cast<int>(index);
            if (entity.m_ParentId >= 0)
            {
                const auto it = oldIdToNewId.find(entity.m_ParentId);
                entity.m_ParentId = it != oldIdToNewId.end() ? it->second : -1;
            }
        }

        RemapEntityIds(scene.m_vEntities, oldIdToNewId);

        std::unordered_set<int> remappedDontDestroy;
        for (int entityId : m_DontDestroyEntityIds)
        {
            const auto it = oldIdToNewId.find(entityId);
            if (it != oldIdToNewId.end())
            {
                remappedDontDestroy.insert(it->second);
            }
        }
        m_DontDestroyEntityIds = std::move(remappedDontDestroy);

        std::vector<int> vRemappedPending;
        for (int entityId : m_vPendingDestroyIds)
        {
            const auto it = oldIdToNewId.find(entityId);
            if (it != oldIdToNewId.end())
            {
                vRemappedPending.push_back(it->second);
            }
        }
        m_vPendingDestroyIds = std::move(vRemappedPending);

        m_PhysicsWorld.RemapEntityIds(oldIdToNewId);
        m_PhysicsWorld2D.RemapEntityIds(oldIdToNewId);
        RemapEntityWrappers(oldIdToNewId);
        RemapUiClickListeners(oldIdToNewId);
        RefreshSceneScriptEntityPointers(scene);
        scene.m_Selected = -1;
        scene.m_vSelectedEntities.clear();
        scene.BumpTransformRevision();
    }

    void CScriptEngine::FlushPendingSceneLoad(CScene& scene)
    {
        constexpr float PREPARE_SECONDS_PER_FRAME = 0.004f;
        const std::vector<SSceneRequest> vRequests = std::move(m_vPendingSceneRequests);
        m_vPendingSceneRequests.clear();
        for (const SSceneRequest& request : vRequests)
        {
            ExecuteSceneRequest(scene, request);
        }
        for (const std::string& error : m_SceneLoader.Update(m_RestoreEntity, PREPARE_SECONDS_PER_FRAME))
        {
            LogMessage(EScriptLogLevel::ERR, error);
        }
        while (std::optional<CScriptSceneLoader::SLoadedScene> loaded = m_SceneLoader.TakeReady())
        {
            if (loaded->m_Mode == ESceneLoadMode::SINGLE)
            {
                ReplaceScene(scene, loaded->m_Scene, loaded->m_Path);
            }
            else
            {
                AppendScene(scene, loaded->m_Scene, loaded->m_Path);
            }
        }
    }

    bool CScriptEngine::ExecuteSceneRequest(CScene& scene, const SSceneRequest& request)
    {
        if (request.m_Type == ESceneRequestType::UNLOAD)
        {
            return UnloadAdditiveScene(scene, MakeSceneDisplayPath(request.m_Path));
        }
        CScene loadedScene;
        loadedScene.m_pComponentRegistry = scene.m_pComponentRegistry;
        std::string error;
        if (!CScriptSceneLoader::Load(request.m_Path, m_RestoreEntity, loadedScene, error))
        {
            LogMessage(EScriptLogLevel::ERR, "Cannot load the scene '" + request.m_Path + "': " + error);
            return false;
        }
        if (request.m_Type == ESceneRequestType::LOAD_ADDITIVE)
        {
            AppendScene(scene, loadedScene, request.m_Path);
        }
        else
        {
            ReplaceScene(scene, loadedScene, request.m_Path);
        }
        return true;
    }

    void CScriptEngine::RemapEntityIds(std::vector<CEntity>& vEntities,
                                       const std::unordered_map<int, int>& oldIdToNewId)
    {
        for (CEntity& entity : vEntities)
        {
            entity.m_pComponents->ForEachEntityReference(
                [&oldIdToNewId](int& entityId)
                {
                    const auto iterator = oldIdToNewId.find(entityId);
                    entityId = iterator != oldIdToNewId.end() ? iterator->second : -1;
                });
        }
    }

    void CScriptEngine::AppendScene(CScene& scene, CScene& loadedScene, const std::string& resolvedScenePath)
    {
        FlushPendingDestroys(scene);
        const int sceneId = m_NextAdditiveSceneId++;
        const int baseIndex = static_cast<int>(scene.m_vEntities.size());
        const int entityCount = static_cast<int>(loadedScene.m_vEntities.size());
        const auto remap = [baseIndex, entityCount](int& entityId)
        {
            entityId = entityId >= 0 && entityId < entityCount ? baseIndex + entityId : -1;
        };
        scene.m_vEntities.reserve(scene.m_vEntities.size() + loadedScene.m_vEntities.size());
        for (CEntity& entity : loadedScene.m_vEntities)
        {
            remap(entity.m_Id);
            remap(entity.m_ParentId);
            entity.m_pComponents->ForEachEntityReference(remap);
            entity.m_LoadedSceneId = sceneId;
            scene.m_vEntities.push_back(std::move(entity));
        }
        loadedScene.m_vEntities.clear();
        m_vAdditiveScenes.push_back({ sceneId, MakeSceneDisplayPath(resolvedScenePath) });
        scene.MarkHierarchyDirty();
        RefreshSceneScriptEntityPointers(scene);
        StartEntityScripts(scene, static_cast<size_t>(baseIndex), static_cast<size_t>(baseIndex + entityCount));
        FlushPendingDestroys(scene);
        scene.BumpTransformRevision();
        LogMessage(EScriptLogLevel::INFO, "Added scene: " + MakeSceneDisplayPath(resolvedScenePath));
    }

    bool CScriptEngine::UnloadAdditiveScene(CScene& scene, const std::string& displayPath)
    {
        const auto iterator = std::find_if(m_vAdditiveScenes.begin(), m_vAdditiveScenes.end(),
                                           [&displayPath](const SAdditiveScene& loaded)
                                           {
                                               return loaded.m_Path == displayPath;
                                           });
        if (iterator == m_vAdditiveScenes.end())
        {
            return false;
        }
        const int sceneId = iterator->m_Id;
        m_vAdditiveScenes.erase(iterator);
        FlushPendingDestroys(scene);

        std::vector<int> vPersistentRoots;
        for (int entityId : m_DontDestroyEntityIds)
        {
            vPersistentRoots.push_back(scene.FindEntityIndexById(entityId));
        }
        for (int index : CollectEntitySubtree(scene, vPersistentRoots))
        {
            scene.m_vEntities[static_cast<size_t>(index)].m_LoadedSceneId = 0;
        }
        for (int index : vPersistentRoots)
        {
            if (index < 0)
            {
                continue;
            }
            CEntity& entity = scene.m_vEntities[static_cast<size_t>(index)];
            const int parentIndex = scene.FindEntityIndexById(entity.m_ParentId);
            if (parentIndex >= 0 && scene.m_vEntities[static_cast<size_t>(parentIndex)].m_LoadedSceneId == sceneId)
            {
                entity.m_ParentId = -1;
            }
        }
        std::vector<int> vDestroyedIds;
        for (const CEntity& entity : scene.m_vEntities)
        {
            if (entity.m_LoadedSceneId == sceneId)
            {
                vDestroyedIds.push_back(entity.m_Id);
            }
        }
        scene.MarkHierarchyDirty();
        DestroyEntitiesNow(scene, vDestroyedIds);
        FlushPendingDestroys(scene);
        LogMessage(EScriptLogLevel::INFO, "Unloaded scene: " + displayPath);
        return true;
    }

    void CScriptEngine::ReplaceScene(CScene& scene, CScene& loadedScene, const std::string& resolvedScenePath)
    {
        FlushPendingDestroys(scene);

        std::unordered_set<int> survivingIndices;
        std::vector<int> vQueue;
        for (size_t i = 0; i < scene.m_vEntities.size(); ++i)
        {
            if (m_DontDestroyEntityIds.count(scene.m_vEntities[i].m_Id) > 0)
            {
                const int idx = static_cast<int>(i);
                if (survivingIndices.insert(idx).second)
                {
                    vQueue.push_back(idx);
                }
            }
        }
        for (size_t q = 0; q < vQueue.size(); ++q)
        {
            const int parentIdx = vQueue[q];
            const int parentId = scene.m_vEntities[static_cast<size_t>(parentIdx)].m_Id;
            for (size_t i = 0; i < scene.m_vEntities.size(); ++i)
            {
                const int childIdx = static_cast<int>(i);
                if (scene.m_vEntities[i].m_ParentId == parentIdx || scene.m_vEntities[i].m_ParentId == parentId)
                {
                    if (survivingIndices.insert(childIdx).second)
                    {
                        vQueue.push_back(childIdx);
                    }
                }
            }
        }

        for (size_t i = 0; i < scene.m_vEntities.size(); ++i)
        {
            if (survivingIndices.count(static_cast<int>(i)) > 0)
            {
                continue;
            }
            if (CScriptComponent* pScriptComp = scene.m_vEntities[i].GetScriptComponent())
            {
                if (pScriptComp->m_pInstance)
                {
                    CScriptCallGuard::Run(pScriptComp->m_pInstance, "OnDestroy",
                                          [&]()
                                          {
                                              pScriptComp->m_pInstance->OnDestroy();
                                          });
                    DestroyScript(pScriptComp->m_ScriptName, pScriptComp->m_pInstance);
                    pScriptComp->m_pInstance = nullptr;
                    RetireWrapper(pScriptComp->m_pScriptEntity);
                }
            }
        }

        std::vector<CEntity> vSurvivingEntities;
        std::vector<int> vSurvivingOldIndices;
        std::vector<int> vSurvivingOldIds;
        std::vector<int> vSurvivingOldParents;
        vSurvivingEntities.reserve(survivingIndices.size());

        for (size_t i = 0; i < scene.m_vEntities.size(); ++i)
        {
            if (survivingIndices.count(static_cast<int>(i)) > 0)
            {
                vSurvivingOldIndices.push_back(static_cast<int>(i));
                vSurvivingOldIds.push_back(scene.m_vEntities[i].m_Id);
                vSurvivingOldParents.push_back(scene.m_vEntities[i].m_ParentId);
                vSurvivingEntities.push_back(std::move(scene.m_vEntities[i]));
                continue;
            }
            quark::ReleaseEntityResources(scene.m_vEntities[i]);
        }

        m_vAdditiveScenes.clear();
        const size_t newSceneEntityCount = loadedScene.m_vEntities.size();
        scene.m_vEntities = std::move(loadedScene.m_vEntities);
        scene.m_Fog = loadedScene.m_Fog;
        scene.m_Selected = -1;
        scene.m_vSelectedEntities.clear();
        m_PhysicsWorld.Reset();
        m_PhysicsWorld2D.Reset();

        for (size_t i = 0; i < scene.m_vEntities.size(); ++i)
        {
            scene.m_vEntities[i].m_Id = static_cast<int>(i);
            if (CRigidbodyComponent* pBody = scene.m_vEntities[i].GetRigidbodyComponent())
            {
                pBody->ResetRuntimeState();
            }
            if (CRigidbody2DComponent* pBody = scene.m_vEntities[i].Get<CRigidbody2DComponent>())
            {
                pBody->ResetRuntimeState();
            }
        }

        if (m_OnSceneLoaded)
        {
            m_OnSceneLoaded(scene);
        }

        std::unordered_map<int, int> oldIndexToNewIndex;
        std::unordered_set<int> newDontDestroyIds;
        for (size_t k = 0; k < vSurvivingEntities.size(); ++k)
        {
            const int newIdx = static_cast<int>(newSceneEntityCount + k);
            oldIndexToNewIndex[vSurvivingOldIndices[k]] = newIdx;
            if (m_DontDestroyEntityIds.count(vSurvivingOldIds[k]) > 0)
            {
                newDontDestroyIds.insert(newIdx);
            }
            vSurvivingEntities[k].m_Id = newIdx;
            vSurvivingEntities[k].m_LoadedSceneId = 0;
            if (CLightComponent* pLight = vSurvivingEntities[k].GetLightComponent())
            {
                pLight->ResetRuntimeState();
            }
            if (CRigidbodyComponent* pBody = vSurvivingEntities[k].GetRigidbodyComponent())
            {
                pBody->ResetRuntimeState();
            }
            if (CRigidbody2DComponent* pBody = vSurvivingEntities[k].Get<CRigidbody2DComponent>())
            {
                pBody->ResetRuntimeState();
            }
        }

        std::unordered_map<int, int> oldIdToNewId;
        for (size_t k = 0; k < vSurvivingEntities.size(); ++k)
        {
            const auto parent = oldIndexToNewIndex.find(vSurvivingOldParents[k]);
            vSurvivingEntities[k].m_ParentId = parent != oldIndexToNewIndex.end() ? parent->second : -1;
            oldIdToNewId[vSurvivingOldIds[k]] = vSurvivingEntities[k].m_Id;
        }
        m_DontDestroyEntityIds = std::move(newDontDestroyIds);
        RemapEntityIds(vSurvivingEntities, oldIdToNewId);
        std::move(vSurvivingEntities.begin(), vSurvivingEntities.end(), std::back_inserter(scene.m_vEntities));
        RemapEntityWrappers(oldIdToNewId);
        RemapUiClickListeners(oldIdToNewId);
        RefreshSceneScriptEntityPointers(scene);

        StartEntityScripts(scene, 0, newSceneEntityCount);

        UpdateActiveSceneIdentity(resolvedScenePath);
        m_FixedAccumulator = 0.0f;
        FlushPendingDestroys(scene);
        scene.BumpTransformRevision();
        LogMessage(EScriptLogLevel::INFO, "Loaded scene: " + m_ActiveScenePath);
    }

    void CScriptEngine::SetPhysicsSettings(const Vec3& gravity, float fixedTimestep)
    {
        m_PhysicsWorld.SetGravity(gravity);
        m_PhysicsWorld2D.SetGravity({ gravity.x, gravity.y });
        m_ConfiguredFixedTimestep = std::clamp(fixedTimestep, 0.002f, 0.1f);
        s_ScriptFixedDeltaTime = m_ConfiguredFixedTimestep;
    }

    void CScriptEngine::SetPhysicsLayers(const quark::physics::SPhysicsLayerSettings& layers)
    {
        m_PhysicsLayers = layers;
        m_PhysicsWorld.SetLayerSettings(layers);
        m_PhysicsWorld2D.SetLayerSettings(layers);
    }

    void CScriptEngine::MarkDontDestroyOnLoad(int entityId)
    {
        if (entityId >= 0)
        {
            m_DontDestroyEntityIds.insert(entityId);
        }
    }

    void CScriptEngine::ClearPersistentData()
    {
        m_PersistentStrings.clear();
        m_PersistentInts.clear();
        m_PersistentFloats.clear();
        m_PersistentBools.clear();
    }

    void CScriptEngine::SetPersistentString(const std::string& key, const std::string& value)
    {
        m_PersistentStrings[key] = value;
    }

    bool CScriptEngine::GetPersistentString(const std::string& key, std::string& outValue) const
    {
        auto it = m_PersistentStrings.find(key);
        if (it == m_PersistentStrings.end())
        {
            return false;
        }
        outValue = it->second;
        return true;
    }

    void CScriptEngine::SetPersistentInt(const std::string& key, int value)
    {
        m_PersistentInts[key] = value;
    }

    int CScriptEngine::GetPersistentInt(const std::string& key, int defaultValue) const
    {
        auto it = m_PersistentInts.find(key);
        return it != m_PersistentInts.end() ? it->second : defaultValue;
    }

    void CScriptEngine::SetPersistentFloat(const std::string& key, float value)
    {
        m_PersistentFloats[key] = value;
    }

    float CScriptEngine::GetPersistentFloat(const std::string& key, float defaultValue) const
    {
        auto it = m_PersistentFloats.find(key);
        return it != m_PersistentFloats.end() ? it->second : defaultValue;
    }

    void CScriptEngine::SetPersistentBool(const std::string& key, bool value)
    {
        m_PersistentBools[key] = value;
    }

    bool CScriptEngine::GetPersistentBool(const std::string& key, bool defaultValue) const
    {
        auto it = m_PersistentBools.find(key);
        return it != m_PersistentBools.end() ? it->second : defaultValue;
    }

    bool CScriptEngine::HasPersistentKey(const std::string& key) const
    {
        return m_PersistentStrings.count(key) > 0 || m_PersistentInts.count(key) > 0 ||
            m_PersistentFloats.count(key) > 0 || m_PersistentBools.count(key) > 0;
    }

    void CScriptEngine::RemovePersistentKey(const std::string& key)
    {
        m_PersistentStrings.erase(key);
        m_PersistentInts.erase(key);
        m_PersistentFloats.erase(key);
        m_PersistentBools.erase(key);
    }

    void CScriptEngine::AddDebugDrawShape(const quark::SSceneDebugShape& shape)
    {
        if (!m_DebugDraw.Add(shape))
        {
            WarnOnce("Too many debug shapes; some of them are not drawn");
        }
    }

    void CScriptEngine::AddDebugDrawText(const quark::SSceneDebugText& text)
    {
        m_DebugDraw.AddText(text);
    }

    void CScriptEngine::RenderDebugTexts(const Camera3D& camera, int targetWidth, int targetHeight)
    {
        m_DebugDraw.RenderTexts(camera, targetWidth, targetHeight);
    }

    void CScriptEngine::WarnOnce(const std::string& message)
    {
        constexpr size_t MAX_WARNINGS = 200;
        if (m_ShownWarnings.size() < MAX_WARNINGS && m_ShownWarnings.insert(message).second)
        {
            LogMessage(EScriptLogLevel::WARNING, message);
        }
    }

    void CScriptEngine::ClearDebugDraw()
    {
        m_DebugDraw.Clear();
    }

    void CScriptEngine::UpdateDebugDraw(float deltaTime)
    {
        m_DebugDraw.Tick(deltaTime);
    }

    void CScriptEngine::RenderDebugDraw()
    {
        m_DebugDraw.Render();
    }

    std::uint64_t CScriptEngine::AddTimer(IScript* pOwner, float delay, float repeatInterval, void (*pfnInvoke)(void*),
                                          void (*pfnDestroy)(void*), void* pUserData)
    {
        if (!pfnInvoke)
        {
            if (pfnDestroy && pUserData)
            {
                pfnDestroy(pUserData);
            }
            return 0;
        }
        SScriptTimerEntry entry{};
        entry.m_Id = m_NextTimerId++;
        entry.m_pOwner = pOwner;
        entry.m_Remaining = std::max(0.0f, delay);
        entry.m_RepeatInterval = std::max(0.0f, repeatInterval);
        entry.m_pfnInvoke = pfnInvoke;
        entry.m_pfnDestroy = pfnDestroy;
        entry.m_pUserData = pUserData;
        entry.m_Cancelled = false;
        m_vTimers.push_back(entry);
        return entry.m_Id;
    }

    std::uint64_t CScriptEngine::AddCoroutineTimer(IScript* pOwner, float delay, bool unscaled,
                                                   void (*pfnInvoke)(void*), void (*pfnDestroy)(void*), void* pUserData)
    {
        const std::uint64_t timerId = AddTimer(pOwner, delay, 0.0f, pfnInvoke, pfnDestroy, pUserData);
        if (timerId != 0)
        {
            SScriptTimerEntry& entry = m_vTimers.back();
            entry.m_Unscaled = unscaled;
            entry.m_Coroutine = true;
            entry.m_Frame = m_TimerFrame;
        }
        return timerId;
    }

    void CScriptEngine::StopOwnerCoroutines(IScript* pOwner)
    {
        if (!pOwner)
        {
            return;
        }
        ++m_CoroutineEpochs[pOwner];
        for (SScriptTimerEntry& entry : m_vTimers)
        {
            if (entry.m_pOwner == pOwner && entry.m_Coroutine)
            {
                entry.m_Cancelled = true;
            }
        }
    }

    std::uint64_t CScriptEngine::GetCoroutineEpoch(IScript* pOwner) const
    {
        const auto it = m_CoroutineEpochs.find(pOwner);
        return it != m_CoroutineEpochs.end() ? it->second : 0;
    }

    void CScriptEngine::CancelTimer(std::uint64_t timerId)
    {
        for (SScriptTimerEntry& entry : m_vTimers)
        {
            if (entry.m_Id == timerId)
            {
                entry.m_Cancelled = true;
            }
        }
    }

    void CScriptEngine::CancelOwnerTimers(IScript* pOwner, bool includeCoroutines)
    {
        for (SScriptTimerEntry& entry : m_vTimers)
        {
            if (entry.m_pOwner == pOwner && (includeCoroutines || !entry.m_Coroutine))
            {
                entry.m_Cancelled = true;
            }
        }
    }

    void CScriptEngine::ClearAllTimers()
    {
        for (SScriptTimerEntry& entry : m_vTimers)
        {
            if (entry.m_pfnDestroy && entry.m_pUserData)
            {
                entry.m_pfnDestroy(entry.m_pUserData);
                entry.m_pUserData = nullptr;
            }
        }
        m_vTimers.clear();
        m_CoroutineEpochs.clear();
    }

    void CScriptEngine::UpdateTimers(float deltaTime, float unscaledDeltaTime)
    {
        const size_t timerCount = m_vTimers.size();
        for (size_t i = 0; i < timerCount; ++i)
        {
            if (m_vTimers[i].m_Cancelled || (m_vTimers[i].m_Coroutine && m_vTimers[i].m_Frame == m_TimerFrame))
            {
                continue;
            }
            m_vTimers[i].m_Remaining -= m_vTimers[i].m_Unscaled ? unscaledDeltaTime : deltaTime;
            if (m_vTimers[i].m_Remaining <= 0.0f)
            {
                auto pfnInvoke = m_vTimers[i].m_pfnInvoke;
                void* pUserData = m_vTimers[i].m_pUserData;
                IScript* pOwner = m_vTimers[i].m_pOwner;
                if (m_vTimers[i].m_RepeatInterval > 0.0f)
                {
                    m_vTimers[i].m_Remaining += m_vTimers[i].m_RepeatInterval;
                }
                else
                {
                    m_vTimers[i].m_Cancelled = true;
                }
                if (pfnInvoke && m_PendingDestroyScripts.count(pOwner) == 0)
                {
                    const char* pCallback = m_vTimers[i].m_Coroutine ? "coroutine" : "Invoke";
                    const bool succeeded = CScriptCallGuard::Run(pOwner, pCallback,
                                                                 [&]()
                                                                 {
                                                                     pfnInvoke(pUserData);
                                                                 });
                    if (!succeeded && i < m_vTimers.size() && m_vTimers[i].m_Cancelled)
                    {
                        m_vTimers[i].m_pUserData = nullptr;
                    }
                }
            }
        }

        for (size_t i = 0; i < m_vTimers.size();)
        {
            if (m_vTimers[i].m_Cancelled)
            {
                if (m_vTimers[i].m_pfnDestroy && m_vTimers[i].m_pUserData)
                {
                    m_vTimers[i].m_pfnDestroy(m_vTimers[i].m_pUserData);
                }
                m_vTimers.erase(m_vTimers.begin() + static_cast<std::ptrdiff_t>(i));
            }
            else
            {
                ++i;
            }
        }
    }

    std::uint64_t CScriptEngine::SubscribeEvent(const char* pEventName, void (*pfnInvoke)(const char*, void*),
                                                void (*pfnDestroy)(void*), void* pUserData)
    {
        if (!pEventName || pEventName[0] == '\0' || !pfnInvoke)
        {
            if (pfnDestroy && pUserData)
            {
                pfnDestroy(pUserData);
            }
            return 0;
        }
        SScriptEventSubscription sub{};
        sub.m_Id = m_NextEventId++;
        sub.m_EventName = pEventName;
        sub.m_pfnInvoke = pfnInvoke;
        sub.m_pfnDestroy = pfnDestroy;
        sub.m_pUserData = pUserData;
        sub.m_pOwner = m_pCurrentScript;
        m_vEventSubscriptions.push_back(std::move(sub));
        return m_vEventSubscriptions.back().m_Id;
    }

    void CScriptEngine::UnsubscribeEvent(std::uint64_t subscriptionId)
    {
        for (SScriptEventSubscription& sub : m_vEventSubscriptions)
        {
            if (sub.m_Id == subscriptionId)
            {
                sub.m_Removed = true;
            }
        }
        PurgeRemovedEventSubscriptions();
    }

    void CScriptEngine::UnsubscribeOwnerEvents(IScript* pOwner)
    {
        if (!pOwner)
        {
            return;
        }
        for (SScriptEventSubscription& sub : m_vEventSubscriptions)
        {
            if (sub.m_pOwner == pOwner)
            {
                sub.m_Removed = true;
            }
        }
        PurgeRemovedEventSubscriptions();
    }

    void CScriptEngine::PurgeRemovedEventSubscriptions()
    {
        if (m_EventDispatchDepth > 0)
        {
            return;
        }
        std::vector<SScriptEventSubscription> vRemoved;
        for (size_t i = 0; i < m_vEventSubscriptions.size();)
        {
            if (m_vEventSubscriptions[i].m_Removed)
            {
                vRemoved.push_back(std::move(m_vEventSubscriptions[i]));
                m_vEventSubscriptions.erase(m_vEventSubscriptions.begin() + static_cast<std::ptrdiff_t>(i));
            }
            else
            {
                ++i;
            }
        }
        for (SScriptEventSubscription& sub : vRemoved)
        {
            if (sub.m_pfnDestroy && sub.m_pUserData)
            {
                sub.m_pfnDestroy(sub.m_pUserData);
            }
        }
    }

    void CScriptEngine::UnsubscribeEventName(const char* pEventName)
    {
        for (SScriptEventSubscription& sub : m_vEventSubscriptions)
        {
            if (pEventName && sub.m_EventName == pEventName)
            {
                sub.m_Removed = true;
            }
        }
        PurgeRemovedEventSubscriptions();
    }

    int CScriptEngine::GetEventSubscriberCount(const char* pEventName) const
    {
        return static_cast<int>(std::count_if(m_vEventSubscriptions.begin(), m_vEventSubscriptions.end(),
                                              [pEventName](const SScriptEventSubscription& sub)
                                              {
                                                  return pEventName && !sub.m_Removed && sub.m_EventName == pEventName;
                                              }));
    }

    void CScriptEngine::EmitEvent(const char* pEventName, const char* pPayload)
    {
        const std::string payload = pPayload ? pPayload : "";
        EmitEventData(pEventName, payload.c_str());
    }

    void CScriptEngine::EmitEventData(const char* pEventName, const void* pData)
    {
        if (!pEventName || pEventName[0] == '\0')
        {
            return;
        }
        std::vector<std::uint64_t> vMatchIds;
        for (const SScriptEventSubscription& sub : m_vEventSubscriptions)
        {
            if (!sub.m_Removed && sub.m_EventName == pEventName && sub.m_pfnInvoke)
            {
                vMatchIds.push_back(sub.m_Id);
            }
        }
        ++m_EventDispatchDepth;
        for (std::uint64_t subscriptionId : vMatchIds)
        {
            void (*pfnInvoke)(const char*, void*) = nullptr;
            void* pUserData = nullptr;
            IScript* pOwner = nullptr;
            for (const SScriptEventSubscription& sub : m_vEventSubscriptions)
            {
                if (sub.m_Id == subscriptionId && !sub.m_Removed)
                {
                    pfnInvoke = sub.m_pfnInvoke;
                    pUserData = sub.m_pUserData;
                    pOwner = sub.m_pOwner;
                    break;
                }
            }
            if (pfnInvoke && m_PendingDestroyScripts.count(pOwner) == 0)
            {
                CScriptCallGuard::Run(pOwner, "event listener",
                                      [&]()
                                      {
                                          pfnInvoke(static_cast<const char*>(pData), pUserData);
                                      });
            }
        }
        --m_EventDispatchDepth;
        PurgeRemovedEventSubscriptions();
    }

    void CScriptEngine::ClearEvents()
    {
        for (SScriptEventSubscription& sub : m_vEventSubscriptions)
        {
            sub.m_Removed = true;
        }
        PurgeRemovedEventSubscriptions();
    }

    size_t CScriptEngine::GetEventSubscriptionCount() const
    {
        size_t count = 0;
        for (const SScriptEventSubscription& sub : m_vEventSubscriptions)
        {
            if (!sub.m_Removed)
            {
                ++count;
            }
        }
        return count;
    }

    std::uint64_t CScriptEngine::AddUiClickListener(int entityId, void (*pfnInvoke)(void*), void (*pfnDestroy)(void*),
                                                    void* pUserData)
    {
        if (entityId < 0 || !pfnInvoke)
        {
            if (pfnDestroy && pUserData)
            {
                pfnDestroy(pUserData);
            }
            return 0;
        }
        SScriptUiClickListener listener{};
        listener.m_Id = m_NextUiClickListenerId++;
        listener.m_EntityId = entityId;
        listener.m_pfnInvoke = pfnInvoke;
        listener.m_pfnDestroy = pfnDestroy;
        listener.m_pUserData = pUserData;
        listener.m_pOwner = m_pCurrentScript;
        m_vUiClickListeners.push_back(listener);
        return listener.m_Id;
    }

    void CScriptEngine::RemoveUiClickListener(std::uint64_t listenerId)
    {
        for (SScriptUiClickListener& listener : m_vUiClickListeners)
        {
            if (listener.m_Id == listenerId)
            {
                listener.m_Removed = true;
            }
        }
        PurgeRemovedUiClickListeners();
    }

    void CScriptEngine::RemoveOwnerUiClickListeners(IScript* pOwner)
    {
        if (!pOwner)
        {
            return;
        }
        for (SScriptUiClickListener& listener : m_vUiClickListeners)
        {
            if (listener.m_pOwner == pOwner)
            {
                listener.m_Removed = true;
            }
        }
        PurgeRemovedUiClickListeners();
    }

    void CScriptEngine::ClearUiClickListeners()
    {
        for (SScriptUiClickListener& listener : m_vUiClickListeners)
        {
            listener.m_Removed = true;
        }
        PurgeRemovedUiClickListeners();
    }

    void CScriptEngine::DispatchUiClick(int entityId)
    {
        std::vector<std::uint64_t> vMatchIds;
        for (const SScriptUiClickListener& listener : m_vUiClickListeners)
        {
            if (!listener.m_Removed && listener.m_EntityId == entityId)
            {
                vMatchIds.push_back(listener.m_Id);
            }
        }
        ++m_UiClickDispatchDepth;
        for (std::uint64_t listenerId : vMatchIds)
        {
            const SScriptUiClickListener* pListener = nullptr;
            for (const SScriptUiClickListener& listener : m_vUiClickListeners)
            {
                if (listener.m_Id == listenerId && !listener.m_Removed)
                {
                    pListener = &listener;
                    break;
                }
            }
            if (!pListener || m_PendingDestroyScripts.count(pListener->m_pOwner) > 0)
            {
                continue;
            }
            void (*pfnInvoke)(void*) = pListener->m_pfnInvoke;
            void* pUserData = pListener->m_pUserData;
            CScriptCallGuard::Run(pListener->m_pOwner, "UI::AddClickListener",
                                  [&]()
                                  {
                                      pfnInvoke(pUserData);
                                  });
        }
        --m_UiClickDispatchDepth;
        PurgeRemovedUiClickListeners();
    }

    size_t CScriptEngine::GetUiClickListenerCount() const
    {
        size_t count = 0;
        for (const SScriptUiClickListener& listener : m_vUiClickListeners)
        {
            if (!listener.m_Removed)
            {
                ++count;
            }
        }
        return count;
    }

    void CScriptEngine::PurgeRemovedUiClickListeners()
    {
        if (m_UiClickDispatchDepth > 0)
        {
            return;
        }
        std::vector<SScriptUiClickListener> vRemoved;
        for (size_t i = 0; i < m_vUiClickListeners.size();)
        {
            if (m_vUiClickListeners[i].m_Removed)
            {
                vRemoved.push_back(m_vUiClickListeners[i]);
                m_vUiClickListeners.erase(m_vUiClickListeners.begin() + static_cast<std::ptrdiff_t>(i));
            }
            else
            {
                ++i;
            }
        }
        for (const SScriptUiClickListener& listener : vRemoved)
        {
            if (listener.m_pfnDestroy && listener.m_pUserData)
            {
                listener.m_pfnDestroy(listener.m_pUserData);
            }
        }
    }

    void CScriptEngine::RemapUiClickListeners(const std::unordered_map<int, int>& oldIdToNewId)
    {
        for (SScriptUiClickListener& listener : m_vUiClickListeners)
        {
            const auto it = oldIdToNewId.find(listener.m_EntityId);
            if (it != oldIdToNewId.end())
            {
                listener.m_EntityId = it->second;
            }
            else
            {
                listener.m_Removed = true;
            }
        }
        PurgeRemovedUiClickListeners();
    }

    CPlayerPrefs& CScriptEngine::GetPlayerPrefs()
    {
        const std::string locationKey = m_PersistentDataPathOverride + "|" + m_ProductName + "|" + m_ActiveProjectPath;
        if (!m_PlayerPrefs.IsOpen() || locationKey != m_PlayerPrefsLocationKey)
        {
            m_PlayerPrefs.Open((fs::path(GetPersistentDataPath()) / "playerprefs.json").generic_string());
            m_PlayerPrefsLocationKey = locationKey;
        }
        return m_PlayerPrefs;
    }

    void CScriptEngine::SetRuntimeHost(bool standalone, const std::string& productName)
    {
        m_StandaloneRuntime = standalone;
        m_ProductName = productName;
    }

    void CScriptEngine::SetDisplaySettings(int targetFrameRate, bool vsyncEnabled)
    {
        m_TargetFrameRate = std::max(0, targetFrameRate);
        m_VSyncEnabled = vsyncEnabled;
    }

    void CScriptEngine::SetTargetFrameRate(int targetFrameRate)
    {
        m_TargetFrameRate = std::max(0, targetFrameRate);
        if (m_StandaloneRuntime)
        {
            ::SetTargetFPS(m_TargetFrameRate);
        }
    }

    void CScriptEngine::SetVSyncEnabled(bool enabled)
    {
        m_VSyncEnabled = enabled;
        if (m_StandaloneRuntime)
        {
            ::SetVSync(enabled);
        }
    }

    void CScriptEngine::SetFullscreen(bool fullscreen)
    {
        SetWindowMode(fullscreen ? EWindowMode::FULLSCREEN : EWindowMode::WINDOWED);
    }

    bool CScriptEngine::IsFullscreen() const
    {
        return GetWindowMode() == EWindowMode::FULLSCREEN;
    }

    void CScriptEngine::SetWindowMode(EWindowMode mode)
    {
        if (!m_StandaloneRuntime)
        {
            m_RequestedWindowMode = mode;
            return;
        }
        ::SetWindowFullscreen(mode == EWindowMode::FULLSCREEN);
        if (mode == EWindowMode::MAXIMIZED)
        {
            ::MaximizeWindow();
        }
        else if (mode == EWindowMode::WINDOWED && ::IsWindowMaximized())
        {
            ::RestoreWindow();
        }
    }

    EWindowMode CScriptEngine::GetWindowMode() const
    {
        if (!m_StandaloneRuntime)
        {
            return m_RequestedWindowMode;
        }
        if (::IsWindowFullscreen())
        {
            return EWindowMode::FULLSCREEN;
        }
        return ::IsWindowMaximized() ? EWindowMode::MAXIMIZED : EWindowMode::WINDOWED;
    }

    void CScriptEngine::SetResolution(int width, int height)
    {
        constexpr int MIN_WINDOW_SIZE = 64;
        if (width < MIN_WINDOW_SIZE || height < MIN_WINDOW_SIZE)
        {
            WarnOnce("Screen::SetResolution ignored the size " + std::to_string(width) + "x" + std::to_string(height));
            return;
        }
        if (m_StandaloneRuntime)
        {
            ::SetWindowSize(width, height);
        }
    }

    Vec3 CScriptEngine::GetDisplayInfo() const
    {
        const int monitor = ::GetCurrentMonitor();
        return Vec3{ static_cast<float>(::GetMonitorWidth(monitor)), static_cast<float>(::GetMonitorHeight(monitor)),
                     ::GetCurrentMonitorRefreshRate() };
    }

    void CScriptEngine::SetCursorShape(ECursorShape shape)
    {
        static constexpr MouseCursor CURSORS[] = {
            MOUSE_CURSOR_DEFAULT,    MOUSE_CURSOR_IBEAM,     MOUSE_CURSOR_CROSSHAIR, MOUSE_CURSOR_POINTING_HAND,
            MOUSE_CURSOR_RESIZE_ALL, MOUSE_CURSOR_RESIZE_EW, MOUSE_CURSOR_RESIZE_NS, MOUSE_CURSOR_NOT_ALLOWED,
        };
        const size_t index = static_cast<size_t>(shape);
        if (m_StandaloneRuntime && index < std::size(CURSORS))
        {
            m_ImGuiLayer.SetDefaultCursor(CURSORS[index]);
        }
    }

    std::string CScriptEngine::GetPersistentDataPath() const
    {
        if (!m_PersistentDataPathOverride.empty())
        {
            return m_PersistentDataPathOverride;
        }
        std::string productName = m_ProductName;
        if (productName.empty() && !m_ActiveProjectPath.empty())
        {
            fs::path projectPath = fs::path(m_ActiveProjectPath).lexically_normal();
            if (!projectPath.has_filename())
            {
                projectPath = projectPath.parent_path();
            }
            productName = projectPath.filename().string();
        }
        if (productName.empty())
        {
            productName = "QuarkGame";
        }

        char* pPrefPath = SDL_GetPrefPath("QuarkEngine", productName.c_str());
        if (pPrefPath)
        {
            std::string result = fs::path(pPrefPath).lexically_normal().generic_string();
            SDL_free(pPrefPath);
            while (result.size() > 1 && result.back() == '/')
            {
                result.pop_back();
            }
            return result;
        }

        std::error_code error;
        const fs::path fallbackPath = fs::temp_directory_path(error) / "QuarkEngine" / productName;
        fs::create_directories(fallbackPath, error);
        return fallbackPath.generic_string();
    }
} // quark::script
