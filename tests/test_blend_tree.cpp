#include "test_harness.h"

#include "engine/animation_clip.h"
#include "engine/animator.h"
#include "engine/blend_tree.h"

#include <numeric>
#include <string>
#include <vector>

namespace
{
    quark::SAnimationClip MakeValueClip(const std::string& name, float value, float length)
    {
        quark::SAnimationClip clip;
        clip.m_Name = name;
        clip.m_LoopTime = true;
        quark::SAnimationCurve curve;
        curve.m_vKeys = { { 0.0f, value }, { length, value } };
        clip.m_vCurves = { curve };
        clip.m_vEvents = { { length * 0.5f, name } };
        return clip;
    }

    quark::SBlendTree MakeTree(quark::EBlendTreeType type, const std::vector<std::pair<float, float>>& vPositions)
    {
        quark::SBlendTree tree;
        tree.m_Id = 1;
        tree.m_Type = type;
        for (const auto& [x, y] : vPositions)
        {
            quark::SBlendTreeChild child;
            child.m_Threshold = x;
            child.m_PositionX = x;
            child.m_PositionY = y;
            tree.m_vChildren.push_back(child);
        }
        return tree;
    }

    float Sum(const std::vector<float>& vValues)
    {
        return std::accumulate(vValues.begin(), vValues.end(), 0.0f);
    }

    quark::SAnimatorController MakeLocomotion()
    {
        quark::SAnimatorController controller;
        controller.m_vParameters = { { "Speed", quark::EAnimatorParameterType::FLOAT, 0.0f } };
        controller.m_vEmbeddedClips = { MakeValueClip("Walk", 10.0f, 2.0f), MakeValueClip("Run", 20.0f, 1.0f) };
        const std::string motion = quark::animator::AddBlendTree(controller);
        quark::SBlendTree& tree = controller.m_vBlendTrees.front();
        quark::blend_tree::AddChild(tree, quark::animator::EmbeddedMotion(0));
        quark::blend_tree::AddChild(tree, quark::animator::EmbeddedMotion(1));
        quark::animator::AddState(controller.m_vLayers.front(), "Move", motion, 0.0f, 0.0f);
        return controller;
    }

    float PoseValue(const quark::SAnimatorController& controller, const quark::SAnimatorRuntime& runtime)
    {
        quark::SAnimatorPose pose;
        quark::animator::EvaluatePose(controller, runtime, {}, pose);
        return pose.m_vValues.empty() ? -1.0f : pose.m_vValues.front().m_Value;
    }
} // anonymous

TEST(BlendTree, LinearWeightsFollowThresholds)
{
    const quark::SBlendTree tree =
        MakeTree(quark::EBlendTreeType::SIMPLE_1D, { { 0.0f, 0.0f }, { 2.0f, 0.0f }, { 6.0f, 0.0f } });
    CHECK_NEAR(quark::blend_tree::ComputeWeights(tree, -5.0f, 0.0f, {})[0], 1.0f, 0.0001f);
    std::vector<float> vWeights = quark::blend_tree::ComputeWeights(tree, 3.0f, 0.0f, {});
    CHECK_NEAR(vWeights[0], 0.0f, 0.0001f);
    CHECK_NEAR(vWeights[1], 0.75f, 0.0001f);
    CHECK_NEAR(vWeights[2], 0.25f, 0.0001f);
    CHECK_NEAR(quark::blend_tree::ComputeWeights(tree, 9.0f, 0.0f, {})[2], 1.0f, 0.0001f);
}

TEST(BlendTree, TwoDimensionalWeightsHitTheirClips)
{
    const std::vector<std::pair<float, float>> vPositions = {
        { 0.0f, 0.0f }, { 0.0f, 1.0f }, { 1.0f, 0.0f }, { 0.0f, -1.0f }, { -1.0f, 0.0f }
    };
    for (const quark::EBlendTreeType type :
         { quark::EBlendTreeType::SIMPLE_DIRECTIONAL_2D, quark::EBlendTreeType::FREEFORM_DIRECTIONAL_2D,
           quark::EBlendTreeType::FREEFORM_CARTESIAN_2D })
    {
        const quark::SBlendTree tree = MakeTree(type, vPositions);
        for (size_t i = 0; i < vPositions.size(); ++i)
        {
            const std::vector<float> vWeights =
                quark::blend_tree::ComputeWeights(tree, vPositions[i].first, vPositions[i].second, {});
            CHECK_NEAR(vWeights[i], 1.0f, 0.001f);
            CHECK_NEAR(Sum(vWeights), 1.0f, 0.001f);
        }
        const std::vector<float> vDiagonal = quark::blend_tree::ComputeWeights(tree, 0.5f, 0.5f, {});
        CHECK_NEAR(Sum(vDiagonal), 1.0f, 0.001f);
        CHECK_NEAR(vDiagonal[1], vDiagonal[2], 0.001f);
        CHECK(vDiagonal[1] > 0.2f && vDiagonal[3] < 0.01f && vDiagonal[4] < 0.01f);
    }
}

