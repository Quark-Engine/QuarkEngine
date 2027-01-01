#include "test_harness.h"

#include "scripting/script_ide_project.h"
#include "scripting/script_project_layout.h"
#include "scripting/script_template.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace
{
    std::filesystem::path MakeProject(const char* pName)
    {
        const std::filesystem::path root = std::filesystem::temp_directory_path() / pName;
        std::filesystem::remove_all(root);
        std::filesystem::create_directories(root / "scripts");
        return root;
    }

    std::string ReadText(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    }

    void WriteText(const std::filesystem::path& path, const std::string& text)
    {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream file(path, std::ios::binary);
        file << text;
    }
} // anonymous

TEST(ScriptProject, MakesValidClassNames)
{
    CHECK(quark::script::CScriptTemplate::MakeClassName(" Player Move ") == "PlayerMove");
    CHECK(quark::script::CScriptTemplate::MakeClassName("2DPlayer") == "Script2DPlayer");
    CHECK(quark::script::CScriptTemplate::MakeClassName("enemy-ai_2") == "enemyai_2");
    CHECK(quark::script::CScriptTemplate::MakeClassName(" - ").empty());
}

TEST(ScriptProject, TemplateDoesNotReplaceAnExistingScript)
{
    const std::filesystem::path root = MakeProject("quark_script_template_test");
    std::string error;
    CHECK(quark::script::CScriptTemplate::Create(root / "scripts", "Player", error));
    CHECK(ReadText(root / "scripts" / "Player.cpp").find("REGISTER_SCRIPT(Player)") != std::string::npos);
    WriteText(root / "scripts" / "Player.cpp", "mine");
    CHECK(!quark::script::CScriptTemplate::Create(root / "scripts", "Player", error));
    CHECK(!error.empty());
    CHECK(ReadText(root / "scripts" / "Player.cpp") == "mine");
    std::filesystem::remove_all(root);
}

TEST(ScriptProject, FindsScriptFilesOutsideOfBuildFolders)
{
    const std::filesystem::path root = MakeProject("quark_script_files_test");
    for (const char* pFile : { "scripts/Player.cpp", "scripts/Player.hpp", "resources/deep/Enemy.h", "Build/Game/a.cpp",
                               ".script_build/b.cpp", "resources/readme.txt" })
    {
        WriteText(root / pFile, "x");
    }
    std::vector<std::filesystem::path> vFiles = quark::script::CScriptProjectLayout::FindScriptFiles(root);
    std::sort(vFiles.begin(), vFiles.end());
    CHECK(vFiles.size() == 3);
    CHECK(quark::script::CScriptProjectLayout::FindSources(root) ==
          std::vector<std::filesystem::path>({ root / "scripts" / "Player.cpp" }));
    CHECK(quark::script::CScriptProjectLayout::FindScriptFiles({}).empty());
    std::filesystem::remove_all(root);
}

TEST(ScriptProject, CompileCommandsListProjectSources)
{
    const std::filesystem::path root = MakeProject("quark_script_ide_test");
    WriteText(root / "scripts" / "Player.cpp", "");
    WriteText(root / "Build" / "Copy.cpp", "");
    WriteText(root / ".script_build" / "script_bridge.cpp", "");
    const auto vSources = quark::script::CScriptProjectLayout::FindSources(root);
    CHECK(vSources.size() == 1);

    quark::script::SScriptSdkPaths sdkPaths;
    sdkPaths.m_vIncludeDirs = { root / "sdk with space" };
    sdkPaths.m_ImGuiSourceDir = root / "script-imgui" / "imgui";
    const nlohmann::json commands =
        nlohmann::json::parse(quark::script::CScriptIdeProject::MakeCompileCommands(root, "g++", sdkPaths, vSources));
    CHECK(commands.size() == 1);
    const std::vector<std::string> vArguments = commands[0]["arguments"].get<std::vector<std::string>>();
    CHECK(vArguments.front() == "g++");
    CHECK(vArguments.back() == commands[0]["file"].get<std::string>());
    bool hasSdk = false;
    for (const std::string& argument : vArguments)
    {
        hasSdk = hasSdk || (argument.starts_with("-I") && argument.ends_with("sdk with space"));
    }
    CHECK(hasSdk);
    std::filesystem::remove_all(root);
}

