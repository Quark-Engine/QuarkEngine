#include "engine/canvas_system.h"

#include "component.h"
#include "engine/canvas_controls.h"
#include "engine/canvas_geometry.h"
#include "engine/canvas_hierarchy.h"
#include "engine/profiler.h"
#include "engine/transform.h"
#include "entity.h"
#include "QuarkCore/QuarkCore.hpp"
#include "scene.h"
#include "scripting/script_call_guard.h"
#include "scripting/script_component.h"
#include "scripting/script_engine.h"

#include <algorithm>
#include <array>
#include <functional>
#include <limits>
#include <utility>
#include <vector>

namespace quark::ui
{
    namespace
    {
        const char* GetUiEventName(EUiEventType event)
        {
            switch (event)
            {
                case EUiEventType::POINTER_ENTER:
                    return "pointer_enter";
                case EUiEventType::POINTER_EXIT:
                    return "pointer_exit";
                case EUiEventType::POINTER_DOWN:
                    return "pointer_down";
                case EUiEventType::POINTER_UP:
                    return "pointer_up";
                case EUiEventType::CLICK:
                    return "click";
                case EUiEventType::BEGIN_DRAG:
                    return "begin_drag";
                case EUiEventType::DRAG:
                    return "drag";
                case EUiEventType::END_DRAG:
                    return "end_drag";
                case EUiEventType::DROP:
                    return "drop";
                case EUiEventType::SELECT:
                    return "select";
                case EUiEventType::DESELECT:
                    return "deselect";
                case EUiEventType::SUBMIT:
                    return "submit";
                case EUiEventType::CANCEL:
                    return "cancel";
            }
            return "unknown";
        }
    } // anonymous

    bool CCanvasSystem::RaycastWorldCanvas(const CScene& scene, const CCanvasComponent& canvas,
                                           const Mat4& canvasWorldTransform, const Ray& ray, Vec2& outCanvasPoint,
                                           float& outDistance)
    {
        const Vec2 pivot = { 0.5f, 0.5f };
        const Vec3 planePoint = canvasWorldTransform * Vec3{ 0.0f, 0.0f, 0.0f };
        const Vec3 normalPoint = canvasWorldTransform * Vec3{ 0.0f, 0.0f, 1.0f };
        const Vec3 normal = (normalPoint - planePoint).normalized();

        const float denom = ray.direction.dot(normal);
        if (std::fabs(denom) < 0.00001f)
        {
            return false;
        }

        const float t = (planePoint - ray.position).dot(normal) / denom;
        if (t <= 0.001f)
        {
            return false;
        }

        const Vec3 hitWorld = ray.position + ray.direction * t;
        const Vec3 hitLocal = WorldToCanvasLocal(canvasWorldTransform, hitWorld);

        const float canvasX = hitLocal.x + canvas.m_Width * pivot.x;
        const float canvasY = hitLocal.y + canvas.m_Height * pivot.y;

        if (canvasX >= 0.0f && canvasX <= canvas.m_Width && canvasY >= 0.0f && canvasY <= canvas.m_Height)
        {
            outCanvasPoint = { canvasX, canvasY };
            outDistance = t;
            return true;
        }

        return false;
    }

    int CCanvasSystem::RaycastCanvasGraphics(const CScene& scene, int canvasEntityIndex, const Vec2& canvasSize,
                                             const Vec2& canvasPoint) const
    {
        const CGraphicRaycasterComponent* pRaycaster =
            scene.m_vEntities[canvasEntityIndex].Get<CGraphicRaycasterComponent>();
        if (!pRaycaster || !pRaycaster->m_Enabled)
        {
            return -1;
        }

        std::vector<int> vElementIndices;
        CollectCanvasElementsRecursive(scene, canvasEntityIndex, vElementIndices);
        for (auto it = vElementIndices.rbegin(); it != vElementIndices.rend(); ++it)
        {
            const int elementIndex = *it;
            std::array<float, 4> aPadding = {};
            if (!IsRaycastGraphic(scene.m_vEntities[elementIndex], aPadding) ||
                !ResolveCanvasGroup(scene, elementIndex).m_BlocksRaycasts)
            {
                continue;
            }
            const Rectangle rect = ComputeElementCanvasRect(scene, elementIndex, canvasSize);
            const Mat4 elementTransform = ComputeElementCanvasTransform(scene, elementIndex, canvasSize);
            Vec2 localPoint = { 0.0f, 0.0f };
            if (!TransformCanvasPointToLocal(elementTransform, canvasPoint, localPoint) || localPoint.x < aPadding[0] ||
                localPoint.x > rect.width - aPadding[2] || localPoint.y < aPadding[1] ||
                localPoint.y > rect.height - aPadding[3])
            {
                continue;
            }
            if (!IsPointInsideClipHierarchy(scene, elementIndex, canvasEntityIndex, canvasSize, canvasPoint))
            {
                continue;
            }
            return elementIndex;
        }
        return -1;
    }

