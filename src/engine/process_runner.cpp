#include "engine/process_runner.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cstdio>
#endif

#include <vector>

namespace quark
{
    namespace
    {
        void EmitLines(std::string& pending, const CProcessRunner::FLineCallback& lineCallback)
        {
            size_t newline = pending.find('\n');
            while (newline != std::string::npos)
            {
                std::string line = pending.substr(0, newline);
                if (!line.empty() && line.back() == '\r')
                {
                    line.pop_back();
                }
                if (lineCallback)
                {
                    lineCallback(line);
                }
                pending.erase(0, newline + 1);
                newline = pending.find('\n');
            }
        }

#ifdef _WIN32
        std::wstring Utf8ToWide(const std::string& text)
        {
            if (text.empty())
            {
                return {};
            }
            const int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0);
            std::wstring wide(static_cast<size_t>(size), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), wide.data(), size);
            return wide;
        }
#endif
    } // anonymous

    bool CProcessRunner::Run(const std::string& command, const FLineCallback& lineCallback, int& outExitCode)
    {
        outExitCode = -1;
        std::string pending;
#ifdef _WIN32
        SECURITY_ATTRIBUTES security = {};
        security.nLength = sizeof(security);
        security.bInheritHandle = TRUE;
        HANDLE readPipe = nullptr;
        HANDLE writePipe = nullptr;
        if (!CreatePipe(&readPipe, &writePipe, &security, 0))
        {
            return false;
        }
        SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);
        HANDLE nullInput =
            CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &security, OPEN_EXISTING, 0, nullptr);

        STARTUPINFOW startup = {};
        startup.cb = sizeof(startup);
        startup.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        startup.wShowWindow = SW_HIDE;
        startup.hStdInput = nullInput != INVALID_HANDLE_VALUE ? nullInput : nullptr;
        startup.hStdOutput = writePipe;
        startup.hStdError = writePipe;

        std::wstring commandLine = L"cmd.exe /d /s /c \"" + Utf8ToWide(command) + L"\"";
        PROCESS_INFORMATION process = {};
        const BOOL started = CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                                            nullptr, nullptr, &startup, &process);
        CloseHandle(writePipe);
        if (nullInput != INVALID_HANDLE_VALUE)
        {
            CloseHandle(nullInput);
        }
        if (!started)
        {
            CloseHandle(readPipe);
            return false;
        }

        std::vector<char> vBuffer(4096);
        DWORD bytesRead = 0;
        while (ReadFile(readPipe, vBuffer.data(), static_cast<DWORD>(vBuffer.size()), &bytesRead, nullptr) &&
               bytesRead > 0)
        {
            pending.append(vBuffer.data(), bytesRead);
            EmitLines(pending, lineCallback);
        }
        CloseHandle(readPipe);
        WaitForSingleObject(process.hProcess, INFINITE);
        DWORD exitCode = 1;
        GetExitCodeProcess(process.hProcess, &exitCode);
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        outExitCode = static_cast<int>(exitCode);
#else
        FILE* pPipe = popen((command + " 2>&1").c_str(), "r");
        if (!pPipe)
        {
            return false;
        }
        char aLine[1024];
        while (fgets(aLine, sizeof(aLine), pPipe) != nullptr)
        {
            pending += aLine;
            EmitLines(pending, lineCallback);
        }
        outExitCode = pclose(pPipe);
#endif
        if (!pending.empty() && lineCallback)
        {
            lineCallback(pending);
        }
        return true;
    }
} // quark
