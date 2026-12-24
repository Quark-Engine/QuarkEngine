#include "engine/skeletal_animation.h"

#include "component.h"
#include "engine/animation_clip.h"
#include "engine/asset_paths.h"
#include "engine/humanoid.h"
#include "engine/root_motion.h"
#include "engine/skeleton_pose.h"
#include "engine/transform.h"
#include "entity.h"
#include "scene.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

namespace quark
{
    namespace
    {
        struct SBoneSample
        {
            Transform m_Value;
            Transform m_Reference;
            bool m_HasValue = false;
        };

        Transform BlendTransforms(const Transform& from, const Transform& to, float weight)
        {
            Transform result;
            result.translation = from.translation + (to.translation - from.translation) * weight;
            result.rotation = QuaternionSlerp(from.rotation, to.rotation, weight);
            result.scale = from.scale + (to.scale - from.scale) * weight;
            return result;
        }

        float AddScale(float base, float value, float reference, float weight)
        {
            return std::fabs(reference) > 1e-6f ? base * (1.0f + (value / reference - 1.0f) * weight) : base;
        }

        Transform AddTransform(const Transform& base, const SBoneSample& sample, float weight)
        {
            const Quaternion delta =
                QuaternionMultiply(QuaternionInvert(sample.m_Reference.rotation), sample.m_Value.rotation);
            Transform result;
            result.translation =
                base.translation + (sample.m_Value.translation - sample.m_Reference.translation) * weight;
            result.rotation =
                QuaternionMultiply(base.rotation, QuaternionSlerp(Quaternion{ 0.0f, 0.0f, 0.0f, 1.0f }, delta, weight));
            result.scale.x = AddScale(base.scale.x, sample.m_Value.scale.x, sample.m_Reference.scale.x, weight);
            result.scale.y = AddScale(base.scale.y, sample.m_Value.scale.y, sample.m_Reference.scale.y, weight);
            result.scale.z = AddScale(base.scale.z, sample.m_Value.scale.z, sample.m_Reference.scale.z, weight);
            return result;
        }

        std::vector<int> MapBones(const ModelSkeleton& skeleton, const std::vector<std::string>& vBones)
        {
            const size_t boneCount = vBones.size();
            std::vector<int> vMap(skeleton.boneCount, -1);
            size_t next = 0;
            for (size_t bone = 0; bone < vMap.size(); ++bone)
            {
                for (size_t step = 0; step < boneCount; ++step)
                {
                    const size_t candidate = (next + step) % boneCount;
                    if (vBones[candidate] == skeleton.bones[bone].name)
                    {
                        vMap[bone] = static_cast<int>(candidate);
                        next = candidate + 1;
                        break;
                    }
                }
            }
            return vMap;
        }

        struct SPoseContext
        {
            const ModelSkeleton& m_Skeleton;
            const std::string& m_ModelFile;
            bool m_ExtractsRoot = false;
        };

        struct SLayerSample
        {
            std::vector<SBoneSample> m_vBones;
            SRootMotion m_RootMotion;
        };

        std::vector<Transform> SampleFrame(const SSkeletonClip& clip, size_t boneCount, float time)
        {
            std::vector<Transform> vPose(boneCount);
            for (size_t bone = 0; bone < boneCount; ++bone)
            {
                vPose[bone] = skeletal_animation::SampleBone(clip, boneCount, static_cast<int>(bone), time);
            }
            return vPose;
        }

        std::vector<SBoneSample> SampleByName(const ModelSkeleton& skeleton, const SSkeletonModel& model,
                                              const SSkeletonClip& clip, float time)
        {
            const std::vector<int> vMap = MapBones(skeleton, model.m_Rig.m_vBones);
            std::vector<SBoneSample> vSamples(skeleton.boneCount);
            for (size_t bone = 0; bone < vMap.size(); ++bone)
            {
                if (vMap[bone] >= 0)
                {
                    vSamples[bone].m_Value =
                        skeletal_animation::SampleBone(clip, model.m_Rig.m_vBones.size(), vMap[bone], time);
                    vSamples[bone].m_Reference = clip.m_vPoses[static_cast<size_t>(vMap[bone])];
                    vSamples[bone].m_HasValue = true;
                }
            }
            return vSamples;
        }

