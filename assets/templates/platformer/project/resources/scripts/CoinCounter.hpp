#ifndef __COINCOUNTER_HPP__
#define __COINCOUNTER_HPP__

#include "QuarkEngine/SDK.h"

class CoinCounter : public IScript
{
public:
    void OnStart() override;

private:
    void Refresh();

    int m_Coins = 0;
};

#endif // __COINCOUNTER_HPP__
