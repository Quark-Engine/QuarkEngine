#ifndef __ENGINE_UI_NAVIGATION_H__
#define __ENGINE_UI_NAVIGATION_H__

#include "QuarkCore/QuarkCore.hpp"

namespace quark::ui
{
    class CUiNavigation
    {
    public:
        static int GetStickDirection(const Vec2& stick);
        static bool IsSubmitPressed();
        static bool IsCancelPressed();

        int Poll(double now);
        int Step(int heldDirection, double now);
        void Reset();

    private:
        int m_Direction = -1;
        double m_NextRepeat = 0.0;
    };
} // quark::ui

#endif // __ENGINE_UI_NAVIGATION_H__
