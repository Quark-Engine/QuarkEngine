#include "editor/editor_animator_preview.h"

#include "component.h"
#include "editor/editor.h"
#include "engine/animation_assets.h"
#include "engine/animation_bindings.h"
#include "engine/skeletal_animation.h"
#include "entity.h"
#include "scene.h"

#include <algorithm>
#include <cmath>

namespace
{
    constexpr float RECORD_EPSILON = 0.00001f;

    CSpriteRendererComponent* FindRenderer(CScene& scene, int entityIndex)
    {
        return entityIndex >= 0 && entityIndex < static_cast<int>(scene.m_vEntities.size())
            ? scene.m_vEntities[static_cast<size_t>(entityIndex)].Get<CSpriteRendererComponent>()
            : nullptr;
    }

    CMeshComponent* FindMesh(CScene& scene, int entityIndex)
    {
        return entityIndex >= 0 && entityIndex < static_cast<int>(scene.m_vEntities.size())
            ? scene.m_vEntities[static_cast<size_t>(entityIndex)].Get<CMeshComponent>()
            : nullptr;
    }

    int EntityId(const CScene& scene, int entityIndex)
    {
        return entityIndex >= 0 && entityIndex < static_cast<int>(scene.m_vEntities.size())
            ? scene.m_vEntities[static_cast<size_t>(entityIndex)].m_Id
            : -1;
    }
} // anonymous

void CAnimatorPreview::Update(CEditor& editor, float deltaTime)
{
    if (m_EntityId < 0)
    {
        return;
    }
    const int rootIndex = editor.m_Scene.FindEntityIndexById(m_EntityId);
    if (editor.m_IsPlaying || rootIndex < 0)
    {
        if (rootIndex < 0)
        {
            m_vCaptured.clear();
            m_vCapturedSprites.clear();
        }
        Stop(editor);
        return;
    }
    const quark::SAnimationClip* pClip = GetClip(editor);
    if (!pClip)
    {
        RestoreAll(editor);
        return;
    }
    const float length = std::max(quark::animation_clip::GetLength(*pClip), 0.0001f);
    if (m_Playing)
    {
        m_Time = std::fmod(m_Time + std::max(deltaTime, 0.0f), length);
    }
    m_Time = std::clamp(m_Time, 0.0f, quark::animation_clip::MAX_TIME);
    if (m_Recording)
    {
        Record(editor, *pClip, rootIndex);
        pClip = GetClip(editor);
        if (!pClip)
        {
            return;
        }
    }
    const std::uint64_t generation = quark::CAnimationAssets::Get().GetGeneration();
    if (m_Time != m_LastSampleTime || generation != m_LastGeneration || m_Recording)
    {
        Sample(editor, *pClip);
        m_LastSampleTime = m_Time;
        m_LastGeneration = generation;
        editor.RequestSceneRedraw();
    }
    Snapshot(editor, rootIndex);
}

bool CAnimatorPreview::Start(CEditor& editor, int entityId)
{
    if (m_EntityId == entityId)
    {
        return true;
    }
    Stop(editor);
    if (editor.m_IsPlaying || editor.m_Scene.FindEntityIndexById(entityId) < 0)
    {
        return false;
    }
    m_EntityId = entityId;
    m_LastSampleTime = -1.0f;
    m_SnapshotEntityId = -1;
    return true;
}

void CAnimatorPreview::Stop(CEditor& editor)
{
    RestoreAll(editor);
    m_EntityId = -1;
    m_Playing = false;
    m_Recording = false;
    m_SnapshotEntityId = -1;
}

void CAnimatorPreview::SetClip(CEditor& editor, const SAnimatorSource& source, const std::string& motion)
{
    if (m_Source == source && m_Motion == motion)
    {
        return;
    }
    RestoreAll(editor);
    m_Source = source;
    m_Motion = motion;
    m_LastSampleTime = -1.0f;
    m_SnapshotEntityId = -1;
}

void CAnimatorPreview::SetTime(float time)
{
    m_Time = std::isfinite(time) ? std::clamp(time, 0.0f, quark::animation_clip::MAX_TIME) : 0.0f;
}

void CAnimatorPreview::SetPlaying(bool playing)
{
    m_Playing = playing && m_EntityId >= 0;
}

void CAnimatorPreview::SetRecording(bool recording)
{
    m_Recording = recording && m_EntityId >= 0;
    m_SnapshotEntityId = -1;
}

const quark::SAnimationClip* CAnimatorPreview::GetClip(CEditor& editor) const
{
    const quark::SAnimatorController* pController = animation_editor::GetController(editor, m_Source);
    return pController && !m_Motion.empty() ? animation_editor::ResolveMotion(*pController, m_Motion) : nullptr;
}

