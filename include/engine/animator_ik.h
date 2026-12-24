#ifndef __ENGINE_ANIMATOR_IK_H__
#define __ENGINE_ANIMATOR_IK_H__

#include "engine/humanoid.h"
#include "QuarkCore/QuarkCore.hpp"

#include <array>
#include <cstddef>
#include <vector>

namespace quark
{
    enum class EIkGoal
    {
        LEFT_FOOT = 0,
        RIGHT_FOOT = 1,
        LEFT_HAND = 2,
        RIGHT_HAND = 3,
        COUNT = 4
    };

    constexpr size_t IK_GOAL_COUNT = static_cast<size_t>(EIkGoal::COUNT);

    struct SIkGoal
    {
        Vec3 m_Position = { 0.0f, 0.0f, 0.0f };
        Quaternion m_Rotation;
        float m_PositionWeight = 0.0f;
        float m_RotationWeight = 0.0f;
    };

    struct SIkHint
    {
        Vec3 m_Position = { 0.0f, 0.0f, 0.0f };
        float m_Weight = 0.0f;
    };

    struct SIkLookAt
    {
        Vec3 m_Position = { 0.0f, 0.0f, 0.0f };
        float m_Weight = 0.0f;
        float m_BodyWeight = 0.0f;
        float m_HeadWeight = 1.0f;
        float m_EyesWeight = 0.0f;
        float m_ClampWeight = 0.5f;
    };

    struct SAnimatorIk
    {
        std::array<SIkGoal, IK_GOAL_COUNT> m_aGoals = {};
        std::array<SIkHint, IK_GOAL_COUNT> m_aHints = {};
        SIkLookAt m_LookAt;
        Vec3 m_BodyOffset = { 0.0f, 0.0f, 0.0f };
    };

    namespace animator_ik
    {
        EHumanBone GetGoalBone(EIkGoal goal);
        SIkGoal GetGoal(const SAvatar& avatar, const std::vector<Transform>& vPose, const Mat4& world, EIkGoal goal);
        Vec3 GetHint(const SAvatar& avatar, const std::vector<Transform>& vPose, const Mat4& world, EIkGoal goal);
        Vec3 GetBodyPosition(const SAvatar& avatar, const std::vector<Transform>& vPose, const Mat4& world);
        void Solve(const SAvatar& avatar, const SAnimatorIk& ik, const Mat4& world, std::vector<Transform>& vPose);
    } // animator_ik
} // quark

#endif // __ENGINE_ANIMATOR_IK_H__
