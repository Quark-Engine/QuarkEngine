#include "engine/bundled_devkit.h"

#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace quark
{
    namespace
    {
        bool IsDevkitComplete(const fs::path& devkitDirectory)
        {
            const fs::path binDirectory = devkitDirectory / "bin";
            std::error_code ec;
            return fs::is_regular_file(binDirectory / "cmake.exe", ec) &&
                fs::is_regular_file(binDirectory / "g++.exe", ec) &&
                fs::is_regular_file(binDirectory / "gcc.exe", ec) &&
                fs::is_regular_file(binDirectory / "ninja.exe", ec) &&
                fs::is_regular_file(binDirectory / "windres.exe", ec) &&
                fs::is_regular_file(binDirectory / "ar.exe", ec) &&
                fs::is_regular_file(binDirectory / "ranlib.exe", ec);
        }

#ifdef _WIN32
        fs::path WindowsTarExecutable()
        {
            std::wstring systemDirectory(MAX_PATH, L'\0');
            const UINT pathLength = GetSystemDirectoryW(systemDirectory.data(),
                                                        static_cast<UINT>(systemDirectory.size()));
            if (pathLength == 0 || pathLength >= systemDirectory.size())
            {
                return {};
            }
            systemDirectory.resize(pathLength);
            return fs::path(systemDirectory) / "tar.exe";
        }

        bool RunHidden(const fs::path& executable, const std::wstring& arguments, std::string& errorMessage)
        {
            std::wstring commandLine = L"\"" + executable.wstring() + L"\" " + arguments;
            STARTUPINFOW startupInfo{};
            startupInfo.cb = sizeof(startupInfo);
            PROCESS_INFORMATION processInfo{};
            if (!CreateProcessW(nullptr, commandLine.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                                nullptr, nullptr, &startupInfo, &processInfo))
            {
                errorMessage = "Failed to start " + executable.filename().string();
                return false;
            }
            WaitForSingleObject(processInfo.hProcess, INFINITE);
            DWORD exitCode = 1;
            GetExitCodeProcess(processInfo.hProcess, &exitCode);
            CloseHandle(processInfo.hThread);
            CloseHandle(processInfo.hProcess);
            if (exitCode != 0)
            {
                errorMessage = executable.filename().string() + " exited with code " + std::to_string(exitCode);
                return false;
            }
            return true;
        }
#endif
    } // anonymous

    fs::path BundledDevkitDirectory(const fs::path& executableDirectory)
    {
        return executableDirectory / "toolchain" / "windows" / "devkit";
    }

    bool ExtractBundledDevkit(const fs::path& executableDirectory, std::string& errorMessage)
    {
#ifdef _WIN32
        const fs::path devkitDirectory = BundledDevkitDirectory(executableDirectory);
        const fs::path archivePath = devkitDirectory / "devkit.zip";
        std::error_code ec;
        if (!fs::is_regular_file(archivePath, ec))
        {
            if (IsDevkitComplete(devkitDirectory))
            {
                return true;
            }
            errorMessage = "The bundled Windows toolchain is missing: " + devkitDirectory.string();
            return false;
        }

        const fs::path tarExecutable = WindowsTarExecutable();
        if (tarExecutable.empty() || !fs::is_regular_file(tarExecutable, ec))
        {
            errorMessage = "Could not find Windows tar.exe to extract the bundled toolchain";
            return false;
        }

        const std::wstring arguments = L"-xf \"" + archivePath.wstring() + L"\" -C \"" +
            devkitDirectory.parent_path().wstring() + L"\"";
        if (!RunHidden(tarExecutable, arguments, errorMessage))
        {
            errorMessage = "Failed to extract the bundled toolchain: " + errorMessage;
            return false;
        }
        if (!IsDevkitComplete(devkitDirectory))
        {
            errorMessage = "The bundled Windows toolchain archive is incomplete";
            return false;
        }

        fs::remove(archivePath, ec);
        return true;
#else
        (void)executableDirectory;
        (void)errorMessage;
        return true;
#endif
    }

} // quark
