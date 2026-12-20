#include "test_harness.h"

#include "component.h"
#include "engine/animation_clip.h"
#include "engine/animator.h"
#include "entity.h"
#include "scene.h"

#include <memory>
#include <string>
#include <vector>

namespace
{
    quark::SAnimationClip MakeClip(const std::string& name, const std::vector<int>& vFrames, bool loop)
    {
        quark::SAnimationClip clip;
        clip.m_Name = name;
        clip.m_SampleRate = 10.0f;
        clip.m_LoopTime = loop;
        for (size_t i = 0; i < vFrames.size(); ++i)
        {
            clip.m_vSpriteKeys.push_back({ static_cast<float>(i) * 0.1f, "", vFrames[i] });
        }
        return clip;
    }

    quark::SAnimatorTransition MakeTransition(int from, int to, bool hasExitTime, float exitTime,
                                              std::vector<quark::SAnimatorCondition> vConditions)
    {
        quark::SAnimatorTransition transition;
        transition.m_From = from;
        transition.m_To = to;
        transition.m_HasExitTime = hasExitTime;
        transition.m_ExitTime = exitTime;
        transition.m_Duration = 0.0f;
        transition.m_vConditions = std::move(vConditions);
        return transition;
    }

    quark::SAnimatorController MakePlayer()
    {
        using namespace quark;
        SAnimatorController controller;
        controller.m_vEmbeddedClips = { MakeClip("Idle", { 0, 1 }, true), MakeClip("Run", { 2, 3, 4 }, true),
                                        MakeClip("Jump", { 5, 6 }, false) };
        controller.m_vParameters = { { "Speed", EAnimatorParameterType::FLOAT, 0.0f },
                                     { "Jump", EAnimatorParameterType::TRIGGER, 0.0f } };
        SAnimatorLayer& layer = controller.m_vLayers.front();
        const int idle = animator::AddState(layer, "Idle", animator::EmbeddedMotion(0), 0.0f, 0.0f);
        const int run = animator::AddState(layer, "Run", animator::EmbeddedMotion(1), 0.0f, 0.0f);
        const int jump = animator::AddState(layer, "Jump", animator::EmbeddedMotion(2), 0.0f, 0.0f);
        layer.m_vTransitions = {
            MakeTransition(idle, run, false, 0.0f, { { "Speed", EAnimatorConditionMode::GREATER, 0.1f } }),
            MakeTransition(run, idle, false, 0.0f, { { "Speed", EAnimatorConditionMode::LESS, 0.1f } }),
            MakeTransition(animator::ANY_STATE, jump, false, 0.0f, { { "Jump", EAnimatorConditionMode::IF, 0.0f } }),
            MakeTransition(jump, idle, true, 1.0f, {}),
        };
        layer.m_vTransitions[2].m_CanTransitionToSelf = false;
        return controller;
    }

    std::string StateName(const quark::SAnimatorController& controller, const quark::SAnimatorRuntime& runtime)
    {
        const quark::SAnimatorState* pState = quark::animator::GetCurrentState(controller, runtime, 0);
        return pState ? pState->m_Name : "";
    }

    float PoseValue(const quark::SAnimatorPose& pose, quark::EAnimationProperty property)
    {
        for (const quark::SAnimatorPoseValue& value : pose.m_vValues)
        {
            if (value.m_Property == property)
            {
                return value.m_Value;
            }
        }
        return -1000.0f;
    }

    const quark::FAnimationClipResolver NO_ASSETS = [](const std::string&) -> const quark::SAnimationClip*
    {
        return nullptr;
    };
} // anonymous

