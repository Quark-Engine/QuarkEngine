#include "engine/animator_ik.h"

#include "engine/humanoid.h"
#include "engine/skeleton_pose.h"
#include "engine/transform.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <vector>

namespace quark::animator_ik
{
    namespace
    {
        constexpr float MIN_LENGTH = 1e-6f;
        const Vec3 UP = { 0.0f, 1.0f, 0.0f };
        const Vec3 FORWARD = { 0.0f, 0.0f, 1.0f };
        constexpr std::array<EHumanBone, IK_GOAL_COUNT> A_UPPER_BONES = { EHumanBone::LEFT_UPPER_LEG,
                                                                          EHumanBone::RIGHT_UPPER_LEG,
                                                                          EHumanBone::LEFT_UPPER_ARM,
                                                                          EHumanBone::RIGHT_UPPER_ARM };

        float Length(const Vec3& vector)
        {
            return std::sqrt(vector.dot(vector));
        }

        EHumanBone Next(EHumanBone bone, int offset)
        {
            return static_cast<EHumanBone>(static_cast<int>(bone) + offset);
        }

        class CIkSolver
        {
        public:
            CIkSolver(const SAvatar& avatar, const Mat4& world, std::vector<Transform>& vPose)
                : m_Avatar(avatar), m_vPose(vPose),
                  m_vGlobals(skeleton_pose::GetGlobals(avatar.m_Rig.m_vParents, vPose)),
                  m_WorldRotation(skeleton_pose::GetRotation(world)), m_IsInvertible(TryInvertAffine(world, m_Inverse))
            {
            }

            void Solve(const SAnimatorIk& ik)
            {
                if (!m_IsInvertible)
                {
                    return;
                }
                MoveBody(ik.m_BodyOffset);
                if (ik.m_LookAt.m_Weight > 0.0f)
                {
                    LookAt(ik.m_LookAt);
                }
                for (size_t goal = 0; goal < IK_GOAL_COUNT; ++goal)
                {
                    ReachGoal(A_UPPER_BONES[goal], ik.m_aGoals[goal], ik.m_aHints[goal]);
                }
            }

        private:
            Vec3 Position(EHumanBone bone) const
            {
                return m_vGlobals[static_cast<size_t>(m_Avatar.GetBone(bone))].translation;
            }

            Quaternion Rotation(EHumanBone bone) const
            {
                return m_vGlobals[static_cast<size_t>(m_Avatar.GetBone(bone))].rotation;
            }

            void SetRotation(EHumanBone bone, const Quaternion& rotation)
            {
                skeleton_pose::SetGlobalRotation(m_Avatar.m_Rig.m_vParents, m_Avatar.GetBone(bone), rotation, m_vPose,
                                                 m_vGlobals);
            }

            void Rotate(EHumanBone bone, const Quaternion& delta)
            {
                SetRotation(bone, QuaternionNormalize(QuaternionMultiply(delta, Rotation(bone))));
            }

            Vec3 GetForward(EHumanBone bone) const
            {
                const Quaternion toReference =
                    QuaternionInvert(m_Avatar.m_aReferenceRotations[static_cast<size_t>(bone)]);
                return FORWARD.rotatedByQuaternion(m_Avatar.m_Basis)
                    .rotatedByQuaternion(QuaternionMultiply(Rotation(bone), toReference));
            }

            void MoveBody(const Vec3& worldOffset)
            {
                if (Length(worldOffset) < MIN_LENGTH)
                {
                    return;
                }
                const Vec3 origin = skeleton_pose::TransformPoint(m_Inverse, Vec3{ 0.0f, 0.0f, 0.0f });
                Transform hips = m_vGlobals[static_cast<size_t>(m_Avatar.GetBone(EHumanBone::HIPS))];
                hips.translation = hips.translation + skeleton_pose::TransformPoint(m_Inverse, worldOffset) - origin;
                skeleton_pose::SetGlobal(m_Avatar.m_Rig.m_vParents, m_Avatar.GetBone(EHumanBone::HIPS), hips, m_vPose,
                                         m_vGlobals);
            }

            void ReachGoal(EHumanBone upper, const SIkGoal& goal, const SIkHint& hint)
            {
                const EHumanBone lower = Next(upper, 1);
                const EHumanBone end = Next(upper, 2);
                const Quaternion endRotation = Rotation(end);
                const float positionWeight = std::clamp(goal.m_PositionWeight, 0.0f, 1.0f);
                const float rotationWeight = std::clamp(goal.m_RotationWeight, 0.0f, 1.0f);
                if (positionWeight > 0.0f)
                {
                    const Vec3 target = skeleton_pose::TransformPoint(m_Inverse, goal.m_Position);
                    BendLimb(upper, lower, end, Position(end) + (target - Position(end)) * positionWeight);
                    PointAtHint(upper, lower, end, skeleton_pose::TransformPoint(m_Inverse, hint.m_Position),
                                std::clamp(hint.m_Weight, 0.0f, 1.0f));
                }
                if (rotationWeight > 0.0f || positionWeight > 0.0f)
                {
                    const Quaternion local = QuaternionMultiply(QuaternionInvert(m_WorldRotation), goal.m_Rotation);
                    const Quaternion reference = QuaternionMultiply(
                        QuaternionInvert(m_Avatar.m_Basis), m_Avatar.m_aReferenceRotations[static_cast<size_t>(end)]);
                    SetRotation(
                        end,
                        skeleton_pose::LerpRotation(endRotation, QuaternionMultiply(local, reference), rotationWeight));
                }
            }

