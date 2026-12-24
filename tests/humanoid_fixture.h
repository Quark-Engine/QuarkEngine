#ifndef __TESTS_HUMANOID_FIXTURE_H__
#define __TESTS_HUMANOID_FIXTURE_H__

#include "engine/humanoid.h"
#include "engine/skeleton_pose.h"
#include "QuarkCore/QuarkCore.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

enum class EBoneNaming
{
    MIXAMO,
    BLENDER,
    UNREAL
};

struct SHumanRigBone
{
    quark::EHumanBone m_Bone;
    int m_Parent;
    Vec3 m_Position;
    std::array<const char*, 3> m_apNames;
};

inline const std::vector<SHumanRigBone>& GetHumanRigBones()
{
    using quark::EHumanBone;
    static const std::vector<SHumanRigBone> s_vBones = {
        { EHumanBone::HIPS, -1, { 0.0f, 1.0f, 0.0f }, { "mixamorig:Hips", "hips", "pelvis" } },
        { EHumanBone::SPINE, 0, { 0.0f, 1.1f, 0.0f }, { "mixamorig:Spine", "spine", "spine_01" } },
        { EHumanBone::CHEST, 1, { 0.0f, 1.25f, 0.0f }, { "mixamorig:Spine1", "spine.001", "spine_02" } },
        { EHumanBone::NECK, 2, { 0.0f, 1.5f, 0.0f }, { "mixamorig:Neck", "neck", "neck_01" } },
        { EHumanBone::HEAD, 3, { 0.0f, 1.6f, 0.0f }, { "mixamorig:Head", "head", "head" } },
        { EHumanBone::LEFT_SHOULDER,
          2,
          { 0.05f, 1.45f, 0.0f },
          { "mixamorig:LeftShoulder", "shoulder.L", "clavicle_l" } },
        { EHumanBone::LEFT_UPPER_ARM, 5, { 0.2f, 1.45f, 0.0f }, { "mixamorig:LeftArm", "upper_arm.L", "upperarm_l" } },
        { EHumanBone::LEFT_LOWER_ARM,
          6,
          { 0.45f, 1.45f, 0.0f },
          { "mixamorig:LeftForeArm", "forearm.L", "lowerarm_l" } },
        { EHumanBone::LEFT_HAND, 7, { 0.7f, 1.45f, 0.0f }, { "mixamorig:LeftHand", "hand.L", "hand_l" } },
        { EHumanBone::RIGHT_SHOULDER,
          2,
          { -0.05f, 1.45f, 0.0f },
          { "mixamorig:RightShoulder", "shoulder.R", "clavicle_r" } },
        { EHumanBone::RIGHT_UPPER_ARM,
          9,
          { -0.2f, 1.45f, 0.0f },
          { "mixamorig:RightArm", "upper_arm.R", "upperarm_r" } },
        { EHumanBone::RIGHT_LOWER_ARM,
          10,
          { -0.45f, 1.45f, 0.0f },
          { "mixamorig:RightForeArm", "forearm.R", "lowerarm_r" } },
        { EHumanBone::RIGHT_HAND, 11, { -0.7f, 1.45f, 0.0f }, { "mixamorig:RightHand", "hand.R", "hand_r" } },
        { EHumanBone::LEFT_UPPER_LEG, 0, { 0.1f, 0.95f, 0.0f }, { "mixamorig:LeftUpLeg", "thigh.L", "thigh_l" } },
        { EHumanBone::LEFT_LOWER_LEG, 13, { 0.1f, 0.5f, 0.0f }, { "mixamorig:LeftLeg", "shin.L", "calf_l" } },
        { EHumanBone::LEFT_FOOT, 14, { 0.1f, 0.08f, 0.0f }, { "mixamorig:LeftFoot", "foot.L", "foot_l" } },
        { EHumanBone::LEFT_TOES, 15, { 0.1f, 0.02f, 0.12f }, { "mixamorig:LeftToeBase", "toe.L", "ball_l" } },
        { EHumanBone::RIGHT_UPPER_LEG, 0, { -0.1f, 0.95f, 0.0f }, { "mixamorig:RightUpLeg", "thigh.R", "thigh_r" } },
        { EHumanBone::RIGHT_LOWER_LEG, 17, { -0.1f, 0.5f, 0.0f }, { "mixamorig:RightLeg", "shin.R", "calf_r" } },
        { EHumanBone::RIGHT_FOOT, 18, { -0.1f, 0.08f, 0.0f }, { "mixamorig:RightFoot", "foot.R", "foot_r" } },
        { EHumanBone::RIGHT_TOES, 19, { -0.1f, 0.02f, 0.12f }, { "mixamorig:RightToeBase", "toe.R", "ball_r" } },
    };
    return s_vBones;
}

