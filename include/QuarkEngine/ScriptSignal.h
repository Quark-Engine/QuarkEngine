/**
 * @file ScriptSignal.h
 * @brief Signals: typed notifications between scripts. Included by SDK.h.
 */
#ifndef __QUARKENGINE_SCRIPT_SIGNAL_H__
#define __QUARKENGINE_SCRIPT_SIGNAL_H__

#include "QuarkEngine/SDK.h"

#include <cstdint>
#include <functional>
#include <string>
#include <tuple>
#include <utility>

namespace quark::script
{
    /** @cond INTERNAL */
    namespace detail
    {
        inline std::uint64_t MakeSignalId()
        {
            static std::uint64_t s_Counter = 0;
            return ++s_Counter;
        }
    } // detail
    /** @endcond */

    /**
     * @brief Notification that a script owns and other scripts connect to, like event Action<T>
     *        in C# or a signal in Godot.
     *
     * The script that knows about a change declares the signal as a public field and emits it.
     * Scripts that care connect a function. The owner does not need to know who listens.
     *
     * Connections made from a script callback are removed automatically when that script is
     * destroyed, and all connections are removed together with the signal.
     *
     * Use EventBus instead when the listener has no way to find the sender.
     *
     * @code
     * class CPlayer : public IScript
     * {
     * public:
     *     CSignal<int, int> m_OnHealthChanged;
     *
     *     void TakeDamage(int amount)
     *     {
     *         m_Health -= amount;
     *         m_OnHealthChanged.Emit(m_Health, m_MaxHealth);
     *     }
     * };
     *
     * class CHealthBar : public IScript
     * {
     *     void OnStart() override
     *     {
     *         CPlayer* pPlayer = Scene::FindEntityByName("Player")->GetScript<CPlayer>();
     *         pPlayer->m_OnHealthChanged.Connect(
     *             [this](int health, int maxHealth)
     *             {
     *                 UI::SetProgress(m_Entity, static_cast<float>(health) / maxHealth);
     *             });
     *     }
     * };
     * @endcode
     *
     * @tparam TArgs Types of the values sent to the listeners. Listeners receive them by const
     *               reference.
     */
    template <typename... TArgs> class CSignal
    {
    public:
        /** @brief Function connected to the signal. */
        using FListener = std::function<void(const TArgs&...)>;

        /** @brief Creates a signal without listeners. */
        CSignal() = default;

        /** @brief Removes all listeners. */
        ~CSignal()
        {
            Clear();
        }

        CSignal(const CSignal&) = delete;
        CSignal& operator=(const CSignal&) = delete;

        /**
         * @brief Calls a function every time the signal is emitted.
         *
         * Listeners run in the order they were connected. A listener connected while the signal
         * is being emitted is called from the next Emit() on.
         *
         * @param listener Function to call. An empty function is rejected.
         * @return Connection id for Disconnect(), or 0 when nothing was connected.
         */
        std::uint64_t Connect(FListener listener)
        {
            if (!g_SceneCallbacks.pfnSubscribeEvent || !listener)
            {
                return 0;
            }
            if (m_EventName.empty())
            {
                m_EventName = "\x02signal:" + std::to_string(detail::MakeSignalId());
            }
            auto* pListener = new FListener(std::move(listener));
            return g_SceneCallbacks.pfnSubscribeEvent(
                m_EventName.c_str(),
                [](const char* pPayload, void* pData)
                {
                    const auto& arguments = *reinterpret_cast<const std::tuple<const TArgs&...>*>(pPayload);
                    std::apply(*static_cast<FListener*>(pData), arguments);
                },
                [](void* pData)
                {
                    delete static_cast<FListener*>(pData);
                },
                pListener);
        }

        /**
         * @brief Removes one listener. It is safe to call from a listener.
         *
         * @param connectionId Id returned by Connect(). 0 and unknown ids are ignored.
         */
        void Disconnect(std::uint64_t connectionId)
        {
            if (g_SceneCallbacks.pfnUnsubscribeEvent && connectionId != 0)
            {
                g_SceneCallbacks.pfnUnsubscribeEvent(connectionId);
            }
        }

        /**
         * @brief Calls every listener now, before Emit() returns.
         *
         * @param args Values passed to the listeners.
         */
        void Emit(const TArgs&... args) const
        {
            if (g_SceneCallbacks.pfnEmitEventData && !m_EventName.empty())
            {
                const std::tuple<const TArgs&...> arguments(args...);
                g_SceneCallbacks.pfnEmitEventData(m_EventName.c_str(), &arguments);
            }
        }

        /** @brief Removes all listeners. */
        void Clear()
        {
            if (g_SceneCallbacks.pfnUnsubscribeEventName && !m_EventName.empty())
            {
                g_SceneCallbacks.pfnUnsubscribeEventName(m_EventName.c_str());
            }
        }

        /**
         * @brief Returns the number of listeners.
         *
         * @return Number of connected functions.
         */
        int GetListenerCount() const
        {
            return g_SceneCallbacks.pfnGetEventSubscriberCount && !m_EventName.empty()
                ? g_SceneCallbacks.pfnGetEventSubscriberCount(m_EventName.c_str())
                : 0;
        }

    private:
        std::string m_EventName;
    };
} // quark::script

using ::quark::script::CSignal; ///< Global alias of quark::script::CSignal.

#endif // __QUARKENGINE_SCRIPT_SIGNAL_H__