TEST(animator, clips_loop_hold_and_interpolate_curves)
{
    using namespace quark::animation_clip;
    const quark::SAnimationClip loop = MakeClip("Loop", { 4, 7, 9 }, true);
    CHECK_NEAR(GetLength(loop), 0.3, 1e-5);
    CHECK(EvaluateSprite(loop, WrapTime(loop, 0.0f))->m_Index == 4);
    CHECK(EvaluateSprite(loop, WrapTime(loop, 0.15f))->m_Index == 7);
    CHECK(EvaluateSprite(loop, WrapTime(loop, 0.25f))->m_Index == 9);
    CHECK(EvaluateSprite(loop, WrapTime(loop, 0.35f))->m_Index == 4);
    const quark::SAnimationClip once = MakeClip("Once", { 1, 2 }, false);
    CHECK(EvaluateSprite(once, WrapTime(once, 5.0f))->m_Index == 2);
    CHECK(!IsFinished(once, 0.1f));
    CHECK(IsFinished(once, 0.2f));

    quark::SAnimationCurve curve;
    curve.m_Property = quark::EAnimationProperty::POSITION_X;
    SetKey(curve, 0.0f, 0.0f);
    SetKey(curve, 1.0f, 10.0f);
    CHECK_NEAR(Evaluate(curve, 0.5f), 5.0, 1e-4);
    CHECK_NEAR(Evaluate(curve, 2.0f), 10.0, 1e-4);
    curve.m_vKeys[0].m_Mode = quark::EAnimationTangentMode::CONSTANT;
    CHECK_NEAR(Evaluate(curve, 0.9f), 0.0, 1e-4);
    curve.m_vKeys[0].m_Mode = quark::EAnimationTangentMode::LINEAR;
    curve.m_vKeys[1].m_Mode = quark::EAnimationTangentMode::LINEAR;
    RecalculateTangents(curve);
    CHECK_NEAR(Evaluate(curve, 0.25f), 2.5, 1e-4);
    SetKey(curve, 1.0f, 20.0f);
    CHECK(curve.m_vKeys.size() == 2);
    CHECK_NEAR(Evaluate(curve, 1.0f), 20.0, 1e-4);

    quark::SAnimationCurve flip;
    flip.m_Property = quark::EAnimationProperty::SPRITE_FLIP_X;
    SetKey(flip, 0.0f, 0.0f);
    SetKey(flip, 1.0f, 1.0f);
    CHECK(Evaluate(flip, 0.99f) == 0.0f);
    CHECK(Evaluate(flip, 1.0f) == 1.0f);
}

TEST(animator, events_fire_once_per_loop)
{
    using namespace quark::animation_clip;
    quark::SAnimationClip clip = MakeClip("Walk", { 0, 1, 2, 3 }, true);
    clip.m_vEvents = { { 0.0f, "Start", 0.0f, 0, "" }, { 0.2f, "Step", 1.5f, 2, "left" } };
    std::vector<const quark::SAnimationEvent*> vEvents;
    CollectEvents(clip, 0.0f, 0.1f, vEvents);
    CHECK(vEvents.size() == 1);
    CHECK(vEvents[0]->m_Function == "Start");
    vEvents.clear();
    CollectEvents(clip, 0.1f, 0.3f, vEvents);
    CHECK(vEvents.size() == 1);
    CHECK(vEvents[0]->m_String == "left");
    vEvents.clear();
    CollectEvents(clip, 0.3f, 0.65f, vEvents);
    CHECK(vEvents.size() == 2);
    CHECK(vEvents[0]->m_Function == "Start");
    CHECK(vEvents[1]->m_Function == "Step");
}

TEST(animator, transitions_follow_parameters_and_consume_triggers)
{
    using namespace quark::animator;
    const quark::SAnimatorController controller = MakePlayer();
    quark::SAnimatorRuntime runtime;
    Advance(controller, runtime, 0.05f, NO_ASSETS, nullptr);
    CHECK(StateName(controller, runtime) == "Idle");
    CHECK(SetParameter(controller, runtime, FindParameter(controller, "Speed"), 2.0f));
    Advance(controller, runtime, 0.05f, NO_ASSETS, nullptr);
    CHECK(StateName(controller, runtime) == "Run");
    CHECK(runtime.m_vLayers[0].m_Time == 0.0f);
    SetParameter(controller, runtime, FindParameter(controller, "Jump"), 1.0f);
    Advance(controller, runtime, 0.05f, NO_ASSETS, nullptr);
    CHECK(StateName(controller, runtime) == "Jump");
    CHECK(GetParameter(controller, runtime, FindParameter(controller, "Jump")) == 0.0f);
    Advance(controller, runtime, 0.1f, NO_ASSETS, nullptr);
    CHECK(StateName(controller, runtime) == "Jump");
    Advance(controller, runtime, 0.15f, NO_ASSETS, nullptr);
    CHECK(StateName(controller, runtime) == "Idle");
    Advance(controller, runtime, 0.01f, NO_ASSETS, nullptr);
    CHECK(StateName(controller, runtime) == "Run");
    SetParameter(controller, runtime, FindParameter(controller, "Speed"), 0.0f);
    Advance(controller, runtime, 0.01f, NO_ASSETS, nullptr);
    CHECK(StateName(controller, runtime) == "Idle");
    CHECK(!SetParameter(controller, runtime, -1, 1.0f));
}

