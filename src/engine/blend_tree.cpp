#include "engine/blend_tree.h"

#include "engine/json_fields.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <numeric>
#include <string>
#include <utility>
#include <vector>

namespace quark::blend_tree
{
    namespace
    {
        constexpr float MIN_LENGTH = 1e-5f;
        constexpr float MAX_VALUE = 100000.0f;
        constexpr float DIRECTION_SCALE = 2.0f;
        constexpr std::array<const char*, 5> A_TYPE_NAMES = { "1d", "2d_simple_directional", "2d_freeform_directional",
                                                              "2d_freeform_cartesian", "direct" };

        struct SPoint
        {
            float m_X = 0.0f;
            float m_Y = 0.0f;
        };

        float Dot(const SPoint& left, const SPoint& right)
        {
            return left.m_X * right.m_X + left.m_Y * right.m_Y;
        }

        float Cross(const SPoint& left, const SPoint& right)
        {
            return left.m_X * right.m_Y - left.m_Y * right.m_X;
        }

        float Length(const SPoint& point)
        {
            return std::sqrt(Dot(point, point));
        }

        SPoint PointOf(const SBlendTreeChild& child)
        {
            return { child.m_PositionX, child.m_PositionY };
        }

        float SignedAngle(const SPoint& from, const SPoint& to)
        {
            return Length(from) < MIN_LENGTH || Length(to) < MIN_LENGTH ? 0.0f
                                                                        : std::atan2(Cross(from, to), Dot(from, to));
        }

        void Normalize(std::vector<float>& vWeights)
        {
            const float total = std::accumulate(vWeights.begin(), vWeights.end(), 0.0f);
            if (total <= MIN_LENGTH)
            {
                std::fill(vWeights.begin(), vWeights.end(), 0.0f);
                return;
            }
            for (float& weight : vWeights)
            {
                weight /= total;
            }
        }

        std::vector<float> ComputeLinear(const SBlendTree& tree, float value)
        {
            std::vector<float> vWeights(tree.m_vChildren.size(), 0.0f);
            int below = -1;
            int above = -1;
            for (int i = 0; i < static_cast<int>(tree.m_vChildren.size()); ++i)
            {
                const float threshold = tree.m_vChildren[static_cast<size_t>(i)].m_Threshold;
                if (threshold <= value &&
                    (below < 0 || threshold >= tree.m_vChildren[static_cast<size_t>(below)].m_Threshold))
                {
                    below = i;
                }
                if (threshold > value &&
                    (above < 0 || threshold < tree.m_vChildren[static_cast<size_t>(above)].m_Threshold))
                {
                    above = i;
                }
            }
            if (below < 0 || above < 0)
            {
                vWeights[static_cast<size_t>(std::max(below, above))] = 1.0f;
                return vWeights;
            }
            const float start = tree.m_vChildren[static_cast<size_t>(below)].m_Threshold;
            const float end = tree.m_vChildren[static_cast<size_t>(above)].m_Threshold;
            const float weight = (value - start) / (end - start);
            vWeights[static_cast<size_t>(below)] = 1.0f - weight;
            vWeights[static_cast<size_t>(above)] = weight;
            return vWeights;
        }

        std::vector<float> ComputeSimpleDirectional(const SBlendTree& tree, const SPoint& value)
        {
            const size_t count = tree.m_vChildren.size();
            std::vector<float> vWeights(count, 0.0f);
            int center = -1;
            int left = -1;
            int right = -1;
            float leftAngle = 0.0f;
            float rightAngle = 0.0f;
            for (int i = 0; i < static_cast<int>(count); ++i)
            {
                const SPoint point = PointOf(tree.m_vChildren[static_cast<size_t>(i)]);
                if (Length(point) < MIN_LENGTH)
                {
                    center = i;
                    continue;
                }
                const float angle = SignedAngle(value, point);
                if (angle >= 0.0f && (left < 0 || angle < leftAngle))
                {
                    left = i;
                    leftAngle = angle;
                }
                if (angle <= 0.0f && (right < 0 || angle > rightAngle))
                {
                    right = i;
                    rightAngle = angle;
                }
            }
            float outer = 0.0f;
            if (Length(value) >= MIN_LENGTH)
            {
                const auto fnProject = [&](int child)
                {
                    const SPoint point = PointOf(tree.m_vChildren[static_cast<size_t>(child)]);
                    vWeights[static_cast<size_t>(child)] =
                        std::clamp(Dot(value, point) / Dot(point, point), 0.0f, 1.0f);
                    outer = vWeights[static_cast<size_t>(child)];
                };
                if (left >= 0 && right >= 0 && left != right && leftAngle - rightAngle < std::numbers::pi_v<float>)
                {
                    const SPoint leftPoint = PointOf(tree.m_vChildren[static_cast<size_t>(left)]);
                    const SPoint rightPoint = PointOf(tree.m_vChildren[static_cast<size_t>(right)]);
                    const float determinant = Cross(rightPoint, leftPoint);
                    if (std::fabs(determinant) > MIN_LENGTH)
                    {
                        const float rightWeight = std::max(0.0f, Cross(value, leftPoint) / determinant);
                        const float leftWeight = std::max(0.0f, Cross(rightPoint, value) / determinant);
                        const float scale = std::max(1.0f, leftWeight + rightWeight);
                        vWeights[static_cast<size_t>(left)] = leftWeight / scale;
                        vWeights[static_cast<size_t>(right)] = rightWeight / scale;
                        outer = (leftWeight + rightWeight) / scale;
                    }
                    else
                    {
                        fnProject(left);
                    }
                }
                else if (left >= 0 || right >= 0)
                {
                    const bool useLeft = right < 0 || (left >= 0 && leftAngle <= -rightAngle);
                    fnProject(useLeft ? left : right);
                }
            }
            const float rest = std::max(0.0f, 1.0f - outer);
            if (center >= 0)
            {
                vWeights[static_cast<size_t>(center)] += rest;
                return vWeights;
            }
            for (float& weight : vWeights)
            {
                weight += rest / static_cast<float>(count);
            }
            return vWeights;
        }

