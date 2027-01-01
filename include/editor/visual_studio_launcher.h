#ifndef __EDITOR_VISUAL_STUDIO_LAUNCHER_H__
#define __EDITOR_VISUAL_STUDIO_LAUNCHER_H__

#include <filesystem>
#include <string>

class CVisualStudioLauncher
{
public:
    static std::filesystem::path FindDevenv();
    static std::string ParseVswhereOutput(const std::string& output);
    static bool Open(const std::filesystem::path& file, int line, const std::filesystem::path& solution);
};

#endif // __EDITOR_VISUAL_STUDIO_LAUNCHER_H__
