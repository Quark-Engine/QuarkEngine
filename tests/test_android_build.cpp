#include "test_harness.h"

#include "editor/android_installer.h"
#include "editor/apk_archive.h"
#include "editor/file_hash.h"
#include "project.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    std::vector<unsigned char> ReadBytes(const fs::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        return { std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
    }

    void WriteBytes(const fs::path& path, const std::string& text)
    {
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        file << text;
    }

    std::uint32_t Read32(const std::vector<unsigned char>& vData, size_t offset)
    {
        return static_cast<std::uint32_t>(vData[offset]) | (static_cast<std::uint32_t>(vData[offset + 1]) << 8) |
            (static_cast<std::uint32_t>(vData[offset + 2]) << 16) |
            (static_cast<std::uint32_t>(vData[offset + 3]) << 24);
    }

    std::vector<std::string> ListNames(const std::vector<unsigned char>& vZip)
    {
        const size_t endOffset = vZip.size() - 22;
        const size_t count = vZip[endOffset + 10] | (vZip[endOffset + 11] << 8);
        size_t offset = Read32(vZip, endOffset + 16);
        std::vector<std::string> vNames;
        for (size_t i = 0; i < count; ++i)
        {
            const size_t nameLength = vZip[offset + 28] | (vZip[offset + 29] << 8);
            vNames.emplace_back(reinterpret_cast<const char*>(vZip.data() + offset + 46), nameLength);
            offset += 46 + nameLength;
        }
        return vNames;
    }

    class CTempDirectory
    {
    public:
        CTempDirectory() : m_Path(fs::temp_directory_path() / "quark_apk_archive_test")
        {
            fs::remove_all(m_Path);
            fs::create_directories(m_Path);
        }

        ~CTempDirectory()
        {
            std::error_code error;
            fs::remove_all(m_Path, error);
        }

        const fs::path& GetPath() const
        {
            return m_Path;
        }

    private:
        fs::path m_Path;
    };
} // anonymous

TEST(ApkArchive, crc32_matches_the_zip_check_value)
{
    const std::string text = "123456789";
    CHECK(CApkArchive::Crc32(std::vector<unsigned char>(text.begin(), text.end())) == 0xcbf43926u);
}

TEST(ApkArchive, adds_and_replaces_stored_files)
{
    CTempDirectory directory;
    const fs::path emptyZip = directory.GetPath() / "empty.zip";
    WriteBytes(emptyZip, std::string("PK\x05\x06", 4) + std::string(18, '\0'));
    WriteBytes(directory.GetPath() / "a.txt", "first");
    WriteBytes(directory.GetPath() / "b.so", "library");
    WriteBytes(directory.GetPath() / "c.txt", "second");

    std::string errorMessage;
    const fs::path firstZip = directory.GetPath() / "first.zip";
    CHECK(CApkArchive::AddFiles(
        emptyZip,
        { { "assets/a.txt", directory.GetPath() / "a.txt" }, { "lib/x86_64/libb.so", directory.GetPath() / "b.so" } },
        firstZip, errorMessage));
    const fs::path secondZip = directory.GetPath() / "second.zip";
    CHECK(CApkArchive::AddFiles(firstZip, { { "assets/a.txt", directory.GetPath() / "c.txt" } }, secondZip,
                                errorMessage));

    const std::vector<unsigned char> vZip = ReadBytes(secondZip);
    const std::vector<std::string> vNames = ListNames(vZip);
    CHECK(vNames.size() == 2);
    CHECK(vNames[0] == "lib/x86_64/libb.so");
    CHECK(vNames[1] == "assets/a.txt");
    const std::string content(vZip.begin(), vZip.end());
    CHECK(content.find("second") != std::string::npos);
    CHECK(content.find("first") == std::string::npos);
}

