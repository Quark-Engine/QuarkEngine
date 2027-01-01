#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#define CloseWindow WinCloseWindow
#define ShowCursor WinShowCursor
#define Rectangle WinRectangle
#include <windows.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#undef CloseWindow
#undef ShowCursor
#undef Rectangle
#undef near
#undef far
#endif

#include "editor/editor_desktop.h"

#include "QuarkCore/QuarkCore.hpp"
#include "editor/visual_studio_launcher.h"
#include "scripting/script_ide_project.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>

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

#ifdef _WIN32
    using PathBuffer = std::array<wchar_t, 4096>;

    std::wstring ToWide(const std::string& text)
    {
        return std::filesystem::path(text).wstring();
    }

    std::wstring ToWideFilter(const char* pFilter)
    {
        const char* pEnd = pFilter;
        while (*pEnd != '\0')
        {
            pEnd += std::string(pEnd).size() + 1;
        }
        return ToWide(std::string(pFilter, pEnd)) + L'\0';
    }

    OPENFILENAMEW MakeFileDialog(const std::wstring& filter, PathBuffer& aPath)
    {
        OPENFILENAMEW dialog = {};
        dialog.lStructSize = sizeof(dialog);
        dialog.lpstrFilter = filter.c_str();
        dialog.lpstrFile = aPath.data();
        dialog.nMaxFile = static_cast<DWORD>(aPath.size());
        dialog.Flags = OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_ENABLESIZING;
        return dialog;
    }
#else
    std::string RunDialog(const std::string& command)
    {
        FILE* pPipe = popen((command + " 2>/dev/null").c_str(), "r");
        if (!pPipe)
        {
            return {};
        }
        std::string result;
        std::array<char, 1024> aBuffer = {};
        while (fgets(aBuffer.data(), static_cast<int>(aBuffer.size()), pPipe))
        {
            result += aBuffer.data();
        }
        pclose(pPipe);
        return result.substr(0, result.find('\n'));
    }
#endif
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

ECodeEditor& CDesktopIntegration::CodeEditorSetting()
{
    static ECodeEditor s_CodeEditor = ECodeEditor::AUTO;
    return s_CodeEditor;
}

void CDesktopIntegration::SetCodeEditor(ECodeEditor codeEditor)
{
    CodeEditorSetting() = codeEditor;
}

