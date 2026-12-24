#ifndef __ASSETS_ASSET_REFERENCES_H__
#define __ASSETS_ASSET_REFERENCES_H__

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

struct SAssetMention
{
    std::filesystem::path m_File;
    int m_Line = 0;
};

struct SAssetReferenceUpdate
{
    std::vector<std::filesystem::path> m_vUpdatedFiles;
    std::vector<std::filesystem::path> m_vFailedFiles;
    std::vector<SAssetMention> m_vScriptMentions;
};

class CAssetReferences
{
public:
    CAssetReferences(const std::filesystem::path& projectRoot, const std::filesystem::path& from,
                     const std::filesystem::path& to);

    bool UpdatePath(std::filesystem::path& path) const;
    bool UpdateReference(std::string& reference) const;
    bool UpdateDocument(std::string& document) const;
    SAssetReferenceUpdate UpdateProject() const;

    static std::vector<std::filesystem::path> FindUsages(const std::filesystem::path& projectRoot,
                                                         const std::filesystem::path& asset);

private:
    std::vector<std::filesystem::path> CollectFiles() const;
    std::optional<std::string> MapPath(const std::filesystem::path& path) const;
    std::filesystem::path GetPreviousPath(const std::filesystem::path& path) const;
    bool UpdateRelativeReference(std::string& reference, const std::filesystem::path& file) const;
    bool UpdateFileText(std::string& text, const std::filesystem::path& file) const;
    bool UpdateModelText(std::string& text, const std::filesystem::path& file) const;
    bool UpdateScriptText(std::string& text, const std::filesystem::path& file) const;
    void FindScriptMentions(const std::string& text, const std::filesystem::path& file,
                            std::vector<SAssetMention>& vOutMentions) const;

    std::filesystem::path m_ProjectRoot;
    std::filesystem::path m_ResourceRoot;
    std::filesystem::path m_From;
    std::filesystem::path m_To;
    std::string m_FromKey;
    std::string m_ToKey;
    std::string m_FromName;
};

#endif // __ASSETS_ASSET_REFERENCES_H__
