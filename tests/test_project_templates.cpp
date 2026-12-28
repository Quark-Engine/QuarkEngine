#include "test_harness.h"

#include "component.h"
#include "engine/project_templates.h"
#include "engine/transform.h"
#include "entity.h"
#include "lighting.h"
#include "nlohmann/json.hpp"
#include "project.h"
#include "scene.h"

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    class CTemplateDirectory
    {
    public:
        explicit CTemplateDirectory(const std::string& name) : m_Path(fs::temp_directory_path() / name)
        {
            fs::remove_all(m_Path);
            fs::create_directories(m_Path);
        }
        ~CTemplateDirectory()
        {
            std::error_code error;
            fs::remove_all(m_Path, error);
        }

        CTemplateDirectory(const CTemplateDirectory&) = delete;
        CTemplateDirectory& operator=(const CTemplateDirectory&) = delete;

        const fs::path& GetPath() const
        {
            return m_Path;
        }

    private:
        fs::path m_Path;
    };

    void WriteText(const fs::path& path, const std::string& text)
    {
        fs::create_directories(path.parent_path());
        std::ofstream(path) << text;
    }

    void WriteTemplate(const fs::path& path, const std::string& manifest)
    {
        WriteText(path / "template.json", manifest);
        WriteText(path / "project" / "scene.json", R"({ "entities": [] })");
        WriteText(path / "project" / "resources" / "scripts" / "Player.hpp", "class Player;");
    }
} // anonymous

TEST(ProjectTemplates, AlwaysOffersEmptyProjects)
{
    const std::vector<quark::SProjectTemplate> vTemplates =
        quark::CProjectTemplates::Find(fs::temp_directory_path() / "quark_no_such_templates");
    CHECK(vTemplates.size() == 2);
    CHECK(vTemplates[0].m_Id == "empty_3d");
    CHECK(vTemplates[0].m_Mode == EProjectMode::MODE_3D);
    CHECK(vTemplates[1].m_Id == "empty_2d");
    CHECK(vTemplates[1].m_Mode == EProjectMode::MODE_2D);
    CHECK(vTemplates[0].m_ContentPath.empty());
}

TEST(ProjectTemplates, FindsValidFoldersInOrder)
{
    const CTemplateDirectory directory("quark_templates_find");
    WriteTemplate(directory.GetPath() / "zeta", R"({ "name": "Zeta", "description": "Last", "mode": "2D" })");
    WriteTemplate(directory.GetPath() / "alpha", "{}");
    WriteTemplate(directory.GetPath() / "broken", "{ not json");
    WriteText(directory.GetPath() / "no_content" / "template.json", "{}");
    WriteText(directory.GetPath() / "readme.txt", "text");

    const std::vector<quark::SProjectTemplate> vTemplates = quark::CProjectTemplates::Find(directory.GetPath());
    CHECK(vTemplates.size() == 4);
    CHECK(vTemplates[2].m_Id == "alpha");
    CHECK(vTemplates[2].m_Name == "alpha");
    CHECK(vTemplates[2].m_Mode == EProjectMode::MODE_3D);
    CHECK(vTemplates[3].m_Name == "Zeta");
    CHECK(vTemplates[3].m_Description == "Last");
    CHECK(vTemplates[3].m_Mode == EProjectMode::MODE_2D);
}

TEST(ProjectTemplates, CreatesProjectFromFiles)
{
    const CTemplateDirectory directory("quark_templates_create");
    WriteTemplate(directory.GetPath() / "templates" / "game", R"({ "mode": "2D" })");
    const std::vector<quark::SProjectTemplate> vTemplates =
        quark::CProjectTemplates::Find(directory.GetPath() / "templates");
    CHECK(vTemplates.size() == 3);

    const fs::path project = directory.GetPath() / "My Game";
    CHECK(quark::CProjectTemplates::Create(vTemplates[2], directory.GetPath(), "My Game") ==
          quark::ECreateProjectResult::SUCCESS);
    CHECK(fs::exists(project / "My Game.quarkproj"));
    CHECK(fs::exists(project / "resources" / "scripts" / "Player.hpp"));
    CHECK(!fs::exists(project / "template.json"));
    CHECK(CProjectService::IsValid(project.string()));

    SProjectBuildSettings settings;
    CHECK(CProjectService::LoadBuildSettings(project.string(), settings));
    CHECK(settings.m_Mode == EProjectMode::MODE_2D);
    CHECK(!settings.m_SkyboxEnabled);
    CHECK(settings.m_ProductName == "My Game");
    CHECK(settings.m_StartScene == "scene.json");
}

