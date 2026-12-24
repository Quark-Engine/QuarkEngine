#include "plugins/plugin.h"

#include <algorithm>
#include <cstdio>
#include <vector>

namespace
{
    constexpr int MAX_SIDE = 20;

    struct SExampleState
    {
        bool m_IsOpen = true;
        bool m_ShowPreview = true;
        bool m_IsCreating = false;
        int m_Asset = 0;
        int m_Columns = 3;
        int m_Rows = 3;
        float m_Spacing = 2.0f;
        float m_aOrigin[3] = { 0.0f, 0.0f, 0.0f };
    };

    SExampleState s_State;

    void GetCell(int column, int row, float aOutPosition[3])
    {
        aOutPosition[0] = s_State.m_aOrigin[0] + static_cast<float>(column) * s_State.m_Spacing;
        aOutPosition[1] = s_State.m_aOrigin[1];
        aOutPosition[2] = s_State.m_aOrigin[2] + static_cast<float>(row) * s_State.m_Spacing;
    }

    void CreateGrid(SPluginContext* pCtx, const char* pAssetName)
    {
        std::vector<int> vCreated;
        s_State.m_IsCreating = true;
        pCtx->pfnSceneBeginCommand(pCtx->m_pScene, "Create object grid");
        for (int row = 0; row < s_State.m_Rows; ++row)
        {
            for (int column = 0; column < s_State.m_Columns; ++column)
            {
                float aPosition[3];
                GetCell(column, row, aPosition);
                const int entityIndex = pCtx->pfnSceneSpawnEx(pCtx->m_pAssets, pCtx->m_pScene, pAssetName, aPosition[0],
                                                              aPosition[1], aPosition[2]);
                if (entityIndex >= 0)
                {
                    vCreated.push_back(entityIndex);
                }
            }
        }
        pCtx->pfnSceneEndCommand(pCtx->m_pScene);

        for (size_t i = 0; i < vCreated.size(); ++i)
        {
            pCtx->pfnSceneSetSelected(pCtx->m_pScene, vCreated[i], i > 0);
        }
        s_State.m_IsCreating = false;
    }

    void DrawSettings(SPluginContext* pCtx)
    {
        const int assetCount = pCtx->pfnAssetGetCount(pCtx->m_pAssets);
        if (assetCount <= 0)
        {
            pCtx->pfnUiTextDisabled("The project has no models.");
            return;
        }

        std::vector<const char*> vpNames;
        for (int i = 0; i < assetCount; ++i)
        {
            vpNames.push_back(pCtx->pfnAssetGetName(pCtx->m_pAssets, i));
        }
        s_State.m_Asset = std::clamp(s_State.m_Asset, 0, assetCount - 1);
        pCtx->pfnUiCombo("Model", vpNames.data(), assetCount, &s_State.m_Asset);
        pCtx->pfnUiSliderInt("Columns", &s_State.m_Columns, 1, MAX_SIDE);
        pCtx->pfnUiSliderInt("Rows", &s_State.m_Rows, 1, MAX_SIDE);
        pCtx->pfnUiSliderFloat("Spacing", &s_State.m_Spacing, 0.5f, 10.0f);
        pCtx->pfnUiInputFloat3("Origin", s_State.m_aOrigin);
        pCtx->pfnUiCheckbox("Show Preview", &s_State.m_ShowPreview);

        char aLabel[64];
        std::snprintf(aLabel, sizeof(aLabel), "Create %d objects###Create", s_State.m_Columns * s_State.m_Rows);
        if (pCtx->pfnUiButton(aLabel))
        {
            CreateGrid(pCtx, vpNames[static_cast<size_t>(s_State.m_Asset)]);
        }
    }

    void DrawMenu(SPluginContext* pCtx)
    {
        if (pCtx->pfnUiMenuItem("Object Grid"))
        {
            s_State.m_IsOpen = true;
        }
    }

    void OnEntitySelected(SPluginContext* pCtx, EPluginEvent, int entityIndex)
    {
        if (entityIndex >= 0 && !s_State.m_IsCreating)
        {
            pCtx->pfnEntityGetPosition(pCtx->m_pScene, entityIndex, &s_State.m_aOrigin[0], &s_State.m_aOrigin[1],
                                       &s_State.m_aOrigin[2]);
        }
    }

    void OnLoad(SPluginContext* pCtx)
    {
        pCtx->pfnRegisterUICallback(pCtx, UI_MENU_EDIT, DrawMenu);
        pCtx->pfnRegisterEventCallback(pCtx, PLUGIN_EVENT_ENTITY_SELECTED, OnEntitySelected);
    }

    void OnUnload()
    {
    }

    void OnUpdate(SPluginContext* pCtx)
    {
        if (!s_State.m_IsOpen || !s_State.m_ShowPreview)
        {
            return;
        }
        const unsigned int color = pCtx->pfnUiColorPackRgba(0.2f, 0.8f, 1.0f, 1.0f);
        for (int row = 0; row < s_State.m_Rows; ++row)
        {
            for (int column = 0; column < s_State.m_Columns; ++column)
            {
                float aPosition[3];
                GetCell(column, row, aPosition);
                pCtx->pfnSceneDrawWireBox(aPosition[0], aPosition[1], aPosition[2], 1.0f, 1.0f, 1.0f, color, 0.0f);
            }
        }
    }

    void OnDrawUI(SPluginContext* pCtx)
    {
        if (!s_State.m_IsOpen)
        {
            return;
        }
        if (pCtx->pfnUiBeginEx("Object Grid", &s_State.m_IsOpen, 0))
        {
            DrawSettings(pCtx);
        }
        pCtx->pfnUiEnd();
    }

    SPlugin s_Plugin{ "Object Grid", "1.0.0", OnLoad, OnUnload, OnUpdate, OnDrawUI };
} // anonymous

QUARK_PLUGIN(s_Plugin)
