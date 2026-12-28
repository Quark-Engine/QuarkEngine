#include "engine/canvas_system.h"

#include "component.h"
#include "editor/editor_state.h"
#include "engine/asset_paths.h"
#include "engine/bitmap_font.h"
#include "engine/canvas_builtin_sprites.h"
#include "engine/canvas_controls.h"
#include "engine/canvas_geometry.h"
#include "engine/canvas_hierarchy.h"
#include "engine/canvas_selectable.h"
#include "engine/transform.h"
#include "engine/ui_layout.h"
#include "entity.h"
#include "QuarkCore/QuarkCore.hpp"
#include "scene.h"

#include <algorithm>
#include <string>
#include <vector>

namespace quark::ui
{
    SUiViewport::SUiViewport(const CViewportState& viewport)
        : m_WindowPos{ viewport.m_WindowPos.x, viewport.m_WindowPos.y },
          m_WindowSize{ viewport.GetRenderSize().x, viewport.GetRenderSize().y }
    {
        if (viewport.m_WindowSize.x > 0.0f && viewport.m_WindowSize.y > 0.0f)
        {
            m_PointerScale = { m_WindowSize.x / viewport.m_WindowSize.x, m_WindowSize.y / viewport.m_WindowSize.y };
        }
    }

    CCanvasSystem& CCanvasSystem::Get()
    {
        static CCanvasSystem s_Instance;
        return s_Instance;
    }

    bool CCanvasSystem::HasActiveUi(const CScene& scene)
    {
        return std::any_of(scene.m_vEntities.begin(), scene.m_vEntities.end(),
                           [](const CEntity& entity)
                           {
                               const CCanvasComponent* pCanvas = entity.GetCanvasComponent();
                               const CButtonComponent* pButton = entity.GetButtonComponent();
                               return (pCanvas && pCanvas->m_Enabled) || (pButton && pButton->m_Enabled);
                           });
    }

    int CCanvasSystem::GetCanvasDisplay(const CScene& scene, const CCanvasComponent& canvas)
    {
        if (canvas.m_RenderMode == ECanvasRenderMode::SCREEN_SPACE_CAMERA)
        {
            const int cameraIndex = scene.FindEntityIndexById(canvas.m_RenderCameraEntityId);
            if (cameraIndex >= 0)
            {
                const CCameraComponent* pCamera =
                    scene.m_vEntities[static_cast<size_t>(cameraIndex)].GetCameraComponent();
                if (pCamera)
                {
                    return pCamera->m_TargetDisplay;
                }
            }
        }
        return canvas.m_TargetDisplay;
    }

    bool CCanvasSystem::HasCanvasOnDisplay(const CScene& scene, int display)
    {
        return std::any_of(scene.m_vEntities.begin(), scene.m_vEntities.end(),
                           [&scene, display](const CEntity& entity)
                           {
                               const CCanvasComponent* pCanvas = entity.GetCanvasComponent();
                               return pCanvas && pCanvas->m_Enabled &&
                                   pCanvas->m_RenderMode != ECanvasRenderMode::WORLD_SPACE &&
                                   GetCanvasDisplay(scene, *pCanvas) == display;
                           });
    }

    void CCanvasSystem::Initialize()
    {
        m_Initialized = true;
    }

    void CCanvasSystem::Shutdown()
    {
        m_HoveredEntityIndex = -1;
        m_PressedEntityIndex = -1;
        m_SelectedEntityIndex = -1;
        m_Navigation.Reset();
        m_DropdownList = {};
        m_InputPressTime = -1.0;
        m_LocalizationRevision = 0;
        m_ActiveCanvasIndex = -1;
        m_PointerDownPosition = { 0.0f, 0.0f };
        m_DragStarted = false;
        m_Initialized = false;
        UnloadSharedSprites();
    }

