#ifndef __EDITOR_EDITOR_ASSET_MOVER_H__
#define __EDITOR_EDITOR_ASSET_MOVER_H__

#include <filesystem>
#include <string>

class CEditor;

class CAssetMover
{
public:
    static bool Rename(CEditor& editor, const std::filesystem::path& path, const std::string& name);
    static bool MoveToFolder(CEditor& editor, const std::filesystem::path& path, const std::filesystem::path& folder);

private:
    static bool Move(CEditor& editor, const std::filesystem::path& from, const std::filesystem::path& to);
};

#endif // __EDITOR_EDITOR_ASSET_MOVER_H__
