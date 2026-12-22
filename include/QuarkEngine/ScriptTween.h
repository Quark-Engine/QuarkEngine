/**
 * @file ScriptTween.h
 * @brief Tweens: smooth changes of values over time. Included by SDK.h.
 */
#ifndef __QUARKENGINE_SCRIPT_TWEEN_H__
#define __QUARKENGINE_SCRIPT_TWEEN_H__

#include "QuarkEngine/SDK.h"

#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

namespace quark::script
{
    /**
     * @brief Reference to a started tween.
     *
     * A handle stays safe to use after the tween ends; the functions then do nothing.
     */
    struct STweenHandle
    {
        /** @brief Id of the tween, or 0 for an empty handle. */
        std::uint64_t m_Id = 0;

        /**
         * @brief Checks whether the tween is still running or paused.
         *
         * @return False after it ended or was stopped.
         */
        bool IsActive() const
        {
            return Control(ETweenAction::QUERY);
        }

        /** @brief Stops the tween where it is. OnComplete() functions are not called. */
        void Kill() const
        {
            Control(ETweenAction::KILL);
        }

        /**
         * @brief Jumps to the end values, calls the OnComplete() function and ends the tween.
         *
         * A tween that repeats forever stops at the end of the current pass.
         */
        void Complete() const
        {
            Control(ETweenAction::COMPLETE);
        }

        /** @brief Freezes the tween until Resume(). */
        void Pause() const
        {
            Control(ETweenAction::PAUSE);
        }

        /** @brief Continues a paused tween. */
        void Resume() const
        {
            Control(ETweenAction::RESUME);
        }

    private:
        bool Control(ETweenAction action) const
        {
            return m_Id != 0 && g_SceneCallbacks.pfnControlTween && g_SceneCallbacks.pfnControlTween(m_Id, action);
        }
    };

    /**
     * @brief Description of a tween, created with Tween() and filled with chained calls.
     *
     * Steps run one after another. With() before a step runs it together with the previous one.
     * Ease() and Delay() change the last added step. The tween starts at the end of the
     * statement, or when Start() is called.
     *
     * The start value of a step is read when the step begins. Position, rotation and scale are
     * local to the parent, as in SScriptTransform.
     *
     * A tween stops when its entity or the script that started it is destroyed, and when play
     * mode stops.
     *
     * @code
     * Tween(m_Entity).Move({ 0.0f, 3.0f, 0.0f }, 0.5f).Ease(EEase::OUT_BACK);
     *
     * Tween(pDoor)
     *     .RotateBy({ 0.0f, 90.0f, 0.0f }, 1.0f)
     *     .With()
     *     .Fade(0.0f, 1.0f)
     *     .Wait(0.5f)
     *     .Call([this]() { OpenNextRoom(); });
     * @endcode
     *
     * @see STweenHandle, WaitForTween(), Math::Ease()
     */
    class CTween
    {
    public:
        /**
         * @brief Creates an empty tween. Use Tween() instead.
         *
         * @param pEntity Entity to change, or null for a tween of plain values.
         */
        explicit CTween(CScriptEntity* pEntity) : m_pEntity(pEntity)
        {
        }

        /**
         * @brief Takes the steps of another tween.
         *
         * @param other Tween to move from; it becomes empty.
         */
        CTween(CTween&& other) noexcept
            : m_pEntity(other.m_pEntity), m_vSteps(std::move(other.m_vSteps)), m_Loops(other.m_Loops),
              m_LoopMode(other.m_LoopMode), m_Unscaled(other.m_Unscaled), m_JoinNext(other.m_JoinNext),
              m_OnComplete(std::move(other.m_OnComplete)), m_Handle(other.m_Handle),
              m_Started(std::exchange(other.m_Started, true))
        {
            other.m_vSteps.clear();
        }

        CTween(const CTween&) = delete;
        CTween& operator=(const CTween&) = delete;
        CTween& operator=(CTween&&) = delete;

