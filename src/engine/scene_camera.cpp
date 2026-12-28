#include "engine/scene_camera.h"

#include "component.h"
#include "entity.h"
#include "scene.h"

namespace quark
{
    bool CSceneCamera::IsActive(const CScene& scene, int entityIndex, int display)
    {
        if (entityIndex < 0 || entityIndex >= static_cast<int>(scene.m_vEntities.size()))
        {
            return false;
        }
        const CEntity& entity = scene.m_vEntities[static_cast<size_t>(entityIndex)];
        const CCameraComponent* pCamera = entity.GetCameraComponent();
        return pCamera && pCamera->m_Enabled && pCamera->m_TargetDisplay == display && entity.GetTransformComponent();
    }

    int CSceneCamera::FindActive(const CScene& scene, int display)
    {
        for (int i = 0; i < static_cast<int>(scene.m_vEntities.size()); ++i)
        {
            if (IsActive(scene, i, display))
            {
                return i;
            }
        }
        return -1;
    }

    int CSceneCamera::FindMain(const CScene& scene)
    {
        for (int display = 0; display < DISPLAY_COUNT; ++display)
        {
            const int cameraIndex = FindActive(scene, display);
            if (cameraIndex >= 0)
            {
                return cameraIndex;
            }
        }
        return -1;
    }
} // quark
