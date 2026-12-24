#include "engine/root_motion.h"

#include "engine/animation_clip.h"
#include "engine/humanoid.h"
#include "engine/skeletal_animation.h"
#include "engine/skeleton_pose.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <vector>

namespace quark::root_motion
{
    namespace
    {
        constexpr int MAX_CYCLES = 16;
        const Vec3 UP = { 0.0f, 1.0f, 0.0f };

        struct SRootPoint
        {
            Vec3 m_Position;
            Quaternion m_Rotation;
        };

        Quaternion Twist(const Quaternion& rotation, const Vec3& axis)
        {
            const float projection = rotation.x * axis.x + rotation.y * axis.y + rotation.z * axis.z;
            const float length = std::sqrt(projection * projection + rotation.w * rotation.w);
            if (length < 1e-6f)
            {
                return Quaternion{};
            }
            const float scale = projection / length;
            return Quaternion{ axis.x * scale, axis.y * scale, axis.z * scale, rotation.w / length };
        }

        SRootPoint GetPoint(const SRootMotionSource& source, int bone, float time)
        {
            const std::vector<int>& vParents = source.m_Rig.m_vParents;
            Transform global = skeletal_animation::SampleBone(source.m_SkeletonClip, vParents.size(), bone, time);
            for (int parent = vParents[static_cast<size_t>(bone)]; parent >= 0;
                 parent = vParents[static_cast<size_t>(parent)])
            {
                global = skeleton_pose::Combine(
                    skeletal_animation::SampleBone(source.m_SkeletonClip, vParents.size(), parent, time), global);
            }
            if (!source.m_pTargetAvatar)
            {
                return { global.translation, global.rotation };
            }
            const SAvatar& target = *source.m_pTargetAvatar;
            const Quaternion toTarget = QuaternionMultiply(target.m_Basis, QuaternionInvert(source.m_Avatar.m_Basis));
            const float scale = target.m_HipsHeight / source.m_Avatar.m_HipsHeight;
            const Vec3 offset = (global.translation - source.m_Avatar.m_HipsPosition).rotatedByQuaternion(toTarget);
            return { target.m_HipsPosition + offset * scale,
                     QuaternionMultiply(QuaternionMultiply(toTarget, global.rotation), QuaternionInvert(toTarget)) };
        }

        Vec3 GetUp(const SRootMotionSource& source)
        {
            const SAvatar& avatar = source.m_pTargetAvatar ? *source.m_pTargetAvatar : source.m_Avatar;
            return avatar.m_IsValid ? UP.rotatedByQuaternion(avatar.m_Basis) : UP;
        }
    } // anonymous

    int FindMotionBone(const SSkeletonRig& rig, const std::vector<Transform>& vPoses)
    {
        const size_t boneCount = rig.m_vBones.size();
        for (size_t bone = 0; bone < boneCount; ++bone)
        {
            for (size_t pose = bone + boneCount; pose < vPoses.size(); pose += boneCount)
            {
                if (std::memcmp(&vPoses[pose], &vPoses[bone], sizeof(Transform)) != 0)
                {
                    return static_cast<int>(bone);
                }
            }
        }
        return boneCount > 0 ? 0 : -1;
    }

    int GetMotionBone(const SRootMotionSource& source)
    {
        return source.m_Avatar.m_IsValid ? source.m_Avatar.GetBone(EHumanBone::HIPS)
                                         : source.m_SkeletonClip.m_MotionBone;
    }

    Transform Evaluate(const SRootMotionSource& source, float time)
    {
        Transform motion;
        const int bone = GetMotionBone(source);
        if (bone < 0)
        {
            return motion;
        }
        const Vec3 up = GetUp(source);
        const SRootPoint start = GetPoint(source, bone, 0.0f);
        const SRootPoint point = GetPoint(source, bone, time);
        if (!source.m_Clip.m_BakeRootRotation)
        {
            motion.rotation = Twist(QuaternionMultiply(point.m_Rotation, QuaternionInvert(start.m_Rotation)), up);
        }
        const Vec3 offset = point.m_Position - start.m_Position.rotatedByQuaternion(motion.rotation);
        const Vec3 vertical = up * offset.dot(up);
        if (!source.m_Clip.m_BakeRootPositionY)
        {
            motion.translation = vertical;
        }
        if (!source.m_Clip.m_BakeRootPositionXz)
        {
            motion.translation = motion.translation + (offset - vertical);
        }
        return motion;
    }

    SRootMotion GetDelta(const SRootMotionSource& source, float previousTime, float time)
    {
        const float length = animation_clip::GetLength(source.m_Clip);
        const bool loops = source.m_Clip.m_LoopTime;
        const float previousCycle = loops ? std::floor(previousTime / length) : 0.0f;
        const float cycle = loops ? std::floor(time / length) : 0.0f;
        const Transform start = Evaluate(source, previousTime - previousCycle * length);
        Transform end = Evaluate(source, time - cycle * length);
        const int cycles = std::clamp(static_cast<int>(cycle - previousCycle), -MAX_CYCLES, MAX_CYCLES);
        if (cycles != 0)
        {
            const Transform whole = Evaluate(source, length);
            const Transform step = cycles > 0 ? whole : skeleton_pose::ToLocal(whole, Transform{});
            for (int i = 0; i < std::abs(cycles); ++i)
            {
                end = skeleton_pose::Combine(step, end);
            }
        }
        const Transform delta = skeleton_pose::ToLocal(start, end);
        return { delta.translation, delta.rotation };
    }

    SRootMotion Blend(const SRootMotion& from, const SRootMotion& to, float weight)
    {
        return { from.m_Position + (to.m_Position - from.m_Position) * weight,
                 skeleton_pose::LerpRotation(from.m_Rotation, to.m_Rotation, weight) };
    }
} // quark::root_motion