inline quark::EHumanBone GetHumanRigBone(size_t index)
{
    return GetHumanRigBones()[index].m_Bone;
}

inline quark::SSkeletonRig MakeHumanRig(EBoneNaming naming, float scale, float armDrop, float facing)
{
    const Quaternion turn = QuaternionFromAxisAngle(Vec3{ 0.0f, 1.0f, 0.0f }, facing);
    const std::vector<SHumanRigBone>& vBones = GetHumanRigBones();
    quark::SSkeletonRig rig;
    std::vector<Transform> vGlobals;
    for (size_t i = 0; i < vBones.size(); ++i)
    {
        const SHumanRigBone& bone = vBones[i];
        Vec3 position = bone.m_Position;
        const bool isLowerArm = (i >= 7 && i <= 8) || (i >= 11 && i <= 12);
        if (isLowerArm)
        {
            const float side = position.x > 0.0f ? 1.0f : -1.0f;
            const float length = std::fabs(position.x) - 0.2f;
            position.x = side * (0.2f + length * std::cos(armDrop));
            position.y -= length * std::sin(armDrop);
        }
        Transform global;
        global.translation = (position * scale).rotatedByQuaternion(turn);
        if (naming != EBoneNaming::MIXAMO)
        {
            const Vec3 axis{ 0.6f, 0.0f, 0.8f };
            global.rotation = QuaternionFromAxisAngle(axis, 0.37f * static_cast<float>(i + 1));
        }
        rig.m_vBones.emplace_back(bone.m_apNames[static_cast<size_t>(naming)]);
        rig.m_vParents.push_back(bone.m_Parent);
        rig.m_vBindPose.push_back(
            bone.m_Parent >= 0 ? quark::skeleton_pose::ToLocal(vGlobals[static_cast<size_t>(bone.m_Parent)], global)
                               : global);
        vGlobals.push_back(global);
    }
    return rig;
}

struct SHumanSkeleton
{
    quark::SSkeletonRig m_Rig;
    std::vector<BoneInfo> m_vBones;
    ModelSkeleton m_Skeleton = {};

    explicit SHumanSkeleton(quark::SSkeletonRig rig) : m_Rig(std::move(rig)), m_vBones(m_Rig.m_vBones.size())
    {
        for (size_t i = 0; i < m_vBones.size(); ++i)
        {
            std::snprintf(m_vBones[i].name, sizeof(m_vBones[i].name), "%s", m_Rig.m_vBones[i].c_str());
            m_vBones[i].parent = m_Rig.m_vParents[i];
        }
        m_Skeleton.boneCount = static_cast<unsigned int>(m_vBones.size());
        m_Skeleton.bones = m_vBones.data();
        m_Skeleton.bindPose = m_Rig.m_vBindPose.data();
    }
    SHumanSkeleton(const SHumanSkeleton&) = delete;
    SHumanSkeleton& operator=(const SHumanSkeleton&) = delete;
};

#endif // __TESTS_HUMANOID_FIXTURE_H__
