#include "engine/update_checker.h"

#include "QuarkCore/QuarkCore.hpp"
#include "QuarkCore/QuarkNetwork.hpp"
#include "nlohmann/json.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace quark
{
    namespace
    {
        constexpr unsigned int REQUEST_TIMEOUT_MS = 10000;
        constexpr size_t MAX_RESPONSE_BYTES = 64 * 1024;

        void AppendQueryValue(std::string& url, std::string_view value)
        {
            for (const char c : value)
            {
                const bool unreserved = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                    c == '-' || c == '.' || c == '_' || c == '~';
                if (unreserved)
                {
                    url += c;
                    continue;
                }
                char aEncoded[4];
                std::snprintf(aEncoded, sizeof(aEncoded), "%%%02X", static_cast<unsigned char>(c));
                url += aEncoded;
            }
        }

        std::string_view Trim(std::string_view text)
        {
            while (!text.empty() && (text.front() == ' ' || text.front() == '\t'))
            {
                text.remove_prefix(1);
            }
            while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r'))
            {
                text.remove_suffix(1);
            }
            return text;
        }

        std::string StripInlineMarkdown(std::string_view text)
        {
            std::string result;
            result.reserve(text.size());
            for (size_t i = 0; i < text.size(); ++i)
            {
                const char c = text[i];
                if (c == '`' || ((c == '*' || c == '_') && i + 1 < text.size() && text[i + 1] == c))
                {
                    if (c != '`')
                    {
                        ++i;
                    }
                    continue;
                }
                if (c == ']' && i + 1 < text.size() && text[i + 1] == '(')
                {
                    const size_t close = text.find(')', i + 2);
                    if (close != std::string_view::npos)
                    {
                        i = close;
                        continue;
                    }
                }
                if (c == '[' && text.find("](", i) != std::string_view::npos)
                {
                    continue;
                }
                result += c;
            }
            return result;
        }

        std::string StringField(const nlohmann::json& json, const char* pKey)
        {
            const auto it = json.find(pKey);
            return it != json.end() && it->is_string() ? it->get<std::string>() : std::string();
        }
    } // anonymous

    CUpdateChecker::~CUpdateChecker()
    {
        Unload();
    }

    void CUpdateChecker::Start(std::string_view apiUrl, std::string_view currentVersion, std::string_view currentBuild,
                               std::string_view platform)
    {
        if (m_State != EUpdateCheckState::IDLE)
        {
            return;
        }

        const std::string url = BuildRequestUrl(apiUrl, currentVersion, currentBuild, platform);
        const HttpHeader aHeaders[] = { { "Accept", "application/json" } };
        HttpRequest request = {};
        request.url = url.c_str();
        request.headers = aHeaders;
        request.headerCount = 1;
        request.timeoutMs = REQUEST_TIMEOUT_MS;
        request.maxResponseBytes = MAX_RESPONSE_BYTES;

        m_Info = {};
        m_Info.m_CurrentVersion = std::string(currentVersion);
        m_Info.m_CurrentBuild = std::string(currentBuild);
        m_pRequest = SendHttpRequestAsync(&request);
        m_State = m_pRequest ? EUpdateCheckState::RUNNING : EUpdateCheckState::FAILED;
    }

    EUpdateCheckState CUpdateChecker::Poll()
    {
        if (m_State != EUpdateCheckState::RUNNING || !m_pRequest)
        {
            return m_State;
        }

        const NetworkRequestState requestState = GetHttpRequestState(m_pRequest);
        if (requestState == NETWORK_REQUEST_PENDING || requestState == NETWORK_REQUEST_RUNNING)
        {
            return m_State;
        }

        m_State = EUpdateCheckState::FAILED;
        HttpResponse response = {};
        if (requestState == NETWORK_REQUEST_COMPLETED && TryGetHttpResponse(m_pRequest, &response) &&
            response.statusCode == 200 && response.body)
        {
            const std::string_view body(reinterpret_cast<const char*>(response.body), response.bodySize);
            if (std::optional<SUpdateInfo> info = ParseResponse(body))
            {
                if (info->m_CurrentVersion.empty())
                {
                    info->m_CurrentVersion = m_Info.m_CurrentVersion;
                }
                if (info->m_CurrentBuild.empty())
                {
                    info->m_CurrentBuild = m_Info.m_CurrentBuild;
                }
                m_Info = std::move(*info);
                m_State =
                    m_Info.m_UpdateAvailable ? EUpdateCheckState::UPDATE_AVAILABLE : EUpdateCheckState::UP_TO_DATE;
            }
        }
        else if (requestState == NETWORK_REQUEST_FAILED)
        {
            const char* pError = GetHttpRequestError(m_pRequest);
            TraceLog(LogLevel::Warn, "UPDATE",
                     TextFormat("Update check failed: %s", pError ? pError : "unknown error"));
        }

        UnloadHttpRequest(m_pRequest);
        m_pRequest = nullptr;
        return m_State;
    }

    void CUpdateChecker::Unload()
    {
        if (m_pRequest)
        {
            UnloadHttpRequest(m_pRequest);
            m_pRequest = nullptr;
        }
        if (m_State == EUpdateCheckState::RUNNING)
        {
            m_State = EUpdateCheckState::FAILED;
        }
    }

    std::string CUpdateChecker::ApiUrl()
    {
        const char* pOverride = std::getenv("QUARK_API_URL");
        return pOverride && *pOverride ? std::string(pOverride) : std::string(DEFAULT_API_URL);
    }

    const char* CUpdateChecker::CurrentPlatform()
    {
#if defined(_WIN32)
        return "windows";
#elif defined(__APPLE__)
        return "macos";
#else
        return "linux";
#endif
    }

    std::string CUpdateChecker::BuildRequestUrl(std::string_view apiUrl, std::string_view currentVersion,
                                                std::string_view currentBuild, std::string_view platform)
    {
        std::string url(apiUrl);
        while (!url.empty() && url.back() == '/')
        {
            url.pop_back();
        }
        url += "/api/v1/version/check?version=";
        AppendQueryValue(url, currentVersion);
        if (!currentBuild.empty() && currentBuild != "unknown")
        {
            url += "&build=";
            AppendQueryValue(url, currentBuild);
        }
        if (!platform.empty())
        {
            url += "&platform=";
            AppendQueryValue(url, platform);
        }
        return url;
    }

    std::optional<SUpdateInfo> CUpdateChecker::ParseResponse(std::string_view body)
    {
        const nlohmann::json json = nlohmann::json::parse(body.begin(), body.end(), nullptr, false);
        if (!json.is_object())
        {
            return std::nullopt;
        }
        const auto updateIt = json.find("updateAvailable");
        if (updateIt == json.end() || !updateIt->is_boolean())
        {
            return std::nullopt;
        }

        SUpdateInfo info;
        info.m_UpdateAvailable = updateIt->get<bool>();
        info.m_CurrentVersion = StringField(json, "current");
        info.m_CurrentBuild = StringField(json, "currentBuild");
        info.m_LatestVersion = StringField(json, "latest");
        info.m_LatestBuild = StringField(json, "latestBuild");
        info.m_ReleaseUrl = StringField(json, "releaseUrl");
        info.m_DownloadUrl = StringField(json, "downloadUrl");
        info.m_vChangelog = ParseChangelog(StringField(json, "changelog"));
        if (info.m_UpdateAvailable && info.m_LatestVersion.empty())
        {
            return std::nullopt;
        }
        return info;
    }

    std::vector<SChangelogLine> CUpdateChecker::ParseChangelog(std::string_view markdown)
    {
        std::vector<SChangelogLine> vLines;
        size_t start = 0;
        while (start <= markdown.size())
        {
            const size_t end = std::min(markdown.find('\n', start), markdown.size());
            std::string_view line = Trim(markdown.substr(start, end - start));
            start = end + 1;

            SChangelogLine entry;
            if (line.empty())
            {
                if (vLines.empty() || vLines.back().m_Kind == EChangelogLineKind::BLANK)
                {
                    continue;
                }
                entry.m_Kind = EChangelogLineKind::BLANK;
                vLines.push_back(entry);
                continue;
            }
            if (line.front() == '#')
            {
                line.remove_prefix(std::min(line.find_first_not_of('#'), line.size()));
                entry.m_Kind = EChangelogLineKind::HEADING;
            }
            else if (line.size() > 1 && (line[0] == '*' || line[0] == '-' || line[0] == '+') && line[1] == ' ')
            {
                line.remove_prefix(2);
                entry.m_Kind = EChangelogLineKind::BULLET;
            }
            entry.m_Text = StripInlineMarkdown(Trim(line));
            if (entry.m_Text.empty())
            {
                continue;
            }
            vLines.push_back(std::move(entry));
        }
        while (!vLines.empty() && vLines.back().m_Kind == EChangelogLineKind::BLANK)
        {
            vLines.pop_back();
        }
        return vLines;
    }
} // quark
