#ifndef __ENGINE_LOG_LEVEL_H__
#define __ENGINE_LOG_LEVEL_H__

#include "QuarkCore/QuarkCore.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string>

namespace quark
{
    inline LogLevel DefaultLogLevel()
    {
#ifdef NDEBUG
        return LogLevel::Info;
#else
        return LogLevel::Trace;
#endif
    }

    inline bool ParseLogLevel(std::string text, LogLevel& outLevel)
    {
        std::transform(text.begin(), text.end(), text.begin(),
                       [](unsigned char character)
                       {
                           return static_cast<char>(std::tolower(character));
                       });
        if (text == "trace")
        {
            outLevel = LogLevel::Trace;
        }
        else if (text == "info")
        {
            outLevel = LogLevel::Info;
        }
        else if (text == "warn")
        {
            outLevel = LogLevel::Warn;
        }
        else if (text == "error")
        {
            outLevel = LogLevel::Error;
        }
        else if (text == "none")
        {
            outLevel = LogLevel::None;
        }
        else
        {
            return false;
        }
        return true;
    }

    inline void ApplyLogLevel(const std::string& requestedLevel)
    {
        std::string levelText = requestedLevel;
        if (levelText.empty())
        {
            const char* pEnvironmentLevel = std::getenv("QUARK_LOG_LEVEL");
            levelText = pEnvironmentLevel ? pEnvironmentLevel : "";
        }

        LogLevel level = DefaultLogLevel();
        const bool parsed = levelText.empty() || ParseLogLevel(levelText, level);
        SetLogLevel(level);
        if (!parsed)
        {
            TraceLog(LogLevel::Warn, "LOG",
                     TextFormat("Unknown log level '%s', expected trace|info|warn|error|none", levelText.c_str()));
        }
    }
} // quark

#endif // __ENGINE_LOG_LEVEL_H__
