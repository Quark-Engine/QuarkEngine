#ifndef __ENGINE_PROFILER_H__
#define __ENGINE_PROFILER_H__

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

namespace quark
{
    enum class EProfilerCategory : std::uint8_t
    {
        SCRIPTS,
        RENDERING,
        PHYSICS,
        ANIMATION,
        UI,
        EDITOR,
        PRESENT,
        OTHERS,
        COUNT
    };

    constexpr std::size_t PROFILER_CATEGORY_COUNT = static_cast<std::size_t>(EProfilerCategory::COUNT);

    struct SProfilerRecord
    {
        std::uint32_t m_NameId = 0;
        int m_Parent = -1;
        float m_StartMs = 0.0f;
        float m_DurationMs = 0.0f;
        EProfilerCategory m_Category = EProfilerCategory::OTHERS;
        bool m_FromScript = false;
    };

    struct SProfilerCounters
    {
        int m_DrawCalls = 0;
        int m_TriangleCount = 0;
        int m_CulledTriangleCount = 0;
        int m_EntityCount = 0;
        int m_VisibleMeshCount = 0;
        int m_CulledMeshCount = 0;
        int m_ActiveLightCount = 0;
        float m_RamUsedMb = 0.0f;
        float m_RamPeakMb = 0.0f;
        float m_RamPrivateMb = 0.0f;
        float m_VramUsedMb = 0.0f;
        float m_VramBudgetMb = 0.0f;
    };

    struct SProfilerFrame
    {
        std::uint64_t m_Index = 0;
        float m_DurationMs = 0.0f;
        std::array<float, PROFILER_CATEGORY_COUNT> m_aCategoryMs = {};
        std::vector<SProfilerRecord> m_vSamples;
        int m_DroppedSampleCount = 0;
        SProfilerCounters m_Counters;
    };

    struct SProfilerNode
    {
        std::uint32_t m_NameId = 0;
        EProfilerCategory m_Category = EProfilerCategory::OTHERS;
        int m_Parent = -1;
        int m_CallCount = 0;
        float m_TotalMs = 0.0f;
        float m_SelfMs = 0.0f;
        std::vector<int> m_vChildren;
    };

    class CProfiler
    {
    public:
        static constexpr std::size_t MAX_FRAME_COUNT = 300;
        static constexpr std::size_t MAX_SAMPLE_COUNT = 8192;

        static CProfiler& Get();

        void SetRecording(bool recording)
        {
            m_RecordingRequested = recording;
        }
        bool IsRecording() const
        {
            return m_RecordingRequested;
        }
        bool IsCapturing() const
        {
            return m_Capturing;
        }

        void BeginFrame();
        void SetCounters(const SProfilerCounters& counters);
        void Clear();

        int BeginSample(std::string_view name, EProfilerCategory category);
        void EndSample(int sampleIndex);
        void BeginScriptSample(std::string_view name);
        void EndScriptSample();

        const std::deque<SProfilerFrame>& GetFrames() const
        {
            return m_Frames;
        }
        const SProfilerFrame* FindFrame(std::uint64_t index) const;
        const std::string& GetName(std::uint32_t nameId) const;

        static std::vector<SProfilerNode> BuildHierarchy(const SProfilerFrame& frame);
        static void ComputeCategoryTimes(SProfilerFrame& frame);

    private:
        struct SNameHash
        {
            using is_transparent = void;

            std::size_t operator()(std::string_view name) const
            {
                return std::hash<std::string_view>{}(name);
            }
        };

        float GetElapsedMs() const;
        std::uint32_t InternName(std::string_view name);
        void FinishFrame();
        void CloseSample();

        std::deque<SProfilerFrame> m_Frames;
        SProfilerFrame m_Current;
        std::vector<int> m_vOpenSamples;
        std::vector<std::string> m_vNames;
        std::unordered_map<std::string, std::uint32_t, SNameHash, std::equal_to<>> m_NameIds;
        std::chrono::steady_clock::time_point m_FrameStart = {};
        std::thread::id m_ThreadId;
        std::uint64_t m_NextFrameIndex = 0;
        bool m_RecordingRequested = false;
        bool m_Capturing = false;
    };

    struct SProfilerScope
    {
        SProfilerScope(std::string_view name, EProfilerCategory category)
            : m_SampleIndex(CProfiler::Get().BeginSample(name, category))
        {
        }
        ~SProfilerScope()
        {
            CProfiler::Get().EndSample(m_SampleIndex);
        }

        SProfilerScope(const SProfilerScope&) = delete;
        SProfilerScope& operator=(const SProfilerScope&) = delete;

        int m_SampleIndex = -1;
    };
} // quark

#endif // __ENGINE_PROFILER_H__
