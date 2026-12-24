#ifndef __ENGINE_HUMANOID_H__
#define __ENGINE_HUMANOID_H__

#include "engine/skeleton_pose.h"
#include "QuarkCore/QuarkCore.hpp"

#include <array>
#include <cstddef>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace quark
{
    enum class EHumanBone
    {
        HIPS = 0,
        SPINE = 1,
        CHEST = 2,
        UPPER_CHEST = 3,
        NECK = 4,
        HEAD = 5,
        LEFT_SHOULDER = 6,
        LEFT_UPPER_ARM = 7,
        LEFT_LOWER_ARM = 8,
        LEFT_HAND = 9,
        RIGHT_SHOULDER = 10,
        RIGHT_UPPER_ARM = 11,
        RIGHT_LOWER_ARM = 12,
        RIGHT_HAND = 13,
        LEFT_UPPER_LEG = 14,
        LEFT_LOWER_LEG = 15,
        LEFT_FOOT = 16,
        LEFT_TOES = 17,
        RIGHT_UPPER_LEG = 18,
        RIGHT_LOWER_LEG = 19,
        RIGHT_FOOT = 20,
        RIGHT_TOES = 21,
        LEFT_THUMB_PROXIMAL = 22,
        LEFT_THUMB_INTERMEDIATE = 23,
        LEFT_THUMB_DISTAL = 24,
        LEFT_INDEX_PROXIMAL = 25,
        LEFT_INDEX_INTERMEDIATE = 26,
        LEFT_INDEX_DISTAL = 27,
        LEFT_MIDDLE_PROXIMAL = 28,
        LEFT_MIDDLE_INTERMEDIATE = 29,
        LEFT_MIDDLE_DISTAL = 30,
        LEFT_RING_PROXIMAL = 31,
        LEFT_RING_INTERMEDIATE = 32,
        LEFT_RING_DISTAL = 33,
        LEFT_LITTLE_PROXIMAL = 34,
        LEFT_LITTLE_INTERMEDIATE = 35,
        LEFT_LITTLE_DISTAL = 36,
        RIGHT_THUMB_PROXIMAL = 37,
        RIGHT_THUMB_INTERMEDIATE = 38,
        RIGHT_THUMB_DISTAL = 39,
        RIGHT_INDEX_PROXIMAL = 40,
        RIGHT_INDEX_INTERMEDIATE = 41,
        RIGHT_INDEX_DISTAL = 42,
        RIGHT_MIDDLE_PROXIMAL = 43,
        RIGHT_MIDDLE_INTERMEDIATE = 44,
        RIGHT_MIDDLE_DISTAL = 45,
        RIGHT_RING_PROXIMAL = 46,
        RIGHT_RING_INTERMEDIATE = 47,
        RIGHT_RING_DISTAL = 48,
        RIGHT_LITTLE_PROXIMAL = 49,
        RIGHT_LITTLE_INTERMEDIATE = 50,
        RIGHT_LITTLE_DISTAL = 51,
        LEFT_EYE = 52,
        RIGHT_EYE = 53,
        COUNT = 54
    };

    enum class ERigType
    {
        AUTO = 0,
        GENERIC = 1,
        HUMANOID = 2
    };

    constexpr size_t HUMAN_BONE_COUNT = static_cast<size_t>(EHumanBone::COUNT);

    using THumanBones = std::array<int, HUMAN_BONE_COUNT>;

    struct SRigSettings
    {
        ERigType m_Type = ERigType::AUTO;
        std::map<std::string, std::string> m_BoneNames;

        bool operator==(const SRigSettings& other) const = default;
    };

    struct SAvatar
    {
        ERigType m_Type = ERigType::AUTO;
        SSkeletonRig m_Rig;
        THumanBones m_aBones = {};
        std::array<Quaternion, HUMAN_BONE_COUNT> m_aReferenceRotations = {};
        Quaternion m_Basis;
        Vec3 m_HipsPosition = { 0.0f, 0.0f, 0.0f };
        float m_HipsHeight = 1.0f;
        bool m_IsValid = false;

        int GetBone(EHumanBone bone) const
        {
            return m_aBones[static_cast<size_t>(bone)];
        }
    };

    class CAvatars
    {
    public:
        static CAvatars& Get();
        static SRigSettings LoadSettings(const std::string& modelFile);
        static bool SaveSettings(const std::string& modelFile, const SRigSettings& settings);

        const SAvatar& GetAvatar(const std::string& modelFile, const SSkeletonRig& rig);
        const SAvatar& GetAvatar(const std::string& modelFile, const ModelSkeleton& skeleton);
        void Invalidate();

    private:
        const SAvatar& Build(const std::string& modelFile, const SSkeletonRig& rig);

        std::unordered_map<std::string, SAvatar> m_Avatars;
    };

    namespace humanoid
    {
        const char* GetBoneName(EHumanBone bone);
        EHumanBone FindBone(const std::string& name);
        bool IsRequired(EHumanBone bone);
        THumanBones MapBones(const SSkeletonRig& rig);
        SAvatar BuildAvatar(const SSkeletonRig& rig, const SRigSettings& settings);
        bool NeedsRetargeting(const SAvatar& source, const SAvatar& target);
        std::vector<Transform> Retarget(const SAvatar& source, const std::vector<Transform>& vSourcePose,
                                        const SAvatar& target, std::vector<bool>& vOutMapped);
    } // humanoid
} // quark

#endif // __ENGINE_HUMANOID_H__
