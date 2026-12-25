#include "scripting/save_data_json.h"

#include "engine/json_fields.h"
#include "nlohmann/json.hpp"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace quark::script::save_data
{
    namespace
    {
        nlohmann::json ValueToJson(const SSaveValue& value)
        {
            switch (value.m_Type)
            {
                case ESaveValueType::BOOL:
                    return value.m_Int != 0;
                case ESaveValueType::INT:
                case ESaveValueType::ENTITY:
                    return value.m_Int;
                case ESaveValueType::FLOAT:
                    return value.m_Float;
                case ESaveValueType::STRING:
                    return value.m_String;
                case ESaveValueType::VEC3:
                    return { value.m_Vec3.x, value.m_Vec3.y, value.m_Vec3.z };
                case ESaveValueType::COLOR:
                    return { value.m_Color.r, value.m_Color.g, value.m_Color.b, value.m_Color.a };
                case ESaveValueType::INT_LIST:
                    return value.m_vInts;
                case ESaveValueType::FLOAT_LIST:
                    return value.m_vFloats;
                case ESaveValueType::STRING_LIST:
                    return value.m_vStrings;
            }
            return nullptr;
        }

        template <typename TValue, typename TCheck>
        void ReadList(const nlohmann::json& json, std::vector<TValue>& vOutValues, const TCheck& fnIsValid)
        {
            for (const nlohmann::json& element : json.is_array() ? json : nlohmann::json::array())
            {
                vOutValues.push_back(fnIsValid(element) ? element.get<TValue>() : TValue());
            }
        }
    } // anonymous

    nlohmann::json ToJson(const CSaveData& data)
    {
        nlohmann::json json = nlohmann::json::object();
        for (const auto& [key, value] : data.GetValues())
        {
            json[key] = { { "type", static_cast<int>(value.m_Type) }, { "value", ValueToJson(value) } };
        }
        return json;
    }

    CSaveData FromJson(const nlohmann::json& json)
    {
        using namespace quark::json_fields;
        CSaveData data;
        const auto fnIsNumber = [](const nlohmann::json& element)
        {
            return element.is_number();
        };
        const auto fnIsString = [](const nlohmann::json& element)
        {
            return element.is_string();
        };
        for (const auto& [key, entry] : json.items())
        {
            if (!entry.is_object() || !entry.contains("value"))
            {
                continue;
            }
            SSaveValue value;
            ReadEnum(entry, "type", ESaveValueType::STRING_LIST, value.m_Type);
            switch (value.m_Type)
            {
                case ESaveValueType::BOOL:
                {
                    bool isSet = false;
                    Read(entry, "value", isSet);
                    value.m_Int = isSet ? 1 : 0;
                    break;
                }
                case ESaveValueType::INT:
                case ESaveValueType::ENTITY:
                    value.m_Int = entry["value"].is_number() ? entry["value"].get<std::int64_t>() : 0;
                    break;
                case ESaveValueType::FLOAT:
                    value.m_Float = entry["value"].is_number() ? entry["value"].get<double>() : 0.0;
                    break;
                case ESaveValueType::STRING:
                    Read(entry, "value", value.m_String);
                    break;
                case ESaveValueType::VEC3:
                    Read(entry, "value", value.m_Vec3);
                    break;
                case ESaveValueType::COLOR:
                    Read(entry, "value", value.m_Color);
                    break;
                case ESaveValueType::INT_LIST:
                    ReadList(entry["value"], value.m_vInts, fnIsNumber);
                    break;
                case ESaveValueType::FLOAT_LIST:
                    ReadList(entry["value"], value.m_vFloats, fnIsNumber);
                    break;
                case ESaveValueType::STRING_LIST:
                    ReadList(entry["value"], value.m_vStrings, fnIsString);
                    break;
            }
            data.SetValue(key, std::move(value));
        }
        return data;
    }
} // quark::script::save_data
