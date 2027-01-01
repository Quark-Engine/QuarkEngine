#ifndef __SCRIPTING_SCRIPT_TOUCH_INPUT_H__
#define __SCRIPTING_SCRIPT_TOUCH_INPUT_H__

#include "QuarkEngine/SDK.h"

#include <vector>

namespace quark::script
{
    class CScriptTouchInput
    {
    public:
        void Update(bool simulateWithMouse, bool acceptInput, bool pointerInViewport);
        void Reset();
        int GetCount() const;
        bool GetTouch(int index, STouch& outTouch) const;

    private:
        void UpdateSimulated(bool acceptInput);

        std::vector<STouch> m_vTouches;
        bool m_Simulating = false;
        Vec2 m_SimulatedStart = { 0.0f, 0.0f };
        Vec2 m_SimulatedPosition = { 0.0f, 0.0f };
    };
} // quark::script

#endif // __SCRIPTING_SCRIPT_TOUCH_INPUT_H__
