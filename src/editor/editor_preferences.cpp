#include "editor/editor_preferences.h"
#include "QuarkCore/QuarkCore.hpp"
#include "editor/editor_asset_filter.h"
#include "nlohmann/json.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>

using Json = nlohmann::json;

namespace
{
    constexpr std::array<const char*, 4> CODE_EDITOR_NAMES = { "auto", "vscode", "visual_studio", "system" };

    const char* GetCodeEditorName(ECodeEditor codeEditor)
    {
        return CODE_EDITOR_NAMES[static_cast<size_t>(codeEditor)];
    }

    ECodeEditor ParseCodeEditor(const std::string& name)
    {
        const auto found = std::find_if(CODE_EDITOR_NAMES.begin(), CODE_EDITOR_NAMES.end(),
                                        [&name](const char* pName)
                                        {
                                            return name == pName;
                                        });
        return found == CODE_EDITOR_NAMES.end() ? ECodeEditor::AUTO
                                                : static_cast<ECodeEditor>(found - CODE_EDITOR_NAMES.begin());
    }
} // anonymous

static void ReadPreferences(CPreferences& preferences, const Json& data)
{
    const Json* pPreferences = &data;
    if (data.contains("editor_preferences") && data["editor_preferences"].is_object())
    {
        pPreferences = &data["editor_preferences"];
    }

    if (pPreferences->contains("wireframe_enabled"))
    {
        preferences.m_WireframeEnabled = (*pPreferences)["wireframe_enabled"].get<bool>();
    }
    if (pPreferences->contains("show_grid"))
    {
        preferences.m_ShowGrid = (*pPreferences)["show_grid"].get<bool>();
    }
    if (pPreferences->contains("show_fog"))
    {
        preferences.m_ShowFog = (*pPreferences)["show_fog"].get<bool>();
    }
    if (pPreferences->contains("show_axes"))
    {
        preferences.m_ShowAxes = (*pPreferences)["show_axes"].get<bool>();
    }
    if (pPreferences->contains("show_colliders"))
    {
        preferences.m_ShowColliders = (*pPreferences)["show_colliders"].get<bool>();
    }
    if (pPreferences->contains("limit_fps"))
    {
        preferences.m_LimitFps = (*pPreferences)["limit_fps"].get<bool>();
    }
    if (pPreferences->contains("target_fps"))
    {
        preferences.m_TargetFps = (*pPreferences)["target_fps"].get<int>();
    }
    if (pPreferences->contains("camera_speed"))
    {
        preferences.m_CameraSpeed = (*pPreferences)["camera_speed"].get<float>();
    }
    if (pPreferences->contains("camera_sensitivity"))
    {
        preferences.m_CameraSensitivity = (*pPreferences)["camera_sensitivity"].get<float>();
    }
    if (pPreferences->contains("camera_zoom_sensitivity"))
    {
        preferences.m_CameraZoomSensitivity = (*pPreferences)["camera_zoom_sensitivity"].get<float>();
    }
    if (pPreferences->contains("orbit_camera"))
    {
        preferences.m_OrbitCamera = (*pPreferences)["orbit_camera"].get<bool>();
    }
    if (pPreferences->contains("camera_fov"))
    {
        preferences.m_CameraFov = (*pPreferences)["camera_fov"].get<float>();
    }
    if (pPreferences->contains("game_view_aspect") && (*pPreferences)["game_view_aspect"].is_number_integer())
    {
        preferences.m_GameViewAspect = (*pPreferences)["game_view_aspect"].get<int>();
    }
    if (pPreferences->contains("game_maximize_on_play") && (*pPreferences)["game_maximize_on_play"].is_boolean())
    {
        preferences.m_GameMaximizeOnPlay = (*pPreferences)["game_maximize_on_play"].get<bool>();
    }
    if (pPreferences->contains("game_mute_audio") && (*pPreferences)["game_mute_audio"].is_boolean())
    {
        preferences.m_GameMuteAudio = (*pPreferences)["game_mute_audio"].get<bool>();
    }
    if (pPreferences->contains("game_simulate_touch") && (*pPreferences)["game_simulate_touch"].is_boolean())
    {
        preferences.m_GameSimulateTouch = (*pPreferences)["game_simulate_touch"].get<bool>();
    }
    if (pPreferences->contains("game_stats") && (*pPreferences)["game_stats"].is_boolean())
    {
        preferences.m_GameStats = (*pPreferences)["game_stats"].get<bool>();
    }
    if (pPreferences->contains("game_gizmos") && (*pPreferences)["game_gizmos"].is_boolean())
    {
        preferences.m_GameGizmos = (*pPreferences)["game_gizmos"].get<bool>();
    }
    if (pPreferences->contains("game_debug_draw") && (*pPreferences)["game_debug_draw"].is_boolean())
    {
        preferences.m_GameDebugDraw = (*pPreferences)["game_debug_draw"].get<bool>();
    }
    if (pPreferences->contains("game_colliders") && (*pPreferences)["game_colliders"].is_boolean())
    {
        preferences.m_GameColliders = (*pPreferences)["game_colliders"].get<bool>();
    }
    if (pPreferences->contains("scene_visible_layers") && (*pPreferences)["scene_visible_layers"].is_number_unsigned())
    {
        preferences.m_SceneVisibleLayers = (*pPreferences)["scene_visible_layers"].get<std::uint32_t>();
    }
    if (pPreferences->contains("background_red"))
    {
        preferences.m_BackgroundRed = (*pPreferences)["background_red"].get<int>();
    }
    if (pPreferences->contains("background_green"))
    {
        preferences.m_BackgroundGreen = (*pPreferences)["background_green"].get<int>();
    }
    if (pPreferences->contains("background_blue"))
    {
        preferences.m_BackgroundBlue = (*pPreferences)["background_blue"].get<int>();
    }
    if (pPreferences->contains("autosave_enabled"))
    {
        preferences.m_AutosaveEnabled = (*pPreferences)["autosave_enabled"].get<bool>();
    }
    if (pPreferences->contains("autosave_backup_enabled"))
    {
        preferences.m_AutosaveBackupEnabled = (*pPreferences)["autosave_backup_enabled"].get<bool>();
    }
    if (pPreferences->contains("autosave_interval_minutes"))
    {
        preferences.m_AutosaveIntervalMinutes = (*pPreferences)["autosave_interval_minutes"].get<int>();
    }
    if (pPreferences->contains("gizmo_snap_enabled"))
    {
        preferences.m_GizmoSnapEnabled = (*pPreferences)["gizmo_snap_enabled"].get<bool>();
    }
    if (pPreferences->contains("gizmo_local_space"))
    {
        preferences.m_GizmoLocalSpace = (*pPreferences)["gizmo_local_space"].get<bool>();
    }
    if (pPreferences->contains("gizmo_pivot_center"))
    {
        preferences.m_GizmoPivotCenter = (*pPreferences)["gizmo_pivot_center"].get<bool>();
    }
    if (pPreferences->contains("gizmo_translation_snap"))
    {
        preferences.m_GizmoTranslationSnap = (*pPreferences)["gizmo_translation_snap"].get<float>();
    }
    if (pPreferences->contains("gizmo_rotation_snap"))
    {
        preferences.m_GizmoRotationSnap = (*pPreferences)["gizmo_rotation_snap"].get<float>();
    }
    if (pPreferences->contains("gizmo_scale_snap"))
    {
        preferences.m_GizmoScaleSnap = (*pPreferences)["gizmo_scale_snap"].get<float>();
    }
    if (pPreferences->contains("show_bounding_boxes"))
    {
        preferences.m_ShowBoundingBoxes = (*pPreferences)["show_bounding_boxes"].get<bool>();
    }
    if (pPreferences->contains("show_selection_visualization"))
    {
        preferences.m_ShowSelectionVisualization = (*pPreferences)["show_selection_visualization"].get<bool>();
    }
    if (pPreferences->contains("selection_red"))
    {
        preferences.m_SelectionRed = (*pPreferences)["selection_red"].get<int>();
    }
    if (pPreferences->contains("selection_green"))
    {
        preferences.m_SelectionGreen = (*pPreferences)["selection_green"].get<int>();
    }
    if (pPreferences->contains("selection_blue"))
    {
        preferences.m_SelectionBlue = (*pPreferences)["selection_blue"].get<int>();
    }
    if (pPreferences->contains("wireframe_red"))
    {
        preferences.m_WireframeRed = (*pPreferences)["wireframe_red"].get<int>();
    }
    if (pPreferences->contains("wireframe_green"))
    {
        preferences.m_WireframeGreen = (*pPreferences)["wireframe_green"].get<int>();
    }
    if (pPreferences->contains("wireframe_blue"))
    {
        preferences.m_WireframeBlue = (*pPreferences)["wireframe_blue"].get<int>();
    }
    if (pPreferences->contains("bounds_red"))
    {
        preferences.m_BoundsRed = (*pPreferences)["bounds_red"].get<int>();
    }
    if (pPreferences->contains("bounds_green"))
    {
        preferences.m_BoundsGreen = (*pPreferences)["bounds_green"].get<int>();
    }
    if (pPreferences->contains("bounds_blue"))
    {
        preferences.m_BoundsBlue = (*pPreferences)["bounds_blue"].get<int>();
    }
    if (pPreferences->contains("confirm_delete"))
    {
        preferences.m_ConfirmDelete = (*pPreferences)["confirm_delete"].get<bool>();
    }
    if (pPreferences->contains("focus_on_selection"))
    {
        preferences.m_FocusOnSelection = (*pPreferences)["focus_on_selection"].get<bool>();
    }
    if (pPreferences->contains("shadows_enabled"))
    {
        preferences.m_ShadowsEnabled = (*pPreferences)["shadows_enabled"].get<bool>();
    }
    if (pPreferences->contains("shadow_map_size"))
    {
        preferences.m_ShadowMapSize = (*pPreferences)["shadow_map_size"].get<int>();
    }
    if (pPreferences->contains("shadow_bias"))
    {
        preferences.m_ShadowBias = (*pPreferences)["shadow_bias"].get<float>();
    }
    if (pPreferences->contains("shadow_filter_quality"))
    {
        preferences.m_ShadowFilterQuality = (*pPreferences)["shadow_filter_quality"].get<int>();
    }
    if (pPreferences->contains("skybox_enabled"))
    {
        preferences.m_SkyboxEnabled = (*pPreferences)["skybox_enabled"].get<bool>();
    }
    if (pPreferences->contains("frustum_culling_enabled"))
    {
        preferences.m_FrustumCullingEnabled = (*pPreferences)["frustum_culling_enabled"].get<bool>();
    }
    if (pPreferences->contains("tone_mapping_enabled"))
    {
        preferences.m_ToneMappingEnabled = (*pPreferences)["tone_mapping_enabled"].get<bool>();
    }
    if (pPreferences->contains("exposure"))
    {
        preferences.m_Exposure = (*pPreferences)["exposure"].get<float>();
    }
    if (pPreferences->contains("bloom_strength"))
    {
        preferences.m_BloomStrength = (*pPreferences)["bloom_strength"].get<float>();
    }
    if (pPreferences->contains("undo_history_limit"))
    {
        preferences.m_UndoHistoryLimit = (*pPreferences)["undo_history_limit"].get<int>();
    }
    if (pPreferences->contains("vsync_enabled"))
    {
        preferences.m_VsyncEnabled = (*pPreferences)["vsync_enabled"].get<bool>();
    }
    if (pPreferences->contains("interface_scale"))
    {
        preferences.m_InterfaceScale = (*pPreferences)["interface_scale"].get<float>();
    }
    if (pPreferences->contains("light_theme"))
    {
        preferences.m_LightTheme = (*pPreferences)["light_theme"].get<bool>();
    }
    if (pPreferences->contains("theme") && (*pPreferences)["theme"].is_string())
    {
        preferences.m_ThemeName = (*pPreferences)["theme"].get<std::string>();
    }
    else
    {
        preferences.m_ThemeName = preferences.m_LightTheme ? "quark-light" : "quark-dark";
    }
    if (pPreferences->contains("code_editor") && (*pPreferences)["code_editor"].is_string())
    {
        preferences.m_CodeEditor = ParseCodeEditor((*pPreferences)["code_editor"].get<std::string>());
    }
    if (pPreferences->contains("show_light_helpers"))
    {
        preferences.m_ShowLightHelpers = (*pPreferences)["show_light_helpers"].get<bool>();
    }
    if (pPreferences->contains("show_cameras"))
    {
        preferences.m_ShowCameras = (*pPreferences)["show_cameras"].get<bool>();
    }
    if (pPreferences->contains("renderer_backend"))
    {
        preferences.m_RendererBackend = (*pPreferences)["renderer_backend"].get<int>();
    }
    if (pPreferences->contains("msaa_samples"))
    {
        preferences.m_MsaaSamples = (*pPreferences)["msaa_samples"].get<int>();
    }
    if (pPreferences->contains("gpu_preference") && (*pPreferences)["gpu_preference"].is_number_integer())
    {
        preferences.m_GpuPreference = (*pPreferences)["gpu_preference"].get<int>();
    }
    if (pPreferences->contains("texture_filter"))
    {
        preferences.m_TextureFilter = (*pPreferences)["texture_filter"].get<int>();
    }
    if (pPreferences->contains("confirm_exit"))
    {
        preferences.m_ConfirmExit = (*pPreferences)["confirm_exit"].get<bool>();
    }
    if (pPreferences->contains("open_last_project"))
    {
        preferences.m_OpenLastProject = (*pPreferences)["open_last_project"].get<bool>();
    }
    if (pPreferences->contains("check_for_updates") && (*pPreferences)["check_for_updates"].is_boolean())
    {
        preferences.m_CheckForUpdates = (*pPreferences)["check_for_updates"].get<bool>();
    }
    if (pPreferences->contains("skipped_update_version") && (*pPreferences)["skipped_update_version"].is_string())
    {
        preferences.m_SkippedUpdateVersion = (*pPreferences)["skipped_update_version"].get<std::string>();
    }
    if (pPreferences->contains("last_project_path"))
    {
        preferences.m_LastProjectPath = (*pPreferences)["last_project_path"].get<std::string>();
    }
    if (pPreferences->contains("show_hierarchy"))
    {
        preferences.m_ShowHierarchy = (*pPreferences)["show_hierarchy"].get<bool>();
    }
    if (pPreferences->contains("show_inspector"))
    {
        preferences.m_ShowInspector = (*pPreferences)["show_inspector"].get<bool>();
    }
    if (pPreferences->contains("show_assets"))
    {
        preferences.m_ShowAssets = (*pPreferences)["show_assets"].get<bool>();
    }
    if (pPreferences->contains("show_scene"))
    {
        preferences.m_ShowScene = (*pPreferences)["show_scene"].get<bool>();
    }
    if (pPreferences->contains("asset_preview_size"))
    {
        preferences.m_AssetPreviewSize = (*pPreferences)["asset_preview_size"].get<int>();
    }
    if (pPreferences->contains("asset_filter"))
    {
        preferences.m_AssetFilter = (*pPreferences)["asset_filter"].get<int>();
    }
    if (pPreferences->contains("console_show_info") && (*pPreferences)["console_show_info"].is_boolean())
    {
        preferences.m_ConsoleShowInfo = (*pPreferences)["console_show_info"].get<bool>();
    }
    if (pPreferences->contains("console_show_warnings") && (*pPreferences)["console_show_warnings"].is_boolean())
    {
        preferences.m_ConsoleShowWarnings = (*pPreferences)["console_show_warnings"].get<bool>();
    }
    if (pPreferences->contains("console_show_errors") && (*pPreferences)["console_show_errors"].is_boolean())
    {
        preferences.m_ConsoleShowErrors = (*pPreferences)["console_show_errors"].get<bool>();
    }
    if (pPreferences->contains("console_collapse") && (*pPreferences)["console_collapse"].is_boolean())
    {
        preferences.m_ConsoleCollapse = (*pPreferences)["console_collapse"].get<bool>();
    }
    if (pPreferences->contains("console_clear_on_play") && (*pPreferences)["console_clear_on_play"].is_boolean())
    {
        preferences.m_ConsoleClearOnPlay = (*pPreferences)["console_clear_on_play"].get<bool>();
    }
    if (pPreferences->contains("console_error_pause") && (*pPreferences)["console_error_pause"].is_boolean())
    {
        preferences.m_ConsoleErrorPause = (*pPreferences)["console_error_pause"].get<bool>();
    }
    if (pPreferences->contains("console_auto_scroll") && (*pPreferences)["console_auto_scroll"].is_boolean())
    {
        preferences.m_ConsoleAutoScroll = (*pPreferences)["console_auto_scroll"].get<bool>();
    }
    if (pPreferences->contains("console_max_lines") && (*pPreferences)["console_max_lines"].is_number_integer())
    {
        preferences.m_ConsoleMaxLines = (*pPreferences)["console_max_lines"].get<int>();
    }
    if (pPreferences->contains("disabled_plugins") && (*pPreferences)["disabled_plugins"].is_array())
    {
        preferences.m_vDisabledPlugins = (*pPreferences)["disabled_plugins"].get<std::vector<std::string>>();
    }

    if (preferences.m_TargetFps > 0)
    {
        preferences.m_TargetFps = std::clamp(preferences.m_TargetFps, 30, 240);
    }
    preferences.m_CameraSpeed = std::clamp(preferences.m_CameraSpeed, 0.1f, 20.0f);
    preferences.m_CameraSensitivity = std::clamp(preferences.m_CameraSensitivity, 0.0005f, 0.02f);
    preferences.m_CameraZoomSensitivity = std::clamp(preferences.m_CameraZoomSensitivity, 0.1f, 5.0f);
    preferences.m_CameraFov = std::clamp(preferences.m_CameraFov, 20.0f, 120.0f);
    preferences.m_GameViewAspect = std::clamp(preferences.m_GameViewAspect, 0, 9);
    if (preferences.m_RendererBackend != 0 && preferences.m_RendererBackend != 1 &&
        preferences.m_RendererBackend != 2 && preferences.m_RendererBackend != 3 && preferences.m_RendererBackend != 4)
    {
        preferences.m_RendererBackend = 0;
    }
    if (preferences.m_MsaaSamples != 1 && preferences.m_MsaaSamples != 2 && preferences.m_MsaaSamples != 4 &&
        preferences.m_MsaaSamples != 8)
    {
        preferences.m_MsaaSamples = 1;
    }
    if (preferences.m_GpuPreference < 0 || preferences.m_GpuPreference > 2)
    {
        preferences.m_GpuPreference = 0;
    }
    if (preferences.m_TextureFilter < 0 || preferences.m_TextureFilter > 1)
    {
        preferences.m_TextureFilter = 1;
    }
    preferences.m_InterfaceScale = std::clamp(preferences.m_InterfaceScale, 0.75f, 2.0f);
    preferences.m_BackgroundRed = std::clamp(preferences.m_BackgroundRed, 0, 255);
    preferences.m_BackgroundGreen = std::clamp(preferences.m_BackgroundGreen, 0, 255);
    preferences.m_BackgroundBlue = std::clamp(preferences.m_BackgroundBlue, 0, 255);
    preferences.m_ShadowBias = std::clamp(preferences.m_ShadowBias, 0.0001f, 0.05f);
    preferences.m_ShadowFilterQuality = std::clamp(preferences.m_ShadowFilterQuality, 0, 2);
    preferences.m_Exposure = std::clamp(preferences.m_Exposure, 0.2f, 3.0f);
    preferences.m_BloomStrength = std::clamp(preferences.m_BloomStrength, 0.0f, 1.5f);
    preferences.m_UndoHistoryLimit = std::clamp(preferences.m_UndoHistoryLimit, 10, 500);
    preferences.m_AssetPreviewSize = std::clamp(preferences.m_AssetPreviewSize, 32, 128);
    preferences.m_AssetFilter = std::clamp(preferences.m_AssetFilter, 0, static_cast<int>(EAssetFilter::COUNT) - 1);
    preferences.m_AutosaveIntervalMinutes = std::clamp(preferences.m_AutosaveIntervalMinutes, 1, 60);
    preferences.m_GizmoTranslationSnap = std::clamp(preferences.m_GizmoTranslationSnap, 0.01f, 10.0f);
    preferences.m_GizmoRotationSnap = std::clamp(preferences.m_GizmoRotationSnap, 1.0f, 90.0f);
    preferences.m_GizmoScaleSnap = std::clamp(preferences.m_GizmoScaleSnap, 0.01f, 1.0f);
    if (preferences.m_ShadowMapSize != 512 && preferences.m_ShadowMapSize != 1024 &&
        preferences.m_ShadowMapSize != 2048)
    {
        preferences.m_ShadowMapSize = 1024;
    }
}

