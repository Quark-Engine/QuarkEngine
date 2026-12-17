#ifndef __ENGINE_SORTING_LAYERS_H__
#define __ENGINE_SORTING_LAYERS_H__

#include "nlohmann/json.hpp"

#include <string>
#include <vector>

namespace quark
{
    constexpr const char* DEFAULT_SORTING_LAYER = "Default";

    struct SSortingLayerSettings
    {
        std::vector<std::string> m_vNames = { DEFAULT_SORTING_LAYER };

        std::string MakeUniqueName(const std::string& baseName) const;
        int FindLayer(const std::string& name) const;
        nlohmann::json ToJson() const;
        void FromJson(const nlohmann::json& json);
    };

    class CSortingLayers
    {
    public:
        static CSortingLayers& Get();

        void SetSettings(const SSortingLayerSettings& settings)
        {
            m_Settings = settings;
        }
        const SSortingLayerSettings& GetSettings() const
        {
            return m_Settings;
        }
        int GetRank(const std::string& name) const;

    private:
        SSortingLayerSettings m_Settings;
    };
} // quark

#endif // __ENGINE_SORTING_LAYERS_H__
