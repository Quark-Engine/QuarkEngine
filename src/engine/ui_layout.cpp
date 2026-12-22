#include "engine/ui_layout.h"

#include "component.h"
#include "engine/canvas_system.h"
#include "entity.h"
#include "scene.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace
{
    struct SLayoutCandidate
    {
        int m_Priority = 0;
        float m_Min = -1.0f;
        float m_Preferred = -1.0f;
        float m_Flexible = -1.0f;
    };

    float AxisValue(const Vec2& value, int axis)
    {
        return axis == 0 ? value.x : value.y;
    }

    int ParentIndexOf(const CScene& scene, int entityIndex)
    {
        const int parentId = scene.m_vEntities[entityIndex].m_ParentId;
        if (parentId < 0)
        {
            return -1;
        }
        return parentId < static_cast<int>(scene.m_vEntities.size()) ? parentId : scene.FindEntityIndexById(parentId);
    }

    std::vector<int> CollectLayoutChildren(const CScene& scene, int parentIndex)
    {
        std::vector<int> vChildren;
        for (int childIndex : scene.GetChildrenIndices(parentIndex))
        {
            const CEntity& child = scene.m_vEntities[childIndex];
            if (!child.GetRectTransformComponent())
            {
                continue;
            }
            const CLayoutElementComponent* pElement = child.Get<CLayoutElementComponent>();
            if (pElement && pElement->m_Enabled && pElement->m_IgnoreLayout)
            {
                continue;
            }
            vChildren.push_back(childIndex);
        }
        return vChildren;
    }

    float PaddingAlongAxis(const SUiLayoutPadding& padding, int axis)
    {
        return axis == 0 ? padding.m_Left + padding.m_Right : padding.m_Top + padding.m_Bottom;
    }

    float PaddingStartAlongAxis(const SUiLayoutPadding& padding, int axis)
    {
        return axis == 0 ? padding.m_Left : padding.m_Top;
    }

    float AlignmentAlongAxis(EUiLayoutChildAlignment alignment, int axis)
    {
        const int value = static_cast<int>(alignment);
        return axis == 0 ? static_cast<float>(value % 3) * 0.5f : static_cast<float>(value / 3) * 0.5f;
    }

    struct SLinearLayout
    {
        const SUiLayoutPadding* m_pPadding = nullptr;
        float m_Spacing = 0.0f;
        EUiLayoutChildAlignment m_ChildAlignment = EUiLayoutChildAlignment::UPPER_LEFT;
        bool m_ReverseArrangement = false;
        bool m_aControlSize[2] = { false, false };
        bool m_aUseScale[2] = { false, false };
        bool m_aForceExpand[2] = { false, false };
        bool m_IsVertical = false;
    };

    bool ReadLinearLayout(const CEntity& entity, SLinearLayout& outLayout)
    {
        if (const CHorizontalLayoutComponent* pLayout = entity.GetHorizontalLayoutComponent();
            pLayout && pLayout->m_Enabled)
        {
            outLayout.m_pPadding = &pLayout->m_Padding;
            outLayout.m_Spacing = pLayout->m_Spacing;
            outLayout.m_ChildAlignment = pLayout->m_ChildAlignment;
            outLayout.m_ReverseArrangement = pLayout->m_ReverseArrangement;
            outLayout.m_aControlSize[0] = pLayout->m_ChildControlWidth;
            outLayout.m_aControlSize[1] = pLayout->m_ChildControlHeight;
            outLayout.m_aUseScale[0] = pLayout->m_ChildScaleWidth;
            outLayout.m_aUseScale[1] = pLayout->m_ChildScaleHeight;
            outLayout.m_aForceExpand[0] = pLayout->m_ChildForceExpandWidth;
            outLayout.m_aForceExpand[1] = pLayout->m_ChildForceExpandHeight;
            outLayout.m_IsVertical = false;
            return true;
        }
        if (const CVerticalLayoutComponent* pLayout = entity.GetVerticalLayoutComponent();
            pLayout && pLayout->m_Enabled)
        {
            outLayout.m_pPadding = &pLayout->m_Padding;
            outLayout.m_Spacing = pLayout->m_Spacing;
            outLayout.m_ChildAlignment = pLayout->m_ChildAlignment;
            outLayout.m_ReverseArrangement = pLayout->m_ReverseArrangement;
            outLayout.m_aControlSize[0] = pLayout->m_ChildControlWidth;
            outLayout.m_aControlSize[1] = pLayout->m_ChildControlHeight;
            outLayout.m_aUseScale[0] = pLayout->m_ChildScaleWidth;
            outLayout.m_aUseScale[1] = pLayout->m_ChildScaleHeight;
            outLayout.m_aForceExpand[0] = pLayout->m_ChildForceExpandWidth;
            outLayout.m_aForceExpand[1] = pLayout->m_ChildForceExpandHeight;
            outLayout.m_IsVertical = true;
            return true;
        }
        return false;
    }

    float ChildScale(const CEntity& child, int axis, bool useScale)
    {
        if (!useScale)
        {
            return 1.0f;
        }
        const CUiRectTransformComponent* pRect = child.GetRectTransformComponent();
        return pRect ? AxisValue(pRect->m_Scale2D, axis) : 1.0f;
    }

    quark::ui::SLayoutSizes ChildSizes(const CScene& scene, int childIndex, int axis, bool controlSize,
                                       bool forceExpand, const Vec2& canvasSize)
    {
        quark::ui::SLayoutSizes sizes;
        if (!controlSize)
        {
            const CUiRectTransformComponent* pRect = scene.m_vEntities[childIndex].GetRectTransformComponent();
            sizes.m_Min = pRect ? AxisValue(pRect->m_Size, axis) : 0.0f;
            sizes.m_Preferred = sizes.m_Min;
            sizes.m_Flexible = 0.0f;
        }
        else
        {
            sizes = quark::ui::GetLayoutSizes(scene, childIndex, axis, canvasSize);
        }
        if (forceExpand)
        {
            sizes.m_Flexible = std::max(sizes.m_Flexible, 1.0f);
        }
        return sizes;
    }

    quark::ui::SLayoutSizes LinearLayoutSizes(const CScene& scene, int entityIndex, const SLinearLayout& layout,
                                              int axis, const Vec2& canvasSize)
    {
        const float padding = PaddingAlongAxis(*layout.m_pPadding, axis);
        quark::ui::SLayoutSizes totals = { padding, padding, 0.0f };
        const bool alongOtherAxis = layout.m_IsVertical != (axis == 1);
        const std::vector<int> vChildren = CollectLayoutChildren(scene, entityIndex);
        for (int childIndex : vChildren)
        {
            const quark::ui::SLayoutSizes child = ChildSizes(scene, childIndex, axis, layout.m_aControlSize[axis],
                                                             layout.m_aForceExpand[axis], canvasSize);
            const float scale = ChildScale(scene.m_vEntities[childIndex], axis, layout.m_aUseScale[axis]);
            if (alongOtherAxis)
            {
                totals.m_Min = std::max(child.m_Min * scale + padding, totals.m_Min);
                totals.m_Preferred = std::max(child.m_Preferred * scale + padding, totals.m_Preferred);
                totals.m_Flexible = std::max(child.m_Flexible * scale, totals.m_Flexible);
            }
            else
            {
                totals.m_Min += child.m_Min * scale + layout.m_Spacing;
                totals.m_Preferred += child.m_Preferred * scale + layout.m_Spacing;
                totals.m_Flexible += child.m_Flexible * scale;
            }
        }
        if (!alongOtherAxis && !vChildren.empty())
        {
            totals.m_Min -= layout.m_Spacing;
            totals.m_Preferred -= layout.m_Spacing;
        }
        totals.m_Preferred = std::max(totals.m_Min, totals.m_Preferred);
        return totals;
    }

    int GridColumnsForWidth(const CGridLayoutComponent& grid, float width)
    {
        const float step = grid.m_CellSize.x + grid.m_Spacing.x;
        if (step <= 0.0f)
        {
            return 1 << 20;
        }
        return std::max(1,
                        static_cast<int>(std::floor(
                            (width - PaddingAlongAxis(grid.m_Padding, 0) + grid.m_Spacing.x + 0.001f) / step)));
    }

    quark::ui::SLayoutSizes GridLayoutSizes(const CScene& scene, int entityIndex, const CGridLayoutComponent& grid,
                                            int axis, const Vec2& canvasSize)
    {
        const int count = static_cast<int>(CollectLayoutChildren(scene, entityIndex).size());
        quark::ui::SLayoutSizes sizes;
        if (axis == 0)
        {
            int minColumns = 0;
            int preferredColumns = 0;
            if (grid.m_Constraint == EUiGridConstraint::FIXED_COLUMN_COUNT)
            {
                minColumns = grid.m_ConstraintCount;
                preferredColumns = grid.m_ConstraintCount;
            }
            else if (grid.m_Constraint == EUiGridConstraint::FIXED_ROW_COUNT)
            {
                minColumns = (count + grid.m_ConstraintCount - 1) / std::max(1, grid.m_ConstraintCount);
                preferredColumns = minColumns;
            }
            else
            {
                minColumns = 1;
                preferredColumns = static_cast<int>(std::ceil(std::sqrt(static_cast<float>(count))));
            }
            const float padding = PaddingAlongAxis(grid.m_Padding, 0);
            sizes.m_Min = padding + (grid.m_CellSize.x + grid.m_Spacing.x) * minColumns - grid.m_Spacing.x;
            sizes.m_Preferred = padding + (grid.m_CellSize.x + grid.m_Spacing.x) * preferredColumns - grid.m_Spacing.x;
        }
        else
        {
            int minRows = 0;
            if (grid.m_Constraint == EUiGridConstraint::FIXED_COLUMN_COUNT)
            {
                minRows = (count + grid.m_ConstraintCount - 1) / std::max(1, grid.m_ConstraintCount);
            }
            else if (grid.m_Constraint == EUiGridConstraint::FIXED_ROW_COUNT)
            {
                minRows = grid.m_ConstraintCount;
            }
            else
            {
                const float width = quark::ui::GetElementSize(scene, entityIndex, canvasSize).x;
                const int columns = GridColumnsForWidth(grid, width);
                minRows = (count + columns - 1) / columns;
            }
            const float padding = PaddingAlongAxis(grid.m_Padding, 1);
            sizes.m_Min = padding + (grid.m_CellSize.y + grid.m_Spacing.y) * minRows - grid.m_Spacing.y;
            sizes.m_Preferred = sizes.m_Min;
        }
        sizes.m_Preferred = std::max(sizes.m_Min, sizes.m_Preferred);
        return sizes;
    }

    void ConsiderCandidate(const SLayoutCandidate& candidate, float SLayoutCandidate::* pSLayoutCandidateValue,
                           int& bestPriority, float& bestValue)
    {
        const float value = candidate.*pSLayoutCandidateValue;
        if (value < 0.0f || candidate.m_Priority < bestPriority)
        {
            return;
        }
        if (candidate.m_Priority > bestPriority || value > bestValue)
        {
            bestPriority = candidate.m_Priority;
            bestValue = value;
        }
    }

    float StartOffset(const SUiLayoutPadding& padding, EUiLayoutChildAlignment alignment, int axis,
                      float requiredSpaceWithoutPadding, float availableSpace)
    {
        const float requiredSpace = requiredSpaceWithoutPadding + PaddingAlongAxis(padding, axis);
        const float surplus = availableSpace - requiredSpace;
        return PaddingStartAlongAxis(padding, axis) + surplus * AlignmentAlongAxis(alignment, axis);
    }

    void SetLinearChildrenAlongAxis(CScene& scene, int entityIndex, const SLinearLayout& layout, int axis,
                                    const Vec2& canvasSize)
    {
        const float size = AxisValue(quark::ui::GetElementSize(scene, entityIndex, canvasSize), axis);
        const SUiLayoutPadding& padding = *layout.m_pPadding;
        const bool controlSize = layout.m_aControlSize[axis];
        const bool forceExpand = layout.m_aForceExpand[axis];
        const float alignment = AlignmentAlongAxis(layout.m_ChildAlignment, axis);
        const bool alongOtherAxis = layout.m_IsVertical != (axis == 1);
        std::vector<int> vChildren = CollectLayoutChildren(scene, entityIndex);
        if (layout.m_ReverseArrangement)
        {
            std::reverse(vChildren.begin(), vChildren.end());
        }

        if (alongOtherAxis)
        {
            const float innerSize = size - PaddingAlongAxis(padding, axis);
            for (int childIndex : vChildren)
            {
                const quark::ui::SLayoutSizes child =
                    ChildSizes(scene, childIndex, axis, controlSize, forceExpand, canvasSize);
                const float scale = ChildScale(scene.m_vEntities[childIndex], axis, layout.m_aUseScale[axis]);
                const float required =
                    std::clamp(innerSize, child.m_Min, child.m_Flexible > 0.0f ? size : child.m_Preferred);
                const float start = StartOffset(padding, layout.m_ChildAlignment, axis, required * scale, size);
                CUiRectTransformComponent* pRect = scene.m_vEntities[childIndex].GetRectTransformComponent();
                if (controlSize)
                {
                    pRect->SetChildAlongAxis(axis, start, required, scale);
                }
                else
                {
                    const float offsetInCell = (required - AxisValue(pRect->m_Size, axis)) * alignment;
                    pRect->SetChildPositionAlongAxis(axis, start + offsetInCell, scale);
                }
            }
            return;
        }

        const quark::ui::SLayoutSizes totals = LinearLayoutSizes(scene, entityIndex, layout, axis, canvasSize);
        float position = PaddingStartAlongAxis(padding, axis);
        float flexibleMultiplier = 0.0f;
        const float surplus = size - totals.m_Preferred;
        if (surplus > 0.0f)
        {
            if (totals.m_Flexible == 0.0f)
            {
                position = StartOffset(padding, layout.m_ChildAlignment, axis,
                                       totals.m_Preferred - PaddingAlongAxis(padding, axis), size);
            }
            else if (totals.m_Flexible > 0.0f)
            {
                flexibleMultiplier = surplus / totals.m_Flexible;
            }
        }
        float minMaxLerp = 0.0f;
        if (totals.m_Min != totals.m_Preferred)
        {
            minMaxLerp = std::clamp((size - totals.m_Min) / (totals.m_Preferred - totals.m_Min), 0.0f, 1.0f);
        }

        for (int childIndex : vChildren)
        {
            const quark::ui::SLayoutSizes child =
                ChildSizes(scene, childIndex, axis, controlSize, forceExpand, canvasSize);
            const float scale = ChildScale(scene.m_vEntities[childIndex], axis, layout.m_aUseScale[axis]);
            float childSize = child.m_Min + (child.m_Preferred - child.m_Min) * minMaxLerp;
            childSize += child.m_Flexible * flexibleMultiplier;
            CUiRectTransformComponent* pRect = scene.m_vEntities[childIndex].GetRectTransformComponent();
            if (controlSize)
            {
                pRect->SetChildAlongAxis(axis, position, childSize, scale);
            }
            else
            {
                const float offsetInCell = (childSize - AxisValue(pRect->m_Size, axis)) * alignment;
                pRect->SetChildPositionAlongAxis(axis, position + offsetInCell, scale);
            }
            position += childSize * scale + layout.m_Spacing;
        }
    }

    void SetGridChildren(CScene& scene, int entityIndex, const CGridLayoutComponent& grid, int axis,
                         const Vec2& canvasSize)
    {
        const std::vector<int> vChildren = CollectLayoutChildren(scene, entityIndex);
        const int count = static_cast<int>(vChildren.size());
        if (count == 0)
        {
            return;
        }
        if (axis == 0)
        {
            for (int childIndex : vChildren)
            {
                CUiRectTransformComponent* pRect = scene.m_vEntities[childIndex].GetRectTransformComponent();
                pRect->m_AnchorMin = { 0.0f, 1.0f };
                pRect->m_AnchorMax = { 0.0f, 1.0f };
                pRect->m_Size = grid.m_CellSize;
            }
            return;
        }

        const Vec2 size = quark::ui::GetElementSize(scene, entityIndex, canvasSize);
        int cellCountX = 1;
        int cellCountY = 1;
        if (grid.m_Constraint == EUiGridConstraint::FIXED_COLUMN_COUNT)
        {
            cellCountX = std::max(1, grid.m_ConstraintCount);
            if (count > cellCountX)
            {
                cellCountY = count / cellCountX + (count % cellCountX > 0 ? 1 : 0);
            }
        }
        else if (grid.m_Constraint == EUiGridConstraint::FIXED_ROW_COUNT)
        {
            cellCountY = std::max(1, grid.m_ConstraintCount);
            if (count > cellCountY)
            {
                cellCountX = count / cellCountY + (count % cellCountY > 0 ? 1 : 0);
            }
        }
        else
        {
            cellCountX = GridColumnsForWidth(grid, size.x);
            const float stepY = grid.m_CellSize.y + grid.m_Spacing.y;
            cellCountY = stepY <= 0.0f
                ? (1 << 20)
                : std::max(1,
                           static_cast<int>(std::floor(
                               (size.y - PaddingAlongAxis(grid.m_Padding, 1) + grid.m_Spacing.y + 0.001f) / stepY)));
        }

        const int cornerX = static_cast<int>(grid.m_StartCorner) % 2;
        const int cornerY = static_cast<int>(grid.m_StartCorner) / 2;
        int cellsPerMainAxis = 0;
        int actualCellCountX = 0;
        int actualCellCountY = 0;
        if (grid.m_StartAxis == EUiGridStartAxis::HORIZONTAL)
        {
            cellsPerMainAxis = cellCountX;
            actualCellCountX = std::clamp(cellCountX, 1, count);
            actualCellCountY = std::clamp(cellCountY, 1, (count + cellsPerMainAxis - 1) / cellsPerMainAxis);
        }
        else
        {
            cellsPerMainAxis = cellCountY;
            actualCellCountY = std::clamp(cellCountY, 1, count);
            actualCellCountX = std::clamp(cellCountX, 1, (count + cellsPerMainAxis - 1) / cellsPerMainAxis);
        }

        const float requiredX = actualCellCountX * grid.m_CellSize.x + (actualCellCountX - 1) * grid.m_Spacing.x;
        const float requiredY = actualCellCountY * grid.m_CellSize.y + (actualCellCountY - 1) * grid.m_Spacing.y;
        const float startX = StartOffset(grid.m_Padding, grid.m_ChildAlignment, 0, requiredX, size.x);
        const float startY = StartOffset(grid.m_Padding, grid.m_ChildAlignment, 1, requiredY, size.y);

        for (int i = 0; i < count; ++i)
        {
            int positionX = 0;
            int positionY = 0;
            if (grid.m_StartAxis == EUiGridStartAxis::HORIZONTAL)
            {
                positionX = i % cellsPerMainAxis;
                positionY = i / cellsPerMainAxis;
            }
            else
            {
                positionX = i / cellsPerMainAxis;
                positionY = i % cellsPerMainAxis;
            }
            if (cornerX == 1)
            {
                positionX = actualCellCountX - 1 - positionX;
            }
            if (cornerY == 1)
            {
                positionY = actualCellCountY - 1 - positionY;
            }
            CUiRectTransformComponent* pRect = scene.m_vEntities[vChildren[i]].GetRectTransformComponent();
            pRect->SetChildAlongAxis(0, startX + (grid.m_CellSize.x + grid.m_Spacing.x) * positionX, grid.m_CellSize.x,
                                     1.0f);
            pRect->SetChildAlongAxis(1, startY + (grid.m_CellSize.y + grid.m_Spacing.y) * positionY, grid.m_CellSize.y,
                                     1.0f);
        }
    }

    void ApplyAspectRatioFitter(CScene& scene, int entityIndex, const CAspectRatioFitterComponent& fitter, int axis,
                                const Vec2& canvasSize)
    {
        CUiRectTransformComponent* pRect = scene.m_vEntities[entityIndex].GetRectTransformComponent();
        const int parentIndex = ParentIndexOf(scene, entityIndex);
        const Vec2 parentSize =
            parentIndex >= 0 ? quark::ui::GetElementSize(scene, parentIndex, canvasSize) : canvasSize;
        const Rectangle rect = pRect->CalculateLocalRect(parentSize);
        const Vec2 size = { rect.width, rect.height };
        const float ratio = std::max(0.001f, fitter.m_AspectRatio);
        switch (fitter.m_AspectMode)
        {
            case EUiAspectMode::NONE:
                break;
            case EUiAspectMode::WIDTH_CONTROLS_HEIGHT:
                if (axis == 1)
                {
                    pRect->SetSizeWithCurrentAnchors(1, size.x / ratio, parentSize);
                }
                break;
            case EUiAspectMode::HEIGHT_CONTROLS_WIDTH:
                if (axis == 0)
                {
                    pRect->SetSizeWithCurrentAnchors(0, size.y * ratio, parentSize);
                }
                break;
            case EUiAspectMode::FIT_IN_PARENT:
            case EUiAspectMode::ENVELOPE_PARENT:
            {
                pRect->m_AnchorMin = { 0.0f, 0.0f };
                pRect->m_AnchorMax = { 1.0f, 1.0f };
                pRect->m_AnchoredPosition = { 0.0f, 0.0f };
                Vec2 target = parentSize;
                const bool fitInParent = fitter.m_AspectMode == EUiAspectMode::FIT_IN_PARENT;
                if ((parentSize.y * ratio < parentSize.x) == fitInParent)
                {
                    target.x = parentSize.y * ratio;
                }
                else
                {
                    target.y = parentSize.x / ratio;
                }
                pRect->m_Size = { target.x - parentSize.x, target.y - parentSize.y };
                break;
            }
        }
    }

    void ApplyLayoutAlongAxis(CScene& scene, int entityIndex, int axis, const Vec2& canvasSize, int depth)
    {
        if (depth > 64)
        {
            return;
        }
        CEntity& entity = scene.m_vEntities[entityIndex];
        if (CUiRectTransformComponent* pRect = entity.GetRectTransformComponent())
        {
            if (const CContentSizeFitterComponent* pFitter = entity.Get<CContentSizeFitterComponent>();
                pFitter && pFitter->m_Enabled)
            {
                const EUiFitMode fit = axis == 0 ? pFitter->m_HorizontalFit : pFitter->m_VerticalFit;
                if (fit != EUiFitMode::UNCONSTRAINED)
                {
                    const quark::ui::SLayoutSizes sizes =
                        quark::ui::GetLayoutSizes(scene, entityIndex, axis, canvasSize);
                    const int parentIndex = ParentIndexOf(scene, entityIndex);
                    const Vec2 parentSize =
                        parentIndex >= 0 ? quark::ui::GetElementSize(scene, parentIndex, canvasSize) : canvasSize;
                    pRect->SetSizeWithCurrentAnchors(
                        axis, fit == EUiFitMode::MIN_SIZE ? sizes.m_Min : sizes.m_Preferred, parentSize);
                }
            }
            if (const CAspectRatioFitterComponent* pAspect = entity.Get<CAspectRatioFitterComponent>();
                pAspect && pAspect->m_Enabled)
            {
                ApplyAspectRatioFitter(scene, entityIndex, *pAspect, axis, canvasSize);
            }
        }

        SLinearLayout linear;
        if (ReadLinearLayout(entity, linear))
        {
            SetLinearChildrenAlongAxis(scene, entityIndex, linear, axis, canvasSize);
        }
        else if (const CGridLayoutComponent* pGrid = entity.GetGridLayoutComponent(); pGrid && pGrid->m_Enabled)
        {
            SetGridChildren(scene, entityIndex, *pGrid, axis, canvasSize);
        }

        for (int childIndex : scene.GetChildrenIndices(entityIndex))
        {
            ApplyLayoutAlongAxis(scene, childIndex, axis, canvasSize, depth + 1);
        }
    }
} // anonymous