    SCanvasHitResult CCanvasSystem::PickUiElement(CScene& scene, const Ray& ray, const Camera3D& camera,
                                                  float maxDistance)
    {
        SCanvasHitResult bestHit;
        float bestDistance = maxDistance;

        for (int entityIndex = 0; entityIndex < static_cast<int>(scene.m_vEntities.size()); ++entityIndex)
        {
            CEntity& entity = scene.m_vEntities[entityIndex];
            CCanvasComponent* pCanvas = entity.GetCanvasComponent();
            if (!pCanvas || !pCanvas->m_Enabled || pCanvas->m_RenderMode != ECanvasRenderMode::WORLD_SPACE)
            {
                continue;
            }
            const CGraphicRaycasterComponent* pRaycaster = entity.Get<CGraphicRaycasterComponent>();
            if (!pRaycaster || !pRaycaster->m_Enabled || !HasCanvasChildren(scene, entityIndex))
            {
                continue;
            }

            const Mat4 canvasTransform = GetCanvasWorldMatrix(scene, entityIndex);
            if (pRaycaster->m_IgnoreReversedGraphics)
            {
                const Vec3 planePoint = canvasTransform * Vec3{ 0.0f, 0.0f, 0.0f };
                const Vec3 normalPoint = canvasTransform * Vec3{ 0.0f, 0.0f, 1.0f };
                if (ray.direction.dot(normalPoint - planePoint) > 0.0f)
                {
                    continue;
                }
            }

            Vec2 hitCanvasPoint = { 0.0f, 0.0f };
            float hitDistance = 0.0f;
            if (!RaycastWorldCanvas(scene, *pCanvas, canvasTransform, ray, hitCanvasPoint, hitDistance) ||
                hitDistance >= bestDistance)
            {
                continue;
            }

            bool occluded = false;
            const bool checkBlocking3D = pRaycaster->m_BlockingObjects == EUiBlockingObjects::THREE_D ||
                pRaycaster->m_BlockingObjects == EUiBlockingObjects::ALL;
            for (int meshIndex = 0; checkBlocking3D && meshIndex < static_cast<int>(scene.m_vEntities.size());
                 ++meshIndex)
            {
                if (meshIndex == entityIndex)
                {
                    continue;
                }
                const CEntity& meshEntity = scene.m_vEntities[meshIndex];
                if (meshEntity.GetCameraComponent() || meshEntity.GetLightComponent() ||
                    meshEntity.GetCanvasComponent() || meshEntity.HasUiComponent())
                {
                    continue;
                }
                const CMeshComponent* pMesh = meshEntity.GetMeshComponent();
                if (!pMesh || !pMesh->m_Enabled || pMesh->m_Model.meshCount <= 0)
                {
                    continue;
                }

                const Mat4 meshTransform = quark::ComposeMeshWorld(scene, meshEntity);
                const BoundingBox localBounds = GetModelBoundingBox(pMesh->m_Model);
                const Vec3 aCorners[8] = {
                    meshTransform * Vec3{ localBounds.min.x, localBounds.min.y, localBounds.min.z },
                    meshTransform * Vec3{ localBounds.max.x, localBounds.min.y, localBounds.min.z },
                    meshTransform * Vec3{ localBounds.min.x, localBounds.max.y, localBounds.min.z },
                    meshTransform * Vec3{ localBounds.max.x, localBounds.max.y, localBounds.min.z },
                    meshTransform * Vec3{ localBounds.min.x, localBounds.min.y, localBounds.max.z },
                    meshTransform * Vec3{ localBounds.max.x, localBounds.min.y, localBounds.max.z },
                    meshTransform * Vec3{ localBounds.min.x, localBounds.max.y, localBounds.max.z },
                    meshTransform * Vec3{ localBounds.max.x, localBounds.max.y, localBounds.max.z }
                };
                BoundingBox worldBounds{ aCorners[0], aCorners[0] };
                for (int c = 1; c < 8; ++c)
                {
                    worldBounds.min.x = std::min(worldBounds.min.x, aCorners[c].x);
                    worldBounds.min.y = std::min(worldBounds.min.y, aCorners[c].y);
                    worldBounds.min.z = std::min(worldBounds.min.z, aCorners[c].z);
                    worldBounds.max.x = std::max(worldBounds.max.x, aCorners[c].x);
                    worldBounds.max.y = std::max(worldBounds.max.y, aCorners[c].y);
                    worldBounds.max.z = std::max(worldBounds.max.z, aCorners[c].z);
                }

                const RayCollision boxHit = GetRayCollisionBox(ray, worldBounds);
                if (boxHit.hit && boxHit.distance > 0.001f && boxHit.distance < hitDistance - 0.05f)
                {
                    occluded = true;
                    break;
                }
            }
            if (occluded)
            {
                continue;
            }

            const Vec2 canvasSize = { pCanvas->m_Width, pCanvas->m_Height };
            ApplyCanvasLayoutGroups(scene, entityIndex, canvasSize);
            const int hitElementIndex = RaycastCanvasGraphics(scene, entityIndex, canvasSize, hitCanvasPoint);
            if (hitElementIndex < 0)
            {
                continue;
            }

            bestHit.m_CanvasEntityIndex = entityIndex;
            bestHit.m_HitEntityIndex = hitElementIndex;
            bestHit.m_CanvasLocalPoint = hitCanvasPoint;
            bestHit.m_RayDistance = hitDistance;
            bestHit.m_Hit = true;
            bestDistance = hitDistance;
        }

        return bestHit;
    }

