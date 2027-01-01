#include "editor/android_installer.h"

#include "editor/file_hash.h"
#include "engine/process_runner.h"
#include "nlohmann/json.hpp"

#include <cstdlib>
#include <fstream>
#include <sstream>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;

namespace
{
#if defined(_WIN32)
    constexpr const char* HOST_OS = "windows";
    constexpr const char* ADOPTIUM_OS = "windows";
#elif defined(__APPLE__)
    constexpr const char* HOST_OS = "macosx";
    constexpr const char* ADOPTIUM_OS = "mac";
#else
    constexpr const char* HOST_OS = "linux";
    constexpr const char* ADOPTIUM_OS = "linux";
#endif
#if defined(__aarch64__) || defined(_M_ARM64)
    constexpr const char* HOST_ARCH = "aarch64";
#else
    constexpr const char* HOST_ARCH = "x64";
#endif

    std::string QuotePath(const fs::path& path)
    {
        return "\"" + path.string() + "\"";
    }

    std::string ReadFile(const fs::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        std::ostringstream stream;
        stream << file.rdbuf();
        return stream.str();
    }

    std::string UnescapeXml(const std::string& text)
    {
        static const std::pair<const char*, char> aEntities[] = {
            { "&lt;", '<' }, { "&gt;", '>' }, { "&quot;", '"' }, { "&apos;", '\'' }, { "&amp;", '&' }
        };
        std::string result;
        result.reserve(text.size());
        for (std::size_t index = 0; index < text.size(); ++index)
        {
            bool replaced = false;
            if (text[index] == '&')
            {
                for (const auto& [pEntity, character] : aEntities)
                {
                    if (text.compare(index, std::char_traits<char>::length(pEntity), pEntity) == 0)
                    {
                        result += character;
                        index += std::char_traits<char>::length(pEntity) - 1;
                        replaced = true;
                        break;
                    }
                }
            }
            if (!replaced && text[index] != '\r')
            {
                result += text[index];
            }
        }
        return result;
    }

    std::string TagValue(const std::string& block, const std::string& tag)
    {
        const std::size_t open = block.find("<" + tag);
        if (open == std::string::npos)
        {
            return {};
        }
        const std::size_t start = block.find('>', open);
        const std::size_t end = block.find("</" + tag + ">", open);
        if (start == std::string::npos || end == std::string::npos || end < start)
        {
            return {};
        }
        return block.substr(start + 1, end - start - 1);
    }

    std::string FileNameFromUrl(const std::string& url)
    {
        const std::size_t slash = url.find_last_of('/');
        return slash == std::string::npos ? url : url.substr(slash + 1);
    }

    std::string GetAdoptiumUrl()
    {
        return std::string("https://api.adoptium.net/v3/assets/latest/17/hotspot?architecture=") +
            (std::string(HOST_ARCH) == "x64" ? "x64" : "aarch64") + "&image_type=jdk&os=" + ADOPTIUM_OS +
            "&vendor=eclipse";
    }

    std::string GetCurlCommand()
    {
#if defined(_WIN32)
        const char* pSystemRoot = std::getenv("SystemRoot");
        const fs::path systemCurl =
            fs::path(pSystemRoot != nullptr ? pSystemRoot : "C:\\Windows") / "System32" / "curl.exe";
        std::error_code error;
        return fs::is_regular_file(systemCurl, error) ? QuotePath(systemCurl) : std::string("curl");
#else
        return "curl";
#endif
    }

    std::string GetExtractCommand(const fs::path& archive, const fs::path& directory)
    {
#if defined(_WIN32)
        const char* pSystemRoot = std::getenv("SystemRoot");
        const fs::path tar = fs::path(pSystemRoot != nullptr ? pSystemRoot : "C:\\Windows") / "System32" / "tar.exe";
        return QuotePath(tar) + " -xf " + QuotePath(archive) + " -C " + QuotePath(directory);
#else
        if (archive.extension() == ".zip")
        {
            return "unzip -q -o " + QuotePath(archive) + " -d " + QuotePath(directory);
        }
        return "tar -xzf " + QuotePath(archive) + " -C " + QuotePath(directory);
#endif
    }