namespace quark::ui
{
    Vec2 GetElementSize(const CScene& scene, int entityIndex, const Vec2& canvasSize)
    {
        if (entityIndex < 0 || entityIndex >= static_cast<int>(scene.m_vEntities.size()))
        {
            return canvasSize;
        }
        const CEntity& entity = scene.m_vEntities[entityIndex];
        if (entity.GetCanvasComponent())
        {
            return canvasSize;
        }
        const int parentIndex = ParentIndexOf(scene, entityIndex);
        const Vec2 parentSize = parentIndex >= 0 ? GetElementSize(scene, parentIndex, canvasSize) : canvasSize;
        const CUiRectTransformComponent* pRect = entity.GetRectTransformComponent();
        if (!pRect)
        {
            return parentSize;
        }
        const Rectangle rect = pRect->CalculateLocalRect(parentSize);
        return { rect.width, rect.height };
    }

    SLayoutSizes GetLayoutSizes(const CScene& scene, int entityIndex, int axis, const Vec2& canvasSize)
    {
        const CEntity& entity = scene.m_vEntities[entityIndex];
        std::vector<SLayoutCandidate> vCandidates;

        if (const CLayoutElementComponent* pElement = entity.Get<CLayoutElementComponent>();
            pElement && pElement->m_Enabled)
        {
            SLayoutCandidate candidate;
            candidate.m_Priority = pElement->m_LayoutPriority;
            candidate.m_Min = axis == 0 ? pElement->m_MinWidth : pElement->m_MinHeight;
            candidate.m_Preferred = axis == 0 ? pElement->m_PreferredWidth : pElement->m_PreferredHeight;
            candidate.m_Flexible = axis == 0 ? pElement->m_FlexibleWidth : pElement->m_FlexibleHeight;
            vCandidates.push_back(candidate);
        }
        if (const CImageComponent* pImage = entity.GetImageComponent(); pImage && pImage->m_Enabled)
        {
            SLayoutCandidate candidate;
            candidate.m_Min = 0.0f;
            const bool hasTexture = pImage->m_TextureLoaded && pImage->m_RuntimeTexture.id != 0;
            candidate.m_Preferred = hasTexture
                ? static_cast<float>(axis == 0 ? pImage->m_RuntimeTexture.width : pImage->m_RuntimeTexture.height)
                : 0.0f;
            vCandidates.push_back(candidate);
        }
        if (const CTextComponent* pText = entity.GetTextComponent(); pText && pText->m_Enabled)
        {
            SLayoutCandidate candidate;
            candidate.m_Min = 0.0f;
            const int canvasIndex = CCanvasSystem::Get().FindCanvasForEntity(scene, entityIndex);
            const CCanvasComponent* pCanvas =
                canvasIndex >= 0 ? scene.m_vEntities[canvasIndex].GetCanvasComponent() : nullptr;
            const bool wrapped = axis == 1 && pText->m_HorizontalOverflow == EUiTextOverflow::WRAP;
            const Vec2 measured = CCanvasSystem::Get().MeasureTextComponent(
                *pText, wrapped ? std::max(1.0f, GetElementSize(scene, entityIndex, canvasSize).x) : 0.0f,
                pCanvas ? pCanvas->m_LayoutScale : 1.0f);
            candidate.m_Preferred = AxisValue(measured, axis);
            vCandidates.push_back(candidate);
        }
        SLinearLayout linear;
        if (ReadLinearLayout(entity, linear))
        {
            const SLayoutSizes sizes = LinearLayoutSizes(scene, entityIndex, linear, axis, canvasSize);
            vCandidates.push_back({ 0, sizes.m_Min, sizes.m_Preferred, sizes.m_Flexible });
        }
        else if (const CGridLayoutComponent* pGrid = entity.GetGridLayoutComponent(); pGrid && pGrid->m_Enabled)
        {
            const SLayoutSizes sizes = GridLayoutSizes(scene, entityIndex, *pGrid, axis, canvasSize);
            vCandidates.push_back({ 0, sizes.m_Min, sizes.m_Preferred, -1.0f });
        }

        SLayoutSizes result;
        int minPriority = std::numeric_limits<int>::min();
        int preferredPriority = std::numeric_limits<int>::min();
        int flexiblePriority = std::numeric_limits<int>::min();
        for (const SLayoutCandidate& candidate : vCandidates)
        {
            ConsiderCandidate(candidate, &SLayoutCandidate::m_Min, minPriority, result.m_Min);
            ConsiderCandidate(candidate, &SLayoutCandidate::m_Preferred, preferredPriority, result.m_Preferred);
            ConsiderCandidate(candidate, &SLayoutCandidate::m_Flexible, flexiblePriority, result.m_Flexible);
        }
        result.m_Preferred = std::max(result.m_Min, result.m_Preferred);
        return result;
    }

    void ApplyCanvasLayout(CScene& scene, int canvasEntityIndex, const Vec2& canvasSize)
    {
        if (canvasEntityIndex < 0 || canvasEntityIndex >= static_cast<int>(scene.m_vEntities.size()))
        {
            return;
        }
        ApplyLayoutAlongAxis(scene, canvasEntityIndex, 0, canvasSize, 0);
        ApplyLayoutAlongAxis(scene, canvasEntityIndex, 1, canvasSize, 0);
    }
} // quark::ui