        /** @brief Starts the tween when Start() was not called. */
        ~CTween()
        {
            Start();
        }

        /**
         * @brief Moves the entity to a local position.
         *
         * @param position Target position.
         * @param duration Seconds.
         * @return This tween.
         */
        CTween& Move(const Vec3& position, float duration)
        {
            return AddVector(ETweenProperty::POSITION, position, duration, false);
        }

        /**
         * @brief Moves the entity by an offset from where it is.
         *
         * @param offset Offset along the local axes of the parent.
         * @param duration Seconds.
         * @return This tween.
         */
        CTween& MoveBy(const Vec3& offset, float duration)
        {
            return AddVector(ETweenProperty::POSITION, offset, duration, true);
        }

        /**
         * @brief Moves a UI element to an anchored position.
         *
         * @param position Target position, as in UI::SetAnchoredPosition().
         * @param duration Seconds.
         * @return This tween.
         */
        CTween& MoveAnchored(const Vec2& position, float duration)
        {
            return AddVector(ETweenProperty::ANCHORED_POSITION, { position.x, position.y, 0.0f }, duration, false);
        }

        /**
         * @brief Turns the entity to a local rotation. Every angle takes the shortest way.
         *
         * @param rotation Target Euler angles in degrees.
         * @param duration Seconds.
         * @return This tween.
         */
        CTween& Rotate(const Vec3& rotation, float duration)
        {
            return AddVector(ETweenProperty::ROTATION, rotation, duration, false);
        }

        /**
         * @brief Turns the entity by an angle; more than 360 degrees makes several turns.
         *
         * @param degrees Euler angles to add, in degrees.
         * @param duration Seconds.
         * @return This tween.
         */
        CTween& RotateBy(const Vec3& degrees, float duration)
        {
            return AddVector(ETweenProperty::ROTATION, degrees, duration, true);
        }

        /**
         * @brief Changes the local scale.
         *
         * @param scale Target scale along each axis.
         * @param duration Seconds.
         * @return This tween.
         */
        CTween& Scale(const Vec3& scale, float duration)
        {
            return AddVector(ETweenProperty::SCALE, scale, duration, false);
        }

        /**
         * @brief Changes the local scale equally along all axes.
         *
         * @param scale Target scale.
         * @param duration Seconds.
         * @return This tween.
         */
        CTween& Scale(float scale, float duration)
        {
            return Scale(Vec3{ scale, scale, scale }, duration);
        }

        /**
         * @brief Changes the opacity.
         *
         * Works on UI elements with their children, on sprites and on materials.
         *
         * @param alpha Target opacity from 0 (invisible) to 1.
         * @param duration Seconds.
         * @return This tween.
         */
        CTween& Fade(float alpha, float duration)
        {
            return AddVector(ETweenProperty::ALPHA, { alpha, 0.0f, 0.0f }, duration, false);
        }

        /**
         * @brief Changes the color of a UI element, a sprite or a material.
         *
         * @param color Target color, including alpha.
         * @param duration Seconds.
         * @return This tween.
         */
        CTween& Tint(const Color& color, float duration)
        {
            AddVector(ETweenProperty::COLOR,
                      { static_cast<float>(color.r), static_cast<float>(color.g), static_cast<float>(color.b) },
                      duration, false);
            if (!m_vSteps.empty())
            {
                m_vSteps.back().m_Step.m_aTarget[3] = static_cast<float>(color.a);
            }
            return *this;
        }

        /**
         * @brief Changes any number, such as a volume or a field of view.
         *
         * @code
         * Tween().Value(1.0f, 0.0f, 2.0f, [this](float volume) { AudioSource::SetVolume(m_Entity, volume); });
         * @endcode
         *
         * @param from Value at the start.
         * @param to Value at the end.
         * @param duration Seconds.
         * @param setter Function called every frame with the current value.
         * @return This tween.
         */
        CTween& Value(float from, float to, float duration, std::function<void(float)> setter)
        {
            SPendingStep& step = AddStep(ETweenProperty::VALUE, duration);
            step.m_Step.m_aStart[0] = from;
            step.m_Step.m_aTarget[0] = to;
            step.m_Setter = std::move(setter);
            return *this;
        }

