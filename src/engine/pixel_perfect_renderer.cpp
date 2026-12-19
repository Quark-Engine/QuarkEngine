#include "engine/pixel_perfect_renderer.h"

#include "scene.h"

namespace quark
{
    const CPixelPerfectCameraComponent* CPixelPerfectRenderer::FindActiveCamera(const CScene& scene)
    {
        for (const CEntity& entity : scene.m_vEntities)
        {
            const CCameraComponent* pCamera = entity.GetCameraComponent();
            if (!pCamera || !pCamera->m_Enabled || !entity.GetTransformComponent())
            {
                continue;
            }
            const CPixelPerfectCameraComponent* pPixelPerfect = entity.Get<CPixelPerfectCameraComponent>();
            return pPixelPerfect && pPixelPerfect->m_Enabled ? pPixelPerfect : nullptr;
        }
        return nullptr;
    }

    ui::SUiViewport CPixelPerfectRenderer::MakeUiViewport(const SPixelPerfectFrame& frame,
                                                          const ui::SUiViewport& outerViewport)
    {
        const Vec2 outerScale = outerViewport.m_PointerScale;
        ui::SUiViewport viewport({ outerViewport.m_WindowPos.x + frame.m_Destination.x / outerScale.x,
                                   outerViewport.m_WindowPos.y + frame.m_Destination.y / outerScale.y },
                                 { static_cast<float>(frame.m_TargetWidth), static_cast<float>(frame.m_TargetHeight) });
        viewport.m_PointerScale = { outerScale.x / frame.m_Zoom, outerScale.y / frame.m_Zoom };
        return viewport;
    }

    bool CPixelPerfectRenderer::BeginFrame(const SPixelPerfectFrame& frame)
    {
        if (m_Target.id == 0 || m_Target.texture.width != frame.m_TargetWidth ||
            m_Target.texture.height != frame.m_TargetHeight)
        {
            Unload();
            m_Target = LoadRenderTexture(frame.m_TargetWidth, frame.m_TargetHeight);
            if (m_Target.id != 0)
            {
                SetTextureFilter(m_Target.texture, TEXTURE_FILTER_POINT);
            }
        }
        if (!IsRenderTextureValid(m_Target))
        {
            return false;
        }
        BeginTextureMode(m_Target);
        return true;
    }

    void CPixelPerfectRenderer::EndFrame(const SPixelPerfectFrame& frame)
    {
        EndTextureMode();
        Present(frame);
    }

    void CPixelPerfectRenderer::Present(const SPixelPerfectFrame& frame)
    {
        if (m_Target.id == 0)
        {
            return;
        }
        ClearBackground(BLACK);
        const float width = static_cast<float>(m_Target.texture.width);
        const float height = static_cast<float>(m_Target.texture.height);
        DrawTexturePro(m_Target.texture, Rectangle{ 0.0f, height, width, -height }, frame.m_Destination,
                       Vec2{ 0.0f, 0.0f }, 0.0f, WHITE);
    }

    void CPixelPerfectRenderer::Unload()
    {
        if (m_Target.id != 0)
        {
            UnloadRenderTexture(m_Target);
            m_Target = {};
        }
    }
} // quark
