#ifndef __ENGINE_SORTING_LAYERS_H__
#define __ENGINE_SORTING_LAYERS_H__

#include "nlohmann/json.hpp"

#include <string>
#include <vector>

namespace quark
{
    constexpr const char* DEFAULT_SORTING_LAYER = "Default";
    constexpr int DEFAULT_SORTING_LAYER_ID = 0;

    struct SSortingLayer
    {
        std::string m_Name;
        int m_Id = DEFAULT_SORTING_LAYER_ID;

        bool operator==(const SSortingLayer& other) const = default;
    };

    struct SSortingLayerSettings
    {
        std::vector<SSortingLayer> m_vLayers = { { DEFAULT_SORTING_LAYER, DEFAULT_SORTING_LAYER_ID } };

        std::string MakeUniqueName(const std::string& baseName) const;
        int FindLayer(const std::string& name) const;
        int FindLayerById(int id) const;
        int AddLayer(const std::string& baseName);
        bool Rename(int id, const std::string& name);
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
        int GetRank(int id) const;
        const std::string* FindName(int id) const;
        int ReadLayer(const nlohmann::json& json) const;
        void WriteLayer(nlohmann::json& json, int id) const;

    private:
        SSortingLayerSettings m_Settings;
    };
} // quark

#endif // __ENGINE_SORTING_LAYERS_H__
