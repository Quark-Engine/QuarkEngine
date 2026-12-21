#include "engine/console_commands.h"

#include "QuarkCore/QuarkCore.hpp"

#include <algorithm>
#include <cctype>

namespace quark
{
    namespace
    {
        bool IsValidName(const std::string& name)
        {
            return !name.empty() &&
                std::none_of(name.begin(), name.end(),
                             [](unsigned char c)
                             {
                                 return std::isspace(c) != 0 || c == '"';
                             });
        }

        std::string JoinArgs(const TConsoleArgs& vArgs)
        {
            std::string text;
            for (const std::string& arg : vArgs)
            {
                if (!text.empty())
                {
                    text += ' ';
                }
                text += arg;
            }
            return text;
        }
    } // anonymous

    CConsoleCommands& CConsoleCommands::Get()
    {
        static CConsoleCommands s_Instance;
        return s_Instance;
    }

    CConsoleCommands::CConsoleCommands()
    {
        RegisterCommand("help", "Lists commands and variables, or describes one: help [name]",
                        [](const TConsoleArgs& vArgs)
                        {
                            CConsoleCommands& console = CConsoleCommands::Get();
                            if (!vArgs.empty())
                            {
                                if (const SConsoleCommand* pCommand = console.FindCommand(vArgs[0]))
                                {
                                    console.Print(pCommand->m_Name + " - " + pCommand->m_Help);
                                }
                                else if (const SConsoleVariable* pVariable = console.FindVariable(vArgs[0]))
                                {
                                    console.Print(pVariable->m_Name + " = \"" + pVariable->m_Value + "\" (default \"" +
                                                  pVariable->m_DefaultValue + "\") - " + pVariable->m_Help);
                                }
                                else
                                {
                                    console.Print("Unknown command or variable '" + vArgs[0] + "'");
                                }
                                return;
                            }
                            console.Print("Commands:");
                            for (const auto& [name, help] : console.ListCommands())
                            {
                                console.Print("  " + name + (help.empty() ? "" : " - " + help));
                            }
                            const std::vector<const SConsoleVariable*> vVariables = console.ListVariables();
                            if (!vVariables.empty())
                            {
                                console.Print("Variables (type a name to see it, name value to set):");
                                for (const SConsoleVariable* pVariable : vVariables)
                                {
                                    console.Print("  " + pVariable->m_Name + " = \"" + pVariable->m_Value + "\"" +
                                                  (pVariable->m_Help.empty() ? "" : " - " + pVariable->m_Help));
                                }
                            }
                        });
        RegisterCommand("echo", "Prints its arguments: echo <text>",
                        [](const TConsoleArgs& vArgs)
                        {
                            CConsoleCommands::Get().Print(JoinArgs(vArgs));
                        });
    }

    std::string CConsoleCommands::NormalizeName(const std::string& name)
    {
        std::string normalized;
        normalized.reserve(name.size());
        for (unsigned char c : name)
        {
            normalized.push_back(static_cast<char>(std::tolower(c)));
        }
        return normalized;
    }

    TConsoleArgs CConsoleCommands::Tokenize(const std::string& commandLine)
    {
        TConsoleArgs vTokens;
        std::string current;
        bool inQuotes = false;
        bool hasToken = false;
        for (size_t i = 0; i < commandLine.size(); ++i)
        {
            const char c = commandLine[i];
            if (c == '"')
            {
                inQuotes = !inQuotes;
                hasToken = true;
            }
            else if (c == '\\' && inQuotes && i + 1 < commandLine.size() && commandLine[i + 1] == '"')
            {
                current.push_back('"');
                ++i;
            }
            else if (!inQuotes && std::isspace(static_cast<unsigned char>(c)))
            {
                if (hasToken)
                {
                    vTokens.push_back(std::move(current));
                    current.clear();
                    hasToken = false;
                }
            }
            else
            {
                current.push_back(c);
                hasToken = true;
            }
        }
        if (hasToken)
        {
            vTokens.push_back(std::move(current));
        }
        return vTokens;
    }

    bool CConsoleCommands::RegisterCommand(const std::string& name, const std::string& help, FConsoleHandler handler,
                                           const void* pOwner, bool fromScript)
    {
        const std::string key = NormalizeName(name);
        if (!IsValidName(key) || !handler || m_Variables.count(key) > 0)
        {
            return false;
        }
        SConsoleCommand command;
        command.m_Name = key;
        command.m_Help = help;
        command.m_Handler = std::move(handler);
        command.m_pOwner = pOwner;
        command.m_FromScript = fromScript;
        m_Commands[key] = std::move(command);
        return true;
    }

    bool CConsoleCommands::UnregisterCommand(const std::string& name)
    {
        return m_Commands.erase(NormalizeName(name)) > 0;
    }