    Mat4 CCanvasSystem::GetCanvasWorldMatrix(const CScene& scene, int canvasEntityIndex)
    {
        if (canvasEntityIndex < 0 || canvasEntityIndex >= static_cast<int>(scene.m_vEntities.size()))
        {
            return Mat4::identity();
        }
        return quark::ComposeWorld(scene, canvasEntityIndex);
    }

    int CCanvasSystem::FindCanvasForEntity(const CScene& scene, int entityIndex) const
    {
        if (entityIndex < 0 || entityIndex >= static_cast<int>(scene.m_vEntities.size()))
        {
            return -1;
        }

        if (scene.m_vEntities[entityIndex].GetCanvasComponent())
        {
            return entityIndex;
        }

        int current = scene.m_vEntities[entityIndex].m_ParentId;
        int depth = 0;
        while (current >= 0 && depth < 64)
        {
            int parentIdx = -1;
            if (current < static_cast<int>(scene.m_vEntities.size()))
            {
                parentIdx = current;
            }
            else
            {
                parentIdx = FindEntityIndexById(scene, current);
            }

            if (parentIdx < 0 || parentIdx >= static_cast<int>(scene.m_vEntities.size()))
            {
                break;
            }

            if (scene.m_vEntities[parentIdx].GetCanvasComponent())
            {
                return parentIdx;
            }

            current = scene.m_vEntities[parentIdx].m_ParentId;
            depth++;
        }

        return -1;
    }

    Rectangle CCanvasSystem::ComputeElementCanvasRect(const CScene& scene, int entityIndex,
                                                      const Vec2& canvasSize) const
    {
        if (entityIndex < 0 || entityIndex >= static_cast<int>(scene.m_vEntities.size()))
        {
            return { 0.0f, 0.0f, canvasSize.x, canvasSize.y };
        }

        const CEntity& entity = scene.m_vEntities[entityIndex];
        const CUiRectTransformComponent* pRectTransform = entity.GetRectTransformComponent();

        Vec2 parentSize = canvasSize;
        Vec2 parentOffset = { 0.0f, 0.0f };

        if (entity.m_ParentId >= 0)
        {
            int parentIndex = -1;
            if (entity.m_ParentId < static_cast<int>(scene.m_vEntities.size()))
            {
                parentIndex = entity.m_ParentId;
            }
            else
            {
                parentIndex = FindEntityIndexById(scene, entity.m_ParentId);
            }

            if (parentIndex >= 0 && parentIndex < static_cast<int>(scene.m_vEntities.size()))
            {
                const CEntity& parentEntity = scene.m_vEntities[parentIndex];
                if (!parentEntity.GetCanvasComponent())
                {
                    const Rectangle parentRect = ComputeElementCanvasRect(scene, parentIndex, canvasSize);
                    parentSize = { parentRect.width, parentRect.height };
                    parentOffset = { parentRect.x, parentRect.y };
                    if (const CScrollViewComponent* pScroll = parentEntity.GetScrollViewComponent();
                        pScroll && pScroll->m_Enabled)
                    {
                        parentOffset.x -= pScroll->m_ScrollOffset.x;
                        parentOffset.y += pScroll->m_ScrollOffset.y;
                    }
                }
            }
        }

        if (pRectTransform)
        {
            Rectangle rect = pRectTransform->CalculateLocalRect(parentSize);
            rect.x += parentOffset.x;
            rect.y += parentOffset.y;
            return rect;
        }

        return { parentOffset.x, parentOffset.y, parentSize.x, parentSize.y };
    }

    void CCanvasSystem::ApplyLayoutGroups(CScene& scene, const Vec2& viewportSize)
    {
        for (int entityIndex = 0; entityIndex < static_cast<int>(scene.m_vEntities.size()); ++entityIndex)
        {
            const CCanvasComponent* pCanvas = scene.m_vEntities[entityIndex].GetCanvasComponent();
            if (!pCanvas || !pCanvas->m_Enabled)
            {
                continue;
            }
            const bool worldSpace = pCanvas->m_RenderMode == ECanvasRenderMode::WORLD_SPACE;
            ApplyCanvasLayoutGroups(scene, entityIndex, ResolveCanvasSize(scene, entityIndex, viewportSize),
                                    worldSpace ? 1.0f
                                               : ComputeScreenSpaceCanvasScale(scene, entityIndex, viewportSize));
        }
    }

