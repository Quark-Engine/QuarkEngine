#include "engine/component_properties.h"

#include <cmath>
#include <exception>

namespace quark
{
    namespace
    {
        bool Coerce(const nlohmann::json& original, const nlohmann::json& requested, nlohmann::json& outValue)
        {
            if (original.is_null())
            {
                outValue = requested;
                return true;
            }
            if (original.is_boolean())
            {
                if (requested.is_boolean())
                {
                    outValue = requested;
                    return true;
                }
                if (requested.is_number())
                {
                    outValue = requested.get<double>() != 0.0;
                    return true;
                }
                return false;
            }
            if (original.is_number_integer() || original.is_number_unsigned())
            {
                if (!requested.is_number() && !requested.is_boolean())
                {
                    return false;
                }
                const double number =
                    requested.is_boolean() ? (requested.get<bool>() ? 1.0 : 0.0) : requested.get<double>();
                if (!std::isfinite(number))
                {
                    return false;
                }
                const long long rounded = std::llround(number);
                if (original.is_number_unsigned() && rounded < 0)
                {
                    return false;
                }
                outValue = original.is_number_unsigned() ? nlohmann::json(static_cast<unsigned long long>(rounded))
                                                         : nlohmann::json(rounded);
                return true;
            }
            if (original.is_number_float())
            {
                if (!requested.is_number() || !std::isfinite(requested.get<double>()))
                {
                    return false;
                }
                outValue = requested.get<double>();
                return true;
            }
            if (original.is_string())
            {
                if (!requested.is_string())
                {
                    return false;
                }
                outValue = requested;
                return true;
            }
            if (original.is_array())
            {
                if (!requested.is_array() || requested.size() != original.size())
                {
                    return false;
                }
                outValue = nlohmann::json::array();
                for (size_t elementIndex = 0; elementIndex < original.size(); ++elementIndex)
                {
                    nlohmann::json element;
                    if (!Coerce(original[elementIndex], requested[elementIndex], element))
                    {
                        return false;
                    }
                    outValue.push_back(std::move(element));
                }
                return true;
            }
            if (original.is_object())
            {
                if (!requested.is_object())
                {
                    return false;
                }
                outValue = original;
                for (auto it = requested.begin(); it != requested.end(); ++it)
                {
                    if (!original.contains(it.key()))
                    {
                        return false;
                    }
                    nlohmann::json member;
                    if (!Coerce(original[it.key()], it.value(), member))
                    {
                        return false;
                    }
                    outValue[it.key()] = std::move(member);
                }
                return true;
            }
            return false;
        }

        bool TrySerialize(const IComponent& component, nlohmann::json& outJson)
        {
            try
            {
                outJson = nlohmann::json::object();
                component.Serialize(outJson);
                return outJson.is_object();
            }
            catch (const std::exception&)
            {
                return false;
            }
        }
    } // anonymous

    std::vector<std::string> CComponentProperties::GetNames(const IComponent& component)
    {
        std::vector<std::string> vNames;
        nlohmann::json json;
        if (!TrySerialize(component, json))
        {
            return vNames;
        }
        vNames.reserve(json.size());
        for (auto it = json.begin(); it != json.end(); ++it)
        {
            vNames.push_back(it.key());
        }
        return vNames;
    }

    bool CComponentProperties::Get(const IComponent& component, const std::string& name, nlohmann::json& outValue)
    {
        nlohmann::json json;
        if (!TrySerialize(component, json) || !json.contains(name))
        {
            return false;
        }
        outValue = json[name];
        return true;
    }

    bool CComponentProperties::Set(IComponent& component, const std::string& name, const nlohmann::json& value)
    {
        nlohmann::json json;
        if (!TrySerialize(component, json) || !json.contains(name))
        {
            return false;
        }

        nlohmann::json coerced;
        if (!Coerce(json[name], value, coerced))
        {
            return false;
        }

        const nlohmann::json previous = json;
        json[name] = std::move(coerced);
        try
        {
            component.Deserialize(json);
            return true;
        }
        catch (const std::exception&)
        {
        }

        try
        {
            component.Deserialize(previous);
        }
        catch (const std::exception&)
        {
        }
        return false;
    }
} // quark
