#include "CoinCounter.hpp"
#include "Coin.hpp"

#include <string>

void CoinCounter::OnStart()
{
    Refresh();
    EventBus::Subscribe<SCoinCollected>(
        [this](const SCoinCollected& event)
        {
            m_Coins += event.m_Value;
            Refresh();
        });
}

void CoinCounter::Refresh()
{
    UI::SetText(m_Entity, "Coins: " + std::to_string(m_Coins));
}

REGISTER_SCRIPT(CoinCounter)