    void CCanvasSystem::ApplyCanvasLayoutGroups(CScene& scene, int canvasEntityIndex, const Vec2& canvasSize,
                                                float scale)
    {
        if (canvasEntityIndex < 0 || canvasEntityIndex >= static_cast<int>(scene.m_vEntities.size()))
        {
            return;
        }
        if (CCanvasComponent* pCanvas = scene.m_vEntities[canvasEntityIndex].GetCanvasComponent())
        {
            pCanvas->m_LayoutScale = scale;
        }
        UpdateDrivenRects(scene, canvasEntityIndex);
        ApplyCanvasLayout(scene, canvasEntityIndex, canvasSize);
    }

    void CCanvasSystem::UpdateDrivenRects(CScene& scene, int canvasEntityIndex)
    {
        std::vector<int> vElementIndices;
        CollectCanvasElementsRecursive(scene, canvasEntityIndex, vElementIndices);
        for (int elementIndex : vElementIndices)
        {
            UpdateDrivenGraphics(scene, elementIndex);
            const CSliderComponent* pSlider = scene.m_vEntities[elementIndex].GetSliderComponent();
            if (!pSlider || !pSlider->m_Enabled)
            {
                continue;
            }
            const int axis = SliderAxis(pSlider->m_Direction);
            const bool reverse = IsSliderReversed(pSlider->m_Direction);
            const float normalized = pSlider->GetNormalizedValue();

            const int fillIndex = FindEntityIndexById(scene, pSlider->m_FillRectId);
            if (fillIndex >= 0 && fillIndex != elementIndex)
            {
                CEntity& fillEntity = scene.m_vEntities[fillIndex];
                if (CUiRectTransformComponent* pFillRect = fillEntity.GetRectTransformComponent())
                {
                    Vec2 anchorMin = { 0.0f, 0.0f };
                    Vec2 anchorMax = { 1.0f, 1.0f };
                    CImageComponent* pFillImage = fillEntity.GetImageComponent();
                    if (pFillImage && pFillImage->m_ImageType == EUiImageType::FILLED)
                    {
                        pFillImage->m_FillAmount = normalized;
                    }
                    else if (reverse)
                    {
                        SetAxisValue(anchorMin, axis, 1.0f - normalized);
                    }
                    else
                    {
                        SetAxisValue(anchorMax, axis, normalized);
                    }
                    pFillRect->m_AnchorMin = anchorMin;
                    pFillRect->m_AnchorMax = anchorMax;
                }
            }

            const int handleIndex = FindEntityIndexById(scene, pSlider->m_HandleRectId);
            if (handleIndex >= 0 && handleIndex != elementIndex)
            {
                if (CUiRectTransformComponent* pHandleRect = scene.m_vEntities[handleIndex].GetRectTransformComponent())
                {
                    Vec2 anchorMin = { 0.0f, 0.0f };
                    Vec2 anchorMax = { 1.0f, 1.0f };
                    const float position = reverse ? 1.0f - normalized : normalized;
                    SetAxisValue(anchorMin, axis, position);
                    SetAxisValue(anchorMax, axis, position);
                    pHandleRect->m_AnchorMin = anchorMin;
                    pHandleRect->m_AnchorMax = anchorMax;
                }
            }
        }
    }

