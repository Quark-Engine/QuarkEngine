#ifndef __ASSETS_TEXTURE_METADATA_STORE_H__
#define __ASSETS_TEXTURE_METADATA_STORE_H__

#include "QuarkCore/QuarkCore.hpp"

#include <filesystem>
#include <string>

struct STextureMeta
{
    std::string m_Guid;
    int m_MipMapMode = 0;
    bool m_EnableMipMap = false;
    bool m_SrgbTexture = true;
    bool m_IsReadable = false;
    int m_FilterMode = 0;
    int m_WrapU = 1;
    int m_WrapV = 1;
    int m_MaxTextureSize = 2048;
    int m_CompressionQuality = 50;
    int m_SpriteMode = 1;
    int m_TextureType = 8;
    bool m_AlphaIsTransparency = true;
};

class CTextureMetadataStore
{
public:
    static bool IsImageFile(const std::filesystem::path& path);
    static bool Ensure(const std::filesystem::path& texturePath);
    static bool Load(const std::filesystem::path& texturePath, STextureMeta& meta);
    static bool Save(const std::filesystem::path& texturePath, const STextureMeta& meta);
    static std::filesystem::path PathFromMeta(const std::filesystem::path& path);
    static void ApplyToTexture(Texture2D& texture, const STextureMeta& meta);
};

#endif // __ASSETS_TEXTURE_METADATA_STORE_H__
