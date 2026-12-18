#include "test_harness.h"

#include "component.h"
#include "engine/animator.h"

#include <string>
#include <vector>

namespace
{
    quark::SAnimationClip MakeClip(const std::string& name, std::vector<int> vFrames, bool loop)
    {
        quark::SAnimationClip clip;
        clip.m_Name = name;
        clip.m_vFrames = std::move(vFrames);
        clip.m_FramesPerSecond = 10.0f;
        clip.m_Loop = loop;
        return clip;
    }

    quark::SAnimatorController MakePlayer()
    {
        using namespace quark;
        SAnimatorController controller;
        controller.m_vClips = { MakeClip("Idle", { 0, 1 }, true), MakeClip("Run", { 2, 3, 4 }, true),
                                MakeClip("Jump", { 5, 6 }, false) };
        controller.m_vParameters = { { "Speed", EAnimatorParameterType::FLOAT, 0.0f },
                                     { "Jump", EAnimatorParameterType::TRIGGER, 0.0f } };
        controller.m_vTransitions = {
            { 0, 1, false, 1.0f, { { "Speed", EAnimatorConditionMode::GREATER, 0.1f } } },
            { 1, 0, false, 1.0f, { { "Speed", EAnimatorConditionMode::LESS, 0.1f } } },
            { animator::ANY_STATE, 2, false, 1.0f, { { "Jump", EAnimatorConditionMode::IF, 0.0f } } },
            { 2, 0, true, 1.0f, {} },
        };
        return controller;
    }
} // anonymous

TEST(animator, clips_loop_or_hold_their_last_frame)
{
    using namespace quark::animator;
    const quark::SAnimationClip loop = MakeClip("Loop", { 4, 7, 9 }, true);
    CHECK(GetFrame(loop, 0.0f) == 4);
    CHECK(GetFrame(loop, 0.15f) == 7);
    CHECK(GetFrame(loop, 0.25f) == 9);
    CHECK(GetFrame(loop, 0.35f) == 4);
    CHECK(!IsFinished(loop, 10.0f));
    CHECK_NEAR(GetClipLength(loop), 0.3, 1e-5);
    CHECK_NEAR(GetNormalizedTime(loop, 0.45f), 1.5, 1e-5);
    const quark::SAnimationClip once = MakeClip("Once", { 1, 2 }, false);
    CHECK(GetFrame(once, 5.0f) == 2);
    CHECK(!IsFinished(once, 0.1f));
    CHECK(IsFinished(once, 0.2f));
    CHECK(GetFrame(MakeClip("Empty", {}, true), 1.0f) == 0);
}

TEST(animator, transitions_follow_parameters_and_consume_triggers)
{
    using namespace quark::animator;
    const quark::SAnimatorController controller = MakePlayer();
    quark::SAnimatorRuntime runtime;
    Advance(controller, runtime, 0.05f);
    CHECK(runtime.m_Clip == 0);
    CHECK(SetParameter(controller, runtime, FindParameter(controller, "Speed"), 2.0f));
    Advance(controller, runtime, 0.05f);
    CHECK(runtime.m_Clip == 1);
    CHECK(runtime.m_Time == 0.0f);
    SetParameter(controller, runtime, FindParameter(controller, "Jump"), 1.0f);
    Advance(controller, runtime, 0.05f);
    CHECK(runtime.m_Clip == 2);
    CHECK(GetParameter(controller, runtime, FindParameter(controller, "Jump")) == 0.0f);
    Advance(controller, runtime, 0.1f);
    CHECK(runtime.m_Clip == 2);
    Advance(controller, runtime, 0.15f);
    CHECK(runtime.m_Clip == 0);
    Advance(controller, runtime, 0.01f);
    CHECK(runtime.m_Clip == 1);
    SetParameter(controller, runtime, FindParameter(controller, "Speed"), 0.0f);
    Advance(controller, runtime, 0.01f);
    CHECK(runtime.m_Clip == 0);
    CHECK(!SetParameter(controller, runtime, -1, 1.0f));
}

TEST(animator, any_state_does_not_restart_the_clip_it_targets)
{
    using namespace quark::animator;
    quark::SAnimatorController controller = MakePlayer();
    controller.m_vParameters.push_back({ "Hurt", quark::EAnimatorParameterType::BOOL, 0.0f });
    controller.m_vTransitions.insert(controller.m_vTransitions.begin(),
                                     { ANY_STATE, 2, false, 1.0f, { { "Hurt", quark::EAnimatorConditionMode::IF } } });
    quark::SAnimatorRuntime runtime;
    SetParameter(controller, runtime, FindParameter(controller, "Hurt"), 5.0f);
    CHECK(GetParameter(controller, runtime, FindParameter(controller, "Hurt")) == 1.0f);
    Advance(controller, runtime, 0.01f);
    CHECK(runtime.m_Clip == 2);
    Advance(controller, runtime, 0.05f);
    CHECK(runtime.m_Clip == 2);
    CHECK(runtime.m_Time > 0.04f);
}