    SCanvasHitResult CCanvasSystem::PickScreenSpaceUiElement(CScene& scene, const SUiViewport& viewport,
                                                             const Vec2& screenPoint)
    {
        SCanvasHitResult bestHit;
        int bestSortingOrder = std::numeric_limits<int>::min();

        for (int canvasIndex = 0; canvasIndex < static_cast<int>(scene.m_vEntities.size()); ++canvasIndex)
        {
            CCanvasComponent* pCanvas = scene.m_vEntities[canvasIndex].GetCanvasComponent();
            if (!pCanvas || !pCanvas->m_Enabled || pCanvas->m_RenderMode == ECanvasRenderMode::WORLD_SPACE ||
                GetCanvasDisplay(scene, *pCanvas) != m_ActiveDisplay || !HasCanvasChildren(scene, canvasIndex))
            {
                continue;
            }

            const float scale = ComputeScreenSpaceCanvasScale(scene, canvasIndex, viewport.m_WindowSize);
            const Vec2 canvasSize = { viewport.m_WindowSize.x / scale, viewport.m_WindowSize.y / scale };
            const Vec2 canvasPoint = { (screenPoint.x - viewport.m_WindowPos.x) / scale,
                                       (viewport.m_WindowSize.y - (screenPoint.y - viewport.m_WindowPos.y)) / scale };
            ApplyCanvasLayoutGroups(scene, canvasIndex, canvasSize, scale);
            const int hitElementIndex = RaycastCanvasGraphics(scene, canvasIndex, canvasSize, canvasPoint);
            if (hitElementIndex < 0 || pCanvas->m_SortingOrder < bestSortingOrder)
            {
                continue;
            }

            bestHit.m_CanvasEntityIndex = canvasIndex;
            bestHit.m_HitEntityIndex = hitElementIndex;
            bestHit.m_CanvasLocalPoint = canvasPoint;
            bestHit.m_RayDistance = 0.0f;
            bestHit.m_Hit = true;
            bestSortingOrder = pCanvas->m_SortingOrder;
        }

        return bestHit;
    }

    bool CCanvasSystem::IsSelectableInteractable(const CScene& scene, int entityIndex) const
    {
        if (entityIndex < 0 || entityIndex >= static_cast<int>(scene.m_vEntities.size()))
        {
            return false;
        }
        const SUiSelectable* pSelectable = FindSelectable(scene.m_vEntities[entityIndex]);
        const int canvasIndex = FindCanvasForEntity(scene, entityIndex);
        return pSelectable && pSelectable->m_Interactable && canvasIndex >= 0 &&
            FindTemplateIndex(scene, entityIndex) < 0 &&
            scene.m_vEntities[canvasIndex].GetCanvasComponent()->m_Enabled &&
            ResolveCanvasGroup(scene, entityIndex).m_Interactable;
    }

    void CCanvasSystem::InvokePersistentCalls(CScene& scene, int ownerIndex, std::vector<SUiPersistentCall> vCalls,
                                              const char* pEventName)
    {
        for (const SUiPersistentCall& call : vCalls)
        {
            if (call.m_Action.empty())
            {
                continue;
            }
            const int targetIndex =
                call.m_TargetEntityId >= 0 ? FindEntityIndexById(scene, call.m_TargetEntityId) : ownerIndex;
            if (targetIndex < 0 || targetIndex >= static_cast<int>(scene.m_vEntities.size()))
            {
                TraceLog(LogLevel::Warn, "UI",
                         TextFormat("UI action '%s' targets a missing entity (%d)", call.m_Action.c_str(),
                                    call.m_TargetEntityId));
                continue;
            }
            CEntity& target = scene.m_vEntities[targetIndex];
            CScriptComponent* pScript = target.GetScriptComponent();
            if (!pScript || !pScript->m_Enabled || !pScript->m_pInstance)
            {
                TraceLog(LogLevel::Warn, "UI",
                         TextFormat("UI action '%s' on '%s' has no active script to receive '%s'",
                                    call.m_Action.c_str(), target.m_Name.c_str(), pEventName));
                continue;
            }
            quark::script::CScriptCallGuard::Run(pScript->m_pInstance, "OnUIEvent",
                                                 [&]()
                                                 {
                                                     pScript->m_pInstance->OnUIEvent(pEventName, call.m_Action);
                                                 });
        }
    }

    void CCanvasSystem::DispatchUiEvent(CScene& scene, int entityIndex, EUiEventType event)
    {
        if (entityIndex < 0 || entityIndex >= static_cast<int>(scene.m_vEntities.size()))
        {
            return;
        }
        const CEventTriggerComponent* pTrigger = scene.m_vEntities[entityIndex].Get<CEventTriggerComponent>();
        if (!pTrigger || !pTrigger->m_Enabled)
        {
            return;
        }
        const std::vector<SUiEventTriggerEntry> vEntries = pTrigger->m_vEntries;
        for (const SUiEventTriggerEntry& entry : vEntries)
        {
            if (entry.m_Event == event)
            {
                InvokePersistentCalls(scene, entityIndex, entry.m_vCalls, GetUiEventName(event));
            }
        }
    }

    void CCanvasSystem::ClickSelectable(CScene& scene, int entityIndex, const Vec2& viewportSize)
    {
        if (!IsSelectableInteractable(scene, entityIndex))
        {
            return;
        }
        CEntity& entity = scene.m_vEntities[entityIndex];
        if (CButtonComponent* pButton = entity.GetButtonComponent(); pButton && pButton->m_Enabled)
        {
            const int entityId = entity.m_Id;
            const std::function<void()> fnOnClick = pButton->m_fnOnClick;
            InvokePersistentCalls(scene, entityIndex, pButton->m_vOnClick, "click");
            if (fnOnClick)
            {
                fnOnClick();
            }
            quark::script::CScriptEngine::Get().DispatchUiClick(entityId);
            return;
        }
        if (CToggleComponent* pToggle = entity.GetToggleComponent(); pToggle && pToggle->m_Enabled)
        {
            SetToggleValue(scene, entityIndex, !pToggle->m_IsOn);
            return;
        }
        if (const CInputFieldComponent* pField = entity.Get<CInputFieldComponent>(); pField && pField->m_Enabled)
        {
            ActivateInputField(scene, entityIndex);
            return;
        }
        if (const CDropdownComponent* pDropdown = entity.Get<CDropdownComponent>(); pDropdown && pDropdown->m_Enabled)
        {
            OpenDropdown(scene, entityIndex, viewportSize);
        }
    }

