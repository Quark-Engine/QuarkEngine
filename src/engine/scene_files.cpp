#include "engine/scene_files.h"

#include <algorithm>
#include <array>
#include <string_view>

namespace quark
{
    std::vector<std::string> CSceneFiles::Find(const std::filesystem::path& projectRoot, ESceneSearch search,
                                               std::error_code& error)
    {
        std::vector<std::string> vSceneFiles;
        std::filesystem::recursive_directory_iterator iterator(
            projectRoot, std::filesystem::directory_options::skip_permission_denied, error);
        const std::filesystem::recursive_directory_iterator end;
        while (!error && iterator != end)
        {
            const std::filesystem::path& path = iterator->path();
            std::error_code typeError;
            if (iterator->is_directory(typeError))
            {
                if (IsIgnoredDirectory(path.filename().string(), search))
                {
                    iterator.disable_recursion_pending();
                }
            }
            else if (iterator->is_regular_file(typeError) && IsSceneFile(path))
            {
                vSceneFiles.push_back(path.lexically_relative(projectRoot).generic_string());
            }
            iterator.increment(error);
        }
        std::sort(vSceneFiles.begin(), vSceneFiles.end());
        return vSceneFiles;
    }

    bool CSceneFiles::IsIgnoredDirectory(const std::string& name, ESceneSearch search)
    {
        constexpr std::array<std::string_view, 4> aIgnoredNames = { "Build", "build", "Debug", "Release" };
        return (name == "resources" && search == ESceneSearch::PROJECT) || name.starts_with('.') ||
            name.starts_with("cmake-build") ||
            std::find(aIgnoredNames.begin(), aIgnoredNames.end(), name) != aIgnoredNames.end();
    }

    bool CSceneFiles::IsSceneFile(const std::filesystem::path& path)
    {
        constexpr std::array<std::string_view, 4> aIgnoredNames = { "build_settings.json", "compile_commands.json",
                                                                    "project.json", "quark_project.json" };
        const std::string name = path.filename().string();
        return path.extension() == ".json" && !name.starts_with('.') &&
            std::find(aIgnoredNames.begin(), aIgnoredNames.end(), name) == aIgnoredNames.end();
    }
} // quark
