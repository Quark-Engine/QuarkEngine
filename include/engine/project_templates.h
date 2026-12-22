#ifndef __ENGINE_PROJECT_TEMPLATES_H__
#define __ENGINE_PROJECT_TEMPLATES_H__

#include "project.h"

#include <filesystem>
#include <string>
#include <vector>

namespace quark
{
    enum class ECreateProjectResult
    {
        SUCCESS = 0,
        FOLDER_NOT_EMPTY = 1,
        WRITE_FAILED = 2,
        INVALID_NAME = 3
    };

    struct SProjectTemplate
    {
        std::string m_Id;
        std::string m_Name;
        std::string m_Description;
        EProjectMode m_Mode = EProjectMode::MODE_3D;
        std::filesystem::path m_ContentPath;
        std::filesystem::path m_PreviewPath;
    };

    class CProjectTemplates
    {
    public:
        static std::vector<SProjectTemplate> Find(const std::filesystem::path& directory);
        static ECreateProjectResult Create(const SProjectTemplate& projectTemplate,
                                           const std::filesystem::path& directory, const std::string& name);
    };
} // quark

#endif // __ENGINE_PROJECT_TEMPLATES_H__
