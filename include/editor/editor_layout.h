#ifndef __EDITOR_EDITOR_LAYOUT_H__
#define __EDITOR_EDITOR_LAYOUT_H__

#include "imgui.h"

class CEditor;

class CEditorLayout
{
public:
    static void Reset(ImGuiID dockspaceId, CEditor& editor);
    static void EnsureInitialized(CEditor& editor, ImGuiID dockspaceId);
    static ImGuiID FindConsoleDock(const CEditor& editor);
};

#endif // __EDITOR_EDITOR_LAYOUT_H__
