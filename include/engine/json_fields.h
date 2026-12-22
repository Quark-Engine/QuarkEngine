#ifndef __ENGINE_JSON_FIELDS_H__
#define __ENGINE_JSON_FIELDS_H__

#include "QuarkCore/QuarkCore.hpp"
#include "nlohmann/json.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace quark::json_fields
{
    inline void Read(const nlohmann::json& json, const char* pKey, float& outValue)
    {
        if (const auto it = json.find(pKey); it != json.end() && it->is_number())
        {
            const float value = it->get<float>();
            outValue = std::isfinite(value) ? value : outValue;
        }
    }

    inline void Read(const nlohmann::json& json, const char* pKey, int& outValue)
    {
        if (const auto it = json.find(pKey); it != json.end() && it->is_number())
        {
            outValue = it->get<int>();
        }
    }

    inline void Read(const nlohmann::json& json, const char* pKey, bool& outValue)
    {
        if (const auto it = json.find(pKey); it != json.end() && it->is_boolean())
        {
            outValue = it->get<bool>();
        }
    }

    inline void Read(const nlohmann::json& json, const char* pKey, std::string& outValue)
    {
        if (const auto it = json.find(pKey); it != json.end() && it->is_string())
        {
            outValue = it->get<std::string>();
        }
    }

    inline bool IsNumberArray(const nlohmann::json& json, size_t size)
    {
        return json.is_array() && json.size() == size &&
            std::all_of(json.begin(), json.end(),
                        [](const nlohmann::json& element)
                        {
                            return element.is_number();
                        });
    }

    inline void Read(const nlohmann::json& json, const char* pKey, Vec2& outValue)
    {
        if (const auto it = json.find(pKey); it != json.end() && IsNumberArray(*it, 2))
        {
            outValue = { (*it)[0].get<float>(), (*it)[1].get<float>() };
        }
    }

    inline void Read(const nlohmann::json& json, const char* pKey, Vec3& outValue)
    {
        if (const auto it = json.find(pKey); it != json.end() && IsNumberArray(*it, 3))
        {
            outValue = { (*it)[0].get<float>(), (*it)[1].get<float>(), (*it)[2].get<float>() };
        }
    }

    inline void Read(const nlohmann::json& json, const char* pKey, Color& outValue)
    {
        if (const auto it = json.find(pKey); it != json.end() && IsNumberArray(*it, 4))
        {
            const auto channel = [&it](size_t index)
            {
                return static_cast<unsigned char>(std::clamp((*it)[index].get<int>(), 0, 255));
            };
            outValue = { channel(0), channel(1), channel(2), channel(3) };
        }
    }

    template <typename TEnum> void ReadEnum(const nlohmann::json& json, const char* pKey, TEnum last, TEnum& outValue)
    {
        int value = static_cast<int>(outValue);
        Read(json, pKey, value);
        if (value >= 0 && value <= static_cast<int>(last))
        {
            outValue = static_cast<TEnum>(value);
        }
    }
} // quark::json_fields

#endif // __ENGINE_JSON_FIELDS_H__
