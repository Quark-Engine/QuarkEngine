#ifndef __ENGINE_DIRECTORY_SCANNER_H__
#define __ENGINE_DIRECTORY_SCANNER_H__

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace quark
{
    struct SScannedEntry
    {
        std::filesystem::path m_Path;
        std::string m_RelativePath;
        std::uintmax_t m_Size = 0;
        std::int64_t m_WriteTime = 0;
        bool m_IsDirectory = false;
    };

    class CDirectoryScanner
    {
    public:
        using FDirectoryFilter = std::function<bool(const std::filesystem::path&)>;

        static std::vector<SScannedEntry> Scan(const std::filesystem::path& root,
                                               const FDirectoryFilter& fnIsIgnored = {});
    };
} // quark

#endif // __ENGINE_DIRECTORY_SCANNER_H__
