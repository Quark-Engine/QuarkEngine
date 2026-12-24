#ifndef __EDITOR_EDITOR_ANIMATOR_WINDOW_H__
#define __EDITOR_EDITOR_ANIMATOR_WINDOW_H__

#include "editor/editor_animation_assets.h"
#include "editor/editor_animator_fields.h"
#include "editor/editor_blend_tree.h"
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
    EXIT,
    MACHINE,
    PARENT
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

        bool operator==(const SNodeRef& other) const = default;
    };

    struct SNodePosition
    {
        float* m_pX = nullptr;
        float* m_pY = nullptr;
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
    void DrawMachineInspector(quark::SAnimatorLayer& layer);
    void DrawBreadcrumb(const quark::SAnimatorController& controller, const quark::SAnimatorLayer& layer);
    void DrawBlendTree(CEditor& editor, quark::SAnimatorController& controller);
    void DrawTargetMenu(quark::SAnimatorLayer& layer);
    void MoveNode(quark::SAnimatorLayer& layer, const SNodeRef& node, int machine) const;
    void ShowMachine(int machine);
    void OpenBlendTree(int stateId, const std::string& motion);
    void OpenNode(CEditor& editor, const quark::SAnimatorController& controller, const SNodeRef& node);
    void ValidateView(const quark::SAnimatorController& controller, const quark::SAnimatorLayer& layer);
    std::vector<SNodeRef> GetVisibleNodes(const quark::SAnimatorLayer& layer) const;
    SNodeRef MapNode(const quark::SAnimatorLayer& layer, int id) const;
    bool MapTransition(const quark::SAnimatorLayer& layer, const quark::SAnimatorTransition& transition,
                       SNodeRef& outFrom, SNodeRef& outTo) const;
    static ImVec2 GetNodeSize(const SNodeRef& node);
    SNodePosition FindNodePosition(quark::SAnimatorLayer& layer, const SNodeRef& node) const;
    ImVec2 GetNodePosition(quark::SAnimatorLayer& layer, const SNodeRef& node) const;
    void SetNodePosition(quark::SAnimatorLayer& layer, const SNodeRef& node, const ImVec2& position) const;
    ImVec2 ToScreen(const ImVec2& graph) const;
    ImVec2 ToGraph(const ImVec2& screen) const;
    void Select(CEditor& editor, EAnimatorSelection kind, int value);
    void DeleteSelection(quark::SAnimatorController& controller);
    void CreateTransition(quark::SAnimatorLayer& layer, const SNodeRef& target);
    std::string GetNodeName(const quark::SAnimatorLayer& layer, int stateId) const;
    std::string GetMachineName(const quark::SAnimatorLayer& layer, int machine) const;
    void FrameAll(quark::SAnimatorLayer& layer, const ImVec2& size);
    int ClampLayer(const quark::SAnimatorController& controller) const;
    void Commit(CEditor& editor, const quark::SAnimatorController& before, const quark::SAnimatorController& after);

    SAnimatorSource m_Source;
    int m_LiveEntityId = -1;
    int m_Layer = 0;
    int m_Machine = quark::animator::ROOT_MACHINE;
    int m_TreeState = -1;
    std::vector<std::string> m_vTreePath;
    CAnimatorFields m_Fields;
    CBlendTreeEditor m_BlendTree;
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
};

#endif // __EDITOR_EDITOR_ANIMATOR_WINDOW_H__
