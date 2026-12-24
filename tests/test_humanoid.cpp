#include "test_harness.h"

#include "engine/animator.h"
#include "engine/animator_ik.h"
#include "engine/humanoid.h"
#include "engine/root_motion.h"
#include "engine/skeletal_animation.h"
#include "engine/skeleton_pose.h"
#include "humanoid_fixture.h"

#include <cmath>
#include <filesystem>
#include <string>
#include <vector>

namespace
{
    using quark::EHumanBone;

    constexpr const char* SOURCE_PATH = "test/source.glb";
    constexpr float HALF_PI = 1.5707964f;

    float Distance(const Vec3& left, const Vec3& right)
    {
        const Vec3 offset = left - right;
        return std::sqrt(offset.dot(offset));
    }

    Vec3 BonePosition(const quark::SAvatar& avatar, const std::vector<Transform>& vPose, EHumanBone bone)
    {
        return quark::skeleton_pose::GetGlobal(avatar.m_Rig.m_vParents, vPose.data(), avatar.GetBone(bone)).translation;
    }

    Vec3 LimbDirection(const quark::SAvatar& avatar, const std::vector<Transform>& vPose, EHumanBone from,
                       EHumanBone to)
    {
        const Vec3 offset = BonePosition(avatar, vPose, to) - BonePosition(avatar, vPose, from);
        return offset * (1.0f / std::sqrt(offset.dot(offset)));
    }

    std::vector<Transform> RotateBone(const quark::SAvatar& avatar, const std::vector<Transform>& vPose,
                                      EHumanBone bone, const Quaternion& delta)
    {
        std::vector<Transform> vResult = vPose;
        std::vector<Transform> vGlobals = quark::skeleton_pose::GetGlobals(avatar.m_Rig.m_vParents, vResult);
        const int index = avatar.GetBone(bone);
        quark::skeleton_pose::SetGlobalRotation(
            avatar.m_Rig.m_vParents, index, QuaternionMultiply(delta, vGlobals[static_cast<size_t>(index)].rotation),
            vResult, vGlobals);
        return vResult;
    }

    quark::SAnimationClip MakeClip(float duration)
    {
        quark::SAnimationClip clip;
        clip.m_Name = "Walk";
        clip.m_LoopTime = true;
        clip.m_ModelPath = SOURCE_PATH;
        clip.m_ModelAnimation = "Walk";
        clip.m_ModelDuration = duration;
        return clip;
    }

    void SetWalk(const quark::SSkeletonRig& rig, const quark::SAvatar& avatar, const Vec3& step, float turn)
    {
        quark::SSkeletonModel model;
        model.m_Rig = rig;
        quark::SSkeletonClip clip;
        clip.m_Name = "Walk";
        clip.m_Duration = 1.0f;
        clip.m_FrameRate = 10.0f;
        for (int frame = 0; frame <= 10; ++frame)
        {
            const float progress = static_cast<float>(frame) / 10.0f;
            std::vector<Transform> vPose =
                RotateBone(avatar, rig.m_vBindPose, EHumanBone::HIPS,
                           QuaternionFromAxisAngle(Vec3{ 0.0f, 1.0f, 0.0f }, turn * progress));
            const size_t hips = static_cast<size_t>(avatar.GetBone(EHumanBone::HIPS));
            vPose[hips].translation = vPose[hips].translation + step * progress;
            clip.m_vPoses.insert(clip.m_vPoses.end(), vPose.begin(), vPose.end());
        }
        model.m_vClips = { clip };
        quark::CSkeletonClips::Get().SetModel(SOURCE_PATH, model);
    }
} // anonymous

TEST(Humanoid, MapsCommonNamingStyles)
{
    for (const EBoneNaming naming : { EBoneNaming::MIXAMO, EBoneNaming::BLENDER, EBoneNaming::UNREAL })
    {
        const quark::SSkeletonRig rig = MakeHumanRig(naming, 1.0f, 0.0f, 0.0f);
        const quark::SAvatar avatar = quark::humanoid::BuildAvatar(rig, {});
        CHECK(avatar.m_IsValid);
        for (size_t i = 0; i < rig.m_vBones.size(); ++i)
        {
            CHECK_MSG(avatar.m_aBones[static_cast<size_t>(GetHumanRigBone(i))] == static_cast<int>(i), rig.m_vBones[i]);
        }
    }
}

