#include "engine/canvas_system.h"

#include "assets/texture_metadata_store.h"
#include "editor/editor_state.h"
#include "editor/editor_utils.h"
#include "engine/asset_paths.h"
#include "engine/bitmap_font.h"
#include "engine/localization.h"
#include "engine/transform.h"
#include "engine/ui_clip.h"
#include "engine/ui_font_cache.h"
#include "engine/ui_layout.h"
#include "engine/ui_text.h"
#include "engine/ui_text_editor.h"
#include "models.h"
#include "scripting/script_component.h"
#include "scripting/script_engine.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <limits>
#include <sstream>

namespace
{
    using quark::ui::CUiClip;
    using quark::ui::CUiTextEditor;
    using quark::ui::STextBlock;
    using quark::ui::STextLayout;
    using quark::ui::STextSelection;

    Vec3 WorldToCanvasLocal(const Mat4& canvasWorld, const Vec3& worldPos)
    {
        const Vec3 canvasPos = { canvasWorld.m[12], canvasWorld.m[13], canvasWorld.m[14] };
        const Vec3 diff = worldPos - canvasPos;

        const Vec3 col0 = { canvasWorld.m[0], canvasWorld.m[1], canvasWorld.m[2] };
        const Vec3 col1 = { canvasWorld.m[4], canvasWorld.m[5], canvasWorld.m[6] };
        const Vec3 col2 = { canvasWorld.m[8], canvasWorld.m[9], canvasWorld.m[10] };

        const float scaleX2 = col0.dot(col0);
        const float scaleY2 = col1.dot(col1);
        const float scaleZ2 = col2.dot(col2);

        if (scaleX2 < 1e-12f || scaleY2 < 1e-12f || scaleZ2 < 1e-12f)
        {
            return { 0.0f, 0.0f, 0.0f };
        }

        return Vec3{ diff.dot(col0) / scaleX2, diff.dot(col1) / scaleY2, diff.dot(col2) / scaleZ2 };
    }

    void DrawUiButtonRoundedOutline(Rectangle rec, float roundness, float thick, Color color)
    {
        const float radius = std::clamp(roundness * std::min(rec.width, rec.height) * 0.5f, 0.0f,
                                        std::min(rec.width, rec.height) * 0.5f);
        if (radius <= 0.0f)
        {
            DrawRectangleLinesEx(rec, thick, color);
            return;
        }

        DrawLineEx(Vec2{ rec.x + radius, rec.y }, Vec2{ rec.x + rec.width - radius, rec.y }, thick, color);
        DrawLineEx(Vec2{ rec.x + rec.width, rec.y + radius }, Vec2{ rec.x + rec.width, rec.y + rec.height - radius },
                   thick, color);
        DrawLineEx(Vec2{ rec.x + rec.width - radius, rec.y + rec.height }, Vec2{ rec.x + radius, rec.y + rec.height },
                   thick, color);
        DrawLineEx(Vec2{ rec.x, rec.y + rec.height - radius }, Vec2{ rec.x, rec.y + radius }, thick, color);

        auto drawCornerArc = [&](Vec2 center, float startAngle, float endAngle)
        {
            constexpr int kSegments = 8;
            Vec2 last = Vec2{ center.x + std::cos(startAngle * DEG2RAD) * radius,
                              center.y + std::sin(startAngle * DEG2RAD) * radius };
            for (int i = 1; i <= kSegments; ++i)
            {
                const float a = (startAngle + (endAngle - startAngle) * static_cast<float>(i) / kSegments) * DEG2RAD;
                const Vec2 cur = Vec2{ center.x + std::cos(a) * radius, center.y + std::sin(a) * radius };
                DrawLineEx(last, cur, thick, color);
                last = cur;
            }
        };

        drawCornerArc(Vec2{ rec.x + radius, rec.y + radius }, 180.0f, 270.0f);
        drawCornerArc(Vec2{ rec.x + rec.width - radius, rec.y + radius }, 270.0f, 360.0f);
        drawCornerArc(Vec2{ rec.x + rec.width - radius, rec.y + rec.height - radius }, 0.0f, 90.0f);
        drawCornerArc(Vec2{ rec.x + radius, rec.y + rec.height - radius }, 90.0f, 180.0f);
    }

    int FindEntityIndexById(const CScene& scene, int id)
    {
        return scene.FindEntityIndexById(id);
    }

    Ray ScreenToWorldRay(const quark::ui::SUiViewport& viewport, const Vec2& mouse, const Camera3D& camera)
    {
        if (viewport.m_WindowSize.x <= 0.0f || viewport.m_WindowSize.y <= 0.0f)
        {
            return Ray{ camera.position, { 0.0f, 0.0f, 1.0f } };
        }

        const Vec2 localPos = { mouse.x - viewport.m_WindowPos.x, mouse.y - viewport.m_WindowPos.y };
        return GetScreenToWorldRayEx(localPos, camera, static_cast<int>(viewport.m_WindowSize.x),
                                     static_cast<int>(viewport.m_WindowSize.y));
    }

    int ParentIndexOf(const CScene& scene, int entityIndex)
    {
        if (entityIndex < 0 || entityIndex >= static_cast<int>(scene.m_vEntities.size()))
        {
            return -1;
        }
        const int parentId = scene.m_vEntities[entityIndex].m_ParentId;
        if (parentId < 0)
        {
            return -1;
        }
        return parentId < static_cast<int>(scene.m_vEntities.size()) ? parentId : FindEntityIndexById(scene, parentId);
    }

    const SUiSelectable* FindSelectable(const CEntity& entity)
    {
        if (const CButtonComponent* pButton = entity.GetButtonComponent(); pButton && pButton->m_Enabled)
        {
            return &pButton->m_Selectable;
        }
        if (const CSliderComponent* pSlider = entity.GetSliderComponent(); pSlider && pSlider->m_Enabled)
        {
            return &pSlider->m_Selectable;
        }
        if (const CToggleComponent* pToggle = entity.GetToggleComponent(); pToggle && pToggle->m_Enabled)
        {
            return &pToggle->m_Selectable;
        }
        if (const CInputFieldComponent* pField = entity.Get<CInputFieldComponent>(); pField && pField->m_Enabled)
        {
            return &pField->m_Selectable;
        }
        if (const CDropdownComponent* pDropdown = entity.Get<CDropdownComponent>(); pDropdown && pDropdown->m_Enabled)
        {
            return &pDropdown->m_Selectable;
        }
        return nullptr;
    }

    SUiSelectable* FindSelectable(CEntity& entity)
    {
        return const_cast<SUiSelectable*>(FindSelectable(static_cast<const CEntity&>(entity)));
    }

    SUiSelectable* FindAnySelectable(CEntity& entity, bool& outEnabled)
    {
        if (CButtonComponent* pButton = entity.GetButtonComponent())
        {
            outEnabled = pButton->m_Enabled;
            return &pButton->m_Selectable;
        }
        if (CSliderComponent* pSlider = entity.GetSliderComponent())
        {
            outEnabled = pSlider->m_Enabled;
            return &pSlider->m_Selectable;
        }
        if (CToggleComponent* pToggle = entity.GetToggleComponent())
        {
            outEnabled = pToggle->m_Enabled;
            return &pToggle->m_Selectable;
        }
        if (CInputFieldComponent* pField = entity.Get<CInputFieldComponent>())
        {
            outEnabled = pField->m_Enabled;
            return &pField->m_Selectable;
        }
        if (CDropdownComponent* pDropdown = entity.Get<CDropdownComponent>())
        {
            outEnabled = pDropdown->m_Enabled;
            return &pDropdown->m_Selectable;
        }
        outEnabled = false;
        return nullptr;
    }

    bool IsEventHandler(const CEntity& entity)
    {
        if (FindSelectable(entity))
        {
            return true;
        }
        if (const CEventTriggerComponent* pTrigger = entity.Get<CEventTriggerComponent>();
            pTrigger && pTrigger->m_Enabled)
        {
            return true;
        }
        const CScrollViewComponent* pScroll = entity.GetScrollViewComponent();
        return pScroll && pScroll->m_Enabled;
    }

    int FindEventHandlerIndex(const CScene& scene, int hitIndex)
    {
        int current = hitIndex;
        int depth = 0;
        while (current >= 0 && current < static_cast<int>(scene.m_vEntities.size()) && depth++ < 64)
        {
            const CEntity& entity = scene.m_vEntities[current];
            if (IsEventHandler(entity))
            {
                return current;
            }
            if (entity.GetCanvasComponent())
            {
                break;
            }
            current = ParentIndexOf(scene, current);
        }
        return -1;
    }

    bool IsWithin(const CScene& scene, int entityIndex, int ancestorIndex)
    {
        for (int depth = 0; entityIndex >= 0 && depth < 64; ++depth)
        {
            if (entityIndex == ancestorIndex)
            {
                return true;
            }
            entityIndex = ParentIndexOf(scene, entityIndex);
        }
        return false;
    }

    int FindTemplateIndex(const CScene& scene, int entityIndex)
    {
        int ancestorIndex = entityIndex;
        for (int depth = 0; ancestorIndex >= 0 && depth < 64; ++depth)
        {
            const CDropdownComponent* pDropdown = scene.m_vEntities[ancestorIndex].Get<CDropdownComponent>();
            const int templateIndex = pDropdown ? FindEntityIndexById(scene, pDropdown->m_TemplateId) : -1;
            if (templateIndex >= 0 && IsWithin(scene, entityIndex, templateIndex))
            {
                return templateIndex;
            }
            ancestorIndex = ParentIndexOf(scene, ancestorIndex);
        }
        return -1;
    }

    CInputFieldComponent* FindOwningInputField(CScene& scene, int entityIndex)
    {
        const int entityId = scene.m_vEntities[entityIndex].m_Id;
        int ancestorIndex = ParentIndexOf(scene, entityIndex);
        for (int depth = 0; ancestorIndex >= 0 && depth < 64; ++depth)
        {
            CInputFieldComponent* pField = scene.m_vEntities[ancestorIndex].Get<CInputFieldComponent>();
            if (pField && (pField->m_TextId == entityId || pField->m_PlaceholderId == entityId))
            {
                return pField;
            }
            ancestorIndex = ParentIndexOf(scene, ancestorIndex);
        }
        return nullptr;
    }

    bool IsKeyTyped(KeyboardKey key)
    {
        return IsKeyPressed(key) || IsKeyPressedRepeat(key);
    }

    SUiGraphicRuntime* FindGraphicRuntime(CEntity& entity)
    {
        if (CImageComponent* pImage = entity.GetImageComponent())
        {
            return &pImage->m_Runtime;
        }
        if (CTextComponent* pText = entity.GetTextComponent())
        {
            return &pText->m_Runtime;
        }
        if (CPanelComponent* pPanel = entity.GetPanelComponent())
        {
            return &pPanel->m_Runtime;
        }
        return nullptr;
    }

    bool IsRaycastGraphic(const CEntity& entity, std::array<float, 4>& aOutPadding)
    {
        aOutPadding = {};
        if (const CImageComponent* pImage = entity.GetImageComponent();
            pImage && pImage->m_Enabled && pImage->m_RaycastTarget)
        {
            aOutPadding = pImage->m_aRaycastPadding;
            return true;
        }
        if (const CPanelComponent* pPanel = entity.GetPanelComponent();
            pPanel && pPanel->m_Enabled && pPanel->m_RaycastTarget)
        {
            return true;
        }
        if (const CTextComponent* pText = entity.GetTextComponent();
            pText && pText->m_Enabled && pText->m_RaycastTarget)
        {
            return true;
        }
        if (const CScrollViewComponent* pScroll = entity.GetScrollViewComponent();
            pScroll && pScroll->m_Enabled && pScroll->m_RaycastTarget)
        {
            return true;
        }
        const CProgressBarComponent* pProgress = entity.GetProgressBarComponent();
        return pProgress && pProgress->m_Enabled && pProgress->m_RaycastTarget;
    }

    bool SameColor(const Color& first, const Color& second)
    {
        return first.r == second.r && first.g == second.g && first.b == second.b && first.a == second.a;
    }

    Color MultiplyColor(const Color& first, const Color& second)
    {
        return { static_cast<unsigned char>(static_cast<int>(first.r) * second.r / 255),
                 static_cast<unsigned char>(static_cast<int>(first.g) * second.g / 255),
                 static_cast<unsigned char>(static_cast<int>(first.b) * second.b / 255),
                 static_cast<unsigned char>(static_cast<int>(first.a) * second.a / 255) };
    }

    Color ScaleColor(const Color& color, float multiplier)
    {
        const auto scaleChannel = [multiplier](unsigned char channel)
        {
            return static_cast<unsigned char>(std::clamp(std::lround(channel * multiplier), 0l, 255l));
        };
        return { scaleChannel(color.r), scaleChannel(color.g), scaleChannel(color.b), scaleChannel(color.a) };
    }

    Color SelectionStateColor(const SUiColorBlock& colors, EUiSelectionState state)
    {
        switch (state)
        {
            case EUiSelectionState::NORMAL:
                return colors.m_NormalColor;
            case EUiSelectionState::HIGHLIGHTED:
                return colors.m_HighlightedColor;
            case EUiSelectionState::PRESSED:
                return colors.m_PressedColor;
            case EUiSelectionState::SELECTED:
                return colors.m_SelectedColor;
            case EUiSelectionState::DISABLED:
                return colors.m_DisabledColor;
        }
        return colors.m_NormalColor;
    }

    const std::string& SelectionStateSprite(const SUiSpriteState& sprites, EUiSelectionState state)
    {
        static const std::string s_EmptySprite;
        switch (state)
        {
            case EUiSelectionState::NORMAL:
                return s_EmptySprite;
            case EUiSelectionState::HIGHLIGHTED:
                return sprites.m_HighlightedSprite;
            case EUiSelectionState::PRESSED:
                return sprites.m_PressedSprite;
            case EUiSelectionState::SELECTED:
                return sprites.m_SelectedSprite;
            case EUiSelectionState::DISABLED:
                return sprites.m_DisabledSprite;
        }
        return s_EmptySprite;
    }

    const std::string& SelectionStateTrigger(const SUiAnimationTriggers& triggers, EUiSelectionState state)
    {
        switch (state)
        {
            case EUiSelectionState::NORMAL:
                return triggers.m_NormalTrigger;
            case EUiSelectionState::HIGHLIGHTED:
                return triggers.m_HighlightedTrigger;
            case EUiSelectionState::PRESSED:
                return triggers.m_PressedTrigger;
            case EUiSelectionState::SELECTED:
                return triggers.m_SelectedTrigger;
            case EUiSelectionState::DISABLED:
                return triggers.m_DisabledTrigger;
        }
        return triggers.m_NormalTrigger;
    }

    void SendAnimationTrigger(CEntity& entity, const std::string& trigger)
    {
        CScriptComponent* pScript = entity.GetScriptComponent();
        if (trigger.empty() || !pScript || !pScript->m_Enabled || !pScript->m_pInstance)
        {
            return;
        }
        quark::script::CScriptCallGuard::Run(pScript->m_pInstance, "OnUIEvent",
                                             [&]()
                                             {
                                                 pScript->m_pInstance->OnUIEvent("animation", trigger);
                                             });
    }

    void ApplySelectableTransition(CScene& scene, SUiSelectable& selectable, EUiSelectionState state, double now)
    {
        const int targetIndex = FindEntityIndexById(scene, selectable.m_TargetGraphicId);
        SUiGraphicRuntime* pRuntime = targetIndex >= 0 ? FindGraphicRuntime(scene.m_vEntities[targetIndex]) : nullptr;
        if (pRuntime)
        {
            const Color targetColor = selectable.m_Transition == EUiTransition::COLOR_TINT
                ? ScaleColor(SelectionStateColor(selectable.m_Colors, state), selectable.m_Colors.m_ColorMultiplier)
                : WHITE;
            if (!SameColor(pRuntime->m_ColorTween.m_To, targetColor))
            {
                const float duration = selectable.m_StateApplied ? selectable.m_Colors.m_FadeDuration : 0.0f;
                pRuntime->m_ColorTween.Start(targetColor, duration, now);
            }
            pRuntime->m_OverrideSprite = selectable.m_Transition == EUiTransition::SPRITE_SWAP
                ? SelectionStateSprite(selectable.m_SpriteState, state)
                : std::string();
        }
        selectable.m_AppliedState = state;
        selectable.m_StateApplied = true;
    }

    void ClearSelectableTransition(CScene& scene, SUiSelectable& selectable, double now)
    {
        if (!selectable.m_StateApplied)
        {
            return;
        }
        const int targetIndex = FindEntityIndexById(scene, selectable.m_TargetGraphicId);
        if (SUiGraphicRuntime* pRuntime =
                targetIndex >= 0 ? FindGraphicRuntime(scene.m_vEntities[targetIndex]) : nullptr)
        {
            pRuntime->m_ColorTween.Start(WHITE, 0.0f, now);
            pRuntime->m_OverrideSprite.clear();
        }
        selectable.m_IsPointerInside = false;
        selectable.m_IsPointerDown = false;
        selectable.m_StateApplied = false;
    }