TEST(ScriptProject, WritesVisualStudioProject)
{
    const std::filesystem::path root = MakeProject("quark_script_vs_test");
    WriteText(root / "scripts" / "Player.cpp", "");
    WriteText(root / "scripts" / "Player.h", "");
    quark::script::SScriptSdkPaths sdkPaths;
    sdkPaths.m_vIncludeDirs = { root / "sdk & tools" };
    sdkPaths.m_ImGuiSourceDir = root / "script-imgui" / "imgui";
    const std::vector<std::filesystem::path> vFiles = quark::script::CScriptProjectLayout::FindScriptFiles(root);

    const std::string project = quark::script::CScriptIdeProject::MakeVisualStudioProject(root, sdkPaths, vFiles);
    CHECK(project.find("<ConfigurationType>Makefile</ConfigurationType>") != std::string::npos);
    CHECK(project.find("<ClCompile Include=\"scripts\\Player.cpp\" />") != std::string::npos);
    CHECK(project.find("<ClInclude Include=\"scripts\\Player.h\" />") != std::string::npos);
    CHECK(project.find("sdk &amp; tools") != std::string::npos);
    CHECK(project.find("IMGUI_USER_CONFIG=&quot;QuarkEngine/ScriptImGuiConfig.h&quot;") != std::string::npos);
    CHECK(project.find("/std:c++20") != std::string::npos);
    CHECK(project.find("\r\n") != std::string::npos);

    const std::string solution = quark::script::CScriptIdeProject::MakeVisualStudioSolution(root);
    const size_t guidStart = project.find("<ProjectGuid>") + 13;
    const std::string guid = project.substr(guidStart, project.find("</ProjectGuid>") - guidStart);
    CHECK(guid.size() == 38);
    CHECK(solution.find(guid + ".Debug|x64.ActiveCfg") != std::string::npos);
    CHECK(solution.find("\"quark_script_vs_test.vcxproj\"") != std::string::npos);
    CHECK(quark::script::CScriptIdeProject::MakeVisualStudioSolution(root) == solution);

    CHECK(quark::script::CScriptIdeProject::WriteVisualStudioFiles(root, sdkPaths, vFiles));
    const std::filesystem::path solutionPath = quark::script::CScriptIdeProject::GetSolutionPath(root);
    CHECK(solutionPath.filename() == "quark_script_vs_test.sln");
    CHECK(ReadText(solutionPath) == solution);

    WriteText(root / "quark_script_vs_test.vcxproj", "<Project />");
    CHECK(quark::script::CScriptIdeProject::WriteVisualStudioFiles(root, sdkPaths, vFiles));
    CHECK(ReadText(root / "quark_script_vs_test.vcxproj") == "<Project />");
    std::filesystem::remove_all(root);
}

TEST(ScriptProject, KeepsEditorSettingsOfTheUser)
{
    const std::filesystem::path root = MakeProject("quark_script_ide_config_test");
    CHECK(quark::script::CScriptIdeProject::WriteEditorConfigs(root, "C:/first"));
    CHECK(ReadText(root / ".clangd").find("C:/first") != std::string::npos);
    CHECK(quark::script::CScriptIdeProject::WriteEditorConfigs(root, "C:/second"));
    CHECK(ReadText(root / ".clangd").find("C:/second") != std::string::npos);
    CHECK(nlohmann::json::parse(ReadText(root / ".vscode" / "c_cpp_properties.json"))["version"] == 4);

    WriteText(root / ".clangd", "Diagnostics:\n");
    WriteText(root / ".vscode" / "c_cpp_properties.json", "{}");
    CHECK(quark::script::CScriptIdeProject::WriteEditorConfigs(root, "C:/third"));
    CHECK(ReadText(root / ".clangd") == "Diagnostics:\n");
    CHECK(ReadText(root / ".vscode" / "c_cpp_properties.json") == "{}");
    std::filesystem::remove_all(root);
}
