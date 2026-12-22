#include "engine/ui_clip.h"

#include <algorithm>
#include <cmath>

namespace quark::ui
{
    namespace
    {
        constexpr float PIXEL_TOLERANCE = 0.01f;
    } // anonymous

    CUiClip& CUiClip::Get()
    {
        static CUiClip s_Instance;
        return s_Instance;
    }

    void CUiClip::SetCamera(const Camera2D* pCamera)
    {
        m_pCamera = pCamera;
    }

    Rectangle CUiClip::ToScreen(const Rectangle& rect) const
    {
        if (!m_pCamera)
        {
            return rect;
        }
        const Vec2 first = GetWorldToScreen2D({ rect.x, rect.y }, *m_pCamera);
        const Vec2 second = GetWorldToScreen2D({ rect.x + rect.width, rect.y + rect.height }, *m_pCamera);
        const float left = std::min(first.x, second.x);
        const float top = std::min(first.y, second.y);
        return { left, top, std::max(first.x, second.x) - left, std::max(first.y, second.y) - top };
    }

    void CUiClip::BeginRect(const Rectangle& rect) const
    {
        const Rectangle screen = ToScreen(rect);
        const int left = static_cast<int>(std::ceil(screen.x - PIXEL_TOLERANCE));
        const int top = static_cast<int>(std::ceil(screen.y - PIXEL_TOLERANCE));
        const int right = static_cast<int>(std::floor(screen.x + screen.width + PIXEL_TOLERANCE));
        const int bottom = static_cast<int>(std::floor(screen.y + screen.height + PIXEL_TOLERANCE));
        BeginScissorMode(left, top, std::max(0, right - left), std::max(0, bottom - top));
    }

    void CUiClip::BeginSoftRect(const Rectangle& rect, const Vec2& softness) const
    {
        const float zoom = m_pCamera ? m_pCamera->zoom : 1.0f;
        BeginSoftClipMode(ToScreen(rect), softness.x * zoom, softness.y * zoom);
    }
} // quark::ui