TEST(animator, exit_time_below_one_fires_every_loop_and_exit_returns_to_entry)
{
    using namespace quark;
    SAnimatorController controller;
    controller.m_vEmbeddedClips = { MakeClip("Loop", { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 }, true) };
    controller.m_vParameters = { { "Go", EAnimatorParameterType::BOOL, 0.0f } };
    SAnimatorLayer& layer = controller.m_vLayers.front();
    const int loop = animator::AddState(layer, "Loop", animator::EmbeddedMotion(0), 0.0f, 0.0f);
    const int other = animator::AddState(layer, "Other", animator::EmbeddedMotion(0), 0.0f, 0.0f);
    layer.m_vTransitions = { MakeTransition(loop, other, true, 0.5f, { { "Go", EAnimatorConditionMode::IF, 0.0f } }),
                             MakeTransition(other, animator::EXIT, true, 0.25f, {}) };
    SAnimatorRuntime runtime;
    animator::Advance(controller, runtime, 0.7f, NO_ASSETS, nullptr);
    animator::SetParameter(controller, runtime, 0, 1.0f);
    animator::Advance(controller, runtime, 0.5f, NO_ASSETS, nullptr);
    CHECK(StateName(controller, runtime) == "Loop");
    animator::Advance(controller, runtime, 0.35f, NO_ASSETS, nullptr);
    CHECK(StateName(controller, runtime) == "Other");
    animator::SetParameter(controller, runtime, 0, 0.0f);
    animator::Advance(controller, runtime, 0.3f, NO_ASSETS, nullptr);
    CHECK(StateName(controller, runtime) == "Loop");
}

TEST(animator, crossfade_blends_values_and_finishes)
{
    using namespace quark;
    SAnimatorController controller;
    SAnimationClip left;
    left.m_Name = "Left";
    left.m_vCurves.push_back({ "", EAnimationProperty::POSITION_X, {} });
    animation_clip::SetKey(left.m_vCurves[0], 0.0f, 0.0f);
    animation_clip::SetKey(left.m_vCurves[0], 2.0f, 0.0f);
    SAnimationClip right = left;
    right.m_Name = "Right";
    right.m_vCurves[0].m_vKeys.clear();
    animation_clip::SetKey(right.m_vCurves[0], 0.0f, 10.0f);
    animation_clip::SetKey(right.m_vCurves[0], 2.0f, 10.0f);
    controller.m_vEmbeddedClips = { left, right };
    SAnimatorLayer& layer = controller.m_vLayers.front();
    animator::AddState(layer, "Left", animator::EmbeddedMotion(0), 0.0f, 0.0f);
    animator::AddState(layer, "Right", animator::EmbeddedMotion(1), 0.0f, 0.0f);
    SAnimatorRuntime runtime;
    animator::Advance(controller, runtime, 0.1f, NO_ASSETS, nullptr);
    CHECK(animator::CrossFade(controller, runtime, "Right", 1.0f, 0, true, NO_ASSETS));
    animator::Advance(controller, runtime, 0.5f, NO_ASSETS, nullptr);
    CHECK(animator::IsInTransition(runtime, 0));
    CHECK_NEAR(animator::GetTransitionProgress(runtime, 0), 0.5, 1e-4);
    SAnimatorPose pose;
    animator::EvaluatePose(controller, runtime, NO_ASSETS, pose);
    CHECK_NEAR(PoseValue(pose, EAnimationProperty::POSITION_X), 5.0, 1e-3);
    animator::Advance(controller, runtime, 0.6f, NO_ASSETS, nullptr);
    CHECK(!animator::IsInTransition(runtime, 0));
    CHECK(StateName(controller, runtime) == "Right");
    CHECK(!animator::CrossFade(controller, runtime, "Missing", 1.0f, 0, true, NO_ASSETS));
}

