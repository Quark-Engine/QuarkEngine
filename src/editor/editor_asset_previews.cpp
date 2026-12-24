#include "editor/editor_asset_previews.h"

#include "editor/editor.h"
#include "imgui.h"
#include "models.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{
    constexpr float FIELD_OF_VIEW = 35.0f;
    constexpr int SUPERSAMPLING = 2;

    Vec3 ReadVector(const float* pValues, int index)
    {
        return { pValues[index * 3 + 0], pValues[index * 3 + 1], pValues[index * 3 + 2] };
    }

    float GetRadius(const Model& model, const Vec3& center)
    {
        float radius = 0.0001f;
        for (int i = 0; i < model.meshCount; ++i)
        {
            const Mesh& mesh = model.meshes[i];
            for (int vertex = 0; mesh.vertices && vertex < mesh.vertexCount; ++vertex)
            {
                radius = std::max(radius, (ReadVector(mesh.vertices, vertex) - center).length());
            }
        }
        return radius;
    }

    unsigned char ToByte(float value)
    {
        return static_cast<unsigned char>(std::clamp(value, 0.0f, 1.0f) * 255.0f);
    }

    int GetRenderSize(const CEditor& editor)
    {
        return editor.m_Preferences.m_AssetPreviewSize * SUPERSAMPLING;
    }
} // anonymous

Texture CAssetPreviews::GetModel(CEditor& editor, const fs::path& path)
{
    const std::string key = path.string();
    if (editor.m_Previews.HasModelPreview(key))
    {
        return editor.m_Previews.ModelPreview(key);
    }
    const CModelAsset* pAsset = editor.m_Assets.FindModelByPath(path, editor.m_ProjectPath);
    if (!pAsset || !editor.m_Previews.BeginPreview(key, ImGui::GetFrameCount()))
    {
        return { 0 };
    }
    Model model = {};
    if (CModelService::LoadInstance(*pAsset, model))
    {
        editor.m_Previews.StoreModelPreview(key, RenderModel(model, GetRenderSize(editor)));
        UnloadModel(model);
    }
    return editor.m_Previews.ModelPreview(key);
}

Texture CAssetPreviews::GetMaterial(CEditor& editor, const fs::path& path)
{
    const std::string key = path.string();
    if (!editor.m_Previews.HasMaterialPreview(key) && editor.m_Previews.BeginPreview(key, ImGui::GetFrameCount()))
    {
        editor.m_Previews.StoreMaterialPreview(key, RenderMaterial(editor, path, GetRenderSize(editor)));
    }
    return editor.m_Previews.MaterialPreview(key);
}

RenderTexture2D CAssetPreviews::RenderModel(const Model& model, int size)
{
    const RenderTexture2D renderTexture = LoadRenderTexture(size, size);
    if (renderTexture.id == 0)
    {
        return renderTexture;
    }
    const BoundingBox box = GetModelBoundingBox(model);
    const Vec3 center = (box.min + box.max) * 0.5f;
    const float radius = GetRadius(model, center);
    const float distance = radius / std::sin(FIELD_OF_VIEW * 0.5f * DEG2RAD);

    Camera3D camera = {};
    camera.position = center + Vec3{ 0.62f, 0.48f, 0.62f } * distance;
    camera.target = center;
    camera.up = { 0.0f, 1.0f, 0.0f };
    camera.fovy = FIELD_OF_VIEW;
    camera.projection = CAMERA_PERSPECTIVE;

    BeginTextureMode(renderTexture);
    ClearBackground({ 40, 40, 45, 255 });
    BeginMode3D(camera);
    DrawModel(model, { 0.0f, 0.0f, 0.0f }, 1.0f, WHITE);
    DrawShading(model, camera.position);
    EndMode3D();
    EndTextureMode();
    return renderTexture;
}

RenderTexture2D CAssetPreviews::RenderMaterial(CEditor& editor, const fs::path& path, int size)
{
    std::ifstream file(path);
    if (!file.is_open())
    {
        return {};
    }
    Color albedo = WHITE;
    std::string textureName;
    std::string line;
    while (std::getline(file, line))
    {
        std::istringstream stream(line);
        std::string type;
        stream >> type;
        if (type == "Kd")
        {
            float red = 1.0f;
            float green = 1.0f;
            float blue = 1.0f;
            stream >> red >> green >> blue;
            albedo = { ToByte(red), ToByte(green), ToByte(blue), 255 };
        }
        else if (type == "map_Kd")
        {
            std::getline(stream >> std::ws, textureName);
            textureName.erase(textureName.find_last_not_of(" \t\r") + 1);
        }
    }

    Model sphere = LoadModelFromMesh(GenMeshSphere(1.0f, 32, 32));
    if (sphere.meshCount <= 0 || !sphere.materials)
    {
        return {};
    }
    MaterialMap& diffuse = sphere.materials[0].maps[MATERIAL_MAP_DIFFUSE];
    const Texture2D defaultTexture = diffuse.texture;
    diffuse.color = albedo;
    if (!textureName.empty())
    {
        if (const Texture2D* pTexture = editor.m_Textures.Load((path.parent_path() / textureName).string()))
        {
            diffuse.texture = *pTexture;
        }
    }
    const RenderTexture2D renderTexture = RenderModel(sphere, size);
    diffuse.texture = defaultTexture;
    UnloadModel(sphere);
    return renderTexture;
}

void CAssetPreviews::DrawShading(const Model& model, const Vec3& eye)
{
    constexpr int MAX_TRIANGLES = 200000;
    constexpr float AMBIENT = 0.35f;
    constexpr float SURFACE_OFFSET = 0.002f;
    const Vec3 light = Vec3{ 0.25f, 0.85f, 0.46f }.normalized();

    int triangleCount = 0;
    for (int i = 0; i < model.meshCount; ++i)
    {
        triangleCount += model.meshes[i].triangleCount;
    }
    if (triangleCount > MAX_TRIANGLES)
    {
        return;
    }

    std::vector<ColoredVertex3D> vVertices;
    vVertices.reserve(static_cast<size_t>(triangleCount) * 3);
    for (int i = 0; i < model.meshCount; ++i)
    {
        const Mesh& mesh = model.meshes[i];
        for (int triangle = 0; mesh.vertices && triangle < mesh.triangleCount; ++triangle)
        {
            int aIndices[3] = {};
            if (!CMeshOverrideService::GetTriangleVertexIndices(mesh, triangle, aIndices))
            {
                continue;
            }
            const Vec3 origin = ReadVector(mesh.vertices, aIndices[0]);
            const Vec3 faceNormal = (ReadVector(mesh.vertices, aIndices[1]) - origin)
                                        .cross(ReadVector(mesh.vertices, aIndices[2]) - origin);
            for (const int index : aIndices)
            {
                const Vec3 position = ReadVector(mesh.vertices, index);
                const Vec3 toEye = eye - position;
                Vec3 normal = (mesh.normals ? ReadVector(mesh.normals, index) : faceNormal).normalized();
                if (normal.dot(toEye) < 0.0f)
                {
                    normal = normal * -1.0f;
                }
                const float brightness = AMBIENT + (1.0f - AMBIENT) * std::max(normal.dot(light), 0.0f);
                vVertices.push_back(
                    { position + toEye * SURFACE_OFFSET, { 0.0f, 0.0f }, { 0, 0, 0, ToByte(1.0f - brightness) } });
            }
        }
    }
    if (!vVertices.empty())
    {
        DrawTexturedTriangles3D(Texture2D{}, vVertices.data(), static_cast<int>(vVertices.size()));
    }
}
