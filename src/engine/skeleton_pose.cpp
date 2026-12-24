#include "engine/skeleton_pose.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

namespace quark::skeleton_pose
{
    namespace
    {
        constexpr float MIN_LENGTH = 1e-6f;

        float SafeInverse(float value)
        {
            return std::fabs(value) > MIN_LENGTH ? 1.0f / value : 0.0f;
        }

        void RefreshGlobals(const std::vector<int>& vParents, int firstBone, const std::vector<Transform>& vLocals,
                            std::vector<Transform>& vGlobals)
        {
            for (size_t bone = static_cast<size_t>(firstBone); bone < vLocals.size(); ++bone)
            {
                const int parent = vParents[bone];
                vGlobals[bone] =
                    parent >= 0 ? Combine(vGlobals[static_cast<size_t>(parent)], vLocals[bone]) : vLocals[bone];
            }
        }
    } // anonymous

    SSkeletonRig MakeRig(const ModelSkeleton& skeleton)
    {
        SSkeletonRig rig;
        rig.m_vBones.reserve(skeleton.boneCount);
        rig.m_vParents.reserve(skeleton.boneCount);
        for (unsigned int bone = 0; bone < skeleton.boneCount; ++bone)
        {
            rig.m_vBones.emplace_back(skeleton.bones[bone].name);
            rig.m_vParents.push_back(skeleton.bones[bone].parent);
        }
        if (skeleton.bindPose)
        {
            rig.m_vBindPose.assign(skeleton.bindPose, skeleton.bindPose + skeleton.boneCount);
        }
        return rig;
    }

    int FindBone(const std::vector<std::string>& vBones, const std::string& name)
    {
        const auto it = std::find(vBones.begin(), vBones.end(), name);
        return it != vBones.end() ? static_cast<int>(it - vBones.begin()) : -1;
    }

    Quaternion BasisRotation(const Vec3& right, const Vec3& up, const Vec3& forward)
    {
        const float trace = right.x + up.y + forward.z;
        Quaternion result;
        if (trace > 0.0f)
        {
            const float scale = std::sqrt(trace + 1.0f) * 2.0f;
            result = { (up.z - forward.y) / scale, (forward.x - right.z) / scale, (right.y - up.x) / scale,
                       0.25f * scale };
        }
        else if (right.x > up.y && right.x > forward.z)
        {
            const float scale = std::sqrt(1.0f + right.x - up.y - forward.z) * 2.0f;
            result = { 0.25f * scale, (up.x + right.y) / scale, (forward.x + right.z) / scale,
                       (up.z - forward.y) / scale };
        }
        else if (up.y > forward.z)
        {
            const float scale = std::sqrt(1.0f + up.y - right.x - forward.z) * 2.0f;
            result = { (up.x + right.y) / scale, 0.25f * scale, (forward.y + up.z) / scale,
                       (forward.x - right.z) / scale };
        }
        else
        {
            const float scale = std::sqrt(1.0f + forward.z - right.x - up.y) * 2.0f;
            result = { (forward.x + right.z) / scale, (forward.y + up.z) / scale, 0.25f * scale,
                       (right.y - up.x) / scale };
        }
        return QuaternionNormalize(result);
    }

    Quaternion GetRotation(const Mat4& matrix)
    {
        const auto fnAxis = [&matrix](int column)
        {
            const Vec3 axis{ matrix.m[column * 4], matrix.m[column * 4 + 1], matrix.m[column * 4 + 2] };
            return axis * (1.0f / std::max(std::sqrt(axis.dot(axis)), MIN_LENGTH));
        };
        return BasisRotation(fnAxis(0), fnAxis(1), fnAxis(2));
    }

    Vec3 TransformPoint(const Mat4& matrix, const Vec3& point)
    {
        const Vec4 result = matrix * Vec4{ point.x, point.y, point.z, 1.0f };
        return { result.x, result.y, result.z };
    }

