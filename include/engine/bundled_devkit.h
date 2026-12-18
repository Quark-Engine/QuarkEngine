#ifndef __ENGINE_BUNDLED_DEVKIT_H__
#define __ENGINE_BUNDLED_DEVKIT_H__

#include <atomic>
#include <filesystem>
#include <future>
#include <mutex>
#include <string>

namespace quark
{
    class CBundledDevkit
    {
    public:
        static CBundledDevkit& Get();

        static std::filesystem::path Directory(const std::filesystem::path& executableDirectory);
        static std::filesystem::path Archive(const std::filesystem::path& executableDirectory);
        static std::filesystem::path SdkIncludeDirectory(const std::filesystem::path& executableDirectory);

        void StartExtraction(const std::filesystem::path& executableDirectory);
        bool Extract(const std::filesystem::path& executableDirectory, std::string& errorMessage);
        bool IsExtracting() const;

    private:
        CBundledDevkit() = default;

        std::mutex m_ExtractMutex;
        std::future<void> m_Extraction;
        std::atomic<bool> m_Extracting{ false };
    };
} // quark

#endif // __ENGINE_BUNDLED_DEVKIT_H__
