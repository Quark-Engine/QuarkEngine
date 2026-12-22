#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#define CloseWindow WinCloseWindow
#define ShowCursor WinShowCursor
#define Rectangle WinRectangle
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#undef CloseWindow
#undef ShowCursor
#undef Rectangle
#undef near
#undef far
#endif

#include "editor/editor_desktop.h"

#include "QuarkCore/QuarkCore.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>

namespace
{
    std::string FindProjectFolder(const std::filesystem::path& filePath)
    {
        for (std::filesystem::path folder = filePath.parent_path(); folder.has_relative_path();
             folder = folder.parent_path())
        {
            std::error_code ec;
            for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(folder, ec))
            {
                if (entry.path().extension() == ".quarkproj")
                {
                    return folder.string();
                }
            }
        }
        return {};
    }
} // anonymous

void CDesktopIntegration::OpenUrl(const char* pUrl)
{
#ifdef _WIN32
    system((std::string("start ") + pUrl).c_str());
#elif defined(__APPLE__)
    system((std::string("open ") + pUrl).c_str());
#elif defined(__linux__)
    const std::string command = "xdg-open " + std::string(pUrl);
    const int result = system(command.c_str());
    if (result != 0)
    {
        TraceLog(LogLevel::Error, "EDITOR", TextFormat("Failed to open URL: %s", pUrl));
    }
#else
    TraceLog(LogLevel::Error, "EDITOR", TextFormat("Cannot open URL: %s", pUrl));
#endif
}