            void BendLimb(EHumanBone upper, EHumanBone lower, EHumanBone end, const Vec3& target)
            {
                constexpr float MAX_REACH = 0.9999f;
                const Vec3 root = Position(upper);
                const Vec3 toMiddle = Position(lower) - root;
                const Vec3 toEnd = Position(end) - root;
                const float upperLength = Length(toMiddle);
                const float lowerLength = Length(Position(end) - Position(lower));
                const float targetLength = Length(target - root);
                if (upperLength < MIN_LENGTH || lowerLength < MIN_LENGTH || targetLength < MIN_LENGTH)
                {
                    return;
                }
                const float reach = std::clamp(targetLength, std::fabs(upperLength - lowerLength) + MIN_LENGTH,
                                               (upperLength + lowerLength) * MAX_REACH);
                const Vec3 axis = GetBendAxis(upper, toMiddle, toEnd);
                const float currentAngle = InnerAngle(upperLength, lowerLength, Length(toEnd));
                const float wantedAngle = InnerAngle(upperLength, lowerLength, reach);
                Rotate(lower, QuaternionFromAxisAngle(axis, currentAngle - wantedAngle));
                Rotate(upper, skeleton_pose::RotationBetween(Position(end) - root, target - root));
            }

            Vec3 GetBendAxis(EHumanBone upper, const Vec3& toMiddle, const Vec3& toEnd) const
            {
                Vec3 axis = toMiddle.cross(toEnd - toMiddle);
                if (Length(axis) < 1e-3f * Length(toMiddle) * Length(toEnd))
                {
                    const bool isLeg = upper == EHumanBone::LEFT_UPPER_LEG || upper == EHumanBone::RIGHT_UPPER_LEG;
                    const Vec3 forward = FORWARD.rotatedByQuaternion(m_Avatar.m_Basis);
                    axis = isLeg ? forward.cross(toMiddle) : toMiddle.cross(forward);
                }
                return axis * (1.0f / std::max(Length(axis), MIN_LENGTH));
            }

            static float InnerAngle(float first, float second, float opposite)
            {
                const float cosine = (first * first + second * second - opposite * opposite) / (2.0f * first * second);
                return std::acos(std::clamp(cosine, -1.0f, 1.0f));
            }

            void PointAtHint(EHumanBone upper, EHumanBone lower, EHumanBone end, const Vec3& hint, float weight)
            {
                const Vec3 root = Position(upper);
                Vec3 axis = Position(end) - root;
                const float length = Length(axis);
                if (weight <= 0.0f || length < MIN_LENGTH)
                {
                    return;
                }
                axis = axis * (1.0f / length);
                const Vec3 middle = Position(lower) - root;
                const Vec3 current = middle - axis * middle.dot(axis);
                const Vec3 wanted = (hint - root) - axis * (hint - root).dot(axis);
                if (Length(current) < MIN_LENGTH || Length(wanted) < MIN_LENGTH)
                {
                    return;
                }
                const float angle = std::atan2(axis.dot(current.cross(wanted)), current.dot(wanted));
                Rotate(upper, QuaternionFromAxisAngle(axis, angle * weight));
            }

            void LookAt(const SIkLookAt& lookAt)
            {
                const Vec3 target = skeleton_pose::TransformPoint(m_Inverse, lookAt.m_Position);
                const float weight = std::clamp(lookAt.m_Weight, 0.0f, 1.0f);
                const float clampWeight = std::clamp(lookAt.m_ClampWeight, 0.0f, 1.0f);
                Turn({ EHumanBone::SPINE, EHumanBone::CHEST, EHumanBone::UPPER_CHEST }, EHumanBone::HEAD, target,
                     weight * std::clamp(lookAt.m_BodyWeight, 0.0f, 1.0f), clampWeight);
                Turn({ EHumanBone::NECK, EHumanBone::HEAD }, EHumanBone::HEAD, target,
                     weight * std::clamp(lookAt.m_HeadWeight, 0.0f, 1.0f), clampWeight);
                for (const EHumanBone eye : { EHumanBone::LEFT_EYE, EHumanBone::RIGHT_EYE })
                {
                    Turn({ eye }, eye, target, weight * std::clamp(lookAt.m_EyesWeight, 0.0f, 1.0f), clampWeight);
                }
            }

