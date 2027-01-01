#include "test_harness.h"

#include "QuarkCore/QuarkCore.hpp"
#include "scripting/script_touch_input.h"

#include <SDL3/SDL.h>

void PumpInput();

namespace
{
    void PushFinger(SDL_EventType type, SDL_FingerID fingerId)
    {
        SDL_Event event{};
        event.type = type;
        event.tfinger.touchID = 1;
        event.tfinger.fingerID = fingerId;
        event.tfinger.pressure = 0.5f;
        SDL_PushEvent(&event);
    }

    int FindTouchIndex(int touchId)
    {
        for (int i = 0; i < GetTouchPointCount(); ++i)
        {
            if (GetTouchPoint(i).m_Id == touchId)
            {
                return i;
            }
        }
        return -1;
    }

    class CEventsScope
    {
    public:
        CEventsScope()
        {
            m_Ready = SDL_InitSubSystem(SDL_INIT_EVENTS);
        }

        ~CEventsScope()
        {
            PumpInput();
            PumpInput();
            SDL_QuitSubSystem(SDL_INIT_EVENTS);
        }

        bool IsReady() const
        {
            return m_Ready;
        }

    private:
        bool m_Ready = false;
    };
} // anonymous

TEST(TouchInput, fingers_go_through_phases)
{
    const CEventsScope events;
    CHECK(events.IsReady());
    PumpInput();
    CHECK(GetTouchPointCount() == 0);

    PushFinger(SDL_EVENT_FINGER_DOWN, 100);
    PushFinger(SDL_EVENT_FINGER_DOWN, 200);
    PumpInput();
    CHECK(GetTouchPointCount() == 2);
    CHECK(GetTouchPoint(0).m_Id == 0);
    CHECK(GetTouchPoint(1).m_Id == 1);
    CHECK(GetTouchPoint(0).m_Phase == TOUCH_PHASE_BEGAN);
    CHECK(GetTouchPoint(0).m_Pressure == 0.5f);

    PushFinger(SDL_EVENT_FINGER_MOTION, 200);
    PumpInput();
    CHECK(GetTouchPoint(FindTouchIndex(0)).m_Phase == TOUCH_PHASE_STATIONARY);
    CHECK(GetTouchPoint(FindTouchIndex(1)).m_Phase == TOUCH_PHASE_MOVED);

    PushFinger(SDL_EVENT_FINGER_UP, 100);
    PushFinger(SDL_EVENT_FINGER_CANCELED, 200);
    PumpInput();
    CHECK(GetTouchPointCount() == 2);
    CHECK(GetTouchPoint(FindTouchIndex(0)).m_Phase == TOUCH_PHASE_ENDED);
    CHECK(GetTouchPoint(FindTouchIndex(1)).m_Phase == TOUCH_PHASE_CANCELED);

    PumpInput();
    CHECK(GetTouchPointCount() == 0);
    CHECK(GetTouchPoint(0).m_Id == -1);
}

TEST(TouchInput, quick_tap_begins_before_it_ends)
{
    const CEventsScope events;
    PumpInput();
    PushFinger(SDL_EVENT_FINGER_DOWN, 300);
    PushFinger(SDL_EVENT_FINGER_UP, 300);
    PumpInput();
    CHECK(GetTouchPointCount() == 1);
    CHECK(GetTouchPoint(0).m_Phase == TOUCH_PHASE_BEGAN);

    PumpInput();
    CHECK(GetTouchPointCount() == 1);
    CHECK(GetTouchPoint(0).m_Phase == TOUCH_PHASE_ENDED);

    PumpInput();
    CHECK(GetTouchPointCount() == 0);

    PushFinger(SDL_EVENT_FINGER_DOWN, 350);
    PushFinger(SDL_EVENT_FINGER_CANCELED, 350);
    PumpInput();
    CHECK(GetTouchPoint(0).m_Phase == TOUCH_PHASE_BEGAN);
    PumpInput();
    CHECK(GetTouchPoint(0).m_Phase == TOUCH_PHASE_CANCELED);
    PumpInput();
    CHECK(GetTouchPointCount() == 0);
}

TEST(TouchInput, lifted_finger_id_is_reused)
{
    const CEventsScope events;
    PumpInput();
    PushFinger(SDL_EVENT_FINGER_DOWN, 400);
    PushFinger(SDL_EVENT_FINGER_DOWN, 500);
    PumpInput();
    PushFinger(SDL_EVENT_FINGER_UP, 400);
    PumpInput();
    PumpInput();
    PushFinger(SDL_EVENT_FINGER_DOWN, 600);
    PumpInput();
    CHECK(GetTouchPointCount() == 2);
    CHECK(FindTouchIndex(0) >= 0);
    CHECK(GetTouchPoint(FindTouchIndex(0)).m_Phase == TOUCH_PHASE_BEGAN);
    CHECK(GetTouchPoint(FindTouchIndex(1)).m_Phase == TOUCH_PHASE_STATIONARY);

    PushFinger(SDL_EVENT_FINGER_UP, 500);
    PushFinger(SDL_EVENT_FINGER_UP, 600);
    PumpInput();
    PumpInput();
    CHECK(GetTouchPointCount() == 0);
}

TEST(TouchInput, script_touches_follow_core_touches)
{
    const CEventsScope events;
    PumpInput();
    PushFinger(SDL_EVENT_FINGER_DOWN, 700);
    PumpInput();

    quark::script::CScriptTouchInput touchInput;
    touchInput.Update(true, true, true);
    CHECK(touchInput.GetCount() == 1);
    quark::script::STouch touch;
    CHECK(touchInput.GetTouch(0, touch));
    CHECK(touch.m_FingerId == 0);
    CHECK(touch.m_Phase == quark::script::ETouchPhase::BEGAN);
    CHECK(!touchInput.GetTouch(1, touch));

    touchInput.Update(true, false, true);
    CHECK(touchInput.GetCount() == 0);

    touchInput.Reset();
    CHECK(touchInput.GetCount() == 0);

    PushFinger(SDL_EVENT_FINGER_UP, 700);
    PumpInput();
    PumpInput();
    CHECK(GetTouchPointCount() == 0);
}
