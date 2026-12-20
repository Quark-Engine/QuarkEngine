#ifndef __VERSION_H__
#define __VERSION_H__

#include <string_view>

static inline constexpr const char* QUARK_ENGINE_VERSION = "v1.0.4-beta";

#ifndef QUARK_ENGINE_BUILD
#define QUARK_ENGINE_BUILD "unknown"
#endif

#ifndef QUARK_ENGINE_BUILD_DATE
#define QUARK_ENGINE_BUILD_DATE "unknown"
#endif

static inline constexpr const char* QUARK_ENGINE_BUILD_NUMBER = QUARK_ENGINE_BUILD;
static inline constexpr const char* QUARK_ENGINE_BUILD_DATE_STRING = QUARK_ENGINE_BUILD_DATE;

namespace quark
{
    constexpr bool IsBetaVersion(std::string_view version)
    {
        constexpr std::string_view BETA = "beta";
        for (size_t start = 0; start + BETA.size() <= version.size(); ++start)
        {
            bool matches = true;
            for (size_t i = 0; i < BETA.size() && matches; ++i)
            {
                const char c = version[start + i];
                matches = (c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c) == BETA[i];
            }
            if (matches)
            {
                return true;
            }
        }
        return false;
    }
} // quark

#endif // __VERSION_H__
