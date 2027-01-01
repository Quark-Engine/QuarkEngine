#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#define CloseWindow WinCloseWindow
#define ShowCursor WinShowCursor
#define Rectangle WinRectangle
#include <windows.h>
#include <objbase.h>
#include <oleauto.h>
#include <shellapi.h>
#undef CloseWindow
#undef ShowCursor
#undef Rectangle
#undef near
#undef far
#endif

#include "editor/visual_studio_launcher.h"

#include "engine/process_runner.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cwctype>
#include <system_error>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace
{
#ifdef _WIN32
    constexpr HRESULT CALL_REJECTED = static_cast<HRESULT>(0x80010001L);
    constexpr HRESULT SERVER_BUSY = static_cast<HRESULT>(0x8001010AL);
    constexpr int CALL_ATTEMPTS = 40;
    constexpr auto CALL_RETRY_DELAY = std::chrono::milliseconds(250);
    constexpr int STARTUP_ATTEMPTS = 180;
    constexpr auto STARTUP_POLL_DELAY = std::chrono::seconds(1);
    constexpr std::wstring_view DTE_MONIKER_PREFIX = L"!VisualStudio.DTE";

    class CComString
    {
    public:
        explicit CComString(const std::wstring& text) : m_pText(SysAllocString(text.c_str()))
        {
        }

        ~CComString()
        {
            SysFreeString(m_pText);
        }

        CComString(const CComString&) = delete;
        CComString& operator=(const CComString&) = delete;

        BSTR Get() const
        {
            return m_pText;
        }

    private:
        BSTR m_pText = nullptr;
    };

    std::wstring ToLower(std::wstring text)
    {
        std::transform(text.begin(), text.end(), text.begin(),
                       [](wchar_t character)
                       {
                           return static_cast<wchar_t>(std::towlower(character));
                       });
        return text;
    }

    std::wstring NormalizePath(const fs::path& path)
    {
        std::error_code ec;
        const fs::path absolute = fs::absolute(path, ec);
        return ToLower((ec ? path : absolute).lexically_normal().make_preferred().wstring());
    }

    HRESULT InvokeWithRetry(IDispatch* pObject, const wchar_t* pName, WORD flags, std::vector<VARIANT>& vArguments,
                            VARIANT* pResult)
    {
        DISPID id = 0;
        LPOLESTR pMember = const_cast<LPOLESTR>(pName);
        HRESULT result = E_FAIL;
        for (int attempt = 0; attempt < CALL_ATTEMPTS; ++attempt)
        {
            result = pObject->GetIDsOfNames(IID_NULL, &pMember, 1, LOCALE_USER_DEFAULT, &id);
            if (SUCCEEDED(result))
            {
                DISPPARAMS parameters = {};
                parameters.cArgs = static_cast<UINT>(vArguments.size());
                parameters.rgvarg = vArguments.empty() ? nullptr : vArguments.data();
                result =
                    pObject->Invoke(id, IID_NULL, LOCALE_USER_DEFAULT, flags, &parameters, pResult, nullptr, nullptr);
            }
            if (result != CALL_REJECTED && result != SERVER_BUSY)
            {
                return result;
            }
            std::this_thread::sleep_for(CALL_RETRY_DELAY);
        }
        return result;
    }

    IDispatch* GetDispatchProperty(IDispatch* pObject, const wchar_t* pName)
    {
        std::vector<VARIANT> vArguments;
        VARIANT value;
        VariantInit(&value);
        if (FAILED(InvokeWithRetry(pObject, pName, DISPATCH_PROPERTYGET, vArguments, &value)) ||
            value.vt != VT_DISPATCH || value.pdispVal == nullptr)
        {
            VariantClear(&value);
            return nullptr;
        }
        return value.pdispVal;
    }

    std::wstring GetStringProperty(IDispatch* pObject, const wchar_t* pName)
    {
        std::vector<VARIANT> vArguments;
        VARIANT value;
        VariantInit(&value);
        std::wstring text;
        if (SUCCEEDED(InvokeWithRetry(pObject, pName, DISPATCH_PROPERTYGET, vArguments, &value)) &&
            value.vt == VT_BSTR && value.bstrVal != nullptr)
        {
            text = value.bstrVal;
        }
        VariantClear(&value);
        return text;
    }

    bool ExecuteCommand(IDispatch* pDte, const std::wstring& command, const std::wstring& arguments)
    {
        const CComString commandText(command);
        const CComString argumentText(arguments);
        std::vector<VARIANT> vArguments(2);
        vArguments[0].vt = VT_BSTR;
        vArguments[0].bstrVal = argumentText.Get();
        vArguments[1].vt = VT_BSTR;
        vArguments[1].bstrVal = commandText.Get();
        return SUCCEEDED(InvokeWithRetry(pDte, L"ExecuteCommand", DISPATCH_METHOD, vArguments, nullptr));
    }

    bool IsSolutionOpen(IDispatch* pDte, const std::wstring& solution)
    {
        IDispatch* pSolution = GetDispatchProperty(pDte, L"Solution");
        if (pSolution == nullptr)
        {
            return false;
        }
        const std::wstring fullName = GetStringProperty(pSolution, L"FullName");
        pSolution->Release();
        return !fullName.empty() && NormalizePath(fullName) == solution;
    }

    IDispatch* FindDte(const std::wstring& solution)
    {
        IRunningObjectTable* pTable = nullptr;
        if (FAILED(GetRunningObjectTable(0, &pTable)))
        {
            return nullptr;
        }
        IEnumMoniker* pMonikers = nullptr;
        IBindCtx* pContext = nullptr;
        IDispatch* pFound = nullptr;
        if (SUCCEEDED(pTable->EnumRunning(&pMonikers)) && SUCCEEDED(CreateBindCtx(0, &pContext)))
        {
            IMoniker* pMoniker = nullptr;
            while (pFound == nullptr && pMonikers->Next(1, &pMoniker, nullptr) == S_OK)
            {
                LPOLESTR pName = nullptr;
                if (SUCCEEDED(pMoniker->GetDisplayName(pContext, nullptr, &pName)) && pName != nullptr)
                {
                    const std::wstring_view name(pName);
                    IUnknown* pObject = nullptr;
                    if (name.starts_with(DTE_MONIKER_PREFIX) && SUCCEEDED(pTable->GetObject(pMoniker, &pObject)))
                    {
                        IDispatch* pDte = nullptr;
                        if (SUCCEEDED(pObject->QueryInterface(IID_IDispatch, reinterpret_cast<void**>(&pDte))))
                        {
                            if (IsSolutionOpen(pDte, solution))
                            {
                                pFound = pDte;
                            }
                            else
                            {
                                pDte->Release();
                            }
                        }
                        pObject->Release();
                    }
                    CoTaskMemFree(pName);
                }
                pMoniker->Release();
            }
        }
        if (pContext != nullptr)
        {
            pContext->Release();
        }
        if (pMonikers != nullptr)
        {
            pMonikers->Release();
        }
        pTable->Release();
        return pFound;
    }

    void ShowFile(IDispatch* pDte, const fs::path& file, int line)
    {
        ExecuteCommand(pDte, L"File.OpenFile", L"\"" + file.wstring() + L"\"");
        if (line > 0)
        {
            ExecuteCommand(pDte, L"Edit.GoTo", std::to_wstring(line));
        }
        IDispatch* pWindow = GetDispatchProperty(pDte, L"MainWindow");
        if (pWindow != nullptr)
        {
            std::vector<VARIANT> vArguments;
            InvokeWithRetry(pWindow, L"Activate", DISPATCH_METHOD, vArguments, nullptr);
            pWindow->Release();
        }
    }

    void OpenInSolution(const fs::path& devenv, const fs::path& file, int line, const fs::path& solution)
    {
        if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
        {
            return;
        }
        const std::wstring solutionKey = NormalizePath(solution);
        IDispatch* pDte = FindDte(solutionKey);
        if (pDte == nullptr)
        {
            const std::wstring arguments = L"\"" + solution.wstring() + L"\"";
            ShellExecuteW(nullptr, L"open", devenv.c_str(), arguments.c_str(), nullptr, SW_SHOWNORMAL);
            for (int attempt = 0; attempt < STARTUP_ATTEMPTS && pDte == nullptr; ++attempt)
            {
                std::this_thread::sleep_for(STARTUP_POLL_DELAY);
                pDte = FindDte(solutionKey);
            }
        }
        if (pDte != nullptr)
        {
            AllowSetForegroundWindow(ASFW_ANY);
            ShowFile(pDte, file, line);
            pDte->Release();
        }
        CoUninitialize();
    }
#endif
} // anonymous

