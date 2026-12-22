#include "scripting/script_callbacks.h"

#include "component.h"
#include "engine/canvas_system.h"
#include "engine/localization.h"
#include "entity.h"
#include "QuarkCore/QuarkCore.hpp"
#include "QuarkEngine/SDK.h"
#include "scene.h"
#include "scripting/script_callback_utils.h"
#include "scripting/script_engine.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <utility>

namespace fs = std::filesystem;

namespace quark::script
{
    namespace
    {
        CCanvasGroupComponent* AcquireCanvasGroup(CScriptEntity* pEntity)
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            if (!pRaw || !pRaw->GetComponents())
            {
                return nullptr;
            }
            if (CCanvasGroupComponent* pGroup = pRaw->GetCanvasGroupComponent())
            {
                return pGroup;
            }
            auto pGroup = std::make_shared<CCanvasGroupComponent>();
            CCanvasGroupComponent* pResult = pGroup.get();
            pRaw->GetComponents()->AddComponent(std::move(pGroup));
            return pResult;
        }
    } // anonymous

    void RegisterUiCallbacks()
    {
        g_SceneCallbacks.pfnUiSetText = [](CScriptEntity* pEntity, const char* pText)
        {
            if (!pEntity || !pEntity->GetRawEntity() || !pText)
            {
                return;
            }
            CEntity* pRaw = pEntity->GetRawEntity();
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (pScene && pRaw->Get<CInputFieldComponent>())
            {
                quark::ui::CCanvasSystem::Get().SetInputText(*pScene, pScene->FindEntityIndexById(pRaw->m_Id), pText);
                return;
            }
            if (CTextComponent* pTextComp = pRaw->GetTextComponent())
            {
                pTextComp->m_Text = pText;
                pTextComp->m_LocalizationKey.clear();
            }
        };

        g_SceneCallbacks.pfnUiGetText = [](CScriptEntity* pEntity, char* pOutBuffer, int bufferSize) -> bool
        {
            if (!pEntity || !pEntity->GetRawEntity() || !pOutBuffer || bufferSize <= 0)
            {
                return false;
            }
            CEntity* pRaw = pEntity->GetRawEntity();
            if (const CInputFieldComponent* pField = pRaw->Get<CInputFieldComponent>())
            {
                std::snprintf(pOutBuffer, static_cast<size_t>(bufferSize), "%s", pField->m_Text.c_str());
                return true;
            }
            if (CTextComponent* pTextComp = pRaw->GetTextComponent())
            {
                std::snprintf(pOutBuffer, static_cast<size_t>(bufferSize), "%s", pTextComp->GetDisplayText().c_str());
                return true;
            }
            return false;
        };

        g_SceneCallbacks.pfnUiSetProgress = [](CScriptEntity* pEntity, float value)
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            CEntity* pRaw = pEntity->GetRawEntity();
            if (CProgressBarComponent* pProg = pRaw->GetProgressBarComponent())
            {
                pProg->m_Value = std::clamp(value, pProg->m_MinValue, pProg->m_MaxValue);
                return;
            }
            if (CSliderComponent* pSlider = pRaw->GetSliderComponent())
            {
                pSlider->m_Value = std::clamp(value, pSlider->m_MinValue, pSlider->m_MaxValue);
            }
        };

        g_SceneCallbacks.pfnUiGetProgress = [](CScriptEntity* pEntity) -> float
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return 0.0f;
            }
            CEntity* pRaw = pEntity->GetRawEntity();
            if (CProgressBarComponent* pProg = pRaw->GetProgressBarComponent())
            {
                return pProg->m_Value;
            }
            if (CSliderComponent* pSlider = pRaw->GetSliderComponent())
            {
                return pSlider->m_Value;
            }
            return 0.0f;
        };

        g_SceneCallbacks.pfnUiSetSliderValue = [](CScriptEntity* pEntity, float value)
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            if (CSliderComponent* pSlider = pEntity->GetRawEntity()->GetSliderComponent())
            {
                pSlider->m_Value = std::clamp(value, pSlider->m_MinValue, pSlider->m_MaxValue);
            }
        };

        g_SceneCallbacks.pfnUiGetSliderValue = [](CScriptEntity* pEntity) -> float
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return 0.0f;
            }
            if (CSliderComponent* pSlider = pEntity->GetRawEntity()->GetSliderComponent())
            {
                return pSlider->m_Value;
            }
            return 0.0f;
        };

        g_SceneCallbacks.pfnUiSetToggleValue = [](CScriptEntity* pEntity, bool checked)
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            if (CToggleComponent* pToggle = pEntity->GetRawEntity()->GetToggleComponent())
            {
                pToggle->m_IsOn = checked;
            }
        };

        g_SceneCallbacks.pfnUiGetToggleValue = [](CScriptEntity* pEntity) -> bool
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return false;
            }
            if (CToggleComponent* pToggle = pEntity->GetRawEntity()->GetToggleComponent())
            {
                return pToggle->m_IsOn;
            }
            return false;
        };

        g_SceneCallbacks.pfnUiSetVisible = [](CScriptEntity* pEntity, bool visible)
        {
            if (g_SceneCallbacks.pfnSetEntityActive)
            {
                g_SceneCallbacks.pfnSetEntityActive(pEntity, visible);
            }
        };

        g_SceneCallbacks.pfnUiIsVisible = [](CScriptEntity* pEntity) -> bool
        {
            return g_SceneCallbacks.pfnIsEntityActive ? g_SceneCallbacks.pfnIsEntityActive(pEntity) : false;
        };

        g_SceneCallbacks.pfnUiSetColor = [](CScriptEntity* pEntity, Color color)
        {
            if (!pEntity || !pEntity->GetRawEntity())
            {
                return;
            }
            CEntity* pRaw = pEntity->GetRawEntity();
            if (CTextComponent* pText = pRaw->GetTextComponent())
            {
                pText->m_Color = color;
            }
            if (CImageComponent* pImg = pRaw->GetImageComponent())
            {
                pImg->m_Color = color;
            }
            if (CPanelComponent* pPanel = pRaw->GetPanelComponent())
            {
                pPanel->m_BackgroundColor = color;
            }
            if (CProgressBarComponent* pProg = pRaw->GetProgressBarComponent())
            {
                pProg->m_FillColor = color;
            }
        };

        g_SceneCallbacks.pfnUiSetAlpha = [](CScriptEntity* pEntity, float alpha)
        {
            if (CCanvasGroupComponent* pGroup = AcquireCanvasGroup(pEntity))
            {
                pGroup->m_Alpha = std::isfinite(alpha) ? std::clamp(alpha, 0.0f, 1.0f) : 1.0f;
            }
        };

        g_SceneCallbacks.pfnUiGetAlpha = [](CScriptEntity* pEntity) -> float
        {
            const CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            const CCanvasGroupComponent* pGroup = pRaw ? pRaw->GetCanvasGroupComponent() : nullptr;
            return pGroup ? pGroup->m_Alpha : 1.0f;
        };

        g_SceneCallbacks.pfnUiSetInteractable = [](CScriptEntity* pEntity, bool interactable)
        {
            if (CCanvasGroupComponent* pGroup = AcquireCanvasGroup(pEntity))
            {
                pGroup->m_Interactable = interactable;
            }
        };

        g_SceneCallbacks.pfnUiIsInteractable = [](CScriptEntity* pEntity) -> bool
        {
            const CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            const CCanvasGroupComponent* pGroup = pRaw ? pRaw->GetCanvasGroupComponent() : nullptr;
            return pGroup ? pGroup->m_Interactable : true;
        };

        g_SceneCallbacks.pfnUiSetBlocksRaycasts = [](CScriptEntity* pEntity, bool blocks)
        {
            if (CCanvasGroupComponent* pGroup = AcquireCanvasGroup(pEntity))
            {
                pGroup->m_BlocksRaycasts = blocks;
            }
        };

        g_SceneCallbacks.pfnUiSetAnchoredPosition = [](CScriptEntity* pEntity, Vec2 position)
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            CUiRectTransformComponent* pRect = pRaw ? pRaw->GetRectTransformComponent() : nullptr;
            if (pRect && std::isfinite(position.x) && std::isfinite(position.y))
            {
                pRect->SetAnchoredPosition(position);
            }
        };

        g_SceneCallbacks.pfnUiGetAnchoredPosition = [](CScriptEntity* pEntity) -> Vec2
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            const CUiRectTransformComponent* pRect = pRaw ? pRaw->GetRectTransformComponent() : nullptr;
            return pRect ? pRect->m_AnchoredPosition : Vec2{ 0.0f, 0.0f };
        };

        g_SceneCallbacks.pfnUiGetPreferredSize = [](CScriptEntity* pEntity) -> Vec2
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            const CTextComponent* pText = pRaw ? pRaw->GetTextComponent() : nullptr;
            if (!pText || pText->GetDisplayText().empty())
            {
                return Vec2{ 0.0f, 0.0f };
            }
            return quark::ui::CCanvasSystem::Get().MeasureTextComponent(*pText, 0.0f);
        };

        g_SceneCallbacks.pfnUiSetSelected = [](CScriptEntity* pEntity)
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pScene)
            {
                return;
            }
            const CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            const int entityIndex = pRaw ? pScene->FindEntityIndexById(pRaw->m_Id) : -1;
            quark::ui::CCanvasSystem& canvasSystem = quark::ui::CCanvasSystem::Get();
            canvasSystem.SetSelected(*pScene, entityIndex);
            canvasSystem.ScrollIntoView(*pScene, canvasSystem.GetSelectedIndex(),
                                        CScriptEngine::Get().GetActiveViewportSize());
        };

        g_SceneCallbacks.pfnUiGetSelected = []() -> CScriptEntity*
        {
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            const int entityIndex = quark::ui::CCanvasSystem::Get().GetSelectedIndex();
            if (!pScene || entityIndex < 0 || entityIndex >= static_cast<int>(pScene->m_vEntities.size()))
            {
                return nullptr;
            }
            return AcquireScriptEntity(pScene->m_vEntities[entityIndex]);
        };

        g_SceneCallbacks.pfnUiSetLocalizedText =
            [](CScriptEntity* pEntity, const char* pKey, const char* const* apArguments, int argumentCount)
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            CTextComponent* pText = pRaw ? pRaw->GetTextComponent() : nullptr;
            if (!pText || !pKey)
            {
                return;
            }
            if (!quark::CLocalization::Get().HasKey(pKey))
            {
                TraceLog(LogLevel::Warn, "UI", TextFormat("The localization table has no key '%s'", pKey));
            }
            pText->m_LocalizationKey = pKey;
            pText->m_vLocalizationArguments = ReadArguments(apArguments, argumentCount);
        };

        g_SceneCallbacks.pfnUiAddClickListener = [](CScriptEntity* pEntity, void (*pfnInvoke)(void*),
                                                    void (*pfnDestroy)(void*), void* pUserData) -> std::uint64_t
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            const int entityId = pRaw && pRaw->GetButtonComponent() ? pRaw->m_Id : -1;
            CScriptEngine& engine = CScriptEngine::Get();
            return engine.GetUiClicks().AddListener(engine.GetCurrentScript(), entityId, pfnInvoke, pfnDestroy,
                                                    pUserData);
        };

        g_SceneCallbacks.pfnUiRemoveClickListener = [](std::uint64_t listenerId)
        {
            CScriptEngine::Get().GetUiClicks().RemoveListener(listenerId);
        };

        g_SceneCallbacks.pfnUiSetSizeDelta = [](CScriptEntity* pEntity, Vec2 sizeDelta)
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            if (CUiRectTransformComponent* pRect = pRaw ? pRaw->GetRectTransformComponent() : nullptr)
            {
                pRect->m_Size = sizeDelta;
            }
        };

        g_SceneCallbacks.pfnUiGetSizeDelta = [](CScriptEntity* pEntity) -> Vec2
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            const CUiRectTransformComponent* pRect = pRaw ? pRaw->GetRectTransformComponent() : nullptr;
            return pRect ? pRect->m_Size : Vec2{ 0.0f, 0.0f };
        };

        g_SceneCallbacks.pfnUiSetImage = [](CScriptEntity* pEntity, const char* pSprite)
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            CImageComponent* pImage = pRaw ? pRaw->GetImageComponent() : nullptr;
            if (!pImage)
            {
                return;
            }
            std::string sprite = pSprite ? pSprite : "";
            const std::string& projectPath = CScriptEngine::Get().GetActiveProjectPath();
            if (!sprite.empty() && !projectPath.empty() && fs::path(sprite).is_relative())
            {
                std::error_code error;
                const fs::path projectFile = fs::path(projectPath) / fs::path(sprite);
                if (fs::is_regular_file(projectFile, error))
                {
                    sprite = projectFile.lexically_normal().generic_string();
                }
            }
            pImage->m_SourceTexture = sprite;
        };

        g_SceneCallbacks.pfnUiGetImage = [](CScriptEntity* pEntity) -> const char*
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            const CImageComponent* pImage = pRaw ? pRaw->GetImageComponent() : nullptr;
            return pImage ? pImage->m_SourceTexture.c_str() : nullptr;
        };

        g_SceneCallbacks.pfnUiSetFontSize = [](CScriptEntity* pEntity, float fontSize)
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            if (CTextComponent* pText = pRaw ? pRaw->GetTextComponent() : nullptr)
            {
                pText->m_FontSize = std::max(1.0f, fontSize);
            }
        };

        g_SceneCallbacks.pfnUiGetFontSize = [](CScriptEntity* pEntity) -> float
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            const CTextComponent* pText = pRaw ? pRaw->GetTextComponent() : nullptr;
            return pText ? pText->m_FontSize : 0.0f;
        };

        g_SceneCallbacks.pfnUiSetScrollPosition = [](CScriptEntity* pEntity, Vec2 normalizedPosition)
        {
            CScriptEngine& engine = CScriptEngine::Get();
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            CScene* pScene = engine.GetActiveScene();
            if (!pRaw || !pScene || !pRaw->GetScrollViewComponent())
            {
                return;
            }
            const int entityIndex = pScene->FindEntityIndexById(pRaw->m_Id);
            quark::ui::CCanvasSystem::Get().SetScrollPosition(*pScene, entityIndex, normalizedPosition,
                                                              engine.GetActiveViewportSize());
        };

        g_SceneCallbacks.pfnUiGetScrollPosition = [](CScriptEntity* pEntity) -> Vec2
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            const CScrollViewComponent* pScroll = pRaw ? pRaw->GetScrollViewComponent() : nullptr;
            return pScroll ? pScroll->m_NormalizedPosition : Vec2{ 0.0f, 1.0f };
        };

        g_SceneCallbacks.pfnUiSetDropdownValue = [](CScriptEntity* pEntity, int index)
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (pRaw && pScene)
            {
                quark::ui::CCanvasSystem::Get().SetDropdownValue(*pScene, pScene->FindEntityIndexById(pRaw->m_Id),
                                                                 index);
            }
        };

        g_SceneCallbacks.pfnUiGetDropdownValue = [](CScriptEntity* pEntity) -> int
        {
            const CDropdownComponent* pDropdown = FindScriptComponent<CDropdownComponent>(pEntity);
            return pDropdown && !pDropdown->m_vOptions.empty() ? pDropdown->ClampValue(pDropdown->m_Value) : -1;
        };

        g_SceneCallbacks.pfnUiSetDropdownOptions =
            [](CScriptEntity* pEntity, const char* const* apOptions, int optionCount)
        {
            CDropdownComponent* pDropdown = FindScriptComponent<CDropdownComponent>(pEntity);
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pDropdown || !pScene)
            {
                return;
            }
            if (pDropdown->m_IsOpen)
            {
                quark::ui::CCanvasSystem::Get().CloseDropdown(*pScene);
            }
            pDropdown->m_vOptions.clear();
            for (const std::string& option : ReadArguments(apOptions, optionCount))
            {
                pDropdown->m_vOptions.push_back({ option, "" });
            }
            pDropdown->m_Value = pDropdown->ClampValue(pDropdown->m_Value);
        };

        g_SceneCallbacks.pfnUiGetDropdownOptionCount = [](CScriptEntity* pEntity) -> int
        {
            const CDropdownComponent* pDropdown = FindScriptComponent<CDropdownComponent>(pEntity);
            return pDropdown ? static_cast<int>(pDropdown->m_vOptions.size()) : 0;
        };

        g_SceneCallbacks.pfnUiGetDropdownOption = [](CScriptEntity* pEntity, int index, char* pOutBuffer,
                                                     int bufferSize) -> int
        {
            const CDropdownComponent* pDropdown = FindScriptComponent<CDropdownComponent>(pEntity);
            const bool valid = pDropdown && index >= 0 && index < static_cast<int>(pDropdown->m_vOptions.size());
            return CopyToBuffer(valid ? pDropdown->m_vOptions[static_cast<size_t>(index)].m_Text : std::string(),
                                pOutBuffer, bufferSize);
        };

        g_SceneCallbacks.pfnUiSetInputFieldActive = [](CScriptEntity* pEntity, bool active)
        {
            CEntity* pRaw = pEntity ? pEntity->GetRawEntity() : nullptr;
            CScene* pScene = CScriptEngine::Get().GetActiveScene();
            if (!pRaw || !pScene)
            {
                return;
            }
            const int entityIndex = pScene->FindEntityIndexById(pRaw->m_Id);
            if (active)
            {
                quark::ui::CCanvasSystem::Get().ActivateInputField(*pScene, entityIndex);
                return;
            }
            quark::ui::CCanvasSystem::Get().DeactivateInputField(*pScene, entityIndex);
        };

        g_SceneCallbacks.pfnUiIsInputFieldFocused = [](CScriptEntity* pEntity) -> bool
        {
            const CInputFieldComponent* pField = FindScriptComponent<CInputFieldComponent>(pEntity);
            return pField && pField->m_IsFocused;
        };
    }
} // quark::script