        /**
         * @brief Waits before the next step.
         *
         * @param seconds Seconds.
         * @return This tween.
         */
        CTween& Wait(float seconds)
        {
            AddStep(ETweenProperty::NONE, seconds);
            return *this;
        }

        /**
         * @brief Calls a function between two steps.
         *
         * With Loops() it is called on every pass that plays forward.
         *
         * @param callback Function to call.
         * @return This tween.
         */
        CTween& Call(std::function<void()> callback)
        {
            AddStep(ETweenProperty::FUNCTION, 0.0f).m_Setter = [callback = std::move(callback)](float)
            {
                if (callback)
                {
                    callback();
                }
            };
            return *this;
        }

        /**
         * @brief Runs the next step together with the previous one.
         *
         * @return This tween.
         */
        CTween& With()
        {
            m_JoinNext = !m_vSteps.empty();
            return *this;
        }

        /**
         * @brief Sets the speed curve of the last step; EEase::OUT_QUAD by default.
         *
         * @param ease Curve.
         * @return This tween.
         */
        CTween& Ease(EEase ease)
        {
            if (!m_vSteps.empty())
            {
                m_vSteps.back().m_Step.m_Ease = ease;
            }
            return *this;
        }

        /**
         * @brief Starts the last step later.
         *
         * @param seconds Seconds to wait before the step.
         * @return This tween.
         */
        CTween& Delay(float seconds)
        {
            if (!m_vSteps.empty())
            {
                m_vSteps.back().m_Step.m_Delay = seconds;
            }
            return *this;
        }

        /**
         * @brief Repeats all steps.
         *
         * @param count Number of passes; -1 repeats until the tween is stopped.
         * @param mode RESTART jumps back to the start, YOYO plays every second pass backward.
         * @return This tween.
         */
        CTween& Loops(int count, ETweenLoop mode = ETweenLoop::RESTART)
        {
            m_Loops = count;
            m_LoopMode = mode;
            return *this;
        }

        /**
         * @brief Ignores Time::SetTimeScale(), so the tween also runs while the game is paused.
         *
         * @return This tween.
         */
        CTween& Unscaled()
        {
            m_Unscaled = true;
            return *this;
        }

        /**
         * @brief Sets a function called after the last pass.
         *
         * @param callback Function to call. It is not called when the tween is killed.
         * @return This tween.
         */
        CTween& OnComplete(std::function<void()> callback)
        {
            m_OnComplete = std::move(callback);
            return *this;
        }

        /**
         * @brief Starts the tween now. Further calls return the same handle.
         *
         * @code
         * m_Blink = Tween(m_Entity).Fade(0.2f, 0.4f).Loops(-1, ETweenLoop::YOYO).Start();
         * @endcode
         *
         * @return Handle of the running tween; empty when there is nothing to run.
         */
        STweenHandle Start()
        {
            if (std::exchange(m_Started, true) || m_vSteps.empty() || !g_SceneCallbacks.pfnStartTween)
            {
                return m_Handle;
            }
            std::vector<STweenStep> vSteps;
            vSteps.reserve(m_vSteps.size());
            for (SPendingStep& pending : m_vSteps)
            {
                if (pending.m_Setter)
                {
                    pending.m_Step.m_Callback = MakeCallback(std::move(pending.m_Setter));
                }
                vSteps.push_back(pending.m_Step);
            }
            STweenDescription description;
            description.m_pEntity = m_pEntity;
            description.m_pSteps = vSteps.data();
            description.m_StepCount = static_cast<int>(vSteps.size());
            description.m_Loops = m_Loops;
            description.m_LoopMode = m_LoopMode;
            description.m_Unscaled = m_Unscaled;
            if (m_OnComplete)
            {
                description.m_OnComplete = MakeCallback(
                    [callback = std::move(m_OnComplete)](float)
                    {
                        callback();
                    });
            }
            m_Handle.m_Id = g_SceneCallbacks.pfnStartTween(&description);
            return m_Handle;
        }