TEST(animator, solo_and_mute_filter_transitions)
{
    using namespace quark;
    SAnimatorController controller = MakePlayer();
    SAnimatorLayer& layer = controller.m_vLayers.front();
    layer.m_vTransitions[0].m_Mute = true;
    SAnimatorRuntime runtime;
    animator::SetParameter(controller, runtime, 0, 5.0f);
    animator::Advance(controller, runtime, 0.01f, NO_ASSETS, nullptr);
    CHECK(StateName(controller, runtime) == "Idle");
    layer.m_vTransitions[0].m_Mute = false;
    layer.m_vTransitions.push_back(MakeTransition(layer.m_vStates[0].m_Id, layer.m_vStates[2].m_Id, false, 0.0f,
                                                  { { "Speed", EAnimatorConditionMode::GREATER, 0.1f } }));
    layer.m_vTransitions.back().m_Solo = true;
    animator::Advance(controller, runtime, 0.01f, NO_ASSETS, nullptr);
    CHECK(StateName(controller, runtime) == "Jump");
}

TEST(animator, layers_override_and_add_by_weight)
{
    using namespace quark;
    SAnimatorController controller;
    SAnimationClip base;
    base.m_vCurves.push_back({ "", EAnimationProperty::SCALE_X, {} });
    animation_clip::SetKey(base.m_vCurves[0], 0.0f, 2.0f);
    SAnimationClip upper;
    upper.m_vCurves.push_back({ "", EAnimationProperty::SCALE_X, {} });
    animation_clip::SetKey(upper.m_vCurves[0], 0.0f, 4.0f);
    controller.m_vEmbeddedClips = { base, upper };
    animator::AddState(controller.m_vLayers[0], "Base", animator::EmbeddedMotion(0), 0.0f, 0.0f);
    SAnimatorLayer overlay;
    overlay.m_Name = "Overlay";
    overlay.m_Weight = 0.5f;
    animator::AddState(overlay, "Upper", animator::EmbeddedMotion(1), 0.0f, 0.0f);
    controller.m_vLayers.push_back(overlay);
    SAnimatorRuntime runtime;
    animator::Advance(controller, runtime, 0.01f, NO_ASSETS, nullptr);
    SAnimatorPose pose;
    animator::EvaluatePose(controller, runtime, NO_ASSETS, pose);
    CHECK_NEAR(PoseValue(pose, EAnimationProperty::SCALE_X), 3.0, 1e-4);
    animator::SetLayerWeight(controller, runtime, 1, 1.0f);
    animator::EvaluatePose(controller, runtime, NO_ASSETS, pose);
    CHECK_NEAR(PoseValue(pose, EAnimationProperty::SCALE_X), 4.0, 1e-4);
    CHECK(animator::FindLayer(controller, "Overlay") == 1);
    CHECK(animator::GetLayerWeight(controller, runtime, 0) == 1.0f);
}

TEST(animator, play_parameters_and_defaults)
{
    using namespace quark::animator;
    quark::SAnimatorController controller = MakePlayer();
    controller.m_vLayers[0].m_DefaultState = controller.m_vLayers[0].m_vStates[1].m_Id;
    controller.m_vParameters.push_back({ "Lives", quark::EAnimatorParameterType::INT, 2.6f });
    quark::SAnimatorRuntime runtime;
    CHECK(GetCurrentState(controller, runtime, 0) == nullptr);
    CHECK(GetParameter(controller, runtime, 2) == 3.0f);
    CHECK(Play(controller, runtime, "Jump", -1, 0.5f, NO_ASSETS));
    CHECK(StateName(controller, runtime) == "Jump");
    CHECK_NEAR(runtime.m_vLayers[0].m_Time, 0.1, 1e-5);
    CHECK(!Play(controller, runtime, "Swim", -1, 0.0f, NO_ASSETS));
    SetParameter(controller, runtime, 2, 4.4f);
    CHECK(GetParameter(controller, runtime, 2) == 4.0f);
    Reset(controller, runtime);
    CHECK(StateName(controller, runtime) == "Run");
    CHECK(GetParameter(controller, runtime, 2) == 3.0f);
}

