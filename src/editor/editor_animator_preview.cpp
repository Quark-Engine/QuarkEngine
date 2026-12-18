#include "editor/editor_animator_preview.h"

#include "component.h"
#include "editor/editor.h"
#include "engine/animator.h"
#include "entity.h"
#include "scene.h"

void CAnimatorPreview::Update(CEditor& editor, float deltaTime)
{
    if (m_EntityId < 0)
    {
        return;
    }
    int entityIndex = -1;
    CAnimatorComponent* pAnimator = FindAnimator(editor, entityIndex);
    if (editor.m_IsPlaying || !pAnimator || !pAnimator->m_Previewing || !editor.m_Scene.IsSelected(entityIndex))
    {
        Stop(editor);
        return;
    }
    pAnimator->Update(deltaTime);
    editor.RequestSceneRedraw();
}

void CAnimatorPreview::Start(CEditor& editor, int entityIndex, int clip)
{
    Stop(editor);
    if (entityIndex < 0 || entityIndex >= static_cast<int>(editor.m_Scene.m_vEntities.size()))
    {
        return;
    }
    CEntity& entity = editor.m_Scene.m_vEntities[static_cast<size_t>(entityIndex)];
    CAnimatorComponent* pAnimator = entity.Get<CAnimatorComponent>();
    if (!pAnimator)
    {
        return;
    }
    pAnimator->m_Runtime = {};
    if (!quark::animator::Play(pAnimator->m_Controller, pAnimator->m_Runtime, clip))
    {
        return;
    }
    pAnimator->m_Previewing = true;
    m_EntityId = entity.m_Id;
    editor.RequestSceneRedraw();
}

void CAnimatorPreview::Stop(CEditor& editor)
{
    int entityIndex = -1;
    if (CAnimatorComponent* pAnimator = FindAnimator(editor, entityIndex))
    {
        pAnimator->m_Previewing = false;
        pAnimator->m_Runtime = {};
        editor.RequestSceneRedraw();
    }
    m_EntityId = -1;
}

CAnimatorComponent* CAnimatorPreview::FindAnimator(CEditor& editor, int& entityIndex) const
{
    entityIndex = m_EntityId >= 0 ? editor.m_Scene.FindEntityIndexById(m_EntityId) : -1;
    return entityIndex >= 0 ? editor.m_Scene.m_vEntities[static_cast<size_t>(entityIndex)].Get<CAnimatorComponent>()
                            : nullptr;
}