    void CCanvasSystem::UpdateSelectableVisuals(CScene& scene, int canvasEntityIndex, double now)
    {
        std::vector<int> vElementIndices;
        CollectCanvasElementsRecursive(scene, canvasEntityIndex, vElementIndices);
        for (int elementIndex : vElementIndices)
        {
            CEntity& entity = scene.m_vEntities[elementIndex];
            bool selectableEnabled = false;
            if (SUiSelectable* pSelectable = FindAnySelectable(entity, selectableEnabled))
            {
                if (!selectableEnabled)
                {
                    ClearSelectableTransition(scene, *pSelectable, now);
                }
                else
                {
                    pSelectable->m_HasSelection = elementIndex == m_SelectedEntityIndex;
                    EUiSelectionState state = EUiSelectionState::NORMAL;
                    if (!pSelectable->m_Interactable || !ResolveCanvasGroup(scene, elementIndex).m_Interactable)
                    {
                        state = EUiSelectionState::DISABLED;
                    }
                    else if (pSelectable->m_IsPointerDown)
                    {
                        state = EUiSelectionState::PRESSED;
                    }
                    else if (pSelectable->m_HasSelection)
                    {
                        state = EUiSelectionState::SELECTED;
                    }
                    else if (pSelectable->m_IsPointerInside)
                    {
                        state = EUiSelectionState::HIGHLIGHTED;
                    }
                    const bool stateChanged = !pSelectable->m_StateApplied || pSelectable->m_AppliedState != state;
                    ApplySelectableTransition(scene, *pSelectable, state, now);
                    if (stateChanged && pSelectable->m_Transition == EUiTransition::ANIMATION)
                    {
                        SendAnimationTrigger(entity, SelectionStateTrigger(pSelectable->m_AnimationTriggers, state));
                    }
                }
            }

            CToggleComponent* pToggle = scene.m_vEntities[elementIndex].GetToggleComponent();
            if (!pToggle)
            {
                continue;
            }
            const int graphicIndex = FindEntityIndexById(scene, pToggle->m_GraphicId);
            SUiGraphicRuntime* pRuntime =
                graphicIndex >= 0 ? FindGraphicRuntime(scene.m_vEntities[graphicIndex]) : nullptr;
            if (!pRuntime)
            {
                continue;
            }
            const unsigned char targetAlpha = pToggle->m_IsOn ? 255 : 0;
            if (pRuntime->m_AlphaTween.m_To.a != targetAlpha)
            {
                const float duration =
                    pToggle->m_GraphicStateApplied && pToggle->m_ToggleTransition == EUiToggleTransition::FADE ? 0.1f
                                                                                                               : 0.0f;
                pRuntime->m_AlphaTween.Start(Color{ 255, 255, 255, targetAlpha }, duration, now);
            }
            pToggle->m_GraphicStateApplied = true;
        }
    }

    Mat4 CCanvasSystem::ComputeElementCanvasTransform(const CScene& scene, int entityIndex,
                                                      const Vec2& canvasSize) const
    {
        return ComputeElementCanvasTransformRecursive(scene, entityIndex, canvasSize, 0);
    }

