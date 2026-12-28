#ifndef __ENGINE_PIXEL_PERFECT_RENDERER_H__
#define __ENGINE_PIXEL_PERFECT_RENDERER_H__

#include "QuarkCore/QuarkCore.hpp"
#include "component.h"
#include "engine/canvas_system.h"

class CScene;

namespace quark
{
    class CPixelPerfectRenderer
    {
    public:
        static const CPixelPerfectCameraComponent* FindActiveCamera(const CScene& scene, int display = 0);
        static ui::SUiViewport MakeUiViewport(const SPixelPerfectFrame& frame, const ui::SUiViewport& outerViewport);

        bool BeginFrame(const SPixelPerfectFrame& frame);
        void EndFrame(const SPixelPerfectFrame& frame);
        void Present(const SPixelPerfectFrame& frame);
        void Unload();

    private:
        RenderTexture2D m_Target = {};
    };
} // quark

#endif // __ENGINE_PIXEL_PERFECT_RENDERER_H__
