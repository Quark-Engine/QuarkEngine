#include "scripting/script_callbacks.h"

#include "entity.h"
#include "QuarkEngine/SDK.h"
#include "scripting/script_engine.h"

#include <cstdint>
#include <string>

namespace quark::script
{
    void RegisterEventCallbacks()
    {
        g_SceneCallbacks.pfnInvokeTimer = [](IScript* pOwner, float delay, float repeatInterval,
                                             void (*pfnInvoke)(void*), void (*pfnDestroy)(void*),
                                             void* pUserData) -> std::uint64_t
        {
            return CScriptEngine::Get().GetTimers().Add(pOwner, delay, repeatInterval, pfnInvoke, pfnDestroy,
                                                        pUserData);
        };

        g_SceneCallbacks.pfnCancelTimer = [](std::uint64_t timerId)
        {
            CScriptEngine::Get().GetTimers().Cancel(timerId);
        };

        g_SceneCallbacks.pfnCancelOwnerTimers = [](IScript* pOwner)
        {
            CScriptEngine::Get().GetTimers().CancelOwner(pOwner, false);
        };

        g_SceneCallbacks.pfnSubscribeEvent = [](const char* pEventName, void (*pfnInvoke)(const char*, void*),
                                                void (*pfnDestroy)(void*), void* pUserData) -> std::uint64_t
        {
            CScriptEngine& engine = CScriptEngine::Get();
            return engine.GetEvents().Subscribe(engine.GetCurrentScript(), pEventName, pfnInvoke, pfnDestroy,
                                                pUserData);
        };

        g_SceneCallbacks.pfnUnsubscribeEvent = [](std::uint64_t subscriptionId)
        {
            CScriptEngine::Get().GetEvents().Unsubscribe(subscriptionId);
        };

        g_SceneCallbacks.pfnEmitEvent = [](const char* pEventName, const char* pPayload)
        {
            const std::string payload = pPayload ? pPayload : "";
            CScriptEngine::Get().EmitEvent(pEventName, payload.c_str());
        };

        g_SceneCallbacks.pfnEmitEventData = [](const char* pEventName, const void* pData)
        {
            CScriptEngine::Get().EmitEvent(pEventName, pData);
        };

        g_SceneCallbacks.pfnUnsubscribeEventName = [](const char* pEventName)
        {
            CScriptEngine::Get().GetEvents().UnsubscribeName(pEventName);
        };

        g_SceneCallbacks.pfnGetEventSubscriberCount = [](const char* pEventName) -> int
        {
            return CScriptEngine::Get().GetEvents().GetSubscriberCount(pEventName);
        };

        g_SceneCallbacks.pfnStartTween = [](const STweenDescription* pDescription) -> std::uint64_t
        {
            CScriptEngine& engine = CScriptEngine::Get();
            if (!pDescription)
            {
                return 0;
            }
            const std::uint64_t tweenId = engine.GetTweens().Start(engine.GetCurrentScript(), *pDescription);
            if (tweenId == 0)
            {
                engine.WarnOnce("A tween was not started: its entity is null or destroyed, or it has no steps");
            }
            return tweenId;
        };

        g_SceneCallbacks.pfnControlTween = [](std::uint64_t tweenId, ETweenAction action) -> bool
        {
            return CScriptEngine::Get().GetTweens().Control(tweenId, action);
        };

        g_SceneCallbacks.pfnKillEntityTweens = [](CScriptEntity* pEntity) -> int
        {
            return pEntity ? CScriptEngine::Get().GetTweens().KillEntity(pEntity->GetRawEntity()) : 0;
        };

        g_SceneCallbacks.pfnClearEvents = []()
        {
            CScriptEngine::Get().GetEvents().Clear();
        };

        g_SceneCallbacks.pfnCoroutineTimer = [](IScript* pOwner, float delay, bool unscaled, void (*pfnInvoke)(void*),
                                                void (*pfnDestroy)(void*), void* pUserData) -> std::uint64_t
        {
            return CScriptEngine::Get().GetTimers().AddCoroutine(pOwner, delay, unscaled, pfnInvoke, pfnDestroy,
                                                                 pUserData);
        };

        g_SceneCallbacks.pfnStopOwnerCoroutines = [](IScript* pOwner)
        {
            CScriptEngine::Get().GetTimers().StopCoroutines(pOwner);
        };

        g_SceneCallbacks.pfnGetCoroutineEpoch = [](IScript* pOwner) -> std::uint64_t
        {
            return CScriptEngine::Get().GetTimers().GetCoroutineEpoch(pOwner);
        };
    }
} // quark::script