TEST(ApkArchive, copied_names_use_forward_slashes)
{
    CTempDirectory directory;
    WriteBytes(directory.GetPath() / "a.txt", "asset");
    const fs::path emptyZip = directory.GetPath() / "empty.zip";
    WriteBytes(emptyZip, std::string("PK\x05\x06", 4) + std::string(18, '\0'));
    std::string errorMessage;
    const fs::path windowsZip = directory.GetPath() / "windows.zip";
    CHECK(CApkArchive::AddFiles(emptyZip, { { "assets\\data\\a.txt", directory.GetPath() / "a.txt" } }, windowsZip,
                                errorMessage));
    const fs::path fixedZip = directory.GetPath() / "fixed.zip";
    CHECK(CApkArchive::AddFiles(windowsZip, {}, fixedZip, errorMessage));
    const std::vector<unsigned char> vZip = ReadBytes(fixedZip);
    const std::vector<std::string> vNames = ListNames(vZip);
    CHECK(vNames.size() == 1);
    CHECK(vNames[0] == "assets/data/a.txt");
}

TEST(ApkArchive, renames_copied_entries)
{
    CTempDirectory directory;
    WriteBytes(directory.GetPath() / "manifest.xml", "manifest");
    WriteBytes(directory.GetPath() / "classes.dex", "dex");
    const fs::path emptyZip = directory.GetPath() / "empty.zip";
    WriteBytes(emptyZip, std::string("PK\x05\x06", 4) + std::string(18, '\0'));
    std::string errorMessage;
    const fs::path baseZip = directory.GetPath() / "base.zip";
    CHECK(CApkArchive::AddFiles(emptyZip, { { "AndroidManifest.xml", directory.GetPath() / "manifest.xml" } }, baseZip,
                                errorMessage));
    const fs::path moduleZip = directory.GetPath() / "module.zip";
    CHECK(CApkArchive::AddFiles(baseZip, { { "dex/classes.dex", directory.GetPath() / "classes.dex" } }, moduleZip,
                                errorMessage, { { "AndroidManifest.xml", "manifest/AndroidManifest.xml" } }));
    const std::vector<std::string> vNames = ListNames(ReadBytes(moduleZip));
    CHECK(vNames.size() == 2);
    CHECK(vNames[0] == "manifest/AndroidManifest.xml");
    CHECK(vNames[1] == "dex/classes.dex");
}

TEST(ApkArchive, rejects_a_file_that_is_not_a_zip)
{
    CTempDirectory directory;
    const fs::path notZip = directory.GetPath() / "not.zip";
    WriteBytes(notZip, std::string(64, 'x'));
    std::string errorMessage;
    CHECK(!CApkArchive::AddFiles(notZip, {}, directory.GetPath() / "out.zip", errorMessage));
    CHECK(!errorMessage.empty());
}

TEST(AndroidPackage, default_name_comes_from_company_and_product)
{
    SProjectBuildSettings settings;
    settings.m_CompanyName = "Default Company";
    settings.m_ProductName = "3D Game!";
    CHECK(CProjectService::GetAndroidPackage(settings) == "com.defaultcompany.q3dgame");
    settings.m_AndroidPackage = "org.example.game";
    CHECK(CProjectService::GetAndroidPackage(settings) == "org.example.game");
}

TEST(AndroidPackage, validates_package_names)
{
    CHECK(CProjectService::IsValidAndroidPackage("com.example.game"));
    CHECK(CProjectService::IsValidAndroidPackage("org.my_studio.game2"));
    CHECK(!CProjectService::IsValidAndroidPackage("game"));
    CHECK(!CProjectService::IsValidAndroidPackage("com..game"));
    CHECK(!CProjectService::IsValidAndroidPackage("com.example."));
    CHECK(!CProjectService::IsValidAndroidPackage("com.1example"));
    CHECK(!CProjectService::IsValidAndroidPackage("com.exa-mple"));
    CHECK(!CProjectService::IsValidAndroidPackage(""));
}

