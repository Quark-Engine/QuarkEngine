#include "editor/editor_viewers.h"
#include "editor/editor_utils.h"
#include "language_manager.h"
#include "tex.h"
#include "entity.h"
#include "imgui.h"
#include "qcImGui.h"
#include <cmath>
#include <fstream>
#include <sstream>
#include <iostream>
#include <cstdlib>
#include <algorithm>
#include "editor/editor_assets.h"
#include "editor/editor_grid.h"
#define lang CLanguageManager::Get()

static void ApplyMaterialSettings(CMaterialViewerState& state);
static void RebuildMaterialPreviewMesh(CMaterialViewerState& state);

void CEditorUiState::Unload()
{
    m_Viewport.Unload();
    m_GameViewport.Unload();
    m_CameraPreview.Unload();
    m_ModelViewer.Unload();
    m_MaterialViewer.Unload();
}

void CModelViewerState::ReleasePreviewModel()
{
    if (m_PreviewModel.meshCount > 0)
    {
        UnloadModel(m_PreviewModel);
    }
    else
    {
        m_PreviewModel = {};
    }
}

void CModelViewerState::Unload()
{
    ReleasePreviewModel();
    m_AssetName.clear();

    if (m_RenderTexture.id != 0)
    {
        UnloadRenderTexture(m_RenderTexture);
        m_RenderTexture = { 0 };
    }
}

void CMaterialViewerState::ReleasePreviewModel()
{
    if (m_PreviewSphere.meshCount <= 0)
    {
        return;
    }

    if (m_PreviewSphere.materialCount > 0 && m_PreviewSphere.materials && m_PreviewSphere.materials[0].maps)
    {
        m_PreviewSphere.materials[0].maps[MATERIAL_MAP_DIFFUSE].texture = { 0 };
    }

    UnloadModel(m_PreviewSphere);
    m_PreviewSphere = {};
}

void CMaterialViewerState::Unload()
{
    ReleasePreviewModel();

    if (m_RenderTexture.id != 0)
    {
        UnloadRenderTexture(m_RenderTexture);
        m_RenderTexture = { 0 };
    }

    m_DiffuseTexture = { 0 };
    m_DiffuseTextureName.clear();
}

bool OpenModelViewerForAsset(CModelViewerState& state, const CModelAsset& asset)
{
    state.ReleasePreviewModel();

    if (!CModelService::LoadInstance(asset, state.m_PreviewModel))
    {
        return false;
    }

    state.m_AssetName = asset.m_Name;
    state.m_Visible = true;
    state.m_Orbit.m_Radius = 5.0f;
    state.m_Orbit.m_Phi = 20.0f;
    state.m_Orbit.m_Theta = 45.0f;
    state.m_Orbit.m_Target = Vec3(0, 0, 0);
    state.m_Orbit.m_ModelRotation = { 0, 0, 0 };

    const BoundingBox box = GetModelBoundingBox(state.m_PreviewModel);
    state.m_ModelCenter = { (box.min.x + box.max.x) * 0.5f, (box.min.y + box.max.y) * 0.5f,
                            (box.min.z + box.max.z) * 0.5f };

    return true;
}

