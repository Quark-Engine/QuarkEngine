#ifndef __ENGINE_SKELETON_POSE_H__
#define __ENGINE_SKELETON_POSE_H__

#include "QuarkCore/QuarkCore.hpp"

#include <string>
#include <vector>

namespace quark
{
    struct SSkeletonRig
    {
        std::vector<std::string> m_vBones;
        std::vector<int> m_vParents;
        std::vector<Transform> m_vBindPose;
    };

    namespace skeleton_pose
    {
        SSkeletonRig MakeRig(const ModelSkeleton& skeleton);
        int FindBone(const std::vector<std::string>& vBones, const std::string& name);

        Quaternion BasisRotation(const Vec3& right, const Vec3& up, const Vec3& forward);
        Quaternion GetRotation(const Mat4& matrix);
        Vec3 TransformPoint(const Mat4& matrix, const Vec3& point);
        Quaternion RotationBetween(const Vec3& from, const Vec3& to);
        Quaternion LerpRotation(const Quaternion& from, const Quaternion& to, float weight);

        Transform Combine(const Transform& parent, const Transform& local);
        Transform ToLocal(const Transform& parent, const Transform& global);
        Transform GetGlobal(const std::vector<int>& vParents, const Transform* pLocals, int bone);
        std::vector<Transform> GetGlobals(const std::vector<int>& vParents, const std::vector<Transform>& vLocals);
        void SetGlobal(const std::vector<int>& vParents, int bone, const Transform& global,
                       std::vector<Transform>& vLocals, std::vector<Transform>& vGlobals);
        void SetGlobalRotation(const std::vector<int>& vParents, int bone, const Quaternion& rotation,
                               std::vector<Transform>& vLocals, std::vector<Transform>& vGlobals);
    } // skeleton_pose
} // quark

#endif // __ENGINE_SKELETON_POSE_H__