            void Turn(std::initializer_list<EHumanBone> bones, EHumanBone looking, const Vec3& target, float weight,
                      float clampWeight)
            {
                int remaining = static_cast<int>(std::count_if(bones.begin(), bones.end(),
                                                               [this](EHumanBone bone)
                                                               {
                                                                   return m_Avatar.GetBone(bone) >= 0;
                                                               }));
                if (weight <= 0.0f || m_Avatar.GetBone(looking) < 0)
                {
                    return;
                }
                const Vec3 direction = ClampDirection(target - Position(looking), clampWeight);
                const Quaternion start = GetLookRotation(GetForward(looking));
                const Quaternion wanted = skeleton_pose::LerpRotation(start, GetLookRotation(direction), weight);
                for (const EHumanBone bone : bones)
                {
                    if (m_Avatar.GetBone(bone) < 0)
                    {
                        continue;
                    }
                    const Quaternion current = GetLookRotation(GetForward(looking));
                    const Quaternion delta = QuaternionMultiply(wanted, QuaternionInvert(current));
                    Rotate(bone,
                           skeleton_pose::LerpRotation(Quaternion{}, delta, 1.0f / static_cast<float>(remaining)));
                    --remaining;
                }
            }

            Vec3 ClampDirection(const Vec3& direction, float clampWeight) const
            {
                const Vec3 forward = FORWARD.rotatedByQuaternion(m_Avatar.m_Basis);
                const float length = Length(direction);
                if (length < MIN_LENGTH)
                {
                    return forward;
                }
                const float maxAngle = (1.0f - clampWeight) * PI;
                const float angle = std::acos(std::clamp(direction.dot(forward) / length, -1.0f, 1.0f));
                if (angle <= maxAngle)
                {
                    return direction;
                }
                return forward.rotatedByQuaternion(skeleton_pose::LerpRotation(
                    Quaternion{}, skeleton_pose::RotationBetween(forward, direction), maxAngle / angle));
            }

            Quaternion GetLookRotation(const Vec3& direction) const
            {
                const Vec3 up = UP.rotatedByQuaternion(m_Avatar.m_Basis);
                const Vec3 forward = direction * (1.0f / std::max(Length(direction), MIN_LENGTH));
                const Vec3 side = up.cross(forward);
                if (Length(side) < 1e-3f)
                {
                    return QuaternionMultiply(
                        skeleton_pose::RotationBetween(FORWARD.rotatedByQuaternion(m_Avatar.m_Basis), forward),
                        m_Avatar.m_Basis);
                }
                const Vec3 left = side * (1.0f / Length(side));
                return skeleton_pose::BasisRotation(left, forward.cross(left), forward);
            }

            const SAvatar& m_Avatar;
            std::vector<Transform>& m_vPose;
            std::vector<Transform> m_vGlobals;
            Quaternion m_WorldRotation;
            Mat4 m_Inverse;
            bool m_IsInvertible = false;
        };
    } // anonymous

    EHumanBone GetGoalBone(EIkGoal goal)
    {
        return Next(A_UPPER_BONES[static_cast<size_t>(goal)], 2);
    }

    SIkGoal GetGoal(const SAvatar& avatar, const std::vector<Transform>& vPose, const Mat4& world, EIkGoal goal)
    {
        const EHumanBone bone = GetGoalBone(goal);
        const Transform global = skeleton_pose::GetGlobal(avatar.m_Rig.m_vParents, vPose.data(), avatar.GetBone(bone));
        const Quaternion reference = avatar.m_aReferenceRotations[static_cast<size_t>(bone)];
        const Quaternion rotation =
            QuaternionMultiply(QuaternionMultiply(global.rotation, QuaternionInvert(reference)), avatar.m_Basis);
        SIkGoal result;
        result.m_Position = skeleton_pose::TransformPoint(world, global.translation);
        result.m_Rotation = QuaternionNormalize(QuaternionMultiply(skeleton_pose::GetRotation(world), rotation));
        return result;
    }

    Vec3 GetHint(const SAvatar& avatar, const std::vector<Transform>& vPose, const Mat4& world, EIkGoal goal)
    {
        const int bone = avatar.GetBone(Next(A_UPPER_BONES[static_cast<size_t>(goal)], 1));
        return skeleton_pose::TransformPoint(
            world, skeleton_pose::GetGlobal(avatar.m_Rig.m_vParents, vPose.data(), bone).translation);
    }

    Vec3 GetBodyPosition(const SAvatar& avatar, const std::vector<Transform>& vPose, const Mat4& world)
    {
        const int hips = avatar.GetBone(EHumanBone::HIPS);
        return skeleton_pose::TransformPoint(
            world, skeleton_pose::GetGlobal(avatar.m_Rig.m_vParents, vPose.data(), hips).translation);
    }

    void Solve(const SAvatar& avatar, const SAnimatorIk& ik, const Mat4& world, std::vector<Transform>& vPose)
    {
        if (avatar.m_IsValid && vPose.size() == avatar.m_Rig.m_vBones.size())
        {
            CIkSolver(avatar, world, vPose).Solve(ik);
        }
    }
} // quark::animator_ik
