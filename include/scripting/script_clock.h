#ifndef __SCRIPTING_SCRIPT_CLOCK_H__
#define __SCRIPTING_SCRIPT_CLOCK_H__

namespace quark::script
{
    struct SScriptClock
    {
        static constexpr float DEFAULT_DELTA_TIME = 0.0166667f;
        static constexpr float DEFAULT_FIXED_DELTA_TIME = 0.02f;

        float m_TimeScale = 1.0f;
        float m_DeltaTime = DEFAULT_DELTA_TIME;
        float m_FixedDeltaTime = DEFAULT_FIXED_DELTA_TIME;
        double m_AccumulatedTime = 0.0;
    };
} // quark::script

#endif // __SCRIPTING_SCRIPT_CLOCK_H__
