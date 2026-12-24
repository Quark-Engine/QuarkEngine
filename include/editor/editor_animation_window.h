#ifndef __EDITOR_EDITOR_ANIMATION_WINDOW_H__
#define __EDITOR_EDITOR_ANIMATION_WINDOW_H__

#include "editor/editor_animation_assets.h"
#include "editor/editor_animation_clipboard.h"
#include "engine/animation_clip.h"

#include "imgui.h"

#include <string>
#include <vector>

class CAssetReferences;
class CEditor;
class CEntity;

enum class EAnimationView
{
    DOPESHEET,
    CURVES
};

class CAnimationWindow
{
public:
    void Open(CEditor& editor, const SAnimatorSource& source, const std::string& motion);
    void OpenClipAsset(CEditor& editor, const std::string& path);
    void UpdateReferences(const CAssetReferences& references);
    void Draw(CEditor& editor);
    bool DrawAssetInspector(CEditor& editor);
    bool IsFocused() const
    {
        return m_Focused;
    }

    bool m_Visible = false;

private:
    struct SRowLayout
    {
        int m_Row = 0;
        float m_Top = 0.0f;
        float m_Bottom = 0.0f;
    };

    void FollowSelection(CEditor& editor);
    void SyncPreview(CEditor& editor);
    const quark::SAnimationClip* GetClip(CEditor& editor) const;
    int GetRootIndex(CEditor& editor) const;
    std::string GetSpriteSheet(CEditor& editor, const quark::SAnimationClip& clip, const quark::SSpriteKey* pKey) const;
    void DrawEmptyState(CEditor& editor);
    void DrawCreatePopup(CEditor& editor);
    void DrawToolbar(CEditor& editor, quark::SAnimationClip& clip);
    void DrawClipCombo(CEditor& editor);
    void DrawHeader(CEditor& editor, quark::SAnimationClip& clip, float left, float width);
    void DrawBody(CEditor& editor, quark::SAnimationClip& clip);
    void DrawPropertyRow(CEditor& editor, quark::SAnimationClip& clip, int row, const ImVec2& position, float width);
    void DrawDopesheet(CEditor& editor, quark::SAnimationClip& clip, const ImVec2& position, const ImVec2& size);
    void DrawCurves(CEditor& editor, quark::SAnimationClip& clip, const ImVec2& position, const ImVec2& size);
    void DrawAddPropertyMenu(CEditor& editor, quark::SAnimationClip& clip);
    void DrawKeyMenu(CEditor& editor, quark::SAnimationClip& clip);
    void DrawEventPopup(quark::SAnimationClip& clip);
    void DrawSpritePopup(CEditor& editor, quark::SAnimationClip& clip);
    void DrawTimeOverlay(const quark::SAnimationClip& clip, float top, float bottom, float right) const;
    void DrawPlayhead(CEditor& editor, float top, float bottom, float right) const;
    void DrawPlayheadHandle(CEditor& editor, float top, float right) const;
    void NavigateTimeline(bool hovered, bool active);
    bool IsOverPlayhead(float x) const;
    void BeginScrub(CEditor& editor, const quark::SAnimationClip& clip, bool keepOffset);
    void UpdateScrub(CEditor& editor, const quark::SAnimationClip& clip, float width);
    void HandleShortcuts(CEditor& editor, quark::SAnimationClip& clip);
    void CopySelection(const quark::SAnimationClip& clip);
    void Paste(quark::SAnimationClip& clip, float time);
    void DeleteSelected(quark::SAnimationClip& clip);
    void SelectAll(const quark::SAnimationClip& clip);
    void SetTime(CEditor& editor, float time);
    float TimeToX(float time) const;
    float XToTime(float x) const;
    void GetRowTimes(const quark::SAnimationClip& clip, int row, std::vector<float>& vOutTimes) const;
    bool IsSelected(int row, float time) const;
    void SelectAtTime(const quark::SAnimationClip& clip, float time, bool additive);
    void MoveSelection(quark::SAnimationClip& clip, float delta);
    void DeleteSelection(quark::SAnimationClip& clip);
    void AddKeyframe(CEditor& editor, quark::SAnimationClip& clip, float time);
    void AddKey(CEditor& editor, quark::SAnimationClip& clip, int row, float time);
    void SetTangentMode(quark::SAnimationClip& clip, quark::EAnimationTangentMode mode);
    float NextKeyTime(const quark::SAnimationClip& clip, float time, bool forward) const;
    void Commit(CEditor& editor, const quark::SAnimationClip& before, const quark::SAnimationClip& after);

    int m_EntityId = -1;
    SAnimatorSource m_Source;
    std::string m_Motion;
    float m_Time = 0.0f;
    bool m_Previewing = false;
    float m_ViewStart = 0.0f;
    float m_PixelsPerSecond = 240.0f;
    float m_TimelineLeft = 0.0f;
    EAnimationView m_View = EAnimationView::DOPESHEET;
    std::vector<SAnimationKeySelection> m_vSelection;
    CAnimationClipboard m_Clipboard;
    std::vector<SRowLayout> m_vRows;
    std::vector<int> m_vVisibleCurves;
    bool m_Dragging = false;
    float m_DragStartX = 0.0f;
    float m_DragStartY = 0.0f;
    float m_DragDelta = 0.0f;
    float m_DragValueDelta = 0.0f;
    float m_CurveMin = 0.0f;
    float m_CurveMax = 1.0f;
    bool m_BoxSelecting = false;
    ImVec2 m_BoxStart = ImVec2(0.0f, 0.0f);
    bool m_Scrubbing = false;
    float m_ScrubOffset = 0.0f;
    int m_SelectedEvent = -1;
    bool m_DraggingEvent = false;
    float m_MenuTime = 0.0f;
    int m_MenuRow = 0;
    int m_SpriteKey = -1;
    bool m_Focused = false;
    bool m_FocusPending = false;
    bool m_CreateForEntity = false;
    bool m_OpenCreatePopup = false;
    int m_DraggedHandle = 0;
    char m_aNewClipName[128] = {};
    std::vector<std::string> m_vMotions;
};

#endif // __EDITOR_EDITOR_ANIMATION_WINDOW_H__