ECodeEditor CDesktopIntegration::GetCodeEditor()
{
    return CodeEditorSetting();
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

    const ECodeEditor codeEditor = GetCodeEditor();
#ifdef _WIN32
    PathBuffer aCodePath = {};
    const DWORD codePathSize = static_cast<DWORD>(aCodePath.size());
    const bool tryVsCode = codeEditor == ECodeEditor::AUTO || codeEditor == ECodeEditor::VISUAL_STUDIO_CODE;
    const bool hasVsCode = tryVsCode &&
        (SearchPathW(nullptr, L"code.cmd", nullptr, codePathSize, aCodePath.data(), nullptr) != 0 ||
         SearchPathW(nullptr, L"code.exe", nullptr, codePathSize, aCodePath.data(), nullptr) != 0);
    if (hasVsCode)
    {
        std::string arguments = folderArgument + "--goto \"" + targetPath;
        if (line > 0)
        {
            arguments += ":" + std::to_string(line);
        }
        arguments += "\"";
        const HINSTANCE result =
            ShellExecuteW(nullptr, L"open", aCodePath.data(), ToWide(arguments).c_str(), nullptr, SW_HIDE);
        if (reinterpret_cast<intptr_t>(result) > 32)
        {
            return true;
        }
    }
    if (codeEditor == ECodeEditor::AUTO || codeEditor == ECodeEditor::VISUAL_STUDIO)
    {
        const std::filesystem::path solution = projectFolder.empty()
            ? std::filesystem::path{}
            : quark::script::CScriptIdeProject::GetSolutionPath(projectFolder);
        if (CVisualStudioLauncher::Open(resolvedPath, line, solution))
        {
            return true;
        }
    }

    const HINSTANCE fallbackResult =
        ShellExecuteW(nullptr, L"open", resolvedPath.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<intptr_t>(fallbackResult) > 32;
#elif defined(__APPLE__)
    std::string targetArg = targetPath;
    if (line > 0)
    {
        targetArg += ":" + std::to_string(line);
    }
    if (codeEditor == ECodeEditor::SYSTEM_DEFAULT)
    {
        return std::system(("open \"" + targetPath + "\" &").c_str()) == 0;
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
    if (codeEditor == ECodeEditor::SYSTEM_DEFAULT)
    {
        return std::system(("xdg-open \"" + targetPath + "\" &").c_str()) == 0;
    }
    const std::string cmd = "if command -v code >/dev/null 2>&1; then code " + folderArgument + "--goto \"" +
        targetArg + "\" & else xdg-open \"" + targetPath + "\" & fi";
    return std::system(cmd.c_str()) == 0;
#else
    return false;
#endif
}

std::string CDesktopIntegration::OpenFileDialog([[maybe_unused]] const char* pFilterLabel,
                                                [[maybe_unused]] const char* pFilter)
{
#ifdef _WIN32
    PathBuffer aPath = {};
    const std::wstring filter = ToWideFilter(pFilter);
    OPENFILENAMEW dialog = MakeFileDialog(filter, aPath);
    dialog.Flags |= OFN_FILEMUSTEXIST;
    return GetOpenFileNameW(&dialog) ? std::filesystem::path(aPath.data()).string() : std::string();
#elif defined(__linux__)
    const std::string label = pFilterLabel ? pFilterLabel : "";
    return RunDialog("zenity --file-selection" + (label.empty() ? "" : " --file-filter='" + label + "'"));
#elif defined(__APPLE__)
    return RunDialog("osascript -e \"POSIX path of (choose file with prompt \\\"Select File\\\")\"");
#else
    return {};
#endif
}

std::string CDesktopIntegration::SaveFileDialog([[maybe_unused]] const char* pFilterLabel,
                                                [[maybe_unused]] const char* pFilter,
                                                [[maybe_unused]] const char* pDefExt,
                                                [[maybe_unused]] const std::string& defaultName)
{
#ifdef _WIN32
    PathBuffer aPath = {};
    const std::wstring filter = ToWideFilter(pFilter);
    const std::wstring extension = ToWide(pDefExt);
    const std::wstring name = ToWide(defaultName);
    if (name.size() < aPath.size())
    {
        std::copy(name.begin(), name.end(), aPath.begin());
    }
    OPENFILENAMEW dialog = MakeFileDialog(filter, aPath);
    dialog.lpstrDefExt = extension.c_str();
    dialog.Flags |= OFN_OVERWRITEPROMPT;
    return GetSaveFileNameW(&dialog) ? std::filesystem::path(aPath.data()).string() : std::string();
#elif defined(__linux__)
    const std::string filter = std::string(pFilterLabel) + " (*." + pDefExt + ")";
    return RunDialog("zenity --file-selection --save --confirm-overwrite --file-filter='" + filter +
                     "' --file-filter='All Files (*)'" +
                     (defaultName.empty() ? "" : " --filename='" + defaultName + "'"));
#elif defined(__APPLE__)
    const std::string name = defaultName.empty() ? "" : " default name \\\"" + defaultName + "\\\"";
    return RunDialog("osascript -e \"POSIX path of (choose file name with prompt \\\"Save\\\"" + name + ")\"");
#else
    return {};
#endif
}

std::string CDesktopIntegration::SelectFolderDialog([[maybe_unused]] const char* pTitle)
{
#ifdef _WIN32
    const std::wstring title = ToWide(pTitle);
    BROWSEINFOW info = {};
    info.lpszTitle = title.c_str();
    info.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
    LPITEMIDLIST pFolder = SHBrowseForFolderW(&info);
    if (!pFolder)
    {
        return {};
    }
    PathBuffer aPath = {};
    const bool hasPath = SHGetPathFromIDListW(pFolder, aPath.data()) != FALSE;
    CoTaskMemFree(pFolder);
    return hasPath ? std::filesystem::path(aPath.data()).string() : std::string();
#elif defined(__linux__)
    return RunDialog("zenity --file-selection --directory");
#elif defined(__APPLE__)
    return RunDialog("osascript -e \"POSIX path of (choose folder)\"");
#else
    return {};
#endif
}
