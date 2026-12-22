#ifndef __SCRIPTING_SCRIPT_LOG_H__
#define __SCRIPTING_SCRIPT_LOG_H__

#include "scripting/script_debug_info.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace quark::script
{
    enum class EScriptLogLevel
    {
        INFO = 0,
        WARNING = 1,
        ERR = 2
    };

    struct SScriptLogEntry
    {
        EScriptLogLevel m_Level = EScriptLogLevel::INFO;
        std::string m_Message;
        double m_Timestamp = 0.0;
        std::uint64_t m_Id = 0;
        std::string m_SourceFile;
        int m_SourceLine = 0;
        int m_EntityId = -1;
        std::string m_EntityName;
        std::string m_ScriptName;
        std::string m_Callback;
        std::shared_ptr<CScriptStackTrace> m_pStackTrace;
    };

    class CScriptLog
    {
    public:
        CScriptLog() = default;

        CScriptLog(const CScriptLog&) = delete;
        CScriptLog& operator=(const CScriptLog&) = delete;

        void Add(SScriptLogEntry entry, bool emitToTraceLog);
        std::vector<SScriptLogEntry> GetEntries() const;
        std::uint64_t CopyAfter(std::uint64_t lastId, std::vector<SScriptLogEntry>& vOut) const;
        void Clear();
        void SetLimit(size_t limit);
        size_t GetLimit() const;

    private:
        std::deque<SScriptLogEntry> m_Entries;
        mutable std::mutex m_Mutex;
        std::uint64_t m_NextId = 1;
        std::uint64_t m_Epoch = 0;
        size_t m_Limit = 2000;
    };
} // quark::script

#endif // __SCRIPTING_SCRIPT_LOG_H__
