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

    ui::SUiViewport CPixelPerfectRenderer::MakeUiViewport(const SPixelPerfectFrame& frame)
    {
        ui::SUiViewport viewport({ frame.m_Destination.x, frame.m_Destination.y },
                                 { static_cast<float>(frame.m_TargetWidth), static_cast<float>(frame.m_TargetHeight) });
        viewport.m_PointerScale = { 1.0f / frame.m_Zoom, 1.0f / frame.m_Zoom };
        return viewport;
    }

    Vec2 CPixelPerfectRenderer::ScreenToTarget(const SPixelPerfectFrame& frame, const Vec2& screenPoint)
    {
        return { (screenPoint.x - frame.m_Destination.x) / frame.m_Zoom,
                 (screenPoint.y - frame.m_Destination.y) / frame.m_Zoom };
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