    bool CConsoleCommands::RegisterVariable(const std::string& name, const std::string& defaultValue,
                                            const std::string& help, bool fromScript)
    {
        const std::string key = NormalizeName(name);
        if (!IsValidName(key) || m_Commands.count(key) > 0)
        {
            return false;
        }
        const auto it = m_Variables.find(key);
        if (it != m_Variables.end())
        {
            it->second.m_DefaultValue = defaultValue;
            it->second.m_Help = help;
            return true;
        }
        SConsoleVariable variable;
        variable.m_Name = key;
        variable.m_Value = defaultValue;
        variable.m_DefaultValue = defaultValue;
        variable.m_Help = help;
        variable.m_FromScript = fromScript;
        m_Variables.emplace(key, std::move(variable));
        return true;
    }

    bool CConsoleCommands::SetVariable(const std::string& name, const std::string& value)
    {
        const auto it = m_Variables.find(NormalizeName(name));
        if (it == m_Variables.end())
        {
            return false;
        }
        it->second.m_Value = value;
        return true;
    }

    const SConsoleVariable* CConsoleCommands::FindVariable(const std::string& name) const
    {
        const auto it = m_Variables.find(NormalizeName(name));
        return it != m_Variables.end() ? &it->second : nullptr;
    }

    const SConsoleCommand* CConsoleCommands::FindCommand(const std::string& name) const
    {
        const auto it = m_Commands.find(NormalizeName(name));
        return it != m_Commands.end() ? &it->second : nullptr;
    }

    void CConsoleCommands::RemoveOwner(const void* pOwner)
    {
        if (!pOwner)
        {
            return;
        }
        std::erase_if(m_Commands,
                      [pOwner](const auto& entry)
                      {
                          return entry.second.m_pOwner == pOwner;
                      });
    }

    void CConsoleCommands::RemoveScriptEntries()
    {
        std::erase_if(m_Commands,
                      [](const auto& entry)
                      {
                          return entry.second.m_FromScript;
                      });
        std::erase_if(m_Variables,
                      [](const auto& entry)
                      {
                          return entry.second.m_FromScript;
                      });
    }

    bool CConsoleCommands::Execute(const std::string& commandLine)
    {
        TConsoleArgs vTokens = Tokenize(commandLine);
        if (vTokens.empty())
        {
            return true;
        }
        const std::string key = NormalizeName(vTokens.front());
        vTokens.erase(vTokens.begin());

        const auto commandIt = m_Commands.find(key);
        if (commandIt != m_Commands.end())
        {
            const FConsoleHandler handler = commandIt->second.m_Handler;
            handler(vTokens);
            return true;
        }

        const auto variableIt = m_Variables.find(key);
        if (variableIt != m_Variables.end())
        {
            if (!vTokens.empty())
            {
                variableIt->second.m_Value = JoinArgs(vTokens);
            }
            Print(variableIt->second.m_Name + " = \"" + variableIt->second.m_Value + "\"");
            return true;
        }

        Print("Unknown command '" + key + "'. Type help to list commands.");
        return false;
    }

    void CConsoleCommands::Print(const std::string& text)
    {
        if (m_Output)
        {
            m_Output(text);
            return;
        }
        TraceLog(LogLevel::Info, "CONSOLE", text.c_str());
    }

    void CConsoleCommands::SetOutput(FConsoleOutput output)
    {
        m_Output = std::move(output);
    }

    std::vector<std::string> CConsoleCommands::Complete(const std::string& prefix) const
    {
        const std::string key = NormalizeName(prefix);
        std::vector<std::string> vMatches;
        for (const auto& [name, command] : m_Commands)
        {
            if (name.compare(0, key.size(), key) == 0)
            {
                vMatches.push_back(name);
            }
        }
        for (const auto& [name, variable] : m_Variables)
        {
            if (name.compare(0, key.size(), key) == 0)
            {
                vMatches.push_back(name);
            }
        }
        std::sort(vMatches.begin(), vMatches.end());
        return vMatches;
    }

    std::vector<std::pair<std::string, std::string>> CConsoleCommands::ListCommands() const
    {
        std::vector<std::pair<std::string, std::string>> vCommands;
        vCommands.reserve(m_Commands.size());
        for (const auto& [name, command] : m_Commands)
        {
            vCommands.emplace_back(name, command.m_Help);
        }
        return vCommands;
    }

    std::vector<const SConsoleVariable*> CConsoleCommands::ListVariables() const
    {
        std::vector<const SConsoleVariable*> vVariables;
        vVariables.reserve(m_Variables.size());
        for (const auto& [name, variable] : m_Variables)
        {
            vVariables.push_back(&variable);
        }
        return vVariables;
    }
} // quark
