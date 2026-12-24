#include "scripting/script_header_parser.h"

#include "QuarkEngine/SDK.h"
#include "scripting/script_component.h"
#include "scripting/script_project_layout.h"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <initializer_list>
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

        bool IsQuote(const std::string& text, size_t position)
        {
            if (text[position] == '"')
            {
                return true;
            }
            return text[position] == '\'' &&
                (position == 0 || !std::isalnum(static_cast<unsigned char>(text[position - 1])));
        }

        size_t FindClosingQuote(const std::string& text, size_t open)
        {
            size_t position = open + 1;
            while (position < text.size() && text[position] != text[open])
            {
                position += text[position] == '\\' ? 2 : 1;
            }
            return position < text.size() ? position : std::string::npos;
        }

        size_t FindClosingBracket(const std::string& text, size_t open)
        {
            int depth = 0;
            for (size_t i = open; i < text.size(); ++i)
            {
                if (IsQuote(text, i))
                {
                    i = FindClosingQuote(text, i);
                    if (i == std::string::npos)
                    {
                        return std::string::npos;
                    }
                    continue;
                }
                if (text[i] == '(' || text[i] == '[' || text[i] == '{')
                {
                    ++depth;
                }
                else if (text[i] == ')' || text[i] == ']' || text[i] == '}')
                {
                    --depth;
                    if (depth == 0)
                    {
                        return i;
                    }
                }
            }
            return std::string::npos;
        }

        bool IsFunctionHead(const std::string& statement)
        {
            const size_t parenthesis = statement.find('(');
            const size_t assignment = statement.find('=');
            return parenthesis != std::string::npos &&
                (assignment == std::string::npos || parenthesis < assignment ||
                 statement.find("operator") != std::string::npos);
        }

        bool StartsWithKeyword(const std::string& statement, std::initializer_list<const char*> keywords)
        {
            return std::any_of(keywords.begin(), keywords.end(),
                               [&statement](const char* pKeyword)
                               {
                                   return statement.rfind(std::string(pKeyword) + " ", 0) == 0;
                               });
        }

        bool IsIdentifier(const std::string& name)
        {
            return !name.empty() && !std::isdigit(static_cast<unsigned char>(name.front())) &&
                std::all_of(name.begin(), name.end(),
                            [](char character)
                            {
                                return character == '_' || std::isalnum(static_cast<unsigned char>(character));
                            });
        }

        std::vector<std::string> CollectPublicMembers(const std::string& body)
        {
            std::vector<std::string> vMembers;
            std::string statement;
            bool isPublic = false;
            for (size_t i = 0; i < body.size(); ++i)
            {
                const char character = body[i];
                if (character == '#')
                {
                    i = std::min(body.find('\n', i), body.size());
                    continue;
                }
                const bool quoted = IsQuote(body, i);
                if (quoted || character == '(' || character == '[' || character == '{')
                {
                    const size_t end = quoted ? FindClosingQuote(body, i) : FindClosingBracket(body, i);
                    if (end == std::string::npos)
                    {
                        break;
                    }
                    const std::string head = Trim(statement);
                    const size_t next = body.find_first_not_of(" \t\r\n", end + 1);
                    const bool initializer = next != std::string::npos && (body[next] == ',' || body[next] == '{');
                    if (character == '(' && head == "QUARK_PROPERTIES")
                    {
                        statement.clear();
                    }
                    else if (character == '{' && IsFunctionHead(head) && !initializer)
                    {
                        statement.clear();
                    }
                    else
                    {
                        statement.append(body, i, end - i + 1);
                    }
                    i = end;
                    continue;
                }
                if (character == ':')
                {
                    const std::string label = Trim(statement);
                    if (label == "public" || label == "private" || label == "protected")
                    {
                        isPublic = label == "public";
                        statement.clear();
                        continue;
                    }
                }
                if (character == ';')
                {
                    const std::string member = Trim(statement);
                    if (isPublic && !member.empty())
                    {
                        vMembers.push_back(member);
                    }
                    statement.clear();
                    continue;
                }
                statement += character;
            }
            return vMembers;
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
        outInfo.m_vUnlistedFields.clear();

        const size_t classBodyEnd = FindClosingBracket(content, classBodyStart - 1);
        if (classBodyEnd == std::string::npos)
        {
            return false;
        }

        const std::string body = content.substr(classBodyStart, classBodyEnd - classBodyStart);
        for (const std::string& statement : CollectPublicMembers(body))
        {
            const std::string declaration = Trim(statement.substr(0, statement.find('=')));
            if (declaration.find('(') != std::string::npos ||
                StartsWithKeyword(statement, { "using", "typedef", "struct", "class", "enum", "union", "friend" }))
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
            else if (const size_t brace = decl.find('{'); brace != std::string::npos && decl.back() == '}')
            {
                defaultValStr = Trim(decl.substr(brace + 1, decl.size() - brace - 2));
                decl = Trim(decl.substr(0, brace));
                if (decl.rfind("Vec3", 0) == 0 || decl.rfind("Vector3", 0) == 0 || decl.rfind("Color", 0) == 0 ||
                    decl.rfind("qc::", 0) == 0)
                {
                    defaultValStr = "{" + defaultValStr + "}";
                }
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
            if (!IsIdentifier(nameToken))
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
            if (content.find("QUARK_FIELD(" + field.m_Name + ")") == std::string::npos)
            {
                outInfo.m_vUnlistedFields.push_back(field.m_Name);
            }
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
