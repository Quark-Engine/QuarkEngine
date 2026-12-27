#include "engine/directory_scanner.h"
#include "test_harness.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace
{
    const quark::SScannedEntry* FindEntry(const std::vector<quark::SScannedEntry>& vEntries, const std::string& name)
    {
        const auto it = std::find_if(vEntries.begin(), vEntries.end(),
                                     [&](const quark::SScannedEntry& entry)
                                     {
                                         return entry.m_RelativePath == name;
                                     });
        return it != vEntries.end() ? &*it : nullptr;
    }
} // anonymous

TEST(DirectoryScanner, ListsNestedFilesWithSizes)
{
    const std::filesystem::path root = std::filesystem::temp_directory_path() / "quark_directory_scanner_test";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root / "a" / "b");
    std::filesystem::create_directories(root / "empty");
    std::ofstream(root / "top.txt") << "12345";
    std::ofstream(root / "a" / "b" / "deep.cpp") << "123";

    const std::vector<quark::SScannedEntry> vEntries = quark::CDirectoryScanner::Scan(root);
    CHECK(vEntries.size() == 5);
    const quark::SScannedEntry* pTop = FindEntry(vEntries, "top.txt");
    const quark::SScannedEntry* pDeep = FindEntry(vEntries, "a/b/deep.cpp");
    const quark::SScannedEntry* pEmpty = FindEntry(vEntries, "empty");
    CHECK(pTop && pDeep && pEmpty);
    if (!pTop || !pDeep || !pEmpty)
    {
        return;
    }
    CHECK(!pTop->m_IsDirectory);
    CHECK(pTop->m_Size == 5);
    CHECK(pTop->m_WriteTime != 0);
    CHECK(pDeep->m_Size == 3);
    CHECK(pDeep->m_Path == root / "a" / "b" / "deep.cpp");
    CHECK(pEmpty->m_IsDirectory);
    std::filesystem::remove_all(root);
    CHECK(quark::CDirectoryScanner::Scan(root).empty());
    CHECK(quark::CDirectoryScanner::Scan({}).empty());
}

TEST(DirectoryScanner, SkipsContentsOfIgnoredDirectories)
{
    const std::filesystem::path root = std::filesystem::temp_directory_path() / "quark_directory_scanner_skip_test";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root / "keep");
    std::filesystem::create_directories(root / "skip");
    std::ofstream(root / "keep" / "a.txt") << "1";
    std::ofstream(root / "skip" / "b.txt") << "1";
    const std::vector<quark::SScannedEntry> vEntries =
        quark::CDirectoryScanner::Scan(root,
                                       [](const std::filesystem::path& path)
                                       {
                                           return path.filename() == "skip";
                                       });
    CHECK(vEntries.size() == 3);
    CHECK(FindEntry(vEntries, "keep/a.txt") != nullptr);
    CHECK(FindEntry(vEntries, "skip") != nullptr);
    CHECK(FindEntry(vEntries, "skip/b.txt") == nullptr);
    std::filesystem::remove_all(root);
}

TEST(DirectoryScanner, WriteTimeFollowsTheFile)
{
    const std::filesystem::path root = std::filesystem::temp_directory_path() / "quark_directory_scanner_time_test";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    std::ofstream(root / "script.cpp") << "1";
    const std::vector<quark::SScannedEntry> vBefore = quark::CDirectoryScanner::Scan(root);
    std::filesystem::last_write_time(root / "script.cpp",
                                     std::filesystem::last_write_time(root / "script.cpp") + std::chrono::seconds(5));
    const std::vector<quark::SScannedEntry> vAfter = quark::CDirectoryScanner::Scan(root);
    CHECK(vBefore.size() == 1 && vAfter.size() == 1);
    if (vBefore.empty() || vAfter.empty())
    {
        return;
    }
    CHECK(vBefore[0].m_WriteTime < vAfter[0].m_WriteTime);
    std::filesystem::remove_all(root);
}