    bool CCanvasSystem::ResolvePointerOnCanvas(const CScene& scene, int canvasEntityIndex, const SUiViewport& viewport,
                                               const Camera3D& camera, const Vec2& screenPoint, Vec2& outCanvasPoint,
                                               Vec2& outCanvasSize)
    {
        if (canvasEntityIndex < 0 || canvasEntityIndex >= static_cast<int>(scene.m_vEntities.size()))
        {
            return false;
        }
        const CCanvasComponent* pCanvas = scene.m_vEntities[canvasEntityIndex].GetCanvasComponent();
        if (!pCanvas)
        {
            return false;
        }
        if (pCanvas->m_RenderMode == ECanvasRenderMode::WORLD_SPACE)
        {
            outCanvasSize = { pCanvas->m_Width, pCanvas->m_Height };
            const Ray ray = ScreenToWorldRay(viewport, screenPoint, camera);
            float hitDistance = 0.0f;
            return RaycastWorldCanvas(scene, *pCanvas, GetCanvasWorldMatrix(scene, canvasEntityIndex), ray,
                                      outCanvasPoint, hitDistance);
        }
        const float scale = ComputeScreenSpaceCanvasScale(scene, canvasEntityIndex, viewport.m_WindowSize);
        outCanvasSize = { viewport.m_WindowSize.x / scale, viewport.m_WindowSize.y / scale };
        outCanvasPoint = { (screenPoint.x - viewport.m_WindowPos.x) / scale,
                           (viewport.m_WindowSize.y - (screenPoint.y - viewport.m_WindowPos.y)) / scale };
        return true;
    }

    void CCanvasSystem::SetSelected(CScene& scene, int entityIndex)
    {
        if (!IsSelectableInteractable(scene, entityIndex))
        {
            entityIndex = -1;
        }

        if (m_SelectedEntityIndex == entityIndex)
        {
            return;
        }

        const int previousIndex = m_SelectedEntityIndex;
        m_SelectedEntityIndex = entityIndex;
        if (m_DropdownList.GetDropdownIndex(scene) != entityIndex)
        {
            m_DropdownList.Close(scene);
        }
        if (previousIndex >= 0 && previousIndex < static_cast<int>(scene.m_vEntities.size()))
        {
            bool enabled = false;
            if (SUiSelectable* pPrevious = FindAnySelectable(scene.m_vEntities[previousIndex], enabled))
            {
                pPrevious->m_HasSelection = false;
            }
            DispatchUiEvent(scene, previousIndex, EUiEventType::DESELECT);
            DeactivateInputField(scene, previousIndex);
        }
        if (m_SelectedEntityIndex >= 0 && m_SelectedEntityIndex < static_cast<int>(scene.m_vEntities.size()))
        {
            if (SUiSelectable* pSelectable = FindSelectable(scene.m_vEntities[m_SelectedEntityIndex]))
            {
                pSelectable->m_HasSelection = true;
            }
            DispatchUiEvent(scene, m_SelectedEntityIndex, EUiEventType::SELECT);
        }
    }

    void CCanvasSystem::SynchronizeSelection(CScene& scene)
    {
        const auto isSelected = [&scene](int entityIndex)
        {
            const SUiSelectable* pSelectable = FindSelectable(scene.m_vEntities[entityIndex]);
            return pSelectable && pSelectable->m_HasSelection;
        };
        const int entityCount = static_cast<int>(scene.m_vEntities.size());
        if (m_SelectedEntityIndex >= entityCount || (m_SelectedEntityIndex >= 0 && !isSelected(m_SelectedEntityIndex)))
        {
            m_SelectedEntityIndex = -1;
            for (int entityIndex = 0; entityIndex < entityCount && m_SelectedEntityIndex < 0; ++entityIndex)
            {
                if (isSelected(entityIndex))
                {
                    m_SelectedEntityIndex = entityIndex;
                }
            }
        }
        if (m_SelectedEntityIndex >= 0 && !IsSelectableInteractable(scene, m_SelectedEntityIndex))
        {
            SetSelected(scene, -1);
        }
    }

    void CCanvasSystem::ApplyFirstSelection(CScene& scene)
    {
        int firstIndex = -1;
        int bestSortingOrder = std::numeric_limits<int>::min();
        for (CEntity& entity : scene.m_vEntities)
        {
            CCanvasComponent* pCanvas = entity.GetCanvasComponent();
            if (!pCanvas)
            {
                continue;
            }
            const bool opened = pCanvas->m_Enabled && !pCanvas->m_FirstSelectionApplied;
            pCanvas->m_FirstSelectionApplied = pCanvas->m_Enabled;
            const int candidateIndex = opened ? FindEntityIndexById(scene, pCanvas->m_FirstSelectedId) : -1;
            if (IsSelectableInteractable(scene, candidateIndex) && pCanvas->m_SortingOrder >= bestSortingOrder)
            {
                firstIndex = candidateIndex;
                bestSortingOrder = pCanvas->m_SortingOrder;
            }
        }
        if (firstIndex >= 0)
        {
            SetSelected(scene, firstIndex);
        }
    }

    void CCanvasSystem::UpdateSelection(CScene& scene)
    {
        SynchronizeSelection(scene);
        ApplyFirstSelection(scene);
    }