    bool MoveDirectory(const fs::path& source, const fs::path& destination, std::string& errorMessage)
    {
        std::error_code error;
        fs::create_directories(destination.parent_path(), error);
        fs::rename(source, destination, error);
        if (!error)
        {
            return true;
        }
        error.clear();
        fs::copy(source, destination, fs::copy_options::recursive | fs::copy_options::overwrite_existing, error);
        if (error)
        {
            errorMessage = "Could not move " + source.string() + " to " + destination.string() + ": " + error.message();
            return false;
        }
        fs::remove_all(source, error);
        return true;
    }
} // anonymous

CAndroidInstaller::~CAndroidInstaller()
{
    if (m_Worker.valid())
    {
        m_Worker.wait();
    }
}

SAndroidInstallPlan CAndroidInstaller::CreatePlan(const SAndroidToolchain& toolchain, bool needsBundletool)
{
    SAndroidInstallPlan plan;
    plan.m_SdkDirectory =
        toolchain.m_SdkDirectory.empty() ? CAndroidToolchain::GetDefaultSdkDirectory() : toolchain.m_SdkDirectory;
    plan.m_InstallJdk = toolchain.m_JavaDirectory.empty();
    if (toolchain.m_NdkDirectory.empty())
    {
        plan.m_vPackages.emplace_back(NDK_PACKAGE);
    }
    if (toolchain.m_BuildToolsDirectory.empty())
    {
        plan.m_vPackages.emplace_back(BUILD_TOOLS_PACKAGE);
    }
    if (toolchain.m_PlatformJar.empty())
    {
        plan.m_vPackages.emplace_back(PLATFORM_PACKAGE);
    }
    std::error_code error;
    if (!fs::is_regular_file(CAndroidToolchain::GetToolPath(plan.m_SdkDirectory / "platform-tools", "adb"), error))
    {
        plan.m_vPackages.emplace_back(PLATFORM_TOOLS_PACKAGE);
    }
    plan.m_CommandLineTool = CAndroidToolchain::FindCommandLineTool(plan.m_SdkDirectory);
    plan.m_InstallCommandLineTools = !plan.m_vPackages.empty() && plan.m_CommandLineTool.empty();
    plan.m_InstallBundletool = needsBundletool && toolchain.m_BundletoolJar.empty();
    return plan;
}

bool CAndroidInstaller::NeedsSdkLicense(const SAndroidInstallPlan& plan)
{
    return plan.m_InstallCommandLineTools || !plan.m_vPackages.empty();
}

bool CAndroidInstaller::ParseRepository(const std::string& xml, const std::string& hostOs, const std::string& hostArch,
                                        SAndroidRepository& outRepository, std::string& errorMessage)
{
    const std::size_t licenseTag = xml.find("<license id=\"android-sdk-license\"");
    const std::size_t licenseStart = licenseTag == std::string::npos ? licenseTag : xml.find('>', licenseTag);
    const std::size_t licenseEnd =
        licenseStart == std::string::npos ? licenseStart : xml.find("</license>", licenseStart);
    if (licenseEnd == std::string::npos)
    {
        errorMessage = "The SDK repository index has no android-sdk-license.";
        return false;
    }
    outRepository.m_LicenseText = UnescapeXml(xml.substr(licenseStart + 1, licenseEnd - licenseStart - 1));

    const std::size_t packageStart = xml.find("<remotePackage path=\"cmdline-tools;latest\">");
    const std::size_t packageEnd =
        packageStart == std::string::npos ? packageStart : xml.find("</remotePackage>", packageStart);
    if (packageEnd == std::string::npos)
    {
        errorMessage = "The SDK repository index has no cmdline-tools;latest package.";
        return false;
    }
    const std::string package = xml.substr(packageStart, packageEnd - packageStart);
    if (package.find("<uses-license ref=\"android-sdk-license\"") == std::string::npos)
    {
        errorMessage = "The command-line tools use a license the editor does not show.";
        return false;
    }
    outRepository.m_CommandLineToolsMajor = std::atoi(TagValue(TagValue(package, "revision"), "major").c_str());

    std::size_t cursor = 0;
    while ((cursor = package.find("<archive>", cursor)) != std::string::npos)
    {
        const std::size_t archiveEnd = package.find("</archive>", cursor);
        if (archiveEnd == std::string::npos)
        {
            break;
        }
        const std::string archive = package.substr(cursor, archiveEnd - cursor);
        cursor = archiveEnd;
        const std::string arch = TagValue(archive, "host-arch");
        if (TagValue(archive, "host-os") != hostOs || (!arch.empty() && arch != hostArch))
        {
            continue;
        }
        const std::string url = TagValue(archive, "url");
        outRepository.m_CommandLineTools.m_FileName = FileNameFromUrl(url);
        outRepository.m_CommandLineTools.m_Url =
            url.find("://") == std::string::npos ? std::string(REPOSITORY_BASE_URL) + url : url;
        outRepository.m_CommandLineTools.m_Checksum = TagValue(archive, "checksum");
        outRepository.m_CommandLineTools.m_Size = std::strtoull(TagValue(archive, "size").c_str(), nullptr, 10);
        if (url.empty() || outRepository.m_CommandLineTools.m_Checksum.empty())
        {
            break;
        }
        return true;
    }
    errorMessage = "The SDK repository index has no command-line tools for " + hostOs + " " + hostArch + ".";
    return false;
}

