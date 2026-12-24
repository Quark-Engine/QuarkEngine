#ifndef __EDITOR_COMPONENTS_UI_H__
#define __EDITOR_COMPONENTS_UI_H__
#include "component.h"
#include "entity.h"
#include "imgui.h"
#include <string>

class CEditor;

class CComponentUIHelper
{
public:
    static void DrawEntityInspector(CEditor& editor, CEntity& entity, Shader shader);

    static void DrawTransformComponent(CEditor& editor, CEntity& entity, CTransformComponent* pTransform);
    static void DrawMeshComponent(CEditor& editor, CEntity& entity, CMeshComponent* pMesh);
    static void DrawLightComponent(CEditor& editor, CEntity& entity, CLightComponent* pLight, Shader shader);
    static void DrawMaterialComponent(CEditor& editor, CEntity& entity, CMaterialComponent* pMaterial);
    static void DrawCollisionComponent(CEditor& editor, CEntity& entity, CCollisionComponent* pCollision);
    static void DrawRigidbodyComponent(CEditor& editor, CEntity& entity, CRigidbodyComponent* pBody);
    static void Draw3dTextComponent(CEditor& editor, CEntity& entity, CText3DComponent* pText);
    static void DrawUiRectTransformComponent(CEditor& editor, CEntity& entity,
                                             CUiRectTransformComponent* pRectTransform);
    static void DrawCameraComponent(CEditor& editor, CEntity& entity, CCameraComponent* pCamera);
    static void DrawCanvasComponent(CEditor& editor, CEntity& entity, CCanvasComponent* pCanvas);
    static void DrawCanvasScalerComponent(CEditor& editor, CEntity& entity, CCanvasScalerComponent* pScaler);
    static void DrawGraphicRaycasterComponent(CEditor& editor, CEntity& entity, CGraphicRaycasterComponent* pRaycaster);
    static void DrawImageComponent(CEditor& editor, CEntity& entity, CImageComponent* pImage);
    static void DrawPanelComponent(CEditor& editor, CEntity& entity, CPanelComponent* pPanel);
    static void DrawButtonComponent(CEditor& editor, CEntity& entity, CButtonComponent* pButton);
    static void DrawUiTextComponent(CEditor& editor, CEntity& entity, CTextComponent* pText);
    static void DrawSliderComponent(CEditor& editor, CEntity& entity, CSliderComponent* pSlider);
    static void DrawToggleComponent(CEditor& editor, CEntity& entity, CToggleComponent* pToggle);
    static void DrawInputFieldComponent(CEditor& editor, CEntity& entity, CInputFieldComponent* pField);
    static void DrawDropdownComponent(CEditor& editor, CEntity& entity, CDropdownComponent* pDropdown);
    static void DrawToggleGroupComponent(CEditor& editor, CEntity& entity, CToggleGroupComponent* pGroup);
    static void DrawProgressBarComponent(CEditor& editor, CEntity& entity, CProgressBarComponent* pProgressBar);
    static void DrawScrollViewComponent(CEditor& editor, CEntity& entity, CScrollViewComponent* pScrollView);
    static void DrawHorizontalLayoutComponent(CEditor& editor, CEntity& entity, CHorizontalLayoutComponent* pLayout);
    static void DrawVerticalLayoutComponent(CEditor& editor, CEntity& entity, CVerticalLayoutComponent* pLayout);
    static void DrawGridLayoutComponent(CEditor& editor, CEntity& entity, CGridLayoutComponent* pLayout);
    static void DrawCanvasGroupComponent(CEditor& editor, CEntity& entity, CCanvasGroupComponent* pGroup);
    static void DrawMaskComponent(CEditor& editor, CEntity& entity, CMaskComponent* pMask);
    static void DrawRectMask2DComponent(CEditor& editor, CEntity& entity, CRectMask2DComponent* pRectMask);
    static void DrawPixelPerfectCameraComponent(CEditor& editor, CEntity& entity,
                                                CPixelPerfectCameraComponent* pPixelPerfect);
    static void DrawAudioSourceComponent(CEditor& editor, CEntity& entity, CAudioSourceComponent* pAudio);
    static void DrawParticleSystemComponent(CEditor& editor, CEntity& entity, CParticleSystemComponent* pParticles);
    static void DrawSpriteRendererComponent(CEditor& editor, CEntity& entity, CSpriteRendererComponent* pRenderer);
    static void DrawLight2DComponent(CEditor& editor, CEntity& entity, CLight2DComponent* pLight);
    static void DrawShadowCaster2DComponent(CEditor& editor, CEntity& entity, CShadowCaster2DComponent* pCaster);
    static void DrawRigidbody2DComponent(CEditor& editor, CEntity& entity, CRigidbody2DComponent* pBody);
    static void DrawCollider2DComponent(CEditor& editor, CEntity& entity, CCollider2DComponent* pCollider);
    static void DrawTilemapComponent(CEditor& editor, CEntity& entity, CTilemapComponent* pTilemap);
    static void DrawAnimatorComponent(CEditor& editor, CEntity& entity, CAnimatorComponent* pAnimator);
    static void DrawAspectRatioFitterComponent(CEditor& editor, CEntity& entity, CAspectRatioFitterComponent* pFitter);
    static void DrawContentSizeFitterComponent(CEditor& editor, CEntity& entity, CContentSizeFitterComponent* pFitter);
    static void DrawLayoutElementComponent(CEditor& editor, CEntity& entity, CLayoutElementComponent* pElement);
    static void DrawEffectComponent(CEditor& editor, CEntity& entity, Color& effectColor, Vec2& effectDistance,
                                    bool& useGraphicAlpha);
    static void DrawEventTriggerComponent(CEditor& editor, CEntity& entity, CEventTriggerComponent* pTrigger);
    static void PrepareAddedUiComponent(CEntity& entity, IComponent& component);
    static void DrawAddComponentPopup(CEditor& editor, CEntity& entity);
    static bool CanAddComponentByType(CEditor& editor, CEntity& entity, const std::string& typeName,
                                      const std::string& scriptName);
    static bool AddComponentByType(CEditor& editor, CEntity& entity, const std::string& typeName,
                                   const std::string& scriptName);
    static void DrawScriptComponent(CEditor& editor, CEntity& entity, CScriptComponent* pScript);
};

#endif // __EDITOR_COMPONENTS_UI_H__
