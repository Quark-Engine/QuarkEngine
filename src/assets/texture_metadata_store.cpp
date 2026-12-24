#include "assets/texture_metadata_store.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <random>
#include <sstream>

namespace fs = std::filesystem;

namespace
{
    std::atomic<int>& DefaultTextureType()
    {
        static std::atomic<int> s_TextureType = CTextureMetadataStore::TEXTURE_TYPE_SINGLE_CHANNEL;
        return s_TextureType;
    }
} // anonymous

void CTextureMetadataStore::SetDefaultTextureType(int textureType)
{
    DefaultTextureType() = textureType;
}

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
        std::ifstream file(std::filesystem::path(texturePath.string() + ".meta"));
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

    struct SSliceField
    {
        const char* m_pKey;
        int STextureMeta::* m_pField;
        int m_Minimum;
    };

    constexpr std::array<SSliceField, 9> SLICE_FIELDS = { {
        { "slice_type", &STextureMeta::m_SliceType, 0 },
        { "cell_width", &STextureMeta::m_CellWidth, 1 },
        { "cell_height", &STextureMeta::m_CellHeight, 1 },
        { "slice_columns", &STextureMeta::m_SliceColumns, 1 },
        { "slice_rows", &STextureMeta::m_SliceRows, 1 },
        { "slice_offset_x", &STextureMeta::m_SliceOffsetX, 0 },
        { "slice_offset_y", &STextureMeta::m_SliceOffsetY, 0 },
        { "slice_padding_x", &STextureMeta::m_SlicePaddingX, 0 },
        { "slice_padding_y", &STextureMeta::m_SlicePaddingY, 0 },
    } };

    void ParseMetaFloat(const fs::path& texturePath, const char* pKey, float& outValue)
    {
        std::string text;
        if (ParseMetaValue(texturePath, pKey, text))
        {
            const float value = std::strtof(text.c_str(), nullptr);
            outValue = std::isfinite(value) ? value : outValue;
        }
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
    std::ofstream file(std::filesystem::path(texturePath.string() + ".meta"), std::ios::trunc);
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
         << "  type: " << meta.m_TextureType << "\n"
         << "  pixels_per_unit: " << meta.m_PixelsPerUnit << "\n"
         << "  pivot_x: " << meta.m_PivotX << "\n"
         << "  pivot_y: " << meta.m_PivotY << "\n";
    for (const SSliceField& field : SLICE_FIELDS)
    {
        file << "  " << field.m_pKey << ": " << meta.*field.m_pField << "\n";
    }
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
    ParseMetaFloat(texturePath, "pixels_per_unit", meta.m_PixelsPerUnit);
    ParseMetaFloat(texturePath, "pivot_x", meta.m_PivotX);
    ParseMetaFloat(texturePath, "pivot_y", meta.m_PivotY);
    meta.m_PixelsPerUnit = std::max(0.001f, meta.m_PixelsPerUnit);
    for (const SSliceField& field : SLICE_FIELDS)
    {
        if (ParseMetaValue(texturePath, field.m_pKey, value))
        {
            meta.*field.m_pField = std::max(field.m_Minimum, std::atoi(value.c_str()));
        }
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
        meta.m_TextureType = DefaultTextureType();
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
