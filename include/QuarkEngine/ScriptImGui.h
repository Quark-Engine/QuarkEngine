#ifndef __QUARK_ENGINE_SCRIPT_IMGUI_H__
#define __QUARK_ENGINE_SCRIPT_IMGUI_H__

namespace quark::script
{
    struct SImGuiKeyEvent
    {
        int m_Key = 0;
        bool m_Down = false;
    };

    struct SImGuiFrameInput
    {
        float m_DisplayWidth = 0.0f;
        float m_DisplayHeight = 0.0f;
        float m_DeltaTime = 0.0f;
        float m_MouseX = 0.0f;
        float m_MouseY = 0.0f;
        bool m_MouseValid = false;
        bool m_aMouseDown[5] = {};
        float m_WheelX = 0.0f;
        float m_WheelY = 0.0f;
        bool m_Focused = false;
        const SImGuiKeyEvent* m_pKeyEvents = nullptr;
        int m_KeyEventCount = 0;
        const unsigned int* m_pCharacters = nullptr;
        int m_CharacterCount = 0;
    };

    struct SImGuiFrameOutput
    {
        bool m_WantCaptureMouse = false;
        bool m_WantCaptureKeyboard = false;
        bool m_WantTextInput = false;
        int m_MouseCursor = 0;
    };

    using FImGuiCreate = void* (*)();
    using FImGuiDestroy = void (*)(void* pContext);
    using FImGuiNewFrame = void (*)(void* pContext, const SImGuiFrameInput* pInput, SImGuiFrameOutput* pOutput);
    using FImGuiEndFrame = void (*)(void* pContext);
    using FImGuiRender = void* (*)(void* pContext);
} // quark::script

#endif // __QUARK_ENGINE_SCRIPT_IMGUI_H__
