#include "test_harness.h"

#include "engine/update_checker.h"

using quark::CUpdateChecker;

TEST(update_checker, request_url_encodes_version_and_platform)
{
    CHECK(CUpdateChecker::BuildRequestUrl("https://api.example.dev", "v1.0.3-beta", "", "windows") ==
          "https://api.example.dev/api/v1/version/check?version=v1.0.3-beta&platform=windows");
    CHECK(CUpdateChecker::BuildRequestUrl("https://api.example.dev//", "v2.0.0+build 7", "unknown", "") ==
          "https://api.example.dev/api/v1/version/check?version=v2.0.0%2Bbuild%207");
    CHECK(CUpdateChecker::BuildRequestUrl("https://api.example.dev", "v1.0.2-LTS", "e512031", "linux") ==
          "https://api.example.dev/api/v1/version/check?version=v1.0.2-LTS&build=e512031&platform=linux");
}

TEST(update_checker, parses_available_update)
{
    const auto info = CUpdateChecker::ParseResponse(
        R"({"current":"v1.0.1","latest":"v1.0.2","updateAvailable":true,)"
        R"("releaseUrl":"https://example.dev/r","downloadUrl":"https://example.dev/d.zip","publishedAt":"x",)"
        R"("changelog":"## Changelog\n* Add tilemaps"})");
    CHECK(info.has_value());
    CHECK(info->m_UpdateAvailable);
    CHECK(info->m_CurrentVersion == "v1.0.1");
    CHECK(info->m_LatestVersion == "v1.0.2");
    CHECK(info->m_ReleaseUrl == "https://example.dev/r");
    CHECK(info->m_DownloadUrl == "https://example.dev/d.zip");
    CHECK(info->m_vChangelog.size() == 2);
    CHECK(info->m_vChangelog[1].m_Text == "Add tilemaps");
}

TEST(update_checker, parses_up_to_date_with_null_fields)
{
    const auto info = CUpdateChecker::ParseResponse(
        R"({"current":"v1.0.3-beta","latest":null,"updateAvailable":false,"releaseUrl":null,"downloadUrl":null})");
    CHECK(info.has_value());
    CHECK(!info->m_UpdateAvailable);
    CHECK(info->m_LatestVersion.empty());
    CHECK(info->m_DownloadUrl.empty());
}

TEST(update_checker, parses_lts_build_update)
{
    const auto info = CUpdateChecker::ParseResponse(
        R"({"current":"v1.0.2-LTS","currentBuild":"0685f73","latest":"v1.0.2","latestBuild":"e512031",)"
        R"("updateAvailable":true,"releaseUrl":"https://example.dev/r","downloadUrl":null,"changelog":""})");
    CHECK(info.has_value());
    CHECK(info->m_UpdateAvailable);
    CHECK(info->m_CurrentBuild == "0685f73");
    CHECK(info->m_LatestVersion == "v1.0.2");
    CHECK(info->m_LatestBuild == "e512031");
    CHECK(info->m_vChangelog.empty());
}

TEST(update_checker, rejects_invalid_responses)
{
    CHECK(!CUpdateChecker::ParseResponse("").has_value());
    CHECK(!CUpdateChecker::ParseResponse("not json").has_value());
    CHECK(!CUpdateChecker::ParseResponse(R"({"error":"Not Found"})").has_value());
    CHECK(!CUpdateChecker::ParseResponse(R"({"updateAvailable":"yes"})").has_value());
    CHECK(!CUpdateChecker::ParseResponse(R"({"updateAvailable":true})").has_value());
    CHECK(!CUpdateChecker::ParseResponse("[]").has_value());
}

TEST(update_checker, platform_is_known)
{
    const std::string platform = CUpdateChecker::CurrentPlatform();
    CHECK(platform == "windows" || platform == "linux" || platform == "macos");
}

TEST(update_checker, changelog_splits_headings_bullets_and_text)
{
    using quark::EChangelogLineKind;
    const auto vLines = CUpdateChecker::ParseChangelog(
        "\n## Changelog\r\n\r\n\r\nFocused on **fixes** and `tools`.\n\n* Add [orbit camera](https://x.dev/1)\n- Fix "
        "Save As\n\n\n");
    CHECK(vLines.size() == 6);
    CHECK(vLines[0].m_Kind == EChangelogLineKind::HEADING && vLines[0].m_Text == "Changelog");
    CHECK(vLines[1].m_Kind == EChangelogLineKind::BLANK);
    CHECK(vLines[2].m_Kind == EChangelogLineKind::TEXT && vLines[2].m_Text == "Focused on fixes and tools.");
    CHECK(vLines[3].m_Kind == EChangelogLineKind::BLANK);
    CHECK(vLines[4].m_Kind == EChangelogLineKind::BULLET && vLines[4].m_Text == "Add orbit camera");
    CHECK(vLines[5].m_Kind == EChangelogLineKind::BULLET && vLines[5].m_Text == "Fix Save As");
}