        std::vector<SBoneSample> SampleHumanoid(const SAvatar& source, const SAvatar& target, const SSkeletonClip& clip,
                                                float time, bool isAdditive)
        {
            const size_t boneCount = source.m_Rig.m_vBones.size();
            std::vector<bool> vMapped;
            const std::vector<Transform> vPose =
                humanoid::Retarget(source, SampleFrame(clip, boneCount, time), target, vMapped);
            const std::vector<Transform> vReference =
                isAdditive ? humanoid::Retarget(source, SampleFrame(clip, boneCount, 0.0f), target, vMapped) : vPose;
            std::vector<SBoneSample> vSamples(vPose.size());
            for (size_t bone = 0; bone < vSamples.size(); ++bone)
            {
                vSamples[bone] = { vPose[bone], vReference[bone], vMapped[bone] };
            }
            return vSamples;
        }

        void RemoveRootMotion(const ModelSkeleton& skeleton, const Transform& motion, int motionBone,
                              std::vector<SBoneSample>& vSamples)
        {
            const auto fnLocal = [&](int bone)
            {
                const SBoneSample& sample = vSamples[static_cast<size_t>(bone)];
                return sample.m_HasValue ? sample.m_Value : skeleton.bindPose[bone];
            };
            Transform parentGlobal;
            for (int parent = skeleton.bones[motionBone].parent; parent >= 0; parent = skeleton.bones[parent].parent)
            {
                parentGlobal = skeleton_pose::Combine(fnLocal(parent), parentGlobal);
            }
            const Transform global =
                skeleton_pose::ToLocal(motion, skeleton_pose::Combine(parentGlobal, fnLocal(motionBone)));
            SBoneSample& sample = vSamples[static_cast<size_t>(motionBone)];
            const Vec3 scale = fnLocal(motionBone).scale;
            sample.m_Value = skeleton_pose::ToLocal(parentGlobal, global);
            sample.m_Value.scale = scale;
            sample.m_HasValue = true;
        }

        bool SampleClip(const SPoseContext& context, const SAnimatorSkeletonSample& sample, bool isAdditive,
                        SLayerSample& outSample)
        {
            const SAnimationClip* pClip = sample.m_pClip;
            const SSkeletonClip* pSkeletonClip =
                pClip ? CSkeletonClips::Get().Find(pClip->m_ModelPath, pClip->m_ModelAnimation) : nullptr;
            if (!pSkeletonClip || pSkeletonClip->m_vPoses.empty())
            {
                return false;
            }
            const SSkeletonModel& model = CSkeletonClips::Get().GetModel(pClip->m_ModelPath);
            const SAvatar& source = CAvatars::Get().GetAvatar(pClip->m_ModelPath, model.m_Rig);
            const SAvatar& target = CAvatars::Get().GetAvatar(context.m_ModelFile, context.m_Skeleton);
            const bool isRetargeted = humanoid::NeedsRetargeting(source, target);
            outSample.m_vBones = isRetargeted
                ? SampleHumanoid(source, target, *pSkeletonClip, sample.m_Time, isAdditive)
                : SampleByName(context.m_Skeleton, model, *pSkeletonClip, sample.m_Time);
            if (!context.m_ExtractsRoot)
            {
                return true;
            }
            const SRootMotionSource root{ *pClip, *pSkeletonClip, model.m_Rig, source,
                                          isRetargeted ? &target : nullptr };
            const int sourceBone = root_motion::GetMotionBone(root);
            const int motionBone = isRetargeted
                ? target.GetBone(EHumanBone::HIPS)
                : skeletal_animation::FindBone(context.m_Skeleton,
                                               model.m_Rig.m_vBones[static_cast<size_t>(sourceBone)]);
            if (motionBone >= 0)
            {
                RemoveRootMotion(context.m_Skeleton, root_motion::Evaluate(root, sample.m_Time), motionBone,
                                 outSample.m_vBones);
                outSample.m_RootMotion = root_motion::GetDelta(root, sample.m_PreviousRootTime, sample.m_RootTime);
            }
            return true;
        }

        void BlendSamples(const ModelSkeleton& skeleton, std::vector<SBoneSample>& vSamples,
                          const std::vector<SBoneSample>& vNext, float weight)
        {
            for (size_t bone = 0; bone < vSamples.size(); ++bone)
            {
                SBoneSample& sample = vSamples[bone];
                const SBoneSample& next = vNext[bone];
                if (!sample.m_HasValue && !next.m_HasValue)
                {
                    continue;
                }
                const Transform& bind = skeleton.bindPose[bone];
                sample.m_Value = BlendTransforms(sample.m_HasValue ? sample.m_Value : bind,
                                                 next.m_HasValue ? next.m_Value : bind, weight);
                sample.m_Reference = BlendTransforms(sample.m_HasValue ? sample.m_Reference : bind,
                                                     next.m_HasValue ? next.m_Reference : bind, weight);
                sample.m_HasValue = true;
            }
        }