TEST(Humanoid, GenericAndIncompleteRigsAreNotHuman)
{
    const quark::SSkeletonRig rig = MakeHumanRig(EBoneNaming::MIXAMO, 1.0f, 0.0f, 0.0f);
    quark::SRigSettings settings;
    settings.m_Type = quark::ERigType::GENERIC;
    CHECK(!quark::humanoid::BuildAvatar(rig, settings).m_IsValid);
    settings.m_Type = quark::ERigType::HUMANOID;
    settings.m_BoneNames["LeftHand"] = "";
    CHECK(!quark::humanoid::BuildAvatar(rig, settings).m_IsValid);
    settings.m_BoneNames["LeftHand"] = "mixamorig:LeftHand";
    CHECK(quark::humanoid::BuildAvatar(rig, settings).m_IsValid);
}

TEST(Humanoid, SettingsAreStoredNextToTheModel)
{
    const std::string file = (std::filesystem::temp_directory_path() / "quark_rig_test.glb").string();
    quark::SRigSettings settings;
    settings.m_Type = quark::ERigType::HUMANOID;
    settings.m_BoneNames = { { "Hips", "Root" }, { "Neck", "" } };
    CHECK(quark::CAvatars::SaveSettings(file, settings));
    CHECK(quark::CAvatars::LoadSettings(file) == settings);
    std::filesystem::remove(file + ".meta");
    CHECK(quark::CAvatars::LoadSettings(file) == quark::SRigSettings());
}

TEST(Humanoid, RetargetsBetweenDifferentSkeletons)
{
    const quark::SAvatar source = quark::humanoid::BuildAvatar(MakeHumanRig(EBoneNaming::MIXAMO, 1.0f, 0.0f, 0.0f), {});
    const quark::SAvatar target =
        quark::humanoid::BuildAvatar(MakeHumanRig(EBoneNaming::UNREAL, 2.0f, 0.8f, HALF_PI), {});
    CHECK(quark::humanoid::NeedsRetargeting(source, target));
    CHECK(!quark::humanoid::NeedsRetargeting(source, source));

    std::vector<Transform> vPose = RotateBone(source, source.m_Rig.m_vBindPose, EHumanBone::LEFT_UPPER_ARM,
                                              QuaternionFromAxisAngle(Vec3{ 0.0f, 0.0f, 1.0f }, HALF_PI));
    vPose = RotateBone(source, vPose, EHumanBone::RIGHT_LOWER_LEG,
                       QuaternionFromAxisAngle(Vec3{ 1.0f, 0.0f, 0.0f }, HALF_PI));
    vPose[static_cast<size_t>(source.GetBone(EHumanBone::HIPS))].translation.z += 0.5f;
    std::vector<bool> vMapped;
    const std::vector<Transform> vResult = quark::humanoid::Retarget(source, vPose, target, vMapped);

    const Vec3 sourceArm = LimbDirection(source, vPose, EHumanBone::LEFT_UPPER_ARM, EHumanBone::LEFT_HAND);
    CHECK_NEAR(sourceArm.y, 1.0f, 0.001f);
    const Vec3 arm = LimbDirection(target, vResult, EHumanBone::LEFT_UPPER_ARM, EHumanBone::LEFT_HAND);
    CHECK_NEAR(arm.y, 1.0f, 0.001f);
    const Vec3 rightArm = LimbDirection(target, vResult, EHumanBone::RIGHT_UPPER_ARM, EHumanBone::RIGHT_HAND);
    CHECK_NEAR(std::fabs(rightArm.y), 0.0f, 0.001f);
    const Vec3 forward = Vec3{ 0.0f, 0.0f, 1.0f }.rotatedByQuaternion(target.m_Basis);
    const Vec3 shin = LimbDirection(target, vResult, EHumanBone::RIGHT_LOWER_LEG, EHumanBone::RIGHT_FOOT);
    CHECK_NEAR(shin.dot(forward), -1.0f, 0.001f);
    const Vec3 moved = BonePosition(target, vResult, EHumanBone::HIPS) - target.m_HipsPosition;
    CHECK_NEAR(moved.dot(forward), 1.0f, 0.001f);
    CHECK_NEAR(forward.x, 1.0f, 0.001f);
}

