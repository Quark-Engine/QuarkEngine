#ifndef __COIN_HPP__
#define __COIN_HPP__

#include "QuarkEngine/SDK.h"

struct SCoinCollected
{
    int m_Value = 0;
};

class Coin : public IScript
{
public:
    int m_Value = 1;

    QUARK_PROPERTIES(QUARK_FIELD(m_Value))

    void OnTriggerEnter2D(CScriptEntity* pOther) override;
};

#endif // __COIN_HPP__
