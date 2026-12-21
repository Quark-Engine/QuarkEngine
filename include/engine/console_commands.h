#ifndef __ENGINE_CONSOLE_COMMANDS_H__
#define __ENGINE_CONSOLE_COMMANDS_H__

#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace quark
{
    using TConsoleArgs = std::vector<std::string>;
    using FConsoleHandler = std::function<void(const TConsoleArgs& vArgs)>;
    using FConsoleOutput = std::function<void(const std::string& text)>;

    struct SConsoleCommand
    {
        std::string m_Name;
        std::string m_Help;
        FConsoleHandler m_Handler;
        const void* m_pOwner = nullptr;
        bool m_FromScript = false;
    };

    struct SConsoleVariable
    {
        std::string m_Name;
        std::string m_Value;
        std::string m_DefaultValue;
        std::string m_Help;
        bool m_FromScript = false;
    };

    class CConsoleCommands
    {
    public:
        static CConsoleCommands& Get();

        bool RegisterCommand(const std::string& name, const std::string& help, FConsoleHandler handler,
                             const void* pOwner = nullptr, bool fromScript = false);
        bool UnregisterCommand(const std::string& name);
        bool RegisterVariable(const std::string& name, const std::string& defaultValue, const std::string& help,
                              bool fromScript = false);
        bool SetVariable(const std::string& name, const std::string& value);
        const SConsoleVariable* FindVariable(const std::string& name) const;
        const SConsoleCommand* FindCommand(const std::string& name) const;
        void RemoveOwner(const void* pOwner);
        void RemoveScriptEntries();

        bool Execute(const std::string& commandLine);
        void Print(const std::string& text);
        void SetOutput(FConsoleOutput output);
        std::vector<std::string> Complete(const std::string& prefix) const;
        std::vector<std::pair<std::string, std::string>> ListCommands() const;
        std::vector<const SConsoleVariable*> ListVariables() const;

        void SetOpen(bool open)
        {
            m_Open = open;
        }
        bool IsOpen() const
        {
            return m_Open;
        }

        static TConsoleArgs Tokenize(const std::string& commandLine);
        static std::string NormalizeName(const std::string& name);

    private:
        CConsoleCommands();

        std::map<std::string, SConsoleCommand> m_Commands;
        std::map<std::string, SConsoleVariable> m_Variables;
        FConsoleOutput m_Output;
        bool m_Open = false;
    };
} // quark

#endif // __ENGINE_CONSOLE_COMMANDS_H__
