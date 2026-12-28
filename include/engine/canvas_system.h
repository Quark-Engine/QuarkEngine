#ifndef __CANVAS_SYSTEM_H__
#define __CANVAS_SYSTEM_H__

#include "QuarkCore/QuarkCore.hpp"
#include "component.h"
#include "engine/bitmap_font.h"
#include "engine/ui_dropdown_list.h"
#include "engine/ui_navigation.h"
#include "engine/ui_text.h"
#include "scene.h"

#include <cfloat>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

class CViewportState;

namespace quark::ui
{
    struct SUiViewport
    {
        Vec2 m_WindowPos = { 0.0f, 0.0f };
        Vec2 m_WindowSize = { 0.0f, 0.0f };
        Vec2 m_PointerScale = { 1.0f, 1.0f };

        SUiViewport() = default;
        SUiViewport(const Vec2& pos, const Vec2& size) : m_WindowPos(pos), m_WindowSize(size)
        {
        }
        SUiViewport(float x, float y, float w, float h) : m_WindowPos{ x, y }, m_WindowSize{ w, h }
        {
        }
        SUiViewport(const CViewportState& viewport);

        Vec2 ToViewportSpace(const Vec2& screenPoint) const
        {
            return { m_WindowPos.x + (screenPoint.x - m_WindowPos.x) * m_PointerScale.x,
                     m_WindowPos.y + (screenPoint.y - m_WindowPos.y) * m_PointerScale.y };
        }
    };

    struct SCanvasHitResult
    {
        int m_CanvasEntityIndex = -1;
        int m_HitEntityIndex = -1;
        Vec2 m_CanvasLocalPoint = { 0.0f, 0.0f };
        float m_RayDistance = FLT_MAX;
        bool m_Hit = false;
    };

    struct SCanvasGroupState
    {
        float m_Alpha = 1.0f;
        bool m_Interactable = true;
        bool m_BlocksRaycasts = true;
    };

    struct SScreenCanvasLayout
    {
        float m_ScreenWidth = 0.0f;
        float m_ScreenHeight = 0.0f;
        float m_Scale = 1.0f;
        float m_CanvasWidth = 0.0f;
        float m_CanvasHeight = 0.0f;
    };

    struct SCanvasDrawContext
    {
        CCanvasComponent* m_pCanvas = nullptr;
        Vec2 m_CanvasSize = { 0.0f, 0.0f };
        Vec2 m_Origin = { 0.0f, 0.0f };
        Vec2 m_Scale = { 1.0f, 1.0f };
        double m_Time = 0.0;
    };

    class CCanvasSystem
    {
    public:
        static CCanvasSystem& Get();
        static bool HasActiveUi(const CScene& scene);
        static bool HasCanvasOnDisplay(const CScene& scene, int display);
        static int GetCanvasDisplay(const CScene& scene, const CCanvasComponent& canvas);
        void SetActiveDisplay(int display)
        {
            m_ActiveDisplay = display;
        }

        void Initialize();
        void Shutdown();

        void ApplyLayoutGroups(CScene& scene, const Vec2& viewportSize = { 1920.0f, 1080.0f });
        void ApplyCanvasLayoutGroups(CScene& scene, int canvasEntityIndex, const Vec2& canvasSize, float scale = 1.0f);

        Rectangle ComputeElementCanvasRect(const CScene& scene, int entityIndex, const Vec2& canvasSize) const;
        Mat4 ComputeElementCanvasTransform(const CScene& scene, int entityIndex, const Vec2& canvasSize) const;
        float ComputeScreenSpaceCanvasScale(const CScene& scene, int canvasEntityIndex, const Vec2& viewportSize) const;
        Vec2 ResolveCanvasSize(const CScene& scene, int canvasEntityIndex, const Vec2& viewportSize) const;
        Mat4 GetCanvasWorldMatrix(const CScene& scene, int canvasEntityIndex);

        bool RaycastWorldCanvas(const CScene& scene, const CCanvasComponent& canvas, const Mat4& canvasWorldTransform,
                                const Ray& ray, Vec2& outCanvasPoint, float& outDistance);

        SCanvasHitResult PickUiElement(CScene& scene, const Ray& ray, const Camera3D& camera,
                                       float maxDistance = 1000.0f);
        SCanvasHitResult PickScreenSpaceUiElement(CScene& scene, const SUiViewport& viewport, const Vec2& screenPoint);

        void UpdateInteraction(CScene& scene, const SUiViewport& viewport, const Camera3D& camera, bool interactive,
                               const SUiViewport* pWorldViewport = nullptr);