TEST(Humanoid, AnimatesAnotherModelThroughTheAnimator)
{
    const quark::SSkeletonRig sourceRig = MakeHumanRig(EBoneNaming::MIXAMO, 1.0f, 0.0f, 0.0f);
    const quark::SAvatar source = quark::humanoid::BuildAvatar(sourceRig, {});
    SetWalk(sourceRig, source, Vec3{ 0.0f, 0.0f, 1.0f }, 0.0f);
    SHumanSkeleton skeleton(MakeHumanRig(EBoneNaming::BLENDER, 2.0f, 0.5f, 0.0f));
    const quark::SAnimationClip clip = MakeClip(1.0f);
    quark::SAnimatorSkeletonLayer layer;
    layer.m_vSamples = { { &clip, 0.5f } };
    const std::vector<Transform> vPose =
        quark::skeletal_animation::EvaluatePose(skeleton.m_Skeleton, { layer }, "test/target.glb");
    const quark::SAvatar target = quark::humanoid::BuildAvatar(skeleton.m_Rig, {});
    CHECK_NEAR(BonePosition(target, vPose, EHumanBone::HIPS).z, 1.0f, 0.001f);
    CHECK_NEAR(LimbDirection(target, vPose, EHumanBone::LEFT_UPPER_ARM, EHumanBone::LEFT_HAND).y, 0.0f, 0.001f);
    quark::CSkeletonClips::Get().Invalidate();
}

TEST(RootMotion, MovesByTheHipsAcrossLoops)
{
    const quark::SSkeletonRig rig = MakeHumanRig(EBoneNaming::MIXAMO, 1.0f, 0.0f, 0.0f);
    const quark::SAvatar avatar = quark::humanoid::BuildAvatar(rig, {});
    SetWalk(rig, avatar, Vec3{ 0.0f, 0.1f, 2.0f }, 0.0f);
    SHumanSkeleton skeleton(rig);
    const quark::SAnimationClip clip = MakeClip(1.0f);
    quark::SAnimatorSkeletonLayer layer;
    layer.m_vSamples = { { &clip, 0.25f, 1.0f, 2.25f, 0.75f } };
    quark::SRootMotion motion;
    const std::vector<Transform> vPose =
        quark::skeletal_animation::EvaluatePose(skeleton.m_Skeleton, { layer }, SOURCE_PATH, &motion);
    CHECK_NEAR(motion.m_Position.z, 3.0f, 0.001f);
    CHECK_NEAR(motion.m_Position.y, 0.0f, 0.001f);
    CHECK_NEAR(BonePosition(avatar, vPose, EHumanBone::HIPS).z, 0.0f, 0.001f);
    CHECK_NEAR(BonePosition(avatar, vPose, EHumanBone::HIPS).y - avatar.m_HipsPosition.y, 0.025f, 0.001f);
    quark::CSkeletonClips::Get().Invalidate();
}

TEST(RootMotion, TurnsAndHonoursBakeFlags)
{
    const quark::SSkeletonRig rig = MakeHumanRig(EBoneNaming::MIXAMO, 1.0f, 0.0f, 0.0f);
    const quark::SAvatar avatar = quark::humanoid::BuildAvatar(rig, {});
    SetWalk(rig, avatar, Vec3{ 0.0f, 0.0f, 0.0f }, HALF_PI);
    quark::SAnimationClip clip = MakeClip(1.0f);
    const auto fnDelta = [&](float previousTime, float time)
    {
        const quark::SSkeletonModel& model = quark::CSkeletonClips::Get().GetModel(SOURCE_PATH);
        return quark::root_motion::GetDelta({ clip, model.m_vClips.front(), model.m_Rig, avatar }, previousTime, time);
    };
    const Vec3 turned = Vec3{ 0.0f, 0.0f, 1.0f }.rotatedByQuaternion(fnDelta(0.0f, 2.0f).m_Rotation);
    CHECK_NEAR(turned.z, -1.0f, 0.001f);
    clip.m_BakeRootRotation = true;
    CHECK_NEAR(std::fabs(fnDelta(0.0f, 0.5f).m_Rotation.w), 1.0f, 0.0001f);

    SetWalk(rig, avatar, Vec3{ 0.0f, 1.0f, 2.0f }, 0.0f);
    clip.m_BakeRootPositionXz = true;
    clip.m_BakeRootPositionY = false;
    const Vec3 moved = fnDelta(0.0f, 0.5f).m_Position;
    CHECK_NEAR(moved.y, 0.5f, 0.001f);
    CHECK_NEAR(moved.z, 0.0f, 0.001f);
    CHECK(quark::animation_clip::FromJson(quark::animation_clip::ToJson(clip)) == clip);
    quark::CSkeletonClips::Get().Invalidate();
}

