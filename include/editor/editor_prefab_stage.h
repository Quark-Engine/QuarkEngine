#ifndef __EDITOR_EDITOR_PREFAB_STAGE_H__
#define __EDITOR_EDITOR_PREFAB_STAGE_H__
#include "engine/scene_document.h"

#include <filesystem>
#include <stack>

class CEditor;

struct SPrefabStageState
{
    bool m_Active = false;
    bool m_PrefabSaved = false;
    bool m_ShowClosePrompt = false;
    bool m_SceneDirty = false;
    std::filesystem::path m_PrefabPath;
    std::filesystem::path m_ScenePath;
    quark::SSceneSnapshot m_SceneSnapshot;
    std::stack<quark::SSceneSnapshot> m_UndoStack;
    std::stack<quark::SSceneSnapshot> m_RedoStack;
};

class CPrefabStage
{
public:
    static bool IsActive(const CEditor& editor);
    static bool Open(CEditor& editor, const std::filesystem::path& prefabPath);
    static bool Save(CEditor& editor);
    static bool Close(CEditor& editor, bool save);
    static void RequestClose(CEditor& editor);
    static bool HasUnsavedSceneChanges(const CEditor& editor);
    static void DrawHeader(CEditor& editor);
};

#endif // __EDITOR_EDITOR_PREFAB_STAGE_H__
