#include "editor/android_builder.h"

#include "editor/android_toolchain.h"
#include "editor/apk_archive.h"
#include "engine/process_runner.h"
#include "scripting/script_builder.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <system_error>
#include <unordered_map>

namespace fs = std::filesystem;

namespace
{
    constexpr const char* DEBUG_KEY_ALIAS = "androiddebugkey";
    constexpr const char* DEBUG_KEY_PASSWORD = "android";
    constexpr const char* ACTIVITY_NAME = "org.libsdl.app.SDLActivity";

    std::string QuotePath(const fs::path& path)
    {
        return "\"" + path.string() + "\"";
    }

    bool RunTool(const std::string& command, std::string& errorMessage,
                 const CAndroidBuilder::FProgressCallback& progressCallback)
    {
        std::string output;
        int exitCode = -1;
        const bool started = quark::CProcessRunner::Run(
            command,
            [&](const std::string& line)
            {
                output += line;
                output += '\n';
                if (progressCallback)
                {
                    progressCallback(line);
                }
            },
            exitCode);
        if (!started)
        {
            errorMessage = "Failed to start command: " + command;
            return false;
        }
        if (exitCode != 0)
        {
            errorMessage = output.empty() ? "Command failed with exit code " + std::to_string(exitCode) : output;
            return false;
        }
        return true;
    }

    std::string EscapeXml(const std::string& text)
    {
        std::string escaped;
        for (const char character : text)
        {
            switch (character)
            {
                case '&':
                    escaped += "&amp;";
                    break;
                case '<':
                    escaped += "&lt;";
                    break;
                case '>':
                    escaped += "&gt;";
                    break;
                case '"':
                    escaped += "&quot;";
                    break;
                case '\'':
                    escaped += "\\'";
                    break;
                default:
                    escaped += character;
                    break;
            }
        }
        return escaped;
    }

    const char* GetScreenOrientation(EAndroidOrientation orientation)
    {
        switch (orientation)
        {
            case EAndroidOrientation::PORTRAIT:
                return "sensorPortrait";
            case EAndroidOrientation::AUTO:
                return "fullSensor";
            default:
                return "sensorLandscape";
        }
    }

    bool WriteDataManifest(const fs::path& dataPath, std::string& errorMessage)
    {
        std::vector<std::string> vFiles;
        std::error_code error;
        for (fs::recursive_directory_iterator it(dataPath, error), end; !error && it != end; it.increment(error))
        {
            if (it->is_regular_file(error))
            {
                vFiles.push_back(it->path().lexically_relative(dataPath).generic_string());
            }
        }
        if (error)
        {
            errorMessage = "Failed to list the game data: " + error.message();
            return false;
        }
        std::sort(vFiles.begin(), vFiles.end());
        std::ofstream manifest(dataPath / "files.txt", std::ios::binary | std::ios::trunc);
        manifest << "#build " << std::chrono::system_clock::now().time_since_epoch().count() << '\n';
        for (const std::string& file : vFiles)
        {
            manifest << file << '\n';
        }
        manifest.close();
        if (!manifest)
        {
            errorMessage = "Failed to write the game data list";
            return false;
        }
        return true;
    }

    bool WriteAndroidManifest(const fs::path& path, const SProjectBuildSettings& settings, bool hasIcon,
                              std::string& errorMessage)
    {
        std::ofstream manifest(path, std::ios::binary | std::ios::trunc);
        manifest << "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
                 << "<manifest xmlns:android=\"http://schemas.android.com/apk/res/android\" package=\""
                 << CProjectService::GetAndroidPackage(settings) << "\">\n"
                 << "    <uses-feature android:glEsVersion=\"0x00030000\" android:required=\"true\" />\n"
                 << "    <uses-feature android:name=\"android.hardware.touchscreen\" android:required=\"false\" />\n"
                 << "    <uses-feature android:name=\"android.hardware.gamepad\" android:required=\"false\" />\n"
                 << "    <uses-permission android:name=\"android.permission.VIBRATE\" />\n"
                 << "    <application android:label=\"" << EscapeXml(settings.m_ProductName) << "\"";
        if (hasIcon)
        {
            manifest << " android:icon=\"@mipmap/ic_launcher\"";
        }
        manifest << " android:hasCode=\"true\" android:extractNativeLibs=\"true\"\n"
                 << "        android:theme=\"@android:style/Theme.NoTitleBar.Fullscreen\" "
                    "android:hardwareAccelerated=\"true\">\n"
                 << "        <activity android:name=\"" << ACTIVITY_NAME << "\" android:exported=\"true\"\n"
                 << "            android:configChanges=\"layoutDirection|locale|orientation|uiMode|screenLayout|"
                    "screenSize|smallestScreenSize|keyboard|keyboardHidden|navigation\"\n"
                 << "            android:launchMode=\"singleInstance\" android:screenOrientation=\""
                 << GetScreenOrientation(settings.m_AndroidOrientation) << "\">\n"
                 << "            <intent-filter>\n"
                 << "                <action android:name=\"android.intent.action.MAIN\" />\n"
                 << "                <category android:name=\"android.intent.category.LAUNCHER\" />\n"
                 << "            </intent-filter>\n"
                 << "        </activity>\n"
                 << "    </application>\n"
                 << "</manifest>\n";
        manifest.close();
        if (!manifest)
        {
            errorMessage = "Failed to write AndroidManifest.xml";
            return false;
        }
        return true;
    }

