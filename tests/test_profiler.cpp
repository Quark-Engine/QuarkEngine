#include "engine/profiler.h"
#include "test_harness.h"

#include <cmath>
#include <cstddef>
#include <thread>
#include <vector>

using quark::CProfiler;
using quark::EProfilerCategory;
using quark::SProfilerFrame;
using quark::SProfilerNode;
using quark::SProfilerRecord;

namespace
{
    bool Near(float left, float right)
    {
        return std::abs(left - right) < 0.001f;
    }

    void AddSample(SProfilerFrame& frame, unsigned int nameId, int parent, float durationMs, EProfilerCategory category)
    {
        SProfilerRecord sample;
        sample.m_NameId = nameId;
        sample.m_Parent = parent;
        sample.m_DurationMs = durationMs;
        sample.m_Category = category;
        frame.m_vSamples.push_back(sample);
    }

    float GetCategoryMs(const SProfilerFrame& frame, EProfilerCategory category)
    {
        return frame.m_aCategoryMs[static_cast<std::size_t>(category)];
    }
} // anonymous

TEST(Profiler, RecordsNothingUntilRecordingStarts)
{
    CProfiler profiler;
    profiler.BeginFrame();
    CHECK(profiler.BeginSample("Idle", EProfilerCategory::OTHERS) == -1);
    profiler.BeginFrame();
    CHECK(profiler.GetFrames().empty());

    profiler.SetRecording(true);
    CHECK(profiler.BeginSample("Too early", EProfilerCategory::OTHERS) == -1);
    profiler.BeginFrame();
    profiler.EndSample(profiler.BeginSample("Work", EProfilerCategory::OTHERS));
    profiler.SetRecording(false);
    profiler.BeginFrame();
    profiler.BeginFrame();
    CHECK(profiler.GetFrames().size() == 1);
    CHECK(profiler.GetFrames()[0].m_vSamples.size() == 1);
    CHECK(profiler.GetName(profiler.GetFrames()[0].m_vSamples[0].m_NameId) == "Work");
}

TEST(Profiler, NestsSamplesAndClosesForgottenOnes)
{
    CProfiler profiler;
    profiler.SetRecording(true);
    profiler.BeginFrame();
    const int outer = profiler.BeginSample("Outer", EProfilerCategory::RENDERING);
    const int inner = profiler.BeginSample("Inner", EProfilerCategory::SCRIPTS);
    profiler.BeginScriptSample("Forgotten");
    profiler.EndSample(inner);
    const int second = profiler.BeginSample("Second", EProfilerCategory::SCRIPTS);
    profiler.EndSample(second);
    profiler.EndSample(outer);
    profiler.EndSample(outer);
    profiler.BeginFrame();
    const std::vector<SProfilerRecord>& vSamples = profiler.GetFrames()[0].m_vSamples;
    CHECK(vSamples.size() == 4);
    CHECK(vSamples[0].m_Parent == -1);
    CHECK(vSamples[1].m_Parent == outer);
    CHECK(vSamples[2].m_Parent == inner);
    CHECK(vSamples[3].m_Parent == outer);
    CHECK(vSamples[0].m_DurationMs >= vSamples[1].m_DurationMs);
    CHECK(vSamples[1].m_DurationMs >= vSamples[2].m_DurationMs);
}

TEST(Profiler, ScriptsCannotCloseEngineSamples)
{
    CProfiler profiler;
    profiler.SetRecording(true);
    profiler.BeginFrame();
    const int engine = profiler.BeginSample("Engine", EProfilerCategory::SCRIPTS);
    profiler.EndScriptSample();
    const int child = profiler.BeginSample("Child", EProfilerCategory::SCRIPTS);
    profiler.EndSample(child);
    profiler.EndSample(engine);
    profiler.EndScriptSample();
    profiler.BeginFrame();
    CHECK(profiler.GetFrames()[0].m_vSamples[1].m_Parent == engine);
}

