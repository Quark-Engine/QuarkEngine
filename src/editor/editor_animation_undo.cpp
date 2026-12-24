#include "editor/editor_animation_undo.h"

#include "assets/asset_references.h"
#include "editor/editor.h"
#include "engine/animation_assets.h"

#include "imgui.h"

namespace
{
    constexpr size_t MAX_HISTORY = 128;
} // anonymous

void CAnimationUndo::EditController(CEditor& editor, const SAnimatorSource& source,
                                    const quark::SAnimatorController& controller)
{
    SAnimationEdit edit;
    edit.m_Target = EAnimationEditTarget::CONTROLLER;
    edit.m_Source = source;
    Begin(editor, edit);
    animation_editor::SetController(editor, source, controller);
}

void CAnimationUndo::EditClip(CEditor& editor, const std::string& path, const quark::SAnimationClip& clip)
{
    SAnimationEdit edit;
    edit.m_Target = EAnimationEditTarget::CLIP;
    edit.m_ClipPath = path;
    Begin(editor, edit);
    quark::CAnimationAssets::Get().SetClip(path, clip);
    editor.RequestSceneRedraw();
}

void CAnimationUndo::Update(CEditor& editor)
{
    if (m_Pending && !ImGui::IsAnyItemActive() && !ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
        !ImGui::IsMouseDown(ImGuiMouseButton_Middle))
    {
        Flush(editor);
    }
}

void CAnimationUndo::Flush(CEditor& editor)
{
    if (!m_Pending)
    {
        return;
    }
    m_Pending = false;
    m_Current.m_After = Capture(editor, m_Current);
    if (m_Current.m_After == m_Current.m_Before)
    {
        return;
    }
    Restore(editor, m_Current, m_Current.m_After);
    m_vUndo.push_back(std::move(m_Current));
    if (m_vUndo.size() > MAX_HISTORY)
    {
        m_vUndo.erase(m_vUndo.begin());
    }
    m_vRedo.clear();
    m_Current = {};
}

bool CAnimationUndo::Undo(CEditor& editor)
{
    Flush(editor);
    if (m_vUndo.empty())
    {
        return false;
    }
    SAnimationEdit edit = std::move(m_vUndo.back());
    m_vUndo.pop_back();
    Restore(editor, edit, edit.m_Before);
    m_vRedo.push_back(std::move(edit));
    return true;
}

bool CAnimationUndo::Redo(CEditor& editor)
{
    Flush(editor);
    if (m_vRedo.empty())
    {
        return false;
    }
    SAnimationEdit edit = std::move(m_vRedo.back());
    m_vRedo.pop_back();
    Restore(editor, edit, edit.m_After);
    m_vUndo.push_back(std::move(edit));
    return true;
}

void CAnimationUndo::UpdateReferences(const CAssetReferences& references)
{
    UpdateReferences(m_vUndo, references);
    UpdateReferences(m_vRedo, references);
}

void CAnimationUndo::UpdateReferences(std::vector<SAnimationEdit>& vEdits, const CAssetReferences& references)
{
    for (SAnimationEdit& edit : vEdits)
    {
        references.UpdateReference(edit.m_Source.m_ControllerPath);
        references.UpdateReference(edit.m_ClipPath);
        for (nlohmann::json* pJson : { &edit.m_Before, &edit.m_After })
        {
            std::string document = pJson->dump();
            if (references.UpdateDocument(document))
            {
                *pJson = nlohmann::json::parse(document);
            }
        }
    }
}

void CAnimationUndo::Clear()
{
    m_vUndo.clear();
    m_vRedo.clear();
    m_Current = {};
    m_Pending = false;
}

nlohmann::json CAnimationUndo::Capture(CEditor& editor, const SAnimationEdit& edit)
{
    if (edit.m_Target == EAnimationEditTarget::CLIP)
    {
        const quark::SAnimationClip* pClip = quark::CAnimationAssets::Get().GetClip(edit.m_ClipPath);
        return pClip ? quark::animation_clip::ToJson(*pClip) : nlohmann::json();
    }
    const quark::SAnimatorController* pController = animation_editor::GetController(editor, edit.m_Source);
    return pController ? quark::animator::ToJson(*pController) : nlohmann::json();
}

void CAnimationUndo::Restore(CEditor& editor, const SAnimationEdit& edit, const nlohmann::json& json)
{
    if (json.is_null())
    {
        return;
    }
    if (edit.m_Target == EAnimationEditTarget::CLIP)
    {
        quark::CAnimationAssets::Get().SetClip(edit.m_ClipPath, quark::animation_clip::FromJson(json));
        quark::CAnimationAssets::Get().SaveClip(edit.m_ClipPath);
        editor.RequestSceneRedraw();
        return;
    }
    animation_editor::SetController(editor, edit.m_Source, quark::animator::FromJson(json));
    animation_editor::SaveController(editor, edit.m_Source);
}

bool CAnimationUndo::SameTarget(const SAnimationEdit& left, const SAnimationEdit& right)
{
    return left.m_Target == right.m_Target && left.m_Source == right.m_Source && left.m_ClipPath == right.m_ClipPath;
}

void CAnimationUndo::Begin(CEditor& editor, const SAnimationEdit& edit)
{
    if (m_Pending && SameTarget(m_Current, edit))
    {
        return;
    }
    Flush(editor);
    m_Current = edit;
    m_Current.m_Before = Capture(editor, m_Current);
    m_Pending = true;
}