    Mat4 CCanvasSystem::ComputeElementCanvasTransformRecursive(const CScene& scene, int entityIndex,
                                                               const Vec2& canvasSize, int depth) const
    {
        if (entityIndex < 0 || entityIndex >= static_cast<int>(scene.m_vEntities.size()) || depth >= 64)
        {
            return Mat4::identity();
        }

        const CEntity& entity = scene.m_vEntities[entityIndex];
        const CUiRectTransformComponent* pRectTransform = entity.GetRectTransformComponent();
        Vec2 parentSize = canvasSize;
        Mat4 parentTransform = Mat4::identity();

        if (entity.m_ParentId >= 0)
        {
            int parentIndex = entity.m_ParentId < static_cast<int>(scene.m_vEntities.size())
                ? entity.m_ParentId
                : FindEntityIndexById(scene, entity.m_ParentId);
            if (parentIndex >= 0 && parentIndex < static_cast<int>(scene.m_vEntities.size()) &&
                !scene.m_vEntities[parentIndex].GetCanvasComponent())
            {
                const Rectangle parentRect = ComputeElementCanvasRect(scene, parentIndex, canvasSize);
                parentSize = { parentRect.width, parentRect.height };
                parentTransform = ComputeElementCanvasTransformRecursive(scene, parentIndex, canvasSize, depth + 1);
                if (const CScrollViewComponent* pScroll = scene.m_vEntities[parentIndex].GetScrollViewComponent();
                    pScroll && pScroll->m_Enabled)
                {
                    parentTransform = parentTransform *
                        Mat4::translation(-pScroll->m_ScrollOffset.x, pScroll->m_ScrollOffset.y, 0.0f);
                }
            }
        }

        const Rectangle localRect = pRectTransform ? pRectTransform->CalculateLocalRect(parentSize)
                                                   : Rectangle{ 0.0f, 0.0f, parentSize.x, parentSize.y };
        const Vec2 pivot = pRectTransform
            ? Vec2{ localRect.width * pRectTransform->m_Pivot.x, localRect.height * pRectTransform->m_Pivot.y }
            : Vec2{ 0.0f, 0.0f };
        Mat4 rotation = Mat4::identity();
        if (pRectTransform &&
            (pRectTransform->m_RotationX != 0.0f || pRectTransform->m_RotationY != 0.0f ||
             pRectTransform->m_Rotation2D != 0.0f))
        {
            rotation = Mat4::rotationY(pRectTransform->m_RotationY * DEG2RAD) *
                Mat4::rotationX(pRectTransform->m_RotationX * DEG2RAD) *
                Mat4::rotationZ(pRectTransform->m_Rotation2D * DEG2RAD);
        }
        const Vec2 scale = pRectTransform ? pRectTransform->m_Scale2D : Vec2{ 1.0f, 1.0f };
        const float scaleZ = pRectTransform ? pRectTransform->m_ScaleZ : 1.0f;
        const float positionZ = pRectTransform ? pRectTransform->m_PositionZ : 0.0f;

        return parentTransform * Mat4::translation(localRect.x, localRect.y, positionZ) *
            Mat4::translation(pivot.x, pivot.y, 0.0f) * rotation * Mat4::scale(scale.x, scale.y, scaleZ) *
            Mat4::translation(-pivot.x, -pivot.y, 0.0f);
    }

    float CCanvasSystem::ComputeScreenSpaceCanvasScale(const CScene& scene, int canvasEntityIndex,
                                                       const Vec2& viewportSize) const
    {
        if (canvasEntityIndex < 0 || canvasEntityIndex >= static_cast<int>(scene.m_vEntities.size()))
        {
            return 1.0f;
        }
        const CCanvasScalerComponent* pScaler = scene.m_vEntities[canvasEntityIndex].Get<CCanvasScalerComponent>();
        if (!pScaler || !pScaler->m_Enabled)
        {
            return 1.0f;
        }
        return std::max(0.001f, pScaler->ComputeScale(viewportSize));
    }

    Vec2 CCanvasSystem::ResolveCanvasSize(const CScene& scene, int canvasEntityIndex, const Vec2& viewportSize) const
    {
        if (canvasEntityIndex < 0 || canvasEntityIndex >= static_cast<int>(scene.m_vEntities.size()))
        {
            return { 800.0f, 600.0f };
        }
        const CCanvasComponent* pCanvas = scene.m_vEntities[canvasEntityIndex].GetCanvasComponent();
        if (!pCanvas)
        {
            return { 800.0f, 600.0f };
        }
        if (pCanvas->m_RenderMode == ECanvasRenderMode::WORLD_SPACE || viewportSize.x <= 0.0f || viewportSize.y <= 0.0f)
        {
            return { pCanvas->m_Width, pCanvas->m_Height };
        }
        const float scale = ComputeScreenSpaceCanvasScale(scene, canvasEntityIndex, viewportSize);
        return { viewportSize.x / scale, viewportSize.y / scale };
    }