TEST(ProjectTemplates, KeepsSettingsOfTemplateProject)
{
    const CTemplateDirectory directory("quark_templates_settings");
    const fs::path source = directory.GetPath() / "templates" / "game";
    WriteText(source / "template.json", R"({ "mode": "2D" })");
    WriteText(source / "project" / "scenes" / "menu.json", R"({ "entities": [] })");
    WriteText(source / "project" / "Old.quarkproj",
              R"({ "name": "Old", "scene": "scenes/menu.json", "product_name": "Old", "project_mode": "2D",
                   "company_name": "Studio", "window_width": 640, "graphics_skybox_enabled": true })");

    const fs::path project = directory.GetPath() / "Fresh";
    const quark::SProjectTemplate projectTemplate =
        quark::CProjectTemplates::Find(directory.GetPath() / "templates").back();
    CHECK(quark::CProjectTemplates::Create(projectTemplate, directory.GetPath(), "Fresh") ==
          quark::ECreateProjectResult::SUCCESS);
    CHECK(fs::exists(project / "Fresh.quarkproj"));
    CHECK(!fs::exists(project / "Old.quarkproj"));

    SProjectBuildSettings settings;
    CHECK(CProjectService::LoadBuildSettings(project.string(), settings));
    CHECK(settings.m_ProductName == "Fresh");
    CHECK(settings.m_CompanyName == "Studio");
    CHECK(settings.m_WindowWidth == 640);
    CHECK(settings.m_SkyboxEnabled);
    CHECK(settings.m_StartScene == "scenes/menu.json");
    CHECK(fs::path(CProjectService::GetActiveScenePath(project.string())).filename() == "menu.json");
}

TEST(ProjectTemplates, RefusesFolderWithFiles)
{
    const CTemplateDirectory directory("quark_templates_refuse");
    const quark::SProjectTemplate projectTemplate = quark::CProjectTemplates::Find(directory.GetPath()).front();
    WriteText(directory.GetPath() / "Game" / "scene.json", "mine");
    CHECK(quark::CProjectTemplates::Create(projectTemplate, directory.GetPath(), "Game") ==
          quark::ECreateProjectResult::FOLDER_NOT_EMPTY);
    std::string text;
    std::ifstream(directory.GetPath() / "Game" / "scene.json") >> text;
    CHECK(text == "mine");

    WriteText(directory.GetPath() / "file", "text");
    CHECK(quark::CProjectTemplates::Create(projectTemplate, directory.GetPath() / "file", "Game") ==
          quark::ECreateProjectResult::WRITE_FAILED);
}

TEST(ProjectTemplates, RemovesFolderOfFailedProject)
{
    const CTemplateDirectory directory("quark_templates_failed");
    WriteText(directory.GetPath() / "templates" / "game" / "template.json", "{}");
    WriteText(directory.GetPath() / "templates" / "game" / "project" / "notes.txt", "no scene");
    const quark::SProjectTemplate projectTemplate =
        quark::CProjectTemplates::Find(directory.GetPath() / "templates").back();
    const fs::path project = directory.GetPath() / "Game";
    CHECK(quark::CProjectTemplates::Create(projectTemplate, directory.GetPath(), "Game") ==
          quark::ECreateProjectResult::WRITE_FAILED);
    CHECK(!fs::exists(project));
}

TEST(ProjectTemplates, CreatesEmptyProjects)
{
    const CTemplateDirectory directory("quark_templates_empty");
    for (const quark::SProjectTemplate& projectTemplate :
         quark::CProjectTemplates::Find(directory.GetPath() / "templates"))
    {
        const fs::path project = directory.GetPath() / projectTemplate.m_Id;
        CHECK(quark::CProjectTemplates::Create(projectTemplate, directory.GetPath(), projectTemplate.m_Id) ==
              quark::ECreateProjectResult::SUCCESS);
        SProjectBuildSettings settings;
        CHECK(CProjectService::LoadBuildSettings(project.string(), settings));
        CHECK(settings.m_Mode == projectTemplate.m_Mode);
    }
}

TEST(ProjectTemplates, RejectsInvalidNames)
{
    const CTemplateDirectory directory("quark_templates_names");
    const quark::SProjectTemplate projectTemplate = quark::CProjectTemplates::Find(directory.GetPath()).front();
    for (const char* pName : { "", ".", "..", "a/b", "a\\b", "../up", "C:\\up", "what?", "a:b", "a|b", "a<b>", "\"q\"",
                               "end.", "end ", " start", "tab\t", "con", "NUL.txt", "Com1" })
    {
        CHECK(!CProjectService::IsValidName(pName));
        CHECK(quark::CProjectTemplates::Create(projectTemplate, directory.GetPath(), pName) ==
              quark::ECreateProjectResult::INVALID_NAME);
    }
    for (const char* pName :
         { "Game", "My Game 2", ".hidden", "v1.0", "Console", "COM", "\xD0\x98\xD0\xB3\xD1\x80\xD0\xB0" })
    {
        CHECK(CProjectService::IsValidName(pName));
        CHECK(quark::CProjectTemplates::Create(projectTemplate, directory.GetPath(), pName) ==
              quark::ECreateProjectResult::SUCCESS);
    }
}

