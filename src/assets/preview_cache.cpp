#include "assets/preview_cache.h"

CPreviewCache::~CPreviewCache() = default;

void CPreviewCache::UnloadAll(std::unordered_map<std::string, RenderTexture2D>& previews)
{
    for (auto& pair : previews)
    {
        if (pair.second.id == 0)
        {
            continue;
        }
        UnloadRenderTexture(pair.second);
    }
    previews.clear();
}

void CPreviewCache::Unload()
{
    UnloadAll(m_ModelPreviews);
    UnloadAll(m_MaterialPreviews);

    if (m_IconFile.id != 0)
    {
        UnloadTexture(m_IconFile);
    }
    if (m_IconFolder.id != 0)
    {
        UnloadTexture(m_IconFolder);
    }
    if (m_IconFullFolder.id != 0)
    {
        UnloadTexture(m_IconFullFolder);
    }

    m_IconFile = { 0 };
    m_IconFolder = { 0 };
    m_IconFullFolder = { 0 };
}

bool CPreviewCache::BeginPreview(const std::string& cacheKey, int frame)
{
    if (frame == m_LastPreviewFrame || !m_StartedPreviews.insert(cacheKey).second)
    {
        return false;
    }
    m_LastPreviewFrame = frame;
    return true;
}

bool CPreviewCache::HasModelPreview(const std::string& cacheKey) const
{
    const auto it = m_ModelPreviews.find(cacheKey);
    return it != m_ModelPreviews.end() && it->second.id != 0;
}

Texture CPreviewCache::ModelPreview(const std::string& cacheKey) const
{
    const auto it = m_ModelPreviews.find(cacheKey);
    if (it == m_ModelPreviews.end())
    {
        return { 0 };
    }
    return it->second.texture;
}

void CPreviewCache::StoreModelPreview(const std::string& cacheKey, RenderTexture2D renderTexture)
{
    if (renderTexture.id == 0)
    {
        return;
    }
    RenderTexture2D& preview = m_ModelPreviews[cacheKey];
    if (preview.id != 0)
    {
        UnloadRenderTexture(preview);
    }
    preview = renderTexture;
}

void CPreviewCache::InvalidateModelPreviews()
{
    UnloadAll(m_ModelPreviews);
    m_StartedPreviews.clear();
}

bool CPreviewCache::HasMaterialPreview(const std::string& materialPath) const
{
    const auto it = m_MaterialPreviews.find(materialPath);
    return it != m_MaterialPreviews.end() && it->second.id != 0;
}

Texture CPreviewCache::MaterialPreview(const std::string& materialPath) const
{
    const auto it = m_MaterialPreviews.find(materialPath);
    if (it == m_MaterialPreviews.end())
    {
        return { 0 };
    }
    return it->second.texture;
}

void CPreviewCache::StoreMaterialPreview(const std::string& materialPath, RenderTexture2D renderTexture)
{
    if (renderTexture.id == 0)
    {
        return;
    }
    RenderTexture2D& preview = m_MaterialPreviews[materialPath];
    if (preview.id != 0)
    {
        UnloadRenderTexture(preview);
    }
    preview = renderTexture;
}

void CPreviewCache::InvalidateMaterialPreviews()
{
    UnloadAll(m_MaterialPreviews);
    m_StartedPreviews.clear();
}

void CPreviewCache::EnsureIcons()
{
    if (m_IconFile.id == 0)
    {
        m_IconFile = LoadTexture("assets/img/file.png");
    }
    if (m_IconFolder.id == 0)
    {
        m_IconFolder = LoadTexture("assets/img/folder.png");
    }
    if (m_IconFullFolder.id == 0)
    {
        m_IconFullFolder = LoadTexture("assets/img/full_folder.png");
    }
}
