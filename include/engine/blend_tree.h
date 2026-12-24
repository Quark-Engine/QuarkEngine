#ifndef __ENGINE_BLEND_TREE_H__
#define __ENGINE_BLEND_TREE_H__

#include "nlohmann/json.hpp"

#include <string>
#include <vector>

namespace quark
{
    enum class EBlendTreeType
    {
        SIMPLE_1D = 0,
        SIMPLE_DIRECTIONAL_2D = 1,
        FREEFORM_DIRECTIONAL_2D = 2,
        FREEFORM_CARTESIAN_2D = 3,
        DIRECT = 4
    };

    struct SBlendTreeChild
    {
        std::string m_Motion;
        float m_Threshold = 0.0f;
        float m_PositionX = 0.0f;
        float m_PositionY = 0.0f;
        std::string m_DirectParameter;
        float m_TimeScale = 1.0f;
        float m_CycleOffset = 0.0f;

        bool operator==(const SBlendTreeChild& other) const = default;
    };

    struct SBlendTree
    {
        int m_Id = 0;
        std::string m_Name = "Blend Tree";
        EBlendTreeType m_Type = EBlendTreeType::SIMPLE_1D;
        std::string m_ParameterX;
        std::string m_ParameterY;
        bool m_AutomaticThresholds = true;
        std::vector<SBlendTreeChild> m_vChildren;

        bool operator==(const SBlendTree& other) const = default;
    };

    namespace blend_tree
    {
        constexpr char MOTION_PREFIX = '@';
        constexpr int MAX_CHILDREN = 64;
        constexpr int MAX_DEPTH = 8;
        constexpr float MAX_TIME_SCALE = 100.0f;

        std::string MakeMotion(int id);
        int ParseMotion(const std::string& motion);
        bool Is2D(EBlendTreeType type);
        std::vector<float> ComputeWeights(const SBlendTree& tree, float x, float y,
                                          const std::vector<float>& vDirectWeights);
        void AddChild(SBlendTree& tree, const std::string& motion);
        void UpdateThresholds(SBlendTree& tree);
        SBlendTree Clamp(const SBlendTree& tree);
        nlohmann::json ToJson(const SBlendTree& tree);
        SBlendTree FromJson(const nlohmann::json& json);
    } // blend_tree
} // quark

#endif // __ENGINE_BLEND_TREE_H__
