#include "scripting/script_callbacks.h"

#include "input_map.h"
#include "QuarkEngine/SDK.h"
#include "scripting/script_engine.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <string>

namespace quark::script
{
    void RegisterInputCallbacks()
    {
        g_InputCallbacks.pfnIsKeyDown = [](int key) -> bool
        {
            if (!CScriptEngine::Get().IsCursorLocked() && !CScriptEngine::Get().IsViewportHovered())
            {
                return false;
            }
            if (CScriptEngine::Get().IsImGuiCapturingKeyboard())
            {
                return false;
            }
            return ::IsKeyDown(static_cast<KeyboardKey>(key));
        };

        g_InputCallbacks.pfnIsKeyPressed = [](int key) -> bool
        {
            if (!CScriptEngine::Get().IsCursorLocked() && !CScriptEngine::Get().IsViewportHovered())
            {
                return false;
            }
            if (CScriptEngine::Get().IsImGuiCapturingKeyboard())
            {
                return false;
            }
            return ::IsKeyPressed(static_cast<KeyboardKey>(key));
        };

        g_InputCallbacks.pfnIsKeyReleased = [](int key) -> bool
        {
            if (!CScriptEngine::Get().IsCursorLocked() && !CScriptEngine::Get().IsViewportHovered())
            {
                return false;
            }
            if (CScriptEngine::Get().IsImGuiCapturingKeyboard())
            {
                return false;
            }
            return ::IsKeyReleased(static_cast<KeyboardKey>(key));
        };

        g_InputCallbacks.pfnIsKeyUp = [](int key) -> bool
        {
            if (!CScriptEngine::Get().IsCursorLocked() && !CScriptEngine::Get().IsViewportHovered())
            {
                return true;
            }
            if (CScriptEngine::Get().IsImGuiCapturingKeyboard())
            {
                return true;
            }
            return ::IsKeyUp(static_cast<KeyboardKey>(key));
        };

        g_InputCallbacks.pfnIsMouseButtonDown = [](int button) -> bool
        {
            if (!CScriptEngine::Get().IsCursorLocked() && !CScriptEngine::Get().IsViewportHovered())
            {
                return false;
            }
            if (CScriptEngine::Get().IsImGuiCapturingMouse())
            {
                return false;
            }
            return ::IsMouseButtonDown(static_cast<MouseButton>(button));
        };

        g_InputCallbacks.pfnIsMouseButtonPressed = [](int button) -> bool
        {
            if (!CScriptEngine::Get().IsCursorLocked() && !CScriptEngine::Get().IsViewportHovered())
            {
                return false;
            }
            if (CScriptEngine::Get().IsImGuiCapturingMouse())
            {
                return false;
            }
            return ::IsMouseButtonPressed(static_cast<MouseButton>(button));
        };

        g_InputCallbacks.pfnIsMouseButtonReleased = [](int button) -> bool
        {
            if (!CScriptEngine::Get().IsCursorLocked() && !CScriptEngine::Get().IsViewportHovered())
            {
                return false;
            }
            if (CScriptEngine::Get().IsImGuiCapturingMouse())
            {
                return false;
            }
            return ::IsMouseButtonReleased(static_cast<MouseButton>(button));
        };

        g_InputCallbacks.pfnIsMouseButtonUp = [](int button) -> bool
        {
            if (!CScriptEngine::Get().IsCursorLocked() && !CScriptEngine::Get().IsViewportHovered())
            {
                return true;
            }
            if (CScriptEngine::Get().IsImGuiCapturingMouse())
            {
                return true;
            }
            return ::IsMouseButtonUp(static_cast<MouseButton>(button));
        };

        g_InputCallbacks.pfnGetMousePosition = []() -> Vec2
        {
            return CScriptEngine::Get().ToViewportPointer(::GetMousePosition());
        };

        g_InputCallbacks.pfnGetMouseDelta = []() -> Vec2
        {
            if (!CScriptEngine::Get().IsCursorLocked())
            {
                return Vec2{ 0.0f, 0.0f };
            }
            if (CScriptEngine::Get().IsMouseDeltaDiscarded())
            {
                ::GetMouseDelta();
                return Vec2{ 0.0f, 0.0f };
            }
            Vec2 delta = ::GetMouseDelta();
            if (delta.x * delta.x + delta.y * delta.y > 40000.0f)
            {
                return Vec2{ 0.0f, 0.0f };
            }
            return delta;
        };

        g_InputCallbacks.pfnGetMouseWheelMove = []() -> float
        {
            if (!CScriptEngine::Get().IsCursorLocked() && !CScriptEngine::Get().IsViewportHovered())
            {
                return 0.0f;
            }
            if (CScriptEngine::Get().IsImGuiCapturingMouse())
            {
                return 0.0f;
            }
            return ::GetMouseWheelMove();
        };

        g_InputCallbacks.pfnSetCursorLocked = [](bool locked)
        {
            CScriptEngine::Get().SetCursorLocked(locked);
        };

        g_InputCallbacks.pfnIsCursorLocked = []() -> bool
        {
            return CScriptEngine::Get().IsCursorLocked();
        };

        g_InputCallbacks.pfnSetCursorVisible = [](bool visible)
        {
            try
            {
                if (visible)
                {
                    ::ShowCursor();
                }
                else
                {
                    ::HideCursor();
                }
            }
            catch (...)
            {
            }
        };

        g_InputCallbacks.pfnIsCursorVisible = []() -> bool
        {
            try
            {
                return !::IsCursorHidden();
            }
            catch (...)
            {
                return true;
            }
        };

        g_InputCallbacks.pfnIsViewportHovered = []() -> bool
        {
            return CScriptEngine::Get().IsViewportHovered();
        };

        g_InputCallbacks.pfnIsActionDown = [](const char* pAction) -> bool
        {
            if (!pAction || !CScriptEngine::Get().IsViewportHovered() ||
                CScriptEngine::Get().IsImGuiCapturingKeyboard() || CScriptEngine::Get().IsImGuiCapturingMouse())
            {
                return false;
            }
            return CScriptEngine::Get().GetInputMap().IsActionDown(pAction);
        };

        g_InputCallbacks.pfnIsActionPressed = [](const char* pAction) -> bool
        {
            if (!pAction || !CScriptEngine::Get().IsViewportHovered() ||
                CScriptEngine::Get().IsImGuiCapturingKeyboard() || CScriptEngine::Get().IsImGuiCapturingMouse())
            {
                return false;
            }
            return CScriptEngine::Get().GetInputMap().IsActionPressed(pAction);
        };

        g_InputCallbacks.pfnIsActionReleased = [](const char* pAction) -> bool
        {
            if (!pAction || !CScriptEngine::Get().IsViewportHovered() ||
                CScriptEngine::Get().IsImGuiCapturingKeyboard() || CScriptEngine::Get().IsImGuiCapturingMouse())
            {
                return false;
            }
            return CScriptEngine::Get().GetInputMap().IsActionReleased(pAction);
        };

        g_InputCallbacks.pfnGetActionAxis = [](const char* pNegAction, const char* pPosAction) -> float
        {
            if (!pNegAction || !pPosAction || !CScriptEngine::Get().IsViewportHovered() ||
                CScriptEngine::Get().IsImGuiCapturingKeyboard() || CScriptEngine::Get().IsImGuiCapturingMouse())
            {
                return 0.0f;
            }
            return CScriptEngine::Get().GetInputMap().GetActionAxis(pNegAction, pPosAction);
        };

        g_InputCallbacks.pfnRebindAction = [](const char* pAction, int bindingType, int code, int gamepadIndex,
                                              int slotIndex) -> bool
        {
            if (!pAction)
            {
                return false;
            }
            SInputBinding binding;
            if (bindingType == 1)
            {
                binding.m_Type = EInputBindingType::MOUSE_BUTTON;
            }
            else if (bindingType == 2)
            {
                binding.m_Type = EInputBindingType::GAMEPAD_BUTTON;
            }
            else
            {
                binding.m_Type = EInputBindingType::KEY;
            }
            binding.m_Code = code;
            binding.m_GamepadIndex = gamepadIndex;
            return CScriptEngine::Get().GetInputMap().RebindAction(pAction, binding, slotIndex);
        };

        g_InputCallbacks.pfnGetActionBindingName = [](const char* pAction, char* pOutBuf, int bufSize)
        {
            if (!pOutBuf || bufSize <= 0)
            {
                return;
            }
            pOutBuf[0] = '\0';
            if (!pAction)
            {
                return;
            }
            const std::string display = CScriptEngine::Get().GetInputMap().GetActionBindingsDisplay(pAction);
            const size_t copyLen = std::min(display.size(), static_cast<size_t>(bufSize - 1));
            std::memcpy(pOutBuf, display.data(), copyLen);
            pOutBuf[copyLen] = '\0';
        };

        g_InputCallbacks.pfnSaveBindings = []() -> bool
        {
            return CScriptEngine::Get().SaveRuntimeInputBindings();
        };

        g_InputCallbacks.pfnLoadBindings = []() -> bool
        {
            return CScriptEngine::Get().LoadRuntimeInputBindings();
        };

        g_InputCallbacks.pfnResetBindings = []()
        {
            CScriptEngine::Get().GetInputMap().ResetToDefaults();
        };

        g_InputCallbacks.pfnIsGamepadAvailable = [](int gamepad) -> bool
        {
            return ::IsGamepadAvailable(gamepad);
        };

        g_InputCallbacks.pfnGetGamepadCount = []() -> int
        {
            return ::GetGamepadCount();
        };

        g_InputCallbacks.pfnIsGamepadButtonDown = [](int gamepad, int button) -> bool
        {
            if (!CScriptEngine::Get().IsViewportHovered())
            {
                return false;
            }
            return ::IsGamepadAvailable(gamepad) && ::IsGamepadButtonDown(gamepad, button);
        };

        g_InputCallbacks.pfnIsGamepadButtonPressed = [](int gamepad, int button) -> bool
        {
            if (!CScriptEngine::Get().IsViewportHovered())
            {
                return false;
            }
            return ::IsGamepadAvailable(gamepad) && ::IsGamepadButtonPressed(gamepad, button);
        };

        g_InputCallbacks.pfnIsGamepadButtonReleased = [](int gamepad, int button) -> bool
        {
            if (!CScriptEngine::Get().IsViewportHovered())
            {
                return false;
            }
            return ::IsGamepadAvailable(gamepad) && ::IsGamepadButtonReleased(gamepad, button);
        };

        g_InputCallbacks.pfnGetGamepadAxis = [](int gamepad, int axis) -> float
        {
            if (!CScriptEngine::Get().IsViewportHovered() || !::IsGamepadAvailable(gamepad))
            {
                return 0.0f;
            }
            return ::GetGamepadAxisMovement(gamepad, axis);
        };

        g_InputCallbacks.pfnSetGamepadVibration = [](int gamepad, float lowFreq, float highFreq, float durationSeconds)
        {
            if (::IsGamepadAvailable(gamepad))
            {
                ::SetGamepadVibration(gamepad, lowFreq, highFreq, durationSeconds);
            }
        };

        g_InputCallbacks.pfnGetTouchCount = []() -> int
        {
            return CScriptEngine::Get().GetTouchInput().GetCount();
        };

        g_InputCallbacks.pfnGetTouch = [](int index, STouch* pOutTouch) -> bool
        {
            const CScriptEngine& engine = CScriptEngine::Get();
            STouch touch;
            if (!pOutTouch || !engine.GetTouchInput().GetTouch(index, touch))
            {
                return false;
            }
            const Vec2 scale = engine.GetViewportPointerScale();
            touch.m_Position = engine.ToViewportPointer(touch.m_Position);
            touch.m_StartPosition = engine.ToViewportPointer(touch.m_StartPosition);
            touch.m_DeltaPosition = { touch.m_DeltaPosition.x * scale.x, touch.m_DeltaPosition.y * scale.y };
            *pOutTouch = touch;
            return true;
        };

        g_InputCallbacks.pfnIsTouchSupported = []() -> bool
        {
            return CScriptEngine::Get().IsTouchSimulated() || ::IsTouchAvailable();
        };

        g_TimeCallbacks.pfnGetDeltaTime = []() -> float
        {
            return CScriptEngine::Get().GetClock().m_DeltaTime * CScriptEngine::Get().GetClock().m_TimeScale;
        };

        g_TimeCallbacks.pfnGetUnscaledDeltaTime = []() -> float
        {
            return CScriptEngine::Get().GetClock().m_DeltaTime;
        };

        g_TimeCallbacks.pfnGetFixedDeltaTime = []() -> float
        {
            return CScriptEngine::Get().GetClock().m_FixedDeltaTime;
        };

        g_TimeCallbacks.pfnSetFixedDeltaTime = [](float fixedStep)
        {
            CScriptEngine::Get().GetClock().m_FixedDeltaTime = std::clamp(fixedStep, 0.001f, 1.0f);
        };

        g_TimeCallbacks.pfnGetTime = []() -> double
        {
            return CScriptEngine::Get().GetClock().m_AccumulatedTime;
        };

        g_TimeCallbacks.pfnGetTimeScale = []() -> float
        {
            return CScriptEngine::Get().GetClock().m_TimeScale;
        };

        g_TimeCallbacks.pfnSetTimeScale = [](float scale)
        {
            CScriptEngine::Get().GetClock().m_TimeScale = std::max(0.0f, scale);
        };
    }
} // quark::script
