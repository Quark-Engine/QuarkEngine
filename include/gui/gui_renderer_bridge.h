#ifndef __GUI_RENDERER_BRIDGE_H__
#define __GUI_RENDERER_BRIDGE_H__

#include "QuarkGUI/QuarkGUI.h"

class CScene;

namespace quark
{
    namespace gui
    {
        void EnsureGuiBackendInstalled();
        void ShutdownGuiBackend();
        void SetGuiFontSearchDirectory(const std::string& directory);
        void SetGuiScissorCamera2D(const Camera2D* pCamera);
        void BeginGuiScissorRect(const Rectangle& rect);
        void BeginGuiSoftClipRect(const Rectangle& rect, float softnessX, float softnessY);

        SGuiInputState GatherGuiInputState(Vec2 mousePosInViewport);

        void RenderSceneGui(CScene& scene, Vec2 mousePosInViewport, bool interactive);

        bool SceneHasActiveUiWidgets(const CScene& scene);
        bool IsPointOverSceneGui(CScene& scene, Vec2 mousePosInViewport);

        void DrawUiText(const char* text, float x, float y, float fontSize, const char* pFontPath, int fontStyle,
                        Color color);
        void DrawUiTextTransformed(const char* text, float x, float y, float fontSize, const char* pFontPath,
                                   int fontStyle, Color color, float rotation, float spacing);
        Vec2 MeasureUiText(const char* text, float fontSize, const char* pFontPath, int fontStyle);
    } // gui
} // quark

#endif // __GUI_RENDERER_BRIDGE_H__