    void CCanvasSystem::Navigate(CScene& scene, int direction, const Vec2& viewportSize)
    {
        if (direction < 0)
        {
            return;
        }
        if (m_SelectedEntityIndex >= 0)
        {
            const CSliderComponent* pSlider = scene.m_vEntities[m_SelectedEntityIndex].GetSliderComponent();
            const int moveAxis = direction == 1 || direction == 3 ? 0 : 1;
            if (pSlider && pSlider->m_Enabled && moveAxis == SliderAxis(pSlider->m_Direction))
            {
                const float sign = direction == 0 || direction == 1 ? 1.0f : -1.0f;
                const float reverse = IsSliderReversed(pSlider->m_Direction) ? -1.0f : 1.0f;
                SetSliderValue(scene, m_SelectedEntityIndex,
                               pSlider->m_Value + sign * reverse * SliderStepSize(*pSlider));
                return;
            }
        }
        const int canvasIndex = FindCanvasForEntity(scene, m_SelectedEntityIndex);
        const int nextIndex = FindNavigableSelectable(scene, m_SelectedEntityIndex, direction,
                                                      ResolveCanvasSize(scene, canvasIndex, viewportSize));
        if (nextIndex >= 0)
        {
            SetSelected(scene, nextIndex);
            ScrollIntoView(scene, nextIndex, viewportSize);
        }
    }

    void CCanvasSystem::ScrollIntoView(CScene& scene, int entityIndex, const Vec2& viewportSize)
    {
        if (entityIndex < 0 || entityIndex >= static_cast<int>(scene.m_vEntities.size()))
        {
            return;
        }
        const Vec2 canvasSize = ResolveCanvasSize(scene, FindCanvasForEntity(scene, entityIndex), viewportSize);
        int ancestorIndex = ParentIndexOf(scene, entityIndex);
        for (int depth = 0; ancestorIndex >= 0 && depth < 64; ++depth)
        {
            CScrollViewComponent* pScroll = scene.m_vEntities[ancestorIndex].GetScrollViewComponent();
            if (pScroll && pScroll->m_Enabled)
            {
                const Rectangle view = ComputeElementCanvasRect(scene, ancestorIndex, canvasSize);
                const Rectangle rect = ComputeElementCanvasRect(scene, entityIndex, canvasSize);
                const float maxScrollX = std::max(0.0f, pScroll->m_ContentSize.x - view.width);
                const float maxScrollY = std::max(0.0f, pScroll->m_ContentSize.y - view.height);
                if (pScroll->m_Horizontal && maxScrollX > 0.0f)
                {
                    const float overflow = std::max(0.0f, rect.x + rect.width - view.x - view.width);
                    const float offset = pScroll->m_ScrollOffset.x + std::min(overflow, rect.x - view.x);
                    pScroll->m_ScrollOffset.x = std::clamp(offset, 0.0f, maxScrollX);
                    pScroll->m_NormalizedPosition.x = pScroll->m_ScrollOffset.x / maxScrollX;
                }
                if (pScroll->m_Vertical && maxScrollY > 0.0f)
                {
                    const float overflow = std::max(0.0f, view.y - rect.y);
                    const float topGap = view.y + view.height - rect.y - rect.height;
                    const float offset = pScroll->m_ScrollOffset.y + std::min(overflow, topGap);
                    pScroll->m_ScrollOffset.y = std::clamp(offset, 0.0f, maxScrollY);
                    pScroll->m_NormalizedPosition.y = 1.0f - pScroll->m_ScrollOffset.y / maxScrollY;
                }
            }
            ancestorIndex = ParentIndexOf(scene, ancestorIndex);
        }
    }

    void CCanvasSystem::DispatchCancel(CScene& scene)
    {
        int entityIndex = m_SelectedEntityIndex;
        for (int depth = 0; entityIndex >= 0 && depth < 64; ++depth)
        {
            const CEventTriggerComponent* pTrigger = scene.m_vEntities[entityIndex].Get<CEventTriggerComponent>();
            if (pTrigger && pTrigger->m_Enabled &&
                std::any_of(pTrigger->m_vEntries.begin(), pTrigger->m_vEntries.end(),
                            [](const SUiEventTriggerEntry& entry)
                            {
                                return entry.m_Event == EUiEventType::CANCEL;
                            }))
            {
                DispatchUiEvent(scene, entityIndex, EUiEventType::CANCEL);
                return;
            }
            entityIndex = ParentIndexOf(scene, entityIndex);
        }
    }

