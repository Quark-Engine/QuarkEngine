#ifndef __EDITOR_EDITOR_BLEND_TREE_H__
#define __EDITOR_EDITOR_BLEND_TREE_H__

#include "editor/editor_animation_assets.h"
#include "editor/editor_animator_fields.h"
#include "engine/animator.h"
#include "engine/blend_tree.h"

#include "imgui.h"

#include <string>
#include <vector>

class CAnimatorComponent;
class CEditor;

class CBlendTreeEditor
{
public:
    std::string DrawGraph(CEditor& editor, const SAnimatorSource& source, quark::SAnimatorController& controller,
                          const std::string& motion, CAnimatorComponent* pLive);
    void DrawInspector(CEditor& editor, quark::SAnimatorController& controller, const std::string& motion,
                       CAnimatorComponent* pLive);
    void DeleteSelected(quark::SBlendTree& tree);
    void ClearSelection();

private:
    void DrawParameters(quark::SAnimatorController& controller, const quark::SBlendTree& tree,
                        CAnimatorComponent* pLive);
    void DrawSettings(quark::SAnimatorController& controller, quark::SBlendTree& tree);
    void DrawLinearDiagram(const quark::SAnimatorController& controller, quark::SBlendTree& tree,
                           CAnimatorComponent* pLive);
    void DrawPlaneDiagram(quark::SAnimatorController& controller, quark::SBlendTree& tree, CAnimatorComponent* pLive);
    void DrawChildren(CEditor& editor, quark::SAnimatorController& controller, int treeIndex);
    void DrawAddMenu(quark::SAnimatorController& controller, int treeIndex);

    CAnimatorFields m_Fields;
    int m_SelectedChild = -1;
    int m_DraggedChild = -1;
    bool m_DraggingValue = false;
};

#endif // __EDITOR_EDITOR_BLEND_TREE_H__
