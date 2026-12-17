#include "engine/sorting_layers.h"

#include <algorithm>

namespace quark
{
    std::string SSortingLayerSettings::MakeUniqueName(const std::string& baseName) const
    {
        std::string name = baseName;
        for (int suffix = 1; FindLayer(name) >= 0; ++suffix)
        {
            name = baseName + " " + std::to_string(suffix);
        }
        return name;
    }

    int SSortingLayerSettings::FindLayer(const std::string& name) const
    {
        const auto it = std::find(m_vNames.begin(), m_vNames.end(), name);
        return it != m_vNames.end() ? static_cast<int>(it - m_vNames.begin()) : -1;
    }

    nlohmann::json SSortingLayerSettings::ToJson() const
    {
        return m_vNames;
    }

    void SSortingLayerSettings::FromJson(const nlohmann::json& json)
    {
        m_vNames.clear();
        if (json.is_array())
        {
            for (const nlohmann::json& element : json)
            {
                if (element.is_string() && !element.get<std::string>().empty() &&
                    FindLayer(element.get<std::string>()) < 0)
                {
                    m_vNames.push_back(element.get<std::string>());
                }
            }
        }
        if (FindLayer(DEFAULT_SORTING_LAYER) < 0)
        {
            m_vNames.insert(m_vNames.begin(), DEFAULT_SORTING_LAYER);
        }
    }

    CSortingLayers& CSortingLayers::Get()
    {
        static CSortingLayers s_Instance;
        return s_Instance;
    }

    int CSortingLayers::GetRank(const std::string& name) const
    {
        const int layer = m_Settings.FindLayer(name);
        return layer >= 0 ? layer : std::max(0, m_Settings.FindLayer(DEFAULT_SORTING_LAYER));
    }
} // quark