        SPoint DirectionalOffset(const SPoint& from, const SPoint& to, const SPoint& direction, float averageLength)
        {
            const float angle =
                Length(from) < MIN_LENGTH || Length(to) < MIN_LENGTH ? 0.0f : SignedAngle(from, direction);
            return { (Length(to) - Length(from)) / averageLength, angle * DIRECTION_SCALE };
        }

        float FreeformInfluence(EBlendTreeType type, const SPoint& from, const SPoint& to, const SPoint& value)
        {
            SPoint offset{ to.m_X - from.m_X, to.m_Y - from.m_Y };
            SPoint sample{ value.m_X - from.m_X, value.m_Y - from.m_Y };
            if (type == EBlendTreeType::FREEFORM_DIRECTIONAL_2D)
            {
                const float averageLength = std::max((Length(from) + Length(to)) * 0.5f, MIN_LENGTH);
                offset = DirectionalOffset(from, to, to, averageLength);
                sample = DirectionalOffset(from, value, value, averageLength);
                if (Length(from) < MIN_LENGTH || Length(to) < MIN_LENGTH)
                {
                    offset.m_Y = 0.0f;
                    sample.m_Y = 0.0f;
                }
                else if (sample.m_Y * offset.m_Y < 0.0f)
                {
                    constexpr float FULL_TURN = 2.0f * std::numbers::pi_v<float> * DIRECTION_SCALE;
                    sample.m_Y *= -std::fabs(offset.m_Y) / (FULL_TURN - std::fabs(offset.m_Y));
                }
            }
            const float lengthSquared = Dot(offset, offset);
            return lengthSquared < MIN_LENGTH * MIN_LENGTH
                ? 1.0f
                : std::clamp(1.0f - Dot(sample, offset) / lengthSquared, 0.0f, 1.0f);
        }

        std::vector<float> ComputeFreeform(const SBlendTree& tree, const SPoint& value)
        {
            const size_t count = tree.m_vChildren.size();
            std::vector<float> vWeights(count, 1.0f);
            for (size_t i = 0; i < count; ++i)
            {
                for (size_t j = 0; j < count; ++j)
                {
                    if (i != j)
                    {
                        vWeights[i] = std::min(vWeights[i],
                                               FreeformInfluence(tree.m_Type, PointOf(tree.m_vChildren[i]),
                                                                 PointOf(tree.m_vChildren[j]), value));
                    }
                }
            }
            Normalize(vWeights);
            return vWeights;
        }

        float ClampFinite(float value, float limit, float fallback)
        {
            return std::isfinite(value) ? std::clamp(value, -limit, limit) : fallback;
        }
    } // anonymous

    std::string MakeMotion(int id)
    {
        return std::string(1, MOTION_PREFIX) + std::to_string(id);
    }

    int ParseMotion(const std::string& motion)
    {
        constexpr size_t MAX_DIGITS = 8;
        if (motion.size() < 2 || motion.size() > MAX_DIGITS + 1 || motion.front() != MOTION_PREFIX ||
            motion.find_first_not_of("0123456789", 1) != std::string::npos)
        {
            return -1;
        }
        return std::stoi(motion.substr(1));
    }

    bool Is2D(EBlendTreeType type)
    {
        return type != EBlendTreeType::SIMPLE_1D && type != EBlendTreeType::DIRECT;
    }

    std::vector<float> ComputeWeights(const SBlendTree& tree, float x, float y,
                                      const std::vector<float>& vDirectWeights)
    {
        if (tree.m_vChildren.empty())
        {
            return {};
        }
        switch (tree.m_Type)
        {
            case EBlendTreeType::SIMPLE_DIRECTIONAL_2D:
                return ComputeSimpleDirectional(tree, { x, y });
            case EBlendTreeType::FREEFORM_DIRECTIONAL_2D:
            case EBlendTreeType::FREEFORM_CARTESIAN_2D:
                return ComputeFreeform(tree, { x, y });
            case EBlendTreeType::DIRECT:
            {
                std::vector<float> vWeights(tree.m_vChildren.size(), 0.0f);
                for (size_t i = 0; i < std::min(vWeights.size(), vDirectWeights.size()); ++i)
                {
                    vWeights[i] = std::max(0.0f, vDirectWeights[i]);
                }
                Normalize(vWeights);
                return vWeights;
            }
            case EBlendTreeType::SIMPLE_1D:
                break;
        }
        return ComputeLinear(tree, x);
    }