    int SliderAxis(EUiSliderDirection direction)
    {
        return direction == EUiSliderDirection::LEFT_TO_RIGHT || direction == EUiSliderDirection::RIGHT_TO_LEFT ? 0 : 1;
    }

    bool IsSliderReversed(EUiSliderDirection direction)
    {
        return direction == EUiSliderDirection::RIGHT_TO_LEFT || direction == EUiSliderDirection::TOP_TO_BOTTOM;
    }

    float AxisValue(const Vec2& value, int axis)
    {
        return axis == 0 ? value.x : value.y;
    }

    void SetAxisValue(Vec2& value, int axis, float axisValue)
    {
        if (axis == 0)
        {
            value.x = axisValue;
        }
        else
        {
            value.y = axisValue;
        }
    }

    float SliderStepSize(const CSliderComponent& slider)
    {
        return slider.m_WholeNumbers ? 1.0f : (slider.m_MaxValue - slider.m_MinValue) * 0.1f;
    }

    CTextComponent* FindText(CScene& scene, int entityId)
    {
        const int entityIndex = FindEntityIndexById(scene, entityId);
        return entityIndex >= 0 ? scene.m_vEntities[entityIndex].GetTextComponent() : nullptr;
    }

    CImageComponent* FindImage(CScene& scene, int entityId)
    {
        const int entityIndex = FindEntityIndexById(scene, entityId);
        return entityIndex >= 0 ? scene.m_vEntities[entityIndex].GetImageComponent() : nullptr;
    }

    void ShowOption(CTextComponent* pText, CImageComponent* pImage, const SUiDropdownOption& option)
    {
        if (pText)
        {
            pText->m_Text = option.m_Text;
            pText->m_LocalizationKey.clear();
        }
        if (pImage)
        {
            pImage->m_SourceTexture = option.m_Sprite;
            pImage->m_Enabled = !option.m_Sprite.empty();
        }
    }

    void UpdateDrivenGraphics(CScene& scene, int elementIndex)
    {
        const CEntity& entity = scene.m_vEntities[elementIndex];
        if (const CInputFieldComponent* pField = entity.Get<CInputFieldComponent>())
        {
            ShowOption(FindText(scene, pField->m_TextId), nullptr, { CUiTextEditor::GetDisplayText(*pField), "" });
        }
        if (const CDropdownComponent* pDropdown = entity.Get<CDropdownComponent>())
        {
            const size_t value = static_cast<size_t>(pDropdown->ClampValue(pDropdown->m_Value));
            ShowOption(FindText(scene, pDropdown->m_CaptionTextId), FindImage(scene, pDropdown->m_CaptionImageId),
                       value < pDropdown->m_vOptions.size() ? pDropdown->m_vOptions[value] : SUiDropdownOption{});
        }
    }

    Rectangle IntersectRectangles(const Rectangle& first, const Rectangle& second)
    {
        const float minX = std::max(first.x, second.x);
        const float minY = std::max(first.y, second.y);
        const float maxX = std::min(first.x + first.width, second.x + second.width);
        const float maxY = std::min(first.y + first.height, second.y + second.height);
        return { minX, minY, std::max(0.0f, maxX - minX), std::max(0.0f, maxY - minY) };
    }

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

    bool TransformCanvasPointToLocal(const Mat4& transform, const Vec2& point, Vec2& outLocalPoint)
    {
        const float matrixA = transform.m[0];
        const float matrixB = transform.m[4];
        const float matrixC = transform.m[1];
        const float matrixD = transform.m[5];
        const float determinant = matrixA * matrixD - matrixB * matrixC;
        if (std::fabs(determinant) <= 1e-8f)
        {
            return false;
        }

        const float deltaX = point.x - transform.m[12];
        const float deltaY = point.y - transform.m[13];
        const float inverseDeterminant = 1.0f / determinant;
        outLocalPoint = { (matrixD * deltaX - matrixB * deltaY) * inverseDeterminant,
                          (matrixA * deltaY - matrixC * deltaX) * inverseDeterminant };
        return true;
    }

    Vec2 TransformCanvasPointToScreen(const Mat4& transform, const Vec2& point, float canvasHeight, float originX,
                                      float originY)
    {
        const Vec3 transformed = transform * Vec3{ point.x, point.y, 0.0f };
        return { originX + transformed.x, originY + canvasHeight - transformed.y };
    }

    Rectangle TransformCanvasRectToScreenBounds(const Mat4& transform, const Rectangle& rect, float canvasHeight,
                                                float originX, float originY)
    {
        const Vec2 aCorners[4] = {
            TransformCanvasPointToScreen(transform, { 0.0f, 0.0f }, canvasHeight, originX, originY),
            TransformCanvasPointToScreen(transform, { rect.width, 0.0f }, canvasHeight, originX, originY),
            TransformCanvasPointToScreen(transform, { rect.width, rect.height }, canvasHeight, originX, originY),
            TransformCanvasPointToScreen(transform, { 0.0f, rect.height }, canvasHeight, originX, originY)
        };
        float minX = aCorners[0].x;
        float minY = aCorners[0].y;
        float maxX = aCorners[0].x;
        float maxY = aCorners[0].y;
        for (int cornerIndex = 1; cornerIndex < 4; ++cornerIndex)
        {
            minX = std::min(minX, aCorners[cornerIndex].x);
            minY = std::min(minY, aCorners[cornerIndex].y);
            maxX = std::max(maxX, aCorners[cornerIndex].x);
            maxY = std::max(maxY, aCorners[cornerIndex].y);
        }

        return { minX, minY, maxX - minX, maxY - minY };
    }

    Rectangle TransformCanvasRectToCanvasBounds(const Mat4& transform, const Rectangle& rect, float canvasHeight)
    {
        Rectangle bounds = TransformCanvasRectToScreenBounds(transform, rect, canvasHeight, 0.0f, 0.0f);
        bounds.y = canvasHeight - bounds.y - bounds.height;
        return bounds;
    }

    constexpr float MIN_ROUNDED_RADIUS = 2.0f;

    bool IsCanvasAxisAligned(const Mat4& transform)
    {
        return std::fabs(transform.m[1]) <= 1e-5f && std::fabs(transform.m[4]) <= 1e-5f && transform.m[0] > 0.0f &&
            transform.m[5] > 0.0f;
    }

    bool NeedsCanvasQuad(const Mat4& transform)
    {
        const float dot = transform.m[0] * transform.m[4] + transform.m[1] * transform.m[5];
        const float cross = transform.m[0] * transform.m[5] - transform.m[1] * transform.m[4];
        const float lengths = std::sqrt(transform.m[0] * transform.m[0] + transform.m[1] * transform.m[1]) *
            std::sqrt(transform.m[4] * transform.m[4] + transform.m[5] * transform.m[5]);
        return cross <= 0.0f || std::fabs(dot) > 1e-4f * lengths;
    }

    Rectangle SnapScreenBounds(const Vec2* pCorners)
    {
        float minX = pCorners[0].x;
        float minY = pCorners[0].y;
        float maxX = pCorners[0].x;
        float maxY = pCorners[0].y;
        for (int cornerIndex = 1; cornerIndex < 4; ++cornerIndex)
        {
            minX = std::min(minX, pCorners[cornerIndex].x);
            minY = std::min(minY, pCorners[cornerIndex].y);
            maxX = std::max(maxX, pCorners[cornerIndex].x);
            maxY = std::max(maxY, pCorners[cornerIndex].y);
        }
        const float width = maxX > minX ? std::max(1.0f, std::round(maxX - minX)) : 0.0f;
        const float height = maxY > minY ? std::max(1.0f, std::round(maxY - minY)) : 0.0f;
        const float left = std::round((minX + maxX - width) * 0.5f);
        const float top = std::round((minY + maxY - height) * 0.5f);
        return { left, top, width, height };
    }

    float RoundedRadius(const Rectangle& bounds, float roundness)
    {
        return std::clamp(roundness, 0.0f, 1.0f) * std::min(bounds.width, bounds.height) * 0.5f;
    }

    void DrawCanvasRect(const Mat4& transform, const Rectangle& rect, float canvasHeight, float originX, float originY,
                        Color color, bool rounded = false, float roundness = 0.0f, bool pixelPerfect = false)
    {
        Vec2 aCorners[4] = {
            TransformCanvasPointToScreen(transform, { 0.0f, 0.0f }, canvasHeight, originX, originY),
            TransformCanvasPointToScreen(transform, { rect.width, 0.0f }, canvasHeight, originX, originY),
            TransformCanvasPointToScreen(transform, { rect.width, rect.height }, canvasHeight, originX, originY),
            TransformCanvasPointToScreen(transform, { 0.0f, rect.height }, canvasHeight, originX, originY)
        };
        if (pixelPerfect)
        {
            for (Vec2& corner : aCorners)
            {
                corner.x = std::round(corner.x);
                corner.y = std::round(corner.y);
            }
        }
        const bool axisAligned = std::fabs(transform.m[1]) <= 1e-5f && std::fabs(transform.m[4]) <= 1e-5f;

        if (axisAligned)
        {
            const Rectangle bounds = SnapScreenBounds(aCorners);
            if (rounded && RoundedRadius(bounds, roundness) >= MIN_ROUNDED_RADIUS)
            {
                DrawRectangleRounded(bounds, roundness, 4, color);
            }
            else
            {
                DrawRectangleRec(bounds, color);
            }
            return;
        }

        DrawTriangle(aCorners[0], aCorners[1], aCorners[2], color);
        DrawTriangle(aCorners[0], aCorners[2], aCorners[3], color);
    }

    void DrawCanvasRectOutline(const Mat4& transform, const Rectangle& rect, float canvasHeight, float originX,
                               float originY, float thickness, Color color, bool rounded = false,
                               bool pixelPerfect = false)
    {
        Vec2 aCorners[4] = {
            TransformCanvasPointToScreen(transform, { 0.0f, 0.0f }, canvasHeight, originX, originY),
            TransformCanvasPointToScreen(transform, { rect.width, 0.0f }, canvasHeight, originX, originY),
            TransformCanvasPointToScreen(transform, { rect.width, rect.height }, canvasHeight, originX, originY),
            TransformCanvasPointToScreen(transform, { 0.0f, rect.height }, canvasHeight, originX, originY)
        };
        if (pixelPerfect)
        {
            for (Vec2& corner : aCorners)
            {
                corner.x = std::round(corner.x);
                corner.y = std::round(corner.y);
            }
        }
        const bool axisAligned = std::fabs(transform.m[1]) <= 1e-5f && std::fabs(transform.m[4]) <= 1e-5f;

        if (axisAligned)
        {
            const Rectangle bounds = SnapScreenBounds(aCorners);
            const float stroke =
                std::min(std::max(1.0f, std::floor(thickness + 0.25f)), std::min(bounds.width, bounds.height) * 0.5f);
            if (stroke <= 0.0f)
            {
                return;
            }
            if (rounded && RoundedRadius(bounds, 0.2f) >= MIN_ROUNDED_RADIUS)
            {
                const float inset = stroke * 0.5f;
                DrawUiButtonRoundedOutline(
                    Rectangle{ bounds.x + inset, bounds.y + inset, bounds.width - stroke, bounds.height - stroke },
                    0.2f, stroke, color);
                return;
            }
            DrawRectangleRec({ bounds.x, bounds.y, bounds.width, stroke }, color);
            DrawRectangleRec({ bounds.x, bounds.y + bounds.height - stroke, bounds.width, stroke }, color);
            DrawRectangleRec({ bounds.x, bounds.y + stroke, stroke, bounds.height - stroke * 2.0f }, color);
            DrawRectangleRec(
                { bounds.x + bounds.width - stroke, bounds.y + stroke, stroke, bounds.height - stroke * 2.0f }, color);
            return;
        }

        for (int cornerIndex = 0; cornerIndex < 4; ++cornerIndex)
        {
            DrawLineEx(aCorners[cornerIndex], aCorners[(cornerIndex + 1) % 4], thickness, color);
        }
    }

    bool EnsureUiTexture(Texture2D& runtimeTexture, bool& textureLoaded, std::string& loadedTexturePath,
                         const std::string& texturePath)
    {
        if (loadedTexturePath == texturePath)
        {
            return textureLoaded && runtimeTexture.id != 0;
        }

        if (runtimeTexture.id != 0)
        {
            UnloadTexture(runtimeTexture);
            runtimeTexture = {};
        }
        textureLoaded = false;
        loadedTexturePath = texturePath;
        if (texturePath.empty())
        {
            return false;
        }

        runtimeTexture = LoadTexture(texturePath.c_str());
        if (runtimeTexture.id == 0)
        {
            TraceLog(LogLevel::Error, "UI",
                     TextFormat("[Canvas UI] Failed to load image texture: %s", texturePath.c_str()));
            return false;
        }
        STextureMeta meta;
        if (CTextureMetadataStore::Load(texturePath, meta))
        {
            CTextureMetadataStore::ApplyToTexture(runtimeTexture, meta);
        }

        textureLoaded = true;
        return true;
    }

    void DrawCanvasTextureRegion(const Mat4& transform, float localX, float localY, float localWidth, float localHeight,
                                 float canvasHeight, float originX, float originY, const Texture2D& texture,
                                 const Rectangle& source, Color tint, bool pixelPerfect)
    {
        if (texture.id == 0 || localWidth <= 0.0f || localHeight <= 0.0f || source.width <= 0.0f ||
            source.height <= 0.0f)
        {
            return;
        }

        const float scaleX = std::sqrt(transform.m[0] * transform.m[0] + transform.m[1] * transform.m[1]);
        const float scaleY = std::sqrt(transform.m[4] * transform.m[4] + transform.m[5] * transform.m[5]);
        if (scaleX <= 0.000001f || scaleY <= 0.000001f)
        {
            return;
        }

        if (NeedsCanvasQuad(transform))
        {
            const auto toScreen = [&](float x, float y)
            {
                return TransformCanvasPointToScreen(transform, { x, y }, canvasHeight, originX, originY);
            };
            const float textureWidth = static_cast<float>(texture.width);
            const float textureHeight = static_cast<float>(texture.height);
            const float left = source.x / textureWidth;
            const float right = (source.x + source.width) / textureWidth;
            const float top = source.y / textureHeight;
            const float bottom = (source.y + source.height) / textureHeight;
            const Vec2 aPositions[4] = { toScreen(localX, localY + localHeight), toScreen(localX, localY),
                                         toScreen(localX + localWidth, localY),
                                         toScreen(localX + localWidth, localY + localHeight) };
            const Vec2 aTexCoords[4] = { { left, top }, { left, bottom }, { right, bottom }, { right, top } };
            DrawTextureQuad(texture, aPositions, aTexCoords, tint);
            return;
        }

        const Vec2 localCenter = { localX + localWidth * 0.5f, localY + localHeight * 0.5f };
        Vec2 screenCenter = TransformCanvasPointToScreen(transform, localCenter, canvasHeight, originX, originY);
        if (pixelPerfect)
        {
            screenCenter.x = std::round(screenCenter.x);
            screenCenter.y = std::round(screenCenter.y);
        }

        const float screenWidth = localWidth * scaleX;
        const float screenHeight = localHeight * scaleY;
        const Rectangle destination = { screenCenter.x, screenCenter.y, screenWidth, screenHeight };
        const Vec2 rotationPivot = { screenWidth * 0.5f, screenHeight * 0.5f };
        const float rotation = std::atan2(-transform.m[1], transform.m[0]) / DEG2RAD;
        DrawTexturePro(texture, source, destination, rotationPivot, rotation, tint);
    }

    struct SImageDrawDesc
    {
        EUiImageType m_ImageType = EUiImageType::SIMPLE;
        bool m_PreserveAspect = false;
        std::array<float, 4> m_aBorder = {};
        bool m_FillCenter = true;
        float m_PixelsPerUnitMultiplier = 1.0f;
        EUiFillMethod m_FillMethod = EUiFillMethod::HORIZONTAL;
        int m_FillOrigin = 0;
        bool m_FillClockwise = true;
        float m_FillAmount = 1.0f;
    };

    struct SEffectPass
    {
        Vec2 m_Offset = { 0.0f, 0.0f };
        Color m_Color = { 0, 0, 0, 255 };
    };

    constexpr int BUILTIN_SPRITE_SIZE = 32;
    constexpr float BUILTIN_SPRITE_BORDER = 10.0f;

    bool IsBuiltinSpriteName(const std::string& name)
    {
        return name == "UISprite" || name == "Background" || name == "Knob" || name == "Checkmark" ||
            name == "UIMask" || name == "UIWhite" || name == "DropdownArrow";
    }

    std::array<float, 4> BuiltinSpriteBorder(const std::string& name)
    {
        if (name == "UISprite" || name == "Background" || name == "UIMask")
        {
            return { BUILTIN_SPRITE_BORDER, BUILTIN_SPRITE_BORDER, BUILTIN_SPRITE_BORDER, BUILTIN_SPRITE_BORDER };
        }
        return {};
    }

    float EdgeCoverage(float distance)
    {
        return std::clamp(0.5f - distance, 0.0f, 1.0f);
    }