    fs::path GetHomeDirectory()
    {
#if defined(_WIN32)
        const char* pHome = std::getenv("USERPROFILE");
#else
        const char* pHome = std::getenv("HOME");
#endif
        return pHome != nullptr ? fs::path(pHome) : fs::path{};
    }

    bool HasEnvironmentValue(const char* pName)
    {
        const char* pValue = std::getenv(pName);
        return pValue != nullptr && pValue[0] != '\0';
    }

    struct SSigningKey
    {
        fs::path m_Keystore;
        std::string m_Alias;
        const char* m_pKeyVariable = nullptr;
        bool m_Debug = true;
    };

    bool ResolveSigningKey(const SAndroidToolchain& toolchain, const fs::path& projectRoot,
                           const SProjectBuildSettings& settings, SSigningKey& outKey, std::string& errorMessage,
                           const CAndroidBuilder::FProgressCallback& progressCallback)
    {
        std::error_code error;
        if (!settings.m_AndroidKeystorePath.empty())
        {
            fs::path keystore(settings.m_AndroidKeystorePath);
            if (keystore.is_relative())
            {
                keystore = projectRoot / keystore;
            }
            if (!fs::is_regular_file(keystore, error))
            {
                errorMessage = "The Android keystore was not found: " + keystore.string();
                return false;
            }
            if (settings.m_AndroidKeyAlias.empty())
            {
                errorMessage = "Set the key alias of the Android keystore in Build Settings";
                return false;
            }
            if (!HasEnvironmentValue(CAndroidBuilder::KEYSTORE_PASSWORD_VARIABLE))
            {
                errorMessage = "Enter the Android keystore password in Build Settings";
                return false;
            }
            outKey.m_Keystore = keystore;
            outKey.m_Alias = settings.m_AndroidKeyAlias;
            outKey.m_pKeyVariable = HasEnvironmentValue(CAndroidBuilder::KEY_PASSWORD_VARIABLE)
                ? CAndroidBuilder::KEY_PASSWORD_VARIABLE
                : CAndroidBuilder::KEYSTORE_PASSWORD_VARIABLE;
            outKey.m_Debug = false;
            return true;
        }

        const fs::path keystore = GetHomeDirectory() / ".android" / "debug.keystore";
        if (!fs::is_regular_file(keystore, error))
        {
            fs::create_directories(keystore.parent_path(), error);
            if (progressCallback)
            {
                progressCallback("Creating the Android debug keystore...");
            }
            const std::string command = QuotePath(CAndroidToolchain::GetJavaPath(toolchain, "keytool")) +
                " -genkeypair -keystore " + QuotePath(keystore) + " -storepass " + DEBUG_KEY_PASSWORD + " -keypass " +
                DEBUG_KEY_PASSWORD + " -alias " + DEBUG_KEY_ALIAS +
                " -keyalg RSA -keysize 2048 -validity 10000 -dname \"CN=Android Debug,O=Android,C=US\"";
            if (!RunTool(command, errorMessage, progressCallback))
            {
                return false;
            }
        }
        outKey.m_Keystore = keystore;
        outKey.m_Alias = DEBUG_KEY_ALIAS;
        outKey.m_Debug = true;
        return true;
    }

