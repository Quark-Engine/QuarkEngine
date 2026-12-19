#ifndef __UPDATE_NOTICE_H__
#define __UPDATE_NOTICE_H__

#include "engine/update_checker.h"

#include <string>

class CPreferences;

class CUpdateNotice
{
public:
    void Start(const CPreferences& preferences);
    void Poll();

    bool HasUpdate(const CPreferences& preferences) const;
    bool IsBannerVisible(const CPreferences& preferences) const;

    void Dismiss();
    void Skip(CPreferences& preferences);

    const quark::SUpdateInfo& Info() const
    {
        return m_Checker.Info();
    }

    bool IsBuildUpdate() const;
    std::string CurrentLabel() const;
    std::string LatestLabel() const;

    const std::string& DownloadUrl() const;
    void OpenDownload() const;
    void OpenReleasePage() const;

    void OpenChangelog();
    void DrawChangelogPopup();

private:
    quark::CUpdateChecker m_Checker;
    bool m_Dismissed = false;
    bool m_OpenChangelog = false;
};

#endif // __UPDATE_NOTICE_H__
