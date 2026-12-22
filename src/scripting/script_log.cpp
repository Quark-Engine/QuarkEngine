#include "scripting/script_log.h"

#include "QuarkCore/QuarkCore.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace quark::script
{
    void CScriptLog::Add(SScriptLogEntry entry, bool emitToTraceLog)
    {
        static thread_local bool s_InLogMessage = false;
        if (s_InLogMessage)
        {
            return;
        }
        s_InLogMessage = true;

        const EScriptLogLevel level = entry.m_Level;
        const std::string message = emitToTraceLog ? entry.m_Message : std::string();
        {
            std::lock_guard<std::mutex> lock(m_Mutex);
            entry.m_Id = m_NextId++;
            m_Entries.push_back(std::move(entry));
            while (m_Entries.size() > m_Limit)
            {
                m_Entries.pop_front();
            }
        }

        if (emitToTraceLog)
        {
            LogLevel coreLevel = LogLevel::Info;
            if (level == EScriptLogLevel::WARNING)
            {
                coreLevel = LogLevel::Warn;
            }
            else if (level == EScriptLogLevel::ERR)
            {
                coreLevel = LogLevel::Error;
            }
            TraceLog(coreLevel, "SCRIPT", message.c_str());
        }

        s_InLogMessage = false;
    }

    std::vector<SScriptLogEntry> CScriptLog::GetEntries() const
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        return std::vector<SScriptLogEntry>(m_Entries.begin(), m_Entries.end());
    }

    std::uint64_t CScriptLog::CopyAfter(std::uint64_t lastId, std::vector<SScriptLogEntry>& vOut) const
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        auto it = std::upper_bound(m_Entries.begin(), m_Entries.end(), lastId,
                                   [](std::uint64_t id, const SScriptLogEntry& entry)
                                   {
                                       return id < entry.m_Id;
                                   });
        vOut.insert(vOut.end(), it, m_Entries.end());
        return m_Epoch;
    }

    void CScriptLog::Clear()
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_Entries.clear();
        ++m_Epoch;
    }

    void CScriptLog::SetLimit(size_t limit)
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_Limit = std::max<size_t>(limit, 1);
        while (m_Entries.size() > m_Limit)
        {
            m_Entries.pop_front();
        }
    }

    size_t CScriptLog::GetLimit() const
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        return m_Limit;
    }
} // quark::script
