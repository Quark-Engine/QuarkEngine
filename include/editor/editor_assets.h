#ifndef __EDITOR_ASSETS_H__
#define __EDITOR_ASSETS_H__

#include "../editor.h"
#include "../models.h"
#include <string>
#include <filesystem>

namespace fs = std::filesystem;

void DrawAssetsUi(CEditor& editor);
void DrawSelectedTextureInspector(CEditor& editor);
bool DrawAssetFilterCombo(const char* pId, int& filter);

bool ImportPathToResources(const fs::path& src, const fs::path& resourceDir);

void CleanupAssetsUi(CEditor& editor);

#endif // __EDITOR_ASSETS_H__
