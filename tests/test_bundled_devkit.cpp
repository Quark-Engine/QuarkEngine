#include "test_harness.h"

#include "engine/bundled_devkit.h"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace
{
    const std::vector<std::string>& DevkitTools()
    {
        static const std::vector<std::string> s_vTools = { "cmake.exe",   "g++.exe", "gcc.exe",   "ninja.exe",
                                                           "windres.exe", "ar.exe",  "ranlib.exe" };
        return s_vTools;
    }

    fs::path MakeScratchDirectory(const std::string& name)
    {
        const fs::path directory = fs::temp_directory_path() / ("quark_devkit_test_" + name);
        std::error_code ec;
        fs::remove_all(directory, ec);
        fs::create_directories(directory);
        return directory;
    }

    void WriteTools(const fs::path& binDirectory, const std::vector<std::string>& vTools)
    {
        fs::create_directories(binDirectory);
        for (const std::string& tool : vTools)
        {
            std::ofstream(binDirectory / tool) << "stub";
        }
    }

    bool HasAllTools(const fs::path& devkitDirectory)
    {
        for (const std::string& tool : DevkitTools())
        {
            if (!fs::is_regular_file(devkitDirectory / "bin" / tool))
            {
                return false;
            }
        }
        return true;
    }

#ifdef _WIN32
    bool PackDevkitArchive(const fs::path& executableDirectory, const std::vector<std::string>& vTools)
    {
        const fs::path stagingDirectory = executableDirectory / "staging";
        WriteTools(stagingDirectory / "devkit" / "bin", vTools);

        const fs::path archivePath = quark::CBundledDevkit::Archive(executableDirectory);
        fs::create_directories(archivePath.parent_path());

        wchar_t aSystemDirectory[MAX_PATH] = {};
        GetSystemDirectoryW(aSystemDirectory, MAX_PATH);
        const fs::path tarExecutable = fs::path(aSystemDirectory) / "tar.exe";
        const std::string command = "\"\"" + tarExecutable.string() + "\" -a -c -f \"" + archivePath.string() +
            "\" -C \"" + stagingDirectory.string() + "\" devkit\"";
        const bool packed = std::system(command.c_str()) == 0 && fs::is_regular_file(archivePath);
        fs::remove_all(stagingDirectory);
        return packed;
    }
#endif
} // anonymous

TEST(BundledDevkit, PathsLiveUnderTheExecutableDirectory)
{
    const fs::path executableDirectory = fs::path("engine") / "bin";
    const fs::path expectedDirectory = executableDirectory / "toolchain" / "windows" / "devkit";

    CHECK(quark::CBundledDevkit::Directory(executableDirectory) == expectedDirectory);
    CHECK(quark::CBundledDevkit::Archive(executableDirectory) == expectedDirectory / "devkit.zip");
    CHECK(quark::CBundledDevkit::SdkIncludeDirectory(executableDirectory) ==
          executableDirectory / "toolchain" / "SDK" / "include");
}

#ifdef _WIN32
TEST(BundledDevkit, AlreadyExtractedDevkitNeedsNoArchive)
{
    const fs::path executableDirectory = MakeScratchDirectory("ready");
    WriteTools(quark::CBundledDevkit::Directory(executableDirectory) / "bin", DevkitTools());

    std::string errorMessage;
    CHECK(quark::CBundledDevkit::Get().Extract(executableDirectory, errorMessage));
    CHECK(errorMessage.empty());
    fs::remove_all(executableDirectory);
}

TEST(BundledDevkit, MissingDevkitAndArchiveIsAnError)
{
    const fs::path executableDirectory = MakeScratchDirectory("missing");

    std::string errorMessage;
    CHECK(!quark::CBundledDevkit::Get().Extract(executableDirectory, errorMessage));
    CHECK(!errorMessage.empty());
    fs::remove_all(executableDirectory);
}

TEST(BundledDevkit, ExtractsIntoItsOwnFolderAndDeletesTheArchive)
{
    const fs::path executableDirectory = MakeScratchDirectory("extract");
    CHECK(PackDevkitArchive(executableDirectory, DevkitTools()));

    std::string errorMessage;
    CHECK_MSG(quark::CBundledDevkit::Get().Extract(executableDirectory, errorMessage), errorMessage);
    CHECK(HasAllTools(quark::CBundledDevkit::Directory(executableDirectory)));
    CHECK(!fs::exists(quark::CBundledDevkit::Archive(executableDirectory)));
    fs::remove_all(executableDirectory);
}

TEST(BundledDevkit, IncompleteArchiveIsKeptAndReported)
{
    const fs::path executableDirectory = MakeScratchDirectory("incomplete");
    std::vector<std::string> vTools = DevkitTools();
    vTools.pop_back();
    CHECK(PackDevkitArchive(executableDirectory, vTools));

    std::string errorMessage;
    CHECK(!quark::CBundledDevkit::Get().Extract(executableDirectory, errorMessage));
    CHECK(!errorMessage.empty());
    CHECK(fs::exists(quark::CBundledDevkit::Archive(executableDirectory)));
    fs::remove_all(executableDirectory);
}

TEST(BundledDevkit, ExtractWaitsForBackgroundExtraction)
{
    const fs::path executableDirectory = MakeScratchDirectory("background");
    CHECK(PackDevkitArchive(executableDirectory, DevkitTools()));

    quark::CBundledDevkit& devkit = quark::CBundledDevkit::Get();
    devkit.StartExtraction(executableDirectory);
    std::string errorMessage;
    CHECK_MSG(devkit.Extract(executableDirectory, errorMessage), errorMessage);
    CHECK(HasAllTools(quark::CBundledDevkit::Directory(executableDirectory)));
    CHECK(!fs::exists(quark::CBundledDevkit::Archive(executableDirectory)));

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (devkit.IsExtracting() && std::chrono::steady_clock::now() < deadline)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    CHECK(!devkit.IsExtracting());
    fs::remove_all(executableDirectory);
}
#endif
