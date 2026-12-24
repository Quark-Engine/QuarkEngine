#ifndef __EDITOR_EDITOR_ANIMATOR_WINDOW_H__
#define __EDITOR_EDITOR_ANIMATOR_WINDOW_H__

#include "editor/editor_animation_assets.h"
#include "engine/animator.h"

#include "imgui.h"

#include <string>
#include <vector>

class CAssetReferences;
class CEditor;
class CAnimatorComponent;

enum class EAnimatorSelection
{
    NONE,
    STATE,
    TRANSITION,
    ENTRY,
    ANY_STATE,
    EXIT
};

class CAnimatorWindow
{
public:
    void Open(CEditor& editor, const SAnimatorSource& source);
    void UpdateReferences(const CAssetReferences& references);
    void Draw(CEditor& editor);
    bool DrawInspector(CEditor& editor);
    bool IsFocused() const
    {
        return m_Focused || m_InspectorFocused;
    }

    bool m_Visible = false;

private:
    struct SNodeRef
    {
        EAnimatorSelection m_Kind = EAnimatorSelection::NONE;
        int m_StateId = -1;
    };

    void FollowSelection(CEditor& editor);
    CAnimatorComponent* GetLiveAnimator(CEditor& editor) const;
    void DrawLayersPanel(CEditor& editor, quark::SAnimatorController& controller);
    void DrawParametersPanel(CEditor& editor, quark::SAnimatorController& controller);
    void DrawGraph(CEditor& editor, quark::SAnimatorController& controller);
    void DrawCanvasMenu(CEditor& editor, quark::SAnimatorController& controller);
    void DrawNodeMenu(quark::SAnimatorController& controller);
    void DrawStateInspector(CEditor& editor, quark::SAnimatorController& controller, quark::SAnimatorLayer& layer);
    void DrawTransitionInspector(quark::SAnimatorController& controller, quark::SAnimatorLayer& layer);
    void DrawTransitionList(quark::SAnimatorLayer& layer, int from);
    void DrawTransitionRow(quark::SAnimatorLayer& layer, int index);
    void DrawTransitionSettings(quark::SAnimatorTransition& transition);
    void DrawConditions(const quark::SAnimatorController& controller, quark::SAnimatorTransition& transition);
    bool DrawMotionField(CEditor& editor, const quark::SAnimatorController& controller, std::string& motion);
    ImVec2 GetNodePosition(const quark::SAnimatorLayer& layer, const SNodeRef& node) const;
    void SetNodePosition(quark::SAnimatorLayer& layer, const SNodeRef& node, const ImVec2& position) const;
    ImVec2 ToScreen(const ImVec2& graph) const;
    ImVec2 ToGraph(const ImVec2& screen) const;
    void Select(CEditor& editor, EAnimatorSelection kind, int value);
    void DeleteSelection(quark::SAnimatorController& controller);
    void CreateTransition(quark::SAnimatorLayer& layer, const SNodeRef& target);
    std::string GetNodeName(const quark::SAnimatorLayer& layer, int stateId) const;
    void FrameAll(const quark::SAnimatorLayer& layer, const ImVec2& size);
    int ClampLayer(const quark::SAnimatorController& controller) const;
    void Commit(CEditor& editor, const quark::SAnimatorController& before, const quark::SAnimatorController& after);

    SAnimatorSource m_Source;
    int m_LiveEntityId = -1;
    int m_Layer = 0;
    ImVec2 m_Pan = ImVec2(40.0f, 40.0f);
    float m_Zoom = 1.0f;
    ImVec2 m_CanvasOrigin = ImVec2(0.0f, 0.0f);
    EAnimatorSelection m_Selection = EAnimatorSelection::NONE;
    int m_SelectedState = -1;
    int m_SelectedTransition = -1;
    SNodeRef m_MenuNode;
    SNodeRef m_TransitionSource;
    SNodeRef m_DragNode;
    bool m_MakingTransition = false;
    bool m_DraggingNode = false;
    ImVec2 m_DragOffset = ImVec2(0.0f, 0.0f);
    ImVec2 m_MenuGraphPosition = ImVec2(0.0f, 0.0f);
    bool m_Focused = false;
    bool m_InspectorFocused = false;
    bool m_InspectorActive = false;
    int m_InspectorSceneSelection = -1;
    std::string m_InspectorAssetName;
    bool m_FramePending = true;
    bool m_FocusPending = false;
    char m_aParameterFilter[64] = {};
    std::vector<std::string> m_vClipPaths;
};

#endif // __EDITOR_EDITOR_ANIMATOR_WINDOW_H__
