#include "scripting/script_touch_input.h"

#include "QuarkCore/QuarkCore.hpp"

namespace quark::script
{
    namespace
    {
        ETouchPhase ToScriptPhase(ETouchPointPhase phase)
        {
            switch (phase)
            {
                case TOUCH_PHASE_MOVED:
                    return ETouchPhase::MOVED;
                case TOUCH_PHASE_STATIONARY:
                    return ETouchPhase::STATIONARY;
                case TOUCH_PHASE_ENDED:
                    return ETouchPhase::ENDED;
                case TOUCH_PHASE_CANCELED:
                    return ETouchPhase::CANCELED;
                default:
                    return ETouchPhase::BEGAN;
            }
        }
    } // anonymous

    void CScriptTouchInput::Update(bool simulateWithMouse, bool acceptInput, bool pointerInViewport)
    {
        m_vTouches.clear();
        const int touchCount = ::GetTouchPointCount();
        if (touchCount > 0)
        {
            m_Simulating = false;
            if (!acceptInput)
            {
                return;
            }
            for (int i = 0; i < touchCount; ++i)
            {
                const STouchPoint point = ::GetTouchPoint(i);
                STouch touch;
                touch.m_FingerId = point.m_Id;
                touch.m_Position = point.m_Position;
                touch.m_DeltaPosition = point.m_Delta;
                touch.m_StartPosition = point.m_StartPosition;
                touch.m_Phase = ToScriptPhase(point.m_Phase);
                touch.m_Pressure = point.m_Pressure;
                m_vTouches.push_back(touch);
            }
            return;
        }
        if (!simulateWithMouse)
        {
            m_Simulating = false;
            return;
        }
        UpdateSimulated(acceptInput && pointerInViewport);
    }

    void CScriptTouchInput::UpdateSimulated(bool acceptInput)
    {
        const Vec2 mouse = ::GetMousePosition();
        STouch touch;
        touch.m_FingerId = 0;
        touch.m_Pressure = 1.0f;
        if (!m_Simulating)
        {
            if (!acceptInput || !::IsMouseButtonPressed(MOUSE_BUTTON_LEFT))
            {
                return;
            }
            m_Simulating = true;
            m_SimulatedStart = mouse;
            m_SimulatedPosition = mouse;
            touch.m_Position = mouse;
            touch.m_StartPosition = mouse;
            touch.m_Phase = ETouchPhase::BEGAN;
            m_vTouches.push_back(touch);
            return;
        }

        touch.m_DeltaPosition = { mouse.x - m_SimulatedPosition.x, mouse.y - m_SimulatedPosition.y };
        touch.m_Position = mouse;
        touch.m_StartPosition = m_SimulatedStart;
        m_SimulatedPosition = mouse;
        if (!::IsMouseButtonDown(MOUSE_BUTTON_LEFT))
        {
            touch.m_Phase = ETouchPhase::ENDED;
            m_Simulating = false;
        }
        else
        {
            const bool moved = touch.m_DeltaPosition.x != 0.0f || touch.m_DeltaPosition.y != 0.0f;
            touch.m_Phase = moved ? ETouchPhase::MOVED : ETouchPhase::STATIONARY;
        }
        m_vTouches.push_back(touch);
    }

    void CScriptTouchInput::Reset()
    {
        m_vTouches.clear();
        m_Simulating = false;
    }

    int CScriptTouchInput::GetCount() const
    {
        return static_cast<int>(m_vTouches.size());
    }

    bool CScriptTouchInput::GetTouch(int index, STouch& outTouch) const
    {
        if (index < 0 || index >= static_cast<int>(m_vTouches.size()))
        {
            return false;
        }
        outTouch = m_vTouches[static_cast<size_t>(index)];
        return true;
    }
} // quark::script