bool CAndroidInstaller::ParseJdkRelease(const std::string& json, SAndroidArchive& outArchive, std::string& errorMessage)
{
    const nlohmann::json root = nlohmann::json::parse(json, nullptr, false);
    if (!root.is_array() || root.empty() || !root[0].contains("binary") || !root[0]["binary"].contains("package"))
    {
        errorMessage = "Adoptium did not return a JDK 17 build for this system.";
        return false;
    }
    const nlohmann::json& package = root[0]["binary"]["package"];
    outArchive.m_Url = package.value("link", std::string());
    outArchive.m_FileName = package.value("name", std::string());
    outArchive.m_Checksum = package.value("checksum", std::string());
    outArchive.m_Size = package.value("size", std::uint64_t{ 0 });
    if (outArchive.m_Url.rfind("https://", 0) != 0 || outArchive.m_FileName.empty() ||
        outArchive.m_FileName.find_first_of("/\\") != std::string::npos || outArchive.m_Checksum.empty())
    {
        errorMessage = "Adoptium returned an incomplete JDK description.";
        return false;
    }
    return true;
}

void CAndroidInstaller::Start(const SAndroidInstallPlan& plan)
{
    if (IsBusy())
    {
        return;
    }
    if (m_Worker.valid())
    {
        m_Worker.wait();
    }
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_Plan = plan;
        m_Repository = SAndroidRepository{};
        m_Progress = SAndroidInstallProgress{};
        m_Progress.m_State = EAndroidInstallState::FETCHING_LICENSE;
    }
    m_Worker = std::async(std::launch::async,
                          [this]()
                          {
                              FetchLicense();
                          });
}

void CAndroidInstaller::Accept()
{
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        if (m_Progress.m_State != EAndroidInstallState::WAITING_FOR_ACCEPT)
        {
            return;
        }
        m_Progress.m_State = EAndroidInstallState::INSTALLING;
    }
    if (m_Worker.valid())
    {
        m_Worker.wait();
    }
    m_Worker = std::async(std::launch::async,
                          [this]()
                          {
                              Install();
                          });
}

void CAndroidInstaller::Reset()
{
    if (IsBusy())
    {
        return;
    }
    std::lock_guard<std::mutex> lock(m_Mutex);
    m_Progress = SAndroidInstallProgress{};
}

bool CAndroidInstaller::IsBusy() const
{
    std::lock_guard<std::mutex> lock(m_Mutex);
    return m_Progress.m_State == EAndroidInstallState::FETCHING_LICENSE ||
        m_Progress.m_State == EAndroidInstallState::INSTALLING;
}

SAndroidInstallProgress CAndroidInstaller::GetProgress() const
{
    std::lock_guard<std::mutex> lock(m_Mutex);
    SAndroidInstallProgress progress = m_Progress;
    if (!m_DownloadPath.empty())
    {
        std::ifstream file(m_DownloadPath, std::ios::binary | std::ios::ate);
        const std::streamoff size = file ? static_cast<std::streamoff>(file.tellg()) : 0;
        progress.m_DownloadedBytes = size > 0 ? static_cast<std::uint64_t>(size) : 0;
    }
    return progress;
}

std::string CAndroidInstaller::GetLicenseText() const
{
    std::lock_guard<std::mutex> lock(m_Mutex);
    return m_Repository.m_LicenseText;
}

