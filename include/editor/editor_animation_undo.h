#ifndef __EDITOR_EDITOR_ANIMATION_UNDO_H__
#define __EDITOR_EDITOR_ANIMATION_UNDO_H__

#include "editor/editor_animation_assets.h"

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

class CAssetReferences;
class CEditor;

enum class EAnimationEditTarget
{
    CONTROLLER,
    CLIP
};

struct SAnimationEdit
{
    EAnimationEditTarget m_Target = EAnimationEditTarget::CONTROLLER;
    SAnimatorSource m_Source;
    std::string m_ClipPath;
    nlohmann::json m_Before;
    nlohmann::json m_After;
};

class CAnimationUndo
{
public:
    void EditController(CEditor& editor, const SAnimatorSource& source, const quark::SAnimatorController& controller);
    void EditClip(CEditor& editor, const std::string& path, const quark::SAnimationClip& clip);
    void Update(CEditor& editor);
    void Flush(CEditor& editor);
    bool Undo(CEditor& editor);
    bool Redo(CEditor& editor);
    bool CanUndo() const
    {
        return !m_vUndo.empty() || m_Pending;
    }
    bool CanRedo() const
    {
        return !m_vRedo.empty();
    }
    void UpdateReferences(const CAssetReferences& references);
    void Clear();

private:
    static nlohmann::json Capture(CEditor& editor, const SAnimationEdit& edit);
    static void Restore(CEditor& editor, const SAnimationEdit& edit, const nlohmann::json& json);
    static bool SameTarget(const SAnimationEdit& left, const SAnimationEdit& right);
    static void UpdateReferences(std::vector<SAnimationEdit>& vEdits, const CAssetReferences& references);
    void Begin(CEditor& editor, const SAnimationEdit& edit);

    std::vector<SAnimationEdit> m_vUndo;
    std::vector<SAnimationEdit> m_vRedo;
    SAnimationEdit m_Current;
    bool m_Pending = false;
};

#endif // __EDITOR_EDITOR_ANIMATION_UNDO_H__
