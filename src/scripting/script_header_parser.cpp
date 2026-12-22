#include "scripting/script_header_parser.h"

#include "QuarkEngine/SDK.h"
#include "scripting/script_component.h"
#include "scripting/script_project_layout.h"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;

namespace quark::script
{
    namespace
    {
        std::string Trim(const std::string& str)
        {
            size_t first = str.find_first_not_of(" \t\r\n");
            if (first == std::string::npos)
            {
                return "";
            }
            size_t last = str.find_last_not_of(" \t\r\n");
            return str.substr(first, (last - first + 1));
        }

        std::string StripComments(const std::string& source)
        {
            std::string result;
            result.reserve(source.size());

            bool inBlockComment = false;
            bool inLineComment = false;
            bool inString = false;

            for (size_t i = 0; i < source.size(); ++i)
            {
                char c = source[i];
                char next = (i + 1 < source.size()) ? source[i + 1] : '\0';

                if (inBlockComment)
                {
                    if (c == '*' && next == '/')
                    {
                        inBlockComment = false;
                        ++i;
                    }
                    continue;
                }

                if (inLineComment)
                {
                    if (c == '\n' || c == '\r')
                    {
                        inLineComment = false;
                        result += c;
                    }
                    continue;
                }

                if (inString)
                {
                    result += c;
                    if (c == '\\' && next != '\0')
                    {
                        result += next;
                        ++i;
                    }
                    else if (c == '"')
                    {
                        inString = false;
                    }
                    continue;
                }

                if (c == '/' && next == '*')
                {
                    inBlockComment = true;
                    ++i;
                    continue;
                }

                if (c == '/' && next == '/')
                {
                    inLineComment = true;
                    ++i;
                    continue;
                }

                if (c == '"')
                {
                    inString = true;
                    result += c;
                    continue;
                }

                result += c;
            }

            return result;
        }
    } // anonymous

