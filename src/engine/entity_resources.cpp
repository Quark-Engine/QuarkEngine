#include "engine/entity_resources.h"

#include "engine/material_texture_restore.h"
#include "entity.h"

namespace quark
{
    void ReleaseEntityResources(CEntity& entity)
    {
        if (CMeshComponent* pMesh = entity.GetMeshComponent())
        {
            CMaterialComponent* pMaterial = entity.GetMaterialComponent();
            if (pMaterial)
            {
                RestoreOriginalMaterialTextures(*pMesh, *pMaterial);
            }
            pMesh->ReleaseOwnedResources();
            if (pMaterial)
            {
                pMaterial->m_Texture = { 0 };
            }
        }

        if (CCanvasComponent* pCanvas = entity.GetCanvasComponent())
        {
            pCanvas->ReleaseOwnedResources();
        }
        if (CImageComponent* pImage = entity.GetImageComponent())
        {
            pImage->ReleaseOwnedResources();
        }
        if (CPanelComponent* pPanel = entity.GetPanelComponent())
        {
            pPanel->ReleaseOwnedResources();
        }
    }
} // quark
