#include "engine/directory_scanner.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstddef>
#include <string_view>
#else
#include <system_error>
#endif

#include <utility>

namespace quark
{
    namespace
    {
        namespace fs = std::filesystem;

#ifdef _WIN32
        constexpr int MAX_DEPTH = 64;

        std::string ToUtf8(std::wstring_view text)
        {
            const int length = static_cast<int>(text.size());
            const int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), length, nullptr, 0, nullptr, nullptr);
            std::string result(static_cast<size_t>(size), '\0');
            WideCharToMultiByte(CP_UTF8, 0, text.data(), length, result.data(), size, nullptr, nullptr);
            return result;
        }

        void ScanDirectory(const std::wstring& directory, const std::string& relative, int depth,
                           const CDirectoryScanner::FDirectoryFilter& fnIsIgnored, std::vector<SScannedEntry>& vEntries)
        {
            WIN32_FIND_DATAW data = {};
            const HANDLE search = FindFirstFileExW((directory + L"*").c_str(), FindExInfoBasic, &data,
                                                   FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
            if (search == INVALID_HANDLE_VALUE)
            {
                return;
            }
            do
            {
                const std::wstring_view name = data.cFileName;
                if (name == L"." || name == L"..")
                {
                    continue;
                }
                std::wstring path = directory;
                path += name;
                SScannedEntry entry;
                entry.m_Path = path;
                entry.m_RelativePath = relative + ToUtf8(name);
                entry.m_Size = (static_cast<std::uintmax_t>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
                entry.m_WriteTime =
                    static_cast<std::int64_t>((static_cast<std::uint64_t>(data.ftLastWriteTime.dwHighDateTime) << 32) |
                                              data.ftLastWriteTime.dwLowDateTime);
                entry.m_IsDirectory = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
                const bool isEntered =
                    entry.m_IsDirectory && depth < MAX_DEPTH && (!fnIsIgnored || !fnIsIgnored(entry.m_Path));
                const std::string childRelative = isEntered ? entry.m_RelativePath + "/" : std::string();
                vEntries.push_back(std::move(entry));
                if (isEntered)
                {
                    ScanDirectory(path + L"\\", childRelative, depth + 1, fnIsIgnored, vEntries);
                }
            }
            while (FindNextFileW(search, &data));
            FindClose(search);
        }
#endif
    } // anonymous

    std::vector<SScannedEntry> CDirectoryScanner::Scan(const std::filesystem::path& root,
                                                       const FDirectoryFilter& fnIsIgnored)
    {
        std::vector<SScannedEntry> vEntries;
        if (root.empty())
        {
            return vEntries;
        }
#ifdef _WIN32
        ScanDirectory((root / L"").wstring(), {}, 0, fnIsIgnored, vEntries);
#else
        std::error_code error;
        fs::recursive_directory_iterator iterator(root, fs::directory_options::skip_permission_denied, error);
        const fs::recursive_directory_iterator end;
        while (!error && iterator != end)
        {
            std::error_code entryError;
            SScannedEntry entry;
            entry.m_IsDirectory = iterator->is_directory(entryError);
            if (entry.m_IsDirectory && fnIsIgnored && fnIsIgnored(iterator->path()))
            {
                iterator.disable_recursion_pending();
            }
            if (entry.m_IsDirectory || iterator->is_regular_file(entryError))
            {
                entry.m_Path = iterator->path();
                entry.m_RelativePath = entry.m_Path.lexically_relative(root).generic_string();
                if (!entry.m_IsDirectory)
                {
                    const std::uintmax_t size = iterator->file_size(entryError);
                    entry.m_Size = entryError ? 0 : size;
                }
                const fs::file_time_type writeTime = iterator->last_write_time(entryError);
                entry.m_WriteTime = entryError ? 0 : static_cast<std::int64_t>(writeTime.time_since_epoch().count());
                vEntries.push_back(std::move(entry));
            }
            iterator.increment(error);
        }
#endif
        return vEntries;
    }
} // quark