    int CCanvasSystem::FindNavigableSelectable(const CScene& scene, int entityIndex, int direction,
                                               const Vec2& canvasSize) const
    {
        if (direction < 0 || direction >= 4)
        {
            return -1;
        }

        const auto isNavigable = [this, &scene](int candidateIndex)
        {
            return IsSelectableInteractable(scene, candidateIndex) &&
                FindSelectable(scene.m_vEntities[candidateIndex])->m_Navigation.m_Mode != EUiNavigation::NONE;
        };

        if (entityIndex < 0 || entityIndex >= static_cast<int>(scene.m_vEntities.size()))
        {
            int defaultIndex = -1;
            std::pair<int, bool> bestRank = { std::numeric_limits<int>::min(), false };
            for (int candidateIndex = 0; candidateIndex < static_cast<int>(scene.m_vEntities.size()); ++candidateIndex)
            {
                if (!isNavigable(candidateIndex))
                {
                    continue;
                }
                const CCanvasComponent& canvas =
                    *scene.m_vEntities[FindCanvasForEntity(scene, candidateIndex)].GetCanvasComponent();
                const std::pair<int, bool> rank = {
                    canvas.m_SortingOrder, canvas.m_FirstSelectedId == scene.m_vEntities[candidateIndex].m_Id
                };
                if (defaultIndex < 0 || rank > bestRank)
                {
                    defaultIndex = candidateIndex;
                    bestRank = rank;
                }
            }
            return defaultIndex;
        }

        const SUiSelectable* pCurrent = FindSelectable(scene.m_vEntities[entityIndex]);
        const EUiNavigation mode = pCurrent ? pCurrent->m_Navigation.m_Mode : EUiNavigation::AUTOMATIC;
        if (mode == EUiNavigation::NONE || (mode == EUiNavigation::HORIZONTAL && (direction == 0 || direction == 2)) ||
            (mode == EUiNavigation::VERTICAL && (direction == 1 || direction == 3)))
        {
            return -1;
        }

        const int canvasEntityIndex = FindCanvasForEntity(scene, entityIndex);
        if (mode == EUiNavigation::EXPLICIT)
        {
            const int targetIndex = FindEntityIndexById(scene, pCurrent->m_Navigation.m_aSelectOnIds[direction]);
            return targetIndex >= 0 && FindCanvasForEntity(scene, targetIndex) == canvasEntityIndex &&
                    isNavigable(targetIndex)
                ? targetIndex
                : -1;
        }

        static constexpr float A_DIRECTION_X[4] = { 0.0f, 1.0f, 0.0f, -1.0f };
        static constexpr float A_DIRECTION_Y[4] = { 1.0f, 0.0f, -1.0f, 0.0f };
        const Rectangle currentRect = ComputeElementCanvasRect(scene, entityIndex, canvasSize);
        const Mat4 currentTransform = ComputeElementCanvasTransform(scene, entityIndex, canvasSize);
        const Vec3 currentCenter = currentTransform * Vec3{ currentRect.width * 0.5f, currentRect.height * 0.5f, 0.0f };
        int bestIndex = -1;
        float bestScore = std::numeric_limits<float>::max();
        int wrapIndex = -1;
        float wrapScore = std::numeric_limits<float>::max();

        for (int candidateIndex = 0; candidateIndex < static_cast<int>(scene.m_vEntities.size()); ++candidateIndex)
        {
            if (candidateIndex == entityIndex || FindCanvasForEntity(scene, candidateIndex) != canvasEntityIndex ||
                !isNavigable(candidateIndex))
            {
                continue;
            }

            const Rectangle rect = ComputeElementCanvasRect(scene, candidateIndex, canvasSize);
            const Mat4 transform = ComputeElementCanvasTransform(scene, candidateIndex, canvasSize);
            const Vec3 center = transform * Vec3{ rect.width * 0.5f, rect.height * 0.5f, 0.0f };
            const float deltaX = center.x - currentCenter.x;
            const float deltaY = center.y - currentCenter.y;
            const float forwardDistance = deltaX * A_DIRECTION_X[direction] + deltaY * A_DIRECTION_Y[direction];
            const float lateralDistance =
                std::fabs(deltaX * A_DIRECTION_Y[direction] - deltaY * A_DIRECTION_X[direction]);
            if (forwardDistance <= 0.0f)
            {
                const float score = forwardDistance + lateralDistance * 2.0f;
                if (pCurrent && pCurrent->m_Navigation.m_WrapAround && score < wrapScore)
                {
                    wrapScore = score;
                    wrapIndex = candidateIndex;
                }
                continue;
            }

            const float score = forwardDistance + lateralDistance * 2.0f;
            if (score < bestScore)
            {
                bestScore = score;
                bestIndex = candidateIndex;
            }
        }

        return bestIndex >= 0 ? bestIndex : wrapIndex;
    }

    void CCanvasSystem::UpdateKeyboard(CScene& scene, const Vec2& viewportSize)
    {
        const CInputFieldComponent* pField =
            m_SelectedEntityIndex >= 0 ? scene.m_vEntities[m_SelectedEntityIndex].Get<CInputFieldComponent>() : nullptr;
        if (pField && pField->m_IsFocused)
        {
            m_Navigation.Reset();
            UpdateInputField(scene, m_SelectedEntityIndex, viewportSize);
            return;
        }
        Navigate(scene, m_Navigation.Poll(GetTime()), viewportSize);
        if (m_SelectedEntityIndex >= 0 && CUiNavigation::IsSubmitPressed())
        {
            const int submitIndex = m_SelectedEntityIndex;
            DispatchUiEvent(scene, submitIndex, EUiEventType::SUBMIT);
            ClickSelectable(scene, submitIndex, viewportSize);
        }
        else if (CUiNavigation::IsCancelPressed())
        {
            DispatchCancel(scene);
        }
    }

