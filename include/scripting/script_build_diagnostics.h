#ifndef __SCRIPTING_SCRIPT_BUILD_DIAGNOSTICS_H__
#define __SCRIPTING_SCRIPT_BUILD_DIAGNOSTICS_H__

#include <string>
#include <vector>

namespace quark::script
{
    struct SScriptBuildDiagnostic
    {
        bool m_IsError = true;
        std::string m_Message;
        std::string m_File;
        int m_Line = 0;
    };

    class CScriptBuildDiagnostics
    {
    public:
        static std::vector<SScriptBuildDiagnostic> Parse(const std::string& buildOutput);
        static bool HasErrors(const std::vector<SScriptBuildDiagnostic>& vDiagnostics);
        static std::string Format(const SScriptBuildDiagnostic& diagnostic);
        static std::string Summarize(const std::string& buildOutput);
    };
} // quark::script

#endif // __SCRIPTING_SCRIPT_BUILD_DIAGNOSTICS_H__