TEST(animator, play_and_parameters_start_the_runtime_with_defaults)
{
    using namespace quark::animator;
    quark::SAnimatorController controller = MakePlayer();
    controller.m_DefaultClip = 1;
    controller.m_vParameters.push_back({ "Lives", quark::EAnimatorParameterType::INT, 2.6f });
    quark::SAnimatorRuntime runtime;
    CHECK(GetCurrentClip(controller, runtime) == nullptr);
    CHECK(GetParameter(controller, runtime, 2) == 3.0f);
    CHECK(Play(controller, runtime, 2));
    CHECK(GetCurrentClip(controller, runtime)->m_Name == "Jump");
    CHECK(!Play(controller, runtime, 9));
    SetParameter(controller, runtime, 2, 4.4f);
    CHECK(GetParameter(controller, runtime, 2) == 4.0f);
    Reset(controller, runtime);
    CHECK(runtime.m_Clip == 1);
    CHECK(GetParameter(controller, runtime, 2) == 3.0f);
    controller.m_vParameters.push_back({ "Late", quark::EAnimatorParameterType::FLOAT, 7.0f });
    Advance(controller, runtime, 0.0f);
    CHECK(GetParameter(controller, runtime, 3) == 7.0f);
}

TEST(animator, editing_clips_and_parameters_keeps_references_valid)
{
    using namespace quark::animator;
    quark::SAnimatorController controller = MakePlayer();
    controller.m_DefaultClip = 2;
    RenameParameter(controller, 0, "Velocity");
    CHECK(controller.m_vTransitions[0].m_vConditions[0].m_Parameter == "Velocity");
    RemoveClip(controller, 1);
    CHECK(controller.m_vClips.size() == 2);
    CHECK(controller.m_DefaultClip == 1);
    CHECK(controller.m_vTransitions.size() == 2);
    CHECK(controller.m_vTransitions[0].m_From == ANY_STATE);
    CHECK(controller.m_vTransitions[0].m_To == 1);
    CHECK(controller.m_vTransitions[1].m_From == 1);
    RemoveParameter(controller, 1);
    CHECK(controller.m_vParameters.size() == 1);
    CHECK(controller.m_vTransitions[0].m_vConditions.empty());
}

TEST(animator, controller_round_trips_and_rejects_bad_data)
{
    using namespace quark::animator;
    const quark::SAnimatorController controller = MakePlayer();
    CHECK(FromJson(ToJson(controller)) == controller);
    nlohmann::json json = ToJson(controller);
    json["clips"][0]["frames"] = { -3, 2, "x" };
    json["clips"][0]["fps"] = 1e9;
    json["clips"][1]["frames"] = nlohmann::json::array();
    json["parameters"][0]["type"] = "unknown";
    json["transitions"].push_back({ { "from", 7 }, { "to", 0 } });
    json["transitions"][0]["exit_time"] = -5.0;
    json["default_clip"] = 40;
    const quark::SAnimatorController loaded = FromJson(json);
    CHECK(loaded.m_vClips[0].m_vFrames == std::vector<int>({ 2 }));
    CHECK(loaded.m_vClips[0].m_FramesPerSecond == MAX_FPS);
    CHECK(loaded.m_vClips[1].m_vFrames == std::vector<int>({ 0 }));
    CHECK(loaded.m_vParameters[0].m_Type == quark::EAnimatorParameterType::FLOAT);
    CHECK(loaded.m_vTransitions.size() == controller.m_vTransitions.size());
    CHECK(loaded.m_vTransitions[0].m_ExitTime == 0.0f);
    CHECK(loaded.m_DefaultClip == 2);
    CHECK(FromJson(nlohmann::json::array()).m_vClips.empty());
}

TEST(animator, component_serializes_and_draws_through_the_sprite_renderer)
{
    CAnimatorComponent animator;
    animator.m_Controller = MakePlayer();
    animator.m_Controller.m_vClips[2].m_Sprite = "jump.png";
    animator.m_Speed = 2.0f;
    nlohmann::json json;
    animator.Serialize(json);
    CAnimatorComponent loaded;
    loaded.Deserialize(json);
    CHECK(loaded.m_Controller == animator.m_Controller);
    CHECK(loaded.m_Speed == 2.0f);
    CHECK(!loaded.m_Runtime.m_Started);

    CSpriteRendererComponent renderer;
    renderer.m_Sprite = "player.png";
    const std::string* pSprite = nullptr;
    int spriteIndex = -1;
    CHECK(!loaded.GetFrame(renderer, pSprite, spriteIndex));
    loaded.Update(0.075f);
    CHECK(loaded.GetFrame(renderer, pSprite, spriteIndex));
    CHECK(pSprite == &renderer.m_Sprite);
    CHECK(spriteIndex == 1);
    loaded.ApplyTo(renderer);
    CHECK(renderer.m_Sprite == "player.png");
    CHECK(renderer.m_SpriteIndex == 1);
    quark::animator::Play(loaded.m_Controller, loaded.m_Runtime, 2);
    loaded.ApplyTo(renderer);
    CHECK(renderer.m_Sprite == "jump.png");
    CHECK(renderer.m_SpriteIndex == 5);
    loaded.m_Speed = 0.0f;
    loaded.Update(10.0f);
    CHECK(loaded.m_Runtime.m_Time == 0.0f);
}