        void UpdateCanvasTextures(CScene& scene);

        void RenderWorldSpaceCanvases(CScene& scene, const Camera3D& camera);
        void Render2DCanvases(CScene& scene, const SUiViewport& viewport, int selectedEntityIndex);
        void PrepareScreenSpaceCanvases(CScene& scene, const SUiViewport& viewport, EUiCanvasViewport viewportKind);
        void RenderScreenSpaceCanvases(CScene& scene, const SUiViewport& viewport, Vec2 mousePosInViewport,
                                       bool interactive, const Camera3D& activeCamera, EUiCanvasViewport viewportKind);

        void DrawCanvasGizmos(CScene& scene, int selectedEntityIndex, const Camera3D& camera);
        int FindCanvasForEntity(const CScene& scene, int entityIndex) const;
        void SetScrollPosition(CScene& scene, int entityIndex, const Vec2& normalizedPosition,
                               const Vec2& viewportSize);
        void SetSelected(CScene& scene, int entityIndex);
        int GetSelectedIndex() const
        {
            return m_SelectedEntityIndex;
        }
        void UpdateSelection(CScene& scene);
        void SetKeyboardEnabled(bool enabled)
        {
            m_KeyboardEnabled = enabled;
        }
        void ActivateInputField(CScene& scene, int entityIndex);
        void SetInputText(CScene& scene, int entityIndex, const std::string& text);
        void DeactivateInputField(CScene& scene, int entityIndex);
        bool OpenDropdown(CScene& scene, int entityIndex, const Vec2& viewportSize);
        void CloseDropdown(CScene& scene);
        void SetDropdownValue(CScene& scene, int entityIndex, int value);
        const CUiDropdownList& GetDropdownList() const
        {
            return m_DropdownList;
        }
        bool IsHiddenElement(const CScene& scene, int entityIndex, int previewIndex = -1) const;
        void Navigate(CScene& scene, int direction, const Vec2& viewportSize);
        void ScrollIntoView(CScene& scene, int entityIndex, const Vec2& viewportSize);
        Vec2 MeasureTextComponent(const CTextComponent& text, float maxWidth, float scale = 1.0f);
        SCanvasGroupState ResolveCanvasGroup(const CScene& scene, int entityIndex) const;

        Vec2 ScreenToCanvas(const CCanvasComponent& canvas, const Mat4& canvasWorldMatrix, const Camera3D& camera,
                            const SUiViewport& viewport, const Vec2& screenPoint);
        Vec3 CanvasToWorld(const CCanvasComponent& canvas, const Mat4& canvasWorldMatrix, const Vec2& canvasPoint);
        Vec2 WorldToCanvas(const CCanvasComponent& canvas, const Mat4& canvasWorldMatrix, const Vec3& worldPoint);

        std::string ResolveAssetPath(const std::string& path);
        const quark::CBitmapFont* AcquireBitmapFont(const std::string& fontPath);

    private:
        CCanvasSystem() = default;
        ~CCanvasSystem() = default;

