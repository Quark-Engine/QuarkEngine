#include "engine/android_platform.h"

#include <SDL3/SDL.h>
#include <dlfcn.h>

#include <cstdlib>
#include <fstream>
#include <sstream>
#include <system_error>
#include <vector>

namespace fs = std::filesystem;

namespace quark
{
    namespace
    {
        std::string LoadAsset(const std::string& assetPath, bool& outLoaded)
        {
            size_t size = 0;
            void* pData = SDL_LoadFile(assetPath.c_str(), &size);
            outLoaded = pData != nullptr;
            if (!pData)
            {
                return {};
            }
            std::string content(static_cast<const char*>(pData), size);
            SDL_free(pData);
            return content;
        }

        std::string ReadFile(const fs::path& path)
        {
            std::ifstream file(path, std::ios::binary);
            std::ostringstream content;
            content << file.rdbuf();
            return content.str();
        }

        bool IsSafeRelativePath(const fs::path& path)
        {
            if (path.empty() || path.is_absolute() || path.has_root_name())
            {
                return false;
            }
            for (const fs::path& component : path)
            {
                if (component == ".." || component == ".")
                {
                    return false;
                }
            }
            return true;
        }
    } // anonymous

    bool CAndroidPlatform::PrepareRuntime(fs::path& outExecutablePath, std::string& outError)
    {
        const char* pInternalPath = SDL_GetAndroidInternalStoragePath();
        const char* pCachePath = SDL_GetAndroidCachePath();
        if (!pInternalPath || !pCachePath)
        {
            outError = std::string("Could not find the app storage: ") + SDL_GetError();
            return false;
        }
        setenv("TMPDIR", pCachePath, 1);
        const fs::path internalPath(pInternalPath);
        if (!ExtractData(internalPath / "data", outError))
        {
            return false;
        }
        outExecutablePath = internalPath / "QuarkRuntime";
        return true;
    }

    bool CAndroidPlatform::ExtractData(const fs::path& dataPath, std::string& outError)
    {
        bool loaded = false;
        const std::string manifest = LoadAsset(DATA_MANIFEST, loaded);
        if (!loaded)
        {
            outError = std::string("Could not read ") + DATA_MANIFEST + " from the app: " + SDL_GetError();
            return false;
        }
        const fs::path extractedManifest = dataPath.parent_path() / "data_files.txt";
        std::error_code error;
        if (fs::is_regular_file(extractedManifest, error) && ReadFile(extractedManifest) == manifest)
        {
            return true;
        }
        fs::remove_all(dataPath, error);
        std::istringstream lines(manifest);
        std::string line;
        while (std::getline(lines, line))
        {
            if (!line.empty() && line.back() == '\r')
            {
                line.pop_back();
            }
            if (line.empty() || line.front() == '#')
            {
                continue;
            }
            const fs::path relativePath(line);
            if (!IsSafeRelativePath(relativePath))
            {
                outError = "Invalid packaged file path: " + line;
                return false;
            }
            const std::string content = LoadAsset("data/" + line, loaded);
            if (!loaded)
            {
                outError = "Could not read packaged file data/" + line + ": " + SDL_GetError();
                return false;
            }
            const fs::path targetPath = dataPath / relativePath;
            fs::create_directories(targetPath.parent_path(), error);
            std::ofstream target(targetPath, std::ios::binary | std::ios::trunc);
            target.write(content.data(), static_cast<std::streamsize>(content.size()));
            if (!target)
            {
                outError = "Could not write " + targetPath.string();
                return false;
            }
        }
        std::ofstream manifestFile(extractedManifest, std::ios::binary | std::ios::trunc);
        manifestFile << manifest;
        return static_cast<bool>(manifestFile);
    }

    void CAndroidPlatform::ApplyOrientation(const std::string& orientation)
    {
        const char* pOrientations = "LandscapeLeft LandscapeRight";
        if (orientation == "Portrait")
        {
            pOrientations = "Portrait";
        }
        else if (orientation == "Auto")
        {
            pOrientations = "LandscapeLeft LandscapeRight Portrait";
        }
        SDL_SetHint(SDL_HINT_ORIENTATIONS, pOrientations);
    }

    fs::path CAndroidPlatform::GetNativeLibraryDirectory()
    {
        Dl_info info = {};
        if (dladdr(reinterpret_cast<const void*>(&CAndroidPlatform::GetNativeLibraryDirectory), &info) == 0 ||
            !info.dli_fname)
        {
            return {};
        }
        return fs::path(info.dli_fname).parent_path();
    }
} // quark
