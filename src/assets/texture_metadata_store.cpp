#include "assets/texture_metadata_store.h"

#include <cctype>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <random>
#include <sstream>

namespace fs = std::filesystem;

bool CTextureMetadataStore::IsImageFile(const fs::path& path)
{
    std::string ext = path.extension().string();
    for (auto& c : ext)
    {
        c = (char)tolower(c);
    }
    return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".bmp" || ext == ".tga";
}

namespace
{
    std::string MakeTextureGuid()
    {
        std::random_device device;
        std::mt19937_64 generator(device());
        std::uniform_int_distribution<unsigned long long> distribution;
        std::ostringstream stream;
        stream << std::hex << std::setfill('0') << std::setw(16) << distribution(generator) << std::setw(16)
               << distribution(generator);
        return stream.str();
    }

    bool ParseMetaValue(const fs::path& texturePath, const char* pKey, std::string& value)
    {
        std::ifstream file(texturePath.string() + ".meta");
        if (!file.is_open())
        {
            return false;
        }
        std::string line;
        const std::string prefix = std::string(pKey) + ":";
        while (std::getline(file, line))
        {
            line.erase(0, line.find_first_not_of(" \t"));
            if (line.rfind(prefix, 0) != 0)
            {
                continue;
            }
            value = line.substr(prefix.size());
            value.erase(0, value.find_first_not_of(" \t"));
            if (value.empty())
            {
                continue;
            }
            return true;
        }
        return false;
    }
} // anonymous

fs::path CTextureMetadataStore::PathFromMeta(const fs::path& path)
{
    if (path.extension() == ".meta" && path.stem().extension() != ".meta")
    {
        fs::path texture = path;
        texture.replace_extension("");
        return texture;
    }
    return path;
}

bool CTextureMetadataStore::Save(const fs::path& texturePath, const STextureMeta& meta)
{
    std::ofstream file(texturePath.string() + ".meta", std::ios::trunc);
    if (!file.is_open())
    {
        return false;
    }
    file << "quark_texture_meta: 1\n"
         << "asset_id: " << meta.m_Guid << "\n"
         << "image:\n"
         << "  color_space: " << (meta.m_SrgbTexture ? "srgb" : "linear") << "\n"
         << "  alpha_mode: " << (meta.m_AlphaIsTransparency ? "transparency" : "straight") << "\n"
         << "  readable: " << (meta.m_IsReadable ? "true" : "false") << "\n"
         << "sampling:\n"
         << "  mipmaps: " << (meta.m_EnableMipMap ? "true" : "false") << "\n"
         << "  filter: " << (meta.m_FilterMode == 1 ? "linear" : "nearest") << "\n"
         << "  wrap_u: " << (meta.m_WrapU == 0 ? "repeat" : "clamp") << "\n"
         << "  wrap_v: " << (meta.m_WrapV == 0 ? "repeat" : "clamp") << "\n"
         << "limits:\n"
         << "  max_size: " << meta.m_MaxTextureSize << "\n"
         << "  compression: " << meta.m_CompressionQuality << "\n"
         << "sprite:\n"
         << "  mode: " << meta.m_SpriteMode << "\n"
         << "  type: " << meta.m_TextureType << "\n";
    return file.good();
}

bool CTextureMetadataStore::Load(const fs::path& texturePath, STextureMeta& meta)
{
    if (!fs::exists(texturePath.string() + ".meta"))
    {
        return false;
    }
    std::string value;
    if (ParseMetaValue(texturePath, "asset_id", value))
    {
        meta.m_Guid = value;
    }
    if (meta.m_Guid.empty())
    {
        ParseMetaValue(texturePath, "guid", meta.m_Guid);
    }
    if (meta.m_Guid.empty())
    {
        meta.m_Guid = MakeTextureGuid();
    }
    if (ParseMetaValue(texturePath, "mipmaps", value))
    {
        meta.m_EnableMipMap = value == "true";
    }
    if (ParseMetaValue(texturePath, "color_space", value))
    {
        meta.m_SrgbTexture = value == "srgb";
    }
    if (ParseMetaValue(texturePath, "readable", value))
    {
        meta.m_IsReadable = value == "true";
    }
    if (ParseMetaValue(texturePath, "filter", value))
    {
        meta.m_FilterMode = value == "linear" ? 1 : 0;
    }
    if (ParseMetaValue(texturePath, "wrap_u", value))
    {
        meta.m_WrapU = value == "repeat" ? 0 : 1;
    }
    if (ParseMetaValue(texturePath, "wrap_v", value))
    {
        meta.m_WrapV = value == "repeat" ? 0 : 1;
    }
    if (ParseMetaValue(texturePath, "max_size", value))
    {
        meta.m_MaxTextureSize = std::atoi(value.c_str());
    }
    if (ParseMetaValue(texturePath, "compression", value))
    {
        meta.m_CompressionQuality = std::atoi(value.c_str());
    }
    if (ParseMetaValue(texturePath, "mode", value))
    {
        meta.m_SpriteMode = std::atoi(value.c_str());
    }
    if (ParseMetaValue(texturePath, "type", value))
    {
        meta.m_TextureType = std::atoi(value.c_str());
    }
    if (ParseMetaValue(texturePath, "alpha_mode", value))
    {
        meta.m_AlphaIsTransparency = value == "transparency";
    }
    return true;
}

bool CTextureMetadataStore::Ensure(const fs::path& texturePath)
{
    if (!CTextureMetadataStore::IsImageFile(texturePath))
    {
        return false;
    }
    STextureMeta meta;
    if (!Load(texturePath, meta))
    {
        meta.m_Guid = MakeTextureGuid();
        return Save(texturePath, meta);
    }
    return Save(texturePath, meta);
}

void CTextureMetadataStore::ApplyToTexture(Texture2D& texture, const STextureMeta& meta)
{
    if (texture.id == 0)
    {
        return;
    }
    SetTextureFilter(texture, meta.m_FilterMode == 1 ? TEXTURE_FILTER_BILINEAR : TEXTURE_FILTER_POINT);
    SetTextureWrap(texture, meta.m_WrapU == 0 ? TEXTURE_WRAP_REPEAT : TEXTURE_WRAP_CLAMP);
    if (meta.m_EnableMipMap)
    {
        GenTextureMipmaps(&texture);
    }
}