        void RenderCanvasElements(CScene& scene, int canvasEntityIndex, CCanvasComponent& canvas, float canvasWidth,
                                  float canvasHeight, float originX = 0.0f, float originY = 0.0f, float scaleX = 1.0f,
                                  float scaleY = 1.0f);
        void RenderElementRecursive(CScene& scene, const SCanvasDrawContext& context, int entityIndex,
                                    const Rectangle& clipRect, bool hasClip, int stencilDepth, int depth);
        void DrawElementGraphics(CScene& scene, const SCanvasDrawContext& context, int entityIndex,
                                 const Rectangle& clipRect, bool hasClip);
        const Texture2D* AcquireSharedSprite(const std::string& spritePath, bool highResolution = false);
        void UnloadSharedSprites();
        void UpdateDrivenRects(CScene& scene, int canvasEntityIndex);
        void UpdateSelectableVisuals(CScene& scene, int canvasEntityIndex, double now);
        bool HasCanvasChildren(const CScene& scene, int canvasEntityIndex) const;
        int RaycastCanvasGraphics(const CScene& scene, int canvasEntityIndex, const Vec2& canvasSize,
                                  const Vec2& canvasPoint) const;
        bool ResolvePointerOnCanvas(const CScene& scene, int canvasEntityIndex, const SUiViewport& viewport,
                                    const Camera3D& camera, const Vec2& screenPoint, Vec2& outCanvasPoint,
                                    Vec2& outCanvasSize);
        bool IsSelectableInteractable(const CScene& scene, int entityIndex) const;
        void DispatchUiEvent(CScene& scene, int entityIndex, EUiEventType event);
        void InvokePersistentCalls(CScene& scene, int ownerIndex, std::vector<SUiPersistentCall> vCalls,
                                   const char* pEventName);
        void SynchronizeSelection(CScene& scene);
        void ApplyFirstSelection(CScene& scene);
        void DispatchCancel(CScene& scene);
        void RequireSceneGlyphs(const CScene& scene);
        int FindNavigableSelectable(const CScene& scene, int entityIndex, int direction, const Vec2& canvasSize) const;
        void ClickSelectable(CScene& scene, int entityIndex, const Vec2& viewportSize);
        void UpdateKeyboard(CScene& scene, const Vec2& viewportSize);
        void UpdateInputField(CScene& scene, int entityIndex, const Vec2& viewportSize);
        void SubmitInputField(CScene& scene, int entityIndex);
        void PressInputField(CScene& scene, int entityIndex, const Vec2& canvasPoint, const Vec2& canvasSize);
        void DragInputField(CScene& scene, int entityIndex, const Vec2& canvasPoint, const Vec2& canvasSize);
        bool LayoutInputField(const CScene& scene, int entityIndex, const Vec2& canvasSize, STextBlock& outBlock,
                              STextLayout& outLayout);
        int FindInputPosition(const CScene& scene, int entityIndex, const Vec2& canvasPoint, const Vec2& canvasSize);
        void SynchronizeTextInput(const CScene& scene);
        void UpdateDropdownList(CScene& scene, bool pointerValid, const Vec2& canvasPoint, const Vec2& viewportSize);
        void ChooseDropdownOption(CScene& scene, int option);
        void RenderDropdownOptions(CScene& scene, const SCanvasDrawContext& context, int itemIndex,
                                   const Rectangle& clipRect, bool hasClip, int stencilDepth, int depth);
        void SetToggleValue(CScene& scene, int entityIndex, bool isOn);
        void SetSliderValue(CScene& scene, int entityIndex, float value);
        void BeginSliderDrag(CScene& scene, int sliderIndex, const Vec2& canvasPoint, const Vec2& canvasSize);
        void UpdateSliderDrag(CScene& scene, int sliderIndex, const Vec2& canvasPoint, const Vec2& canvasSize);
        bool IsPointInsideClipHierarchy(const CScene& scene, int entityIndex, int canvasEntityIndex,
                                        const Vec2& canvasSize, const Vec2& canvasPoint) const;
        void EnsureQuadModel(CCanvasComponent& canvas);
        std::vector<int> CollectScreenSpaceCanvases(CScene& scene, EUiCanvasViewport viewportKind);
        SScreenCanvasLayout LayoutScreenSpaceCanvas(CScene& scene, int entityIndex, const SUiViewport& viewport,
                                                    EUiCanvasViewport viewportKind);
        void CollectCanvasElementsRecursive(const CScene& scene, int parentIndex, std::vector<int>& vOutIndices) const;
        Mat4 ComputeElementCanvasTransformRecursive(const CScene& scene, int entityIndex, const Vec2& canvasSize,
                                                    int depth) const;

        int m_ActiveDisplay = 0;
        int m_HoveredEntityIndex = -1;
        int m_PressedEntityIndex = -1;
        int m_SelectedEntityIndex = -1;
        CUiNavigation m_Navigation;
        CUiDropdownList m_DropdownList;
        bool m_DrawingDropdownList = false;
        int m_PreviewEntityIndex = -1;
        bool m_KeyboardEnabled = true;
        bool m_TextInputStarted = false;
        int m_InputPressPosition = 0;
        double m_InputPressTime = -1.0;
        std::uint64_t m_LocalizationRevision = 0;
        int m_ActiveCanvasIndex = -1;
        Vec2 m_PointerDownPosition = { 0.0f, 0.0f };
        bool m_DragStarted = false;
        bool m_Initialized = false;
        bool m_SoftClipActive = false;
        Rectangle m_SoftClipRect = {};
        Vec2 m_SoftClipSoftness = { 0.0f, 0.0f };
        std::unordered_map<std::string, Texture2D> m_SharedSprites;
        std::unordered_map<std::string, quark::CBitmapFont> m_BitmapFonts;
        RendererType m_SharedSpriteBackend = RendererType::Auto;
    };
} // quark::ui

#endif // __CANVAS_SYSTEM_H__
