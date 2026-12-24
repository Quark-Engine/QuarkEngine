#include "engine/humanoid.h"

#include "engine/asset_paths.h"
#include "engine/skeleton_pose.h"
#include "nlohmann/json.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace quark
{
    namespace
    {
        constexpr std::array<const char*, HUMAN_BONE_COUNT> A_BONE_NAMES = {
            "Hips",
            "Spine",
            "Chest",
            "UpperChest",
            "Neck",
            "Head",
            "LeftShoulder",
            "LeftUpperArm",
            "LeftLowerArm",
            "LeftHand",
            "RightShoulder",
            "RightUpperArm",
            "RightLowerArm",
            "RightHand",
            "LeftUpperLeg",
            "LeftLowerLeg",
            "LeftFoot",
            "LeftToes",
            "RightUpperLeg",
            "RightLowerLeg",
            "RightFoot",
            "RightToes",
            "LeftThumbProximal",
            "LeftThumbIntermediate",
            "LeftThumbDistal",
            "LeftIndexProximal",
            "LeftIndexIntermediate",
            "LeftIndexDistal",
            "LeftMiddleProximal",
            "LeftMiddleIntermediate",
            "LeftMiddleDistal",
            "LeftRingProximal",
            "LeftRingIntermediate",
            "LeftRingDistal",
            "LeftLittleProximal",
            "LeftLittleIntermediate",
            "LeftLittleDistal",
            "RightThumbProximal",
            "RightThumbIntermediate",
            "RightThumbDistal",
            "RightIndexProximal",
            "RightIndexIntermediate",
            "RightIndexDistal",
            "RightMiddleProximal",
            "RightMiddleIntermediate",
            "RightMiddleDistal",
            "RightRingProximal",
            "RightRingIntermediate",
            "RightRingDistal",
            "RightLittleProximal",
            "RightLittleIntermediate",
            "RightLittleDistal",
            "LeftEye",
            "RightEye",
        };
        constexpr std::array<const char*, 3> A_RIG_TYPES = { "auto", "generic", "humanoid" };
        constexpr std::array<std::string_view, 5> A_FINGERS = { "thumb", "index", "middle", "ring", "little" };
        constexpr int FINGER_BONES = 3;

        enum class ESide
        {
            NONE,
            LEFT,
            RIGHT
        };

        struct SBoneName
        {
            ESide m_Side = ESide::NONE;
            std::string m_Text;
            bool m_IsHelper = false;
        };

        std::vector<std::string> SplitName(const std::string& name)
        {
            const size_t prefix = name.find_last_of(":|");
            const std::string text = prefix == std::string::npos ? name : name.substr(prefix + 1);
            std::vector<std::string> vTokens(1);
            for (size_t i = 0; i < text.size(); ++i)
            {
                const unsigned char character = static_cast<unsigned char>(text[i]);
                if (!std::isalnum(character))
                {
                    vTokens.emplace_back();
                    continue;
                }
                const unsigned char previous = i > 0 ? static_cast<unsigned char>(text[i - 1]) : ' ';
                const bool startsWord = std::isupper(character) && (std::islower(previous) || std::isdigit(previous));
                const bool changesKind = (std::isdigit(character) != 0) != (std::isdigit(previous) != 0);
                const bool nextIsLower =
                    i + 1 < text.size() && std::islower(static_cast<unsigned char>(text[i + 1])) != 0;
                const bool endsAcronym = std::isupper(character) && std::isupper(previous) && nextIsLower;
                if (startsWord || endsAcronym || (std::isalnum(previous) && changesKind))
                {
                    vTokens.emplace_back();
                }
                vTokens.back() += static_cast<char>(std::tolower(character));
            }
            std::erase_if(vTokens,
                          [](const std::string& token)
                          {
                              return token.empty();
                          });
            return vTokens;
        }

        bool IsAnyOf(std::string_view text, std::initializer_list<std::string_view> values)
        {
            return std::find(values.begin(), values.end(), text) != values.end();
        }

        void TakeSide(std::string& token, SBoneName& name)
        {
            if (name.m_Side != ESide::NONE)
            {
                return;
            }
            if (token == "l" || token.starts_with("left"))
            {
                name.m_Side = ESide::LEFT;
                token.erase(0, token == "l" ? 1 : 4);
            }
            else if (token == "r" || token.starts_with("right"))
            {
                name.m_Side = ESide::RIGHT;
                token.erase(0, token == "r" ? 1 : 5);
            }
        }

        SBoneName ParseName(const std::string& bone)
        {
            SBoneName name;
            for (std::string& token : SplitName(bone))
            {
                TakeSide(token, name);
                if (token.empty() || std::isdigit(static_cast<unsigned char>(token.front())) ||
                    IsAnyOf(token,
                            { "mixamorig", "bip", "biped", "valve", "def", "org", "jnt", "joint", "bone", "f", "j", "c",
                              "b" }))
                {
                    continue;
                }
                name.m_IsHelper = name.m_IsHelper ||
                    IsAnyOf(token,
                            { "twist", "roll", "ik", "fk", "pole", "target", "ctrl", "control", "nub", "helper", "end",
                              "metacarpal", "mch", "tweak", "palm", "geo", "mesh", "body" });
                name.m_Text += token;
            }
            return name;
        }

        bool IsDescendant(const SSkeletonRig& rig, int bone, int ancestor)
        {
            for (int current = bone; current >= 0; current = rig.m_vParents[static_cast<size_t>(current)])
            {
                if (current == ancestor)
                {
                    return true;
                }
            }
            return false;
        }

        class CBoneMapper
        {
        public:
            explicit CBoneMapper(const SSkeletonRig& rig) : m_Rig(rig)
            {
                m_aBones.fill(-1);
                for (const std::string& bone : rig.m_vBones)
                {
                    m_vNames.push_back(ParseName(bone));
                }
            }

            THumanBones Map()
            {
                Assign(EHumanBone::HIPS, ESide::NONE, -1, { "hips", "hip", "pelvis" });
                const int hips = Bone(EHumanBone::HIPS);
                Assign(EHumanBone::NECK, ESide::NONE, hips, { "neck" });
                Assign(EHumanBone::HEAD, ESide::NONE, hips, { "head" });
                MapSpine();
                for (const ESide side : { ESide::LEFT, ESide::RIGHT })
                {
                    Assign(side == ESide::LEFT ? EHumanBone::LEFT_EYE : EHumanBone::RIGHT_EYE, side,
                           Bone(EHumanBone::HEAD), { "eye", "eyeball" });
                    MapArm(side);
                    MapLeg(side);
                }
                return m_aBones;
            }

        private:
            int Bone(EHumanBone bone) const
            {
                return m_aBones[static_cast<size_t>(bone)];
            }

            static EHumanBone Sided(EHumanBone left, ESide side, int offset)
            {
                return static_cast<EHumanBone>(static_cast<int>(left) + (side == ESide::RIGHT ? offset : 0));
            }

            bool Assign(EHumanBone human, ESide side, int ancestor, std::initializer_list<std::string_view> texts)
            {
                for (const std::string_view text : texts)
                {
                    for (size_t i = 0; i < m_vNames.size(); ++i)
                    {
                        const int bone = static_cast<int>(i);
                        const SBoneName& name = m_vNames[i];
                        if (name.m_IsHelper || name.m_Side != side || name.m_Text != text || bone == ancestor ||
                            (ancestor >= 0 && !IsDescendant(m_Rig, bone, ancestor)) ||
                            std::find(m_aBones.begin(), m_aBones.end(), bone) != m_aBones.end())
                        {
                            continue;
                        }
                        m_aBones[static_cast<size_t>(human)] = bone;
                        return true;
                    }
                }
                return false;
            }

            void MapSpine()
            {
                const int hips = Bone(EHumanBone::HIPS);
                const int top = Bone(EHumanBone::NECK) >= 0 ? Bone(EHumanBone::NECK) : Bone(EHumanBone::HEAD);
                if (hips < 0 || top < 0)
                {
                    return;
                }
                std::vector<int> vChain;
                for (int bone = m_Rig.m_vParents[static_cast<size_t>(top)]; bone >= 0 && bone != hips;
                     bone = m_Rig.m_vParents[static_cast<size_t>(bone)])
                {
                    if (!m_vNames[static_cast<size_t>(bone)].m_IsHelper)
                    {
                        vChain.insert(vChain.begin(), bone);
                    }
                }
                if (vChain.empty())
                {
                    return;
                }
                m_aBones[static_cast<size_t>(EHumanBone::SPINE)] = vChain.front();
                if (vChain.size() > 1)
                {
                    m_aBones[static_cast<size_t>(EHumanBone::CHEST)] = vChain[1];
                }
                if (vChain.size() > 2)
                {
                    m_aBones[static_cast<size_t>(EHumanBone::UPPER_CHEST)] = vChain.back();
                }
            }

            void MapArm(ESide side)
            {
                constexpr int OFFSET = 4;
                constexpr int FINGER_OFFSET = 15;
                const EHumanBone shoulder = Sided(EHumanBone::LEFT_SHOULDER, side, OFFSET);
                const EHumanBone upper = Sided(EHumanBone::LEFT_UPPER_ARM, side, OFFSET);
                const EHumanBone lower = Sided(EHumanBone::LEFT_LOWER_ARM, side, OFFSET);
                const EHumanBone hand = Sided(EHumanBone::LEFT_HAND, side, OFFSET);
                Assign(shoulder, side, -1, { "shoulder", "clavicle", "collar", "collarbone" });
                if (!Assign(upper, side, Bone(shoulder), { "upperarm", "uparm", "armupper", "arm", "bicep" }))
                {
                    m_aBones[static_cast<size_t>(upper)] = Bone(shoulder);
                    m_aBones[static_cast<size_t>(shoulder)] = -1;
                }
                if (Bone(upper) < 0)
                {
                    return;
                }
                Assign(lower, side, Bone(upper), { "forearm", "lowerarm", "lowarm", "armlower", "elbow" });
                Assign(hand, side, Bone(upper), { "hand", "wrist" });
                const EHumanBone firstFinger = Sided(EHumanBone::LEFT_THUMB_PROXIMAL, side, FINGER_OFFSET);
                for (size_t finger = 0; finger < A_FINGERS.size() && Bone(hand) >= 0; ++finger)
                {
                    MapFinger(side, A_FINGERS[finger],
                              static_cast<int>(firstFinger) + static_cast<int>(finger) * FINGER_BONES);
                }
            }

            void MapFinger(ESide side, std::string_view finger, int firstBone)
            {
                int mapped = 0;
                const int hand = Bone(side == ESide::LEFT ? EHumanBone::LEFT_HAND : EHumanBone::RIGHT_HAND);
                for (size_t i = 0; i < m_vNames.size() && mapped < FINGER_BONES; ++i)
                {
                    const SBoneName& name = m_vNames[i];
                    const bool matches = name.m_Text.find(finger) != std::string::npos ||
                        (finger == "little" && name.m_Text.find("pinky") != std::string::npos);
                    if (matches && !name.m_IsHelper && name.m_Side == side &&
                        IsDescendant(m_Rig, static_cast<int>(i), hand))
                    {
                        m_aBones[static_cast<size_t>(firstBone + mapped)] = static_cast<int>(i);
                        ++mapped;
                    }
                }
            }

            void MapLeg(ESide side)
            {
                constexpr int OFFSET = 4;
                const EHumanBone upper = Sided(EHumanBone::LEFT_UPPER_LEG, side, OFFSET);
                const EHumanBone lower = Sided(EHumanBone::LEFT_LOWER_LEG, side, OFFSET);
                const EHumanBone foot = Sided(EHumanBone::LEFT_FOOT, side, OFFSET);
                const EHumanBone toes = Sided(EHumanBone::LEFT_TOES, side, OFFSET);
                if (!Assign(upper, side, -1, { "upperleg", "upleg", "legupper", "thigh", "hip", "leg" }))
                {
                    return;
                }
                Assign(lower, side, Bone(upper), { "lowerleg", "lowleg", "leglower", "calf", "shin", "knee", "leg" });
                Assign(foot, side, Bone(upper), { "foot", "ankle" });
                if (Bone(foot) >= 0)
                {
                    Assign(toes, side, Bone(foot), { "toebase", "toes", "toe", "ball" });
                }
            }

            const SSkeletonRig& m_Rig;
            std::vector<SBoneName> m_vNames;
            THumanBones m_aBones = {};
        };

        float Length(const Vec3& vector)
        {
            return std::sqrt(vector.dot(vector));
        }

        Vec3 Normalized(const Vec3& vector)
        {
            const float length = Length(vector);
            return length > 1e-6f ? vector * (1.0f / length) : Vec3{ 0.0f, 0.0f, 0.0f };
        }

        Vec3 SnapToAxis(const Vec3& direction, float minCosine)
        {
            for (const Vec3& axis : { Vec3{ 1.0f, 0.0f, 0.0f }, Vec3{ 0.0f, 1.0f, 0.0f }, Vec3{ 0.0f, 0.0f, 1.0f } })
            {
                const float cosine = direction.dot(axis);
                if (std::fabs(cosine) >= minCosine)
                {
                    return axis * (cosine > 0.0f ? 1.0f : -1.0f);
                }
            }
            return direction;
        }

        class CReferencePose
        {
        public:
            explicit CReferencePose(SAvatar& avatar)
                : m_Avatar(avatar), m_vLocals(avatar.m_Rig.m_vBindPose),
                  m_vGlobals(skeleton_pose::GetGlobals(avatar.m_Rig.m_vParents, m_vLocals))
            {
            }

            void Build()
            {
                constexpr float MIN_UP_COSINE = 0.9f;
                constexpr float MIN_SIDE_COSINE = 0.96f;
                const Vec3 up =
                    SnapToAxis(Normalized(Position(EHumanBone::HEAD) - Position(EHumanBone::HIPS)), MIN_UP_COSINE);
                Vec3 left = Position(EHumanBone::LEFT_UPPER_LEG) - Position(EHumanBone::RIGHT_UPPER_LEG);
                left = SnapToAxis(Normalized(left - up * left.dot(up)), MIN_SIDE_COSINE);
                left = Normalized(left - up * left.dot(up));
                const Vec3 forward = left.cross(up);
                m_Avatar.m_Basis = skeleton_pose::BasisRotation(left, up, forward);
                m_Avatar.m_HipsPosition = Position(EHumanBone::HIPS);
                const float leftHeight = (m_Avatar.m_HipsPosition - Position(EHumanBone::LEFT_FOOT)).dot(up);
                const float rightHeight = (m_Avatar.m_HipsPosition - Position(EHumanBone::RIGHT_FOOT)).dot(up);
                m_Avatar.m_HipsHeight = std::max(std::max(leftHeight, rightHeight), 1e-4f);
                AlignArm(EHumanBone::LEFT_UPPER_ARM, EHumanBone::LEFT_MIDDLE_PROXIMAL, left);
                AlignArm(EHumanBone::RIGHT_UPPER_ARM, EHumanBone::RIGHT_MIDDLE_PROXIMAL, left * -1.0f);
                AlignLeg(EHumanBone::LEFT_UPPER_LEG, up * -1.0f);
                AlignLeg(EHumanBone::RIGHT_UPPER_LEG, up * -1.0f);
                for (size_t i = 0; i < HUMAN_BONE_COUNT; ++i)
                {
                    const int bone = m_Avatar.m_aBones[i];
                    m_Avatar.m_aReferenceRotations[i] =
                        bone >= 0 ? m_vGlobals[static_cast<size_t>(bone)].rotation : Quaternion{};
                }
            }

        private:
            Vec3 Position(EHumanBone bone) const
            {
                return m_vGlobals[static_cast<size_t>(m_Avatar.GetBone(bone))].translation;
            }

            static EHumanBone Next(EHumanBone bone, int offset)
            {
                return static_cast<EHumanBone>(static_cast<int>(bone) + offset);
            }

            void Align(EHumanBone bone, EHumanBone child, const Vec3& direction)
            {
                if (m_Avatar.GetBone(bone) < 0 || m_Avatar.GetBone(child) < 0)
                {
                    return;
                }
                const int index = m_Avatar.GetBone(bone);
                const Quaternion delta = skeleton_pose::RotationBetween(Position(child) - Position(bone), direction);
                skeleton_pose::SetGlobalRotation(
                    m_Avatar.m_Rig.m_vParents, index,
                    QuaternionMultiply(delta, m_vGlobals[static_cast<size_t>(index)].rotation), m_vLocals, m_vGlobals);
            }

            void AlignArm(EHumanBone upper, EHumanBone middleFinger, const Vec3& direction)
            {
                Align(upper, Next(upper, 1), direction);
                Align(Next(upper, 1), Next(upper, 2), direction);
                Align(Next(upper, 2), middleFinger, direction);
            }

            void AlignLeg(EHumanBone upper, const Vec3& direction)
            {
                const int foot = m_Avatar.GetBone(Next(upper, 2));
                const Quaternion rotation = m_vGlobals[static_cast<size_t>(foot)].rotation;
                Align(upper, Next(upper, 1), direction);
                Align(Next(upper, 1), Next(upper, 2), direction);
                skeleton_pose::SetGlobalRotation(m_Avatar.m_Rig.m_vParents, foot, rotation, m_vLocals, m_vGlobals);
            }

            SAvatar& m_Avatar;
            std::vector<Transform> m_vLocals;
            std::vector<Transform> m_vGlobals;
        };

        bool HasRequiredBones(const SAvatar& avatar)
        {
            for (size_t i = 0; i < HUMAN_BONE_COUNT; ++i)
            {
                const bool isMissing = avatar.m_aBones[i] < 0;
                if (isMissing && humanoid::IsRequired(static_cast<EHumanBone>(i)))
                {
                    return false;
                }
            }
            for (const EHumanBone upper : { EHumanBone::LEFT_UPPER_ARM, EHumanBone::RIGHT_UPPER_ARM,
                                            EHumanBone::LEFT_UPPER_LEG, EHumanBone::RIGHT_UPPER_LEG })
            {
                const int middle = avatar.m_aBones[static_cast<size_t>(upper) + 1];
                const int end = avatar.m_aBones[static_cast<size_t>(upper) + 2];
                if (!IsDescendant(avatar.m_Rig, middle, avatar.GetBone(upper)) ||
                    !IsDescendant(avatar.m_Rig, end, middle))
                {
                    return false;
                }
            }
            return avatar.m_Rig.m_vBindPose.size() == avatar.m_Rig.m_vBones.size();
        }

        bool HasSameBindPose(const SSkeletonRig& rig, const Transform* pBindPose)
        {
            return rig.m_vBindPose.empty() ||
                std::memcmp(rig.m_vBindPose.data(), pBindPose, rig.m_vBindPose.size() * sizeof(Transform)) == 0;
        }

        bool IsSameRig(const SSkeletonRig& left, const SSkeletonRig& right)
        {
            return left.m_vBones == right.m_vBones && left.m_vBindPose.size() == right.m_vBindPose.size() &&
                HasSameBindPose(left, right.m_vBindPose.data());
        }

        bool IsSameRig(const SSkeletonRig& rig, const ModelSkeleton& skeleton)
        {
            if (rig.m_vBones.size() != skeleton.boneCount || rig.m_vBindPose.empty() == (skeleton.bindPose != nullptr))
            {
                return false;
            }
            for (size_t i = 0; i < rig.m_vBones.size(); ++i)
            {
                if (rig.m_vBones[i] != skeleton.bones[i].name)
                {
                    return false;
                }
            }
            return HasSameBindPose(rig, skeleton.bindPose);
        }
    } // anonymous

    CAvatars& CAvatars::Get()
    {
        static CAvatars s_Instance;
        return s_Instance;
    }

    SRigSettings CAvatars::LoadSettings(const std::string& modelFile)
    {
        SRigSettings settings;
        std::ifstream file(modelFile + ".meta", std::ios::binary);
        const nlohmann::json json = file ? nlohmann::json::parse(file, nullptr, false) : nlohmann::json();
        const auto rig = json.is_object() ? json.find("rig") : json.end();
        if (!json.is_object() || rig == json.end() || !rig->is_object())
        {
            return settings;
        }
        const std::string type = rig->contains("type") && (*rig)["type"].is_string() ? (*rig)["type"] : "";
        for (size_t i = 0; i < A_RIG_TYPES.size(); ++i)
        {
            if (type == A_RIG_TYPES[i])
            {
                settings.m_Type = static_cast<ERigType>(i);
            }
        }
        if (const auto bones = rig->find("bones"); bones != rig->end() && bones->is_object())
        {
            for (const auto& [human, bone] : bones->items())
            {
                if (bone.is_string() && humanoid::FindBone(human) != EHumanBone::COUNT)
                {
                    settings.m_BoneNames[human] = bone.get<std::string>();
                }
            }
        }
        return settings;
    }

    bool CAvatars::SaveSettings(const std::string& modelFile, const SRigSettings& settings)
    {
        std::ofstream file(modelFile + ".meta", std::ios::binary | std::ios::trunc);
        if (!file)
        {
            return false;
        }
        const nlohmann::json json = { { "type", "ModelImporter" },
                                      { "version", 1 },
                                      { "rig",
                                        { { "type", A_RIG_TYPES[static_cast<size_t>(settings.m_Type)] },
                                          { "bones", settings.m_BoneNames } } } };
        file << json.dump(4);
        file.close();
        return static_cast<bool>(file);
    }

    const SAvatar& CAvatars::GetAvatar(const std::string& modelFile, const SSkeletonRig& rig)
    {
        const auto it = m_Avatars.find(modelFile);
        return it != m_Avatars.end() && IsSameRig(it->second.m_Rig, rig) ? it->second : Build(modelFile, rig);
    }

    const SAvatar& CAvatars::GetAvatar(const std::string& modelFile, const ModelSkeleton& skeleton)
    {
        const auto it = m_Avatars.find(modelFile);
        return it != m_Avatars.end() && IsSameRig(it->second.m_Rig, skeleton)
            ? it->second
            : Build(modelFile, skeleton_pose::MakeRig(skeleton));
    }

    const SAvatar& CAvatars::Build(const std::string& modelFile, const SSkeletonRig& rig)
    {
        const SRigSettings settings =
            modelFile.empty() ? SRigSettings() : LoadSettings(CAssetPaths::Get().Resolve(modelFile));
        SAvatar& avatar = m_Avatars[modelFile];
        avatar = humanoid::BuildAvatar(rig, settings);
        return avatar;
    }

    void CAvatars::Invalidate()
    {
        m_Avatars.clear();
    }

    namespace humanoid
    {
        const char* GetBoneName(EHumanBone bone)
        {
            return bone != EHumanBone::COUNT ? A_BONE_NAMES[static_cast<size_t>(bone)] : "";
        }

        EHumanBone FindBone(const std::string& name)
        {
            const auto it = std::find(A_BONE_NAMES.begin(), A_BONE_NAMES.end(), name);
            return static_cast<EHumanBone>(it - A_BONE_NAMES.begin());
        }

        bool IsRequired(EHumanBone bone)
        {
            switch (bone)
            {
                case EHumanBone::HIPS:
                case EHumanBone::SPINE:
                case EHumanBone::HEAD:
                case EHumanBone::LEFT_UPPER_ARM:
                case EHumanBone::LEFT_LOWER_ARM:
                case EHumanBone::LEFT_HAND:
                case EHumanBone::RIGHT_UPPER_ARM:
                case EHumanBone::RIGHT_LOWER_ARM:
                case EHumanBone::RIGHT_HAND:
                case EHumanBone::LEFT_UPPER_LEG:
                case EHumanBone::LEFT_LOWER_LEG:
                case EHumanBone::LEFT_FOOT:
                case EHumanBone::RIGHT_UPPER_LEG:
                case EHumanBone::RIGHT_LOWER_LEG:
                case EHumanBone::RIGHT_FOOT:
                    return true;
                default:
                    return false;
            }
        }

        THumanBones MapBones(const SSkeletonRig& rig)
        {
            return CBoneMapper(rig).Map();
        }

        SAvatar BuildAvatar(const SSkeletonRig& rig, const SRigSettings& settings)
        {
            SAvatar avatar;
            avatar.m_Type = settings.m_Type;
            avatar.m_Rig = rig;
            avatar.m_aBones.fill(-1);
            if (settings.m_Type == ERigType::GENERIC)
            {
                return avatar;
            }
            avatar.m_aBones = MapBones(rig);
            for (const auto& [human, bone] : settings.m_BoneNames)
            {
                const EHumanBone humanBone = FindBone(human);
                if (humanBone != EHumanBone::COUNT)
                {
                    avatar.m_aBones[static_cast<size_t>(humanBone)] = skeleton_pose::FindBone(rig.m_vBones, bone);
                }
            }
            avatar.m_IsValid = HasRequiredBones(avatar);
            if (avatar.m_IsValid)
            {
                CReferencePose(avatar).Build();
            }
            return avatar;
        }

        bool NeedsRetargeting(const SAvatar& source, const SAvatar& target)
        {
            if (!source.m_IsValid || !target.m_IsValid)
            {
                return false;
            }
            if (source.m_Type == ERigType::HUMANOID && target.m_Type == ERigType::HUMANOID)
            {
                return !IsSameRig(source.m_Rig, target.m_Rig);
            }
            int shared = 0;
            int sameNames = 0;
            for (size_t i = 0; i < HUMAN_BONE_COUNT; ++i)
            {
                const int sourceBone = source.m_aBones[i];
                const int targetBone = target.m_aBones[i];
                if (sourceBone < 0 || targetBone < 0)
                {
                    continue;
                }
                ++shared;
                sameNames += source.m_Rig.m_vBones[static_cast<size_t>(sourceBone)] ==
                        target.m_Rig.m_vBones[static_cast<size_t>(targetBone)]
                    ? 1
                    : 0;
            }
            return sameNames * 2 < shared;
        }

        std::vector<Transform> Retarget(const SAvatar& source, const std::vector<Transform>& vSourcePose,
                                        const SAvatar& target, std::vector<bool>& vOutMapped)
        {
            const std::vector<Transform> vSource = skeleton_pose::GetGlobals(source.m_Rig.m_vParents, vSourcePose);
            std::vector<Transform> vLocals = target.m_Rig.m_vBindPose;
            std::vector<Transform> vGlobals(vLocals.size());
            std::vector<int> vHumanBones(vLocals.size(), -1);
            for (size_t i = 0; i < HUMAN_BONE_COUNT; ++i)
            {
                if (source.m_aBones[i] >= 0 && target.m_aBones[i] >= 0)
                {
                    vHumanBones[static_cast<size_t>(target.m_aBones[i])] = static_cast<int>(i);
                }
            }
            const Quaternion toTarget = QuaternionMultiply(target.m_Basis, QuaternionInvert(source.m_Basis));
            const Quaternion toSource = QuaternionInvert(toTarget);
            vOutMapped.assign(vLocals.size(), false);
            for (size_t bone = 0; bone < vLocals.size(); ++bone)
            {
                const int parent = target.m_Rig.m_vParents[bone];
                const Transform parentGlobal = parent >= 0 ? vGlobals[static_cast<size_t>(parent)] : Transform{};
                if (vHumanBones[bone] >= 0)
                {
                    const size_t human = static_cast<size_t>(vHumanBones[bone]);
                    const Transform& animated = vSource[static_cast<size_t>(source.m_aBones[human])];
                    const Quaternion delta =
                        QuaternionMultiply(animated.rotation, QuaternionInvert(source.m_aReferenceRotations[human]));
                    const Quaternion rotation =
                        QuaternionMultiply(QuaternionMultiply(QuaternionMultiply(toTarget, delta), toSource),
                                           target.m_aReferenceRotations[human]);
                    vLocals[bone].rotation =
                        QuaternionNormalize(QuaternionMultiply(QuaternionInvert(parentGlobal.rotation), rotation));
                    if (static_cast<EHumanBone>(human) == EHumanBone::HIPS)
                    {
                        const Vec3 offset =
                            (animated.translation - source.m_HipsPosition).rotatedByQuaternion(toTarget) *
                            (target.m_HipsHeight / source.m_HipsHeight);
                        Transform global = vLocals[bone];
                        global.translation = target.m_HipsPosition + offset;
                        vLocals[bone].translation = skeleton_pose::ToLocal(parentGlobal, global).translation;
                    }
                    vOutMapped[bone] = true;
                }
                vGlobals[bone] = skeleton_pose::Combine(parentGlobal, vLocals[bone]);
            }
            return vLocals;
        }
    } // humanoid
} // quark