    float RoundedBoxDistance(float x, float y, float halfExtent, float radius)
    {
        const float qx = std::fabs(x) - (halfExtent - radius);
        const float qy = std::fabs(y) - (halfExtent - radius);
        const float outsideX = std::max(qx, 0.0f);
        const float outsideY = std::max(qy, 0.0f);
        return std::sqrt(outsideX * outsideX + outsideY * outsideY) + std::min(std::max(qx, qy), 0.0f) - radius;
    }

    float SegmentDistance(float x, float y, float startX, float startY, float endX, float endY)
    {
        const float segmentX = endX - startX;
        const float segmentY = endY - startY;
        const float offsetX = x - startX;
        const float offsetY = y - startY;
        const float lengthSquared = segmentX * segmentX + segmentY * segmentY;
        const float t = lengthSquared > 0.0f
            ? std::clamp((offsetX * segmentX + offsetY * segmentY) / lengthSquared, 0.0f, 1.0f)
            : 0.0f;
        const float deltaX = offsetX - segmentX * t;
        const float deltaY = offsetY - segmentY * t;
        return std::sqrt(deltaX * deltaX + deltaY * deltaY);
    }

    constexpr int BUILTIN_SPRITE_HIGH_RESOLUTION_SCALE = 4;
    constexpr float BUILTIN_SPRITE_HIGH_RESOLUTION_THRESHOLD = 48.0f;

    bool HasHighResolutionBuiltinSprite(const std::string& name)
    {
        return name == "Knob" || name == "Checkmark" || name == "DropdownArrow";
    }

    Color BuiltinSpritePixel(const std::string& name, float x, float y, float texelsPerUnit)
    {
        if (name == "UIWhite")
        {
            return WHITE;
        }
        const auto toByte = [](float value)
        {
            return static_cast<unsigned char>(std::clamp(std::lround(value), 0l, 255l));
        };
        const auto coverage = [texelsPerUnit](float distance)
        {
            return EdgeCoverage(distance * texelsPerUnit);
        };
        if (name == "Checkmark")
        {
            const float distance = std::min(SegmentDistance(x, y, 6.5f, 16.5f, 13.5f, 23.0f),
                                            SegmentDistance(x, y, 13.5f, 23.0f, 26.0f, 9.0f)) -
                2.0f;
            return { 255, 255, 255, toByte(coverage(distance) * 255.0f) };
        }

        if (name == "DropdownArrow")
        {
            const float distance = std::min(SegmentDistance(x, y, 9.0f, 13.0f, 16.0f, 20.0f),
                                            SegmentDistance(x, y, 16.0f, 20.0f, 23.0f, 13.0f)) -
                1.6f;
            return { 255, 255, 255, toByte(coverage(distance) * 255.0f) };
        }

        const float half = static_cast<float>(BUILTIN_SPRITE_SIZE) * 0.5f;
        const float centeredX = x - half;
        const float centeredY = y - half;
        float distance = 0.0f;
        float edgeValue = 255.0f;
        float fillValue = 255.0f;
        if (name == "Knob")
        {
            distance = std::sqrt(centeredX * centeredX + centeredY * centeredY) - (half - 0.5f);
            edgeValue = 92.0f;
        }
        else
        {
            distance = RoundedBoxDistance(centeredX, centeredY, half - 0.5f, 5.0f);
            if (name == "UISprite")
            {
                fillValue = 149.0f;
            }
        }
        const float inner = coverage(distance + 1.5f);
        const unsigned char value = toByte(edgeValue + (fillValue - edgeValue) * inner);
        return { value, value, value, toByte(coverage(distance) * 255.0f) };
    }

    Texture2D CreateBuiltinSpriteTexture(const std::string& name, bool highResolution)
    {
        const int resolution = highResolution && HasHighResolutionBuiltinSprite(name)
            ? BUILTIN_SPRITE_SIZE * BUILTIN_SPRITE_HIGH_RESOLUTION_SCALE
            : BUILTIN_SPRITE_SIZE;
        const float unitsPerTexel = static_cast<float>(BUILTIN_SPRITE_SIZE) / static_cast<float>(resolution);
        Image image = GenImageColor(resolution, resolution, Color{ 0, 0, 0, 0 });
        for (int y = 0; y < resolution; ++y)
        {
            for (int x = 0; x < resolution; ++x)
            {
                ImageDrawPixel(&image, x, y,
                               BuiltinSpritePixel(name, (static_cast<float>(x) + 0.5f) * unitsPerTexel,
                                                  (static_cast<float>(y) + 0.5f) * unitsPerTexel,
                                                  1.0f / unitsPerTexel));
            }
        }
        Texture2D texture = LoadTextureFromImage(image);
        UnloadImage(image);
        if (texture.id != 0)
        {
            SetTextureFilter(texture, TEXTURE_FILTER_BILINEAR);
        }
        return texture;
    }

    Vec2 RadialBoundaryPoint(const Vec2& pivot, float angle)
    {
        const float directionX = std::cos(angle * DEG2RAD);
        const float directionY = std::sin(angle * DEG2RAD);
        float distance = std::numeric_limits<float>::max();
        if (directionX > 0.000001f)
        {
            distance = std::min(distance, (1.0f - pivot.x) / directionX);
        }
        else if (directionX < -0.000001f)
        {
            distance = std::min(distance, -pivot.x / directionX);
        }
        if (directionY > 0.000001f)
        {
            distance = std::min(distance, (1.0f - pivot.y) / directionY);
        }
        else if (directionY < -0.000001f)
        {
            distance = std::min(distance, -pivot.y / directionY);
        }
        return { std::clamp(pivot.x + directionX * distance, 0.0f, 1.0f),
                 std::clamp(pivot.y + directionY * distance, 0.0f, 1.0f) };
    }

    void DrawRadialFill(const Mat4& transform, const Rectangle& content, float canvasHeight, float originX,
                        float originY, const Texture2D& texture, const Rectangle& source, Color tint,
                        const SImageDrawDesc& desc)
    {
        float range = 360.0f;
        float lowerBound = -90.0f;
        Vec2 pivot = { 0.5f, 0.5f };
        const int origin = std::clamp(desc.m_FillOrigin, 0, 3);
        if (desc.m_FillMethod == EUiFillMethod::RADIAL_90)
        {
            static constexpr float A_LOWER_BOUNDS[4] = { 0.0f, -90.0f, 180.0f, 90.0f };
            static constexpr float A_PIVOT_X[4] = { 0.0f, 0.0f, 1.0f, 1.0f };
            static constexpr float A_PIVOT_Y[4] = { 0.0f, 1.0f, 1.0f, 0.0f };
            range = 90.0f;
            lowerBound = A_LOWER_BOUNDS[origin];
            pivot = { A_PIVOT_X[origin], A_PIVOT_Y[origin] };
        }
        else if (desc.m_FillMethod == EUiFillMethod::RADIAL_180)
        {
            static constexpr float A_LOWER_BOUNDS[4] = { 0.0f, -90.0f, 180.0f, 90.0f };
            static constexpr float A_PIVOT_X[4] = { 0.5f, 0.0f, 0.5f, 1.0f };
            static constexpr float A_PIVOT_Y[4] = { 0.0f, 0.5f, 1.0f, 0.5f };
            range = 180.0f;
            lowerBound = A_LOWER_BOUNDS[origin];
            pivot = { A_PIVOT_X[origin], A_PIVOT_Y[origin] };
        }
        else
        {
            static constexpr float A_LOWER_BOUNDS[4] = { -90.0f, 0.0f, 90.0f, 180.0f };
            lowerBound = A_LOWER_BOUNDS[origin];
        }

        const float limit = std::clamp(desc.m_FillAmount, 0.0f, 1.0f) * range;
        if (limit <= 0.0f || texture.width <= 0 || texture.height <= 0)
        {
            return;
        }
        const float startAngle = desc.m_FillClockwise ? lowerBound + range - limit : lowerBound;
        std::vector<std::pair<float, Vec2>> vBoundary = { { 0.0f, RadialBoundaryPoint(pivot, startAngle) },
                                                          { limit, RadialBoundaryPoint(pivot, startAngle + limit) } };
        const Vec2 aCorners[4] = { { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f } };
        for (const Vec2& corner : aCorners)
        {
            if (corner.x == pivot.x && corner.y == pivot.y)
            {
                continue;
            }
            float offset = std::fmod(std::atan2(corner.y - pivot.y, corner.x - pivot.x) / DEG2RAD - startAngle, 360.0f);
            if (offset < 0.0f)
            {
                offset += 360.0f;
            }
            if (offset > 0.0f && offset < limit)
            {
                vBoundary.push_back({ offset, corner });
            }
        }
        std::sort(vBoundary.begin(), vBoundary.end(),
                  [](const auto& left, const auto& right)
                  {
                      return left.first < right.first;
                  });

        const float textureWidth = static_cast<float>(texture.width);
        const float textureHeight = static_cast<float>(texture.height);
        const auto toScreen = [&](const Vec2& unit)
        {
            return TransformCanvasPointToScreen(
                transform, { content.x + unit.x * content.width, content.y + unit.y * content.height }, canvasHeight,
                originX, originY);
        };
        const auto toTexCoord = [&](const Vec2& unit)
        {
            return Vec2{ (source.x + unit.x * source.width) / textureWidth,
                         (source.y + (1.0f - unit.y) * source.height) / textureHeight };
        };
        const Vec2 pivotScreen = toScreen(pivot);
        const Vec2 pivotTexCoord = toTexCoord(pivot);
        for (size_t index = 0; index + 1 < vBoundary.size(); ++index)
        {
            const Vec2& first = vBoundary[index].second;
            const Vec2& second = vBoundary[index + 1].second;
            const Vec2 aPositions[4] = { pivotScreen, toScreen(first), toScreen(second), toScreen(second) };
            const Vec2 aTexCoords[4] = { pivotTexCoord, toTexCoord(first), toTexCoord(second), toTexCoord(second) };
            DrawTextureQuad(texture, aPositions, aTexCoords, tint);
        }
    }

    void DrawCanvasTexture(const Mat4& transform, const Rectangle& rect, float canvasHeight, float originX,
                           float originY, const Texture2D& texture, Color tint, const SImageDrawDesc& desc,
                           bool pixelPerfect)
    {
        if (texture.id == 0 || texture.width <= 0 || texture.height <= 0 || rect.width <= 0.0f || rect.height <= 0.0f)
        {
            return;
        }

        const float textureWidth = static_cast<float>(texture.width);
        const float textureHeight = static_cast<float>(texture.height);
        const float pixelsPerUnit = std::max(0.01f, desc.m_PixelsPerUnitMultiplier);
        const std::array<float, 4>& border = desc.m_aBorder;
        const bool hasBorder = border[0] > 0.0f || border[1] > 0.0f || border[2] > 0.0f || border[3] > 0.0f;
        if ((desc.m_ImageType == EUiImageType::SLICED || desc.m_ImageType == EUiImageType::TILED) && hasBorder)
        {
            const float leftSource = std::clamp(border[0], 0.0f, textureWidth);
            const float topSource = std::clamp(border[1], 0.0f, textureHeight);
            const float rightSource = std::clamp(border[2], 0.0f, textureWidth - leftSource);
            const float bottomSource = std::clamp(border[3], 0.0f, textureHeight - topSource);
            const float left = leftSource / pixelsPerUnit;
            const float right = rightSource / pixelsPerUnit;
            const float top = topSource / pixelsPerUnit;
            const float bottom = bottomSource / pixelsPerUnit;
            const float horizontalScale = left + right > rect.width ? rect.width / (left + right) : 1.0f;
            const float verticalScale = top + bottom > rect.height ? rect.height / (top + bottom) : 1.0f;
            const float aDestinationX[4] = { 0.0f, left * horizontalScale, rect.width - right * horizontalScale,
                                             rect.width };
            const float aDestinationY[4] = { 0.0f, bottom * verticalScale, rect.height - top * verticalScale,
                                             rect.height };
            const float aSourceX[4] = { 0.0f, leftSource, textureWidth - rightSource, textureWidth };
            const float aSourceY[4] = { textureHeight, textureHeight - bottomSource, topSource, 0.0f };

            for (int row = 0; row < 3; ++row)
            {
                for (int column = 0; column < 3; ++column)
                {
                    if (!desc.m_FillCenter && row == 1 && column == 1)
                    {
                        continue;
                    }
                    const float localWidth = aDestinationX[column + 1] - aDestinationX[column];
                    const float localHeight = aDestinationY[row + 1] - aDestinationY[row];
                    const Rectangle source = { aSourceX[column], aSourceY[row + 1],
                                               aSourceX[column + 1] - aSourceX[column],
                                               aSourceY[row] - aSourceY[row + 1] };
                    DrawCanvasTextureRegion(transform, aDestinationX[column], aDestinationY[row], localWidth,
                                            localHeight, canvasHeight, originX, originY, texture, source, tint,
                                            pixelPerfect);
                }
            }
            return;
        }

        if (desc.m_ImageType == EUiImageType::TILED)
        {
            const float tileWidth = textureWidth / pixelsPerUnit;
            const float tileHeight = textureHeight / pixelsPerUnit;
            for (float localY = 0.0f; localY < rect.height; localY += tileHeight)
            {
                const float height = std::min(tileHeight, rect.height - localY);
                for (float localX = 0.0f; localX < rect.width; localX += tileWidth)
                {
                    const float width = std::min(tileWidth, rect.width - localX);
                    const Rectangle source = { 0.0f, textureHeight - height * pixelsPerUnit, width * pixelsPerUnit,
                                               height * pixelsPerUnit };
                    DrawCanvasTextureRegion(transform, localX, localY, width, height, canvasHeight, originX, originY,
                                            texture, source, tint, pixelPerfect);
                }
            }
            return;
        }

        Rectangle content = { 0.0f, 0.0f, rect.width, rect.height };
        if (desc.m_PreserveAspect &&
            (desc.m_ImageType == EUiImageType::SIMPLE || desc.m_ImageType == EUiImageType::FILLED))
        {
            const float aspectScale = std::min(rect.width / textureWidth, rect.height / textureHeight);
            content.width = textureWidth * aspectScale;
            content.height = textureHeight * aspectScale;
            content.x = (rect.width - content.width) * 0.5f;
            content.y = (rect.height - content.height) * 0.5f;
        }

        Rectangle source = { 0.0f, 0.0f, textureWidth, textureHeight };
        if (desc.m_ImageType != EUiImageType::FILLED)
        {
            DrawCanvasTextureRegion(transform, content.x, content.y, content.width, content.height, canvasHeight,
                                    originX, originY, texture, source, tint, pixelPerfect);
            return;
        }

        const float amount = std::clamp(desc.m_FillAmount, 0.0f, 1.0f);
        if (amount <= 0.0f)
        {
            return;
        }
        if (desc.m_FillMethod == EUiFillMethod::HORIZONTAL)
        {
            const float width = content.width * amount;
            const float sourceWidth = textureWidth * amount;
            if (desc.m_FillOrigin == 1)
            {
                content.x += content.width - width;
                source.x = textureWidth - sourceWidth;
            }
            content.width = width;
            source.width = sourceWidth;
        }
        else if (desc.m_FillMethod == EUiFillMethod::VERTICAL)
        {
            const float height = content.height * amount;
            const float sourceHeight = textureHeight * amount;
            if (desc.m_FillOrigin == 1)
            {
                content.y += content.height - height;
            }
            else
            {
                source.y = textureHeight - sourceHeight;
            }
            content.height = height;
            source.height = sourceHeight;
        }
        else
        {
            DrawRadialFill(transform, content, canvasHeight, originX, originY, texture, source, tint, desc);
            return;
        }
        DrawCanvasTextureRegion(transform, content.x, content.y, content.width, content.height, canvasHeight, originX,
                                originY, texture, source, tint, pixelPerfect);
    }

    constexpr float MIN_TEXT_BOX_SIZE = 16.0f;

    constexpr double DOUBLE_CLICK_TIME = 0.35;

    std::vector<std::string> LayoutBitmapTextLines(const quark::CBitmapFont& font, const CTextComponent& text,
                                                   float scale, float boxWidth)
    {
        std::vector<std::string> vLines;
        std::string paragraph;
        std::istringstream paragraphs(text.GetDisplayText());
        while (std::getline(paragraphs, paragraph))
        {
            if (!paragraph.empty() && paragraph.back() == '\r')
            {
                paragraph.pop_back();
            }
            if (text.m_HorizontalOverflow != EUiTextOverflow::WRAP || boxWidth <= 0.0f)
            {
                vLines.push_back(paragraph);
                continue;
            }
            std::istringstream words(paragraph);
            std::string word;
            std::string line;
            while (words >> word)
            {
                const std::string candidate = line.empty() ? word : line + " " + word;
                if (!line.empty() && font.MeasureLine(candidate, scale) > boxWidth)
                {
                    vLines.push_back(line);
                    line = word;
                }
                else
                {
                    line = candidate;
                }
            }
            vLines.push_back(line);
        }
        return vLines;
    }

