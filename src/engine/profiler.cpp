#include "engine/profiler.h"

#include <algorithm>
#include <utility>

namespace quark
{
    CProfiler& CProfiler::Get()
    {
        static CProfiler s_Instance;
        return s_Instance;
    }

    void CProfiler::BeginFrame()
    {
        if (m_Capturing)
        {
            FinishFrame();
        }
        m_Capturing = m_RecordingRequested;
        if (!m_Capturing)
        {
            return;
        }
        m_ThreadId = std::this_thread::get_id();
        m_Current.m_Index = m_NextFrameIndex++;
        m_Current.m_DurationMs = 0.0f;
        m_Current.m_DroppedSampleCount = 0;
        m_Current.m_Counters = {};
        m_Current.m_vSamples.clear();
        m_vOpenSamples.clear();
        m_FrameStart = std::chrono::steady_clock::now();
    }

    void CProfiler::FinishFrame()
    {
        while (!m_vOpenSamples.empty())
        {
            CloseSample();
        }
        m_Current.m_DurationMs = GetElapsedMs();
        ComputeCategoryTimes(m_Current);
        SProfilerFrame reused;
        if (m_Frames.size() >= MAX_FRAME_COUNT)
        {
            reused = std::move(m_Frames.front());
            m_Frames.pop_front();
        }
        m_Frames.push_back(std::move(m_Current));
        m_Current = std::move(reused);
    }

    void CProfiler::SetCounters(const SProfilerCounters& counters)
    {
        if (m_Capturing)
        {
            m_Current.m_Counters = counters;
        }
    }

    void CProfiler::Clear()
    {
        m_Frames.clear();
    }

