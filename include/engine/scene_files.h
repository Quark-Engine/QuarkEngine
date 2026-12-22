#ifndef __ENGINE_SCENE_FILES_H__
#define __ENGINE_SCENE_FILES_H__

#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace quark
{
    enum class ESceneSearch
    {
        PROJECT,
        PROJECT_AND_RESOURCES
    };

    class CSceneFiles
    {
    public:
        static std::vector<std::string> Find(const std::filesystem::path& projectRoot, ESceneSearch search,
                                             std::error_code& error);

    private:
        static bool IsIgnoredDirectory(const std::string& name, ESceneSearch search);
        static bool IsSceneFile(const std::filesystem::path& path);
    };
} // quark

#endif // __ENGINE_SCENE_FILES_H__
