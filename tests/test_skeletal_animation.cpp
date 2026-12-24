#include "test_harness.h"

#include "component.h"
#include "engine/animation_clip.h"
#include "engine/animator.h"
#include "engine/skeletal_animation.h"
#include "entity.h"
#include "models.h"
#include "scene.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace
{
    constexpr const char* MODEL_PATH = "test/arm.glb";

    Transform MakeTransform(float x, float angle = 0.0f)
    {
        Transform transform;
        transform.translation = Vec3{ x, 0.0f, 0.0f };
        transform.rotation = QuaternionFromAxisAngle(Vec3{ 0.0f, 0.0f, 1.0f }, angle);
        transform.scale = Vec3{ 1.0f, 1.0f, 1.0f };
        return transform;
    }

    struct SSkeletonFixture
    {
        std::array<BoneInfo, 3> m_aBones = {};
        std::array<Transform, 3> m_aBindPose = { MakeTransform(0.0f), MakeTransform(1.0f), MakeTransform(1.0f) };
        ModelSkeleton m_Skeleton = {};

        SSkeletonFixture()
        {
            const std::array<const char*, 3> apNames = { "Root", "Arm", "Hand" };
            for (size_t i = 0; i < m_aBones.size(); ++i)
            {
                std::snprintf(m_aBones[i].name, sizeof(m_aBones[i].name), "%s", apNames[i]);
                m_aBones[i].parent = static_cast<int>(i) - 1;
            }
            m_Skeleton.boneCount = static_cast<unsigned int>(m_aBones.size());
            m_Skeleton.bones = m_aBones.data();
            m_Skeleton.bindPose = m_aBindPose.data();
        }
    };

    struct SClipsFixture
    {
        SClipsFixture()
        {
            quark::SSkeletonModel model;
            model.m_Rig.m_vBones = { "Extra", "Root", "Arm", "Hand" };
            model.m_Rig.m_vParents = { -1, 0, 1, 2 };
            quark::SSkeletonClip walk;
            walk.m_Name = "Walk";
            walk.m_Duration = 1.0f;
            walk.m_FrameRate = 2.0f;
            walk.m_vPoses = { MakeTransform(0.0f), MakeTransform(0.0f), MakeTransform(1.0f), MakeTransform(1.0f),
                              MakeTransform(0.0f), MakeTransform(2.0f), MakeTransform(3.0f), MakeTransform(1.0f),
                              MakeTransform(0.0f), MakeTransform(4.0f), MakeTransform(5.0f), MakeTransform(1.0f) };
            quark::SSkeletonClip wave;
            wave.m_Name = "Wave";
            wave.m_Duration = 1.0f;
            wave.m_FrameRate = 1.0f;
            wave.m_vPoses = { MakeTransform(0.0f),  MakeTransform(10.0f),      MakeTransform(10.0f),
                              MakeTransform(10.0f), MakeTransform(0.0f),       MakeTransform(12.0f),
                              MakeTransform(12.0f), MakeTransform(12.0f, 1.0f) };
            model.m_vClips = { walk, wave };
            quark::CSkeletonClips::Get().SetModel(MODEL_PATH, std::move(model));
        }
        ~SClipsFixture()
        {
            quark::CSkeletonClips::Get().Invalidate();
        }
    };

    quark::SAnimationClip MakeSkeletonClip(const std::string& animation)
    {
        quark::SAnimationClip clip;
        clip.m_Name = animation;
        clip.m_ModelPath = MODEL_PATH;
        clip.m_ModelAnimation = animation;
        clip.m_ModelDuration = 1.0f;
        return clip;
    }
} // anonymous

TEST(SkeletalAnimation, SamplesBetweenFramesAndMatchesBonesByName)
{
    const SClipsFixture clips;
    const SSkeletonFixture skeleton;
    const quark::SAnimationClip walk = MakeSkeletonClip("Walk");
    quark::SAnimatorSkeletonLayer layer;
    layer.m_vSamples = { { &walk, 0.25f } };
    std::vector<Transform> vPose = quark::skeletal_animation::EvaluatePose(skeleton.m_Skeleton, { layer });
    CHECK(vPose.size() == 3);
    CHECK_NEAR(vPose[0].translation.x, 1.0f, 0.0001f);
    CHECK_NEAR(vPose[1].translation.x, 2.0f, 0.0001f);
    CHECK_NEAR(vPose[2].translation.x, 1.0f, 0.0001f);
    layer.m_vSamples[0].m_Time = 5.0f;
    vPose = quark::skeletal_animation::EvaluatePose(skeleton.m_Skeleton, { layer });
    CHECK_NEAR(vPose[0].translation.x, 4.0f, 0.0001f);
}

TEST(SkeletalAnimation, KeepsBindPoseWithoutClips)
{
    const SClipsFixture clips;
    const SSkeletonFixture skeleton;
    CHECK_NEAR(quark::skeletal_animation::EvaluatePose(skeleton.m_Skeleton, {})[1].translation.x, 1.0f, 0.0001f);
    const quark::SAnimationClip missing = MakeSkeletonClip("Missing");
    quark::SAnimatorSkeletonLayer layer;
    layer.m_vSamples = { { &missing } };
    CHECK_NEAR(quark::skeletal_animation::EvaluatePose(skeleton.m_Skeleton, { layer })[1].translation.x, 1.0f, 0.0001f);
}