SAndroidInstallPlan CAndroidInstaller::GetPlan() const
{
    std::lock_guard<std::mutex> lock(m_Mutex);
    return m_Plan;
}

void CAndroidInstaller::FetchLicense()
{
    if (!NeedsSdkLicense(GetPlan()))
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_Progress.m_State = EAndroidInstallState::WAITING_FOR_ACCEPT;
        return;
    }
    const fs::path downloads = CAndroidToolchain::GetDataDirectory() / "downloads";
    std::error_code error;
    fs::create_directories(downloads, error);
    const fs::path indexPath = downloads / "repository2-3.xml";
    std::string errorMessage;
    SAndroidRepository repository;
    if (!Download(REPOSITORY_URL, indexPath, 0, errorMessage) ||
        !ParseRepository(ReadFile(indexPath), HOST_OS, HOST_ARCH, repository, errorMessage))
    {
        Fail(errorMessage);
        return;
    }
    std::lock_guard<std::mutex> lock(m_Mutex);
    m_Repository = repository;
    m_Progress.m_State = EAndroidInstallState::WAITING_FOR_ACCEPT;
}

void CAndroidInstaller::Install()
{
    const fs::path dataDirectory = CAndroidToolchain::GetDataDirectory();
    const fs::path downloads = dataDirectory / "downloads";
    std::error_code error;
    fs::create_directories(downloads, error);
    std::string errorMessage;
    SAndroidInstallPlan plan = GetPlan();

    if (plan.m_InstallJdk)
    {
        SetStep(EAndroidInstallStep::DOWNLOADING_JDK);
        const fs::path releasePath = downloads / "jdk17.json";
        SAndroidArchive jdk;
        if (!Download(GetAdoptiumUrl(), releasePath, 0, errorMessage) ||
            !ParseJdkRelease(ReadFile(releasePath), jdk, errorMessage))
        {
            Fail(errorMessage);
            return;
        }
        const fs::path archive = downloads / jdk.m_FileName;
        if (!Download(jdk.m_Url, archive, jdk.m_Size, errorMessage))
        {
            Fail(errorMessage);
            return;
        }
        if (CFileHash::ComputeFileSha256(archive) != jdk.m_Checksum)
        {
            Fail("The JDK download is damaged: its SHA-256 does not match.");
            return;
        }
        SetStep(EAndroidInstallStep::EXTRACTING_JDK);
        const fs::path jdkDirectory = dataDirectory / "jdk";
        fs::create_directories(jdkDirectory, error);
        if (!RunCommand(GetExtractCommand(archive, jdkDirectory), errorMessage))
        {
            Fail(errorMessage);
            return;
        }
        fs::remove(archive, error);
    }

    if (plan.m_InstallCommandLineTools)
    {
        SetStep(EAndroidInstallStep::DOWNLOADING_TOOLS);
        SAndroidRepository repository;
        {
            std::lock_guard<std::mutex> lock(m_Mutex);
            repository = m_Repository;
        }
        const SAndroidArchive& tools = repository.m_CommandLineTools;
        const fs::path archive = downloads / tools.m_FileName;
        if (!Download(tools.m_Url, archive, tools.m_Size, errorMessage))
        {
            Fail(errorMessage);
            return;
        }
        if (CFileHash::ComputeFileSha1(archive) != tools.m_Checksum)
        {
            Fail("The command-line tools download is damaged: its SHA-1 does not match.");
            return;
        }
        SetStep(EAndroidInstallStep::EXTRACTING_TOOLS);
        const fs::path extractDirectory = downloads / "cmdline-tools-extract";
        fs::remove_all(extractDirectory, error);
        fs::create_directories(extractDirectory, error);
        if (!RunCommand(GetExtractCommand(archive, extractDirectory), errorMessage))
        {
            Fail(errorMessage);
            return;
        }
        fs::path destination = plan.m_SdkDirectory / "cmdline-tools" / "latest";
        if (fs::exists(destination, error))
        {
            destination =
                plan.m_SdkDirectory / "cmdline-tools" / (std::to_string(repository.m_CommandLineToolsMajor) + ".0");
        }
        if (fs::exists(destination, error) ||
            !MoveDirectory(extractDirectory / "cmdline-tools", destination, errorMessage))
        {
            Fail(errorMessage.empty() ? destination.string() + " already exists." : errorMessage);
            return;
        }
        fs::remove_all(extractDirectory, error);
        fs::remove(archive, error);
        plan.m_CommandLineTool = CAndroidToolchain::FindCommandLineTool(plan.m_SdkDirectory);
        if (plan.m_CommandLineTool.empty())
        {
            Fail("The command-line tools were extracted, but their android tool was not found.");
            return;
        }
    }

    if (plan.m_InstallBundletool)
    {
        SetStep(EAndroidInstallStep::DOWNLOADING_BUNDLETOOL);
        const fs::path bundletoolDirectory = dataDirectory / "bundletool";
        fs::create_directories(bundletoolDirectory, error);
        const fs::path archive = downloads / BUNDLETOOL_FILE_NAME;
        if (!Download(BUNDLETOOL_URL, archive, BUNDLETOOL_SIZE, errorMessage))
        {
            Fail(errorMessage);
            return;
        }
        if (CFileHash::ComputeFileSha256(archive) != BUNDLETOOL_SHA256)
        {
            Fail("The bundletool download is damaged: its SHA-256 does not match.");
            return;
        }
        fs::rename(archive, bundletoolDirectory / BUNDLETOOL_FILE_NAME, error);
        if (error)
        {
            Fail("Could not move bundletool into " + bundletoolDirectory.string() + ": " + error.message());
            return;
        }
    }

    if (!plan.m_vPackages.empty())
    {
        SetStep(EAndroidInstallStep::INSTALLING_PACKAGES);
        fs::create_directories(plan.m_SdkDirectory, error);
        std::string command =
            QuotePath(plan.m_CommandLineTool) + " --sdk=" + QuotePath(plan.m_SdkDirectory) + " sdk install";
        for (const std::string& package : plan.m_vPackages)
        {
            command += " " + package;
        }
        if (!RunCommand(command, errorMessage))
        {
            Fail(errorMessage);
            return;
        }
    }

    fs::remove_all(downloads, error);
    std::lock_guard<std::mutex> lock(m_Mutex);
    m_Progress.m_Step = EAndroidInstallStep::NONE;
    m_Progress.m_State = EAndroidInstallState::DONE;
}

