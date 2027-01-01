#ifndef __ENGINE_ANDROID_PLATFORM_H__
#define __ENGINE_ANDROID_PLATFORM_H__

#include <filesystem>
#include <string>

namespace quark
{
    class CAndroidPlatform
    {
    public:
        static constexpr const char* DATA_MANIFEST = "data/files.txt";

        static bool PrepareRuntime(std::filesystem::path& outExecutablePath, std::string& outError);
        static void ApplyOrientation(const std::string& orientation);
        static std::filesystem::path GetNativeLibraryDirectory();

    private:
        static bool ExtractData(const std::filesystem::path& dataPath, std::string& outError);
    };
} // quark

#endif // __ENGINE_ANDROID_PLATFORM_H__