bool OpenMaterialViewerForPath(CEditor& editor, CMaterialViewerState& state, const std::filesystem::path& materialPath)
{
    std::ifstream materialFile(materialPath);
    if (!materialFile.is_open())
    {
        return false;
    }

    state.m_CurrentPath = materialPath;
    state.m_DiffuseTextureName = "";

    state.m_DiffuseTexture = { 0 };

    state.ReleasePreviewModel();

    state.m_PreviewSphere = LoadModelFromMesh(GenMeshSphere(1.0f, 64, 64));
    Material& material = state.m_PreviewSphere.materials[0];
    state.m_Albedo = WHITE;
    state.m_aAlbedo[0] = 1.0f;
    state.m_aAlbedo[1] = 1.0f;
    state.m_aAlbedo[2] = 1.0f;
    state.m_aAlbedo[3] = 1.0f;
    state.m_Brightness = 1.0f;
    state.m_aEmission[0] = 0.0f;
    state.m_aEmission[1] = 0.0f;
    state.m_aEmission[2] = 0.0f;
    state.m_EmissionIntensity = 0.0f;
    state.m_Metallic = 0.0f;
    state.m_Roughness = 0.5f;

    std::string line;
    while (std::getline(materialFile, line))
    {
        if (line.empty() || line[0] == '#')
        {
            continue;
        }

        std::istringstream stream(line);
        std::string type;
        stream >> type;

        if (type == "Kd")
        {
            float r = 1.0f;
            float g = 1.0f;
            float b = 1.0f;
            if (stream >> r >> g >> b)
            {
                material.maps[MATERIAL_MAP_DIFFUSE].color = { static_cast<unsigned char>(r * 255),
                                                              static_cast<unsigned char>(g * 255),
                                                              static_cast<unsigned char>(b * 255), 255 };
                state.m_Albedo = material.maps[MATERIAL_MAP_DIFFUSE].color;
                state.m_aAlbedo[0] = r;
                state.m_aAlbedo[1] = g;
                state.m_aAlbedo[2] = b;
                state.m_aAlbedo[3] = 1.0f;
            }
        }
        else if (type == "Ke")
        {
            float r = 0.0f, g = 0.0f, b = 0.0f;
            if (stream >> r >> g >> b)
            {
                state.m_aEmission[0] = std::clamp(r, 0.0f, 1.0f);
                state.m_aEmission[1] = std::clamp(g, 0.0f, 1.0f);
                state.m_aEmission[2] = std::clamp(b, 0.0f, 1.0f);
                if ((r > 0.0f || g > 0.0f || b > 0.0f) && state.m_EmissionIntensity <= 0.0f)
                {
                    state.m_EmissionIntensity = 1.0f;
                }
            }
        }
        else if (type == "Ke_power")
        {
            float power = 0.0f;
            if (stream >> power)
            {
                state.m_EmissionIntensity = std::clamp(power, 0.0f, 20.0f);
            }
        }
        else if (type == "Pm")
        {
            float value = 0.0f;
            if (stream >> value)
            {
                state.m_Metallic = std::clamp(value, 0.0f, 1.0f);
            }
        }
        else if (type == "Pr")
        {
            float value = 0.5f;
            if (stream >> value)
            {
                state.m_Roughness = std::clamp(value, 0.04f, 1.0f);
            }
        }
        else if (type == "map_Kd")
        {
            std::string textureName;
            if (!(stream >> textureName))
            {
                continue;
            }

            state.m_DiffuseTextureName = textureName;
            const std::filesystem::path texturePath = materialPath.parent_path() / textureName;
            const Texture2D* pTexture = editor.m_Textures.Load(texturePath.string());

            if (pTexture)
            {
                material.maps[MATERIAL_MAP_DIFFUSE].texture = *pTexture;
                state.m_DiffuseTexture = *pTexture;
            }
        }
    }

    RebuildMaterialPreviewMesh(state);
    state.m_Visible = true;
    state.m_Orbit.m_Radius = 2.5f;
    state.m_Orbit.m_Phi = 20.0f;
    state.m_Orbit.m_Theta = 45.0f;
    state.m_Orbit.m_Target = Vec3(0, 0, 0);
    state.m_Orbit.m_ModelRotation = { 0, 0, 0 };
    return true;
}

std::vector<std::string> GetAllMaterialsInProject(const std::string& projectPath)
{
    namespace fs = std::filesystem;
    std::vector<std::string> vMaterials;
    std::error_code ec;
    const fs::path currentPath = fs::current_path(ec);
    const fs::path root = projectPath.empty() ? currentPath : fs::path(projectPath);
    if (ec || !fs::is_directory(root, ec))
    {
        return vMaterials;
    }

    for (fs::recursive_directory_iterator iterator(root, fs::directory_options::skip_permission_denied, ec), end;
         !ec && iterator != end; iterator.increment(ec))
    {
        const fs::directory_entry& entry = *iterator;
        if (entry.is_directory(ec))
        {
            const std::string directoryName = entry.path().filename().string();
            if ((!directoryName.empty() && directoryName[0] == '.') || directoryName == "Build" ||
                directoryName == "build")
            {
                iterator.disable_recursion_pending();
            }
            ec.clear();
            continue;
        }
        if (ec || !entry.is_regular_file(ec) || entry.path().extension() != ".mtl")
        {
            ec.clear();
            continue;
        }
        std::error_code relativeError;
        const fs::path relPath = fs::relative(entry.path(), currentPath, relativeError);
        vMaterials.push_back(relativeError || relPath.empty() ? entry.path().generic_string()
                                                              : relPath.generic_string());
    }

    std::sort(vMaterials.begin(), vMaterials.end());
    return vMaterials;
}

