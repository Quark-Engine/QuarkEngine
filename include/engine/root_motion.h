#ifndef __ENGINE_ROOT_MOTION_H__
#define __ENGINE_ROOT_MOTION_H__

#include "engine/animation_clip.h"
#include "engine/humanoid.h"
#include "engine/skeleton_pose.h"
#include "QuarkCore/QuarkCore.hpp"

#include <vector>

namespace quark
{
    struct SSkeletonClip;

    struct SRootMotion
    {
        Vec3 m_Position = { 0.0f, 0.0f, 0.0f };
        Quaternion m_Rotation;
    };

    struct SRootMotionSource
    {
        const SAnimationClip& m_Clip;
        const SSkeletonClip& m_SkeletonClip;
        const SSkeletonRig& m_Rig;
        const SAvatar& m_Avatar;
        const SAvatar* m_pTargetAvatar = nullptr;
    };

    namespace root_motion
    {
        int FindMotionBone(const SSkeletonRig& rig, const std::vector<Transform>& vPoses);
        int GetMotionBone(const SRootMotionSource& source);
        Transform Evaluate(const SRootMotionSource& source, float time);
        SRootMotion GetDelta(const SRootMotionSource& source, float previousTime, float time);
        SRootMotion Blend(const SRootMotion& from, const SRootMotion& to, float weight);
    } // root_motion
} // quark

#endif // __ENGINE_ROOT_MOTION_H__
