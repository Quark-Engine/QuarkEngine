#include "scripting/script_field_accessors.h"

#include "scripting/script_component.h"
#include "scripting/script_header_parser.h"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace quark::script
{
    namespace
    {
        std::string ReadTextFile(const fs::path& path)
        {
            std::ifstream file(path, std::ios::binary);
            return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
        }

        const char* FieldValueType(EScriptFieldType type)
        {
            switch (type)
            {
                case EScriptFieldType::FLOAT:
                    return "float";
                case EScriptFieldType::INT:
                    return "int";
                case EScriptFieldType::BOOL:
                    return "bool";
                case EScriptFieldType::STRING:
                    return "::std::string";
                case EScriptFieldType::VEC3:
                    return "::Vec3";
                case EScriptFieldType::COLOR:
                    return "::Color";
                case EScriptFieldType::ENTITY_REF:
                    return "::quark::script::SEntityRef";
                case EScriptFieldType::ASSET_REF:
                    return "::quark::script::SAssetRef";
            }
            return "float";
        }

        std::string MakeFieldAccessor(const SParsedScriptInfo& script)
        {
            std::string saveFields;
            std::string loadFields;
            std::string code = "\nextern \"C\" QUARK_SCRIPT_API bool SetField_" + script.m_ClassName +
                "(::quark::script::IScript* pScript, const char* pField, const void* pValue)\n{\n    ::" +
                script.m_ClassName + "& script = *static_cast<::" + script.m_ClassName +
                "*>(pScript);\n    const ::std::string field = pField;\n";
            for (const SScriptField& field : script.m_vFields)
            {
                if (std::find(script.m_vUnlistedFields.begin(), script.m_vUnlistedFields.end(), field.m_Name) ==
                    script.m_vUnlistedFields.end())
                {
                    continue;
                }
                code += "    if (field == \"" + field.m_Name + "\")\n    {\n" +
                    "        return ::quark::script::detail::AssignField(script." + field.m_Name +
                    ", *static_cast<const " + FieldValueType(field.m_Type) + "*>(pValue));\n    }\n";
                const std::string arguments = "(data, \"" + field.m_Name + "\", script." + field.m_Name + ");\n";
                saveFields += "    ::quark::script::detail::SaveField" + arguments;
                loadFields += "    ::quark::script::detail::LoadField" + arguments;
            }
            return code + "    return false;\n}\n\nextern \"C\" QUARK_SCRIPT_API void SaveFields_" +
                script.m_ClassName +
                "(const ::quark::script::IScript* pScript, ::quark::script::CSaveData& data)\n{\n    const ::" +
                script.m_ClassName + "& script = *static_cast<const ::" + script.m_ClassName + "*>(pScript);\n" +
                saveFields + "}\n\nextern \"C\" QUARK_SCRIPT_API void LoadFields_" + script.m_ClassName +
                "(::quark::script::IScript* pScript, const ::quark::script::CSaveData& data)\n{\n    ::" +
                script.m_ClassName + "& script = *static_cast<::" + script.m_ClassName + "*>(pScript);\n" + loadFields +
                "}\n";
        }
    } // anonymous

    void CScriptFieldAccessors::Write(const std::string& projectPath, const fs::path& buildDir,
                                      std::vector<fs::path>& vSources)
    {
        std::vector<SParsedScriptInfo> vScripts = CScriptHeaderParser::ScanProjectScripts(projectPath);
        std::erase_if(vScripts,
                      [](const SParsedScriptInfo& script)
                      {
                          return script.m_vUnlistedFields.empty();
                      });
        for (size_t i = 0; i < vSources.size() && !vScripts.empty(); ++i)
        {
            const std::string source = ReadTextFile(vSources[i]);
            std::string accessors;
            std::erase_if(vScripts,
                          [&](const SParsedScriptInfo& script)
                          {
                              if (source.find("REGISTER_SCRIPT(" + script.m_ClassName + ")") == std::string::npos)
                              {
                                  return false;
                              }
                              accessors += MakeFieldAccessor(script);
                              return true;
                          });
            if (accessors.empty())
            {
                continue;
            }
            const fs::path wrapper = buildDir / ("script_fields_" + std::to_string(i) + ".cpp");
            std::ofstream output(wrapper, std::ios::binary | std::ios::trunc);
            output << "#include \"" << vSources[i].generic_string() << "\"\n" << accessors;
            output.close();
            if (output)
            {
                vSources[i] = wrapper;
            }
        }
    }
} // quark::script