void CAnimatorPreview::CaptureValue(CEditor& editor, int entityIndex, quark::EAnimationProperty property)
{
    const int entityId = EntityId(editor.m_Scene, entityIndex);
    const auto it = std::find_if(m_vCaptured.begin(), m_vCaptured.end(),
                                 [entityId, property](const SCapturedValue& value)
                                 {
                                     return value.m_EntityId == entityId && value.m_Property == property;
                                 });
    float value = 0.0f;
    if (entityId < 0 || it != m_vCaptured.end() ||
        !quark::animation_bindings::Read(editor.m_Scene, entityIndex, property, value))
    {
        return;
    }
    m_vCaptured.push_back({ entityId, property, value });
}

void CAnimatorPreview::CaptureSprite(CEditor& editor, int entityIndex)
{
    const int entityId = EntityId(editor.m_Scene, entityIndex);
    const CSpriteRendererComponent* pRenderer = FindRenderer(editor.m_Scene, entityIndex);
    if (!pRenderer || FindSprite(entityId))
    {
        return;
    }
    m_vCapturedSprites.push_back({ entityId, pRenderer->m_Sprite, pRenderer->m_SpriteIndex });
}

const CAnimatorPreview::SCapturedSprite* CAnimatorPreview::FindSprite(int entityId) const
{
    const auto it = std::find_if(m_vCapturedSprites.begin(), m_vCapturedSprites.end(),
                                 [entityId](const SCapturedSprite& sprite)
                                 {
                                     return sprite.m_EntityId == entityId;
                                 });
    return it != m_vCapturedSprites.end() ? &*it : nullptr;
}

void CAnimatorPreview::Sample(CEditor& editor, const quark::SAnimationClip& clip)
{
    const int rootIndex = editor.m_Scene.FindEntityIndexById(m_EntityId);
    for (const quark::SAnimationCurve& curve : clip.m_vCurves)
    {
        if (curve.m_vKeys.empty())
        {
            continue;
        }
        const int target = quark::animation_bindings::ResolvePath(editor.m_Scene, rootIndex, curve.m_Path);
        if (target < 0)
        {
            continue;
        }
        CaptureValue(editor, target, curve.m_Property);
        quark::animation_bindings::Write(editor.m_Scene, target, curve.m_Property,
                                         quark::animation_clip::Evaluate(curve, m_Time));
    }
    if (quark::skeletal_animation::IsSkeletonClip(clip))
    {
        const int skeletonIndex = quark::skeletal_animation::FindTarget(editor.m_Scene, rootIndex);
        if (CMeshComponent* pMesh = FindMesh(editor.m_Scene, skeletonIndex))
        {
            quark::skeletal_animation::ApplyClip(*pMesh, clip, m_Time);
            m_SkeletonEntityId = EntityId(editor.m_Scene, skeletonIndex);
        }
    }
    const quark::SSpriteKey* pKey = quark::animation_clip::EvaluateSprite(clip, m_Time);
    if (!pKey)
    {
        return;
    }
    const int target = quark::animation_bindings::ResolvePath(editor.m_Scene, rootIndex, clip.m_SpritePath);
    CSpriteRendererComponent* pRenderer = FindRenderer(editor.m_Scene, target);
    if (!pRenderer)
    {
        return;
    }
    CaptureSprite(editor, target);
    const SCapturedSprite* pOriginal = FindSprite(EntityId(editor.m_Scene, target));
    pRenderer->m_Sprite = !pKey->m_Sprite.empty() ? pKey->m_Sprite : (pOriginal ? pOriginal->m_Sprite : "");
    pRenderer->m_SpriteIndex = std::max(0, pKey->m_Index);
}

