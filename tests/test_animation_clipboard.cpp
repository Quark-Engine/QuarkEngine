#include "test_harness.h"

#include "editor/editor_animation_clipboard.h"
#include "engine/animation_clip.h"

#include <string>
#include <vector>

namespace
{
    quark::SAnimationClip MakeClip()
    {
        quark::SAnimationClip clip;
        clip.m_SampleRate = 10.0f;
        clip.m_vSpriteKeys = { { 0.0f, "a.png", 0 }, { 0.2f, "a.png", 1 } };
        quark::SAnimationCurve curve;
        curve.m_Path = "Arm";
        curve.m_Property = quark::EAnimationProperty::POSITION_Y;
        curve.m_vKeys = { { 0.1f, 1.0f }, { 0.3f, 2.0f, 5.0f, 6.0f, quark::EAnimationTangentMode::FREE } };
        clip.m_vCurves.push_back(curve);
        quark::SAnimationEvent event;
        event.m_Time = 0.1f;
        event.m_Function = "Step";
        clip.m_vEvents.push_back(event);
        return clip;
    }
} // anonymous

TEST(AnimationClipboard, KeepsTheDistanceBetweenKeys)
{
    quark::SAnimationClip clip = MakeClip();
    CAnimationClipboard clipboard;
    CHECK(clipboard.IsEmpty());
    CHECK(clipboard.CopyKeys(clip, { { SAnimationKeySelection::SPRITE_ROW, 0.2f }, { 0, 0.3f } }));
    CHECK(!clipboard.IsEmpty());
    const std::vector<SAnimationKeySelection> vPasted = clipboard.PasteKeys(clip, 1.0f);
    CHECK(vPasted.size() == size_t(2));
    CHECK(clip.m_vSpriteKeys.size() == size_t(3));
    CHECK_NEAR(clip.m_vSpriteKeys.back().m_Time, 1.0f, 1e-4f);
    CHECK(clip.m_vSpriteKeys.back().m_Index == 1);
    const std::vector<quark::SAnimationKey>& vKeys = clip.m_vCurves.front().m_vKeys;
    CHECK(vKeys.size() == size_t(3));
    CHECK_NEAR(vKeys.back().m_Time, 1.1f, 1e-4f);
    CHECK_NEAR(vKeys.back().m_Value, 2.0f, 1e-4f);
    CHECK_NEAR(vKeys.back().m_OutTangent, 6.0f, 1e-4f);
    CHECK(vKeys.back().m_Mode == quark::EAnimationTangentMode::FREE);
}

TEST(AnimationClipboard, ReplacesKeysAtTheSameTime)
{
    quark::SAnimationClip clip = MakeClip();
    CAnimationClipboard clipboard;
    CHECK(clipboard.CopyKeys(clip, { { 0, 0.3f } }));
    clipboard.PasteKeys(clip, 0.1f);
    const std::vector<quark::SAnimationKey>& vKeys = clip.m_vCurves.front().m_vKeys;
    CHECK(vKeys.size() == size_t(2));
    CHECK_NEAR(vKeys.front().m_Value, 2.0f, 1e-4f);
}

TEST(AnimationClipboard, AddsMissingPropertiesToAnotherClip)
{
    const quark::SAnimationClip source = MakeClip();
    CAnimationClipboard clipboard;
    CHECK(clipboard.CopyKeys(source, { { 0, 0.1f }, { 0, 0.3f } }));
    quark::SAnimationClip target;
    const std::vector<SAnimationKeySelection> vPasted = clipboard.PasteKeys(target, 0.0f);
    CHECK(vPasted.size() == size_t(2));
    CHECK(target.m_vSpriteKeys.empty());
    CHECK(target.m_vCurves.size() == size_t(1));
    CHECK(target.m_vCurves.front().m_Path == std::string("Arm"));
    CHECK_NEAR(target.m_vCurves.front().m_vKeys.back().m_Time, 0.2f, 1e-4f);
}

TEST(AnimationClipboard, CopiesEvents)
{
    quark::SAnimationClip clip = MakeClip();
    CAnimationClipboard clipboard;
    CHECK(!clipboard.CopyEvent(clip, 3));
    CHECK(clipboard.CopyEvent(clip, 0));
    CHECK(clipboard.PasteKeys(clip, 0.5f).empty());
    CHECK(clipboard.PasteEvent(clip, 0.5f) == 1);
    CHECK(clip.m_vEvents.back().m_Function == std::string("Step"));
    CHECK_NEAR(clip.m_vEvents.back().m_Time, 0.5f, 1e-4f);
}

TEST(AnimationClipboard, KeepsItsContentWhenNothingIsSelected)
{
    const quark::SAnimationClip clip = MakeClip();
    CAnimationClipboard clipboard;
    CHECK(clipboard.CopyKeys(clip, { { 0, 0.1f } }));
    CHECK(!clipboard.CopyKeys(clip, {}));
    CHECK(!clipboard.IsEmpty());
}
