#include "scripting/script_callbacks.h"

#include "QuarkEngine/SDK.h"
#include "scripting/save_store.h"
#include "scripting/script_engine.h"

namespace quark::script
{
    void RegisterSaveCallbacks()
    {
        g_SceneCallbacks.pfnSaveGame = [](const char* pSlot, const char* pDescription)
        {
            return CScriptEngine::Get().RequestSaveGame(pSlot ? pSlot : "", pDescription ? pDescription : "");
        };

        g_SceneCallbacks.pfnLoadGame = [](const char* pSlot)
        {
            return CScriptEngine::Get().RequestLoadGame(pSlot ? pSlot : "");
        };

        g_SceneCallbacks.pfnHasSave = [](const char* pSlot)
        {
            return pSlot && CScriptEngine::Get().GetSaveStore().Exists(pSlot);
        };

        g_SceneCallbacks.pfnDeleteSave = [](const char* pSlot)
        {
            return pSlot && CScriptEngine::Get().GetSaveStore().Delete(pSlot);
        };

        g_SceneCallbacks.pfnVisitSaves = [](void (*pfnVisit)(const SSaveSlot& slot, void* pData), void* pData)
        {
            for (const SSaveSlot& slot : CScriptEngine::Get().GetSaveStore().GetSlots())
            {
                pfnVisit(slot, pData);
            }
        };

        g_SceneCallbacks.pfnIsLoadingSave = []()
        {
            return CScriptEngine::Get().IsLoadingSave();
        };
    }
} // quark::script