    std::string MakeApkSignerArguments(const SSigningKey& key)
    {
        if (key.m_Debug)
        {
            return " --ks " + QuotePath(key.m_Keystore) + " --ks-key-alias " + key.m_Alias +
                " --ks-pass pass:" + DEBUG_KEY_PASSWORD + " --key-pass pass:" + DEBUG_KEY_PASSWORD;
        }
        return " --ks " + QuotePath(key.m_Keystore) + " --ks-key-alias \"" + key.m_Alias +
            "\" --ks-pass env:" + CAndroidBuilder::KEYSTORE_PASSWORD_VARIABLE + " --key-pass env:" + key.m_pKeyVariable;
    }

    std::string MakeJarSignerArguments(const SSigningKey& key, const fs::path& file)
    {
        if (key.m_Debug)
        {
            return " -keystore " + QuotePath(key.m_Keystore) + " -storepass " + DEBUG_KEY_PASSWORD + " -keypass " +
                DEBUG_KEY_PASSWORD + " " + QuotePath(file) + " " + key.m_Alias;
        }
        return " -keystore " + QuotePath(key.m_Keystore) + " -storepass:env " +
            CAndroidBuilder::KEYSTORE_PASSWORD_VARIABLE + " -keypass:env " + key.m_pKeyVariable + " " +
            QuotePath(file) + " \"" + key.m_Alias + "\"";
    }

    std::string MakeDebugBundletoolArguments(const SSigningKey& key)
    {
        return " --ks=" + QuotePath(key.m_Keystore) + " --ks-key-alias=" + key.m_Alias +
            " --ks-pass=pass:" + DEBUG_KEY_PASSWORD + " --key-pass=pass:" + DEBUG_KEY_PASSWORD;
    }
    bool BuildBundle(const SAndroidToolchain& toolchain, const fs::path& stagingRoot, const fs::path& baseArchive,
                     const std::vector<SApkEntry>& vEntries, const SSigningKey& key, const fs::path& outputPath,
                     std::string& errorMessage, const CAndroidBuilder::FProgressCallback& progressCallback)
    {
        if (progressCallback)
        {
            progressCallback("Writing the base module...");
        }
        const fs::path moduleArchive = stagingRoot / "base.zip";
        const std::unordered_map<std::string, std::string> renames = { { "AndroidManifest.xml",
                                                                         "manifest/AndroidManifest.xml" } };
        if (!CApkArchive::AddFiles(baseArchive, vEntries, moduleArchive, errorMessage, renames))
        {
            return false;
        }
        if (progressCallback)
        {
            progressCallback("Building the Android App Bundle...");
        }
        std::error_code error;
        fs::remove(outputPath, error);
        const std::string java = QuotePath(CAndroidToolchain::GetJavaPath(toolchain, "java"));
        if (!RunTool(java + " -jar " + QuotePath(toolchain.m_BundletoolJar) +
                         " build-bundle --modules=" + QuotePath(moduleArchive) + " --output=" + QuotePath(outputPath),
                     errorMessage, progressCallback))
        {
            return false;
        }
        if (progressCallback)
        {
            progressCallback(key.m_Debug ? "Signing the App Bundle with the debug key. Google Play needs your own "
                                           "upload key: choose a keystore in Build Settings."
                                         : "Signing the App Bundle...");
        }
        return RunTool(QuotePath(CAndroidToolchain::GetJavaPath(toolchain, "jarsigner")) + " -sigalg SHA256withRSA" +
                           " -digestalg SHA-256" + MakeJarSignerArguments(key, outputPath),
                       errorMessage, progressCallback);
    }
} // anonymous

std::vector<std::string> CAndroidBuilder::GetAbis(const SProjectBuildSettings& settings)
{
    std::vector<std::string> vAbis;
    if (settings.m_AndroidArm64)
    {
        vAbis.emplace_back("arm64-v8a");
    }
    if (settings.m_AndroidX86_64)
    {
        vAbis.emplace_back("x86_64");
    }
    return vAbis;
}