TEST(SkeletalAnimation, BlendsTransitionsLayersAndMasks)
{
    const SClipsFixture clips;
    const SSkeletonFixture skeleton;
    const quark::SAnimationClip walk = MakeSkeletonClip("Walk");
    const quark::SAnimationClip wave = MakeSkeletonClip("Wave");
    quark::SAnimatorSkeletonLayer base;
    base.m_vSamples = { { &walk } };
    base.m_vNextSamples = { { &wave } };
    base.m_Blend = 0.5f;
    CHECK_NEAR(quark::skeletal_animation::EvaluatePose(skeleton.m_Skeleton, { base })[0].translation.x, 5.0f, 0.0001f);

    base.m_vNextSamples.clear();
    base.m_Blend = 0.0f;
    quark::SAnimatorSkeletonLayer upper;
    upper.m_vSamples = { { &wave } };
    upper.m_Weight = 0.5f;
    upper.m_vMaskBones = { "Arm" };
    std::vector<Transform> vPose = quark::skeletal_animation::EvaluatePose(skeleton.m_Skeleton, { base, upper });
    CHECK_NEAR(vPose[0].translation.x, 0.0f, 0.0001f);
    CHECK_NEAR(vPose[1].translation.x, 5.5f, 0.0001f);
    CHECK_NEAR(vPose[2].translation.x, 5.5f, 0.0001f);

    upper.m_vMaskBones.clear();
    upper.m_Weight = 1.0f;
    upper.m_Additive = true;
    upper.m_vSamples[0].m_Time = 1.0f;
    vPose = quark::skeletal_animation::EvaluatePose(skeleton.m_Skeleton, { base, upper });
    CHECK_NEAR(vPose[0].translation.x, 2.0f, 0.0001f);
    CHECK_NEAR(vPose[1].translation.x, 3.0f, 0.0001f);
    CHECK_NEAR(2.0f * std::asin(vPose[2].rotation.z), 1.0f, 0.001f);
}

TEST(SkeletalAnimation, ClipAndMaskSurviveJson)
{
    quark::SAnimationClip clip = MakeSkeletonClip("Walk");
    CHECK_NEAR(quark::animation_clip::GetLength(clip), 1.0f, 0.0001f);
    CHECK(quark::animation_clip::FromJson(quark::animation_clip::ToJson(clip)) == clip);
    CHECK(!quark::animation_clip::ToJson(quark::SAnimationClip{}).contains("model"));

    quark::SAnimatorController controller;
    controller.m_vLayers.push_back({});
    controller.m_vLayers[1].m_Name = "Upper";
    controller.m_vLayers[1].m_vMaskBones = { "Arm", "Head" };
    CHECK(quark::animator::FromJson(quark::animator::ToJson(controller)) == controller);
}

TEST(SkeletalAnimation, AnimatorOutputsLayersAndTransitionBlend)
{
    const SClipsFixture clips;
    quark::SAnimatorController controller;
    controller.m_vEmbeddedClips = { MakeSkeletonClip("Walk"), MakeSkeletonClip("Wave") };
    controller.m_vLayers.push_back({});
    controller.m_vLayers[1].m_Name = "Upper";
    controller.m_vLayers[1].m_Weight = 0.25f;
    controller.m_vLayers[1].m_Blending = quark::EAnimatorLayerBlending::ADDITIVE;
    controller.m_vLayers[1].m_vMaskBones = { "Arm" };
    quark::animator::AddState(controller.m_vLayers[0], "Walk", quark::animator::EmbeddedMotion(0), 0.0f, 0.0f);
    quark::animator::AddState(controller.m_vLayers[0], "Wave", quark::animator::EmbeddedMotion(1), 0.0f, 0.0f);
    quark::animator::AddState(controller.m_vLayers[1], "Wave", quark::animator::EmbeddedMotion(1), 0.0f, 0.0f);
    const quark::FAnimationClipResolver fnResolve = CAnimatorComponent::GetResolver();
    CHECK(quark::animator::AnimatesSkeleton(controller, fnResolve));

    CAnimatorComponent animator;
    animator.m_EmbeddedController = controller;
    animator.m_HasEmbeddedController = true;
    animator.Update(0.25f, nullptr);
    CHECK(quark::animator::CrossFade(controller, animator.m_Runtime, "Wave", 1.0f, 0, true, fnResolve));
    animator.Update(0.5f, nullptr);
    quark::SAnimatorPose pose;
    quark::animator::EvaluatePose(controller, animator.m_Runtime, fnResolve, pose);
    CHECK(pose.m_vSkeletonLayers.size() == 2);
    const quark::SAnimatorSkeletonLayer& base = pose.m_vSkeletonLayers[0];
    CHECK(base.m_vSamples.size() == 1 && base.m_vNextSamples.size() == 1);
    CHECK(base.m_vSamples[0].m_pClip == &controller.m_vEmbeddedClips[0]);
    CHECK(base.m_vNextSamples[0].m_pClip == &controller.m_vEmbeddedClips[1]);
    CHECK_NEAR(base.m_Blend, 0.5f, 0.0001f);
    CHECK_NEAR(base.m_vSamples[0].m_Time, 0.75f, 0.0001f);
    CHECK_NEAR(base.m_vNextSamples[0].m_Time, 0.5f, 0.0001f);
    CHECK(!base.m_Additive && base.m_vMaskBones.empty());
    const quark::SAnimatorSkeletonLayer& upper = pose.m_vSkeletonLayers[1];
    CHECK(upper.m_Additive && upper.m_vMaskBones == std::vector<std::string>{ "Arm" });
    CHECK_NEAR(upper.m_Weight, 0.25f, 0.0001f);
}