        bool SampleClips(const SPoseContext& context, const std::vector<SAnimatorSkeletonSample>& vSources,
                         bool isAdditive, SLayerSample& outSample)
        {
            float totalWeight = 0.0f;
            for (const SAnimatorSkeletonSample& source : vSources)
            {
                SLayerSample sample;
                if (source.m_Weight <= 0.0f || !SampleClip(context, source, isAdditive, sample))
                {
                    continue;
                }
                totalWeight += source.m_Weight;
                if (totalWeight <= source.m_Weight)
                {
                    outSample = std::move(sample);
                    continue;
                }
                const float weight = source.m_Weight / totalWeight;
                BlendSamples(context.m_Skeleton, outSample.m_vBones, sample.m_vBones, weight);
                outSample.m_RootMotion = root_motion::Blend(outSample.m_RootMotion, sample.m_RootMotion, weight);
            }
            return totalWeight > 0.0f;
        }

        std::vector<bool> BuildMask(const ModelSkeleton& skeleton, const std::vector<std::string>& vMaskBones)
        {
            std::vector<bool> vMask(skeleton.boneCount, vMaskBones.empty());
            if (vMaskBones.empty())
            {
                return vMask;
            }
            for (size_t bone = 0; bone < vMask.size(); ++bone)
            {
                const int parent = skeleton.bones[bone].parent;
                vMask[bone] = (parent >= 0 && vMask[static_cast<size_t>(parent)]) ||
                    std::find(vMaskBones.begin(), vMaskBones.end(), skeleton.bones[bone].name) != vMaskBones.end();
            }
            return vMask;
        }

        SRootMotion ApplyLayer(const SPoseContext& context, const SAnimatorSkeletonLayer& layer,
                               std::vector<Transform>& vPose)
        {
            SLayerSample sample;
            SLayerSample next;
            const bool hasCurrent = SampleClips(context, layer.m_vSamples, layer.m_Additive, sample);
            const bool hasNext =
                layer.m_Blend > 0.0f && SampleClips(context, layer.m_vNextSamples, layer.m_Additive, next);
            float weight = layer.m_Weight;
            if (hasCurrent && hasNext)
            {
                BlendSamples(context.m_Skeleton, sample.m_vBones, next.m_vBones, layer.m_Blend);
                sample.m_RootMotion = root_motion::Blend(sample.m_RootMotion, next.m_RootMotion, layer.m_Blend);
            }
            else if (hasNext)
            {
                sample = std::move(next);
                weight *= layer.m_Blend;
            }
            else if (hasCurrent)
            {
                weight *= 1.0f - layer.m_Blend;
            }
            else
            {
                return {};
            }
            const std::vector<bool> vMask = BuildMask(context.m_Skeleton, layer.m_vMaskBones);
            for (size_t bone = 0; bone < vPose.size(); ++bone)
            {
                const SBoneSample& boneSample = sample.m_vBones[bone];
                if (vMask[bone] && boneSample.m_HasValue)
                {
                    vPose[bone] = layer.m_Additive ? AddTransform(vPose[bone], boneSample, weight)
                                                   : BlendTransforms(vPose[bone], boneSample.m_Value, weight);
                }
            }
            return root_motion::Blend({}, sample.m_RootMotion, weight);
        }

        bool HasSkinnedMesh(const CScene& scene, int entityIndex)
        {
            const CMeshComponent* pMesh = scene.m_vEntities[static_cast<size_t>(entityIndex)].Get<CMeshComponent>();
            return pMesh && skeletal_animation::IsSkinned(pMesh->m_Model);
        }

        bool SamePose(const std::vector<Transform>& vLeft, const std::vector<Transform>& vRight)
        {
            return vLeft.size() == vRight.size() &&
                std::memcmp(vLeft.data(), vRight.data(), vLeft.size() * sizeof(Transform)) == 0;
        }
    } // anonymous

    CSkeletonClips& CSkeletonClips::Get()
    {
        static CSkeletonClips s_Instance;
        return s_Instance;
    }