    void CCanvasSystem::UpdateInteraction(CScene& scene, const SUiViewport& viewport, const Camera3D& camera,
                                          bool interactive, const SUiViewport* pWorldViewport)
    {
        const SProfilerScope profilerScope("Canvas Input", EProfilerCategory::UI);
        if (!interactive || viewport.m_WindowSize.x <= 0.0f || viewport.m_WindowSize.y <= 0.0f)
        {
            return;
        }

        UpdateSelection(scene);
        m_DropdownList.Synchronize(scene);
        const bool listOpen = m_DropdownList.IsOpen();
        const int entityCount = static_cast<int>(scene.m_vEntities.size());
        if (m_HoveredEntityIndex >= entityCount)
        {
            m_HoveredEntityIndex = -1;
        }
        if (m_PressedEntityIndex >= entityCount)
        {
            m_PressedEntityIndex = -1;
        }

        const Vec2 rawMouse = viewport.ToViewportSpace(GetMousePosition());
        const bool mouseInside = rawMouse.x >= viewport.m_WindowPos.x &&
            rawMouse.x <= viewport.m_WindowPos.x + viewport.m_WindowSize.x && rawMouse.y >= viewport.m_WindowPos.y &&
            rawMouse.y <= viewport.m_WindowPos.y + viewport.m_WindowSize.y;
        const SUiViewport& worldViewport = pWorldViewport ? *pWorldViewport : viewport;
        const Vec2 worldMouse = worldViewport.ToViewportSpace(GetMousePosition());
        const bool worldMouseInside = worldMouse.x >= worldViewport.m_WindowPos.x &&
            worldMouse.x <= worldViewport.m_WindowPos.x + worldViewport.m_WindowSize.x &&
            worldMouse.y >= worldViewport.m_WindowPos.y &&
            worldMouse.y <= worldViewport.m_WindowPos.y + worldViewport.m_WindowSize.y;
        const auto resolvePointer = [&](int canvasEntityIndex, Vec2& outCanvasPoint, Vec2& outCanvasSize)
        {
            const CCanvasComponent* pCanvas = canvasEntityIndex >= 0 && canvasEntityIndex < entityCount
                ? scene.m_vEntities[canvasEntityIndex].GetCanvasComponent()
                : nullptr;
            const bool worldSpace = pCanvas && pCanvas->m_RenderMode == ECanvasRenderMode::WORLD_SPACE;
            return ResolvePointerOnCanvas(scene, canvasEntityIndex, worldSpace ? worldViewport : viewport, camera,
                                          worldSpace ? worldMouse : rawMouse, outCanvasPoint, outCanvasSize);
        };
        const auto isInputField = [&](int entityIndex)
        {
            return IsSelectableInteractable(scene, entityIndex) &&
                scene.m_vEntities[entityIndex].Get<CInputFieldComponent>();
        };
        SCanvasHitResult hit;
        if (mouseInside && !listOpen)
        {
            hit = PickScreenSpaceUiElement(scene, viewport, rawMouse);
        }
        if (!hit.m_Hit && worldMouseInside && !listOpen)
        {
            hit = PickUiElement(scene, ScreenToWorldRay(worldViewport, worldMouse, camera), camera);
        }

        const int currentHovered = hit.m_Hit ? FindEventHandlerIndex(scene, hit.m_HitEntityIndex) : -1;
        if (m_HoveredEntityIndex != currentHovered)
        {
            const int previousHovered = m_HoveredEntityIndex;
            m_HoveredEntityIndex = currentHovered;
            if (previousHovered >= 0)
            {
                bool enabled = false;
                if (SUiSelectable* pSelectable = FindAnySelectable(scene.m_vEntities[previousHovered], enabled))
                {
                    pSelectable->m_IsPointerInside = false;
                }
                DispatchUiEvent(scene, previousHovered, EUiEventType::POINTER_EXIT);
            }
            if (m_HoveredEntityIndex >= 0 && m_HoveredEntityIndex < static_cast<int>(scene.m_vEntities.size()))
            {
                if (SUiSelectable* pSelectable = FindSelectable(scene.m_vEntities[m_HoveredEntityIndex]))
                {
                    pSelectable->m_IsPointerInside = true;
                }
                DispatchUiEvent(scene, m_HoveredEntityIndex, EUiEventType::POINTER_ENTER);
            }
        }

        if (listOpen)
        {
            Vec2 canvasPoint = { 0.0f, 0.0f };
            Vec2 canvasSize = { 0.0f, 0.0f };
            const int canvasIndex = FindCanvasForEntity(scene, m_DropdownList.GetDropdownIndex(scene));
            const bool pointerValid = resolvePointer(canvasIndex, canvasPoint, canvasSize);
            UpdateDropdownList(scene, pointerValid, canvasPoint, viewport.m_WindowSize);
            return;
        }
        if (m_KeyboardEnabled)
        {
            UpdateKeyboard(scene, viewport.m_WindowSize);
        }

        if (mouseInside && hit.m_Hit)
        {
            const float wheel = GetMouseWheelMove();
            int scrollIndex = hit.m_HitEntityIndex;
            int depth = 0;
            while (std::fabs(wheel) > 1e-4f && scrollIndex >= 0 &&
                   scrollIndex < static_cast<int>(scene.m_vEntities.size()) && depth++ < 64)
            {
                CEntity& scrollEntity = scene.m_vEntities[scrollIndex];
                if (CScrollViewComponent* pScroll = scrollEntity.GetScrollViewComponent();
                    pScroll && pScroll->m_Enabled)
                {
                    const Vec2 canvasSize = ResolveCanvasSize(scene, hit.m_CanvasEntityIndex, viewport.m_WindowSize);
                    const Rectangle rect = ComputeElementCanvasRect(scene, scrollIndex, canvasSize);
                    const float maxScrollX = std::max(0.0f, pScroll->m_ContentSize.x - rect.width);
                    const float maxScrollY = std::max(0.0f, pScroll->m_ContentSize.y - rect.height);
                    if (pScroll->m_Vertical)
                    {
                        pScroll->m_ScrollOffset.y = std::clamp(
                            pScroll->m_ScrollOffset.y - wheel * pScroll->m_ScrollSensitivity, 0.0f, maxScrollY);
                        pScroll->m_NormalizedPosition.y =
                            maxScrollY > 0.0f ? 1.0f - pScroll->m_ScrollOffset.y / maxScrollY : 1.0f;
                    }
                    else if (pScroll->m_Horizontal)
                    {
                        pScroll->m_ScrollOffset.x = std::clamp(
                            pScroll->m_ScrollOffset.x - wheel * pScroll->m_ScrollSensitivity, 0.0f, maxScrollX);
                        pScroll->m_NormalizedPosition.x =
                            maxScrollX > 0.0f ? pScroll->m_ScrollOffset.x / maxScrollX : 0.0f;
                    }
                    break;
                }
                if (scrollEntity.GetCanvasComponent())
                {
                    break;
                }
                scrollIndex = ParentIndexOf(scene, scrollIndex);
            }
        }

        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && mouseInside)
        {
            m_PressedEntityIndex = m_HoveredEntityIndex;
            m_PointerDownPosition = rawMouse;
            m_DragStarted = false;
            if (m_PressedEntityIndex >= 0)
            {
                const int pressedIndex = m_PressedEntityIndex;
                SUiSelectable* pSelectable = FindSelectable(scene.m_vEntities[pressedIndex]);
                if (pSelectable && IsSelectableInteractable(scene, pressedIndex))
                {
                    pSelectable->m_IsPointerDown = true;
                    const bool selects =
                        pSelectable->m_Navigation.m_Mode != EUiNavigation::NONE || isInputField(pressedIndex);
                    SetSelected(scene, selects ? pressedIndex : -1);
                }
                else
                {
                    SetSelected(scene, -1);
                }
                DispatchUiEvent(scene, pressedIndex, EUiEventType::POINTER_DOWN);
                const CSliderComponent* pSlider = pressedIndex < static_cast<int>(scene.m_vEntities.size())
                    ? scene.m_vEntities[pressedIndex].GetSliderComponent()
                    : nullptr;
                Vec2 canvasPoint = { 0.0f, 0.0f };
                Vec2 canvasSize = { 0.0f, 0.0f };
                if (pSlider && pSlider->m_Enabled && IsSelectableInteractable(scene, pressedIndex) &&
                    resolvePointer(FindCanvasForEntity(scene, pressedIndex), canvasPoint, canvasSize))
                {
                    BeginSliderDrag(scene, pressedIndex, canvasPoint, canvasSize);
                }
                if (isInputField(pressedIndex) &&
                    resolvePointer(FindCanvasForEntity(scene, pressedIndex), canvasPoint, canvasSize))
                {
                    PressInputField(scene, pressedIndex, canvasPoint, canvasSize);
                }
            }
            else
            {
                SetSelected(scene, -1);
            }
        }

