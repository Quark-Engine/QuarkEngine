#ifndef __SCRIPTING_SCRIPT_HEADER_PARSER_H__
#define __SCRIPTING_SCRIPT_HEADER_PARSER_H__

#include "scripting/script_component.h"

#include <string>
#include <vector>

namespace quark::script
{
    struct SParsedScriptInfo
    {
        std::string m_ClassName;
        std::string m_HeaderPath;
        std::vector<SScriptField> m_vFields;
        std::vector<std::string> m_vUnlistedFields;
    };

    class CScriptHeaderParser
    {
    public:
        static bool ParseHeader(const std::string& filePath, SParsedScriptInfo& outInfo);
        static std::vector<SParsedScriptInfo> ScanProjectScripts(const std::string& projectPath);
    };
} // quark::script

#endif // __SCRIPTING_SCRIPT_HEADER_PARSER_H__
