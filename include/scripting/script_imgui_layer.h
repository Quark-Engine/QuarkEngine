#ifndef __SCRIPTING_SCRIPT_IMGUI_LAYER_H__
#define __SCRIPTING_SCRIPT_IMGUI_LAYER_H__

#include "QuarkCore/QuarkCore.hpp"
#include "QuarkEngine/ScriptImGui.h"

#include <unordered_map>
#include <vector>

class CDynamicLibrary;
struct ImDrawData;

namespace quark::script
{
    struct SScriptImGuiFrame
    {
        Vec2 m_DisplaySize = { 0.0f, 0.0f };
        Vec2 m_MousePosition = { 0.0f, 0.0f };
        bool m_InputEnabled = false;
        bool m_Standalone = false;
    };

    class CScriptImGuiLayer
    {
    public:
        CScriptImGuiLayer() = default;
        CScriptImGuiLayer(const CScriptImGuiLayer&) = delete;
        CScriptImGuiLayer& operator=(const CScriptImGuiLayer&) = delete;
        ~CScriptImGuiLayer();

        void Bind(const CDynamicLibrary& library);
        void Unbind();
        void BeginFrame(const SScriptImGuiFrame& frame, float deltaTime);
        void EndFrame();
        void SetDefaultCursor(MouseCursor cursor);
        void Render();

        bool IsBound() const
        {
            return m_pContext != nullptr;
        }

        bool IsFrameOpen() const
        {
            return m_FrameOpen;
        }

        bool WantsMouse() const
        {
            return m_pContext && m_Output.m_WantCaptureMouse;
        }

        bool WantsKeyboard() const
        {
            return m_pContext && (m_Output.m_WantCaptureKeyboard || m_Output.m_WantTextInput);
        }

    private:
        void CollectKeyboard(bool inputEnabled);
        void UpdateTextInput(bool inputEnabled);
        void UpdateMouseCursor(bool inputEnabled);
        void UpdateTextures(ImDrawData& drawData);
        void DrawLists(const ImDrawData& drawData);
        void FlushVertices(unsigned long long textureId);
        Texture2D ResolveTexture(unsigned long long textureId) const;
        void ReleaseTextures();

        FImGuiCreate m_pfnCreate = nullptr;
        FImGuiDestroy m_pfnDestroy = nullptr;
        FImGuiNewFrame m_pfnNewFrame = nullptr;
        FImGuiEndFrame m_pfnEndFrame = nullptr;
        FImGuiRender m_pfnRender = nullptr;
        void* m_pContext = nullptr;
        bool m_FrameOpen = false;
        bool m_Standalone = false;
        bool m_TextInputStarted = false;
        int m_AppliedCursor = -1;
        MouseCursor m_DefaultCursor = MOUSE_CURSOR_DEFAULT;
        Vec2 m_DisplaySize = { 0.0f, 0.0f };
        SImGuiFrameOutput m_Output;
        std::vector<SImGuiKeyEvent> m_vKeyEvents;
        std::vector<unsigned int> m_vCharacters;
        std::vector<bool> m_vKeyDown;
        std::unordered_map<unsigned long long, Texture2D> m_Textures;
        std::vector<SColoredVertex2D> m_vVertices;
    };
} // quark::script

#endif // __SCRIPTING_SCRIPT_IMGUI_LAYER_H__