TEST(ProjectService, CreateNewKeepsExistingScene)
{
    const CTemplateDirectory directory("quark_project_existing");
    const fs::path scenePath = directory.GetPath() / "scene.json";
    WriteText(scenePath, "mine");
    CScene scene;
    CHECK(!CProjectService::CreateNew(directory.GetPath().string(), scene));
    CHECK(fs::file_size(scenePath) == 4);
    CHECK(CProjectService::CreateNew(directory.GetPath().string(), scene, EProjectMode::MODE_2D, true));
    CHECK(fs::file_size(scenePath) > 4);
}

TEST(ProjectService, NewSceneHasDirectionalLight)
{
    const CTemplateDirectory directory("quark_project_light");
    CScene scene;
    CHECK(CProjectService::CreateNew(directory.GetPath().string(), scene));
    int lightCount = 0;
    for (const CEntity& entity : scene.m_vEntities)
    {
        if (const CLightComponent* pLight = entity.GetLightComponent())
        {
            ++lightCount;
            CHECK(pLight->m_Light.m_Light.type == LIGHT_TYPE_DIRECTIONAL);
            CHECK(GetLightDirection(quark::ComposeLocal(*entity.GetTransformComponent())).y < -0.5f);
        }
    }
    CHECK(lightCount == 1);
}

TEST(ProjectService, ReadsDamagedManifestWithDefaults)
{
    const CTemplateDirectory directory("quark_project_damaged");
    WriteText(directory.GetPath() / "scene.json", R"({ "entities": [] })");
    WriteText(directory.GetPath() / "Game.quarkproj",
              R"({ "version": 3, "product_name": 5, "window_width": "wide", "window_height": 100000,
                   "graphics_exposure": 0, "physics_gravity": [0, "down", 0], "input_actions": [1, { "name": "Fly",
                   "bindings": [{ "type": "gamepad", "code": 4, "gamepad": 1 }, { "code": "x" }] }] })");
    SProjectBuildSettings settings;
    settings.m_CompanyName = "Previous project";
    CHECK(CProjectService::LoadBuildSettings(directory.GetPath().string(), settings));
    const SProjectBuildSettings defaults;
    CHECK(settings.m_CompanyName == defaults.m_CompanyName);
    CHECK(settings.m_ProductName == "quark_project_damaged");
    CHECK(settings.m_WindowWidth == defaults.m_WindowWidth);
    CHECK(settings.m_WindowHeight == 4320);
    CHECK(settings.m_Exposure == 0.2f);
    CHECK(settings.m_Gravity.y == defaults.m_Gravity.y);
    CHECK(settings.m_vInputActions.size() == 1);
    CHECK(settings.m_vInputActions[0].m_vBindings.size() == 1);
    CHECK(settings.m_vInputActions[0].m_vBindings[0].m_Type == EInputBindingType::GAMEPAD_BUTTON);
    CHECK(settings.m_vInputActions[0].m_vBindings[0].m_GamepadIndex == 1);
    CHECK(CProjectService::GetVersion(directory.GetPath().string()) == "3");

    WriteText(directory.GetPath() / "Game.quarkproj", "{ broken");
    CHECK(CProjectService::LoadBuildSettings(directory.GetPath().string(), settings));
    CHECK(settings.m_WindowHeight == defaults.m_WindowHeight);
    CHECK(CProjectService::GetVersion(directory.GetPath().string()).empty());
}

TEST(ProjectService, BuildSettingsSurviveSaving)
{
    const CTemplateDirectory directory("quark_project_roundtrip");
    CScene scene;
    CHECK(CProjectService::CreateNew(directory.GetPath().string(), scene));
    SProjectBuildSettings settings;
    CHECK(CProjectService::LoadBuildSettings(directory.GetPath().string(), settings));
    settings.m_Profile = EProjectBuildProfile::DEBUG;
    settings.m_Gravity = { 1.0f, -2.0f, 3.0f };
    settings.m_WindowWidth = 10;
    settings.m_VsyncEnabled = true;
    settings.m_ConsoleKey = 77;
    CHECK(settings.m_BuiltinCommandsEnabled);
    settings.m_BuiltinCommandsEnabled = false;
    settings.m_vInputActions = { { "Fly", { { EInputBindingType::MOUSE_BUTTON, 1, 0 } } } };
    CHECK(CProjectService::SaveBuildSettings(directory.GetPath().string(), settings));
    SProjectBuildSettings loaded;
    CHECK(CProjectService::LoadBuildSettings(directory.GetPath().string(), loaded));
    CHECK(loaded.m_Profile == EProjectBuildProfile::DEBUG);
    CHECK(loaded.m_Gravity.z == 3.0f);
    CHECK(loaded.m_WindowWidth == 320);
    CHECK(loaded.m_VsyncEnabled);
    CHECK(loaded.m_ConsoleKey == 77);
    CHECK(!loaded.m_BuiltinCommandsEnabled);
    CHECK(loaded.m_vInputActions.size() == 1);
    CHECK(loaded.m_vInputActions[0].m_vBindings[0].m_Type == EInputBindingType::MOUSE_BUTTON);

    settings.m_IconPath = "../icon.png";
    CHECK(!CProjectService::SaveBuildSettings(directory.GetPath().string(), settings));
}