TEST(Profiler, IgnoresOtherThreads)
{
    CProfiler profiler;
    profiler.SetRecording(true);
    profiler.BeginFrame();
    int sampleIndex = 0;
    std::thread worker(
        [&]()
        {
            sampleIndex = profiler.BeginSample("Worker", EProfilerCategory::OTHERS);
            profiler.EndScriptSample();
        });
    worker.join();
    profiler.BeginFrame();
    CHECK(sampleIndex == -1);
    CHECK(profiler.GetFrames()[0].m_vSamples.empty());
}

TEST(Profiler, KeepsTheLastFrames)
{
    CProfiler profiler;
    profiler.SetRecording(true);
    const std::size_t frameCount = CProfiler::MAX_FRAME_COUNT + 10;
    for (std::size_t i = 0; i <= frameCount; ++i)
    {
        profiler.BeginFrame();
        profiler.EndSample(profiler.BeginSample("Work", EProfilerCategory::OTHERS));
    }
    CHECK(profiler.GetFrames().size() == CProfiler::MAX_FRAME_COUNT);
    CHECK(profiler.FindFrame(9) == nullptr);
    CHECK(profiler.FindFrame(10) == &profiler.GetFrames().front());
    CHECK(profiler.FindFrame(frameCount - 1) == &profiler.GetFrames().back());
    CHECK(profiler.FindFrame(frameCount) == nullptr);
    CHECK(profiler.GetFrames().back().m_vSamples.size() == 1);
    profiler.Clear();
    CHECK(profiler.GetFrames().empty());
}

TEST(Profiler, CountsSamplesOverTheLimit)
{
    CProfiler profiler;
    profiler.SetRecording(true);
    profiler.BeginFrame();
    for (std::size_t i = 0; i < CProfiler::MAX_SAMPLE_COUNT + 5; ++i)
    {
        profiler.EndSample(profiler.BeginSample("Work", EProfilerCategory::OTHERS));
    }
    profiler.BeginFrame();
    CHECK(profiler.GetFrames()[0].m_vSamples.size() == CProfiler::MAX_SAMPLE_COUNT);
    CHECK(profiler.GetFrames()[0].m_DroppedSampleCount == 5);
}

TEST(Profiler, CategoriesCountOwnTimeOnly)
{
    SProfilerFrame frame;
    frame.m_DurationMs = 10.0f;
    AddSample(frame, 1, -1, 6.0f, EProfilerCategory::RENDERING);
    AddSample(frame, 2, 0, 4.0f, EProfilerCategory::SCRIPTS);
    AddSample(frame, 3, 1, 1.0f, EProfilerCategory::PHYSICS);
    CProfiler::ComputeCategoryTimes(frame);
    CHECK(Near(GetCategoryMs(frame, EProfilerCategory::RENDERING), 2.0f));
    CHECK(Near(GetCategoryMs(frame, EProfilerCategory::SCRIPTS), 3.0f));
    CHECK(Near(GetCategoryMs(frame, EProfilerCategory::PHYSICS), 1.0f));
    CHECK(Near(GetCategoryMs(frame, EProfilerCategory::OTHERS), 4.0f));
}

TEST(Profiler, HierarchyMergesCallsWithTheSameParent)
{
    SProfilerFrame frame;
    frame.m_DurationMs = 10.0f;
    AddSample(frame, 1, -1, 5.0f, EProfilerCategory::SCRIPTS);
    AddSample(frame, 2, 0, 1.0f, EProfilerCategory::SCRIPTS);
    AddSample(frame, 2, 0, 2.0f, EProfilerCategory::SCRIPTS);
    AddSample(frame, 2, -1, 3.0f, EProfilerCategory::SCRIPTS);
    const std::vector<SProfilerNode> vNodes = CProfiler::BuildHierarchy(frame);
    CHECK(vNodes.size() == 4);
    CHECK(vNodes[0].m_vChildren.size() == 2);
    CHECK(Near(vNodes[0].m_SelfMs, 2.0f));
    const SProfilerNode& parent = vNodes[1];
    CHECK(Near(parent.m_SelfMs, 2.0f));
    CHECK(parent.m_vChildren.size() == 1);
    const SProfilerNode& merged = vNodes[static_cast<std::size_t>(parent.m_vChildren[0])];
    CHECK(merged.m_CallCount == 2);
    CHECK(Near(merged.m_TotalMs, 3.0f));
}
