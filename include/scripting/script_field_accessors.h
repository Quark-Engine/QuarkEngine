#ifndef __SCRIPTING_SCRIPT_FIELD_ACCESSORS_H__
#define __SCRIPTING_SCRIPT_FIELD_ACCESSORS_H__

#include <filesystem>
#include <string>
#include <vector>

namespace quark::script
{
    class CScriptFieldAccessors
    {
    public:
        static void Write(const std::string& projectPath, const std::filesystem::path& buildDir,
                          std::vector<std::filesystem::path>& vSources);
    };
} // quark::script

#endif // __SCRIPTING_SCRIPT_FIELD_ACCESSORS_H__