    SSkeletonModel CSkeletonClips::Load(const std::string& filePath)
    {
        int count = 0;
        ModelSkeleton skeleton{};
        ModelAnimation* pAnimations = LoadModelAnimations(filePath.c_str(), &count, &skeleton);
        SSkeletonModel model;
        model.m_Rig = skeleton_pose::MakeRig(skeleton);
        UnloadModelSkeleton(skeleton);
        std::vector<SSkeletonClip>& vClips = model.m_vClips;
        for (int i = 0; i < count; ++i)
        {
            const ModelAnimation& animation = pAnimations[i];
            if (animation.keyframeCount <= 0 || animation.boneCount != model.m_Rig.m_vBones.size())
            {
                continue;
            }
            SSkeletonClip clip;
            const std::string base = animation.name[0] != '\0' ? animation.name : "Animation " + std::to_string(i + 1);
            clip.m_Name = base;
            for (int suffix = 2; std::any_of(vClips.begin(), vClips.end(),
                                             [&clip](const SSkeletonClip& other)
                                             {
                                                 return other.m_Name == clip.m_Name;
                                             });
                 ++suffix)
            {
                clip.m_Name = base + " " + std::to_string(suffix);
            }
            clip.m_Duration = animation.duration;
            clip.m_FrameRate = animation.frameRate;
            clip.m_vPoses.reserve(static_cast<size_t>(animation.keyframeCount) * animation.boneCount);
            for (int frame = 0; frame < animation.keyframeCount; ++frame)
            {
                const Transform* pPose = animation.keyframePoses[frame];
                clip.m_vPoses.insert(clip.m_vPoses.end(), pPose, pPose + animation.boneCount);
            }
            vClips.push_back(std::move(clip));
        }
        UnloadModelAnimations(pAnimations, count);
        return model;
    }

    const SSkeletonModel& CSkeletonClips::GetModel(const std::string& modelPath)
    {
        const auto it = m_Models.find(modelPath);
        if (it != m_Models.end())
        {
            return it->second;
        }
        SetModel(modelPath, modelPath.empty() ? SSkeletonModel() : Load(CAssetPaths::Get().Resolve(modelPath)));
        return m_Models[modelPath];
    }

    const SSkeletonClip* CSkeletonClips::Find(const std::string& modelPath, const std::string& animation)
    {
        if (modelPath.empty())
        {
            return nullptr;
        }
        const std::vector<SSkeletonClip>& vClips = GetModel(modelPath).m_vClips;
        const auto it = std::find_if(vClips.begin(), vClips.end(),
                                     [&animation](const SSkeletonClip& clip)
                                     {
                                         return clip.m_Name == animation;
                                     });
        return it != vClips.end() ? &*it : nullptr;
    }

    void CSkeletonClips::SetModel(const std::string& modelPath, SSkeletonModel model)
    {
        for (SSkeletonClip& clip : model.m_vClips)
        {
            clip.m_MotionBone = root_motion::FindMotionBone(model.m_Rig, clip.m_vPoses);
        }
        m_Models[modelPath] = std::move(model);
    }

    bool CSkeletonClips::IsLoaded(const std::string& modelPath) const
    {
        return m_Models.contains(modelPath);
    }

    void CSkeletonClips::Invalidate()
    {
        m_Models.clear();
        CAvatars::Get().Invalidate();
    }

    namespace skeletal_animation
    {
        bool IsSkinned(const Model& model)
        {
            if (!model.meshes || !model.boneMatrices || model.skeleton.boneCount == 0)
            {
                return false;
            }
            return std::any_of(model.meshes, model.meshes + model.meshCount,
                               [](const Mesh& mesh)
                               {
                                   return mesh.boneOffsets != nullptr;
                               });
        }

        bool IsSkeletonClip(const SAnimationClip& clip)
        {
            return !clip.m_ModelPath.empty();
        }

        int FindBone(const ModelSkeleton& skeleton, const std::string& name)
        {
            for (unsigned int bone = 0; bone < skeleton.boneCount; ++bone)
            {
                if (name == skeleton.bones[bone].name)
                {
                    return static_cast<int>(bone);
                }
            }
            return -1;
        }

        int FindTarget(const CScene& scene, int entityIndex)
        {
            if (entityIndex < 0 || entityIndex >= static_cast<int>(scene.m_vEntities.size()))
            {
                return -1;
            }
            if (HasSkinnedMesh(scene, entityIndex))
            {
                return entityIndex;
            }
            for (const int child : scene.GetChildrenIndices(entityIndex))
            {
                if (scene.m_vEntities[static_cast<size_t>(child)].Get<CAnimatorComponent>())
                {
                    continue;
                }
                if (const int target = FindTarget(scene, child); target >= 0)
                {
                    return target;
                }
            }
            return -1;
        }