int CPreferences::ResolveTargetFps() const
{
    constexpr int FALLBACK_REFRESH_RATE = 60;
    if (m_TargetFps > 0)
    {
        return m_TargetFps;
    }
    const int refreshRate = static_cast<int>(std::lround(GetCurrentMonitorRefreshRate()));
    return refreshRate > 0 ? refreshRate : FALLBACK_REFRESH_RATE;
}

void CPreferences::Save() const
{
    try
    {
        Json preferences = { { "wireframe_enabled", m_WireframeEnabled },
                             { "show_grid", m_ShowGrid },
                             { "show_fog", m_ShowFog },
                             { "show_axes", m_ShowAxes },
                             { "show_colliders", m_ShowColliders },
                             { "limit_fps", m_LimitFps },
                             { "target_fps", m_TargetFps },
                             { "camera_speed", m_CameraSpeed },
                             { "camera_sensitivity", m_CameraSensitivity },
                             { "camera_zoom_sensitivity", m_CameraZoomSensitivity },
                             { "orbit_camera", m_OrbitCamera },
                             { "camera_fov", m_CameraFov },
                             { "game_view_aspect", m_GameViewAspect },
                             { "game_maximize_on_play", m_GameMaximizeOnPlay },
                             { "game_mute_audio", m_GameMuteAudio },
                             { "game_simulate_touch", m_GameSimulateTouch },
                             { "game_stats", m_GameStats },
                             { "game_gizmos", m_GameGizmos },
                             { "game_debug_draw", m_GameDebugDraw },
                             { "game_colliders", m_GameColliders },
                             { "scene_visible_layers", m_SceneVisibleLayers },
                             { "background_red", m_BackgroundRed },
                             { "background_green", m_BackgroundGreen },
                             { "background_blue", m_BackgroundBlue },
                             { "autosave_enabled", m_AutosaveEnabled },
                             { "autosave_backup_enabled", m_AutosaveBackupEnabled },
                             { "autosave_interval_minutes", m_AutosaveIntervalMinutes },
                             { "gizmo_snap_enabled", m_GizmoSnapEnabled },
                             { "gizmo_local_space", m_GizmoLocalSpace },
                             { "gizmo_pivot_center", m_GizmoPivotCenter },
                             { "gizmo_translation_snap", m_GizmoTranslationSnap },
                             { "gizmo_rotation_snap", m_GizmoRotationSnap },
                             { "gizmo_scale_snap", m_GizmoScaleSnap },
                             { "show_bounding_boxes", m_ShowBoundingBoxes },
                             { "show_selection_visualization", m_ShowSelectionVisualization },
                             { "selection_red", m_SelectionRed },
                             { "selection_green", m_SelectionGreen },
                             { "selection_blue", m_SelectionBlue },
                             { "wireframe_red", m_WireframeRed },
                             { "wireframe_green", m_WireframeGreen },
                             { "wireframe_blue", m_WireframeBlue },
                             { "bounds_red", m_BoundsRed },
                             { "bounds_green", m_BoundsGreen },
                             { "bounds_blue", m_BoundsBlue },
                             { "confirm_delete", m_ConfirmDelete },
                             { "focus_on_selection", m_FocusOnSelection },
                             { "shadows_enabled", m_ShadowsEnabled },
                             { "shadow_map_size", m_ShadowMapSize },
                             { "shadow_bias", m_ShadowBias },
                             { "shadow_filter_quality", m_ShadowFilterQuality },
                             { "skybox_enabled", m_SkyboxEnabled },
                             { "frustum_culling_enabled", m_FrustumCullingEnabled },
                             { "tone_mapping_enabled", m_ToneMappingEnabled },
                             { "exposure", m_Exposure },
                             { "bloom_strength", m_BloomStrength },
                             { "undo_history_limit", m_UndoHistoryLimit },
                             { "vsync_enabled", m_VsyncEnabled },
                             { "interface_scale", m_InterfaceScale },
                             { "light_theme", m_LightTheme },
                             { "theme", m_ThemeName },
                             { "code_editor", GetCodeEditorName(m_CodeEditor) },
                             { "show_light_helpers", m_ShowLightHelpers },
                             { "show_cameras", m_ShowCameras },
                             { "renderer_backend", m_RendererBackend },
                             { "msaa_samples", m_MsaaSamples },
                             { "gpu_preference", m_GpuPreference },
                             { "texture_filter", m_TextureFilter },
                             { "confirm_exit", m_ConfirmExit },
                             { "open_last_project", m_OpenLastProject },
                             { "check_for_updates", m_CheckForUpdates },
                             { "skipped_update_version", m_SkippedUpdateVersion },
                             { "last_project_path", m_LastProjectPath },
                             { "show_hierarchy", m_ShowHierarchy },
                             { "show_inspector", m_ShowInspector },
                             { "show_assets", m_ShowAssets },
                             { "show_scene", m_ShowScene },
                             { "asset_preview_size", m_AssetPreviewSize },
                             { "asset_filter", m_AssetFilter },
                             { "console_show_info", m_ConsoleShowInfo },
                             { "console_show_warnings", m_ConsoleShowWarnings },
                             { "console_show_errors", m_ConsoleShowErrors },
                             { "console_collapse", m_ConsoleCollapse },
                             { "console_clear_on_play", m_ConsoleClearOnPlay },
                             { "console_error_pause", m_ConsoleErrorPause },
                             { "console_auto_scroll", m_ConsoleAutoScroll },
                             { "console_max_lines", m_ConsoleMaxLines } };

        preferences["disabled_plugins"] = Json::array();
        for (const std::string& pluginPath : m_vDisabledPlugins)
        {
            preferences["disabled_plugins"].push_back(pluginPath);
        }

        Json config;
        std::ifstream in("config.json");
        if (in.is_open())
        {
            try
            {
                in >> config;
            }
            catch (...)
            {
                config = Json::object();
            }
        }
        config["editor_preferences"] = preferences;

        std::ofstream out("config.json");
        if (out.is_open())
        {
            out << config.dump(4);
        }
    }
    catch (const std::exception& exception)
    {
        std::cerr << "Failed to save config.json: " << exception.what() << '\n';
    }
}

void CPreferences::Load()
{
    std::ifstream configFile("config.json");
    if (configFile.is_open())
    {
        try
        {
            Json config;
            configFile >> config;
            if (config.contains("editor_preferences"))
            {
                ReadPreferences(*this, config);
                std::filesystem::remove("editor_preferences.json");
                return;
            }
        }
        catch (...)
        {
        }
    }

    std::ifstream legacyFile("editor_preferences.json");
    if (legacyFile.is_open())
    {
        try
        {
            Json legacyPreferences;
            legacyFile >> legacyPreferences;
            ReadPreferences(*this, legacyPreferences);
            Save();
            std::filesystem::remove("editor_preferences.json");
            return;
        }
        catch (...)
        {
        }
    }

    Save();
}

void CPreferences::LoadFromPath(const std::filesystem::path& configPath)
{
    std::ifstream configFile(configPath);
    if (!configFile.is_open())
    {
        return;
    }
    try
    {
        Json config;
        configFile >> config;
        if (config.contains("editor_preferences"))
        {
            ReadPreferences(*this, config);
        }
    }
    catch (...)
    {
    }
}