TEST(FileHash, matches_known_digests)
{
    CHECK(CFileHash::ComputeSha1("abc") == "a9993e364706816aba3e25717850c26c9cd0d89d");
    CHECK(CFileHash::ComputeSha1("") == "da39a3ee5e6b4b0d3255bfef95601890afd80709");
    CHECK(CFileHash::ComputeSha256("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    const std::string longText(1000, 'a');
    CHECK(CFileHash::ComputeSha256(longText) == "41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3");

    const fs::path path = fs::temp_directory_path() / "quark_file_hash_test.bin";
    WriteBytes(path, longText);
    CHECK(CFileHash::ComputeFileSha256(path) == CFileHash::ComputeSha256(longText));
    CHECK(CFileHash::ComputeFileSha1(path) == CFileHash::ComputeSha1(longText));
    fs::remove(path);
    CHECK(CFileHash::ComputeFileSha1(path).empty());
}

TEST(AndroidInstaller, parses_repository_index)
{
    const std::string xml = "<sdk:sdk-repository>\n"
                            "  <license id=\"android-sdk-license\" type=\"text\">Terms &amp; &quot;Conditions&quot;\r\n"
                            "1. Introduction</license>\n"
                            "  <remotePackage path=\"cmdline-tools;latest\">\n"
                            "    <revision><major>24</major><minor>0</minor></revision>\n"
                            "    <uses-license ref=\"android-sdk-license\"/>\n"
                            "    <archives>\n"
                            "      <archive><complete><size>10</size><checksum type=\"sha1\">aa</checksum>"
                            "<url>tools-linux.zip</url></complete><host-os>linux</host-os></archive>\n"
                            "      <archive><complete><size>20</size><checksum type=\"sha1\">bb</checksum>"
                            "<url>tools-mac_x86_64.zip</url></complete><host-os>macosx</host-os>"
                            "<host-arch>x64</host-arch></archive>\n"
                            "      <archive><complete><size>30</size><checksum type=\"sha1\">cc</checksum>"
                            "<url>tools-mac_arm64.zip</url></complete><host-os>macosx</host-os>"
                            "<host-arch>aarch64</host-arch></archive>\n"
                            "    </archives>\n"
                            "  </remotePackage>\n"
                            "</sdk:sdk-repository>\n";
    SAndroidRepository repository;
    std::string errorMessage;
    CHECK(CAndroidInstaller::ParseRepository(xml, "macosx", "aarch64", repository, errorMessage));
    CHECK(repository.m_LicenseText == "Terms & \"Conditions\"\n1. Introduction");
    CHECK(repository.m_CommandLineToolsMajor == 24);
    CHECK(repository.m_CommandLineTools.m_Url == "https://dl.google.com/android/repository/tools-mac_arm64.zip");
    CHECK(repository.m_CommandLineTools.m_FileName == "tools-mac_arm64.zip");
    CHECK(repository.m_CommandLineTools.m_Checksum == "cc");
    CHECK(repository.m_CommandLineTools.m_Size == 30);
    CHECK(CAndroidInstaller::ParseRepository(xml, "linux", "x64", repository, errorMessage));
    CHECK(repository.m_CommandLineTools.m_Checksum == "aa");
    CHECK(!CAndroidInstaller::ParseRepository(xml, "windows", "x64", repository, errorMessage));
    CHECK(!CAndroidInstaller::ParseRepository("<sdk/>", "linux", "x64", repository, errorMessage));
}

TEST(AndroidInstaller, parses_adoptium_release)
{
    const std::string json = R"([{"binary":{"package":{"checksum":"abcd","link":"https://example.com/jdk.zip",)"
                             R"("name":"jdk.zip","size":123}},"release_name":"jdk-17"}])";
    SAndroidArchive archive;
    std::string errorMessage;
    CHECK(CAndroidInstaller::ParseJdkRelease(json, archive, errorMessage));
    CHECK(archive.m_Url == "https://example.com/jdk.zip");
    CHECK(archive.m_FileName == "jdk.zip");
    CHECK(archive.m_Checksum == "abcd");
    CHECK(archive.m_Size == 123);
    CHECK(!CAndroidInstaller::ParseJdkRelease("[]", archive, errorMessage));
    CHECK(!CAndroidInstaller::ParseJdkRelease("not json", archive, errorMessage));
    const std::string unsafe = R"([{"binary":{"package":{"checksum":"abcd","link":"https://example.com/a.zip",)"
                               R"("name":"../a.zip","size":1}}}])";
    CHECK(!CAndroidInstaller::ParseJdkRelease(unsafe, archive, errorMessage));
}

TEST(AndroidInstaller, plans_missing_parts)
{
    const fs::path sdk = fs::temp_directory_path() / "quark_android_plan_sdk";
    fs::remove_all(sdk);
    fs::create_directories(sdk);
    SAndroidToolchain toolchain;
    toolchain.m_SdkDirectory = sdk;
    SAndroidInstallPlan plan = CAndroidInstaller::CreatePlan(toolchain);
    CHECK(plan.m_SdkDirectory == sdk);
    CHECK(plan.m_InstallJdk);
    CHECK(plan.m_InstallCommandLineTools);
    CHECK(plan.m_vPackages.size() == 4);
    CHECK(CAndroidInstaller::NeedsSdkLicense(plan));

    fs::create_directories(sdk / "platform-tools");
    WriteBytes(CAndroidToolchain::GetToolPath(sdk / "platform-tools", "adb"), "");
    fs::create_directories(sdk / "cmdline-tools" / "latest" / "bin");
    WriteBytes(CAndroidToolchain::GetToolPath(sdk / "cmdline-tools" / "latest" / "bin", "android"), "");
    toolchain.m_NdkDirectory = sdk / "ndk";
    toolchain.m_BuildToolsDirectory = sdk / "build-tools";
    toolchain.m_JavaDirectory = sdk / "jdk";
    plan = CAndroidInstaller::CreatePlan(toolchain);
    CHECK(!plan.m_InstallJdk);
    CHECK(!plan.m_InstallCommandLineTools);
    CHECK(plan.m_vPackages.size() == 1);
    CHECK(plan.m_vPackages.front() == CAndroidInstaller::PLATFORM_PACKAGE);
    CHECK(!plan.m_CommandLineTool.empty());

    toolchain.m_PlatformJar = sdk / "android.jar";
    plan = CAndroidInstaller::CreatePlan(toolchain);
    CHECK(plan.m_vPackages.empty());
    CHECK(!CAndroidInstaller::NeedsSdkLicense(plan));
    CHECK(!plan.m_InstallBundletool);

    plan = CAndroidInstaller::CreatePlan(toolchain, true);
    CHECK(plan.m_InstallBundletool);
    CHECK(!CAndroidInstaller::NeedsSdkLicense(plan));
    toolchain.m_BundletoolJar = sdk / "bundletool.jar";
    CHECK(!CAndroidInstaller::CreatePlan(toolchain, true).m_InstallBundletool);
    fs::remove_all(sdk);
}

TEST(AndroidToolchain, app_bundle_needs_bundletool)
{
    SAndroidToolchain toolchain;
    toolchain.m_SdkDirectory = "sdk";
    toolchain.m_BuildToolsDirectory = "build-tools";
    toolchain.m_PlatformJar = "android.jar";
    toolchain.m_JavaDirectory = "jdk";
    toolchain.m_RuntimeDirectory = "runtime";
    const std::vector<std::string> vWithoutBundle = CAndroidToolchain::FindMissing(toolchain, {}, false, false);
    const std::vector<std::string> vWithBundle = CAndroidToolchain::FindMissing(toolchain, {}, false, true);
    CHECK(vWithBundle.size() == vWithoutBundle.size() + 1);
    CHECK(vWithBundle.back() == "bundletool");
}

TEST(AndroidPackage, output_extension_follows_the_format)
{
    SProjectBuildSettings settings;
    CHECK(CProjectService::GetAndroidOutputExtension(settings) == ".apk");
    settings.m_AndroidAppBundle = true;
    CHECK(CProjectService::GetAndroidOutputExtension(settings) == ".aab");
}
