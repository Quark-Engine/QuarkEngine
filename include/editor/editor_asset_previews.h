#ifndef __EDITOR_EDITOR_ASSET_PREVIEWS_H__
#define __EDITOR_EDITOR_ASSET_PREVIEWS_H__

#include "QuarkCore/QuarkCore.hpp"

#include <filesystem>

class CEditor;

class CAssetPreviews
{
public:
    static Texture GetModel(CEditor& editor, const std::filesystem::path& path);
    static Texture GetMaterial(CEditor& editor, const std::filesystem::path& path);

private:
    static RenderTexture2D RenderModel(const Model& model, int size);
    static RenderTexture2D RenderMaterial(CEditor& editor, const std::filesystem::path& path, int size);
    static void DrawShading(const Model& model, const Vec3& eye);
};

#endif // __EDITOR_EDITOR_ASSET_PREVIEWS_H__
