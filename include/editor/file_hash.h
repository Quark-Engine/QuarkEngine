#ifndef __EDITOR_FILE_HASH_H__
#define __EDITOR_FILE_HASH_H__

#include <filesystem>
#include <string>

class CFileHash
{
public:
    static std::string ComputeSha1(const std::string& data);
    static std::string ComputeSha256(const std::string& data);
    static std::string ComputeFileSha1(const std::filesystem::path& path);
    static std::string ComputeFileSha256(const std::filesystem::path& path);
};

#endif // __EDITOR_FILE_HASH_H__