    void CCanvasSystem::CollectCanvasElementsRecursive(const CScene& scene, int parentIndex,
                                                       std::vector<int>& vOutIndices) const
    {
        const std::vector<int>& vChildren = scene.GetChildrenIndices(parentIndex);
        for (int childIndex : vChildren)
        {
            if (FindTemplateIndex(scene, childIndex) >= 0)
            {
                continue;
            }
            vOutIndices.push_back(childIndex);
            CollectCanvasElementsRecursive(scene, childIndex, vOutIndices);
        }
    }

    SCanvasGroupState CCanvasSystem::ResolveCanvasGroup(const CScene& scene, int entityIndex) const
    {
        SCanvasGroupState state;
        int current = entityIndex;
        int depth = 0;
        while (current >= 0 && current < static_cast<int>(scene.m_vEntities.size()) && depth++ < 64)
        {
            const CEntity& entity = scene.m_vEntities[current];
            const CCanvasGroupComponent* pGroup = entity.GetCanvasGroupComponent();
            if (pGroup && pGroup->m_Enabled)
            {
                state.m_Alpha *= std::clamp(pGroup->m_Alpha, 0.0f, 1.0f);
                state.m_Interactable = state.m_Interactable && pGroup->m_Interactable;
                state.m_BlocksRaycasts = state.m_BlocksRaycasts && pGroup->m_BlocksRaycasts;
                if (pGroup->m_IgnoreParentGroups)
                {
                    break;
                }
            }
            if (entity.GetCanvasComponent())
            {
                break;
            }
            const int parentId = entity.m_ParentId;
            current = parentId >= 0 && parentId < static_cast<int>(scene.m_vEntities.size())
                ? parentId
                : FindEntityIndexById(scene, parentId);
        }
        return state;
    }

    bool CCanvasSystem::IsPointInsideClipHierarchy(const CScene& scene, int entityIndex, int canvasEntityIndex,
                                                   const Vec2& canvasSize, const Vec2& canvasPoint) const
    {
        if (entityIndex < 0 || entityIndex >= static_cast<int>(scene.m_vEntities.size()))
        {
            return false;
        }

        const int parentId = scene.m_vEntities[entityIndex].m_ParentId;
        int ancestorIndex = parentId >= 0 && parentId < static_cast<int>(scene.m_vEntities.size())
            ? parentId
            : FindEntityIndexById(scene, parentId);
        int depth = 0;
        while (ancestorIndex >= 0 && ancestorIndex < static_cast<int>(scene.m_vEntities.size()) && depth++ < 64)
        {
            const CEntity& ancestor = scene.m_vEntities[ancestorIndex];
            const CMaskComponent* pAncestorMask = ancestor.Get<CMaskComponent>();
            const CScrollViewComponent* pAncestorScroll = ancestor.GetScrollViewComponent();
            const CRectMask2DComponent* pAncestorRectMask = GetActiveRectMask(ancestor);
            if ((pAncestorMask && pAncestorMask->m_Enabled) || (pAncestorScroll && pAncestorScroll->m_Enabled) ||
                pAncestorRectMask)
            {
                const Rectangle rect =
                    ApplyRectMaskPadding(pAncestorRectMask, ComputeElementCanvasRect(scene, ancestorIndex, canvasSize));
                const Mat4 transform = ComputeElementCanvasTransform(scene, ancestorIndex, canvasSize);
                const Rectangle clipBounds = TransformCanvasRectToCanvasBounds(transform, rect, canvasSize.y);
                if (canvasPoint.x < clipBounds.x || canvasPoint.x > clipBounds.x + clipBounds.width ||
                    canvasPoint.y < clipBounds.y || canvasPoint.y > clipBounds.y + clipBounds.height)
                {
                    return false;
                }
            }

            if (ancestorIndex == canvasEntityIndex)
            {
                break;
            }

            const int parentId = ancestor.m_ParentId;
            ancestorIndex = parentId >= 0 && parentId < static_cast<int>(scene.m_vEntities.size())
                ? parentId
                : FindEntityIndexById(scene, parentId);
        }

        return true;
    }