std::string CVisualStudioLauncher::ParseVswhereOutput(const std::string& output)
{
    const size_t start = output.find_first_not_of(" \t\r\n");
    if (start == std::string::npos)
    {
        return {};
    }
    const size_t end = output.find_first_of("\r\n", start);
    std::string line = output.substr(start, end == std::string::npos ? std::string::npos : end - start);
    while (!line.empty() && (line.back() == ' ' || line.back() == '\t'))
    {
        line.pop_back();
    }
    return line;
}

fs::path CVisualStudioLauncher::FindDevenv()
{
#ifdef _WIN32
    std::array<wchar_t, MAX_PATH> aProgramFiles = {};
    const DWORD length =
        GetEnvironmentVariableW(L"ProgramFiles(x86)", aProgramFiles.data(), static_cast<DWORD>(aProgramFiles.size()));
    if (length == 0 || length >= aProgramFiles.size())
    {
        return {};
    }
    const fs::path vswhere = fs::path(aProgramFiles.data()) / "Microsoft Visual Studio" / "Installer" / "vswhere.exe";
    std::error_code ec;
    if (!fs::is_regular_file(vswhere, ec))
    {
        return {};
    }
    std::string output;
    int exitCode = -1;
    const std::string command =
        "\"\"" + vswhere.string() + "\" -latest -prerelease -products * -property productPath -utf8\"";
    if (!quark::CProcessRunner::Run(
            command,
            [&output](const std::string& line)
            {
                output += line + "\n";
            },
            exitCode) ||
        exitCode != 0)
    {
        return {};
    }
    const std::string devenvText = ParseVswhereOutput(output);
    const fs::path devenv(std::u8string(devenvText.begin(), devenvText.end()));
    return fs::is_regular_file(devenv, ec) ? devenv : fs::path{};
#else
    return {};
#endif
}

bool CVisualStudioLauncher::Open([[maybe_unused]] const fs::path& file, [[maybe_unused]] int line,
                                 [[maybe_unused]] const fs::path& solution)
{
#ifdef _WIN32
    const fs::path devenv = FindDevenv();
    if (devenv.empty())
    {
        return false;
    }
    std::error_code ec;
    if (solution.empty() || !fs::is_regular_file(solution, ec))
    {
        const std::wstring arguments = L"/Edit \"" + file.wstring() + L"\"";
        const HINSTANCE result =
            ShellExecuteW(nullptr, L"open", devenv.c_str(), arguments.c_str(), nullptr, SW_SHOWNORMAL);
        return reinterpret_cast<intptr_t>(result) > 32;
    }
    std::thread(OpenInSolution, devenv, file, line, solution).detach();
    return true;
#else
    return false;
#endif
}
