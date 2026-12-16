#include "editor/editor_scene_file.h"

#include "editor/editor.h"
#include "editor/editor_desktop.h"
#include "editor/editor_prefab_stage.h"
#include "language_manager.h"
#include "project.h"

#include <filesystem>
#include <string>

namespace
{
    constexpr const char* SCENE_EXTENSION = ".json";
} // anonymous

std::string CSceneFileService::BrowseSceneSavePath(const std::string& defaultName)
{
    return CDesktopIntegration::SaveFileDialog("Scene JSON", "Scene JSON (*.json)\0*.json\0All Files (*.*)\0*.*\0",
                                               "json", defaultName);
}

void CSceneFileService::SaveAs(CEditor& editor)
{
    if (CPrefabStage::IsActive(editor))
    {
        editor.SetStatusMessage(CLanguageManager::Get().Word("prefab_mode_play_blocked"));
        return;
    }
    const std::string selectedFile = BrowseSceneSavePath("scene.json");
    if (selectedFile.empty())
    {
        return;
    }

    std::filesystem::path savePath(selectedFile);
    if (savePath.extension() != SCENE_EXTENSION)
    {
        savePath.replace_extension(SCENE_EXTENSION);
    }

    if (!CProjectService::SaveSceneDocument(savePath.string(), editor.m_Scene))
    {
        editor.SetStatusMessage("Failed to save scene");
        return;
    }

    editor.m_ActiveScenePath = std::filesystem::absolute(savePath);
    editor.m_SceneDirty = false;
    editor.m_Assets.RequestRefresh(editor.m_ProjectPath);
    editor.m_Ui.m_AssetBrowser.m_AssetListCacheDirty = true;
    editor.SetStatusMessage(TextFormat("Saved scene: %s", editor.m_ActiveScenePath.filename().string().c_str()));
}
