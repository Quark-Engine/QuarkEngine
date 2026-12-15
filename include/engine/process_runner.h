#ifndef __ENGINE_PROCESS_RUNNER_H__
#define __ENGINE_PROCESS_RUNNER_H__

#include <functional>
#include <string>

namespace quark
{
    class CProcessRunner
    {
    public:
        using FLineCallback = std::function<void(const std::string& line)>;

        static bool Run(const std::string& command, const FLineCallback& lineCallback, int& outExitCode);
    };
} // quark

#endif // __ENGINE_PROCESS_RUNNER_H__
