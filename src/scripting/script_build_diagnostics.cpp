#include "scripting/script_build_diagnostics.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <iterator>
#include <sstream>
#include <string_view>

namespace quark::script
{
    namespace
    {
        constexpr size_t MAX_DIAGNOSTICS = 100;
        constexpr size_t MAX_CONTEXT_LINES = 12;

        struct SSeverityMarker
        {
            std::string_view m_Text;
            bool m_IsError = true;
        };

        constexpr SSeverityMarker SEVERITY_MARKERS[] = {
            { "fatal error", true },
            { "error", true },
            { "warning", false },
        };

        bool IsDigit(char character)
        {
            return std::isdigit(static_cast<unsigned char>(character)) != 0;
        }

        std::string TrimRight(std::string text)
        {
            while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())))
            {
                text.pop_back();
            }
            return text;
        }

        bool ParseGnuLocation(std::string_view prefix, SScriptBuildDiagnostic& outDiagnostic)
        {
            int aNumbers[2] = {};
            int numberCount = 0;
            size_t end = prefix.size();
            while (numberCount < 2)
            {
                size_t start = end;
                while (start > 0 && IsDigit(prefix[start - 1]))
                {
                    --start;
                }
                if (start == end || start < 2 || prefix[start - 1] != ':')
                {
                    break;
                }
                aNumbers[numberCount++] = std::atoi(std::string(prefix.substr(start, end - start)).c_str());
                end = start - 1;
            }
            if (numberCount == 0 || end == 0)
            {
                return false;
            }
            outDiagnostic.m_File = std::string(prefix.substr(0, end));
            outDiagnostic.m_Line = aNumbers[numberCount - 1];
            return true;
        }

        bool ParseMsvcLocation(std::string_view prefix, SScriptBuildDiagnostic& outDiagnostic)
        {
            if (prefix.empty() || prefix.back() != ')')
            {
                return false;
            }
            const size_t open = prefix.rfind('(');
            if (open == std::string_view::npos || open == 0 || open + 1 >= prefix.size() || !IsDigit(prefix[open + 1]))
            {
                return false;
            }
            outDiagnostic.m_File = std::string(prefix.substr(0, open));
            outDiagnostic.m_Line = std::atoi(std::string(prefix.substr(open + 1)).c_str());
            return true;
        }

        bool ParseCompilerLine(const std::string& line, SScriptBuildDiagnostic& outDiagnostic)
        {
            for (const SSeverityMarker& marker : SEVERITY_MARKERS)
            {
                const std::string needle = ": " + std::string(marker.m_Text);
                const size_t position = line.find(needle);
                if (position == std::string::npos || position == 0)
                {
                    continue;
                }
                const size_t afterMarker = position + needle.size();
                if (afterMarker >= line.size() || (line[afterMarker] != ':' && line[afterMarker] != ' '))
                {
                    continue;
                }
                const std::string_view prefix(line.data(), position);
                if (!ParseGnuLocation(prefix, outDiagnostic) && !ParseMsvcLocation(prefix, outDiagnostic))
                {
                    continue;
                }
                outDiagnostic.m_IsError = marker.m_IsError;
                outDiagnostic.m_Message = line.substr(position + 2);
                return true;
            }
            return false;
        }

        bool ParseLinkerLine(const std::string& line, SScriptBuildDiagnostic& outDiagnostic)
        {
            static constexpr std::string_view LINKER_MARKERS[] = {
                "undefined reference to",  "multiple definition of", "undefined symbol", "error LNK",
                "cannot open output file",
            };
            for (const std::string_view marker : LINKER_MARKERS)
            {
                const size_t position = line.find(marker);
                if (position == std::string::npos)
                {
                    continue;
                }
                outDiagnostic.m_IsError = true;
                outDiagnostic.m_Message = "link error: " + line.substr(position);
                std::string_view prefix(line.data(), position);
                while (!prefix.empty() && (prefix.back() == ' ' || prefix.back() == ':'))
                {
                    prefix.remove_suffix(1);
                }
                const size_t toolEnd = prefix.find("ld.exe: ");
                if (toolEnd != std::string_view::npos)
                {
                    prefix.remove_prefix(toolEnd + 8);
                }
                ParseGnuLocation(prefix, outDiagnostic);
                return true;
            }
            return false;
        }

        bool IsContextLine(const std::string& line)
        {
            return !line.empty() &&
                (std::isspace(static_cast<unsigned char>(line.front())) != 0 ||
                 line.find(": note:") != std::string::npos);
        }

        bool IsSameDiagnostic(const SScriptBuildDiagnostic& first, const SScriptBuildDiagnostic& second)
        {
            return first.m_File == second.m_File && first.m_Line == second.m_Line &&
                first.m_Message.compare(0, first.m_Message.find('\n'), second.m_Message, 0,
                                        second.m_Message.find('\n')) == 0;
        }

        std::vector<std::string> SplitLines(const std::string& text)
        {
            std::vector<std::string> vLines;
            std::istringstream stream(text);
            std::string line;
            while (std::getline(stream, line))
            {
                line = TrimRight(std::move(line));
                line.erase(0, std::min(line.find_first_not_of(" \t"), line.size()));
                if (!line.empty())
                {
                    vLines.push_back(std::move(line));
                }
            }
            return vLines;
        }

        bool IsToolError(const std::string& line)
        {
            static constexpr std::string_view TOOL_MARKERS[] = { ": error:", ": fatal error:", "ninja: fatal:",
                                                                 "ld.exe: ", "/ld: " };
            return line.find("collect2") == std::string::npos && line.find("warning:") == std::string::npos &&
                std::any_of(std::begin(TOOL_MARKERS), std::end(TOOL_MARKERS),
                            [&line](std::string_view marker)
                            {
                                return line.find(marker) != std::string::npos;
                            });
        }

        bool IsProgressLine(const std::string& line)
        {
            return line.rfind("-- ", 0) == 0 || line.front() == '[' || line.rfind("ninja: build stopped", 0) == 0;
        }
    } // anonymous

    std::vector<SScriptBuildDiagnostic> CScriptBuildDiagnostics::Parse(const std::string& buildOutput)
    {
        std::vector<SScriptBuildDiagnostic> vDiagnostics;
        std::istringstream stream(buildOutput);
        std::string line;
        size_t contextLines = 0;
        bool collectsContext = false;
        while (std::getline(stream, line))
        {
            line = TrimRight(std::move(line));
            SScriptBuildDiagnostic diagnostic;
            if (ParseCompilerLine(line, diagnostic) || ParseLinkerLine(line, diagnostic))
            {
                const bool isKnown = std::any_of(vDiagnostics.begin(), vDiagnostics.end(),
                                                 [&diagnostic](const SScriptBuildDiagnostic& other)
                                                 {
                                                     return IsSameDiagnostic(diagnostic, other);
                                                 });
                collectsContext = !isKnown && vDiagnostics.size() < MAX_DIAGNOSTICS;
                contextLines = 0;
                if (collectsContext)
                {
                    vDiagnostics.push_back(std::move(diagnostic));
                }
                continue;
            }
            if (!collectsContext)
            {
                continue;
            }
            if (!IsContextLine(line) || contextLines >= MAX_CONTEXT_LINES)
            {
                collectsContext = false;
                continue;
            }
            vDiagnostics.back().m_Message += '\n' + line;
            ++contextLines;
        }
        return vDiagnostics;
    }

    bool CScriptBuildDiagnostics::HasErrors(const std::vector<SScriptBuildDiagnostic>& vDiagnostics)
    {
        return std::any_of(vDiagnostics.begin(), vDiagnostics.end(),
                           [](const SScriptBuildDiagnostic& diagnostic)
                           {
                               return diagnostic.m_IsError;
                           });
    }

    std::string CScriptBuildDiagnostics::Format(const SScriptBuildDiagnostic& diagnostic)
    {
        if (diagnostic.m_File.empty() || diagnostic.m_Line <= 0)
        {
            return diagnostic.m_Message;
        }
        return std::filesystem::path(diagnostic.m_File).filename().string() + ":" + std::to_string(diagnostic.m_Line) +
            ": " + diagnostic.m_Message;
    }

    std::string CScriptBuildDiagnostics::Summarize(const std::string& buildOutput)
    {
        for (const SScriptBuildDiagnostic& diagnostic : Parse(buildOutput))
        {
            if (diagnostic.m_IsError)
            {
                const std::string text = Format(diagnostic);
                return text.substr(0, text.find('\n'));
            }
        }

        const std::vector<std::string> vLines = SplitLines(buildOutput);
        for (size_t i = 0; i < vLines.size(); ++i)
        {
            if (vLines[i].rfind("CMake Error", 0) == 0)
            {
                std::string reason = vLines[i];
                while (reason.back() == ':' && ++i < vLines.size())
                {
                    reason += ' ' + vLines[i];
                }
                return reason;
            }
            if (IsToolError(vLines[i]))
            {
                return vLines[i];
            }
        }
        const auto lastMessage = std::find_if_not(vLines.rbegin(), vLines.rend(), IsProgressLine);
        if (lastMessage != vLines.rend())
        {
            return *lastMessage;
        }
        return vLines.empty() ? std::string() : vLines.back();
    }
} // quark::script
