#include "engine/project_templates.h"

#include "engine/json_fields.h"
#include "nlohmann/json.hpp"
#include "scene.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;

namespace
{
    constexpr const char* TEMPLATE_MANIFEST = "template.json";
    constexpr const char* TEMPLATE_CONTENT = "project";
    constexpr const char* TEMPLATE_PREVIEW = "preview.png";

    quark::SProjectTemplate MakeEmptyTemplate(const fs::path& directory, EProjectMode mode)
    {
        const bool is2D = mode == EProjectMode::MODE_2D;
        quark::SProjectTemplate projectTemplate;
        projectTemplate.m_Id = is2D ? "empty_2d" : "empty_3d";
        projectTemplate.m_Name = is2D ? "template_empty_2d" : "template_empty_3d";
        projectTemplate.m_Description = is2D ? "template_2d_hint" : "template_3d_hint";
        projectTemplate.m_Mode = mode;
        projectTemplate.m_PreviewPath = directory / projectTemplate.m_Id / TEMPLATE_PREVIEW;
        return projectTemplate;
    }

    bool ReadTemplate(const fs::path& directory, quark::SProjectTemplate& outTemplate)
    {
        std::error_code error;
        const fs::path contentPath = directory / TEMPLATE_CONTENT;
        std::ifstream file(directory / TEMPLATE_MANIFEST);
        if (!file.is_open() || !fs::is_directory(contentPath, error))
        {
            return false;
        }
        const nlohmann::json manifest = nlohmann::json::parse(file, nullptr, false);
        if (!manifest.is_object())
        {
            return false;
        }

        outTemplate.m_Id = directory.filename().string();
        outTemplate.m_Name = outTemplate.m_Id;
        quark::json_fields::Read(manifest, "name", outTemplate.m_Name);
        quark::json_fields::Read(manifest, "description", outTemplate.m_Description);
        std::string modeName;
        quark::json_fields::Read(manifest, "mode", modeName);
        outTemplate.m_Mode = CProjectService::ParseMode(modeName);
        outTemplate.m_ContentPath = contentPath;
        outTemplate.m_PreviewPath = directory / TEMPLATE_PREVIEW;
        return true;
    }

    bool WriteProject(const quark::SProjectTemplate& projectTemplate, const fs::path& projectPath)
    {
        if (!projectTemplate.m_ContentPath.empty())
        {
            return CProjectService::CreateFromTemplate(projectPath.string(), projectTemplate.m_ContentPath.string(),
                                                       projectTemplate.m_Mode);
        }
        CScene scene;
        return CProjectService::CreateNew(projectPath.string(), scene, projectTemplate.m_Mode);
    }
} // anonymous

namespace quark
{
    std::vector<SProjectTemplate> CProjectTemplates::Find(const fs::path& directory)
    {
        std::vector<SProjectTemplate> vFound;
        std::error_code error;
        for (const fs::directory_entry& entry : fs::directory_iterator(directory, error))
        {
            SProjectTemplate projectTemplate;
            if (ReadTemplate(entry.path(), projectTemplate))
            {
                vFound.push_back(std::move(projectTemplate));
            }
        }
        std::sort(vFound.begin(), vFound.end(),
                  [](const SProjectTemplate& a, const SProjectTemplate& b)
                  {
                      return a.m_Id < b.m_Id;
                  });

        std::vector<SProjectTemplate> vTemplates = { MakeEmptyTemplate(directory, EProjectMode::MODE_3D),
                                                     MakeEmptyTemplate(directory, EProjectMode::MODE_2D) };
        vTemplates.insert(vTemplates.end(), std::make_move_iterator(vFound.begin()),
                          std::make_move_iterator(vFound.end()));
        return vTemplates;
    }

    ECreateProjectResult CProjectTemplates::Create(const SProjectTemplate& projectTemplate, const fs::path& directory,
                                                   const std::string& name)
    {
        if (!CProjectService::IsValidName(name))
        {
            return ECreateProjectResult::INVALID_NAME;
        }
        const fs::path projectPath = directory / name;
        std::error_code error;
        const bool existed = fs::exists(projectPath, error);
        if (existed && !fs::is_empty(projectPath, error))
        {
            return ECreateProjectResult::FOLDER_NOT_EMPTY;
        }
        fs::create_directories(projectPath, error);
        if (!fs::is_directory(projectPath, error))
        {
            return ECreateProjectResult::WRITE_FAILED;
        }
        if (WriteProject(projectTemplate, projectPath))
        {
            return ECreateProjectResult::SUCCESS;
        }
        if (!existed)
        {
            fs::remove_all(projectPath, error);
        }
        return ECreateProjectResult::WRITE_FAILED;
    }
} // quark