    bool CScriptHeaderParser::ParseHeader(const std::string& filePath, SParsedScriptInfo& outInfo)
    {
        std::ifstream file(filePath);
        if (!file.is_open())
        {
            return false;
        }

        std::stringstream buffer;
        buffer << file.rdbuf();
        std::string content = StripComments(buffer.str());

        size_t classPos = content.find("class ");
        std::string className;
        size_t classBodyStart = std::string::npos;

        while (classPos != std::string::npos)
        {
            size_t nameStart = content.find_first_not_of(" \t\r\n", classPos + 6);
            if (nameStart == std::string::npos)
            {
                break;
            }

            size_t nameEnd = content.find_first_of(" \t\r\n:{", nameStart);
            if (nameEnd == std::string::npos)
            {
                break;
            }

            std::string candidateName = content.substr(nameStart, nameEnd - nameStart);

            size_t colonPos = content.find(':', nameEnd);
            size_t openBrace = content.find('{', nameEnd);

            if (colonPos != std::string::npos && colonPos < openBrace)
            {
                std::string inheritance = content.substr(colonPos + 1, openBrace - (colonPos + 1));
                if (inheritance.find("IScript") != std::string::npos)
                {
                    className = candidateName;
                    classBodyStart = openBrace + 1;
                    break;
                }
            }

            classPos = content.find("class ", classPos + 6);
        }

        if (className.empty() || classBodyStart == std::string::npos)
        {
            return false;
        }

        outInfo.m_ClassName = className;
        outInfo.m_HeaderPath = filePath;
        outInfo.m_vFields.clear();

        int braceDepth = 1;
        size_t classBodyEnd = std::string::npos;
        for (size_t i = classBodyStart; i < content.size(); ++i)
        {
            if (content[i] == '{')
            {
                ++braceDepth;
            }
            else if (content[i] == '}')
            {
                --braceDepth;
                if (braceDepth == 0)
                {
                    classBodyEnd = i;
                    break;
                }
            }
        }

        if (classBodyEnd == std::string::npos)
        {
            return false;
        }

        std::string body = content.substr(classBodyStart, classBodyEnd - classBodyStart);

        bool isPublic = false;
        size_t pos = 0;
        while (pos < body.size())
        {
            size_t nextSemicolon = body.find(';', pos);
            size_t nextColon = body.find(':', pos);

            if (nextColon != std::string::npos && (nextSemicolon == std::string::npos || nextColon < nextSemicolon))
            {
                std::string label = Trim(body.substr(pos, nextColon - pos));
                if (label == "public" || label.find("public") != std::string::npos)
                {
                    isPublic = true;
                }
                else if (label == "private" || label == "protected" || label.find("private") != std::string::npos ||
                         label.find("protected") != std::string::npos)
                {
                    isPublic = false;
                }
                pos = nextColon + 1;
                continue;
            }

            if (nextSemicolon == std::string::npos)
            {
                break;
            }

            std::string statement = Trim(body.substr(pos, nextSemicolon - pos));
            pos = nextSemicolon + 1;

            if (!isPublic || statement.empty())
            {
                continue;
            }

            if (statement.find('(') != std::string::npos || statement.find(')') != std::string::npos)
            {
                continue;
            }
            if (statement.rfind("using ", 0) == 0 || statement.rfind("typedef ", 0) == 0 ||
                statement.rfind("struct ", 0) == 0 || statement.rfind("class ", 0) == 0 ||
                statement.rfind("enum ", 0) == 0 || statement.rfind("friend ", 0) == 0)
            {
                continue;
            }

            std::string decl = statement;
            std::string defaultValStr;
            size_t eqPos = decl.find('=');
            if (eqPos != std::string::npos)
            {
                defaultValStr = Trim(decl.substr(eqPos + 1));
                decl = Trim(decl.substr(0, eqPos));
            }

            std::istringstream iss(decl);
            std::string typeToken;
            std::string nameToken;
            iss >> typeToken;
            if (typeToken == "unsigned" || typeToken == "signed" || typeToken == "std::")
            {
                std::string subType;
                iss >> subType;
                typeToken += " " + subType;
            }
            iss >> nameToken;

            nameToken = Trim(nameToken);
            if (nameToken.empty())
            {
                continue;
            }

            SScriptField field;
            field.m_Name = nameToken;

            if (typeToken == "float" || typeToken == "double")
            {
                field.m_Type = EScriptFieldType::FLOAT;
                if (!defaultValStr.empty())
                {
                    try
                    {
                        std::string num = defaultValStr;
                        if (!num.empty() && (num.back() == 'f' || num.back() == 'F'))
                        {
                            num.pop_back();
                        }
                        field.m_FloatValue = std::stof(num);
                    }
                    catch (...)
                    {
                        field.m_FloatValue = 0.0f;
                    }
                }
            }
            else if (typeToken == "int" || typeToken == "int32_t" || typeToken == "long")
            {
                field.m_Type = EScriptFieldType::INT;
                if (!defaultValStr.empty())
                {
                    try
                    {
                        field.m_IntValue = std::stoi(defaultValStr);
                    }
                    catch (...)
                    {
                        field.m_IntValue = 0;
                    }
                }
            }
            else if (typeToken == "bool")
            {
                field.m_Type = EScriptFieldType::BOOL;
                if (!defaultValStr.empty())
                {
                    field.m_BoolValue = (defaultValStr == "true" || defaultValStr == "1");
                }
            }
            else if (typeToken == "std::string" || typeToken == "string")
            {
                field.m_Type = EScriptFieldType::STRING;
                if (!defaultValStr.empty())
                {
                    if (defaultValStr.size() >= 2 && defaultValStr.front() == '"' && defaultValStr.back() == '"')
                    {
                        field.m_StringValue = defaultValStr.substr(1, defaultValStr.size() - 2);
                    }
                    else
                    {
                        field.m_StringValue = defaultValStr;
                    }
                }
            }
            else if (typeToken == "Vec3" || typeToken == "Vector3" || typeToken == "qc::Vec3")
            {
                field.m_Type = EScriptFieldType::VEC3;
                if (!defaultValStr.empty())
                {
                    size_t braceStart = defaultValStr.find('{');
                    size_t braceEnd = defaultValStr.find('}');
                    if (braceStart != std::string::npos && braceEnd != std::string::npos)
                    {
                        std::string coords = defaultValStr.substr(braceStart + 1, braceEnd - braceStart - 1);
                        std::replace(coords.begin(), coords.end(), ',', ' ');
                        std::istringstream ciss(coords);
                        ciss >> field.m_Vec3Value.x >> field.m_Vec3Value.y >> field.m_Vec3Value.z;
                    }
                }
            }
            else if (typeToken == "Color" || typeToken == "qc::Color")
            {
                field.m_Type = EScriptFieldType::COLOR;
                if (!defaultValStr.empty())
                {
                    size_t braceStart = defaultValStr.find('{');
                    size_t braceEnd = defaultValStr.find('}');
                    if (braceStart != std::string::npos && braceEnd != std::string::npos)
                    {
                        std::string channels = defaultValStr.substr(braceStart + 1, braceEnd - braceStart - 1);
                        std::replace(channels.begin(), channels.end(), ',', ' ');
                        std::istringstream ciss(channels);
                        int r = 255;
                        int g = 255;
                        int b = 255;
                        int a = 255;
                        ciss >> r >> g >> b;
                        if (!(ciss >> a))
                        {
                            a = 255;
                        }
                        field.m_ColorValue = { static_cast<unsigned char>(std::clamp(r, 0, 255)),
                                               static_cast<unsigned char>(std::clamp(g, 0, 255)),
                                               static_cast<unsigned char>(std::clamp(b, 0, 255)),
                                               static_cast<unsigned char>(std::clamp(a, 0, 255)) };
                    }
                }
            }
            else if (typeToken == "SEntityRef" || typeToken == "EntityRef" || typeToken == "quark::script::SEntityRef")
            {
                field.m_Type = EScriptFieldType::ENTITY_REF;
                if (!defaultValStr.empty())
                {
                    try
                    {
                        field.m_EntityIdValue = std::stoi(defaultValStr);
                    }
                    catch (...)
                    {
                        field.m_EntityIdValue = -1;
                    }
                }
            }
            else if (typeToken == "SAssetRef" || typeToken == "AssetRef" || typeToken == "quark::script::SAssetRef" ||
                     typeToken == "SPrefabRef" || typeToken == "PrefabRef" || typeToken == "quark::script::SPrefabRef")
            {
                field.m_Type = EScriptFieldType::ASSET_REF;
                if (typeToken.find("PrefabRef") != std::string::npos)
                {
                    field.m_AssetFilter = ".prefab";
                }
                if (!defaultValStr.empty())
                {
                    size_t firstQuote = defaultValStr.find('"');
                    size_t lastQuote = defaultValStr.rfind('"');
                    if (firstQuote != std::string::npos && lastQuote != std::string::npos && lastQuote > firstQuote)
                    {
                        field.m_AssetPathValue = defaultValStr.substr(firstQuote + 1, lastQuote - firstQuote - 1);
                    }
                }
            }
            else
            {
                continue;
            }

            outInfo.m_vFields.push_back(field);
        }

        return true;
    }

    std::vector<SParsedScriptInfo> CScriptHeaderParser::ScanProjectScripts(const std::string& projectPath)
    {
        std::vector<SParsedScriptInfo> vResults;
        const fs::path root(projectPath);
        std::error_code ec;

        if (!fs::exists(root, ec))
        {
            return vResults;
        }

        for (fs::recursive_directory_iterator iterator(root, fs::directory_options::skip_permission_denied, ec), end;
             !ec && iterator != end; iterator.increment(ec))
        {
            const fs::directory_entry& entry = *iterator;
            if (entry.is_directory(ec) && CScriptProjectLayout::IsIgnoredDirectory(entry.path()))
            {
                iterator.disable_recursion_pending();
                continue;
            }
            if (ec || !entry.is_regular_file(ec))
            {
                ec.clear();
                continue;
            }

            const fs::path path = entry.path();
            const std::string filename = path.filename().string();
            if (filename.rfind(".", 0) == 0)
            {
                continue;
            }

            const std::string ext = path.extension().string();
            if (ext == ".hpp" || ext == ".h")
            {
                SParsedScriptInfo info;
                if (ParseHeader(path.string(), info))
                {
                    vResults.push_back(info);
                }
            }
        }

        return vResults;
    }
} // quark::script