        if (IsMouseButtonDown(MOUSE_BUTTON_LEFT) && m_PressedEntityIndex >= 0 &&
            m_PressedEntityIndex < static_cast<int>(scene.m_vEntities.size()))
        {
            const int pressedIndex = m_PressedEntityIndex;
            const float deltaX = rawMouse.x - m_PointerDownPosition.x;
            const float deltaY = rawMouse.y - m_PointerDownPosition.y;
            if (!m_DragStarted && deltaX * deltaX + deltaY * deltaY >= 25.0f)
            {
                m_DragStarted = true;
                DispatchUiEvent(scene, pressedIndex, EUiEventType::BEGIN_DRAG);
            }
            if (m_DragStarted)
            {
                DispatchUiEvent(scene, pressedIndex, EUiEventType::DRAG);
            }
            const CSliderComponent* pSlider = pressedIndex < static_cast<int>(scene.m_vEntities.size())
                ? scene.m_vEntities[pressedIndex].GetSliderComponent()
                : nullptr;
            Vec2 canvasPoint = { 0.0f, 0.0f };
            Vec2 canvasSize = { 0.0f, 0.0f };
            if (pSlider && pSlider->m_Enabled && IsSelectableInteractable(scene, pressedIndex) &&
                resolvePointer(FindCanvasForEntity(scene, pressedIndex), canvasPoint, canvasSize))
            {
                UpdateSliderDrag(scene, pressedIndex, canvasPoint, canvasSize);
            }
            if (m_DragStarted && isInputField(pressedIndex) &&
                resolvePointer(FindCanvasForEntity(scene, pressedIndex), canvasPoint, canvasSize))
            {
                DragInputField(scene, pressedIndex, canvasPoint, canvasSize);
            }
        }

        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT))
        {
            const int pressedIndex = m_PressedEntityIndex;
            m_PressedEntityIndex = -1;
            if (pressedIndex >= 0 && pressedIndex < static_cast<int>(scene.m_vEntities.size()))
            {
                bool enabled = false;
                if (SUiSelectable* pSelectable = FindAnySelectable(scene.m_vEntities[pressedIndex], enabled))
                {
                    pSelectable->m_IsPointerDown = false;
                }
                DispatchUiEvent(scene, pressedIndex, EUiEventType::POINTER_UP);
                if (m_DragStarted)
                {
                    DispatchUiEvent(scene, pressedIndex, EUiEventType::END_DRAG);
                    if (m_HoveredEntityIndex >= 0 && m_HoveredEntityIndex != pressedIndex)
                    {
                        DispatchUiEvent(scene, m_HoveredEntityIndex, EUiEventType::DROP);
                    }
                }
                if (pressedIndex == m_HoveredEntityIndex)
                {
                    DispatchUiEvent(scene, pressedIndex, EUiEventType::CLICK);
                    ClickSelectable(scene, pressedIndex, viewport.m_WindowSize);
                }
            }
            m_DragStarted = false;
        }
    }
} // quark::ui