TEST(SkeletalAnimation, PosesTheMeshOfAChildAndRestoresIt)
{
    const SClipsFixture clips;
    SSkeletonFixture skeleton;
    Mesh mesh = {};
    mesh.vertexCount = 1;
    std::array<float, 3> aVertices = { 2.0f, 0.0f, 0.0f };
    std::array<float, 3> aBindVertices = aVertices;
    std::array<float, 3> aBindNormals = { 0.0f, 0.0f, 1.0f };
    std::array<unsigned char, 4> aBoneIndices = { 2, 0, 0, 0 };
    std::array<float, 4> aBoneWeights = { 1.0f, 0.0f, 0.0f, 0.0f };
    std::array<Matrix, 3> aBoneOffsets = { Mat4::identity(), Mat4::translation(-1.0f, 0.0f, 0.0f),
                                           Mat4::translation(-2.0f, 0.0f, 0.0f) };
    std::array<Matrix, 3> aBoneMatrices = { Mat4::identity(), Mat4::identity(), Mat4::identity() };
    mesh.vertices = aVertices.data();
    mesh.bindVertices = aBindVertices.data();
    mesh.bindNormals = aBindNormals.data();
    mesh.boneIndices = aBoneIndices.data();
    mesh.boneWeights = aBoneWeights.data();
    mesh.boneOffsets = aBoneOffsets.data();
    mesh.boneCount = 3;
    mesh.boneOffsetCount = 3;

    CScene scene;
    scene.m_vEntities.push_back(CEntity());
    scene.m_vEntities.push_back(CEntity());
    scene.m_vEntities[0].m_Id = 0;
    scene.m_vEntities[1].m_Id = 1;
    for (CEntity& entity : scene.m_vEntities)
    {
        if (!entity.GetTransformComponent())
        {
            entity.GetComponents()->AddComponent(std::make_shared<CTransformComponent>());
        }
    }
    scene.m_vEntities[1].GetTransformComponent()->m_Position = Vec3{ 0.0f, 5.0f, 0.0f };
    auto pAnimator = std::make_shared<CAnimatorComponent>();
    pAnimator->m_EmbeddedController.m_vEmbeddedClips = { MakeSkeletonClip("Walk") };
    pAnimator->m_HasEmbeddedController = true;
    quark::animator::AddState(pAnimator->m_EmbeddedController.m_vLayers.front(), "Walk",
                              quark::animator::EmbeddedMotion(0), 0.0f, 0.0f);
    scene.m_vEntities[0].GetComponents()->AddComponent(pAnimator);
    CMeshComponent* pMesh = scene.m_vEntities[1].GetMeshComponent();
    if (!pMesh)
    {
        scene.m_vEntities[1].GetComponents()->AddComponent(std::make_shared<CMeshComponent>());
        pMesh = scene.m_vEntities[1].GetMeshComponent();
    }
    pMesh->m_Model.meshCount = 1;
    pMesh->m_Model.meshes = &mesh;
    pMesh->m_Model.skeleton = skeleton.m_Skeleton;
    pMesh->m_Model.boneMatrices = aBoneMatrices.data();
    pMesh->m_BoundsDirty = false;
    scene.m_vEntities[1].m_ParentId = 0;

    pAnimator->Update(0.5f, nullptr);
    pAnimator->Apply(scene, 0);
    CHECK_NEAR(aVertices[0], 6.0f, 0.0001f);
    CHECK(pMesh->m_BoundsDirty);
    Mat4 world;
    CHECK(quark::skeletal_animation::GetBoneWorld(scene, 0, "Hand", world));
    CHECK_NEAR(world.m[12], 6.0f, 0.0001f);
    CHECK(!quark::skeletal_animation::GetBoneWorld(scene, 0, "Tail", world));

    pMesh->m_BoundsDirty = false;
    pAnimator->Apply(scene, 0);
    CHECK(!pMesh->m_BoundsDirty);
    pAnimator->RestoreDefaults(scene, 0);
    CHECK_NEAR(aVertices[0], 2.0f, 0.0001f);
    pMesh->m_Model = {};
}

TEST(SkeletalAnimation, FbxIsAModelFile)
{
    CHECK(CModelService::IsModelFile("resources/Hero.FBX"));
}