bool CAndroidInstaller::Download(const std::string& url, const fs::path& path, std::uint64_t size,
                                 std::string& errorMessage)
{
    std::error_code error;
    fs::remove(path, error);
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_DownloadPath = path;
        m_Progress.m_TotalBytes = size;
    }
    const bool downloaded =
        RunCommand(GetCurlCommand() + " -fsSL --retry 3 -o " + QuotePath(path) + " \"" + url + "\"", errorMessage);
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_DownloadPath.clear();
        m_Progress.m_TotalBytes = 0;
    }
    if (!downloaded)
    {
        errorMessage = "Download failed: " + url + "\n" + errorMessage;
        return false;
    }
    if (size != 0 && fs::file_size(path, error) != size)
    {
        errorMessage = "Download is incomplete: " + url;
        return false;
    }
    return true;
}

bool CAndroidInstaller::RunCommand(const std::string& command, std::string& errorMessage)
{
    std::string output;
    int exitCode = -1;
    const bool started = quark::CProcessRunner::Run(
        command,
        [&](const std::string& line)
        {
            output += line;
            output += '\n';
            if (!line.empty())
            {
                std::lock_guard<std::mutex> lock(m_Mutex);
                m_Progress.m_LastLine = line;
            }
        },
        exitCode);
    if (!started)
    {
        errorMessage = "Failed to start: " + command;
        return false;
    }
    if (exitCode != 0)
    {
        errorMessage = output.empty() ? "Exit code " + std::to_string(exitCode) + ": " + command : output;
        return false;
    }
    return true;
}

void CAndroidInstaller::SetStep(EAndroidInstallStep step)
{
    std::lock_guard<std::mutex> lock(m_Mutex);
    m_Progress.m_Step = step;
    m_Progress.m_LastLine.clear();
}

void CAndroidInstaller::Fail(const std::string& errorMessage)
{
    std::lock_guard<std::mutex> lock(m_Mutex);
    m_DownloadPath.clear();
    m_Progress.m_Error = errorMessage;
    m_Progress.m_State = EAndroidInstallState::FAILED;
}