    private:
        struct SPendingStep
        {
            STweenStep m_Step;
            std::function<void(float)> m_Setter;
        };

        static STweenCallback MakeCallback(std::function<void(float)> function)
        {
            STweenCallback callback;
            callback.m_pUserData = new std::function<void(float)>(std::move(function));
            callback.m_pfnInvoke = [](float value, void* pData)
            {
                (*static_cast<std::function<void(float)>*>(pData))(value);
            };
            callback.m_pfnDestroy = [](void* pData)
            {
                delete static_cast<std::function<void(float)>*>(pData);
            };
            return callback;
        }

        SPendingStep& AddStep(ETweenProperty property, float duration)
        {
            SPendingStep step;
            step.m_Step.m_Property = property;
            step.m_Step.m_Duration = duration;
            step.m_Step.m_Joined = std::exchange(m_JoinNext, false);
            m_vSteps.push_back(std::move(step));
            return m_vSteps.back();
        }

        CTween& AddVector(ETweenProperty property, const Vec3& target, float duration, bool relative)
        {
            STweenStep& step = AddStep(property, duration).m_Step;
            step.m_aTarget[0] = target.x;
            step.m_aTarget[1] = target.y;
            step.m_aTarget[2] = target.z;
            step.m_Relative = relative;
            return *this;
        }

        CScriptEntity* m_pEntity = nullptr;
        std::vector<SPendingStep> m_vSteps;
        int m_Loops = 1;
        ETweenLoop m_LoopMode = ETweenLoop::RESTART;
        bool m_Unscaled = false;
        bool m_JoinNext = false;
        std::function<void()> m_OnComplete;
        STweenHandle m_Handle;
        bool m_Started = false;
    };

    /**
     * @brief Begins a tween of an entity.
     *
     * @code
     * Tween(m_Entity).Scale(1.2f, 0.1f).Scale(1.0f, 0.2f).Ease(EEase::OUT_BOUNCE);
     * @endcode
     *
     * @param pEntity Entity to change. With null only Value(), Wait() and Call() work.
     * @return Tween to add steps to.
     */
    inline CTween Tween(CScriptEntity* pEntity = nullptr)
    {
        return CTween(pEntity);
    }

    /**
     * @brief Stops all tweens of an entity where they are.
     *
     * @param pEntity Entity whose tweens end.
     * @return Number of stopped tweens.
     */
    inline int KillTweens(CScriptEntity* pEntity)
    {
        return g_SceneCallbacks.pfnKillEntityTweens && pEntity ? g_SceneCallbacks.pfnKillEntityTweens(pEntity) : 0;
    }

    /**
     * @brief Waits in a coroutine until a tween ends or is stopped.
     *
     * @code
     * co_await WaitForTween(Tween(m_Entity).Move(m_Exit, 1.0f).Start());
     * @endcode
     *
     * @param handle Handle returned by CTween::Start().
     * @return Awaiter for co_await.
     */
    inline SWaitCondition WaitForTween(const STweenHandle& handle)
    {
        return WaitWhile(
            [handle]()
            {
                return handle.IsActive();
            });
    }
} // quark::script

using STweenHandle = ::quark::script::STweenHandle; ///< Global alias of quark::script::STweenHandle.
using CTween = ::quark::script::CTween;             ///< Global alias of quark::script::CTween.
using ::quark::script::KillTweens;                  ///< Global alias of quark::script::KillTweens().
using ::quark::script::Tween;                       ///< Global alias of quark::script::Tween().
using ::quark::script::WaitForTween;                ///< Global alias of quark::script::WaitForTween().

#endif // __QUARKENGINE_SCRIPT_TWEEN_H__
