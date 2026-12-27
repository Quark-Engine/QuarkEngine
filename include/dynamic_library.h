#ifndef __DYNAMIC_LIBRARY_H__
#define __DYNAMIC_LIBRARY_H__

#include <string>

#ifdef _WIN32
struct HINSTANCE__;
typedef struct HINSTANCE__* LibHandle;
#else
#include <dlfcn.h>

typedef void* LibHandle;
#endif

class CDynamicLibrary
{
public:
    CDynamicLibrary() = default;
    ~CDynamicLibrary();

    CDynamicLibrary(const CDynamicLibrary&) = delete;
    CDynamicLibrary& operator=(const CDynamicLibrary&) = delete;
    CDynamicLibrary(CDynamicLibrary&& other) noexcept;
    CDynamicLibrary& operator=(CDynamicLibrary&& other) noexcept;

    bool Open(const std::string& path);
    void Close();
    static void KeepLoaded(const char* pModuleName);

    bool IsOpen() const;
    LibHandle GetHandle() const;

    void* GetSymbol(const char* pName) const;
    const std::string& GetError() const;

private:
    LibHandle m_pHandle = nullptr;
    std::string m_Error;
};

#endif // __DYNAMIC_LIBRARY_H__