bool CAndroidBuilder::Build(const fs::path& projectRoot, const fs::path& stagingRoot,
                            const SProjectBuildSettings& settings, const fs::path& outputPath,
                            std::string& errorMessage, const FProgressCallback& progressCallback)
{
    const std::vector<std::string> vAbis = GetAbis(settings);
    if (vAbis.empty())
    {
        errorMessage = "Select at least one Android architecture in Build Settings";
        return false;
    }
    const std::string package = CProjectService::GetAndroidPackage(settings);
    if (!CProjectService::IsValidAndroidPackage(package))
    {
        errorMessage = "The Android package name is not valid: " + package;
        return false;
    }
    const bool hasScripts = quark::script::CScriptBuilder::HasSources(projectRoot.string());
    const SAndroidToolchain toolchain =
        CAndroidToolchain::Detect(quark::script::CScriptBuilder::GetExecutableDirectory());
    const bool appBundle = settings.m_AndroidAppBundle;
    const std::vector<std::string> vMissing = CAndroidToolchain::FindMissing(toolchain, vAbis, hasScripts, appBundle);
    if (!vMissing.empty())
    {
        errorMessage = "Android build tools are missing:";
        for (const std::string& missing : vMissing)
        {
            errorMessage += "\n- " + missing;
        }
        return false;
    }

    std::error_code error;
    const fs::path dataPath = stagingRoot / "assets" / "data";
    if (!WriteDataManifest(dataPath, errorMessage))
    {
        return false;
    }

    std::string resourceArgument;
    if (!settings.m_AndroidIconPath.empty())
    {
        const fs::path icon = projectRoot / settings.m_AndroidIconPath;
        if (fs::path(settings.m_AndroidIconPath).extension() != ".png" || !fs::is_regular_file(icon, error))
        {
            errorMessage = "The Android icon is missing or is not a PNG file";
            return false;
        }
        const fs::path iconDirectory = stagingRoot / "res" / "mipmap";
        fs::create_directories(iconDirectory, error);
        fs::copy_file(icon, iconDirectory / "ic_launcher.png", fs::copy_options::overwrite_existing, error);
        if (error)
        {
            errorMessage = "Failed to copy the Android icon: " + error.message();
            return false;
        }
        if (progressCallback)
        {
            progressCallback("Compiling Android resources...");
        }
        const fs::path resources = stagingRoot / "resources.zip";
        if (!RunTool(QuotePath(CAndroidToolchain::GetToolPath(toolchain.m_BuildToolsDirectory, "aapt2")) +
                         " compile --dir " + QuotePath(stagingRoot / "res") + " -o " + QuotePath(resources),
                     errorMessage, progressCallback))
        {
            return false;
        }
        resourceArgument = " " + QuotePath(resources);
    }

    const fs::path manifestPath = stagingRoot / "AndroidManifest.xml";
    if (!WriteAndroidManifest(manifestPath, settings, !resourceArgument.empty(), errorMessage))
    {
        return false;
    }
    if (progressCallback)
    {
        progressCallback("Packaging Android resources...");
    }
    const fs::path baseApk = stagingRoot / "base.apk";
    const std::string linkCommand =
        QuotePath(CAndroidToolchain::GetToolPath(toolchain.m_BuildToolsDirectory, "aapt2")) + " link -o " +
        QuotePath(baseApk) + " -I " + QuotePath(toolchain.m_PlatformJar) + " --manifest " + QuotePath(manifestPath) +
        " -A " + QuotePath(stagingRoot / "assets") + resourceArgument + " --min-sdk-version " +
        std::to_string(CAndroidToolchain::MIN_API_LEVEL) + " --target-sdk-version " +
        std::to_string(toolchain.m_PlatformApiLevel) + " --version-code " +
        std::to_string(settings.m_AndroidVersionCode) + " --version-name \"" + settings.m_Version + "\"" +
        (appBundle ? " --proto-format" : "");
    if (!RunTool(linkCommand, errorMessage, progressCallback))
    {
        return false;
    }

    std::vector<SApkEntry> vEntries = { { appBundle ? "dex/classes.dex" : "classes.dex",
                                          toolchain.m_RuntimeDirectory / "classes.dex" } };
    for (const std::string& abi : vAbis)
    {
        const fs::path libraryDirectory = CAndroidToolchain::GetRuntimeLibraryDirectory(toolchain, abi);
        for (const fs::directory_entry& entry : fs::directory_iterator(libraryDirectory, error))
        {
            if (entry.is_regular_file(error) && entry.path().extension() == ".so")
            {
                vEntries.push_back({ "lib/" + abi + "/" + entry.path().filename().string(), entry.path() });
            }
        }
        if (!hasScripts)
        {
            continue;
        }
        quark::script::SAndroidScriptTarget target;
        target.m_NdkDirectory = toolchain.m_NdkDirectory;
        target.m_RuntimeLibraryDirectory = libraryDirectory;
        target.m_Abi = abi;
        target.m_ApiLevel = CAndroidToolchain::MIN_API_LEVEL;
        target.m_ReleaseBuild = settings.m_Profile == EProjectBuildProfile::RELEASE;
        fs::path scriptLibrary;
        if (!quark::script::CScriptBuilder::BuildAndroid(projectRoot.string(), target, scriptLibrary, errorMessage,
                                                         progressCallback))
        {
            return false;
        }
        vEntries.push_back({ "lib/" + abi + "/libGameScripts.so", scriptLibrary });
    }

    SSigningKey key;
    if (!ResolveSigningKey(toolchain, projectRoot, settings, key, errorMessage, progressCallback))
    {
        return false;
    }
    if (appBundle)
    {
        return BuildBundle(toolchain, stagingRoot, baseApk, vEntries, key, outputPath, errorMessage, progressCallback);
    }

    if (progressCallback)
    {
        progressCallback("Writing the APK...");
    }
    const fs::path unalignedApk = stagingRoot / "unaligned.apk";
    if (!CApkArchive::AddFiles(baseApk, vEntries, unalignedApk, errorMessage))
    {
        return false;
    }
    const fs::path alignedApk = stagingRoot / "aligned.apk";
    if (!RunTool(QuotePath(CAndroidToolchain::GetToolPath(toolchain.m_BuildToolsDirectory, "zipalign")) + " -p -f 4 " +
                     QuotePath(unalignedApk) + " " + QuotePath(alignedApk),
                 errorMessage, progressCallback))
    {
        return false;
    }

    if (progressCallback)
    {
        progressCallback("Signing the APK...");
    }
    fs::remove(outputPath, error);
    const std::string signCommand = QuotePath(CAndroidToolchain::GetJavaPath(toolchain, "java")) + " -jar " +
        QuotePath(toolchain.m_BuildToolsDirectory / "lib" / "apksigner.jar") + " sign" + MakeApkSignerArguments(key) +
        " --out " + QuotePath(outputPath) + " " + QuotePath(alignedApk);
    if (!RunTool(signCommand, errorMessage, progressCallback))
    {
        return false;
    }
    fs::remove(fs::path(outputPath).concat(".idsig"), error);
    return true;
}

