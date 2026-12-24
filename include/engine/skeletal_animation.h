#ifndef __ENGINE_SKELETAL_ANIMATION_H__
#define __ENGINE_SKELETAL_ANIMATION_H__

#include "engine/animator.h"
#include "engine/root_motion.h"
#include "engine/skeleton_pose.h"
#include "QuarkCore/QuarkCore.hpp"

#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

class CMeshComponent;
class CScene;

namespace quark
{
    struct SSkeletonClip
    {
        std::string m_Name;
        float m_Duration = 0.0f;
        float m_FrameRate = 60.0f;
        std::vector<Transform> m_vPoses;
        int m_MotionBone = -1;
    };

    struct SSkeletonModel
    {
        SSkeletonRig m_Rig;
        std::vector<SSkeletonClip> m_vClips;
    };

    class CSkeletonClips
    {
    public:
        static CSkeletonClips& Get();
        static SSkeletonModel Load(const std::string& filePath);

        const SSkeletonModel& GetModel(const std::string& modelPath);
        const SSkeletonClip* Find(const std::string& modelPath, const std::string& animation);
        void SetModel(const std::string& modelPath, SSkeletonModel model);
        bool IsLoaded(const std::string& modelPath) const;
        void Invalidate();

    private:
        std::unordered_map<std::string, SSkeletonModel> m_Models;
    };

    namespace skeletal_animation
    {
        bool IsSkinned(const Model& model);
        bool IsSkeletonClip(const SAnimationClip& clip);
        int FindBone(const ModelSkeleton& skeleton, const std::string& name);
        int FindTarget(const CScene& scene, int entityIndex);

        std::string GetModelFile(const CMeshComponent& mesh);
        Transform SampleBone(const SSkeletonClip& clip, size_t boneCount, int bone, float time);
        std::vector<Transform> EvaluatePose(const ModelSkeleton& skeleton,
                                            const std::vector<SAnimatorSkeletonLayer>& vLayers,
                                            const std::string& modelFile = "", SRootMotion* pOutRootMotion = nullptr);
        bool Evaluate(CMeshComponent& mesh, const std::vector<SAnimatorSkeletonLayer>& vLayers,
                      SRootMotion* pOutRootMotion = nullptr);
        void UploadPose(CMeshComponent& mesh);
        void ApplyClip(CMeshComponent& mesh, const SAnimationClip& clip, float time);
        void ResetPose(CMeshComponent& mesh);
        bool GetBoneWorld(const CScene& scene, int entityIndex, const std::string& bone, Mat4& outWorld);
    } // skeletal_animation
} // quark

#endif // __ENGINE_SKELETAL_ANIMATION_H__