    const Texture2D* CCanvasSystem::AcquireSharedSprite(const std::string& spritePath, bool highResolution)
    {
        if (spritePath.empty())
        {
            return nullptr;
        }
        const RendererType currentBackend = GetCurrentBackend();
        if (m_SharedSpriteBackend != currentBackend)
        {
            UnloadSharedSprites();
            m_SharedSpriteBackend = currentBackend;
        }
        const bool builtin = IsBuiltinSpriteName(spritePath);
        const bool useHighResolution = builtin && highResolution && HasHighResolutionBuiltinSprite(spritePath);
        const std::string cacheKey = useHighResolution ? spritePath + "@high" : spritePath;
        auto it = m_SharedSprites.find(cacheKey);
        if (it == m_SharedSprites.end())
        {
            Texture2D texture = {};
            if (builtin)
            {
                texture = CreateBuiltinSpriteTexture(spritePath, useHighResolution);
            }
            else
            {
                texture = LoadTexture(spritePath.c_str());
                if (texture.id == 0)
                {
                    TraceLog(LogLevel::Error, "UI",
                             TextFormat("[Canvas UI] Failed to load sprite texture: %s", spritePath.c_str()));
                }
            }
            it = m_SharedSprites.emplace(cacheKey, texture).first;
        }
        return it->second.id != 0 ? &it->second : nullptr;
    }

    void CCanvasSystem::UnloadSharedSprites()
    {
        for (auto& [spritePath, texture] : m_SharedSprites)
        {
            if (texture.id != 0)
            {
                UnloadTexture(texture);
            }
        }
        m_SharedSprites.clear();
        for (auto& [fontPath, font] : m_BitmapFonts)
        {
            font.Unload();
        }
        m_BitmapFonts.clear();
    }

    std::string CCanvasSystem::ResolveAssetPath(const std::string& path)
    {
        return IsBuiltinSpriteName(path) ? path : quark::CAssetPaths::Get().Resolve(path);
    }

    const quark::CBitmapFont* CCanvasSystem::AcquireBitmapFont(const std::string& fontPath)
    {
        if (!quark::CBitmapFont::IsBitmapFontPath(fontPath))
        {
            return nullptr;
        }
        const std::string resolvedPath = ResolveAssetPath(fontPath);
        auto it = m_BitmapFonts.find(resolvedPath);
        if (it == m_BitmapFonts.end())
        {
            it = m_BitmapFonts.emplace(resolvedPath, quark::CBitmapFont{}).first;
            it->second.Load(resolvedPath);
        }
        return it->second.IsLoaded() ? &it->second : nullptr;
    }

    bool CCanvasSystem::IsHiddenElement(const CScene& scene, int entityIndex, int previewIndex) const
    {
        const int templateIndex = FindTemplateIndex(scene, entityIndex);
        return templateIndex >= 0 && !IsWithin(scene, previewIndex, templateIndex);
    }

    bool CCanvasSystem::HasCanvasChildren(const CScene& scene, int canvasEntityIndex) const
    {
        return !scene.GetChildrenIndices(canvasEntityIndex).empty();
    }