TEST(BlendTree, DirectionalTreeWithoutBackwardMotionPicksTheNearerSide)
{
    const quark::SBlendTree tree = MakeTree(quark::EBlendTreeType::FREEFORM_DIRECTIONAL_2D,
                                            { { 0.0f, 0.0f }, { 0.0f, 1.0f }, { 1.0f, 0.0f }, { -1.0f, 0.0f } });
    const std::vector<float> vLeft = quark::blend_tree::ComputeWeights(tree, -0.8f, -0.4f, {});
    const std::vector<float> vRight = quark::blend_tree::ComputeWeights(tree, 0.8f, -0.4f, {});
    CHECK(vLeft[3] > vLeft[2] * 3.0f);
    CHECK_NEAR(vLeft[3], vRight[2], 0.001f);
    CHECK_NEAR(vLeft[2], vRight[3], 0.001f);
}

TEST(BlendTree, AutomaticThresholdsSpreadEvenly)
{
    quark::SBlendTree tree;
    quark::blend_tree::AddChild(tree, "a.anim");
    quark::blend_tree::AddChild(tree, "b.anim");
    quark::blend_tree::AddChild(tree, "c.anim");
    CHECK_NEAR(tree.m_vChildren[0].m_Threshold, 0.0f, 0.0001f);
    CHECK_NEAR(tree.m_vChildren[1].m_Threshold, 0.5f, 0.0001f);
    CHECK_NEAR(tree.m_vChildren[2].m_Threshold, 1.0f, 0.0001f);
}

TEST(BlendTree, BlendsValuesAndLengthInAnimator)
{
    const quark::SAnimatorController controller = MakeLocomotion();
    const quark::SAnimatorState& state = controller.m_vLayers[0].m_vStates[0];
    quark::SAnimatorRuntime runtime;
    quark::animator::Advance(controller, runtime, 0.5f, {}, nullptr);
    CHECK_NEAR(PoseValue(controller, runtime), 10.0f, 0.001f);
    CHECK_NEAR(quark::animator::GetStateNormalizedTime(controller, runtime, 0, {}), 0.25f, 0.001f);
    CHECK(quark::animator::SetParameter(controller, runtime, 0, 0.5f));
    CHECK_NEAR(quark::animator::GetStateLength(controller, runtime, state, {}), 1.5f, 0.001f);
    quark::animator::Advance(controller, runtime, 0.0f, {}, nullptr);
    CHECK_NEAR(PoseValue(controller, runtime), 15.0f, 0.001f);
    CHECK_NEAR(quark::animator::GetStateNormalizedTime(controller, runtime, 0, {}), 0.25f, 0.001f);
    CHECK(quark::animator::SetParameter(controller, runtime, 0, 1.0f));
    std::vector<quark::SAnimatorFiredEvent> vEvents;
    quark::animator::Advance(controller, runtime, 0.5f, {}, &vEvents);
    CHECK_NEAR(quark::animator::GetStateNormalizedTime(controller, runtime, 0, {}), 0.75f, 0.001f);
    CHECK(vEvents.size() == 1 && vEvents[0].m_Clip == "Run");
    CHECK(quark::animator::GetCurrentClip(controller, runtime, 0, {}) == &controller.m_vEmbeddedClips[1]);
}

TEST(BlendTree, NestedTreesSurviveJsonAndCyclesAreCut)
{
    quark::SAnimatorController controller = MakeLocomotion();
    const std::string nested = quark::animator::AddBlendTree(controller);
    quark::blend_tree::AddChild(controller.m_vBlendTrees[1], quark::animator::EmbeddedMotion(1));
    quark::blend_tree::AddChild(controller.m_vBlendTrees[0], nested);
    controller.m_vBlendTrees[0].m_vChildren[1].m_TimeScale = 2.0f;
    CHECK(quark::animator::FromJson(quark::animator::ToJson(controller)) == controller);
    CHECK(quark::animator::CollectMotionClips(controller, "@1", {}).size() == 3);

    quark::animator::RenameParameter(controller, 0, "Velocity");
    CHECK(controller.m_vBlendTrees[0].m_ParameterX == "Velocity");

    quark::blend_tree::AddChild(controller.m_vBlendTrees[1], "@1");
    const quark::SAnimatorController cut = quark::animator::Clamp(controller);
    CHECK(cut.m_vBlendTrees[1].m_vChildren.back().m_Motion.empty());

    controller.m_vLayers[0].m_vStates[0].m_Motion.clear();
    CHECK(quark::animator::Clamp(controller).m_vBlendTrees.empty());
}

TEST(BlendTree, NegativeTimeScalePlaysBackwards)
{
    quark::SAnimatorController controller = MakeLocomotion();
    controller.m_vEmbeddedClips[0].m_vCurves[0].m_vKeys = { { 0.0f, 0.0f }, { 2.0f, 2.0f } };
    for (quark::SAnimationKey& key : controller.m_vEmbeddedClips[0].m_vCurves[0].m_vKeys)
    {
        key.m_InTangent = 1.0f;
        key.m_OutTangent = 1.0f;
    }
    controller.m_vBlendTrees[0].m_vChildren[0].m_TimeScale = -1.0f;
    quark::SAnimatorRuntime runtime;
    quark::animator::Advance(controller, runtime, 0.5f, {}, nullptr);
    CHECK_NEAR(PoseValue(controller, runtime), 1.5f, 0.01f);
}
