#ifndef __ENGINE_UI_CLIP_H__
#define __ENGINE_UI_CLIP_H__

#include "QuarkCore/QuarkCore.hpp"

namespace quark::ui
{
    class CUiClip
    {
    public:
        static CUiClip& Get();

        void SetCamera(const Camera2D* pCamera);
        void BeginRect(const Rectangle& rect) const;
        void BeginSoftRect(const Rectangle& rect, const Vec2& softness) const;

    private:
        CUiClip() = default;

        Rectangle ToScreen(const Rectangle& rect) const;

        const Camera2D* m_pCamera = nullptr;
    };
} // quark::ui

#endif // __ENGINE_UI_CLIP_H__
