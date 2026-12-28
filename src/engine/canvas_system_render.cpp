#include "engine/canvas_system.h"

#include "component.h"
#include "engine/bitmap_font.h"
#include "engine/canvas_builtin_sprites.h"
#include "engine/canvas_controls.h"
#include "engine/canvas_draw.h"
#include "engine/canvas_geometry.h"
#include "engine/canvas_hierarchy.h"
#include "engine/canvas_selectable.h"
#include "engine/canvas_text.h"
#include "engine/localization.h"
#include "engine/profiler.h"
#include "engine/transform.h"
#include "engine/ui_clip.h"
#include "engine/ui_font_cache.h"
#include "engine/ui_text.h"
#include "entity.h"
#include "models.h"
#include "QuarkCore/QuarkCore.hpp"
#include "scene.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

namespace quark::ui
{
    namespace
    {
        constexpr int MAX_MASK_STENCIL_DEPTH = 8;
        constexpr float PERCENTAGE_HEIGHT_RATIO = 0.65f;
        constexpr float PERCENTAGE_MIN_SIZE = 10.0f;

        bool Overlaps(const Rectangle& first, const Rectangle& second)
        {
            return first.x < second.x + second.width && second.x < first.x + first.width &&
                first.y < second.y + second.height && second.y < first.y + first.height;
        }

        bool Contains(const Rectangle& outer, const Rectangle& inner)
        {
            return inner.x >= outer.x && inner.y >= outer.y && inner.x + inner.width <= outer.x + outer.width &&
                inner.y + inner.height <= outer.y + outer.height;
        }

        Rectangle ComputeGraphicBounds(const CEntity& entity, const Mat4& transform, const Rectangle& rect,
                                       float canvasHeight, const Vec2& origin)
        {
            constexpr float EDGE = 1.0f;
            std::vector<SEffectPass> vPasses;
            CollectEffectPasses(entity, WHITE, vPasses);
            vPasses.push_back({ { 0.0f, 0.0f }, WHITE });
            Vec2 minimum = { std::numeric_limits<float>::max(), std::numeric_limits<float>::max() };
            Vec2 maximum = { std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest() };
            for (const SEffectPass& pass : vPasses)
            {
                const Rectangle bounds = TransformCanvasRectToScreenBounds(
                    transform * Mat4::translation(pass.m_Offset.x, pass.m_Offset.y, 0.0f), rect, canvasHeight, origin.x,
                    origin.y);
                minimum = { std::min(minimum.x, bounds.x), std::min(minimum.y, bounds.y) };
                maximum = { std::max(maximum.x, bounds.x + bounds.width),
                            std::max(maximum.y, bounds.y + bounds.height) };
            }
            return { minimum.x - EDGE, minimum.y - EDGE, maximum.x - minimum.x + EDGE * 2.0f,
                     maximum.y - minimum.y + EDGE * 2.0f };
        }
    } // anonymous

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

    void CCanvasSystem::RenderCanvasElements(CScene& scene, int canvasEntityIndex, CCanvasComponent& canvas,
                                             float canvasWidth, float canvasHeight, float originX, float originY,
                                             float scaleX, float scaleY)
    {
        const SSceneHierarchyScope hierarchyScope(scene);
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
        const Rectangle graphicBounds = hasClip
            ? ComputeGraphicBounds(entity, elementTransform, rect, renderedCanvasHeight, context.m_Origin)
            : Rectangle{};
        const bool outsideClip = hasClip && !Overlaps(graphicBounds, clipRect);
        const bool insideClip = hasClip && !m_SoftClipActive && Contains(clipRect, graphicBounds);
        const auto beginClip = [&](bool maskable)
        {
            if (!hasClip || !maskable || insideClip)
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

        if (CPanelComponent* pPanel = entity.GetPanelComponent(); pPanel && pPanel->m_Enabled && !outsideClip)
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

        if (CImageComponent* pImage = entity.GetImageComponent();
            pImage && pImage->m_Enabled && !(outsideClip && pImage->m_Maskable))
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

        CScrollViewComponent* pScroll = entity.GetScrollViewComponent();
        CProgressBarComponent* pProgress = entity.GetProgressBarComponent();
        const bool controlClipped = !outsideClip && (pScroll || pProgress) && beginClip(true);
        if (pScroll && !outsideClip)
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

        if (pProgress && !outsideClip)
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
                    CTextComponent percentage;
                    percentage.m_Text = std::to_string(static_cast<int>(std::round(t * 100.0f))) + "%";
                    percentage.m_FontSize = std::max(PERCENTAGE_MIN_SIZE, rect.height * PERCENTAGE_HEIGHT_RATIO);
                    percentage.m_VerticalOverflow = EUiTextOverflow::WRAP;
                    STextDrawContext percentageContext;
                    percentageContext.m_Time = context.m_Time;
                    percentageContext.m_Opacity = groupState.m_Alpha;
                    percentageContext.m_Clip = clipRect;
                    percentageContext.m_HasClip = hasClip && !controlClipped;
                    percentageContext.m_PixelPerfect = canvas.m_PixelPerfect;
                    DrawCanvasText(percentage, percentageContext, elementTransform, rect, renderedCanvasHeight, originX,
                                   originY, pProgress->m_TextColor);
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
        const SProfilerScope profilerScope("Canvas Textures", EProfilerCategory::UI);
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
        const SProfilerScope profilerScope("World Canvases", EProfilerCategory::UI);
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

    void CCanvasSystem::PrepareScreenSpaceCanvases(CScene& scene, const SUiViewport& viewport,
                                                   EUiCanvasViewport viewportKind)
    {
        const SProfilerScope profilerScope("Canvas Preparation", EProfilerCategory::UI);
        const int viewportIndex = static_cast<int>(viewportKind);
        for (int entityIndex : CollectScreenSpaceCanvases(scene, viewportKind))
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
        const SProfilerScope profilerScope("Screen Canvases", EProfilerCategory::UI);
        for (int entityIndex : CollectScreenSpaceCanvases(scene, viewportKind))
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
} // quark::ui