TEST(AnimatorIk, FeetAndHandsReachTheirGoals)
{
    const quark::SAvatar avatar =
        quark::humanoid::BuildAvatar(MakeHumanRig(EBoneNaming::UNREAL, 1.0f, 0.6f, HALF_PI), {});
    const Mat4 world = MatrixTranslate(3.0f, 1.0f, -2.0f) *
        QuaternionToMatrix(QuaternionFromAxisAngle(Vec3{ 0.0f, 1.0f, 0.0f }, 0.7f)) * MatrixScale(2.0f, 2.0f, 2.0f);
    for (int i = 0; i < static_cast<int>(quark::EIkGoal::COUNT); ++i)
    {
        const quark::EIkGoal goal = static_cast<quark::EIkGoal>(i);
        std::vector<Transform> vPose = avatar.m_Rig.m_vBindPose;
        quark::SAnimatorIk ik;
        quark::SIkGoal& state = ik.m_aGoals[static_cast<size_t>(i)];
        state = quark::animator_ik::GetGoal(avatar, vPose, world, goal);
        state.m_Position = state.m_Position + Vec3{ 0.05f, 0.3f, 0.1f };
        state.m_Rotation = QuaternionFromAxisAngle(Vec3{ 0.0f, 1.0f, 0.0f }, 0.4f);
        state.m_PositionWeight = 1.0f;
        state.m_RotationWeight = 1.0f;
        quark::animator_ik::Solve(avatar, ik, world, vPose);
        const quark::SIkGoal result = quark::animator_ik::GetGoal(avatar, vPose, world, goal);
        CHECK_NEAR(Distance(result.m_Position, state.m_Position), 0.0f, 0.005f);
        CHECK_NEAR(std::fabs(result.m_Rotation.y), std::sin(0.2f), 0.001f);
        CHECK_NEAR(std::fabs(result.m_Rotation.w), std::cos(0.2f), 0.001f);
    }
}

TEST(AnimatorIk, KneesBendForwardAndFollowHints)
{
    const quark::SAvatar avatar = quark::humanoid::BuildAvatar(MakeHumanRig(EBoneNaming::MIXAMO, 1.0f, 0.0f, 0.0f), {});
    std::vector<Transform> vPose = avatar.m_Rig.m_vBindPose;
    const Mat4 world = MatrixTranslate(0.0f, 0.0f, 0.0f);
    quark::SAnimatorIk ik;
    ik.m_aGoals[0] = quark::animator_ik::GetGoal(avatar, vPose, world, quark::EIkGoal::LEFT_FOOT);
    ik.m_aGoals[0].m_Position.y += 0.3f;
    ik.m_aGoals[0].m_PositionWeight = 1.0f;
    quark::animator_ik::Solve(avatar, ik, world, vPose);
    const float straight = avatar.m_HipsPosition.z;
    CHECK(quark::animator_ik::GetHint(avatar, vPose, world, quark::EIkGoal::LEFT_FOOT).z > straight + 0.1f);

    vPose = avatar.m_Rig.m_vBindPose;
    ik.m_aHints[0] = { Vec3{ 5.0f, 0.5f, 0.0f }, 1.0f };
    quark::animator_ik::Solve(avatar, ik, world, vPose);
    const Vec3 knee = quark::animator_ik::GetHint(avatar, vPose, world, quark::EIkGoal::LEFT_FOOT);
    CHECK(knee.x > ik.m_aGoals[0].m_Position.x + 0.1f);
    CHECK_NEAR(Distance(quark::animator_ik::GetGoal(avatar, vPose, world, quark::EIkGoal::LEFT_FOOT).m_Position,
                        ik.m_aGoals[0].m_Position),
               0.0f, 0.005f);
}

TEST(AnimatorIk, HeadLooksAtTheTargetWithinTheClamp)
{
    const quark::SAvatar avatar = quark::humanoid::BuildAvatar(MakeHumanRig(EBoneNaming::MIXAMO, 1.0f, 0.0f, 0.0f), {});
    const Mat4 world = MatrixTranslate(0.0f, 0.0f, 0.0f);
    const auto fnLook = [&](const Vec3& target, float clampWeight)
    {
        std::vector<Transform> vPose = avatar.m_Rig.m_vBindPose;
        quark::SAnimatorIk ik;
        ik.m_LookAt = { target, 1.0f, 0.3f, 1.0f, 0.0f, clampWeight };
        quark::animator_ik::Solve(avatar, ik, world, vPose);
        const Transform head =
            quark::skeleton_pose::GetGlobal(avatar.m_Rig.m_vParents, vPose.data(), avatar.GetBone(EHumanBone::HEAD));
        return Vec3{ 0.0f, 0.0f, 1.0f }.rotatedByQuaternion(head.rotation);
    };
    const Vec3 side = fnLook(Vec3{ 100.0f, 1.6f, 100.0f }, 0.0f);
    CHECK_NEAR(side.x, 0.7071f, 0.02f);
    CHECK_NEAR(side.z, 0.7071f, 0.02f);
    const Vec3 clamped = fnLook(Vec3{ 100.0f, 1.6f, 0.0f }, 0.75f);
    CHECK_NEAR(clamped.x, 0.7071f, 0.02f);
}
