#include "engine/scene_files.h"
#include "engine/scene_package.h"
#include "test_harness.h"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>
#include <vector>

namespace
{
    std::filesystem::path MakeProject(const std::string& name, const std::vector<std::string>& vFiles)
    {
        const std::filesystem::path root = std::filesystem::temp_directory_path() / name;
        std::filesystem::remove_all(root);
        for (const std::string& file : vFiles)
        {
            std::filesystem::create_directories((root / file).parent_path());
            std::ofstream(root / file) << "{\"entities\":[]}";
        }
        return root;
    }
} // anonymous

TEST(SceneFiles, FindsOnlyScenes)
{
    const std::filesystem::path root =
        MakeProject("quark_scene_files_test",
                    { "scene.json", "levels/second.json", ".vscode/c_cpp_properties.json", ".idea/x.json",
                      ".hidden.json", "compile_commands.json", "build_settings.json", "resources/data.json",
                      "Build/Game/scene.json", "cmake-build-debug/a.json", ".script_build/b.json", "notes.txt" });
    std::error_code error;
    const std::vector<std::string> vScenes = quark::CSceneFiles::Find(root, quark::ESceneSearch::PROJECT, error);
    CHECK(!error);
    CHECK(vScenes == std::vector<std::string>({ "levels/second.json", "scene.json" }));
    CHECK(quark::CSceneFiles::Find(root, quark::ESceneSearch::PROJECT_AND_RESOURCES, error) ==
          std::vector<std::string>({ "levels/second.json", "resources/data.json", "scene.json" }));
    std::filesystem::remove_all(root);
    CHECK(quark::CSceneFiles::Find(root, quark::ESceneSearch::PROJECT, error).empty());
    CHECK(static_cast<bool>(error));
}

TEST(SceneFiles, PackageSkipsEditorConfigs)
{
    const std::filesystem::path root = MakeProject(
        "quark_scene_package_test", { "scene.json", "levels/second.json", ".vscode/c_cpp_properties.json" });
    const std::filesystem::path package = root / "scenes.pak";
    std::string errorMessage;
    CHECK(quark::CScenePackage::Write(package, "{}", root, "scene.json", errorMessage));
    std::ifstream file(package, std::ios::binary);
    const std::string content{ std::istreambuf_iterator<char>{ file }, std::istreambuf_iterator<char>{} };
    file.close();
    CHECK(content.find("levels/second.json") != std::string::npos);
    CHECK(content.find("c_cpp_properties") == std::string::npos);
    std::filesystem::remove_all(root);
}
