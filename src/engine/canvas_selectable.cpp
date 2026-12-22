#include "engine/canvas_selectable.h"

#include "component.h"
#include "engine/canvas_hierarchy.h"
#include "entity.h"
#include "scene.h"
#include "scripting/script_call_guard.h"
#include "scripting/script_component.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>

namespace quark::ui
{
    namespace
    {
        bool SameColor(const Color& first, const Color& second)
        {
            return first.r == second.r && first.g == second.g && first.b == second.b && first.a == second.a;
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
    } // anonymous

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

    Color MultiplyColor(const Color& first, const Color& second)
    {
        return { static_cast<unsigned char>(static_cast<int>(first.r) * second.r / 255),
                 static_cast<unsigned char>(static_cast<int>(first.g) * second.g / 255),
                 static_cast<unsigned char>(static_cast<int>(first.b) * second.b / 255),
                 static_cast<unsigned char>(static_cast<int>(first.a) * second.a / 255) };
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
} // quark::ui
