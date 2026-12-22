#ifndef __SCRIPTING_SCRIPT_TWEEN_H__
#define __SCRIPTING_SCRIPT_TWEEN_H__

#include "QuarkEngine/SDK.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace quark::script
{
    class CScriptTweenSystem
    {
    public:
        using FOwnerFilter = std::function<bool(IScript*)>;

        CScriptTweenSystem() = default;
        ~CScriptTweenSystem();

        CScriptTweenSystem(const CScriptTweenSystem&) = delete;
        CScriptTweenSystem& operator=(const CScriptTweenSystem&) = delete;

        std::uint64_t Start(IScript* pOwner, const STweenDescription& description);
        bool Control(std::uint64_t tweenId, ETweenAction action);
        int KillEntity(const CEntity* pEntity);
        void KillOwner(IScript* pOwner);
        void Update(float deltaTime, float unscaledDeltaTime, const FOwnerFilter& isOwnerAlive);
        void Clear();

        size_t GetCount() const
        {
            return m_vTweens.size();
        }

    private:
        struct STimelineStep
        {
            STweenStep m_Step;
            float m_Begin = 0.0f;
            float m_End = 0.0f;
            bool m_Captured = false;
            bool m_Fired = false;
        };

        struct STween
        {
            std::uint64_t m_Id = 0;
            IScript* m_pOwner = nullptr;
            CScriptEntity* m_pEntity = nullptr;
            std::vector<STimelineStep> m_vSteps;
            STweenCallback m_OnComplete;
            float m_Duration = 0.0f;
            float m_Time = 0.0f;
            int m_Loops = 1;
            int m_Pass = 0;
            ETweenLoop m_LoopMode = ETweenLoop::RESTART;
            bool m_NeedsEntity = false;
            bool m_Unscaled = false;
            bool m_Paused = false;
            bool m_Dead = false;
        };

        STween* Find(std::uint64_t tweenId);
        void Advance(STween& tween, float deltaTime);
        void PlayPass(STween& tween, float time, bool forward);
        void Rewind(STween& tween);
        void Finish(STween& tween);
        void ApplyStep(STween& tween, STimelineStep& step, float progress);
        void Invoke(STween& tween, STweenCallback& callback, const char* pLabel, float value);
        void Purge();
        static void Release(STween& tween);

        std::vector<std::unique_ptr<STween>> m_vTweens;
        std::uint64_t m_NextId = 1;
        int m_UpdateDepth = 0;
    };
} // quark::script

#endif // __SCRIPTING_SCRIPT_TWEEN_H__