bool CAndroidBuilder::InstallAndRun(const fs::path& apkPath, const std::string& package, std::string& errorMessage,
                                    const FProgressCallback& progressCallback)
{
    const SAndroidToolchain toolchain =
        CAndroidToolchain::Detect(quark::script::CScriptBuilder::GetExecutableDirectory());
    const fs::path adb = CAndroidToolchain::GetAdbPath(toolchain);
    std::error_code error;
    if (!fs::is_regular_file(adb, error))
    {
        errorMessage = "Android platform-tools (adb) are missing";
        return false;
    }
    if (apkPath.extension() == ".aab")
    {
        if (toolchain.m_BundletoolJar.empty())
        {
            errorMessage = "bundletool is missing: install it from Build Settings";
            return false;
        }
        SSigningKey debugKey;
        if (!ResolveSigningKey(toolchain, {}, SProjectBuildSettings{}, debugKey, errorMessage, progressCallback))
        {
            return false;
        }
        if (progressCallback)
        {
            progressCallback("Installing the App Bundle on the device...");
        }
        const fs::path apkSet = fs::path(apkPath).replace_extension(".apks");
        const std::string bundletool = QuotePath(CAndroidToolchain::GetJavaPath(toolchain, "java")) + " -jar " +
            QuotePath(toolchain.m_BundletoolJar);
        const bool installed =
            RunTool(bundletool + " build-apks --bundle=" + QuotePath(apkPath) + " --output=" + QuotePath(apkSet) +
                        " --overwrite --connected-device --adb=" + QuotePath(adb) +
                        MakeDebugBundletoolArguments(debugKey),
                    errorMessage, progressCallback) &&
            RunTool(bundletool + " install-apks --apks=" + QuotePath(apkSet) + " --adb=" + QuotePath(adb), errorMessage,
                    progressCallback);
        fs::remove(apkSet, error);
        if (!installed)
        {
            return false;
        }
    }
    else
    {
        if (progressCallback)
        {
            progressCallback("Installing the APK on the device...");
        }
        if (!RunTool(QuotePath(adb) + " install -r " + QuotePath(apkPath), errorMessage, progressCallback))
        {
            return false;
        }
    }
    if (progressCallback)
    {
        progressCallback("Starting the game on the device...");
    }
    return RunTool(QuotePath(adb) + " shell am start -n " + package + "/" + ACTIVITY_NAME, errorMessage,
                   progressCallback);
}