static void ApplyMaterialSettings(CMaterialViewerState& state)
{
    if (state.m_PreviewSphere.meshCount == 0)
    {
        return;
    }

    Material& mat = state.m_PreviewSphere.materials[0];

    Color finalColor = { (unsigned char)(state.m_Albedo.r * state.m_Brightness),
                         (unsigned char)(state.m_Albedo.g * state.m_Brightness),
                         (unsigned char)(state.m_Albedo.b * state.m_Brightness), state.m_Albedo.a };

    mat.maps[MATERIAL_MAP_DIFFUSE].color = finalColor;

    if (state.m_DiffuseTexture.id != 0)
    {
        mat.maps[MATERIAL_MAP_DIFFUSE].texture = state.m_DiffuseTexture;
    }
}

static void RebuildMaterialPreviewMesh(CMaterialViewerState& state)
{
    state.ReleasePreviewModel();

    Mesh mesh = { 0 };

    switch (state.m_PreviewPrimitive)
    {
        case 0:
            mesh = GenMeshSphere(1.0f, 64, 64);
            break;
        case 1:
            mesh = GenMeshCube(2.0f, 2.0f, 2.0f);
            break;
        case 2:
            mesh = GenMeshPlane(3.0f, 3.0f, 1, 1);
            break;
    }

    state.m_PreviewSphere = LoadModelFromMesh(mesh);
    ApplyMaterialSettings(state);
}

void SaveMaterialToFile(CEditor& editor, CMaterialViewerState& state)
{
    if (state.m_CurrentPath.empty())
    {
        return;
    }

    std::ofstream materialFile(state.m_CurrentPath);
    if (!materialFile.is_open())
    {
        return;
    }

    materialFile << "# Material exported from QuarkEngine\n";
    materialFile << "Kd " << (state.m_aAlbedo[0]) << " " << (state.m_aAlbedo[1]) << " " << (state.m_aAlbedo[2]) << "\n";
    materialFile << "Pm " << state.m_Metallic << "\n";
    materialFile << "Pr " << state.m_Roughness << "\n";
    materialFile << "Ke " << state.m_aEmission[0] << " " << state.m_aEmission[1] << " " << state.m_aEmission[2] << "\n";
    materialFile << "Ke_power " << state.m_EmissionIntensity << "\n";

    if (!state.m_DiffuseTextureName.empty())
    {
        materialFile << "map_Kd " << state.m_DiffuseTextureName << "\n";
    }

    materialFile.close();
    editor.m_Previews.InvalidateMaterialPreviews();

    for (CEntity& entity : editor.m_Scene.m_vEntities)
    {
        if (!&entity)
        {
            continue;
        }

        CMaterialComponent* pMat = entity.GetMaterialComponent();
        if (!pMat)
        {
            continue;
        }

        if (!pMat->m_TextureName.empty() &&
            std::filesystem::absolute(pMat->m_TextureName) == std::filesystem::absolute(state.m_CurrentPath))
        {
            LoadMaterialToEntity(&entity, state.m_CurrentPath);
        }
    }
}

static void LoadTexturesInDirectory(CMaterialViewerState& state)
{
    state.m_vTextureFilesInDir.clear();
    if (state.m_CurrentPath.empty())
    {
        return;
    }

    const auto materialDir = state.m_CurrentPath.parent_path();
    if (!std::filesystem::exists(materialDir))
    {
        return;
    }

    const std::vector<std::string> vImageExtensions = { ".png", ".jpg", ".jpeg", ".bmp", ".tga", ".dds" };

    try
    {
        for (const auto& entry : std::filesystem::directory_iterator(materialDir))
        {
            if (entry.is_regular_file())
            {
                auto ext = entry.path().extension().string();
                std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

                if (std::find(vImageExtensions.begin(), vImageExtensions.end(), ext) != vImageExtensions.end())
                {
                    state.m_vTextureFilesInDir.push_back(entry.path().filename().string());
                }
            }
        }
    }
    catch (...)
    {
    }
}

