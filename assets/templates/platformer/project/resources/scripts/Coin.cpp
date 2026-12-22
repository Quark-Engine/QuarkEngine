#include "Coin.hpp"

void Coin::OnTriggerEnter2D(CScriptEntity* pOther)
{
    if (!pOther || !pOther->HasTag("Player"))
    {
        return;
    }
    EventBus::Emit(SCoinCollected{ m_Value });
    Scene::Destroy(m_Entity);
}

REGISTER_SCRIPT(Coin)