    void AddChild(SBlendTree& tree, const std::string& motion)
    {
        if (tree.m_vChildren.size() >= static_cast<size_t>(MAX_CHILDREN))
        {
            return;
        }
        SBlendTreeChild child;
        child.m_Motion = motion;
        if (!tree.m_vChildren.empty())
        {
            const float last = tree.m_vChildren.back().m_Threshold;
            child.m_Threshold = tree.m_AutomaticThresholds && tree.m_vChildren.size() > 1 ? last : last + 1.0f;
        }
        tree.m_vChildren.push_back(std::move(child));
        UpdateThresholds(tree);
    }

    void UpdateThresholds(SBlendTree& tree)
    {
        if (!tree.m_AutomaticThresholds || tree.m_vChildren.size() < 2)
        {
            return;
        }
        const float first = tree.m_vChildren.front().m_Threshold;
        const float last = tree.m_vChildren.back().m_Threshold;
        const float range = last > first ? last - first : 1.0f;
        for (size_t i = 0; i < tree.m_vChildren.size(); ++i)
        {
            tree.m_vChildren[i].m_Threshold =
                first + range * static_cast<float>(i) / static_cast<float>(tree.m_vChildren.size() - 1);
        }
    }

    SBlendTree Clamp(const SBlendTree& tree)
    {
        SBlendTree clamped = tree;
        if (clamped.m_vChildren.size() > static_cast<size_t>(MAX_CHILDREN))
        {
            clamped.m_vChildren.resize(static_cast<size_t>(MAX_CHILDREN));
        }
        for (SBlendTreeChild& child : clamped.m_vChildren)
        {
            child.m_Threshold = ClampFinite(child.m_Threshold, MAX_VALUE, 0.0f);
            child.m_PositionX = ClampFinite(child.m_PositionX, MAX_VALUE, 0.0f);
            child.m_PositionY = ClampFinite(child.m_PositionY, MAX_VALUE, 0.0f);
            child.m_CycleOffset = ClampFinite(child.m_CycleOffset, MAX_VALUE, 0.0f);
            child.m_TimeScale = ClampFinite(child.m_TimeScale, MAX_TIME_SCALE, 1.0f);
        }
        return clamped;
    }

    nlohmann::json ToJson(const SBlendTree& tree)
    {
        nlohmann::json children = nlohmann::json::array();
        for (const SBlendTreeChild& child : tree.m_vChildren)
        {
            children.push_back({ { "motion", child.m_Motion },
                                 { "threshold", child.m_Threshold },
                                 { "position", { child.m_PositionX, child.m_PositionY } },
                                 { "direct_parameter", child.m_DirectParameter },
                                 { "time_scale", child.m_TimeScale },
                                 { "cycle_offset", child.m_CycleOffset } });
        }
        return { { "id", tree.m_Id },
                 { "name", tree.m_Name },
                 { "type", A_TYPE_NAMES[static_cast<size_t>(tree.m_Type)] },
                 { "parameter_x", tree.m_ParameterX },
                 { "parameter_y", tree.m_ParameterY },
                 { "automatic_thresholds", tree.m_AutomaticThresholds },
                 { "children", std::move(children) } };
    }

    SBlendTree FromJson(const nlohmann::json& json)
    {
        using json_fields::Read;
        SBlendTree tree;
        if (!json.is_object())
        {
            return tree;
        }
        std::string type;
        Read(json, "id", tree.m_Id);
        Read(json, "name", tree.m_Name);
        Read(json, "type", type);
        Read(json, "parameter_x", tree.m_ParameterX);
        Read(json, "parameter_y", tree.m_ParameterY);
        Read(json, "automatic_thresholds", tree.m_AutomaticThresholds);
        for (size_t i = 0; i < A_TYPE_NAMES.size(); ++i)
        {
            if (type == A_TYPE_NAMES[i])
            {
                tree.m_Type = static_cast<EBlendTreeType>(i);
            }
        }
        if (const auto it = json.find("children"); it != json.end() && it->is_array())
        {
            for (const nlohmann::json& element : *it)
            {
                if (!element.is_object())
                {
                    continue;
                }
                SBlendTreeChild child;
                Read(element, "motion", child.m_Motion);
                Read(element, "threshold", child.m_Threshold);
                Read(element, "direct_parameter", child.m_DirectParameter);
                Read(element, "time_scale", child.m_TimeScale);
                Read(element, "cycle_offset", child.m_CycleOffset);
                if (const auto position = element.find("position");
                    position != element.end() && json_fields::IsNumberArray(*position, 2))
                {
                    child.m_PositionX = (*position)[0].get<float>();
                    child.m_PositionY = (*position)[1].get<float>();
                }
                tree.m_vChildren.push_back(std::move(child));
            }
        }
        return Clamp(tree);
    }
} // quark::blend_tree