static void LoadMaterialTexture(CEditor& editor, CMaterialViewerState& state, const std::string& textureName)
{
    if (state.m_CurrentPath.empty())
    {
        return;
    }

    const auto materialDir = state.m_CurrentPath.parent_path();
    const auto textureFullPath = materialDir / textureName;

    if (!std::filesystem::exists(textureFullPath))
    {
        return;
    }

    const Texture2D* pTexture = editor.m_Textures.Load(textureFullPath.string());
    if (!pTexture)
    {
        return;
    }

    state.m_DiffuseTexture = *pTexture;
    state.m_DiffuseTextureName = textureName;
    ApplyMaterialSettings(state);
}

void DrawModelViewerWindow(CModelViewerState& state)
{
    if (!state.m_Visible)
    {
        state.ReleasePreviewModel();
        return;
    }

    ImGui::SetNextWindowSize(ImVec2(600, 450), ImGuiCond_FirstUseEver);
    if (ImGui::Begin(lang.Word("model_preview"), &state.m_Visible))
    {
        ImVec2 size = ImGui::GetContentRegionAvail();
        if (size.x < 1)
        {
            size.x = 1;
        }
        if (size.y < 1)
        {
            size.y = 1;
        }

        if (state.m_RenderTexture.id == 0 || state.m_RenderTexture.texture.width != (int)size.x ||
            state.m_RenderTexture.texture.height != (int)size.y)
        {
            if (state.m_RenderTexture.id != 0)
            {
                UnloadRenderTexture(state.m_RenderTexture);
            }
            state.m_RenderTexture = LoadRenderTexture((int)size.x, (int)size.y);
        }

        ImVec2 viewportPos = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("ModelViewport", size,
                               ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
        bool isHovered = ImGui::IsItemHovered();
        bool isActive = ImGui::IsItemActive();

        if (isHovered)
        {
            state.m_Orbit.m_Radius -= ImGui::GetIO().MouseWheel * 1.5f;
            if (state.m_Orbit.m_Radius < 0.1f)
            {
                state.m_Orbit.m_Radius = 0.1f;
            }
        }

        if (isActive)
        {
            ImVec2 delta = ImGui::GetIO().MouseDelta;

            if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
            {
                state.m_Orbit.m_ModelRotation.y += delta.x * 0.5f;
                state.m_Orbit.m_ModelRotation.x += delta.y * 0.5f;
            }

            if (ImGui::IsMouseDown(ImGuiMouseButton_Right))
            {
                state.m_Orbit.m_Theta -= delta.x * 0.5f;
                state.m_Orbit.m_Phi -= delta.y * 0.5f;
            }

            if (state.m_Orbit.m_Phi > 89.0f)
            {
                state.m_Orbit.m_Phi = 89.0f;
            }
            if (state.m_Orbit.m_Phi < -89.0f)
            {
                state.m_Orbit.m_Phi = -89.0f;
            }
        }

        Camera3D cam;
        cam.fovy = 45.0f;
        cam.projection = CAMERA_PERSPECTIVE;
        cam.target = state.m_Orbit.m_Target;
        cam.up = { 0, 1, 0 };
        cam.position.x = state.m_Orbit.m_Target.x +
            state.m_Orbit.m_Radius * cosf(state.m_Orbit.m_Phi * DEG2RAD) * sinf(state.m_Orbit.m_Theta * DEG2RAD);
        cam.position.y = state.m_Orbit.m_Target.y + state.m_Orbit.m_Radius * sinf(state.m_Orbit.m_Phi * DEG2RAD);
        cam.position.z = state.m_Orbit.m_Target.z +
            state.m_Orbit.m_Radius * cosf(state.m_Orbit.m_Phi * DEG2RAD) * cosf(state.m_Orbit.m_Theta * DEG2RAD);

        BeginTextureMode(state.m_RenderTexture);
        ClearBackground({ 40, 40, 45, 255 });
        BeginMode3D(cam);
        if (state.m_PreviewModel.meshCount > 0)
        {
            Mat4 matCenter = Mat4::translation(-state.m_ModelCenter.x, -state.m_ModelCenter.y, -state.m_ModelCenter.z);

            Mat4 matRotation = Mat4::rotationX(state.m_Orbit.m_ModelRotation.x * DEG2RAD) *
                Mat4::rotationY(state.m_Orbit.m_ModelRotation.y * DEG2RAD);

            state.m_PreviewModel.transform = matCenter * matRotation;

            DrawModel(state.m_PreviewModel, { 0, 0, 0 }, 1.0f, WHITE);
            DrawModelWires(state.m_PreviewModel, { 0, 0, 0 }, 1.0f, DARKGRAY);
        }
        CInfiniteGrid::Draw(cam, state.m_RenderTexture.texture.width, state.m_RenderTexture.texture.height, 1.0f,
                            DARKGRAY);
        EndMode3D();
        EndTextureMode();

        ImGui::SetCursorScreenPos(viewportPos);
        Rectangle src = { 0, 0, (float)state.m_RenderTexture.texture.width,
                          -(float)state.m_RenderTexture.texture.height };
        QcImGuiImageRect(&state.m_RenderTexture.texture, (int)size.x, (int)size.y, src);
    }
    ImGui::End();
}

void DrawMaterialViewerWindow(CEditor& editor, CMaterialViewerState& state, CEntity* pSelectedEntity,
                              Shader lightingShader)
{
    if (!state.m_Visible)
    {
        state.m_PreviewPrimitive = 0;

        state.ReleasePreviewModel();
        return;
    }

    ImGui::SetNextWindowSize(ImVec2(1000, 600), ImGuiCond_FirstUseEver);

    if (ImGui::Begin(lang.Word("material_editor"), &state.m_Visible))
    {
        ImGui::Columns(2, nullptr, true);

        ImGui::BeginChild("MaterialSettings");

        ImGui::Text("%s", lang.Word("material"));

        if (ImGui::ColorEdit4(lang.Word("albedo"), state.m_aAlbedo))
        {
            state.m_Albedo = { (unsigned char)(state.m_aAlbedo[0] * 255), (unsigned char)(state.m_aAlbedo[1] * 255),
                               (unsigned char)(state.m_aAlbedo[2] * 255), (unsigned char)(state.m_aAlbedo[3] * 255) };

            ApplyMaterialSettings(state);
        }

        ImGui::SliderFloat(lang.Word("metallic"), &state.m_Metallic, 0.0f, 1.0f, "%.2f");
        ImGui::SliderFloat(lang.Word("roughness"), &state.m_Roughness, 0.04f, 1.0f, "%.2f");
        if (ImGui::ColorEdit3(lang.Word("emission_color"), state.m_aEmission))
        {
            if (state.m_EmissionIntensity <= 0.0f &&
                (state.m_aEmission[0] > 0.0f || state.m_aEmission[1] > 0.0f || state.m_aEmission[2] > 0.0f))
            {
                state.m_EmissionIntensity = 1.0f;
            }
        }
        ImGui::SliderFloat(lang.Word("emission_intensity"), &state.m_EmissionIntensity, 0.0f, 10.0f, "%.2f");

        if (ImGui::SliderFloat(lang.Word("brightness"), &state.m_Brightness, 0.1f, 2.0f))
        {
            ApplyMaterialSettings(state);
        }

        ImGui::Separator();

        ImGui::Text("%s", lang.Word("texture"));
        ImGui::Text("%s: %s", lang.Word("current"),
                    state.m_DiffuseTextureName.empty() ? lang.Word("none") : state.m_DiffuseTextureName.c_str());

        if (ImGui::Button(lang.Word("select_texture")))
        {
            LoadTexturesInDirectory(state);
            state.m_TexturePickerVisible = !state.m_TexturePickerVisible;
        }

        ImGui::Separator();

        ImGui::Text("%s", lang.Word("uv_settings"));

        if (ImGui::Checkbox(lang.Word("stretch_texture"), &state.m_TextureStretch))
        {
        }

        if (!state.m_TextureStretch)
        {
            if (ImGui::SliderFloat(lang.Word("repeat_u"), &state.m_TextureRepeatU, 0.1f, 10.0f))
            {
            }

            if (ImGui::SliderFloat(lang.Word("repeat_v"), &state.m_TextureRepeatV, 0.1f, 10.0f))
            {
            }

            if (ImGui::SliderFloat(lang.Word("uv_scale_x"), &state.m_UvScaleX, 0.1f, 5.0f))
            {
            }

            if (ImGui::SliderFloat(lang.Word("uv_scale_y"), &state.m_UvScaleY, 0.1f, 5.0f))
            {
            }
        }

        ImGui::Separator();

        if (ImGui::ColorEdit4(lang.Word("outline_color"), state.m_aOutlineColor))
        {
            state.m_OutlineColor = { (unsigned char)(state.m_aOutlineColor[0] * 255),
                                     (unsigned char)(state.m_aOutlineColor[1] * 255),
                                     (unsigned char)(state.m_aOutlineColor[2] * 255),
                                     (unsigned char)(state.m_aOutlineColor[3] * 255) };
        }

        ImGui::Separator();

        ImGui::Text("%s", lang.Word("primitive"));

        const char* apPrimitives[] = { lang.Word("sphere"), lang.Word("cube"), lang.Word("plane") };
        if (ImGui::Combo(lang.Word("mesh"), &state.m_PreviewPrimitive, apPrimitives, 3))
        {
            RebuildMaterialPreviewMesh(state);
        }

        ImGui::Separator();

        if (ImGui::Button(lang.Word("save_material"), ImVec2(-1, 0)))
        {
            SaveMaterialToFile(editor, state);
        }

        ImGui::EndChild();

        ImGui::NextColumn();

        ImVec2 size = ImGui::GetContentRegionAvail();
        if (size.x < 1)
        {
            size.x = 1;
        }
        if (size.y < 1)
        {
            size.y = 1;
        }

        if (state.m_RenderTexture.id == 0 || state.m_RenderTexture.texture.width != (int)size.x ||
            state.m_RenderTexture.texture.height != (int)size.y)
        {
            if (state.m_RenderTexture.id != 0)
            {
                UnloadRenderTexture(state.m_RenderTexture);
            }
            state.m_RenderTexture = LoadRenderTexture((int)size.x, (int)size.y);
        }

        ImVec2 viewportPos = ImGui::GetCursorScreenPos();

        ImGui::InvisibleButton("Viewport", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);

        if (ImGui::IsItemHovered())
        {
            state.m_Orbit.m_Radius -= ImGui::GetIO().MouseWheel * 0.5f;
            if (state.m_Orbit.m_Radius < 0.1f)
            {
                state.m_Orbit.m_Radius = 0.1f;
            }
        }

        if (ImGui::IsItemActive())
        {
            ImVec2 delta = ImGui::GetIO().MouseDelta;

            if (ImGui::IsMouseDown(ImGuiMouseButton_Left))
            {
                state.m_Orbit.m_ModelRotation.y += delta.x * 0.5f;
                state.m_Orbit.m_ModelRotation.x += delta.y * 0.5f;
            }

            if (ImGui::IsMouseDown(ImGuiMouseButton_Right))
            {
                state.m_Orbit.m_Theta -= delta.x * 0.5f;
                state.m_Orbit.m_Phi -= delta.y * 0.5f;
            }

            state.m_Orbit.m_Phi = Clamp(state.m_Orbit.m_Phi, -89.0f, 89.0f);
        }

        Camera3D cam;
        cam.fovy = 45.0f;
        cam.projection = CAMERA_PERSPECTIVE;
        cam.target = state.m_Orbit.m_Target;
        cam.up = { 0, 1, 0 };

        cam.position.x = state.m_Orbit.m_Target.x +
            state.m_Orbit.m_Radius * cosf(state.m_Orbit.m_Phi * DEG2RAD) * sinf(state.m_Orbit.m_Theta * DEG2RAD);
        cam.position.y = state.m_Orbit.m_Target.y + state.m_Orbit.m_Radius * sinf(state.m_Orbit.m_Phi * DEG2RAD);
        cam.position.z = state.m_Orbit.m_Target.z +
            state.m_Orbit.m_Radius * cosf(state.m_Orbit.m_Phi * DEG2RAD) * cosf(state.m_Orbit.m_Theta * DEG2RAD);

        BeginTextureMode(state.m_RenderTexture);
        ClearBackground({ 40, 40, 45, 255 });

        BeginMode3D(cam);

        if (state.m_PreviewSphere.meshCount > 0)
        {
            Mat4 rot = Mat4::rotationX(state.m_Orbit.m_ModelRotation.x * DEG2RAD) *
                Mat4::rotationY(state.m_Orbit.m_ModelRotation.y * DEG2RAD);

            state.m_PreviewSphere.transform = rot;

            const bool usePbrShader = (lightingShader.id != 0 && GetCurrentBackend() != RendererType::Vulkan);
            Shader* pSavedShader = nullptr;
            if (usePbrShader && state.m_PreviewSphere.materials && state.m_PreviewSphere.materialCount > 0)
            {
                pSavedShader = state.m_PreviewSphere.materials[0].shader;
                state.m_PreviewSphere.materials[0].shader = &lightingShader;

                const int viewPosLoc = GetShaderLocation(lightingShader, "viewPos");
                const int useTexLoc = GetShaderLocation(lightingShader, "useTexture");
                const int emColorLoc = GetShaderLocation(lightingShader, "emissionColor");
                const int emPowerLoc = GetShaderLocation(lightingShader, "emissionPower");
                const int pbrLoc = GetShaderLocation(lightingShader, "pbrParams");
                const int shadowsLoc = GetShaderLocation(lightingShader, "shadowsEnabled");
                const int useTex = (state.m_DiffuseTexture.id != 0) ? 1 : 0;
                const int noShadows = 0;

                if (viewPosLoc >= 0)
                {
                    SetShaderValue(lightingShader, viewPosLoc, &cam.position, SHADER_UNIFORM_VEC3);
                }
                if (useTexLoc >= 0)
                {
                    SetShaderValue(lightingShader, useTexLoc, &useTex, SHADER_UNIFORM_INT);
                }
                if (shadowsLoc >= 0)
                {
                    SetShaderValue(lightingShader, shadowsLoc, &noShadows, SHADER_UNIFORM_INT);
                }
                if (emColorLoc >= 0)
                {
                    SetShaderValue(lightingShader, emColorLoc,
                                   Vec3{ state.m_aEmission[0], state.m_aEmission[1], state.m_aEmission[2] });
                }
                if (emPowerLoc >= 0)
                {
                    SetShaderValue(lightingShader, emPowerLoc, state.m_EmissionIntensity);
                }
                if (pbrLoc >= 0)
                {
                    SetShaderValue(lightingShader, pbrLoc, Vec4{ state.m_Metallic, state.m_Roughness, 0.0f, 0.0f });
                }
            }

            DrawModel(state.m_PreviewSphere, { 0, 0, 0 }, 1.0f, WHITE);

            if (usePbrShader && state.m_PreviewSphere.materials && state.m_PreviewSphere.materialCount > 0)
            {
                state.m_PreviewSphere.materials[0].shader = pSavedShader;
            }
        }

        EndMode3D();
        EndTextureMode();

        ImGui::SetCursorScreenPos(viewportPos);

        Rectangle src = { 0, 0, (float)state.m_RenderTexture.texture.width,
                          -(float)state.m_RenderTexture.texture.height };

        QcImGuiImageRect(&state.m_RenderTexture.texture, (int)size.x, (int)size.y, src);

        ImGui::Columns(1);
    }

    ImGui::End();

    if (state.m_TexturePickerVisible)
    {
        ImGui::SetNextWindowSize(ImVec2(400, 500), ImGuiCond_FirstUseEver);
        if (ImGui::Begin(lang.Word("select_texture"), &state.m_TexturePickerVisible))
        {
            ImGui::Text("%s", lang.Word("textures_in_directory"));
            ImGui::Separator();

            for (const auto& textureName : state.m_vTextureFilesInDir)
            {
                if (ImGui::Selectable(textureName.c_str(), state.m_SelectedTextureName == textureName))
                {
                    state.m_SelectedTextureName = textureName;
                    LoadMaterialTexture(editor, state, textureName);
                    state.m_TexturePickerVisible = false;
                }
            }

            if (state.m_vTextureFilesInDir.empty())
            {
                ImGui::TextDisabled("%s", lang.Word("no_textures_found"));
            }

            ImGui::End();
        }
    }
}
