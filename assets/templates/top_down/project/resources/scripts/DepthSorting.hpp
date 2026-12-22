#ifndef __DEPTHSORTING_HPP__
#define __DEPTHSORTING_HPP__

#include "QuarkEngine/SDK.h"

#include <string>

class DepthSorting : public IScript
{
public:
    std::string m_Tag = "Sorted";

    QUARK_PROPERTIES(QUARK_FIELD(m_Tag))

    void OnLateUpdate(float deltaTime) override;
};

#endif // __DEPTHSORTING_HPP__
