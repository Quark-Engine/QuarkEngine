#ifndef __EDITOR_EDITOR_ANIMATOR_PREVIEW_H__
#define __EDITOR_EDITOR_ANIMATOR_PREVIEW_H__

#include "editor/editor_animation_assets.h"
#include "engine/animation_clip.h"

#include <cstdint>
#include <string>
#include <vector>

class CEditor;

class CAnimatorPreview
{
public:
    void Update(CEditor& editor, float deltaTime);
    bool Start(CEditor& editor, int entityId);
    void Stop(CEditor& editor);
    void SetClip(CEditor& editor, const SAnimatorSource& source, const std::string& motion);
    void SetTime(float time);
    void SetPlaying(bool playing);
    void SetRecording(bool recording);
    bool IsActive() const
    {
        return m_EntityId >= 0;
    }
    int GetEntityId() const
    {
        return m_EntityId;
    }
    float GetTime() const
    {
        return m_Time;
    }
    bool IsPlaying() const
    {
        return m_Playing;
    }
    bool IsRecording() const
    {
        return m_Recording;
    }

private:
    struct SCapturedValue
    {
        int m_EntityId = -1;
        quark::EAnimationProperty m_Property = quark::EAnimationProperty::POSITION_X;
        float m_Value = 0.0f;
    };

    struct SCapturedSprite
    {
        int m_EntityId = -1;
        std::string m_Sprite;
        int m_Index = 0;
    };

    const quark::SAnimationClip* GetClip(CEditor& editor) const;
    void CaptureValue(CEditor& editor, int entityIndex, quark::EAnimationProperty property);
    void CaptureSprite(CEditor& editor, int entityIndex);
    const SCapturedSprite* FindSprite(int entityId) const;
    void Sample(CEditor& editor, const quark::SAnimationClip& clip);
    void Record(CEditor& editor, const quark::SAnimationClip& clip, int rootIndex);
    void Snapshot(CEditor& editor, int rootIndex);
    void RestoreAll(CEditor& editor);

    int m_EntityId = -1;
    SAnimatorSource m_Source;
    std::string m_Motion;
    float m_Time = 0.0f;
    bool m_Playing = false;
    bool m_Recording = false;
    float m_LastSampleTime = -1.0f;
    std::uint64_t m_LastGeneration = 0;
    std::vector<SCapturedValue> m_vCaptured;
    std::vector<SCapturedSprite> m_vCapturedSprites;
    int m_SkeletonEntityId = -1;
    int m_SnapshotEntityId = -1;
    std::vector<quark::EAnimationProperty> m_vSnapshotProperties;
    std::vector<float> m_vSnapshotValues;
    bool m_SnapshotHasSprite = false;
    std::string m_SnapshotSprite;
    int m_SnapshotSpriteIndex = 0;
};

#endif // __EDITOR_EDITOR_ANIMATOR_PREVIEW_H__
