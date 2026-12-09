#ifndef __ENGINE_COMPONENT_PROPERTIES_H__
#define __ENGINE_COMPONENT_PROPERTIES_H__

#include "../component.h"

#include <string>
#include <vector>

namespace quark
{
    class CComponentProperties
    {
    public:
        static std::vector<std::string> GetNames(const IComponent& component);
        static bool Get(const IComponent& component, const std::string& name, nlohmann::json& outValue);
        static bool Set(IComponent& component, const std::string& name, const nlohmann::json& value);
    };
} // quark

#endif // __ENGINE_COMPONENT_PROPERTIES_H__
