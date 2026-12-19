#ifndef __UPDATE_CHECKER_H__
#define __UPDATE_CHECKER_H__

#include <optional>
#include <string>
#include <string_view>
#include <vector>

struct NetworkRequestHandle;

namespace quark
{
    enum class EUpdateCheckState
    {
        IDLE,
        RUNNING,
        UP_TO_DATE,
        UPDATE_AVAILABLE,
        FAILED,
    };

    enum class EChangelogLineKind
    {
        HEADING,
        BULLET,
        TEXT,
        BLANK,
    };

    struct SChangelogLine
    {
        EChangelogLineKind m_Kind = EChangelogLineKind::TEXT;
        std::string m_Text;
    };

    struct SUpdateInfo
    {
        std::string m_CurrentVersion;
        std::string m_CurrentBuild;
        std::string m_LatestVersion;
        std::string m_LatestBuild;
        std::string m_ReleaseUrl;
        std::string m_DownloadUrl;
        std::vector<SChangelogLine> m_vChangelog;
        bool m_UpdateAvailable = false;
    };

    class CUpdateChecker
    {
    public:
        static constexpr const char* DEFAULT_API_URL = "https://quarkapi.quarkengine.workers.dev";

        CUpdateChecker() = default;
        ~CUpdateChecker();

        CUpdateChecker(const CUpdateChecker&) = delete;
        CUpdateChecker& operator=(const CUpdateChecker&) = delete;

        void Start(std::string_view apiUrl, std::string_view currentVersion, std::string_view currentBuild,
                   std::string_view platform);

        EUpdateCheckState Poll();

        EUpdateCheckState State() const
        {
            return m_State;
        }

        const SUpdateInfo& Info() const
        {
            return m_Info;
        }

        void Unload();

        static std::string ApiUrl();

        static const char* CurrentPlatform();

        static std::string BuildRequestUrl(std::string_view apiUrl, std::string_view currentVersion,
                                           std::string_view currentBuild, std::string_view platform);

        static std::optional<SUpdateInfo> ParseResponse(std::string_view body);

        static std::vector<SChangelogLine> ParseChangelog(std::string_view markdown);

    private:
        NetworkRequestHandle* m_pRequest = nullptr;
        EUpdateCheckState m_State = EUpdateCheckState::IDLE;
        SUpdateInfo m_Info;
    };
} // quark

#endif // __UPDATE_CHECKER_H__