TEST(animator, editing_states_and_parameters_keeps_references_valid)
{
    using namespace quark::animator;
    quark::SAnimatorController controller = MakePlayer();
    quark::SAnimatorLayer& layer = controller.m_vLayers.front();
    layer.m_vStates[0].m_SpeedParameter = "Speed";
    layer.m_vStates[0].m_SpeedParameterActive = true;
    RenameParameter(controller, 0, "Velocity");
    CHECK(layer.m_vTransitions[0].m_vConditions[0].m_Parameter == "Velocity");
    CHECK(layer.m_vStates[0].m_SpeedParameter == "Velocity");
    const int runId = layer.m_vStates[1].m_Id;
    RemoveState(layer, runId);
    CHECK(layer.m_vStates.size() == 2);
    CHECK(layer.m_vTransitions.size() == 2);
    CHECK(UniqueStateName(layer, "Idle") == "Idle 0");
    RemoveParameter(controller, 0);
    CHECK(controller.m_vParameters.size() == 1);
    CHECK(!layer.m_vStates[0].m_SpeedParameterActive);
    CHECK(IsConditionModeAllowed(quark::EAnimatorParameterType::TRIGGER, quark::EAnimatorConditionMode::IF));
    CHECK(!IsConditionModeAllowed(quark::EAnimatorParameterType::FLOAT, quark::EAnimatorConditionMode::EQUALS));
}

TEST(animator, controller_round_trips_and_migrates_legacy_data)
{
    using namespace quark::animator;
    const quark::SAnimatorController controller = MakePlayer();
    CHECK(FromJson(ToJson(controller)) == controller);
    nlohmann::json json = ToJson(controller);
    json["layers"][0]["transitions"].push_back({ { "from", 77 }, { "to", 1 } });
    json["layers"][0]["states"][0]["speed"] = 1e9;
    CHECK(FromJson(json).m_vLayers[0].m_vTransitions.size() == controller.m_vLayers[0].m_vTransitions.size());
    CHECK(FromJson(json).m_vLayers[0].m_vStates[0].m_Speed == MAX_SPEED);
    CHECK(FromJson(nlohmann::json::array()).m_vLayers.size() == 1);

    const nlohmann::json legacy = nlohmann::json::parse(R"({
        "clips": [
            { "name": "Idle", "sprite": "", "frames": [0, 1], "fps": 10, "loop": true },
            { "name": "Jump", "sprite": "jump.png", "frames": [5, 6], "fps": 10, "loop": false }
        ],
        "parameters": [ { "name": "Jump", "type": "trigger", "default": 0 } ],
        "transitions": [
            { "from": -1, "to": 1, "has_exit_time": false, "exit_time": 1,
              "conditions": [ { "parameter": "Jump", "mode": "if", "threshold": 0 } ] },
            { "from": 1, "to": 0, "has_exit_time": false, "exit_time": 1, "conditions": [] }
        ],
        "default_clip": 0
    })");
    CHECK(IsLegacyJson(legacy));
    const quark::SAnimatorController migrated = FromJson(legacy);
    CHECK(migrated.m_vEmbeddedClips.size() == 2);
    CHECK(migrated.m_vEmbeddedClips[1].m_vSpriteKeys[1].m_Sprite == "jump.png");
    CHECK(migrated.m_vLayers[0].m_vStates.size() == 2);
    quark::SAnimatorRuntime runtime;
    SetParameter(migrated, runtime, 0, 1.0f);
    Advance(migrated, runtime, 0.01f, NO_ASSETS, nullptr);
    CHECK(StateName(migrated, runtime) == "Jump");
    Advance(migrated, runtime, 0.25f, NO_ASSETS, nullptr);
    CHECK(StateName(migrated, runtime) == "Idle");
}

