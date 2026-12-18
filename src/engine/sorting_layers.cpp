#include "engine/sorting_layers.h"

#include <algorithm>

namespace quark
{
    namespace
    {
        constexpr const char* NAME_KEY = "sorting_layer";
        constexpr const char* ID_KEY = "sorting_layer_id";

        bool IsValidName(const nlohmann::json& json)
        {
            return json.is_string() && !json.get<std::string>().empty();
        }
    } // anonymous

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
        const auto it = std::find_if(m_vLayers.begin(), m_vLayers.end(),
                                     [&name](const SSortingLayer& layer)
                                     {
                                         return layer.m_Name == name;
                                     });
        return it != m_vLayers.end() ? static_cast<int>(it - m_vLayers.begin()) : -1;
    }

    int SSortingLayerSettings::FindLayerById(int id) const
    {
        const auto it = std::find_if(m_vLayers.begin(), m_vLayers.end(),
                                     [id](const SSortingLayer& layer)
                                     {
                                         return layer.m_Id == id;
                                     });
        return it != m_vLayers.end() ? static_cast<int>(it - m_vLayers.begin()) : -1;
    }

    int SSortingLayerSettings::AddLayer(const std::string& baseName)
    {
        int id = DEFAULT_SORTING_LAYER_ID;
        for (const SSortingLayer& layer : m_vLayers)
        {
            id = std::max(id, layer.m_Id);
        }
        ++id;
        m_vLayers.push_back({ MakeUniqueName(baseName), id });
        return id;
    }

    bool SSortingLayerSettings::Rename(int id, const std::string& name)
    {
        const int layer = FindLayerById(id);
        const int sameName = FindLayer(name);
        if (layer < 0 || id == DEFAULT_SORTING_LAYER_ID || name.empty() || (sameName >= 0 && sameName != layer))
        {
            return false;
        }
        m_vLayers[static_cast<size_t>(layer)].m_Name = name;
        return true;
    }

    nlohmann::json SSortingLayerSettings::ToJson() const
    {
        nlohmann::json json = nlohmann::json::array();
        for (const SSortingLayer& layer : m_vLayers)
        {
            json.push_back({ { "name", layer.m_Name }, { "id", layer.m_Id } });
        }
        return json;
    }

    void SSortingLayerSettings::FromJson(const nlohmann::json& json)
    {
        constexpr int UNASSIGNED_ID = -1;
        m_vLayers.clear();
        for (const nlohmann::json& element : json.is_array() ? json : nlohmann::json::array())
        {
            const nlohmann::json* pName = element.is_object() && element.contains("name") ? &element["name"] : &element;
            if (!IsValidName(*pName) || FindLayer(pName->get<std::string>()) >= 0)
            {
                continue;
            }
            const std::string name = pName->get<std::string>();
            int id = UNASSIGNED_ID;
            if (element.is_object() && element.contains("id") && element["id"].is_number_integer())
            {
                id = element["id"].get<int>();
            }
            const bool validDefault =
                name == DEFAULT_SORTING_LAYER ? id == DEFAULT_SORTING_LAYER_ID : id != DEFAULT_SORTING_LAYER_ID;
            if (id < 0 || !validDefault || FindLayerById(id) >= 0)
            {
                id = UNASSIGNED_ID;
            }
            m_vLayers.push_back({ name, id });
        }
        const int defaultLayer = FindLayer(DEFAULT_SORTING_LAYER);
        if (defaultLayer < 0)
        {
            m_vLayers.insert(m_vLayers.begin(), { DEFAULT_SORTING_LAYER, DEFAULT_SORTING_LAYER_ID });
        }
        else
        {
            m_vLayers[static_cast<size_t>(defaultLayer)].m_Id = DEFAULT_SORTING_LAYER_ID;
        }
        int nextId = DEFAULT_SORTING_LAYER_ID;
        for (const SSortingLayer& layer : m_vLayers)
        {
            nextId = std::max(nextId, layer.m_Id);
        }
        for (SSortingLayer& layer : m_vLayers)
        {
            if (layer.m_Id == UNASSIGNED_ID)
            {
                layer.m_Id = ++nextId;
            }
        }
    }

    CSortingLayers& CSortingLayers::Get()
    {
        static CSortingLayers s_Instance;
        return s_Instance;
    }

    int CSortingLayers::GetRank(int id) const
    {
        const int layer = m_Settings.FindLayerById(id);
        return layer >= 0 ? layer : std::max(0, m_Settings.FindLayerById(DEFAULT_SORTING_LAYER_ID));
    }

    const std::string* CSortingLayers::FindName(int id) const
    {
        const int layer = m_Settings.FindLayerById(id);
        return layer >= 0 ? &m_Settings.m_vLayers[static_cast<size_t>(layer)].m_Name : nullptr;
    }

    int CSortingLayers::ReadLayer(const nlohmann::json& json) const
    {
        const auto idIt = json.find(ID_KEY);
        const bool hasId = idIt != json.end() && idIt->is_number_integer();
        if (hasId && m_Settings.FindLayerById(idIt->get<int>()) >= 0)
        {
            return idIt->get<int>();
        }
        if (const auto nameIt = json.find(NAME_KEY); nameIt != json.end() && nameIt->is_string())
        {
            const int layer = m_Settings.FindLayer(nameIt->get<std::string>());
            if (layer >= 0)
            {
                return m_Settings.m_vLayers[static_cast<size_t>(layer)].m_Id;
            }
        }
        return hasId ? idIt->get<int>() : DEFAULT_SORTING_LAYER_ID;
    }

    void CSortingLayers::WriteLayer(nlohmann::json& json, int id) const
    {
        json[ID_KEY] = id;
        const std::string* pName = FindName(id);
        json[NAME_KEY] = pName ? *pName : std::string();
    }
} // quark
