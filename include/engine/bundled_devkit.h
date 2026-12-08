#ifndef __ENGINE_BUNDLED_DEVKIT_H__
#define __ENGINE_BUNDLED_DEVKIT_H__

#include <filesystem>
#include <string>

namespace quark
{
    std::filesystem::path BundledDevkitDirectory(const std::filesystem::path& executableDirectory);

    bool ExtractBundledDevkit(const std::filesystem::path& executableDirectory, std::string& errorMessage);

} // quark

#endif // __ENGINE_BUNDLED_DEVKIT_H__
