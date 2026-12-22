#ifndef __QUARK_ENGINE_SCRIPT_IMGUI_BRIDGE_INL__
#define __QUARK_ENGINE_SCRIPT_IMGUI_BRIDGE_INL__

#include "QuarkEngine/ScriptImGui.h"
#include "imgui/imgui.h"

#include <cfloat>
#include <cstdio>

namespace quark::script
{
    void ImGuiDrawCallbackNone(const ImDrawList*, const ImDrawCmd*)
    {
    }

    void ImGuiAssertFailed(const char* pExpression, const char* pFile, int line)
    {
        static int s_ReportedCount = 0;
        if (s_ReportedCount >= 32)
        {
            return;
        }
        ++s_ReportedCount;
        char aMessage[512];
        std::snprintf(aMessage, sizeof(aMessage), "ImGui assertion failed: %s", pExpression ? pExpression : "");
        if (g_DebugCallbacks.pfnLog)
        {
            g_DebugCallbacks.pfnLog(2, aMessage, pFile, line);
        }
    }
} // quark::script

extern "C" QUARK_SCRIPT_API void* QuarkImGuiCreate()
{
    ImGuiContext* pContext = ImGui::CreateContext();
    ImGui::SetCurrentContext(pContext);
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    io.BackendRendererName = "QuarkCore";
    io.BackendPlatformName = "QuarkEngine";
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset |
        ImGuiBackendFlags_HasMouseCursors;
    io.ConfigErrorRecoveryEnableAssert = false;
    io.ConfigErrorRecoveryEnableDebugLog = true;
    io.ConfigErrorRecoveryEnableTooltip = true;
    ImGuiPlatformIO& platformIo = ImGui::GetPlatformIO();
    platformIo.DrawCallback_ResetRenderState = ::quark::script::ImGuiDrawCallbackNone;
    platformIo.DrawCallback_SetSamplerLinear = ::quark::script::ImGuiDrawCallbackNone;
    platformIo.DrawCallback_SetSamplerNearest = ::quark::script::ImGuiDrawCallbackNone;
    platformIo.DrawCallback_SetSamplerFromTex = ::quark::script::ImGuiDrawCallbackNone;
    io.Fonts->AddFontDefault();
    ImGui::StyleColorsDark();
    return pContext;
}

extern "C" QUARK_SCRIPT_API void QuarkImGuiDestroy(void* pContext)
{
    if (pContext)
    {
        ImGui::DestroyContext(static_cast<ImGuiContext*>(pContext));
    }
}

extern "C" QUARK_SCRIPT_API void QuarkImGuiNewFrame(void* pContext, const ::quark::script::SImGuiFrameInput* pInput,
                                                    ::quark::script::SImGuiFrameOutput* pOutput)
{
    if (!pContext || !pInput)
    {
        return;
    }
    ImGui::SetCurrentContext(static_cast<ImGuiContext*>(pContext));
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(pInput->m_DisplayWidth > 1.0f ? pInput->m_DisplayWidth : 1.0f,
                            pInput->m_DisplayHeight > 1.0f ? pInput->m_DisplayHeight : 1.0f);
    io.DeltaTime = pInput->m_DeltaTime > 0.0f ? pInput->m_DeltaTime : 1.0f / 60.0f;
    io.AddFocusEvent(pInput->m_Focused);
    if (pInput->m_MouseValid)
    {
        io.AddMousePosEvent(pInput->m_MouseX, pInput->m_MouseY);
    }
    else
    {
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    }
    for (int button = 0; button < 5; ++button)
    {
        io.AddMouseButtonEvent(button, pInput->m_aMouseDown[button]);
    }
    if (pInput->m_WheelX != 0.0f || pInput->m_WheelY != 0.0f)
    {
        io.AddMouseWheelEvent(pInput->m_WheelX, pInput->m_WheelY);
    }
    for (int index = 0; index < pInput->m_KeyEventCount; ++index)
    {
        const ::quark::script::SImGuiKeyEvent& event = pInput->m_pKeyEvents[index];
        io.AddKeyEvent(static_cast<ImGuiKey>(event.m_Key), event.m_Down);
    }
    for (int index = 0; index < pInput->m_CharacterCount; ++index)
    {
        io.AddInputCharacter(pInput->m_pCharacters[index]);
    }
    const int mouseCursor = static_cast<int>(ImGui::GetMouseCursor());
    ImGui::NewFrame();
    if (pOutput)
    {
        pOutput->m_WantCaptureMouse = io.WantCaptureMouse;
        pOutput->m_WantCaptureKeyboard = io.WantCaptureKeyboard;
        pOutput->m_WantTextInput = io.WantTextInput;
        pOutput->m_MouseCursor = mouseCursor;
    }
}

extern "C" QUARK_SCRIPT_API void QuarkImGuiEndFrame(void* pContext)
{
    if (!pContext)
    {
        return;
    }
    ImGui::SetCurrentContext(static_cast<ImGuiContext*>(pContext));
    ImGui::EndFrame();
}

extern "C" QUARK_SCRIPT_API void* QuarkImGuiRender(void* pContext)
{
    if (!pContext)
    {
        return nullptr;
    }
    ImGui::SetCurrentContext(static_cast<ImGuiContext*>(pContext));
    ImGui::Render();
    return ImGui::GetDrawData();
}

#endif // __QUARK_ENGINE_SCRIPT_IMGUI_BRIDGE_INL__