    void DrawBitmapCanvasText(const quark::CBitmapFont& font, const CTextComponent& text, const Mat4& transform,
                              const Rectangle& rect, float canvasHeight, float originX, float originY, Color color,
                              float opacity, const Rectangle& clipRect, bool hasClip, bool pixelPerfect)
    {
        if (font.GetLineHeight() <= 0.0f || !IsCanvasAxisAligned(transform))
        {
            return;
        }
        Vec2 topLeft = TransformCanvasPointToScreen(transform, { 0.0f, rect.height }, canvasHeight, originX, originY);
        if (pixelPerfect)
        {
            topLeft.x = std::round(topLeft.x);
            topLeft.y = std::round(topLeft.y);
        }
        const float boxWidth = rect.width * transform.m[0];
        const float boxHeight = rect.height * transform.m[5];
        const float scale = (text.m_FontSize / font.GetLineHeight()) * transform.m[5];
        const float lineAdvance = font.GetLineHeight() * scale * text.m_LineSpacing;
        std::vector<std::string> vLines = LayoutBitmapTextLines(font, text, scale, boxWidth);
        if (text.m_VerticalOverflow == EUiTextOverflow::TRUNCATE)
        {
            size_t visibleLines = 0;
            while (visibleLines < vLines.size() && (visibleLines + 1) * lineAdvance <= boxHeight + 0.001f)
            {
                ++visibleLines;
            }
            vLines.resize(visibleLines);
        }
        if (vLines.empty())
        {
            return;
        }

        const float blockHeight = lineAdvance * static_cast<float>(vLines.size() - 1) + font.GetLineHeight() * scale;
        float top = topLeft.y;
        if (text.m_VerticalAlignment == EUiTextVerticalAlignment::MIDDLE)
        {
            top += (boxHeight - blockHeight) * 0.5f;
        }
        else if (text.m_VerticalAlignment == EUiTextVerticalAlignment::BOTTOM)
        {
            top += boxHeight - blockHeight;
        }
        color.a =
            static_cast<unsigned char>(std::lround(static_cast<float>(color.a) * std::clamp(opacity, 0.0f, 1.0f)));
        if (hasClip)
        {
            quark::ui::CUiClip::Get().BeginRect(clipRect);
        }
        for (size_t lineIndex = 0; lineIndex < vLines.size(); ++lineIndex)
        {
            const std::string& line = vLines[lineIndex];
            float x = topLeft.x;
            if (text.m_HorizontalAlignment == EUiTextAlignment::CENTER)
            {
                x = (topLeft.x + boxWidth * 0.5f) - font.MeasureLine(line, scale) * 0.5f;
            }
            else if (text.m_HorizontalAlignment == EUiTextAlignment::RIGHT)
            {
                x = topLeft.x + boxWidth - font.MeasureLine(line, scale);
            }
            font.DrawLine(line, { x, top + static_cast<float>(lineIndex) * lineAdvance }, scale, color);
        }
        if (hasClip)
        {
            EndScissorMode();
        }
    }

    STextBlock MakeTextBlock(const CTextComponent& text, const Vec2& scale, const Rectangle& box)
    {
        STextBlock block;
        block.m_Text = text.GetDisplayText();
        block.m_Font = text.m_Font;
        block.m_Material = text.m_Material;
        block.m_FontStyle = text.m_FontStyle;
        block.m_HorizontalAlignment = text.m_HorizontalAlignment;
        block.m_VerticalAlignment = text.m_VerticalAlignment;
        block.m_HorizontalOverflow = text.m_HorizontalOverflow;
        block.m_VerticalOverflow = text.m_VerticalOverflow;
        block.m_FontSize = std::max(1.0f, text.m_FontSize) * scale.y;
        block.m_LineSpacing = text.m_LineSpacing;
        block.m_CharacterSpacing = text.m_CharacterSpacing * scale.x;
        block.m_RichText = text.m_RichText;
        block.m_BestFit = text.m_BestFit;
        block.m_BestFitMinSize = static_cast<float>(text.m_BestFitMinSize) * scale.y;
        block.m_BestFitMaxSize = static_cast<float>(text.m_BestFitMaxSize) * scale.y;
        block.m_Color = text.m_Color;
        block.m_Box = { box.x, box.y, std::max(MIN_TEXT_BOX_SIZE, box.width), std::max(MIN_TEXT_BOX_SIZE, box.height) };
        return block;
    }

    void ConfigureInputBlock(STextBlock& block, const CInputFieldComponent& field)
    {
        block.m_Text = CUiTextEditor::GetDisplayText(field);
        block.m_RichText = false;
        block.m_BestFit = false;
        block.m_Editable = true;
        block.m_HorizontalOverflow = field.IsMultiLine() ? EUiTextOverflow::WRAP : EUiTextOverflow::TRUNCATE;
        block.m_VerticalOverflow = EUiTextOverflow::TRUNCATE;
        const Vec2 size = MeasureTextBlock(block, field.IsMultiLine() ? block.m_Box.width : 0.0f);
        if (size.x > block.m_Box.width)
        {
            block.m_HorizontalAlignment = EUiTextAlignment::LEFT;
        }
        if (size.y > block.m_Box.height && field.IsMultiLine())
        {
            block.m_VerticalAlignment = EUiTextVerticalAlignment::TOP;
        }
    }

    float ScrollTowards(float scroll, float start, float size, float available)
    {
        return std::max(0.0f, std::clamp(scroll, start + size - available, std::max(start, start + size - available)));
    }

    STextSelection UpdateInputView(CInputFieldComponent& field, const STextBlock& block, float scale, double now)
    {
        STextSelection selection;
        const float safeScale = std::max(0.001f, scale);
        const CUiTextEditor editor(field);
        selection.m_Caret = CUiTextEditor::ToDisplayPosition(field, field.m_CaretPosition);
        selection.m_Start = CUiTextEditor::ToDisplayPosition(field, editor.GetSelectionStart());
        selection.m_End = CUiTextEditor::ToDisplayPosition(field, editor.GetSelectionEnd());
        const double phase = std::fmod(now - field.m_CaretChangeTime, 1.0 / std::max(0.01f, field.m_CaretBlinkRate));
        selection.m_CaretVisible = !field.m_ReadOnly && selection.m_Start == selection.m_End &&
            (field.m_CaretBlinkRate <= 0.0f || phase * field.m_CaretBlinkRate < 0.5);
        selection.m_CaretWidth = static_cast<float>(field.m_CaretWidth) * safeScale;
        selection.m_CaretColor = field.m_CustomCaretColor ? field.m_CaretColor : block.m_Color;
        selection.m_SelectionColor = field.m_SelectionColor;

        const STextLayout layout = LayoutTextBlock(block);
        const Vec2 caret = GetCaretPosition(block, layout, selection.m_Caret);
        const Vec2 local = { (caret.x - block.m_Box.x) / safeScale, (caret.y - block.m_Box.y) / safeScale };
        const float lineHeight = block.m_FontSize / safeScale;
        const float width = block.m_Box.width / safeScale;
        const float height = block.m_Box.height / safeScale;
        const float maxScrollX = std::max(0.0f, layout.m_Size.x / safeScale + field.m_CaretWidth - width);
        field.m_Scroll.x = layout.m_Size.x > block.m_Box.width - selection.m_CaretWidth
            ? std::min(maxScrollX,
                       ScrollTowards(field.m_Scroll.x, local.x, static_cast<float>(field.m_CaretWidth), width))
            : 0.0f;
        field.m_Scroll.y = field.IsMultiLine() && layout.m_Size.y > block.m_Box.height
            ? ScrollTowards(field.m_Scroll.y, local.y, lineHeight, height)
            : 0.0f;
        selection.m_Scroll = { field.m_Scroll.x * safeScale, field.m_Scroll.y * safeScale };
        return selection;
    }

    struct STextDrawContext
    {
        const quark::CBitmapFont* m_pBitmapFont = nullptr;
        CInputFieldComponent* m_pInputField = nullptr;
        double m_Time = 0.0;
        float m_Opacity = 1.0f;
        Rectangle m_Clip = {};
        bool m_HasClip = false;
        bool m_PixelPerfect = false;
    };

    void DrawPreparedText(STextBlock& block, const STextDrawContext& context, float scale)
    {
        if (!context.m_pInputField)
        {
            DrawTextBlock(block);
            return;
        }
        ConfigureInputBlock(block, *context.m_pInputField);
        if (!context.m_pInputField->m_IsFocused)
        {
            DrawTextBlock(block);
            return;
        }
        STextSelection selection = UpdateInputView(*context.m_pInputField, block, scale, context.m_Time);
        const auto fade = [&context](Color color)
        {
            color.a = static_cast<unsigned char>(std::lround(static_cast<float>(color.a) * context.m_Opacity));
            return color;
        };
        selection.m_CaretColor = fade(selection.m_CaretColor);
        selection.m_SelectionColor = fade(selection.m_SelectionColor);
        DrawTextBlock(block, &selection);
    }

    void DrawCanvasText(const CTextComponent& text, const STextDrawContext& context, const Mat4& transform,
                        const Rectangle& rect, float canvasHeight, float originX, float originY, Color color)
    {
        if (context.m_pBitmapFont && !context.m_pInputField)
        {
            DrawBitmapCanvasText(*context.m_pBitmapFont, text, transform, rect, canvasHeight, originX, originY, color,
                                 context.m_Opacity, context.m_Clip, context.m_HasClip, context.m_PixelPerfect);
            return;
        }

        if (!IsCanvasAxisAligned(transform))
        {
            const float area = std::fabs(transform.m[0] * transform.m[5] - transform.m[1] * transform.m[4]);
            if (area <= 1e-6f)
            {
                return;
            }
            const float layoutScale = std::sqrt(area);
            STextBlock block = MakeTextBlock(text, { layoutScale, layoutScale },
                                             { 0.0f, 0.0f, rect.width * layoutScale, rect.height * layoutScale });
            block.m_pBitmapFont = context.m_pBitmapFont;
            block.m_Color = color;
            block.m_Opacity = context.m_Opacity;
            block.m_ClipToBox = false;
            Rectangle clip = context.m_Clip;
            if (context.m_pInputField)
            {
                const Rectangle bounds =
                    TransformCanvasRectToScreenBounds(transform, rect, canvasHeight, originX, originY);
                clip = context.m_HasClip ? IntersectRectangles(clip, bounds) : bounds;
            }

            const Mat4 screenFromCanvas =
                Mat4::translation(originX, originY + canvasHeight, 0.0f) * Mat4::scale(1.0f, -1.0f, 1.0f);
            const Mat4 canvasFromLayout =
                Mat4::translation(0.0f, rect.height, 0.0f) * Mat4::scale(1.0f / layoutScale, -1.0f / layoutScale, 1.0f);
            const bool clipped = context.m_HasClip || context.m_pInputField;
            BeginTransform2D(screenFromCanvas * transform * canvasFromLayout);
            if (clipped)
            {
                CUiClip::Get().BeginRect(clip);
            }
            DrawPreparedText(block, context, layoutScale);
            if (clipped)
            {
                EndScissorMode();
            }
            EndTransform2D();
            return;
        }

        Vec2 position = TransformCanvasPointToScreen(transform, { 0.0f, rect.height }, canvasHeight, originX, originY);
        if (context.m_PixelPerfect)
        {
            position = { std::round(position.x), std::round(position.y) };
        }
        const Vec2 scale = { std::sqrt(transform.m[0] * transform.m[0] + transform.m[1] * transform.m[1]),
                             std::sqrt(transform.m[4] * transform.m[4] + transform.m[5] * transform.m[5]) };
        STextBlock block =
            MakeTextBlock(text, scale, { position.x, position.y, rect.width * scale.x, rect.height * scale.y });
        block.m_pBitmapFont = context.m_pBitmapFont;
        block.m_Color = color;
        block.m_Opacity = context.m_Opacity;
        block.m_HasClip = context.m_HasClip;
        block.m_Clip = context.m_Clip;
        DrawPreparedText(block, context, scale.y);
    }

    void CollectEffectPasses(const CEntity& entity, const Color& graphicColor, std::vector<SEffectPass>& vOutPasses)
    {
        const auto effectColor = [&graphicColor](const Color& color, bool useGraphicAlpha)
        {
            Color result = color;
            if (useGraphicAlpha)
            {
                result.a = static_cast<unsigned char>(static_cast<int>(color.a) * graphicColor.a / 255);
            }
            return result;
        };
        if (const CShadowComponent* pShadow = entity.Get<CShadowComponent>(); pShadow && pShadow->m_Enabled)
        {
            vOutPasses.push_back(
                { pShadow->m_EffectDistance, effectColor(pShadow->m_EffectColor, pShadow->m_UseGraphicAlpha) });
        }
        if (const COutlineComponent* pOutline = entity.Get<COutlineComponent>(); pOutline && pOutline->m_Enabled)
        {
            const Color color = effectColor(pOutline->m_EffectColor, pOutline->m_UseGraphicAlpha);
            const Vec2 distance = pOutline->m_EffectDistance;
            vOutPasses.push_back({ { distance.x, distance.y }, color });
            vOutPasses.push_back({ { distance.x, -distance.y }, color });
            vOutPasses.push_back({ { -distance.x, distance.y }, color });
            vOutPasses.push_back({ { -distance.x, -distance.y }, color });
            vOutPasses.push_back({ { distance.x, 0.0f }, color });
            vOutPasses.push_back({ { -distance.x, 0.0f }, color });
            vOutPasses.push_back({ { 0.0f, distance.y }, color });
            vOutPasses.push_back({ { 0.0f, -distance.y }, color });
        }
    }

    Mat4 OffsetTextPassInScreenPixels(const Mat4& transform, const Vec2& offset)
    {
        const auto snap = [](float value)
        {
            if (std::fabs(value) < 0.001f)
            {
                return 0.0f;
            }
            return std::copysign(std::max(1.0f, std::round(std::fabs(value))), value);
        };
        const float screenX = transform.m[0] * offset.x + transform.m[4] * offset.y;
        const float screenY = transform.m[1] * offset.x + transform.m[5] * offset.y;
        return Mat4::translation(snap(screenX), snap(screenY), 0.0f) * transform;
    }

    constexpr int MAX_MASK_STENCIL_DEPTH = 8;

    bool HasMaskGraphic(const CEntity& entity)
    {
        const CImageComponent* pImage = entity.GetImageComponent();
        const CPanelComponent* pPanel = entity.GetPanelComponent();
        return (pImage && pImage->m_Enabled) || (pPanel && pPanel->m_Enabled);
    }

    Rectangle ApplyRectMaskPadding(const CRectMask2DComponent* pRectMask, Rectangle rect)
    {
        if (!pRectMask)
        {
            return rect;
        }
        rect.x += pRectMask->m_aPadding[0];
        rect.y += pRectMask->m_aPadding[1];
        rect.width = std::max(0.0f, rect.width - pRectMask->m_aPadding[0] - pRectMask->m_aPadding[2]);
        rect.height = std::max(0.0f, rect.height - pRectMask->m_aPadding[1] - pRectMask->m_aPadding[3]);
        return rect;
    }

    const CRectMask2DComponent* GetActiveRectMask(const CEntity& entity)
    {
        const CRectMask2DComponent* pRectMask = entity.Get<CRectMask2DComponent>();
        return pRectMask && pRectMask->m_Enabled ? pRectMask : nullptr;
    }