    std::vector<int> CCanvasSystem::CollectScreenSpaceCanvases(CScene& scene, EUiCanvasViewport viewportKind)
    {
        std::vector<int> vCanvasIndices;
        for (int entityIndex = 0; entityIndex < static_cast<int>(scene.m_vEntities.size()); ++entityIndex)
        {
            CCanvasComponent* pCanvas = scene.m_vEntities[entityIndex].GetCanvasComponent();
            if (!pCanvas || !pCanvas->m_Enabled || pCanvas->m_RenderMode == ECanvasRenderMode::WORLD_SPACE)
            {
                continue;
            }
            if (!HasCanvasChildren(scene, entityIndex))
            {
                pCanvas->ReleaseOwnedResources();
                continue;
            }
            if (viewportKind != EUiCanvasViewport::EDITOR_SCENE && GetCanvasDisplay(scene, *pCanvas) != m_ActiveDisplay)
            {
                continue;
            }

            vCanvasIndices.push_back(entityIndex);
        }

        std::stable_sort(vCanvasIndices.begin(), vCanvasIndices.end(),
                         [&scene](int firstIndex, int secondIndex)
                         {
                             return scene.m_vEntities[firstIndex].GetCanvasComponent()->m_SortingOrder <
                                 scene.m_vEntities[secondIndex].GetCanvasComponent()->m_SortingOrder;
                         });

        return vCanvasIndices;
    }

    SScreenCanvasLayout CCanvasSystem::LayoutScreenSpaceCanvas(CScene& scene, int entityIndex,
                                                               const SUiViewport& viewport,
                                                               EUiCanvasViewport viewportKind)
    {
        CEntity& entity = scene.m_vEntities[entityIndex];
        const float screenW = viewport.m_WindowSize.x > 0.0f ? viewport.m_WindowSize.x : 1920.0f;
        const float screenH = viewport.m_WindowSize.y > 0.0f ? viewport.m_WindowSize.y : 1080.0f;
        const float scale = ComputeScreenSpaceCanvasScale(scene, entityIndex, { screenW, screenH });
        const float canvasWidth = screenW / scale;
        const float canvasHeight = screenH / scale;
        if (viewportKind != EUiCanvasViewport::EDITOR_SCENE)
        {
            if (CUiRectTransformComponent* pCanvasRect = entity.GetRectTransformComponent())
            {
                pCanvasRect->m_Size = { canvasWidth, canvasHeight };
                pCanvasRect->m_PositionZ = 0.0f;
                pCanvasRect->m_RotationX = 0.0f;
                pCanvasRect->m_RotationY = 0.0f;
                pCanvasRect->m_Rotation2D = 0.0f;
                pCanvasRect->m_Scale2D = { scale, scale };
            }
        }

        return { screenW, screenH, scale, canvasWidth, canvasHeight };
    }

    Vec2 CCanvasSystem::ScreenToCanvas(const CCanvasComponent& canvas, const Mat4& canvasWorldMatrix,
                                       const Camera3D& camera, const SUiViewport& viewport, const Vec2& screenPoint)
    {
        const Ray ray = ScreenToWorldRay(viewport, screenPoint, camera);
        Vec2 canvasPoint = { 0.0f, 0.0f };
        float dist = 0.0f;
        CScene dummyScene;
        RaycastWorldCanvas(dummyScene, canvas, canvasWorldMatrix, ray, canvasPoint, dist);
        return canvasPoint;
    }

    Vec3 CCanvasSystem::CanvasToWorld(const CCanvasComponent& canvas, const Mat4& canvasWorldMatrix,
                                      const Vec2& canvasPoint)
    {
        const Vec2 pivot = { 0.5f, 0.5f };
        const Vec3 localPoint = { canvasPoint.x - canvas.m_Width * pivot.x, canvasPoint.y - canvas.m_Height * pivot.y,
                                  0.0f };
        return canvasWorldMatrix * localPoint;
    }

    Vec2 CCanvasSystem::WorldToCanvas(const CCanvasComponent& canvas, const Mat4& canvasWorldMatrix,
                                      const Vec3& worldPoint)
    {
        const Vec3 localPoint = WorldToCanvasLocal(canvasWorldMatrix, worldPoint);
        const Vec2 pivot = { 0.5f, 0.5f };
        return { localPoint.x + canvas.m_Width * pivot.x, localPoint.y + canvas.m_Height * pivot.y };
    }
} // quark::ui