        std::string GetModelFile(const CMeshComponent& mesh)
        {
            return mesh.m_pAsset ? mesh.m_pAsset->m_FilePath : "";
        }

        Transform SampleBone(const SSkeletonClip& clip, size_t boneCount, int bone, float time)
        {
            const size_t lastFrame = clip.m_vPoses.size() / boneCount - 1;
            const float frame = std::clamp(time * clip.m_FrameRate, 0.0f, static_cast<float>(lastFrame));
            const size_t from = static_cast<size_t>(frame);
            const size_t to = std::min(from + 1, lastFrame);
            const size_t index = static_cast<size_t>(bone);
            return BlendTransforms(clip.m_vPoses[from * boneCount + index], clip.m_vPoses[to * boneCount + index],
                                   frame - static_cast<float>(from));
        }

        std::vector<Transform> EvaluatePose(const ModelSkeleton& skeleton,
                                            const std::vector<SAnimatorSkeletonLayer>& vLayers,
                                            const std::string& modelFile, SRootMotion* pOutRootMotion)
        {
            const SPoseContext context{ skeleton, modelFile, pOutRootMotion != nullptr };
            std::vector<Transform> vPose(skeleton.bindPose, skeleton.bindPose + skeleton.boneCount);
            for (const SAnimatorSkeletonLayer& layer : vLayers)
            {
                const SRootMotion motion = ApplyLayer(context, layer, vPose);
                if (pOutRootMotion && layer.m_Index == 0)
                {
                    *pOutRootMotion = motion;
                }
            }
            return vPose;
        }

        bool Evaluate(CMeshComponent& mesh, const std::vector<SAnimatorSkeletonLayer>& vLayers,
                      SRootMotion* pOutRootMotion)
        {
            if (!IsSkinned(mesh.m_Model) || mesh.m_IsEditableMesh || !mesh.m_vMeshVertexOverrides.empty())
            {
                return false;
            }
            std::vector<Transform> vPose =
                EvaluatePose(mesh.m_Model.skeleton, vLayers, GetModelFile(mesh), pOutRootMotion);
            if (!SamePose(vPose, mesh.m_vSkeletonPose))
            {
                mesh.m_vSkeletonPose = std::move(vPose);
                mesh.m_SkeletonPosePending = true;
            }
            return true;
        }

        void UploadPose(CMeshComponent& mesh)
        {
            if (mesh.m_SkeletonPosePending)
            {
                UpdateModelPose(mesh.m_Model, mesh.m_vSkeletonPose.data(),
                                static_cast<int>(mesh.m_vSkeletonPose.size()));
                mesh.m_SkeletonPosePending = false;
                mesh.m_BoundsDirty = true;
            }
        }

        void ApplyClip(CMeshComponent& mesh, const SAnimationClip& clip, float time)
        {
            SAnimatorSkeletonLayer layer;
            layer.m_vSamples = { { &clip, time } };
            Evaluate(mesh, { layer });
            UploadPose(mesh);
        }

        void ResetPose(CMeshComponent& mesh)
        {
            if (!mesh.m_vSkeletonPose.empty())
            {
                Evaluate(mesh, {});
                UploadPose(mesh);
            }
        }

        bool GetBoneWorld(const CScene& scene, int entityIndex, const std::string& bone, Mat4& outWorld)
        {
            const int target = FindTarget(scene, entityIndex);
            if (target < 0)
            {
                return false;
            }
            const CEntity& entity = scene.m_vEntities[static_cast<size_t>(target)];
            const CMeshComponent& mesh = *entity.Get<CMeshComponent>();
            const Model& model = mesh.m_Model;
            const int index = FindBone(model.skeleton, bone);
            if (index < 0)
            {
                return false;
            }
            Mat4 boneMatrix = model.boneMatrices[index];
            if (mesh.m_SkeletonPosePending)
            {
                Transform global = mesh.m_vSkeletonPose[static_cast<size_t>(index)];
                for (int parent = model.skeleton.bones[index].parent; parent >= 0;
                     parent = model.skeleton.bones[parent].parent)
                {
                    global = skeleton_pose::Combine(mesh.m_vSkeletonPose[static_cast<size_t>(parent)], global);
                }
                boneMatrix = MatrixTranslate(global.translation.x, global.translation.y, global.translation.z) *
                    QuaternionToMatrix(global.rotation) * MatrixScale(global.scale.x, global.scale.y, global.scale.z);
            }
            outWorld = ComposeMeshWorld(scene, entity) * boneMatrix;
            return true;
        }
    } // skeletal_animation
} // quark
