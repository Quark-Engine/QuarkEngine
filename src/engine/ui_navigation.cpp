#include "engine/ui_navigation.h"

#include <array>
#include <cmath>

namespace quark::ui
{
    namespace
    {
        constexpr int MAX_GAMEPADS = 4;
        constexpr int LEFT_STICK_X = 0;
        constexpr int LEFT_STICK_Y = 1;
        constexpr float STICK_THRESHOLD = 0.6f;
        constexpr double REPEAT_DELAY = 0.5;
        constexpr double REPEAT_INTERVAL = 0.1;
        constexpr std::array<KeyboardKey, 4> A_KEYS = { KEY_UP, KEY_RIGHT, KEY_DOWN, KEY_LEFT };
        constexpr std::array<int, 4> A_BUTTONS = { GAMEPAD_BUTTON_LEFT_FACE_UP, GAMEPAD_BUTTON_LEFT_FACE_RIGHT,
                                                   GAMEPAD_BUTTON_LEFT_FACE_DOWN, GAMEPAD_BUTTON_LEFT_FACE_LEFT };

        bool IsButtonPressed(int button)
        {
            for (int gamepad = 0; gamepad < MAX_GAMEPADS; ++gamepad)
            {
                if (IsGamepadAvailable(gamepad) && IsGamepadButtonPressed(gamepad, button))
                {
                    return true;
                }
            }
            return false;
        }

        int GetHeldDirection()
        {
            for (int direction = 0; direction < 4; ++direction)
            {
                if (IsKeyPressed(A_KEYS[direction]) || IsKeyDown(A_KEYS[direction]))
                {
                    return direction;
                }
            }
            for (int gamepad = 0; gamepad < MAX_GAMEPADS; ++gamepad)
            {
                if (!IsGamepadAvailable(gamepad))
                {
                    continue;
                }
                for (int direction = 0; direction < 4; ++direction)
                {
                    if (IsGamepadButtonPressed(gamepad, A_BUTTONS[direction]) ||
                        IsGamepadButtonDown(gamepad, A_BUTTONS[direction]))
                    {
                        return direction;
                    }
                }
                const int direction = CUiNavigation::GetStickDirection(
                    { GetGamepadAxisMovement(gamepad, LEFT_STICK_X), GetGamepadAxisMovement(gamepad, LEFT_STICK_Y) });
                if (direction >= 0)
                {
                    return direction;
                }
            }
            return -1;
        }
    } // anonymous

    int CUiNavigation::GetStickDirection(const Vec2& stick)
    {
        if (stick.x * stick.x + stick.y * stick.y < STICK_THRESHOLD * STICK_THRESHOLD)
        {
            return -1;
        }
        if (std::fabs(stick.x) > std::fabs(stick.y))
        {
            return stick.x > 0.0f ? 1 : 3;
        }
        return stick.y > 0.0f ? 2 : 0;
    }

    bool CUiNavigation::IsSubmitPressed()
    {
        return IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE) || IsButtonPressed(GAMEPAD_BUTTON_RIGHT_FACE_DOWN);
    }

    bool CUiNavigation::IsCancelPressed()
    {
        return IsKeyPressed(KEY_ESCAPE) || IsButtonPressed(GAMEPAD_BUTTON_RIGHT_FACE_RIGHT);
    }

    int CUiNavigation::Poll(double now)
    {
        return Step(GetHeldDirection(), now);
    }

    int CUiNavigation::Step(int heldDirection, double now)
    {
        if (heldDirection != m_Direction)
        {
            m_Direction = heldDirection;
            m_NextRepeat = now + REPEAT_DELAY;
            return heldDirection;
        }
        if (heldDirection < 0 || now < m_NextRepeat)
        {
            return -1;
        }
        m_NextRepeat = now + REPEAT_INTERVAL;
        return heldDirection;
    }

    void CUiNavigation::Reset()
    {
        m_Direction = -1;
        m_NextRepeat = 0.0;
    }
} // quark::ui