    bool IsElementMaskable(const CEntity& entity)
    {
        const CImageComponent* pImage = entity.GetImageComponent();
        if (pImage && pImage->m_Enabled && !pImage->m_Maskable)
        {
            return false;
        }
        const CTextComponent* pText = entity.GetTextComponent();
        return !(pText && pText->m_Enabled && !pText->m_Maskable);
    }
} // anonymous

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
        if (pRectTransform)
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
                !HasCanvasChildren(scene, canvasIndex))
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

    void CCanvasSystem::ActivateInputField(CScene& scene, int entityIndex)
    {
        if (!IsSelectableInteractable(scene, entityIndex))
        {
            return;
        }
        CInputFieldComponent* pField = scene.m_vEntities[entityIndex].Get<CInputFieldComponent>();
        if (!pField || pField->m_IsFocused)
        {
            return;
        }
        const int entityId = scene.m_vEntities[entityIndex].m_Id;
        SetSelected(scene, entityIndex);
        const int focusedIndex = FindEntityIndexById(scene, entityId);
        pField = focusedIndex >= 0 ? scene.m_vEntities[focusedIndex].Get<CInputFieldComponent>() : nullptr;
        if (!pField || m_SelectedEntityIndex != focusedIndex)
        {
            return;
        }
        pField->m_IsFocused = true;
        pField->m_OriginalText = pField->m_Text;
        pField->m_CaretChangeTime = GetTime();
        pField->m_Scroll = { 0.0f, 0.0f };
        CUiTextEditor(*pField).SelectAll();
    }

    void CCanvasSystem::SetInputText(CScene& scene, int entityIndex, const std::string& text)
    {
        CInputFieldComponent* pField = scene.m_vEntities[entityIndex].Get<CInputFieldComponent>();
        if (!pField || pField->m_Text == text)
        {
            return;
        }
        const std::string previousText = pField->m_Text;
        CUiTextEditor editor(*pField);
        editor.SelectAll();
        editor.EraseSelection();
        editor.Insert(text);
        if (pField->m_Text != previousText)
        {
            InvokePersistentCalls(scene, entityIndex, pField->m_vOnValueChanged, "value_changed");
        }
    }

    void CCanvasSystem::DeactivateInputField(CScene& scene, int entityIndex)
    {
        CInputFieldComponent* pField = entityIndex >= 0 && entityIndex < static_cast<int>(scene.m_vEntities.size())
            ? scene.m_vEntities[entityIndex].Get<CInputFieldComponent>()
            : nullptr;
        if (!pField || !pField->m_IsFocused)
        {
            return;
        }
        pField->m_IsFocused = false;
        pField->m_SelectionAnchor = pField->m_CaretPosition;
        pField->m_Scroll = { 0.0f, 0.0f };
        InvokePersistentCalls(scene, entityIndex, pField->m_vOnEndEdit, "end_edit");
    }

    void CCanvasSystem::SubmitInputField(CScene& scene, int entityIndex)
    {
        const int entityId = scene.m_vEntities[entityIndex].m_Id;
        InvokePersistentCalls(scene, entityIndex,
                              scene.m_vEntities[entityIndex].Get<CInputFieldComponent>()->m_vOnSubmit, "submit");
        DeactivateInputField(scene, FindEntityIndexById(scene, entityId));
    }

    bool CCanvasSystem::LayoutInputField(const CScene& scene, int entityIndex, const Vec2& canvasSize,
                                         STextBlock& outBlock, STextLayout& outLayout)
    {
        const CInputFieldComponent& field = *scene.m_vEntities[entityIndex].Get<CInputFieldComponent>();
        const int textIndex = FindEntityIndexById(scene, field.m_TextId);
        const CTextComponent* pText = textIndex >= 0 ? scene.m_vEntities[textIndex].GetTextComponent() : nullptr;
        const int canvasIndex = FindCanvasForEntity(scene, entityIndex);
        if (!pText || canvasIndex < 0)
        {
            return false;
        }
        const float scale = std::max(0.001f, scene.m_vEntities[canvasIndex].GetCanvasComponent()->m_LayoutScale);
        const Rectangle rect = ComputeElementCanvasRect(scene, textIndex, canvasSize);
        outBlock = MakeTextBlock(*pText, { scale, scale }, { 0.0f, 0.0f, rect.width * scale, rect.height * scale });
        outBlock.m_pBitmapFont = AcquireBitmapFont(pText->m_Font);
        ConfigureInputBlock(outBlock, field);
        outLayout = LayoutTextBlock(outBlock);
        return true;
    }

    int CCanvasSystem::FindInputPosition(const CScene& scene, int entityIndex, const Vec2& canvasPoint,
                                         const Vec2& canvasSize)
    {
        const CInputFieldComponent& field = *scene.m_vEntities[entityIndex].Get<CInputFieldComponent>();
        const int textIndex = FindEntityIndexById(scene, field.m_TextId);
        STextBlock block;
        STextLayout layout;
        Vec2 localPoint = { 0.0f, 0.0f };
        if (!LayoutInputField(scene, entityIndex, canvasSize, block, layout) ||
            !TransformCanvasPointToLocal(ComputeElementCanvasTransform(scene, textIndex, canvasSize), canvasPoint,
                                         localPoint))
        {
            return static_cast<int>(field.m_Text.size());
        }
        const Rectangle rect = ComputeElementCanvasRect(scene, textIndex, canvasSize);
        const float scale = rect.width > 0.0f ? block.m_Box.width / rect.width : 1.0f;
        const Vec2 point = { (localPoint.x + field.m_Scroll.x) * scale,
                             (rect.height - localPoint.y + field.m_Scroll.y) * scale };
        return CUiTextEditor::FromDisplayPosition(field, FindCaretPosition(block, layout, point));
    }

    void CCanvasSystem::PressInputField(CScene& scene, int entityIndex, const Vec2& canvasPoint, const Vec2& canvasSize)
    {
        CInputFieldComponent& field = *scene.m_vEntities[entityIndex].Get<CInputFieldComponent>();
        const double now = GetTime();
        const int position = FindInputPosition(scene, entityIndex, canvasPoint, canvasSize);
        const bool doubleClick =
            field.m_IsFocused && now - m_InputPressTime <= DOUBLE_CLICK_TIME && position == m_InputPressPosition;
        m_InputPressPosition = position;
        m_InputPressTime = now;
        if (!field.m_IsFocused)
        {
            ActivateInputField(scene, entityIndex);
            return;
        }
        field.m_CaretChangeTime = now;
        CUiTextEditor editor(field);
        if (doubleClick)
        {
            editor.SelectWord(position);
            return;
        }
        editor.SetCaret(position, IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT));
    }

    void CCanvasSystem::DragInputField(CScene& scene, int entityIndex, const Vec2& canvasPoint, const Vec2& canvasSize)
    {
        CInputFieldComponent& field = *scene.m_vEntities[entityIndex].Get<CInputFieldComponent>();
        if (!field.m_IsFocused)
        {
            return;
        }
        CUiTextEditor editor(field);
        editor.SetCaret(m_InputPressPosition, false);
        editor.SetCaret(FindInputPosition(scene, entityIndex, canvasPoint, canvasSize), true);
        field.m_CaretChangeTime = GetTime();
    }

    void CCanvasSystem::UpdateInputField(CScene& scene, int entityIndex, const Vec2& viewportSize)
    {
        CInputFieldComponent& field = *scene.m_vEntities[entityIndex].Get<CInputFieldComponent>();
        const int entityId = scene.m_vEntities[entityIndex].m_Id;
        const std::string textBefore = field.m_Text;
        const int caretBefore = field.m_CaretPosition;
        const bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
        const bool control = IsKeyDown(KEY_LEFT_CONTROL) || IsKeyDown(KEY_RIGHT_CONTROL) || IsKeyDown(KEY_LEFT_SUPER) ||
            IsKeyDown(KEY_RIGHT_SUPER);
        const bool canceled = CUiNavigation::IsCancelPressed();
        bool submitted = false;
        CUiTextEditor editor(field);
        const auto moveToLine = [&](int offset)
        {
            STextBlock block;
            STextLayout layout;
            const int canvasIndex = FindCanvasForEntity(scene, entityIndex);
            if (!field.IsMultiLine() ||
                !LayoutInputField(scene, entityIndex, ResolveCanvasSize(scene, canvasIndex, viewportSize), block,
                                  layout))
            {
                editor.SetCaret(offset < 0 ? 0 : static_cast<int>(field.m_Text.size()), shift);
                return;
            }
            const int caret = CUiTextEditor::ToDisplayPosition(field, field.m_CaretPosition);
            const int line = FindTextLine(layout, caret) + offset;
            if (line < 0 || line >= static_cast<int>(layout.m_vLines.size()))
            {
                editor.SetCaret(offset < 0 ? 0 : static_cast<int>(field.m_Text.size()), shift);
                return;
            }
            const Vec2 point = { GetCaretPosition(block, layout, caret).x,
                                 layout.m_vLines[static_cast<size_t>(line)].m_Position.y + 1.0f };
            editor.SetCaret(CUiTextEditor::FromDisplayPosition(field, FindCaretPosition(block, layout, point)), shift);
        };
        const auto moveToEdge = [&](bool end)
        {
            STextBlock block;
            STextLayout layout;
            const int canvasIndex = FindCanvasForEntity(scene, entityIndex);
            int position = end ? static_cast<int>(field.m_Text.size()) : 0;
            if (!control && field.IsMultiLine() &&
                LayoutInputField(scene, entityIndex, ResolveCanvasSize(scene, canvasIndex, viewportSize), block,
                                 layout))
            {
                const int caret = CUiTextEditor::ToDisplayPosition(field, field.m_CaretPosition);
                const STextLine& line = layout.m_vLines[static_cast<size_t>(FindTextLine(layout, caret))];
                position = CUiTextEditor::FromDisplayPosition(field, end ? line.m_End : line.m_Start);
            }
            editor.SetCaret(position, shift);
        };

        for (int codepoint = GetCharPressed(); codepoint > 0; codepoint = GetCharPressed())
        {
            int byteCount = 0;
            const char* pBytes = CodepointToUTF8(codepoint, &byteCount);
            if (!field.m_ReadOnly && pBytes)
            {
                editor.Insert(std::string(pBytes, static_cast<size_t>(byteCount)));
            }
        }
        if (IsKeyTyped(KEY_BACKSPACE) && !field.m_ReadOnly)
        {
            editor.Erase(-1, control);
        }
        if (IsKeyTyped(KEY_DELETE) && !field.m_ReadOnly)
        {
            editor.Erase(1, control);
        }
        if (IsKeyTyped(KEY_LEFT))
        {
            editor.Move(-1, control, shift);
        }
        if (IsKeyTyped(KEY_RIGHT))
        {
            editor.Move(1, control, shift);
        }
        if (IsKeyTyped(KEY_UP))
        {
            moveToLine(-1);
        }
        if (IsKeyTyped(KEY_DOWN))
        {
            moveToLine(1);
        }
        if (IsKeyTyped(KEY_HOME))
        {
            moveToEdge(false);
        }
        if (IsKeyTyped(KEY_END))
        {
            moveToEdge(true);
        }
        if (control && IsKeyPressed(KEY_A))
        {
            editor.SelectAll();
        }
        if (control && (IsKeyPressed(KEY_C) || IsKeyPressed(KEY_X)) && editor.HasSelection() && !field.IsMasked())
        {
            SetClipboardText(editor.GetSelectedText().c_str());
        }
        if (control && IsKeyPressed(KEY_X) && !field.m_ReadOnly && !field.IsMasked())
        {
            editor.EraseSelection();
        }
        if (control && IsKeyTyped(KEY_V) && !field.m_ReadOnly)
        {
            const char* pClipboard = GetClipboardText();
            editor.Insert(pClipboard ? pClipboard : "");
        }
        if (IsKeyTyped(KEY_ENTER) || IsKeyTyped(KEY_KP_ENTER))
        {
            submitted = field.m_LineType != EUiInputLineType::MULTI_LINE_NEWLINE;
            if (!submitted && !field.m_ReadOnly)
            {
                editor.Insert("\n");
            }
        }
        if (canceled)
        {
            field.m_Text = field.m_OriginalText;
            editor.SetCaret(field.m_CaretPosition, false);
        }
        if (field.m_CaretPosition != caretBefore || field.m_Text != textBefore)
        {
            field.m_CaretChangeTime = GetTime();
        }
        if (field.m_Text != textBefore)
        {
            InvokePersistentCalls(scene, entityIndex, field.m_vOnValueChanged, "value_changed");
        }
        const int currentIndex = FindEntityIndexById(scene, entityId);
        if (currentIndex < 0 || !scene.m_vEntities[currentIndex].Get<CInputFieldComponent>())
        {
            return;
        }
        if (canceled)
        {
            DeactivateInputField(scene, currentIndex);
        }
        else if (submitted)
        {
            SubmitInputField(scene, currentIndex);
        }
    }

    void CCanvasSystem::SynchronizeTextInput(const CScene& scene)
    {
        const bool editing = std::any_of(scene.m_vEntities.begin(), scene.m_vEntities.end(),
                                         [](const CEntity& entity)
                                         {
                                             const CInputFieldComponent* pField = entity.Get<CInputFieldComponent>();
                                             return pField && pField->m_IsFocused;
                                         });
        if (editing && !IsTextInputActive())
        {
            m_TextInputStarted = StartTextInput();
        }
        else if (!editing && m_TextInputStarted)
        {
            StopTextInput();
            m_TextInputStarted = false;
        }
    }

    bool CCanvasSystem::OpenDropdown(CScene& scene, int entityIndex, const Vec2& viewportSize)
    {
        if (!IsSelectableInteractable(scene, entityIndex))
        {
            return false;
        }
        const int canvasIndex = FindCanvasForEntity(scene, entityIndex);
        return m_DropdownList.Open(scene, entityIndex, ResolveCanvasSize(scene, canvasIndex, viewportSize));
    }

    void CCanvasSystem::CloseDropdown(CScene& scene)
    {
        m_DropdownList.Close(scene);
    }

    void CCanvasSystem::SetDropdownValue(CScene& scene, int entityIndex, int value)
    {
        CDropdownComponent* pDropdown = scene.m_vEntities[entityIndex].Get<CDropdownComponent>();
        if (!pDropdown || pDropdown->ClampValue(value) == pDropdown->m_Value)
        {
            return;
        }
        pDropdown->m_Value = pDropdown->ClampValue(value);
        InvokePersistentCalls(scene, entityIndex, pDropdown->m_vOnValueChanged, "value_changed");
    }

    void CCanvasSystem::ChooseDropdownOption(CScene& scene, int option)
    {
        const int dropdownIndex = m_DropdownList.GetDropdownIndex(scene);
        m_DropdownList.Close(scene);
        SetDropdownValue(scene, dropdownIndex, option);
    }

    void CCanvasSystem::UpdateDropdownList(CScene& scene, bool pointerValid, const Vec2& canvasPoint,
                                           const Vec2& viewportSize)
    {
        const int canvasIndex = FindCanvasForEntity(scene, m_DropdownList.GetDropdownIndex(scene));
        const Vec2 canvasSize = ResolveCanvasSize(scene, canvasIndex, viewportSize);
        const bool inside = pointerValid && m_DropdownList.ContainsPoint(scene, canvasPoint, canvasSize);
        const float wheel = GetMouseWheelMove();
        if (inside && std::fabs(wheel) > 1e-4f)
        {
            m_DropdownList.Scroll(scene, -wheel * m_DropdownList.GetItemHeight(), canvasSize);
        }

        const int hoveredOption = inside ? m_DropdownList.FindOption(scene, canvasPoint, canvasSize) : -1;
        const int pressedOption = m_DropdownList.GetPressedOption();
        m_DropdownList.SetPointer(hoveredOption, pressedOption);
        if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
        {
            if (!inside)
            {
                m_DropdownList.Close(scene);
                return;
            }
            m_DropdownList.SetPointer(hoveredOption, hoveredOption);
        }
        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT) && pressedOption >= 0)
        {
            m_DropdownList.SetPointer(hoveredOption, -1);
            if (pressedOption == hoveredOption)
            {
                ChooseDropdownOption(scene, pressedOption);
                return;
            }
        }

        if (!m_KeyboardEnabled)
        {
            return;
        }
        const int direction = m_Navigation.Poll(GetTime());
        if (direction == 0 || direction == 2)
        {
            m_DropdownList.FocusOption(scene, m_DropdownList.GetFocusedOption() + (direction == 0 ? -1 : 1),
                                       canvasSize);
        }
        if (CUiNavigation::IsSubmitPressed())
        {
            ChooseDropdownOption(scene, m_DropdownList.GetFocusedOption());
        }
        else if (CUiNavigation::IsCancelPressed())
        {
            m_DropdownList.Close(scene);
        }
    }

    void CCanvasSystem::SetScrollPosition(CScene& scene, int entityIndex, const Vec2& normalizedPosition,
                                          const Vec2& viewportSize)
    {
        if (entityIndex < 0 || entityIndex >= static_cast<int>(scene.m_vEntities.size()))
        {
            return;
        }
        CScrollViewComponent* pScroll = scene.m_vEntities[entityIndex].GetScrollViewComponent();
        if (!pScroll)
        {
            return;
        }
        pScroll->m_NormalizedPosition = { std::clamp(normalizedPosition.x, 0.0f, 1.0f),
                                          std::clamp(normalizedPosition.y, 0.0f, 1.0f) };
        const int canvasIndex = FindCanvasForEntity(scene, entityIndex);
        const Vec2 canvasSize = ResolveCanvasSize(scene, canvasIndex, viewportSize);
        const Rectangle rect = ComputeElementCanvasRect(scene, entityIndex, canvasSize);
        const float maxScrollX = std::max(0.0f, pScroll->m_ContentSize.x - rect.width);
        const float maxScrollY = std::max(0.0f, pScroll->m_ContentSize.y - rect.height);
        pScroll->m_ScrollOffset.x = pScroll->m_NormalizedPosition.x * maxScrollX;
        pScroll->m_ScrollOffset.y = (1.0f - pScroll->m_NormalizedPosition.y) * maxScrollY;
    }

    void CCanvasSystem::SetToggleValue(CScene& scene, int entityIndex, bool isOn)
    {
        CToggleComponent* pToggle = scene.m_vEntities[entityIndex].GetToggleComponent();
        if (!pToggle || pToggle->m_IsOn == isOn)
        {
            return;
        }

        std::vector<int> vChangedIndices = { entityIndex };
        pToggle->m_IsOn = isOn;
        const int groupId = pToggle->m_GroupId;
        const int groupIndex = FindEntityIndexById(scene, groupId);
        const CToggleGroupComponent* pGroup =
            groupIndex >= 0 ? scene.m_vEntities[groupIndex].Get<CToggleGroupComponent>() : nullptr;
        if (pGroup && pGroup->m_Enabled)
        {
            bool anyOn = false;
            for (const CEntity& other : scene.m_vEntities)
            {
                const CToggleComponent* pOther = other.GetToggleComponent();
                if (pOther && pOther->m_Enabled && pOther->m_GroupId == groupId && pOther->m_IsOn)
                {
                    anyOn = true;
                    break;
                }
            }
            if (isOn || (!anyOn && !pGroup->m_AllowSwitchOff))
            {
                pToggle->m_IsOn = true;
                for (int otherIndex = 0; otherIndex < static_cast<int>(scene.m_vEntities.size()); ++otherIndex)
                {
                    CToggleComponent* pOther = scene.m_vEntities[otherIndex].GetToggleComponent();
                    if (otherIndex != entityIndex && pOther && pOther->m_GroupId == groupId && pOther->m_IsOn)
                    {
                        pOther->m_IsOn = false;
                        vChangedIndices.push_back(otherIndex);
                    }
                }
            }
        }
        if (pToggle->m_IsOn != isOn)
        {
            vChangedIndices.erase(vChangedIndices.begin());
        }

        for (int changedIndex : vChangedIndices)
        {
            if (changedIndex >= static_cast<int>(scene.m_vEntities.size()))
            {
                continue;
            }
            if (const CToggleComponent* pChanged = scene.m_vEntities[changedIndex].GetToggleComponent())
            {
                InvokePersistentCalls(scene, changedIndex, pChanged->m_vOnValueChanged, "value_changed");
            }
        }
    }

    void CCanvasSystem::SetSliderValue(CScene& scene, int entityIndex, float value)
    {
        CSliderComponent* pSlider = scene.m_vEntities[entityIndex].GetSliderComponent();
        if (!pSlider)
        {
            return;
        }
        const float clamped = pSlider->ClampValue(value);
        if (std::fabs(clamped - pSlider->m_Value) <= 1e-6f)
        {
            return;
        }
        pSlider->m_Value = clamped;
        InvokePersistentCalls(scene, entityIndex, pSlider->m_vOnValueChanged, "value_changed");
    }

    void CCanvasSystem::BeginSliderDrag(CScene& scene, int sliderIndex, const Vec2& canvasPoint, const Vec2& canvasSize)
    {
        CSliderComponent* pSlider = scene.m_vEntities[sliderIndex].GetSliderComponent();
        if (!pSlider)
        {
            return;
        }
        pSlider->m_DragOffset = { 0.0f, 0.0f };
        const int handleIndex = FindEntityIndexById(scene, pSlider->m_HandleRectId);
        if (handleIndex >= 0)
        {
            const Rectangle handleRect = ComputeElementCanvasRect(scene, handleIndex, canvasSize);
            const Mat4 handleTransform = ComputeElementCanvasTransform(scene, handleIndex, canvasSize);
            const CUiRectTransformComponent* pHandleRect = scene.m_vEntities[handleIndex].GetRectTransformComponent();
            Vec2 localPoint = { 0.0f, 0.0f };
            if (pHandleRect && TransformCanvasPointToLocal(handleTransform, canvasPoint, localPoint) &&
                localPoint.x >= 0.0f && localPoint.x <= handleRect.width && localPoint.y >= 0.0f &&
                localPoint.y <= handleRect.height)
            {
                pSlider->m_DragOffset = { localPoint.x - handleRect.width * pHandleRect->m_Pivot.x,
                                          localPoint.y - handleRect.height * pHandleRect->m_Pivot.y };
                return;
            }
        }
        UpdateSliderDrag(scene, sliderIndex, canvasPoint, canvasSize);
    }

    void CCanvasSystem::UpdateSliderDrag(CScene& scene, int sliderIndex, const Vec2& canvasPoint,
                                         const Vec2& canvasSize)
    {
        const CSliderComponent* pSlider = scene.m_vEntities[sliderIndex].GetSliderComponent();
        if (!pSlider)
        {
            return;
        }
        const int handleIndex = FindEntityIndexById(scene, pSlider->m_HandleRectId);
        const int fillIndex = FindEntityIndexById(scene, pSlider->m_FillRectId);
        int clickIndex = handleIndex >= 0 ? ParentIndexOf(scene, handleIndex) : -1;
        if (clickIndex < 0 && fillIndex >= 0)
        {
            clickIndex = ParentIndexOf(scene, fillIndex);
        }
        if (clickIndex < 0 || scene.m_vEntities[clickIndex].GetCanvasComponent())
        {
            clickIndex = sliderIndex;
        }

        const int axis = SliderAxis(pSlider->m_Direction);
        const Rectangle clickRect = ComputeElementCanvasRect(scene, clickIndex, canvasSize);
        const Mat4 clickTransform = ComputeElementCanvasTransform(scene, clickIndex, canvasSize);
        const float size = AxisValue({ clickRect.width, clickRect.height }, axis);
        Vec2 localPoint = { 0.0f, 0.0f };
        if (size <= 0.0f || !TransformCanvasPointToLocal(clickTransform, canvasPoint, localPoint))
        {
            return;
        }
        const float position =
            std::clamp((AxisValue(localPoint, axis) - AxisValue(pSlider->m_DragOffset, axis)) / size, 0.0f, 1.0f);
        const float normalized = IsSliderReversed(pSlider->m_Direction) ? 1.0f - position : position;
        SetSliderValue(scene, sliderIndex,
                       pSlider->m_MinValue + normalized * (pSlider->m_MaxValue - pSlider->m_MinValue));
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

    void CCanvasSystem::EnsureQuadModel(CCanvasComponent& canvas)
    {
        const RendererType currentBackend = GetCurrentBackend();
        if (canvas.m_QuadModelInitialized && canvas.m_QuadBackend == currentBackend)
        {
            return;
        }

        if (canvas.m_QuadModelInitialized)
        {
            UnloadModel(canvas.m_RuntimeQuadModel);
            canvas.m_RuntimeQuadModel = {};
            canvas.m_QuadModelInitialized = false;
        }

        Mesh mesh = {};
        mesh.vertexCount = 4;
        mesh.triangleCount = 4;

        mesh.vertices = new float[4 * 3]{ 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f };

        mesh.normals = new float[4 * 3]{ 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };

        const bool isOpenGL = (currentBackend == RendererType::OpenGL);
        if (isOpenGL)
        {
            mesh.texcoords = new float[4 * 2]{ 0.0f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f, 1.0f };
        }
        else
        {
            mesh.texcoords = new float[4 * 2]{ 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f };
        }

        mesh.indices = new unsigned short[4 * 3]{ 0, 1, 2, 0, 2, 3, 0, 2, 1, 0, 3, 2 };

        canvas.m_RuntimeQuadModel = LoadModelFromMesh(mesh);
        if (canvas.m_RuntimeQuadModel.materialCount == 0)
        {
            canvas.m_RuntimeQuadModel.materialCount = 1;
            canvas.m_RuntimeQuadModel.materials = new Material[1];
            canvas.m_RuntimeQuadModel.materials[0] = LoadMaterialDefault();
        }
        canvas.m_RuntimeQuadModel.materials[0].maps[MATERIAL_MAP_DIFFUSE].color = WHITE;
        canvas.m_RuntimeQuadModel.materials[0].maps[MATERIAL_MAP_ALBEDO].color = WHITE;
        canvas.m_QuadBackend = currentBackend;
        canvas.m_QuadModelInitialized = true;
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

    void CCanvasSystem::RenderCanvasElements(CScene& scene, int canvasEntityIndex, CCanvasComponent& canvas,
                                             float canvasWidth, float canvasHeight, float originX, float originY,
                                             float scaleX, float scaleY)
    {
        SCanvasDrawContext context;
        context.m_pCanvas = &canvas;
        context.m_CanvasSize = { canvasWidth, canvasHeight };
        context.m_Origin = { originX, originY };
        context.m_Scale = { scaleX, scaleY };
        context.m_Time = GetTime();

        ApplyCanvasLayoutGroups(scene, canvasEntityIndex, context.m_CanvasSize, scaleY);
        UpdateSelectableVisuals(scene, canvasEntityIndex, context.m_Time);

        const std::vector<int> vChildren = scene.GetChildrenIndices(canvasEntityIndex);
        for (int childIndex : vChildren)
        {
            RenderElementRecursive(scene, context, childIndex, Rectangle{}, false, 0, 0);
        }

        const int listIndex = m_DropdownList.GetTemplateIndex(scene);
        if (listIndex >= 0 && FindCanvasForEntity(scene, listIndex) == canvasEntityIndex)
        {
            m_DrawingDropdownList = true;
            RenderElementRecursive(scene, context, listIndex, Rectangle{}, false, 0, 0);
            m_DrawingDropdownList = false;
        }
    }

    void CCanvasSystem::RenderDropdownOptions(CScene& scene, const SCanvasDrawContext& context, int itemIndex,
                                              const Rectangle& clipRect, bool hasClip, int stencilDepth, int depth)
    {
        const int dropdownIndex = m_DropdownList.GetDropdownIndex(scene);
        const CDropdownComponent& dropdown = *scene.m_vEntities[dropdownIndex].Get<CDropdownComponent>();
        CUiRectTransformComponent& itemRect = *scene.m_vEntities[itemIndex].GetRectTransformComponent();
        const CToggleComponent& toggle = *scene.m_vEntities[itemIndex].GetToggleComponent();
        CTextComponent* pText = FindText(scene, dropdown.m_ItemTextId);
        CImageComponent* pImage = FindImage(scene, dropdown.m_ItemImageId);
        const int checkmarkIndex = FindEntityIndexById(scene, toggle.m_GraphicId);
        SUiGraphicRuntime* pCheckmark =
            checkmarkIndex >= 0 ? FindGraphicRuntime(scene.m_vEntities[checkmarkIndex]) : nullptr;
        const float itemTop = itemRect.m_AnchoredPosition.y;
        const std::string itemText = pText ? pText->m_Text : std::string();
        const std::string itemSprite = pImage ? pImage->m_SourceTexture : std::string();
        for (int option = 0; option < static_cast<int>(dropdown.m_vOptions.size()); ++option)
        {
            itemRect.m_AnchoredPosition.y = itemTop - m_DropdownList.GetItemHeight() * static_cast<float>(option);
            const Mat4 transform = Mat4::scale(context.m_Scale.x, context.m_Scale.y, 1.0f) *
                ComputeElementCanvasTransform(scene, itemIndex, context.m_CanvasSize);
            const Rectangle bounds = TransformCanvasRectToScreenBounds(
                transform, ComputeElementCanvasRect(scene, itemIndex, context.m_CanvasSize),
                context.m_CanvasSize.y * context.m_Scale.y, context.m_Origin.x, context.m_Origin.y);
            const Rectangle visible = hasClip ? IntersectRectangles(bounds, clipRect) : bounds;
            if (visible.width <= 0.0f || visible.height <= 0.0f)
            {
                continue;
            }
            SUiSelectable selectable = toggle.m_Selectable;
            selectable.m_StateApplied = false;
            ApplySelectableTransition(scene, selectable, m_DropdownList.GetOptionState(option), context.m_Time);
            if (pCheckmark)
            {
                const bool chosen = option == dropdown.ClampValue(dropdown.m_Value);
                pCheckmark->m_AlphaTween.Start(chosen ? WHITE : Color{ 255, 255, 255, 0 }, 0.0f, context.m_Time);
            }
            ShowOption(pText, pImage, dropdown.m_vOptions[static_cast<size_t>(option)]);
            RenderElementRecursive(scene, context, itemIndex, clipRect, hasClip, stencilDepth, depth);
        }
        itemRect.m_AnchoredPosition.y = itemTop;
        ShowOption(pText, pImage, { itemText, itemSprite });
    }

    bool CCanvasSystem::IsHiddenElement(const CScene& scene, int entityIndex, int previewIndex) const
    {
        const int templateIndex = FindTemplateIndex(scene, entityIndex);
        return templateIndex >= 0 && !IsWithin(scene, previewIndex, templateIndex);
    }

    void CCanvasSystem::RenderElementRecursive(CScene& scene, const SCanvasDrawContext& context, int entityIndex,
                                               const Rectangle& clipRect, bool hasClip, int stencilDepth, int depth)
    {
        if (depth > 64 || entityIndex < 0 || entityIndex >= static_cast<int>(scene.m_vEntities.size()) ||
            !scene.m_vEntities[entityIndex].GetComponents() ||
            (!m_DrawingDropdownList && IsHiddenElement(scene, entityIndex, m_PreviewEntityIndex)))
        {
            return;
        }

        const CEntity& entity = scene.m_vEntities[entityIndex];
        const CMaskComponent* pMask = entity.Get<CMaskComponent>();
        const bool masking = pMask && pMask->m_Enabled;
        const CScrollViewComponent* pScroll = entity.GetScrollViewComponent();
        const CRectMask2DComponent* pRectMask = GetActiveRectMask(entity);
        const bool clipsChildren = masking || pRectMask || (pScroll && pScroll->m_Enabled);
        const bool clipEmpty = hasClip && (clipRect.width <= 0.0f || clipRect.height <= 0.0f);
        const bool stencilMask = masking && stencilDepth < MAX_MASK_STENCIL_DEPTH && HasMaskGraphic(entity);
        const int parentBits = (1 << stencilDepth) - 1;
        const int maskBit = 1 << stencilDepth;
        if (!clipEmpty && stencilMask)
        {
            BeginStencilMode(parentBits | maskBit, parentBits, maskBit, pMask->m_ShowMaskGraphic);
            DrawElementGraphics(scene, context, entityIndex, clipRect, hasClip);
            EndStencilMode();
        }
        else if (!clipEmpty && !(masking && !pMask->m_ShowMaskGraphic))
        {
            const bool stencilTest = stencilDepth > 0 && IsElementMaskable(entity);
            if (stencilTest)
            {
                BeginStencilMode(parentBits, parentBits, 0, true);
            }
            DrawElementGraphics(scene, context, entityIndex, clipRect, hasClip);
            if (stencilTest)
            {
                EndStencilMode();
            }
        }

        Rectangle childClip = clipRect;
        bool childHasClip = hasClip;
        const bool previousSoftClipActive = m_SoftClipActive;
        const Rectangle previousSoftClipRect = m_SoftClipRect;
        const Vec2 previousSoftClipSoftness = m_SoftClipSoftness;
        if (clipsChildren)
        {
            const Rectangle rect =
                ApplyRectMaskPadding(pRectMask, ComputeElementCanvasRect(scene, entityIndex, context.m_CanvasSize));
            const Mat4 transform = Mat4::scale(context.m_Scale.x, context.m_Scale.y, 1.0f) *
                ComputeElementCanvasTransform(scene, entityIndex, context.m_CanvasSize);
            const Rectangle bounds = TransformCanvasRectToScreenBounds(
                transform, rect, context.m_CanvasSize.y * context.m_Scale.y, context.m_Origin.x, context.m_Origin.y);
            childClip = hasClip ? IntersectRectangles(clipRect, bounds) : bounds;
            childHasClip = true;
            if (pRectMask)
            {
                const Vec2 softness = { static_cast<float>(pRectMask->m_aSoftness[0]) * context.m_Scale.x,
                                        static_cast<float>(pRectMask->m_aSoftness[1]) * context.m_Scale.y };
                m_SoftClipActive = softness.x > 0.0f || softness.y > 0.0f;
                m_SoftClipRect = bounds;
                m_SoftClipSoftness = softness;
            }
        }

        const std::vector<int> vChildren = scene.GetChildrenIndices(entityIndex);
        const int childStencilDepth = stencilMask ? stencilDepth + 1 : stencilDepth;
        const int optionIndex = m_DrawingDropdownList ? m_DropdownList.GetItemIndex(scene) : -1;
        for (int childIndex : vChildren)
        {
            if (childIndex == optionIndex)
            {
                RenderDropdownOptions(scene, context, childIndex, childClip, childHasClip, childStencilDepth,
                                      depth + 1);
                continue;
            }
            RenderElementRecursive(scene, context, childIndex, childClip, childHasClip, childStencilDepth, depth + 1);
        }
        m_SoftClipActive = previousSoftClipActive;
        m_SoftClipRect = previousSoftClipRect;
        m_SoftClipSoftness = previousSoftClipSoftness;

        if (!clipEmpty && stencilMask)
        {
            BeginStencilMode(parentBits, parentBits, maskBit, false);
            DrawElementGraphics(scene, context, entityIndex, clipRect, hasClip);
            EndStencilMode();
        }
    }

    void CCanvasSystem::DrawElementGraphics(CScene& scene, const SCanvasDrawContext& context, int entityIndex,
                                            const Rectangle& clipRect, bool hasClip)
    {
        CEntity& entity = scene.m_vEntities[entityIndex];
        CInputFieldComponent* pInputField = FindOwningInputField(scene, entityIndex);
        if (pInputField && pInputField->m_PlaceholderId == entity.m_Id && !pInputField->m_Text.empty())
        {
            return;
        }
        const SCanvasGroupState groupState = ResolveCanvasGroup(scene, entityIndex);
        if (groupState.m_Alpha <= 0.0f)
        {
            return;
        }
        const auto fade = [&groupState](Color color)
        {
            color.a = static_cast<unsigned char>(std::lround(static_cast<float>(color.a) * groupState.m_Alpha));
            return color;
        };

        CCanvasComponent& canvas = *context.m_pCanvas;
        const float originX = context.m_Origin.x;
        const float originY = context.m_Origin.y;
        const Rectangle rect = ComputeElementCanvasRect(scene, entityIndex, context.m_CanvasSize);
        const Mat4 elementTransform = Mat4::scale(context.m_Scale.x, context.m_Scale.y, 1.0f) *
            ComputeElementCanvasTransform(scene, entityIndex, context.m_CanvasSize);
        const float renderedCanvasHeight = context.m_CanvasSize.y * context.m_Scale.y;
        const bool scissorValid = hasClip && clipRect.width > 0.0f && clipRect.height > 0.0f;
        const auto beginClip = [&](bool maskable)
        {
            if (!hasClip || !maskable)
            {
                return false;
            }
            quark::ui::CUiClip::Get().BeginRect(clipRect);
            if (m_SoftClipActive)
            {
                CUiClip::Get().BeginSoftRect(m_SoftClipRect, m_SoftClipSoftness);
            }
            return true;
        };
        const auto endClip = [this]()
        {
            if (m_SoftClipActive)
            {
                EndSoftClipMode();
            }
            EndScissorMode();
        };
        if (hasClip && !scissorValid)
        {
            return;
        }

        const auto drawQuad = [&](const Texture2D* pTexture, const SImageDrawDesc& desc, const Color& baseColor)
        {
            std::vector<SEffectPass> vPasses;
            CollectEffectPasses(entity, baseColor, vPasses);
            vPasses.push_back({ { 0.0f, 0.0f }, baseColor });
            for (const SEffectPass& pass : vPasses)
            {
                const Color tint = fade(pass.m_Color);
                if (tint.a == 0)
                {
                    continue;
                }
                const Mat4 transform = elementTransform * Mat4::translation(pass.m_Offset.x, pass.m_Offset.y, 0.0f);
                if (pTexture)
                {
                    DrawCanvasTexture(transform, rect, renderedCanvasHeight, originX, originY, *pTexture, tint, desc,
                                      canvas.m_PixelPerfect);
                }
                else if (desc.m_ImageType == EUiImageType::FILLED)
                {
                    if (const Texture2D* pWhite = AcquireSharedSprite("UIWhite"))
                    {
                        DrawCanvasTexture(transform, rect, renderedCanvasHeight, originX, originY, *pWhite, tint, desc,
                                          canvas.m_PixelPerfect);
                    }
                }
                else
                {
                    DrawCanvasRect(transform, rect, renderedCanvasHeight, originX, originY, tint, false, 0.0f,
                                   canvas.m_PixelPerfect);
                }
            }
        };

        if (CPanelComponent* pPanel = entity.GetPanelComponent(); pPanel && pPanel->m_Enabled)
        {
            const Texture2D* pTexture = nullptr;
            SImageDrawDesc desc;
            if (IsBuiltinSpriteName(pPanel->m_BackgroundImage))
            {
                pTexture = AcquireSharedSprite(pPanel->m_BackgroundImage);
                desc.m_ImageType = EUiImageType::SLICED;
                desc.m_aBorder = BuiltinSpriteBorder(pPanel->m_BackgroundImage);
            }
            else if (EnsureUiTexture(pPanel->m_RuntimeTexture, pPanel->m_TextureLoaded, pPanel->m_LoadedTexturePath,
                                     ResolveAssetPath(pPanel->m_BackgroundImage)))
            {
                pTexture = &pPanel->m_RuntimeTexture;
            }
            const bool clipped = beginClip(true);
            drawQuad(pTexture, desc,
                     MultiplyColor(pPanel->m_BackgroundColor, pPanel->m_Runtime.RendererColor(context.m_Time)));
            if (clipped)
            {
                endClip();
            }
        }

        if (CImageComponent* pImage = entity.GetImageComponent(); pImage && pImage->m_Enabled)
        {
            const std::string& spritePath = pImage->m_Runtime.m_OverrideSprite.empty()
                ? pImage->m_SourceTexture
                : pImage->m_Runtime.m_OverrideSprite;
            const Texture2D* pTexture = nullptr;
            if (spritePath == pImage->m_SourceTexture && !IsBuiltinSpriteName(spritePath))
            {
                if (EnsureUiTexture(pImage->m_RuntimeTexture, pImage->m_TextureLoaded, pImage->m_LoadedTexturePath,
                                    ResolveAssetPath(pImage->m_SourceTexture)))
                {
                    pTexture = &pImage->m_RuntimeTexture;
                }
            }
            else
            {
                const float screenScaleX = std::sqrt(elementTransform.m[0] * elementTransform.m[0] +
                                                     elementTransform.m[1] * elementTransform.m[1]);
                const float screenScaleY = std::sqrt(elementTransform.m[4] * elementTransform.m[4] +
                                                     elementTransform.m[5] * elementTransform.m[5]);
                const bool highResolution = std::max(rect.width * screenScaleX, rect.height * screenScaleY) >
                    BUILTIN_SPRITE_HIGH_RESOLUTION_THRESHOLD;
                pTexture = AcquireSharedSprite(spritePath, highResolution);
            }

            SImageDrawDesc desc;
            desc.m_ImageType = pImage->m_ImageType;
            desc.m_PreserveAspect = pImage->m_PreserveAspect;
            desc.m_aBorder = pImage->m_aBorder;
            if (IsBuiltinSpriteName(spritePath) && desc.m_aBorder == std::array<float, 4>{})
            {
                desc.m_aBorder = BuiltinSpriteBorder(spritePath);
            }
            desc.m_FillCenter = pImage->m_FillCenter;
            desc.m_PixelsPerUnitMultiplier = pImage->m_PixelsPerUnitMultiplier;
            desc.m_FillMethod = pImage->m_FillMethod;
            desc.m_FillOrigin = pImage->m_FillOrigin;
            desc.m_FillClockwise = pImage->m_FillClockwise;
            desc.m_FillAmount = pImage->m_FillAmount;

            const bool clipped = beginClip(pImage->m_Maskable);
            drawQuad(pTexture, desc, MultiplyColor(pImage->m_Color, pImage->m_Runtime.RendererColor(context.m_Time)));
            if (clipped)
            {
                endClip();
            }
        }

        const bool controlClipped = beginClip(true);
        if (auto* pScroll = entity.GetScrollViewComponent())
        {
            if (pScroll->m_Enabled)
            {
                DrawCanvasRect(elementTransform, rect, renderedCanvasHeight, originX, originY,
                               fade(pScroll->m_BackgroundColor), false, 0.0f, canvas.m_PixelPerfect);
                DrawCanvasRectOutline(elementTransform, rect, renderedCanvasHeight, originX, originY, 1.0f,
                                      fade(Color{ 95, 100, 115, 220 }), false, canvas.m_PixelPerfect);

                if (pScroll->m_Vertical && pScroll->m_ShowVerticalScrollbar && pScroll->m_ContentSize.y > rect.height &&
                    rect.width > 12.0f)
                {
                    const Rectangle trackRect = { rect.width - 8.0f, 0.0f, 8.0f, rect.height };
                    const Mat4 trackTransform = elementTransform * Mat4::translation(trackRect.x, trackRect.y, 0.0f);
                    DrawCanvasRect(trackTransform, trackRect, renderedCanvasHeight, originX, originY,
                                   fade(pScroll->m_ScrollbarTrackColor), false, 0.0f, canvas.m_PixelPerfect);

                    const float thumbH = std::clamp(
                        rect.height * (rect.height / std::max(1.0f, pScroll->m_ContentSize.y)), 14.0f, rect.height);
                    const float maxScrollY = std::max(1.0f, pScroll->m_ContentSize.y - rect.height);
                    const float ratioY = std::clamp(pScroll->m_ScrollOffset.y / maxScrollY, 0.0f, 1.0f);
                    const float thumbY = (1.0f - ratioY) * (rect.height - thumbH);
                    const Rectangle thumbRect = { 0.0f, 0.0f, 6.0f, thumbH };
                    const Mat4 thumbTransform = elementTransform * Mat4::translation(rect.width - 7.0f, thumbY, 0.0f);
                    DrawCanvasRect(thumbTransform, thumbRect, renderedCanvasHeight, originX, originY,
                                   fade(pScroll->m_ScrollbarThumbColor), true, 0.35f, canvas.m_PixelPerfect);
                }

                if (pScroll->m_Horizontal && pScroll->m_ShowHorizontalScrollbar &&
                    pScroll->m_ContentSize.x > rect.width && rect.height > 12.0f)
                {
                    const Rectangle trackRect = { 0.0f, 0.0f, rect.width, 8.0f };
                    DrawCanvasRect(elementTransform, trackRect, renderedCanvasHeight, originX, originY,
                                   fade(pScroll->m_ScrollbarTrackColor), false, 0.0f, canvas.m_PixelPerfect);

                    const float thumbW = std::clamp(
                        rect.width * (rect.width / std::max(1.0f, pScroll->m_ContentSize.x)), 14.0f, rect.width);
                    const float maxScrollX = std::max(1.0f, pScroll->m_ContentSize.x - rect.width);
                    const float ratioX = std::clamp(pScroll->m_ScrollOffset.x / maxScrollX, 0.0f, 1.0f);
                    const float thumbX = ratioX * (rect.width - thumbW);
                    const Rectangle thumbRect = { 0.0f, 0.0f, thumbW, 6.0f };
                    const Mat4 thumbTransform = elementTransform * Mat4::translation(thumbX, 1.0f, 0.0f);
                    DrawCanvasRect(thumbTransform, thumbRect, renderedCanvasHeight, originX, originY,
                                   fade(pScroll->m_ScrollbarThumbColor), true, 0.35f, canvas.m_PixelPerfect);
                }
            }
        }

        if (auto* pProgress = entity.GetProgressBarComponent())
        {
            if (pProgress->m_Enabled)
            {
                DrawCanvasRect(elementTransform, rect, renderedCanvasHeight, originX, originY,
                               fade(pProgress->m_BackgroundColor), true, 0.15f, canvas.m_PixelPerfect);

                const float t = pProgress->GetNormalizedValue();
                if (t > 0.0f)
                {
                    constexpr float padding = 2.0f;
                    const float innerWidth = std::max(0.0f, rect.width - padding * 2.0f);
                    const float innerHeight = std::max(0.0f, rect.height - padding * 2.0f);
                    Rectangle fillLocal = { padding, padding, innerWidth, innerHeight };
                    switch (pProgress->m_Direction)
                    {
                        case EUiSliderDirection::LEFT_TO_RIGHT:
                            fillLocal.width = innerWidth * t;
                            break;
                        case EUiSliderDirection::RIGHT_TO_LEFT:
                            fillLocal.x = padding + innerWidth * (1.0f - t);
                            fillLocal.width = innerWidth * t;
                            break;
                        case EUiSliderDirection::BOTTOM_TO_TOP:
                            fillLocal.height = innerHeight * t;
                            break;
                        case EUiSliderDirection::TOP_TO_BOTTOM:
                            fillLocal.y = padding + innerHeight * (1.0f - t);
                            fillLocal.height = innerHeight * t;
                            break;
                    }
                    if (fillLocal.width > 0.0f && fillLocal.height > 0.0f)
                    {
                        const Mat4 fillTransform = elementTransform * Mat4::translation(fillLocal.x, fillLocal.y, 0.0f);
                        DrawCanvasRect(fillTransform, { 0.0f, 0.0f, fillLocal.width, fillLocal.height },
                                       renderedCanvasHeight, originX, originY, fade(pProgress->m_FillColor), true, 0.2f,
                                       canvas.m_PixelPerfect);
                    }
                }

                DrawCanvasRectOutline(elementTransform, rect, renderedCanvasHeight, originX, originY, 1.5f,
                                      fade(pProgress->m_BorderColor), true, canvas.m_PixelPerfect);

                if (pProgress->m_ShowPercentageText)
                {
                    const Rectangle screenBounds = TransformCanvasRectToScreenBounds(
                        elementTransform, rect, renderedCanvasHeight, originX, originY);
                    const char* pPctText = TextFormat("%d%%", static_cast<int>(std::round(t * 100.0f)));
                    const int fontSize = std::max(10, static_cast<int>(screenBounds.height * 0.55f));
                    const int textW = MeasureText(pPctText, fontSize);
                    DrawText(pPctText, static_cast<int>(screenBounds.x + (screenBounds.width - textW) * 0.5f),
                             static_cast<int>(screenBounds.y + (screenBounds.height - fontSize) * 0.5f), fontSize,
                             fade(pProgress->m_TextColor));
                }
            }
        }
        if (controlClipped)
        {
            endClip();
        }

        if (const CTextComponent* pText = entity.GetTextComponent();
            pText && pText->m_Enabled && (pInputField || !pText->GetDisplayText().empty()))
        {
            const Color baseColor = MultiplyColor(pText->m_Color, pText->m_Runtime.RendererColor(context.m_Time));
            const bool textClip = hasClip && pText->m_Maskable;
            std::vector<SEffectPass> vPasses;
            CollectEffectPasses(entity, baseColor, vPasses);
            vPasses.push_back({ { 0.0f, 0.0f }, baseColor });
            const bool textSoftClip = textClip && m_SoftClipActive;
            if (textSoftClip)
            {
                CUiClip::Get().BeginSoftRect(m_SoftClipRect, m_SoftClipSoftness);
            }
            STextDrawContext textContext;
            textContext.m_pBitmapFont = AcquireBitmapFont(pText->m_Font);
            textContext.m_pInputField = pInputField && pInputField->m_TextId == entity.m_Id ? pInputField : nullptr;
            textContext.m_Time = GetTime();
            textContext.m_Opacity = groupState.m_Alpha;
            textContext.m_Clip = clipRect;
            textContext.m_HasClip = textClip;
            textContext.m_PixelPerfect = canvas.m_PixelPerfect;
            for (const SEffectPass& pass : vPasses)
            {
                if (pass.m_Color.a == 0)
                {
                    continue;
                }
                const Mat4 transform = OffsetTextPassInScreenPixels(elementTransform, pass.m_Offset);
                DrawCanvasText(*pText, textContext, transform, rect, renderedCanvasHeight, originX, originY,
                               pass.m_Color);
            }
            if (textSoftClip)
            {
                EndSoftClipMode();
            }
        }
    }

    bool CCanvasSystem::HasCanvasChildren(const CScene& scene, int canvasEntityIndex) const
    {
        return !scene.GetChildrenIndices(canvasEntityIndex).empty();
    }

    Vec2 CCanvasSystem::MeasureTextComponent(const CTextComponent& text, float maxWidth, float scale)
    {
        if (const quark::CBitmapFont* pFont = AcquireBitmapFont(text.m_Font); pFont && pFont->GetLineHeight() > 0.0f)
        {
            const float fontScale = text.m_FontSize / pFont->GetLineHeight();
            const std::vector<std::string> vLines = LayoutBitmapTextLines(*pFont, text, fontScale, maxWidth);
            const float lineCount = static_cast<float>(std::max<size_t>(1, vLines.size()));
            Vec2 size = { 0.0f, text.m_FontSize * (1.0f + (lineCount - 1.0f) * text.m_LineSpacing) };
            for (const std::string& line : vLines)
            {
                size.x = std::max(size.x, pFont->MeasureLine(line, fontScale));
            }
            return size;
        }
        const float safeScale = std::max(0.001f, scale);
        const Vec2 size = MeasureTextBlock(MakeTextBlock(text, { safeScale, safeScale }, {}), maxWidth * safeScale);
        return { size.x / safeScale, size.y / safeScale };
    }

    void CCanvasSystem::RequireSceneGlyphs(const CScene& scene)
    {
        const quark::CLocalization& localization = quark::CLocalization::Get();
        if (m_LocalizationRevision != localization.GetRevision())
        {
            m_LocalizationRevision = localization.GetRevision();
            for (const quark::SLocalizationEntry& entry : localization.GetEntries())
            {
                if (const std::string* pText = localization.Find(entry.m_Key))
                {
                    CUiFontCache::Get().RequireGlyphs(*pText);
                }
            }
        }
        for (const CEntity& entity : scene.m_vEntities)
        {
            if (const CTextComponent* pText = entity.GetTextComponent())
            {
                CUiFontCache::Get().RequireGlyphs(pText->GetDisplayText());
            }
            if (const CDropdownComponent* pDropdown = entity.Get<CDropdownComponent>())
            {
                for (const SUiDropdownOption& option : pDropdown->m_vOptions)
                {
                    CUiFontCache::Get().RequireGlyphs(option.m_Text);
                }
            }
        }
    }

    void CCanvasSystem::UpdateCanvasTextures(CScene& scene)
    {
        SynchronizeTextInput(scene);
        RequireSceneGlyphs(scene);
        CUiFontCache::Get().ReloadOutdated();
        for (int entityIndex = 0; entityIndex < static_cast<int>(scene.m_vEntities.size()); ++entityIndex)
        {
            CEntity& entity = scene.m_vEntities[entityIndex];
            CCanvasComponent* pCanvas = entity.GetCanvasComponent();
            if (!pCanvas || !pCanvas->m_Enabled)
            {
                continue;
            }
            if (pCanvas->m_RenderMode != ECanvasRenderMode::WORLD_SPACE)
            {
                continue;
            }
            if (const CUiRectTransformComponent* pCanvasRect = entity.GetRectTransformComponent())
            {
                pCanvas->m_Width = std::max(1.0f, pCanvasRect->m_Size.x);
                pCanvas->m_Height = std::max(1.0f, pCanvasRect->m_Size.y);
            }

            if (!HasCanvasChildren(scene, entityIndex))
            {
                pCanvas->ReleaseOwnedResources();
                pCanvas->m_CanvasDirty = true;
                continue;
            }

            const int texW = static_cast<int>(std::max(16.0f, pCanvas->m_Width));
            const int texH = static_cast<int>(std::max(16.0f, pCanvas->m_Height));

            if (pCanvas->m_RuntimeTexture.id == 0 || pCanvas->m_RuntimeTexture.texture.width != texW ||
                pCanvas->m_RuntimeTexture.texture.height != texH)
            {
                if (pCanvas->m_RuntimeTexture.id != 0)
                {
                    UnloadRenderTexture(pCanvas->m_RuntimeTexture);
                }
                pCanvas->m_RuntimeTexture = LoadRenderTexture(texW, texH);
                SetTextureFilter(pCanvas->m_RuntimeTexture.texture, TEXTURE_FILTER_BILINEAR);
                pCanvas->m_QuadModelInitialized = false;
            }

            ApplyCanvasLayoutGroups(scene, entityIndex, { pCanvas->m_Width, pCanvas->m_Height });
            UpdateSelectableVisuals(scene, entityIndex, GetTime());
            BeginTextureMode(pCanvas->m_RuntimeTexture);
            ClearBackground(Color{ 0, 0, 0, 0 });
            RenderCanvasElements(scene, entityIndex, *pCanvas, pCanvas->m_Width, pCanvas->m_Height);
            EndTextureMode();

            EnsureQuadModel(*pCanvas);
            if (pCanvas->m_RuntimeQuadModel.materialCount > 0 && pCanvas->m_RuntimeQuadModel.materials)
            {
                pCanvas->m_RuntimeQuadModel.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture =
                    pCanvas->m_RuntimeTexture.texture;
                pCanvas->m_RuntimeQuadModel.materials[0].maps[MATERIAL_MAP_ALBEDO].texture =
                    pCanvas->m_RuntimeTexture.texture;
            }

            pCanvas->m_CanvasDirty = false;
        }
    }

    void CCanvasSystem::RenderWorldSpaceCanvases(CScene& scene, const Camera3D& camera)
    {
        for (int entityIndex = 0; entityIndex < static_cast<int>(scene.m_vEntities.size()); ++entityIndex)
        {
            CEntity& entity = scene.m_vEntities[entityIndex];
            CCanvasComponent* pCanvas = entity.GetCanvasComponent();
            if (!pCanvas || !pCanvas->m_Enabled || pCanvas->m_RenderMode != ECanvasRenderMode::WORLD_SPACE)
            {
                continue;
            }

            if (pCanvas->m_RuntimeTexture.id == 0 || !pCanvas->m_QuadModelInitialized)
            {
                continue;
            }

            const Mat4 worldTransform = GetCanvasWorldMatrix(scene, entityIndex);
            const Vec2 pivot = { 0.5f, 0.5f };
            const Mat4 localScaleMat =
                Mat4::translation(-pCanvas->m_Width * pivot.x, -pCanvas->m_Height * pivot.y, 0.0f) *
                Mat4::scale(pCanvas->m_Width, pCanvas->m_Height, 1.0f);

            DisableBackfaceCulling();
            DrawModelEx(pCanvas->m_RuntimeQuadModel, worldTransform * localScaleMat);
            EnableBackfaceCulling();
        }
    }

    void CCanvasSystem::Render2DCanvases(CScene& scene, const SUiViewport& viewport, int selectedEntityIndex)
    {
        for (int entityIndex = 0; entityIndex < static_cast<int>(scene.m_vEntities.size()); ++entityIndex)
        {
            CEntity& entity = scene.m_vEntities[entityIndex];
            CCanvasComponent* pCanvas = entity.GetCanvasComponent();
            if (!pCanvas || !pCanvas->m_Enabled)
            {
                continue;
            }

            const float w = pCanvas->m_Width;
            const float h = pCanvas->m_Height;
            const float canvasX = (viewport.m_WindowSize.x - w) * 0.5f;
            const float canvasY = (viewport.m_WindowSize.y - h) * 0.5f;

            DrawRectangleLinesEx(Rectangle{ canvasX, canvasY, w, h }, 2.0f, Color{ 80, 160, 240, 255 });
            DrawText(TextFormat("Canvas (%dx%d)", static_cast<int>(w), static_cast<int>(h)),
                     static_cast<int>(canvasX + 8.0f), static_cast<int>(canvasY + 6.0f), 14,
                     Color{ 160, 210, 255, 255 });

            m_PreviewEntityIndex = selectedEntityIndex;
            RenderCanvasElements(scene, entityIndex, *pCanvas, w, h, canvasX, canvasY);
            m_PreviewEntityIndex = -1;

            if (selectedEntityIndex >= 0 && selectedEntityIndex < static_cast<int>(scene.m_vEntities.size()))
            {
                if (selectedEntityIndex == entityIndex)
                {
                    DrawRectangleLinesEx(Rectangle{ canvasX, canvasY, w, h }, 2.5f, SKYBLUE);
                }
                else if (scene.m_vEntities[selectedEntityIndex].GetRectTransformComponent())
                {
                    const Rectangle elemRect = ComputeElementCanvasRect(scene, selectedEntityIndex, { w, h });
                    const float elemScreenY = canvasY + (h - (elemRect.y + elemRect.height));
                    DrawRectangleLinesEx(
                        Rectangle{ canvasX + elemRect.x, elemScreenY, elemRect.width, elemRect.height }, 2.0f, YELLOW);
                }
            }
        }
    }

    std::vector<int> CCanvasSystem::CollectScreenSpaceCanvases(CScene& scene)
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

    void CCanvasSystem::PrepareScreenSpaceCanvases(CScene& scene, const SUiViewport& viewport,
                                                   EUiCanvasViewport viewportKind)
    {
        const int viewportIndex = static_cast<int>(viewportKind);
        for (int entityIndex : CollectScreenSpaceCanvases(scene))
        {
            CCanvasComponent* pCanvas = scene.m_vEntities[entityIndex].GetCanvasComponent();
            if (pCanvas->m_RenderMode != ECanvasRenderMode::SCREEN_SPACE_CAMERA || viewportIndex < 0 ||
                viewportIndex >= static_cast<int>(pCanvas->m_aScreenSpaceTextures.size()))
            {
                continue;
            }
            const SScreenCanvasLayout layout = LayoutScreenSpaceCanvas(scene, entityIndex, viewport, viewportKind);
            RenderTexture2D& screenSpaceTexture = pCanvas->m_aScreenSpaceTextures[viewportIndex];
            const int textureWidth = std::max(1, static_cast<int>(std::round(layout.m_ScreenWidth)));
            const int textureHeight = std::max(1, static_cast<int>(std::round(layout.m_ScreenHeight)));
            if (screenSpaceTexture.id == 0 || screenSpaceTexture.texture.width != textureWidth ||
                screenSpaceTexture.texture.height != textureHeight)
            {
                if (screenSpaceTexture.id != 0)
                {
                    UnloadRenderTexture(screenSpaceTexture);
                }
                screenSpaceTexture = LoadRenderTexture(textureWidth, textureHeight);
                SetTextureFilter(screenSpaceTexture.texture,
                                 pCanvas->m_PixelPerfect ? TEXTURE_FILTER_POINT : TEXTURE_FILTER_BILINEAR);
            }
            if (!IsRenderTextureValid(screenSpaceTexture))
            {
                TraceLog(LogLevel::Error, "UI", "[Canvas UI] Failed to create the camera-space canvas render texture.");
                continue;
            }
            ApplyCanvasLayoutGroups(scene, entityIndex, { layout.m_CanvasWidth, layout.m_CanvasHeight },
                                    layout.m_Scale);
            UpdateSelectableVisuals(scene, entityIndex, GetTime());
            BeginTextureMode(screenSpaceTexture);
            ClearBackground(Color{ 0, 0, 0, 0 });
            RenderCanvasElements(scene, entityIndex, *pCanvas, layout.m_CanvasWidth, layout.m_CanvasHeight, 0.0f, 0.0f,
                                 layout.m_Scale, layout.m_Scale);
            EndTextureMode();
            pCanvas->m_CanvasDirty = false;
        }
    }

    void CCanvasSystem::RenderScreenSpaceCanvases(CScene& scene, const SUiViewport& viewport, Vec2 mousePosInViewport,
                                                  bool interactive, const Camera3D& activeCamera,
                                                  EUiCanvasViewport viewportKind)
    {
        for (int entityIndex : CollectScreenSpaceCanvases(scene))
        {
            CCanvasComponent* pCanvas = scene.m_vEntities[entityIndex].GetCanvasComponent();
            const SScreenCanvasLayout layout = LayoutScreenSpaceCanvas(scene, entityIndex, viewport, viewportKind);
            const float screenW = layout.m_ScreenWidth;
            const float screenH = layout.m_ScreenHeight;
            if (pCanvas->m_RenderMode == ECanvasRenderMode::SCREEN_SPACE_OVERLAY)
            {
                RenderCanvasElements(scene, entityIndex, *pCanvas, layout.m_CanvasWidth, layout.m_CanvasHeight, 0.0f,
                                     0.0f, layout.m_Scale, layout.m_Scale);
                continue;
            }

            const int viewportIndex = static_cast<int>(viewportKind);
            if (viewportIndex < 0 || viewportIndex >= static_cast<int>(pCanvas->m_aScreenSpaceTextures.size()))
            {
                continue;
            }
            const RenderTexture2D& screenSpaceTexture = pCanvas->m_aScreenSpaceTextures[viewportIndex];
            if (!IsRenderTextureValid(screenSpaceTexture))
            {
                continue;
            }

            EnsureQuadModel(*pCanvas);
            if (pCanvas->m_RuntimeQuadModel.materialCount <= 0 || !pCanvas->m_RuntimeQuadModel.materials)
            {
                continue;
            }
            pCanvas->m_RuntimeQuadModel.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = screenSpaceTexture.texture;
            pCanvas->m_RuntimeQuadModel.materials[0].maps[MATERIAL_MAP_ALBEDO].texture = screenSpaceTexture.texture;

            Camera3D canvasCamera = activeCamera;
            const int renderCameraIndex = FindEntityIndexById(scene, pCanvas->m_RenderCameraEntityId);
            if (renderCameraIndex >= 0)
            {
                const CEntity& cameraEntity = scene.m_vEntities[renderCameraIndex];
                const CCameraComponent* pRenderCamera = cameraEntity.GetCameraComponent();
                if (pRenderCamera && pRenderCamera->m_Enabled && cameraEntity.GetTransformComponent())
                {
                    const Mat4 renderCameraWorld = quark::ComposeWorld(scene, renderCameraIndex);
                    canvasCamera.position = renderCameraWorld * Vec3{ 0.0f, 0.0f, 0.0f };
                    canvasCamera.target = renderCameraWorld * Vec3{ 0.0f, 0.0f, -1.0f };
                    canvasCamera.up = renderCameraWorld * Vec3{ 0.0f, 1.0f, 0.0f } - canvasCamera.position;
                    pRenderCamera->ApplyProjection(canvasCamera);
                }
            }

            Vec3 cameraForward = canvasCamera.target - canvasCamera.position;
            Vec3 cameraUp = canvasCamera.up;
            if (cameraForward.length() <= 0.000001f || cameraUp.length() <= 0.000001f)
            {
                continue;
            }
            cameraForward = cameraForward.normalized();
            cameraUp = cameraUp.normalized();
            Vec3 cameraRight = cameraForward.cross(cameraUp);
            if (cameraRight.length() <= 0.000001f)
            {
                continue;
            }
            cameraRight = cameraRight.normalized();
            cameraUp = cameraRight.cross(cameraForward).normalized();

            Mat4 cameraWorld = Mat4::identity();
            cameraWorld.m[0] = cameraRight.x;
            cameraWorld.m[1] = cameraRight.y;
            cameraWorld.m[2] = cameraRight.z;
            cameraWorld.m[4] = cameraUp.x;
            cameraWorld.m[5] = cameraUp.y;
            cameraWorld.m[6] = cameraUp.z;
            cameraWorld.m[8] = -cameraForward.x;
            cameraWorld.m[9] = -cameraForward.y;
            cameraWorld.m[10] = -cameraForward.z;
            cameraWorld.m[12] = canvasCamera.position.x;
            cameraWorld.m[13] = canvasCamera.position.y;
            cameraWorld.m[14] = canvasCamera.position.z;

            const float planeDistance = std::max(0.1f, pCanvas->m_PlaneDistance);
            const float planeHeight = canvasCamera.projection == CAMERA_ORTHOGRAPHIC
                ? canvasCamera.fovy
                : 2.0f * planeDistance * std::tan(canvasCamera.fovy * DEG2RAD * 0.5f);
            const float planeWidth = planeHeight * screenW / screenH;
            const Mat4 planeTransform = cameraWorld * Mat4::translation(0.0f, 0.0f, -planeDistance) *
                Mat4::translation(-planeWidth * 0.5f, -planeHeight * 0.5f, 0.0f) *
                Mat4::scale(planeWidth, planeHeight, 1.0f);

            BeginMode3D(canvasCamera);
            DisableBackfaceCulling();
            DrawModelEx(pCanvas->m_RuntimeQuadModel, planeTransform);
            EnableBackfaceCulling();
            EndMode3D();
        }
    }

    void CCanvasSystem::DrawCanvasGizmos(CScene& scene, int selectedEntityIndex, const Camera3D& camera)
    {
        for (int entityIndex = 0; entityIndex < static_cast<int>(scene.m_vEntities.size()); ++entityIndex)
        {
            CEntity& entity = scene.m_vEntities[entityIndex];
            CCanvasComponent* pCanvas = entity.GetCanvasComponent();
            if (!pCanvas || !pCanvas->m_Enabled || pCanvas->m_RenderMode != ECanvasRenderMode::WORLD_SPACE)
            {
                continue;
            }

            const bool isCanvasSelected = (selectedEntityIndex == entityIndex);
            bool isDescendantSelected = false;
            if (!isCanvasSelected && selectedEntityIndex >= 0 &&
                selectedEntityIndex < static_cast<int>(scene.m_vEntities.size()))
            {
                int p = scene.m_vEntities[selectedEntityIndex].m_ParentId;
                while (p >= 0)
                {
                    if (p == entityIndex || p == entity.m_Id)
                    {
                        isDescendantSelected = true;
                        break;
                    }
                    if (p < static_cast<int>(scene.m_vEntities.size()))
                    {
                        p = scene.m_vEntities[p].m_ParentId;
                    }
                    else
                    {
                        break;
                    }
                }
            }

            const Mat4 worldTransform = GetCanvasWorldMatrix(scene, entityIndex);
            const Vec2 pivot = { 0.5f, 0.5f };
            const float w = pCanvas->m_Width;
            const float h = pCanvas->m_Height;

            const Vec3 aCorners[4] = { worldTransform * Vec3{ -w * pivot.x, -h * pivot.y, 0.0f },
                                       worldTransform * Vec3{ w * (1.0f - pivot.x), -h * pivot.y, 0.0f },
                                       worldTransform * Vec3{ w * (1.0f - pivot.x), h * (1.0f - pivot.y), 0.0f },
                                       worldTransform * Vec3{ -w * pivot.x, h * (1.0f - pivot.y), 0.0f } };

            const Color gizmoColor = (isCanvasSelected || isDescendantSelected) ? WHITE : Color{ 100, 150, 220, 160 };

            for (int i = 0; i < 4; ++i)
            {
                DrawLine3D(aCorners[i], aCorners[(i + 1) % 4], gizmoColor);
            }

            if (isDescendantSelected && scene.m_vEntities[selectedEntityIndex].GetRectTransformComponent())
            {
                const Rectangle elemRect = ComputeElementCanvasRect(scene, selectedEntityIndex, { w, h });
                const Vec3 aElemCorners[4] = {
                    worldTransform * Vec3{ -w * pivot.x + elemRect.x, -h * pivot.y + elemRect.y, 0.002f },
                    worldTransform *
                        Vec3{ -w * pivot.x + elemRect.x + elemRect.width, -h * pivot.y + elemRect.y, 0.002f },
                    worldTransform *
                        Vec3{ -w * pivot.x + elemRect.x + elemRect.width, -h * pivot.y + elemRect.y + elemRect.height,
                              0.002f },
                    worldTransform *
                        Vec3{ -w * pivot.x + elemRect.x, -h * pivot.y + elemRect.y + elemRect.height, 0.002f }
                };

                for (int i = 0; i < 4; ++i)
                {
                    DrawLine3D(aElemCorners[i], aElemCorners[(i + 1) % 4], YELLOW);
                }
            }
        }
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
