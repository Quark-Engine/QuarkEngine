#ifndef __SCRIPTING_SCRIPT_TEMPLATE_H__
#define __SCRIPTING_SCRIPT_TEMPLATE_H__

#include <filesystem>
#include <string>

namespace quark::script
{
    class CScriptTemplate
    {
    public:
        static std::string MakeClassName(const std::string& name);
        static bool Create(const std::filesystem::path& directory, const std::string& name, std::string& errorMessage);
    };
} // quark::script

#endif // __SCRIPTING_SCRIPT_TEMPLATE_H__