void CAnimatorPreview::Record(CEditor& editor, const quark::SAnimationClip& clip, int rootIndex)
{
    const int targetIndex = editor.m_Scene.FindEntityIndexById(m_SnapshotEntityId);
    std::string path;
    if (targetIndex < 0 || !quark::animation_bindings::MakePath(editor.m_Scene, rootIndex, targetIndex, path))
    {
        return;
    }
    quark::SAnimationClip edited = clip;
    const float time = quark::animation_clip::SnapTime(clip, m_Time);
    bool changed = false;
    for (size_t i = 0; i < m_vSnapshotProperties.size(); ++i)
    {
        const quark::EAnimationProperty property = m_vSnapshotProperties[i];
        float value = 0.0f;
        if (!quark::animation_bindings::Read(editor.m_Scene, targetIndex, property, value) ||
            std::fabs(value - m_vSnapshotValues[i]) <= RECORD_EPSILON)
        {
            continue;
        }
        quark::SAnimationCurve* pCurve = quark::animation_clip::FindCurve(edited, path, property);
        if (!pCurve)
        {
            if (edited.m_vCurves.size() >= static_cast<size_t>(quark::animation_clip::MAX_CURVES))
            {
                continue;
            }
            quark::SAnimationCurve curve;
            curve.m_Path = path;
            curve.m_Property = property;
            edited.m_vCurves.push_back(curve);
            pCurve = &edited.m_vCurves.back();
            if (time > 0.0f)
            {
                quark::animation_clip::SetKey(*pCurve, 0.0f, m_vSnapshotValues[i]);
            }
        }
        const auto captured =
            std::find_if(m_vCaptured.begin(), m_vCaptured.end(),
                         [this, property](const SCapturedValue& entry)
                         {
                             return entry.m_EntityId == m_SnapshotEntityId && entry.m_Property == property;
                         });
        if (captured == m_vCaptured.end())
        {
            m_vCaptured.push_back({ m_SnapshotEntityId, property, m_vSnapshotValues[i] });
        }
        quark::animation_clip::SetKey(*pCurve, time, value);
        quark::animation_clip::RecalculateTangents(*pCurve);
        changed = true;
    }
    const CSpriteRendererComponent* pRenderer = FindRenderer(editor.m_Scene, targetIndex);
    if (pRenderer && m_SnapshotHasSprite &&
        (pRenderer->m_Sprite != m_SnapshotSprite || pRenderer->m_SpriteIndex != m_SnapshotSpriteIndex) &&
        (edited.m_vSpriteKeys.empty() || edited.m_SpritePath == path))
    {
        if (!FindSprite(m_SnapshotEntityId))
        {
            m_vCapturedSprites.push_back({ m_SnapshotEntityId, m_SnapshotSprite, m_SnapshotSpriteIndex });
        }
        const SCapturedSprite* pOriginal = FindSprite(m_SnapshotEntityId);
        edited.m_SpritePath = path;
        const std::string sheet = pOriginal && pRenderer->m_Sprite == pOriginal->m_Sprite ? "" : pRenderer->m_Sprite;
        quark::animation_clip::SetSpriteKey(edited, time, sheet, pRenderer->m_SpriteIndex);
        changed = true;
    }
    if (changed)
    {
        animation_editor::EditMotion(editor, m_Source, m_Motion, edited);
    }
}

void CAnimatorPreview::Snapshot(CEditor& editor, int rootIndex)
{
    int targetIndex = rootIndex;
    std::string path;
    const int selected = editor.m_Scene.m_Selected;
    if (selected >= 0 && quark::animation_bindings::MakePath(editor.m_Scene, rootIndex, selected, path))
    {
        targetIndex = selected;
    }
    m_SnapshotEntityId = EntityId(editor.m_Scene, targetIndex);
    m_vSnapshotProperties = quark::animation_bindings::ListProperties(editor.m_Scene, targetIndex);
    m_vSnapshotValues.assign(m_vSnapshotProperties.size(), 0.0f);
    for (size_t i = 0; i < m_vSnapshotProperties.size(); ++i)
    {
        quark::animation_bindings::Read(editor.m_Scene, targetIndex, m_vSnapshotProperties[i], m_vSnapshotValues[i]);
    }
    const CSpriteRendererComponent* pRenderer = FindRenderer(editor.m_Scene, targetIndex);
    m_SnapshotHasSprite = pRenderer != nullptr;
    m_SnapshotSprite = pRenderer ? pRenderer->m_Sprite : "";
    m_SnapshotSpriteIndex = pRenderer ? pRenderer->m_SpriteIndex : 0;
}

void CAnimatorPreview::RestoreAll(CEditor& editor)
{
    CMeshComponent* pMesh = m_SkeletonEntityId >= 0
        ? FindMesh(editor.m_Scene, editor.m_Scene.FindEntityIndexById(m_SkeletonEntityId))
        : nullptr;
    const bool restored = !m_vCaptured.empty() || !m_vCapturedSprites.empty() || pMesh;
    if (pMesh)
    {
        quark::skeletal_animation::ResetPose(*pMesh);
    }
    m_SkeletonEntityId = -1;
    for (const SCapturedValue& value : m_vCaptured)
    {
        quark::animation_bindings::Write(editor.m_Scene, editor.m_Scene.FindEntityIndexById(value.m_EntityId),
                                         value.m_Property, value.m_Value);
    }
    for (const SCapturedSprite& sprite : m_vCapturedSprites)
    {
        if (CSpriteRendererComponent* pRenderer =
                FindRenderer(editor.m_Scene, editor.m_Scene.FindEntityIndexById(sprite.m_EntityId)))
        {
            pRenderer->m_Sprite = sprite.m_Sprite;
            pRenderer->m_SpriteIndex = sprite.m_Index;
        }
    }
    m_vCaptured.clear();
    m_vCapturedSprites.clear();
    m_LastSampleTime = -1.0f;
    if (restored)
    {
        editor.RequestSceneRedraw();
    }
}
