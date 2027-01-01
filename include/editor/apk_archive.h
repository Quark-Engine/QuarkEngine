#ifndef __EDITOR_APK_ARCHIVE_H__
#define __EDITOR_APK_ARCHIVE_H__

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

struct SApkEntry
{
    std::string m_Name;
    std::filesystem::path m_SourcePath;
};

class CApkArchive
{
public:
    static bool AddFiles(const std::filesystem::path& inputPath, const std::vector<SApkEntry>& vEntries,
                         const std::filesystem::path& outputPath, std::string& errorMessage,
                         const std::unordered_map<std::string, std::string>& renames = {});
    static std::uint32_t Crc32(const std::vector<unsigned char>& vData);
};

#endif // __EDITOR_APK_ARCHIVE_H__