TEST(animator, component_writes_pose_and_restores_defaults)
{
    CScene scene;
    CEntity entity(0);
    entity.m_Name = "Player";
    scene.m_vEntities.push_back(std::move(entity));
    CEntity& player = scene.m_vEntities.back();
    if (!player.GetTransformComponent())
    {
        player.GetComponents()->AddComponent(std::make_shared<CTransformComponent>());
    }
    auto pRenderer = std::make_shared<CSpriteRendererComponent>();
    pRenderer->m_Sprite = "player.png";
    player.GetComponents()->AddComponent(pRenderer);
    auto pAnimator = std::make_shared<CAnimatorComponent>();
    quark::SAnimatorController controller = MakePlayer();
    quark::SAnimationClip& jump = controller.m_vEmbeddedClips[2];
    jump.m_vSpriteKeys[0].m_Sprite = "jump.png";
    jump.m_vSpriteKeys[1].m_Sprite = "jump.png";
    jump.m_vCurves.push_back({ "", quark::EAnimationProperty::SPRITE_COLOR_A, {} });
    quark::animation_clip::SetKey(jump.m_vCurves[0], 0.0f, 0.5f);
    pAnimator->m_EmbeddedController = controller;
    pAnimator->m_HasEmbeddedController = true;
    pAnimator->m_Speed = 2.0f;
    player.GetComponents()->AddComponent(pAnimator);

    nlohmann::json json;
    pAnimator->Serialize(json);
    CAnimatorComponent loaded;
    loaded.Deserialize(json);
    CHECK(loaded.m_EmbeddedController == pAnimator->m_EmbeddedController);
    CHECK(loaded.m_Speed == 2.0f);
    CHECK(!loaded.m_Runtime.m_Started);

    pAnimator->Update(0.0375f, nullptr);
    pAnimator->Apply(scene, 0);
    CHECK(pRenderer->m_Sprite == "player.png");
    CHECK(pRenderer->m_SpriteIndex == 0);
    pAnimator->Update(0.0375f, nullptr);
    pAnimator->Apply(scene, 0);
    CHECK(pRenderer->m_SpriteIndex == 1);
    CHECK(pRenderer->m_Color.a == 255);
    quark::animator::Play(pAnimator->m_EmbeddedController, pAnimator->m_Runtime, "Jump", 0, 0.0f,
                          CAnimatorComponent::GetResolver());
    pAnimator->Apply(scene, 0);
    CHECK(pRenderer->m_Sprite == "jump.png");
    CHECK(pRenderer->m_SpriteIndex == 5);
    CHECK(pRenderer->m_Color.a == 128);
    quark::animator::Play(pAnimator->m_EmbeddedController, pAnimator->m_Runtime, "Idle", 0, 0.0f,
                          CAnimatorComponent::GetResolver());
    pAnimator->Apply(scene, 0);
    CHECK(pRenderer->m_Color.a == 255);
    quark::animator::Play(pAnimator->m_EmbeddedController, pAnimator->m_Runtime, "Jump", 0, 0.0f,
                          CAnimatorComponent::GetResolver());
    pAnimator->Apply(scene, 0);
    pAnimator->RestoreDefaults(scene, 0);
    CHECK(pRenderer->m_Sprite == "player.png");
    CHECK(pRenderer->m_Color.a == 255);
    CHECK(!pAnimator->m_Runtime.m_Started);

    nlohmann::json legacy = nlohmann::json::parse(R"({ "clips": [ { "name": "A", "frames": [3] } ], "speed": 3 })");
    CAnimatorComponent migrated;
    migrated.Deserialize(legacy);
    CHECK(migrated.m_HasEmbeddedController);
    CHECK(migrated.m_Speed == 3.0f);
    CHECK(migrated.GetController()->m_vLayers[0].m_vStates[0].m_Name == "A");
}