bool CDesktopIntegration::OpenFileInCodeEditor(const std::string& filePath, int line)
{
    if (filePath.empty())
    {
        return false;
    }

    std::error_code ec;
    std::filesystem::path resolvedPath(filePath);
    if (std::filesystem::exists(resolvedPath, ec) && !ec)
    {
        const std::filesystem::path absPath = std::filesystem::absolute(resolvedPath, ec);
        if (!ec)
        {
            resolvedPath = absPath;
        }
    }
    const std::string targetPath = resolvedPath.string();
    const std::string projectFolder = FindProjectFolder(resolvedPath);
    const std::string folderArgument = projectFolder.empty() ? "" : "\"" + projectFolder + "\" ";

#ifdef _WIN32
    char aCodePath[MAX_PATH] = {};
    const bool hasVsCode = SearchPathA(nullptr, "code.cmd", nullptr, MAX_PATH, aCodePath, nullptr) != 0 ||
        SearchPathA(nullptr, "code.exe", nullptr, MAX_PATH, aCodePath, nullptr) != 0;
    if (hasVsCode)
    {
        std::string args = folderArgument + "--goto \"" + targetPath;
        if (line > 0)
        {
            args += ":" + std::to_string(line);
        }
        args += "\"";
        const HINSTANCE res = ShellExecuteA(nullptr, "open", aCodePath, args.c_str(), nullptr, SW_HIDE);
        if (reinterpret_cast<intptr_t>(res) > 32)
        {
            return true;
        }
    }

    const HINSTANCE fallbackRes = ShellExecuteA(nullptr, "open", targetPath.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<intptr_t>(fallbackRes) > 32;
#elif defined(__APPLE__)
    std::string targetArg = targetPath;
    if (line > 0)
    {
        targetArg += ":" + std::to_string(line);
    }
    const std::string cmd = "if command -v code >/dev/null 2>&1; then code " + folderArgument + "--goto \"" +
        targetArg + "\" & else open \"" + targetPath + "\" & fi";
    return std::system(cmd.c_str()) == 0;
#elif defined(__linux__)
    std::string targetArg = targetPath;
    if (line > 0)
    {
        targetArg += ":" + std::to_string(line);
    }
    const std::string cmd = "if command -v code >/dev/null 2>&1; then code " + folderArgument + "--goto \"" +
        targetArg + "\" & else xdg-open \"" + targetPath + "\" & fi";
    return std::system(cmd.c_str()) == 0;
#else
    return false;
#endif
}

std::string CDesktopIntegration::OpenFileDialog(const char* pFilterLabel, const char* pFilter)
{
#ifdef _WIN32
    static_cast<void>(pFilterLabel);
    char aPath[MAX_PATH] = {};
    OPENFILENAMEA ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.lpstrFilter = pFilter;
    ofn.lpstrFile = aPath;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_ENABLESIZING;
    if (GetOpenFileNameA(&ofn))
    {
        return aPath;
    }
    return {};

#elif defined(__linux__)
    std::string cmd = "zenity --file-selection ";
    if (pFilterLabel && pFilterLabel[0] != '\0')
    {
        cmd += "--file-filter='";
        cmd += pFilterLabel;
        cmd += "'";
    }
    cmd += " 2>/dev/null";

    FILE* pPipe = popen(cmd.c_str(), "r");
    if (!pPipe)
    {
        return {};
    }
    char aResult[1024] = {};
    if (fgets(aResult, sizeof(aResult), pPipe))
    {
        const size_t len = strlen(aResult);
        if (len > 0 && aResult[len - 1] == '\n')
        {
            aResult[len - 1] = '\0';
        }
    }
    pclose(pPipe);
    return aResult;

#elif defined(__APPLE__)
    static_cast<void>(pFilterLabel);
    static_cast<void>(pFilter);
    std::string script = "POSIX path of (choose file with prompt \"Select File\")";
    std::string cmd = "osascript -e \"" + script + "\" 2>/dev/null";
    FILE* pPipe = popen(cmd.c_str(), "r");
    if (!pPipe)
    {
        return {};
    }
    char aResult[1024] = {};
    if (fgets(aResult, sizeof(aResult), pPipe))
    {
        const size_t len = strlen(aResult);
        if (len > 0 && aResult[len - 1] == '\n')
        {
            aResult[len - 1] = '\0';
        }
    }
    pclose(pPipe);
    return aResult;

#else
    static_cast<void>(pFilterLabel);
    static_cast<void>(pFilter);
    return {};
#endif
}

std::string CDesktopIntegration::SaveFileDialog(const char* pFilterLabel, const char* pFilter, const char* pDefExt,
                                                const std::string& defaultName)
{
#ifdef _WIN32
    char aPath[MAX_PATH] = {};
    OPENFILENAMEA ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = nullptr;
    ofn.lpstrFilter = pFilter;
    ofn.lpstrFile = aPath;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrDefExt = pDefExt;
    ofn.Flags = OFN_PATHMUSTEXIST | OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR | OFN_ENABLESIZING;
    if (!defaultName.empty() && defaultName.size() < MAX_PATH)
    {
        memcpy(aPath, defaultName.c_str(), defaultName.size() + 1);
    }
    if (GetSaveFileNameA(&ofn))
    {
        return aPath;
    }
    return {};

#elif defined(__linux__)
    std::string cmd = "zenity --file-selection --save ";
    cmd += "--file-filter='";
    cmd += pFilterLabel;
    cmd += " (*.";
    cmd += pDefExt;
    cmd += ")' --file-filter='All Files (*)' --confirm-overwrite 2>/dev/null";
    if (!defaultName.empty())
    {
        cmd += " --filename='" + defaultName + "'";
    }
    FILE* pPipe = popen(cmd.c_str(), "r");
    if (!pPipe)
    {
        return {};
    }
    char aResult[1024] = {};
    if (fgets(aResult, sizeof(aResult), pPipe))
    {
        const size_t len = strlen(aResult);
        if (len > 0 && aResult[len - 1] == '\n')
        {
            aResult[len - 1] = '\0';
        }
    }
    pclose(pPipe);
    return aResult;

#elif defined(__APPLE__)
    std::string script = "POSIX path of (choose file name with prompt \"Save\"";
    if (!defaultName.empty())
    {
        std::string escaped = defaultName;
        std::string::size_type pos;
        while ((pos = escaped.find('\\')) != std::string::npos)
        {
            escaped.replace(pos, 1, "\\\\");
        }
        while ((pos = escaped.find('"')) != std::string::npos)
        {
            escaped.replace(pos, 1, "\\\"");
        }
        script += " default name \"" + escaped + "\"";
    }
    script += ")";
    std::string cmd = "osascript -e \"" + script + "\" 2>/dev/null";
    FILE* pPipe = popen(cmd.c_str(), "r");
    if (!pPipe)
    {
        return {};
    }
    char aResult[1024] = {};
    if (fgets(aResult, sizeof(aResult), pPipe))
    {
        const size_t len = strlen(aResult);
        if (len > 0 && aResult[len - 1] == '\n')
        {
            aResult[len - 1] = '\0';
        }
    }
    pclose(pPipe);
    return aResult;

#else
    return {};
#endif
}
