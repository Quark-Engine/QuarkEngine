#include "dynamic_library.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#ifdef near
#undef near
#endif
#ifdef far
#undef far
#endif
#ifdef min
#undef min
#endif
#ifdef max
#undef max
#endif
#undef CloseWindow
#undef ShowCursor
#undef Rectangle
#endif

#include <filesystem>
#include <iterator>
#include <string>
#include <utility>

#ifdef _WIN32
namespace
{
    std::string DescribeError(DWORD errorCode, const std::filesystem::path& path)
    {
        wchar_t aMessage[512] = {};
        const DWORD length = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
                                            errorCode, 0, aMessage, static_cast<DWORD>(std::size(aMessage)), nullptr);
        const std::u8string text = std::filesystem::path(std::wstring(aMessage, length)).u8string();
        std::string message(text.begin(), text.end());
        message.erase(message.find_last_not_of(" \r\n") + 1);
        if (const size_t position = message.find("%1"); position != std::string::npos)
        {
            message.replace(position, 2, path.filename().string());
        }
        return message.empty() ? "Windows error " + std::to_string(errorCode) : message;
    }
} // anonymous
#endif

CDynamicLibrary::~CDynamicLibrary()
{
    Close();
}

CDynamicLibrary::CDynamicLibrary(CDynamicLibrary&& other) noexcept
    : m_pHandle(other.m_pHandle), m_Error(std::move(other.m_Error))
{
    other.m_pHandle = nullptr;
}

CDynamicLibrary& CDynamicLibrary::operator=(CDynamicLibrary&& other) noexcept
{
    if (this == &other)
    {
        return *this;
    }

    Close();

    m_pHandle = other.m_pHandle;
    m_Error = std::move(other.m_Error);
    other.m_pHandle = nullptr;

    return *this;
}

bool CDynamicLibrary::Open(const std::string& path)
{
    Close();
    m_Error.clear();

#ifdef _WIN32
    std::filesystem::path fsPath(path);
    DWORD previousMode = 0;
    SetThreadErrorMode(SEM_FAILCRITICALERRORS, &previousMode);
    m_pHandle = LoadLibraryW(fsPath.wstring().c_str());
    const DWORD errorCode = m_pHandle ? ERROR_SUCCESS : GetLastError();
    SetThreadErrorMode(previousMode, nullptr);
    if (!m_pHandle)
    {
        m_Error = DescribeError(errorCode, fsPath);
        return false;
    }
#else
    m_pHandle = dlopen(path.c_str(), RTLD_NOW);
    if (!m_pHandle)
    {
        const char* pError = dlerror();
        m_Error = pError ? pError : "unknown error";
        return false;
    }
#endif

    return true;
}

void CDynamicLibrary::Close()
{
    if (!m_pHandle)
    {
        return;
    }

#ifdef _WIN32
    FreeLibrary(m_pHandle);
#else
    dlclose(m_pHandle);
#endif

    m_pHandle = nullptr;
}

void CDynamicLibrary::KeepLoaded(const char* pModuleName)
{
#ifdef _WIN32
    HMODULE pModule = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_PIN, pModuleName, &pModule);
#else
    (void)pModuleName;
#endif
}

bool CDynamicLibrary::IsOpen() const
{
    return m_pHandle != nullptr;
}

LibHandle CDynamicLibrary::GetHandle() const
{
    return m_pHandle;
}

void* CDynamicLibrary::GetSymbol(const char* pName) const
{
    if (!m_pHandle)
    {
        return nullptr;
    }

#ifdef _WIN32
    return reinterpret_cast<void*>(GetProcAddress(m_pHandle, pName));
#else
    return dlsym(m_pHandle, pName);
#endif
}

const std::string& CDynamicLibrary::GetError() const
{
    return m_Error;
}