    float CProfiler::GetElapsedMs() const
    {
        return std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - m_FrameStart).count();
    }

    std::uint32_t CProfiler::InternName(std::string_view name)
    {
        if (const auto it = m_NameIds.find(name); it != m_NameIds.end())
        {
            return it->second;
        }
        const auto nameId = static_cast<std::uint32_t>(m_vNames.size());
        m_vNames.emplace_back(name);
        m_NameIds.emplace(std::string(name), nameId);
        return nameId;
    }

    int CProfiler::BeginSample(std::string_view name, EProfilerCategory category)
    {
        if (!m_Capturing || std::this_thread::get_id() != m_ThreadId)
        {
            return -1;
        }
        if (m_Current.m_vSamples.size() >= MAX_SAMPLE_COUNT)
        {
            ++m_Current.m_DroppedSampleCount;
            return -1;
        }
        const int sampleIndex = static_cast<int>(m_Current.m_vSamples.size());
        SProfilerRecord sample;
        sample.m_NameId = InternName(name);
        sample.m_Parent = m_vOpenSamples.empty() ? -1 : m_vOpenSamples.back();
        sample.m_Category = category;
        sample.m_StartMs = GetElapsedMs();
        m_Current.m_vSamples.push_back(sample);
        m_vOpenSamples.push_back(sampleIndex);
        return sampleIndex;
    }

    void CProfiler::CloseSample()
    {
        SProfilerRecord& sample = m_Current.m_vSamples[static_cast<std::size_t>(m_vOpenSamples.back())];
        sample.m_DurationMs = GetElapsedMs() - sample.m_StartMs;
        m_vOpenSamples.pop_back();
    }

    void CProfiler::EndSample(int sampleIndex)
    {
        if (sampleIndex < 0 || !m_Capturing || std::this_thread::get_id() != m_ThreadId ||
            std::ranges::find(m_vOpenSamples, sampleIndex) == m_vOpenSamples.end())
        {
            return;
        }
        while (m_vOpenSamples.back() != sampleIndex)
        {
            CloseSample();
        }
        CloseSample();
    }

    void CProfiler::BeginScriptSample(std::string_view name)
    {
        const int sampleIndex = BeginSample(name, EProfilerCategory::SCRIPTS);
        if (sampleIndex >= 0)
        {
            m_Current.m_vSamples[static_cast<std::size_t>(sampleIndex)].m_FromScript = true;
        }
    }

    void CProfiler::EndScriptSample()
    {
        if (!m_Capturing || std::this_thread::get_id() != m_ThreadId || m_vOpenSamples.empty())
        {
            return;
        }
        if (m_Current.m_vSamples[static_cast<std::size_t>(m_vOpenSamples.back())].m_FromScript)
        {
            CloseSample();
        }
    }

    const SProfilerFrame* CProfiler::FindFrame(std::uint64_t index) const
    {
        const auto it = std::ranges::lower_bound(m_Frames, index, {}, &SProfilerFrame::m_Index);
        return it != m_Frames.end() && it->m_Index == index ? &*it : nullptr;
    }

    const std::string& CProfiler::GetName(std::uint32_t nameId) const
    {
        static const std::string s_Empty;
        return nameId < m_vNames.size() ? m_vNames[nameId] : s_Empty;
    }

    void CProfiler::ComputeCategoryTimes(SProfilerFrame& frame)
    {
        frame.m_aCategoryMs = {};
        float unmeasured = frame.m_DurationMs;
        for (const SProfilerRecord& sample : frame.m_vSamples)
        {
            frame.m_aCategoryMs[static_cast<std::size_t>(sample.m_Category)] += sample.m_DurationMs;
            if (sample.m_Parent < 0)
            {
                unmeasured -= sample.m_DurationMs;
                continue;
            }
            const EProfilerCategory parentCategory =
                frame.m_vSamples[static_cast<std::size_t>(sample.m_Parent)].m_Category;
            frame.m_aCategoryMs[static_cast<std::size_t>(parentCategory)] -= sample.m_DurationMs;
        }
        frame.m_aCategoryMs[static_cast<std::size_t>(EProfilerCategory::OTHERS)] += unmeasured;
        for (float& categoryMs : frame.m_aCategoryMs)
        {
            categoryMs = std::max(0.0f, categoryMs);
        }
    }

    std::vector<SProfilerNode> CProfiler::BuildHierarchy(const SProfilerFrame& frame)
    {
        std::vector<SProfilerNode> vNodes(1);
        vNodes[0].m_CallCount = 1;
        vNodes[0].m_TotalMs = frame.m_DurationMs;
        vNodes[0].m_SelfMs = frame.m_DurationMs;
        std::vector<int> vSampleNodes(frame.m_vSamples.size(), 0);
        for (std::size_t i = 0; i < frame.m_vSamples.size(); ++i)
        {
            const SProfilerRecord& sample = frame.m_vSamples[i];
            const int parentIndex = sample.m_Parent < 0 ? 0 : vSampleNodes[static_cast<std::size_t>(sample.m_Parent)];
            int nodeIndex = -1;
            for (const int childIndex : vNodes[static_cast<std::size_t>(parentIndex)].m_vChildren)
            {
                if (vNodes[static_cast<std::size_t>(childIndex)].m_NameId == sample.m_NameId)
                {
                    nodeIndex = childIndex;
                    break;
                }
            }
            if (nodeIndex < 0)
            {
                nodeIndex = static_cast<int>(vNodes.size());
                SProfilerNode node;
                node.m_NameId = sample.m_NameId;
                node.m_Category = sample.m_Category;
                node.m_Parent = parentIndex;
                vNodes.push_back(std::move(node));
                vNodes[static_cast<std::size_t>(parentIndex)].m_vChildren.push_back(nodeIndex);
            }
            vSampleNodes[i] = nodeIndex;
            SProfilerNode& node = vNodes[static_cast<std::size_t>(nodeIndex)];
            ++node.m_CallCount;
            node.m_TotalMs += sample.m_DurationMs;
            node.m_SelfMs += sample.m_DurationMs;
            vNodes[static_cast<std::size_t>(parentIndex)].m_SelfMs -= sample.m_DurationMs;
        }
        for (SProfilerNode& node : vNodes)
        {
            node.m_SelfMs = std::max(0.0f, node.m_SelfMs);
        }
        return vNodes;
    }
} // quark
