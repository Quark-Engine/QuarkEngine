#ifndef __ASSETS_PREVIEW_CACHE_H__
#define __ASSETS_PREVIEW_CACHE_H__
#include "QuarkCore/QuarkCore.hpp"

#include <string>
#include <unordered_map>
#include <unordered_set>

class CPreviewCache
{
public:
    CPreviewCache() = default;
    ~CPreviewCache();

    CPreviewCache(const CPreviewCache&) = delete;
    CPreviewCache& operator=(const CPreviewCache&) = delete;

    void Unload();

    bool BeginPreview(const std::string& cacheKey, int frame);

    bool HasModelPreview(const std::string& cacheKey) const;
    Texture ModelPreview(const std::string& cacheKey) const;
    void StoreModelPreview(const std::string& cacheKey, RenderTexture2D renderTexture);

    void InvalidateModelPreviews();

    bool HasMaterialPreview(const std::string& materialPath) const;
    Texture MaterialPreview(const std::string& materialPath) const;
    void StoreMaterialPreview(const std::string& materialPath, RenderTexture2D renderTexture);

    void InvalidateMaterialPreviews();

    void EnsureIcons();

    const Texture& IconFile() const
    {
        return m_IconFile;
    }
    const Texture& IconFolder() const
    {
        return m_IconFolder;
    }
    const Texture& IconFullFolder() const
    {
        return m_IconFullFolder;
    }

private:
    static void UnloadAll(std::unordered_map<std::string, RenderTexture2D>& previews);

    std::unordered_map<std::string, RenderTexture2D> m_ModelPreviews;
    std::unordered_map<std::string, RenderTexture2D> m_MaterialPreviews;

    std::unordered_set<std::string> m_StartedPreviews;
    int m_LastPreviewFrame = -1;

    Texture m_IconFile = { 0 };
    Texture m_IconFolder = { 0 };
    Texture m_IconFullFolder = { 0 };
};

#endif // __ASSETS_PREVIEW_CACHE_H__