    Quaternion RotationBetween(const Vec3& from, const Vec3& to)
    {
        const float lengths = std::sqrt(from.dot(from) * to.dot(to));
        if (lengths < MIN_LENGTH)
        {
            return Quaternion{ 0.0f, 0.0f, 0.0f, 1.0f };
        }
        const float cosine = from.dot(to) / lengths;
        if (cosine < -0.99999f)
        {
            const Vec3 helper =
                std::fabs(from.x) < std::fabs(from.y) ? Vec3{ 1.0f, 0.0f, 0.0f } : Vec3{ 0.0f, 1.0f, 0.0f };
            const Vec3 axis = from.cross(helper);
            const float length = std::sqrt(axis.dot(axis));
            return Quaternion{ axis.x / length, axis.y / length, axis.z / length, 0.0f };
        }
        const Vec3 axis = from.cross(to) * (1.0f / lengths);
        return QuaternionNormalize(Quaternion{ axis.x, axis.y, axis.z, 1.0f + cosine });
    }

    Quaternion LerpRotation(const Quaternion& from, const Quaternion& to, float weight)
    {
        return QuaternionNormalize(QuaternionSlerp(from, to, std::clamp(weight, 0.0f, 1.0f)));
    }

    Transform Combine(const Transform& parent, const Transform& local)
    {
        Transform result;
        const Vec3 scaled{ local.translation.x * parent.scale.x, local.translation.y * parent.scale.y,
                           local.translation.z * parent.scale.z };
        result.translation = parent.translation + scaled.rotatedByQuaternion(parent.rotation);
        result.rotation = QuaternionNormalize(QuaternionMultiply(parent.rotation, local.rotation));
        result.scale =
            Vec3{ parent.scale.x * local.scale.x, parent.scale.y * local.scale.y, parent.scale.z * local.scale.z };
        return result;
    }

    Transform ToLocal(const Transform& parent, const Transform& global)
    {
        const Quaternion inverse = QuaternionInvert(parent.rotation);
        const Vec3 offset = (global.translation - parent.translation).rotatedByQuaternion(inverse);
        const Vec3 inverseScale{ SafeInverse(parent.scale.x), SafeInverse(parent.scale.y),
                                 SafeInverse(parent.scale.z) };
        Transform result;
        result.translation = Vec3{ offset.x * inverseScale.x, offset.y * inverseScale.y, offset.z * inverseScale.z };
        result.rotation = QuaternionNormalize(QuaternionMultiply(inverse, global.rotation));
        result.scale =
            Vec3{ global.scale.x * inverseScale.x, global.scale.y * inverseScale.y, global.scale.z * inverseScale.z };
        return result;
    }

    Transform GetGlobal(const std::vector<int>& vParents, const Transform* pLocals, int bone)
    {
        Transform result = pLocals[bone];
        for (int parent = vParents[static_cast<size_t>(bone)]; parent >= 0;
             parent = vParents[static_cast<size_t>(parent)])
        {
            result = Combine(pLocals[parent], result);
        }
        return result;
    }

    std::vector<Transform> GetGlobals(const std::vector<int>& vParents, const std::vector<Transform>& vLocals)
    {
        std::vector<Transform> vGlobals(vLocals.size());
        RefreshGlobals(vParents, 0, vLocals, vGlobals);
        return vGlobals;
    }

    void SetGlobal(const std::vector<int>& vParents, int bone, const Transform& global, std::vector<Transform>& vLocals,
                   std::vector<Transform>& vGlobals)
    {
        const size_t index = static_cast<size_t>(bone);
        const int parent = vParents[index];
        const Vec3 scale = vLocals[index].scale;
        vLocals[index] = parent >= 0 ? ToLocal(vGlobals[static_cast<size_t>(parent)], global) : global;
        vLocals[index].scale = scale;
        RefreshGlobals(vParents, bone, vLocals, vGlobals);
    }

    void SetGlobalRotation(const std::vector<int>& vParents, int bone, const Quaternion& rotation,
                           std::vector<Transform>& vLocals, std::vector<Transform>& vGlobals)
    {
        const size_t index = static_cast<size_t>(bone);
        const int parent = vParents[index];
        vLocals[index].rotation = parent >= 0
            ? QuaternionNormalize(
                  QuaternionMultiply(QuaternionInvert(vGlobals[static_cast<size_t>(parent)].rotation), rotation))
            : rotation;
        RefreshGlobals(vParents, bone, vLocals, vGlobals);
    }
} // quark::skeleton_pose
