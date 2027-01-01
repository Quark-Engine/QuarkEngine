cmake_minimum_required(VERSION 3.16)
project(QuarkEngine)

if(MSVC)
    add_compile_options(/MP)
elseif(MINGW)
    add_compile_options($<$<CONFIG:Release>:-O2>)
endif()

execute_process(
    COMMAND git rev-parse --short=7 HEAD
    WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
    OUTPUT_VARIABLE QUARK_ENGINE_BUILD
    OUTPUT_STRIP_TRAILING_WHITESPACE
    ERROR_QUIET
    RESULT_VARIABLE GIT_REV_PARSE_RESULT
)
if(NOT GIT_REV_PARSE_RESULT EQUAL 0 OR QUARK_ENGINE_BUILD STREQUAL "")
    set(QUARK_ENGINE_BUILD "unknown")
    message(WARNING "Git commit hash unavailable; build number will be 'unknown'.")
endif()
string(TIMESTAMP QUARK_ENGINE_BUILD_DATE "%Y-%m-%d" UTC)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(BUILD_ENGINE "Build Quark Engine" ON)
option(QUARK_BUILD_TESTS "Build Quark Engine unit tests" OFF)
option(BUILD_PLUGIN "Build Plugin" OFF)

set(QC_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(QC_ENABLE_OPENGL ON CACHE BOOL "" FORCE)
set(QC_ENABLE_VULKAN ON CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(BUILD_GAMES    OFF CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS    ON CACHE BOOL "" FORCE)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(CMAKE_SKIP_BUILD_RPATH FALSE)
set(CMAKE_BUILD_WITH_INSTALL_RPATH TRUE)
set(CMAKE_INSTALL_RPATH_USE_LINK_PATH TRUE)
if(APPLE)
    set(CMAKE_INSTALL_RPATH "@loader_path")
elseif(UNIX)
    set(CMAKE_INSTALL_RPATH "$ORIGIN")
endif()

include_directories(
    ${CMAKE_SOURCE_DIR}/quark-libs/QuarkCore/include
    ${CMAKE_SOURCE_DIR}/quark-libs/imgui/include
    ${CMAKE_SOURCE_DIR}/imgui
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/src/plugins
    ${CMAKE_SOURCE_DIR}/src
)

set(QUARK_ENGINE_RUNTIME_SOURCES
    quark-libs/imgui/include/imgui.cpp
    quark-libs/imgui/include/imgui_draw.cpp
    quark-libs/imgui/include/imgui_widgets.cpp
    quark-libs/imgui/include/imgui_tables.cpp
    imgui/imgui_impl_sdl3.cpp
    imgui/imgui_impl_opengl3.cpp
    src/ImGuizmo.cpp
    src/application_scene_renderer.cpp
    src/assets/asset_library.cpp
    src/assets/preview_cache.cpp
    src/assets/texture_cache.cpp
    src/assets/texture_metadata_store.cpp
    src/component.cpp
    src/editable_mesh.cpp
    src/engine/component_factory_registry.cpp
    src/engine/cpu_task_pool.cpp
    src/engine/material_texture_restore.cpp
    src/engine/entity_resources.cpp
    src/engine/material_loader.cpp
    src/engine/runtime_application.cpp
    src/engine/runtime_console.cpp
    src/dynamic_library.cpp
    src/engine/runtime_plugin_bridge.cpp
    src/engine/scene_document.cpp
    src/engine/scene_upgrade.cpp
    src/engine/scene_package.cpp
    src/engine/scene_runtime.cpp
    src/engine/physics_world.cpp
    src/engine/physics_layers.cpp
    src/engine/transform.cpp
    src/engine/canvas_builtin_sprites.cpp
    src/engine/canvas_controls.cpp
    src/engine/canvas_draw.cpp
    src/engine/canvas_geometry.cpp
    src/engine/canvas_hierarchy.cpp
    src/engine/canvas_selectable.cpp
    src/engine/canvas_system.cpp
    src/engine/canvas_system_controls.cpp
    src/engine/canvas_system_interaction.cpp
    src/engine/canvas_system_render.cpp
    src/engine/canvas_text.cpp
    src/engine/ui_layout.cpp
    src/engine/ui_navigation.cpp
    src/engine/localization.cpp
    src/engine/profiler.cpp
    src/engine/asset_paths.cpp
    src/engine/pixel_perfect_renderer.cpp
    src/engine/post_process_renderer.cpp
    src/engine/post_process_settings.cpp
    src/engine/fog_settings.cpp
    src/engine/directory_scanner.cpp
    src/engine/scene_files.cpp
    src/engine/audio_system.cpp
    src/engine/particle_component.cpp
    src/engine/particle_emitter.cpp
    src/engine/particle_geometry.cpp
    src/engine/particle_settings.cpp
    src/engine/particle_system.cpp
    src/engine/physics2d_components.cpp
    src/engine/physics2d_geometry.cpp
    src/engine/physics2d_world.cpp
    src/engine/light_2d_component.cpp
    src/engine/light_2d_geometry.cpp
    src/engine/light_2d_renderer.cpp
    src/engine/shadow_caster_2d_component.cpp
    src/engine/sorted_renderer.cpp
    src/engine/sorting_layers.cpp
    src/engine/sprite_component.cpp
    src/engine/animation_assets.cpp
    src/engine/animation_bindings.cpp
    src/engine/skeletal_animation.cpp
    src/engine/skeleton_pose.cpp
    src/engine/root_motion.cpp
    src/engine/humanoid.cpp
    src/engine/blend_tree.cpp
    src/engine/animator_ik.cpp
    src/engine/animation_clip.cpp
    src/engine/animator.cpp
    src/engine/animator_component.cpp
    src/engine/component_state.cpp
    src/engine/tilemap_component.cpp
    src/engine/tilemap_geometry.cpp
    src/engine/tile_collider_cache.cpp
    src/engine/collider_mesh_cache.cpp
    src/engine/directional_shadow.cpp
    src/engine/tile_edge_cache.cpp
    src/engine/tilemap_render_cache.cpp
    src/engine/tilemap_rules.cpp
    src/engine/loading_progress.cpp
    src/engine/sprite_geometry.cpp
    src/engine/sprite_system.cpp
    src/engine/process_runner.cpp
    src/engine/bitmap_font.cpp
    src/entity.cpp
    src/lighting.cpp
    src/models.cpp
    src/shared_model_cache.cpp
    src/input_map.cpp
    src/project.cpp
    src/scene.cpp
    src/tex.cpp
    src/text_mesh.cpp
    src/engine/glyph_triangulator.cpp
    src/editor/editor_preferences.cpp
    src/editor/editor_utils.cpp
    src/engine/ui_clip.cpp
    src/engine/ui_dropdown_list.cpp
    src/engine/ui_font_cache.cpp
    src/engine/ui_text.cpp
    src/engine/ui_text_editor.cpp
    src/scripting/script_component.cpp
    src/scripting/script_build_diagnostics.cpp
    src/scripting/script_call_guard.cpp
    src/scripting/script_debug_info.cpp
    src/scripting/script_engine.cpp
    src/scripting/script_animation.cpp
    src/scripting/script_builder.cpp
    src/scripting/script_callbacks_animator.cpp
    src/scripting/script_callbacks_animator_ik.cpp
    src/scripting/script_callbacks_application.cpp
    src/scripting/script_callbacks_audio.cpp
    src/scripting/script_callbacks_camera.cpp
    src/scripting/script_callbacks_debug.cpp
    src/scripting/script_callbacks_event.cpp
    src/scripting/script_callbacks_input.cpp
    src/scripting/script_callbacks_particle.cpp
    src/scripting/script_callbacks_physics.cpp
    src/scripting/script_callbacks_render.cpp
    src/scripting/script_callbacks_save.cpp
    src/scripting/script_callbacks_scene.cpp
    src/scripting/script_callbacks_light_2d.cpp
    src/scripting/script_callbacks_sprite.cpp
    src/scripting/script_callbacks_ui.cpp
    src/scripting/script_camera_view.cpp
    src/scripting/script_engine_scenes.cpp
    src/scripting/script_engine_saves.cpp
    src/scripting/script_entity_wrappers.cpp
    src/scripting/script_events.cpp
    src/scripting/script_field_accessors.cpp
    src/scripting/script_header_parser.cpp
    src/scripting/script_log.cpp
    src/scripting/script_persistent_data.cpp
    src/scripting/script_timers.cpp
    src/scripting/script_touch_input.cpp
    src/scripting/script_ui_clicks.cpp
    src/scripting/script_imgui_layer.cpp
    src/scripting/script_ide_project.cpp
    src/scripting/script_project_layout.cpp
    src/scripting/script_scene_loader.cpp
    src/scripting/script_template.cpp
    src/scripting/script_tween.cpp
    src/engine/console_commands.cpp
    src/scripting/player_prefs.cpp
    src/scripting/save_data_json.cpp
    src/scripting/save_store.cpp
    src/engine/bundled_devkit.cpp
    src/engine/scene_camera.cpp
    src/engine/scene_debug_draw.cpp
)

if(ANDROID)
    include("${CMAKE_SOURCE_DIR}/cmake/QuarkEngineAndroid.cmake")
    return()
endif()

add_subdirectory(quark-libs/QuarkCore)

if(WIN32)
    target_compile_definitions(QuarkCore PRIVATE QUARKCORE_BUILD_DLL)
endif()

add_library(QuarkCoreRuntime SHARED src/engine/quark_core_exports.cpp)
target_include_directories(QuarkCoreRuntime PRIVATE
    ${CMAKE_SOURCE_DIR}/quark-libs/QuarkCore/include
)
target_compile_definitions(QuarkCoreRuntime PRIVATE QUARKCORE_BUILD_DLL)
target_link_libraries(QuarkCoreRuntime PRIVATE QuarkCore-Combined)
if(MSVC)
    target_link_options(QuarkCoreRuntime PRIVATE
        "/WHOLEARCHIVE:$<TARGET_FILE:QuarkCore-Combined>"
        "/WHOLEARCHIVE:$<TARGET_FILE:QuarkCore>"
        "$<$<CONFIG:Debug>:/DEBUG:FASTLINK>"
        "$<$<CONFIG:Debug>:/IGNORE:4099>"
    )
elseif(APPLE)
    target_link_libraries(QuarkCoreRuntime PRIVATE
        "-Wl,-force_load,$<TARGET_FILE:QuarkCore-Combined>"
        "-Wl,-force_load,$<TARGET_FILE:QuarkCore>"
    )
    add_dependencies(QuarkCoreRuntime QuarkCore-Combined)
elseif((UNIX OR MINGW) AND CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_link_libraries(QuarkCoreRuntime PRIVATE
        "-Wl,--whole-archive"
        "$<TARGET_FILE:QuarkCore-Combined>"
        "$<TARGET_FILE:QuarkCore>"
        "-Wl,--no-whole-archive"
    )
    add_dependencies(QuarkCoreRuntime QuarkCore-Combined)
endif()

set_target_properties(QuarkCoreRuntime PROPERTIES
    PREFIX ""
    OUTPUT_NAME "QuarkCore"
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>
    ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>
)

if(UNIX AND NOT APPLE AND CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    foreach(QUARKCORE_TARGET IN ITEMS QuarkCore QuarkCore-OpenGL QuarkCore-Vulkan QuarkCore-Combined)
        if(TARGET ${QUARKCORE_TARGET})
            target_compile_options(${QUARKCORE_TARGET} PRIVATE
                -Wno-format-truncation
                -Wno-missing-field-initializers
                -Wno-unused-parameter
                -Wno-unused-variable
            )
        endif()
    endforeach()
endif()

add_library(imgui SHARED
    quark-libs/imgui/include/imgui.cpp
    quark-libs/imgui/include/imgui_draw.cpp
    quark-libs/imgui/include/imgui_widgets.cpp
    quark-libs/imgui/include/imgui_tables.cpp
    imgui/imgui_impl_sdl3.cpp
    src/ImGuizmo.cpp
)

add_library(QuarkEngineRuntime SHARED ${QUARK_ENGINE_RUNTIME_SOURCES})

if(WIN32)
    target_sources(QuarkEngineRuntime PRIVATE imgui/imgui_impl_dx11.cpp imgui/imgui_impl_dx12.cpp)
    if(MINGW)
        target_link_libraries(QuarkEngineRuntime PRIVATE MinGW::d3d11 MinGW::dxgi MinGW::d3dcompiler)
    else()
        target_link_libraries(QuarkEngineRuntime PRIVATE d3d11 dxgi d3dcompiler)
    endif()
endif()
target_include_directories(QuarkEngineRuntime PRIVATE
    ${CMAKE_SOURCE_DIR}/quark-libs/imgui/include
    ${CMAKE_SOURCE_DIR}/imgui
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/include
)
target_compile_definitions(QuarkEngineRuntime PRIVATE
    QC_ENABLE_OPENGL
    QUARKENGINE_RUNTIME_BUILD
    "QUARK_ENGINE_SOURCE_DIR=\"${CMAKE_SOURCE_DIR}\""
)
target_compile_definitions(QuarkEngineRuntime PRIVATE
    $<$<CONFIG:Debug>:QUARK_ENGINE_DEBUG_BUILD>
)
if(WIN32)
    target_compile_definitions(QuarkEngineRuntime PRIVATE QC_ENABLE_D3D11 QC_ENABLE_D3D12)
endif()
target_link_libraries(QuarkEngineRuntime PRIVATE
    QuarkCoreRuntime
    SDL3::SDL3
    assimp::assimp
    freetype
    OpenAL::OpenAL
)
if(WIN32)
    target_compile_definitions(QuarkEngineRuntime PRIVATE
        BUILD_LIBTYPE_SHARED
        IMGUI_API=__declspec\(dllexport\)
        IMGUI_IMPL_API=__declspec\(dllexport\)
    )
else()
    target_compile_definitions(QuarkEngineRuntime PRIVATE
        BUILD_LIBTYPE_SHARED
        "IMGUI_API=__attribute__((visibility(\"default\")))"
        "IMGUI_IMPL_API=__attribute__((visibility(\"default\")))"
    )
endif()
if(MSVC)
    target_link_options(QuarkEngineRuntime PRIVATE
        "$<$<CONFIG:Debug>:/DEBUG:FASTLINK>"
    )
endif()
set_source_files_properties(
    quark-libs/imgui/include/imgui.cpp
    quark-libs/imgui/include/imgui_draw.cpp
    quark-libs/imgui/include/imgui_widgets.cpp
    quark-libs/imgui/include/imgui_tables.cpp
    imgui/imgui_impl_sdl3.cpp
    imgui/imgui_impl_opengl3.cpp
    imgui/imgui_impl_dx11.cpp
    imgui/imgui_impl_dx12.cpp
    src/ImGuizmo.cpp
    PROPERTIES SKIP_PRECOMPILE_HEADERS ON
)
target_precompile_headers(QuarkEngineRuntime PRIVATE
    <algorithm>
    <array>
    <cmath>
    <cstdint>
    <filesystem>
    <functional>
    <memory>
    <string>
    <unordered_map>
    <unordered_set>
    <vector>
    <nlohmann/json.hpp>
    <QuarkCore/QuarkCore.hpp>
)
set_target_properties(QuarkEngineRuntime PROPERTIES
    PREFIX ""
    OUTPUT_NAME "QuarkEngine"
    PDB_NAME "QuarkEngineRuntime"
    ARCHIVE_OUTPUT_NAME "QuarkEngineRuntime"
    WINDOWS_EXPORT_ALL_SYMBOLS ON
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>
    ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>
)

add_library(imgui-opengl SHARED imgui/imgui_impl_opengl3.cpp)
add_library(imgui-vulkan SHARED imgui/imgui_impl_vulkan.cpp)
if(WIN32)
    add_library(imgui-direct3d11 SHARED imgui/imgui_impl_dx11.cpp)
    add_library(imgui-direct3d12 SHARED imgui/imgui_impl_dx12.cpp)
endif()

target_include_directories(imgui PUBLIC
    ${CMAKE_SOURCE_DIR}/quark-libs/imgui/include
    ${CMAKE_SOURCE_DIR}/imgui
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/include
    ${CMAKE_SOURCE_DIR}/quark-libs/freetype/include
)

target_link_libraries(imgui PUBLIC
    SDL3::SDL3
)

foreach(IMGUI_BACKEND_TARGET IN ITEMS imgui-opengl imgui-vulkan)
    target_include_directories(${IMGUI_BACKEND_TARGET} PUBLIC
        ${CMAKE_SOURCE_DIR}/quark-libs/imgui/include
        ${CMAKE_SOURCE_DIR}/imgui
    )
    target_link_libraries(${IMGUI_BACKEND_TARGET} PUBLIC imgui)
    if(WIN32)
        target_compile_definitions(${IMGUI_BACKEND_TARGET} PRIVATE
            IMGUI_API=__declspec\(dllimport\)
            IMGUI_IMPL_API=__declspec\(dllexport\)
        )
    else()
        target_compile_definitions(${IMGUI_BACKEND_TARGET} PRIVATE
            "IMGUI_API=__attribute__((visibility(\"default\")))"
            "IMGUI_IMPL_API=__attribute__((visibility(\"default\")))"
        )
    endif()
endforeach()
target_link_libraries(imgui-vulkan PUBLIC Vulkan::Vulkan)
if(WIN32)
    target_include_directories(imgui-direct3d11 PUBLIC
        ${CMAKE_SOURCE_DIR}/quark-libs/imgui/include
        ${CMAKE_SOURCE_DIR}/imgui
    )
    if(MINGW)
        target_link_libraries(imgui-direct3d11 PUBLIC imgui MinGW::d3d11 MinGW::d3dcompiler)
    else()
        target_link_libraries(imgui-direct3d11 PUBLIC imgui d3d11 d3dcompiler)
    endif()
    target_compile_definitions(imgui-direct3d11 PRIVATE
        IMGUI_API=__declspec\(dllimport\)
        IMGUI_IMPL_API=__declspec\(dllexport\)
    )
    target_include_directories(imgui-direct3d12 PUBLIC
        ${CMAKE_SOURCE_DIR}/quark-libs/imgui/include
        ${CMAKE_SOURCE_DIR}/imgui
    )
    if(MINGW)
        target_link_libraries(imgui-direct3d12 PUBLIC imgui MinGW::dxgi MinGW::d3dcompiler)
    else()
        target_link_libraries(imgui-direct3d12 PUBLIC imgui dxgi d3dcompiler)
    endif()
    target_compile_definitions(imgui-direct3d12 PRIVATE
        IMGUI_API=__declspec\(dllimport\)
        IMGUI_IMPL_API=__declspec\(dllexport\)
    )
endif()

if(WIN32)
    target_compile_definitions(imgui
        PRIVATE BUILD_LIBTYPE_SHARED
        PRIVATE IMGUI_API=__declspec\(dllexport\)
    )
else()
    target_compile_definitions(imgui
        PRIVATE BUILD_LIBTYPE_SHARED
        PRIVATE "IMGUI_API=__attribute__((visibility(\"default\")))"
    )
endif()

set_target_properties(imgui PROPERTIES
    PREFIX ""
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>
    ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>
)

if(APPLE)
    set_target_properties(imgui PROPERTIES
        BUILD_RPATH "@loader_path"
        INSTALL_RPATH "@loader_path"
    )

    set_target_properties(imgui-opengl imgui-vulkan PROPERTIES
        PREFIX ""
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>
        LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>
        ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>
    )
    if(WIN32)
        set_target_properties(imgui-direct3d11 imgui-direct3d12 PROPERTIES
            PREFIX ""
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>
            LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>
            ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>
        )
    endif()
elseif(UNIX)
    set_target_properties(imgui PROPERTIES
        BUILD_RPATH "$ORIGIN"
        INSTALL_RPATH "$ORIGIN"
    )
endif()

if(BUILD_ENGINE OR QUARK_BUILD_TESTS)
    add_library(QuarkEngineCore STATIC
        src/engine/ui_clip.cpp
        src/engine/ui_dropdown_list.cpp
        src/engine/ui_font_cache.cpp
        src/engine/ui_text.cpp
        src/engine/ui_text_editor.cpp
        src/dynamic_library.cpp
        src/component.cpp
        src/editable_mesh.cpp
        src/engine/cpu_task_pool.cpp
        src/engine/scene_document.cpp
        src/engine/scene_upgrade.cpp
        src/engine/material_texture_restore.cpp
        src/engine/entity_resources.cpp
        src/engine/physics_world.cpp
        src/engine/physics_layers.cpp
        src/engine/transform.cpp
        src/engine/canvas_builtin_sprites.cpp
        src/engine/canvas_controls.cpp
        src/engine/canvas_draw.cpp
        src/engine/canvas_geometry.cpp
        src/engine/canvas_hierarchy.cpp
        src/engine/canvas_selectable.cpp
        src/engine/canvas_system.cpp
        src/engine/canvas_system_controls.cpp
        src/engine/canvas_system_interaction.cpp
        src/engine/canvas_system_render.cpp
        src/engine/canvas_text.cpp
        src/engine/ui_layout.cpp
        src/engine/ui_navigation.cpp
        src/engine/localization.cpp
        src/engine/profiler.cpp
        src/engine/asset_paths.cpp
    src/engine/pixel_perfect_renderer.cpp
        src/engine/post_process_renderer.cpp
        src/engine/post_process_settings.cpp
        src/engine/fog_settings.cpp
        src/engine/scene_files.cpp
        src/engine/audio_system.cpp
        src/engine/particle_component.cpp
        src/engine/particle_emitter.cpp
        src/engine/particle_geometry.cpp
        src/engine/particle_settings.cpp
        src/engine/particle_system.cpp
        src/engine/physics2d_components.cpp
        src/engine/physics2d_geometry.cpp
        src/engine/physics2d_world.cpp
        src/engine/light_2d_component.cpp
        src/engine/light_2d_geometry.cpp
        src/engine/light_2d_renderer.cpp
        src/engine/shadow_caster_2d_component.cpp
        src/engine/sorted_renderer.cpp
        src/engine/sorting_layers.cpp
        src/engine/sprite_component.cpp
        src/engine/animation_assets.cpp
        src/engine/animation_bindings.cpp
        src/engine/skeletal_animation.cpp
        src/engine/skeleton_pose.cpp
        src/engine/root_motion.cpp
        src/engine/humanoid.cpp
        src/engine/blend_tree.cpp
        src/engine/animator_ik.cpp
        src/engine/animation_clip.cpp
        src/engine/animator.cpp
        src/engine/animator_component.cpp
        src/engine/component_state.cpp
        src/engine/tilemap_component.cpp
        src/engine/tilemap_geometry.cpp
        src/engine/tile_collider_cache.cpp
        src/engine/collider_mesh_cache.cpp
        src/engine/directional_shadow.cpp
        src/engine/tile_edge_cache.cpp
        src/engine/tilemap_render_cache.cpp
        src/engine/tilemap_rules.cpp
        src/engine/loading_progress.cpp
        src/engine/sprite_geometry.cpp
        src/engine/sprite_system.cpp
        src/engine/process_runner.cpp
        src/engine/update_checker.cpp
        src/engine/bitmap_font.cpp
        src/assets/texture_metadata_store.cpp
        src/engine/component_factory_registry.cpp
        src/entity.cpp
        src/editor/editor_hierarchy_utils.cpp
        src/lighting.cpp
        src/input_map.cpp
        src/scripting/script_component.cpp
        src/scripting/script_build_diagnostics.cpp
        src/scripting/script_call_guard.cpp
        src/scripting/script_debug_info.cpp
        src/scripting/script_engine.cpp
        src/scripting/script_animation.cpp
        src/scripting/script_builder.cpp
        src/scripting/script_callbacks_animator.cpp
        src/scripting/script_callbacks_animator_ik.cpp
        src/scripting/script_callbacks_application.cpp
        src/scripting/script_callbacks_audio.cpp
        src/scripting/script_callbacks_camera.cpp
        src/scripting/script_callbacks_debug.cpp
        src/scripting/script_callbacks_event.cpp
        src/scripting/script_callbacks_input.cpp
        src/scripting/script_callbacks_particle.cpp
        src/scripting/script_callbacks_physics.cpp
        src/scripting/script_callbacks_render.cpp
        src/scripting/script_callbacks_save.cpp
        src/scripting/script_callbacks_scene.cpp
        src/scripting/script_callbacks_light_2d.cpp
        src/scripting/script_callbacks_sprite.cpp
        src/scripting/script_callbacks_ui.cpp
        src/scripting/script_camera_view.cpp
        src/scripting/script_engine_scenes.cpp
        src/scripting/script_engine_saves.cpp
        src/scripting/script_entity_wrappers.cpp
        src/scripting/script_events.cpp
        src/scripting/script_field_accessors.cpp
        src/scripting/script_header_parser.cpp
        src/scripting/script_log.cpp
        src/scripting/script_persistent_data.cpp
        src/scripting/script_timers.cpp
        src/scripting/script_touch_input.cpp
        src/scripting/script_ui_clicks.cpp
        src/scripting/script_imgui_layer.cpp
        src/scripting/script_ide_project.cpp
        src/scripting/script_project_layout.cpp
        src/scripting/script_scene_loader.cpp
        src/scripting/script_template.cpp
        src/scripting/script_tween.cpp
        src/engine/console_commands.cpp
        src/scripting/player_prefs.cpp
        src/scripting/save_data_json.cpp
        src/scripting/save_store.cpp
        src/engine/bundled_devkit.cpp
        src/shared_model_cache.cpp
        src/engine/component_properties.cpp
        src/engine/scene_camera.cpp
        src/engine/scene_debug_draw.cpp
    )

    target_include_directories(QuarkEngineCore PUBLIC
        ${CMAKE_SOURCE_DIR}/quark-libs/QuarkCore/include
        ${CMAKE_SOURCE_DIR}/quark-libs/imgui/include
        ${CMAKE_SOURCE_DIR}/imgui
        ${CMAKE_SOURCE_DIR}/include
        ${CMAKE_SOURCE_DIR}/src
    )

    target_link_libraries(QuarkEngineCore PUBLIC
        QuarkCore-Combined
    )

    if(WIN32)
        target_compile_definitions(QuarkEngineCore PRIVATE
            USE_LIBTYPE_SHARED
            IMGUI_API=__declspec\(dllimport\)
        )
    else()
        target_compile_definitions(QuarkEngineCore PRIVATE
            USE_LIBTYPE_SHARED
            "IMGUI_API=__attribute__((visibility(\"default\")))"
        )
    endif()

    target_compile_definitions(QuarkEngineCore PRIVATE
        QUARKENGINE_BUILD
        QUARKCORE_STATIC
        "QUARK_ENGINE_SOURCE_DIR=\"${CMAKE_SOURCE_DIR}\""
    )

    target_precompile_headers(QuarkEngineCore PRIVATE
        <algorithm>
        <array>
        <cmath>
        <cstdint>
        <filesystem>
        <functional>
        <memory>
        <string>
        <unordered_map>
        <unordered_set>
        <vector>
        <nlohmann/json.hpp>
        <QuarkCore/QuarkCore.hpp>
    )
endif()

if(BUILD_ENGINE)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin)

    set(EDITOR_FILES
        src/editor/editor_assets.cpp
        src/editor/editor_components_ui.cpp
        src/editor/editor_console.cpp
        src/editor/editor_component_widgets.cpp
        src/editor/editor_2d_components_ui.cpp
        src/editor/editor_3d_components_ui.cpp
        src/editor/editor_add_component_popup.cpp
        src/editor/editor_gui_components_ui.cpp
        src/editor/editor_gui_layout_components_ui.cpp
        src/editor/editor_material_component_ui.cpp
        src/editor/editor_particle_component_ui.cpp
        src/editor/editor_rect_transform_ui.cpp
        src/editor/editor_script_component_ui.cpp
        src/editor/editor_tilemap_component_ui.cpp
        src/editor/editor_desktop.cpp
        src/editor/visual_studio_launcher.cpp
        src/editor/editor_entity.cpp
        src/editor/editor_entity_clipboard.cpp
        src/editor/editor_curve_widgets.cpp
        src/editor/editor_lighting_window.cpp
        src/editor/editor_localization_window.cpp
        src/editor/editor_multi_edit.cpp
        src/editor/editor_component_clipboard.cpp
        src/editor/editor_component_commands.cpp
        src/editor/editor_hierarchy_filter.cpp
        src/editor/editor_asset_mover.cpp
        src/editor/editor_asset_filter.cpp
        src/editor/editor_asset_previews.cpp
        src/editor/editor_particle_preview.cpp
        src/editor/editor_profiler_window.cpp
        src/editor/editor_animation_assets.cpp
        src/editor/editor_animation_clipboard.cpp
        src/editor/editor_animation_undo.cpp
        src/editor/editor_animation_window.cpp
        src/editor/editor_animator_preview.cpp
        src/editor/editor_model_animations.cpp
        src/editor/editor_animator_fields.cpp
        src/editor/editor_animator_window.cpp
        src/editor/editor_blend_tree.cpp
        src/editor/editor_prefab_stage.cpp
        src/editor/editor_entity_commands.cpp
        src/editor/editor_gizmo.cpp
        src/editor/editor_grid.cpp
        src/editor/editor_language_catalog.cpp
        src/editor/editor_layout.cpp
        src/editor/editor_mesh_edit.cpp
        src/editor/editor_polygon_edit.cpp
        src/editor/editor_scene_drop.cpp
        src/editor/editor_collider_gizmos.cpp
        src/editor/editor_light_gizmos.cpp
        src/editor/editor_game_view.cpp
        src/editor/editor_scene_toolbar.cpp
        src/editor/editor_toolbar_widgets.cpp
        src/editor/editor_scene_file.cpp
        src/editor/editor_scene_picker.cpp
        src/editor/editor_scene_view2d.cpp
        src/editor/editor_tilemap_brush.cpp
        src/editor/editor_status_bar.cpp
        src/editor/editor_theme.cpp
        src/editor/editor_ui.cpp
        src/editor/editor_utils.cpp
        src/editor/editor_viewers.cpp
        src/editor/editor.cpp
        src/editor/editor_preferences.cpp
        src/editor/editor_file_utils.cpp
        src/editor/runtime_builder.cpp
        src/editor/android_builder.cpp
        src/editor/android_installer.cpp
        src/editor/android_toolchain.cpp
        src/editor/apk_archive.cpp
        src/editor/editor_android_settings.cpp
        src/editor/editor_build_window.cpp
        src/editor/file_hash.cpp
    )

    set(SOURCE_FILES
        src/application.cpp
        src/application_plugin_bridge.cpp
        src/application_scene_renderer.cpp
        src/camera.cpp
        src/command_line.cpp
        src/assets/asset_library.cpp
        src/engine/directory_scanner.cpp
        src/assets/asset_references.cpp
        src/assets/preview_cache.cpp
        src/assets/texture_cache.cpp
        src/engine/scene_package.cpp
        src/engine/scene_runtime.cpp
        src/engine/material_loader.cpp
        src/hub.cpp
        src/hub_plugin_manager.cpp
        src/hub_widgets.cpp
        src/language_manager.cpp
        src/update_notice.cpp
        src/main.cpp
        src/project_loading_screen.cpp
        src/models.cpp
        src/engine/project_templates.cpp
        src/project.cpp
        src/qcImGui.cpp
        src/plugins/plugin_api.cpp
        src/plugins/plugin_manager.cpp
        src/scene.cpp
        src/tex.cpp
        src/text_mesh.cpp
        src/engine/glyph_triangulator.cpp
    )

    add_executable(${PROJECT_NAME} ${SOURCE_FILES} ${EDITOR_FILES})
    add_dependencies(${PROJECT_NAME} QuarkCoreRuntime QuarkEngineRuntime)

    set_target_properties(${PROJECT_NAME} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>
        LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>
        ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>
    )

    if(WIN32)
        target_sources(${PROJECT_NAME} PRIVATE QuarkEngine.rc)

        if(MSVC)
            target_link_options(${PROJECT_NAME} PRIVATE
                "$<$<CONFIG:Release>:/SUBSYSTEM:WINDOWS>"
                "$<$<CONFIG:Release>:/ENTRY:mainCRTStartup>"
                "$<$<CONFIG:Debug>:/DEBUG:FASTLINK>"
                "$<$<CONFIG:Debug>:/IGNORE:4099>"
            )
        else()
            target_link_options(${PROJECT_NAME} PRIVATE
                "$<$<CONFIG:Release>:-mwindows>"
                "$<$<CONFIG:Release>:-Wl,-e,mainCRTStartup>"
            )
        endif()
    endif()

    target_include_directories(${PROJECT_NAME} PRIVATE
        ${CMAKE_SOURCE_DIR}/quark-libs/freetype/include
        ${CMAKE_SOURCE_DIR}/include
    )

    if(WIN32)
        target_compile_definitions(${PROJECT_NAME}
            PRIVATE USE_LIBTYPE_SHARED
            PRIVATE IMGUI_API=__declspec\(dllimport\)
        )
    else()
        target_compile_definitions(${PROJECT_NAME}
            PRIVATE USE_LIBTYPE_SHARED
            PRIVATE "IMGUI_API=__attribute__((visibility(\"default\")))"
        )
    endif()

    target_link_libraries(${PROJECT_NAME} PRIVATE
        QuarkEngineCore
        QuarkCore-Combined
        imgui
        imgui-opengl
        imgui-vulkan
    )
    target_compile_definitions(${PROJECT_NAME} PRIVATE
        QUARKENGINE_BUILD
        QUARKCORE_STATIC
        QUARK_ENGINE_CONFIGURATION="$<CONFIG>"
        $<$<CONFIG:Debug>:QUARK_ENGINE_DEBUG_BUILD>
        QUARK_ENGINE_BUILD="${QUARK_ENGINE_BUILD}"
        QUARK_ENGINE_BUILD_DATE="${QUARK_ENGINE_BUILD_DATE}"
    )
    set_source_files_properties(
        src/editor/editor_desktop.cpp
        src/editor/visual_studio_launcher.cpp
        src/editor/editor_ui.cpp
        PROPERTIES SKIP_PRECOMPILE_HEADERS ON
    )
    target_precompile_headers(${PROJECT_NAME} PRIVATE
        <algorithm>
        <array>
        <cmath>
        <cstdint>
        <filesystem>
        <functional>
        <memory>
        <string>
        <unordered_map>
        <unordered_set>
        <vector>
        <nlohmann/json.hpp>
        <QuarkCore/QuarkCore.hpp>
    )
    if(WIN32)
        target_link_libraries(${PROJECT_NAME} PRIVATE imgui-direct3d11 imgui-direct3d12)
    endif()

    if(WIN32)
        if(MINGW)
            target_link_libraries(${PROJECT_NAME} PRIVATE MinGW::winmm gdi32 MinGW::opengl32)
        else()
            target_link_libraries(${PROJECT_NAME} PRIVATE winmm gdi32 opengl32)
        endif()
    elseif(UNIX AND NOT APPLE)
        target_link_libraries(${PROJECT_NAME} PRIVATE GL m pthread dl rt X11)
    elseif(APPLE)
        target_link_libraries(${PROJECT_NAME} PRIVATE
            "-framework Cocoa"
            "-framework OpenGL"
            "-framework IOKit"
            "-framework CoreAudio"
            "-framework CoreVideo"
        )
    endif()

    if(APPLE)
        set_target_properties(${PROJECT_NAME} PROPERTIES
            BUILD_RPATH "@loader_path"
            INSTALL_RPATH "@loader_path"
        )
    elseif(UNIX)
        set_target_properties(${PROJECT_NAME} PROPERTIES
            BUILD_RPATH "$ORIGIN"
            INSTALL_RPATH "$ORIGIN"
        )
    endif()

    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_SOURCE_DIR}/assets
            $<TARGET_FILE_DIR:${PROJECT_NAME}>/assets
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            ${CMAKE_SOURCE_DIR}/licenses
            $<TARGET_FILE_DIR:${PROJECT_NAME}>/licenses
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            ${CMAKE_SOURCE_DIR}/LICENSE
            ${CMAKE_SOURCE_DIR}/THIRD_PARTY_NOTICES.md
            $<TARGET_FILE_DIR:${PROJECT_NAME}>
        COMMAND ${CMAKE_COMMAND}
            -DQUARK_SOURCE_DIR=${CMAKE_SOURCE_DIR}
            -DQUARK_SDK_DIR=$<TARGET_FILE_DIR:${PROJECT_NAME}>/toolchain/SDK
            -P ${CMAKE_SOURCE_DIR}/cmake/StageSdk.cmake
    )

    set(QUARK_ANDROID_RUNTIME_DIR "${CMAKE_SOURCE_DIR}/toolchain/Android" CACHE PATH
        "Android runtime made by scripts/build_android_runtime.sh")
    if(EXISTS "${QUARK_ANDROID_RUNTIME_DIR}/classes.dex")
        add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${QUARK_ANDROID_RUNTIME_DIR}"
                $<TARGET_FILE_DIR:${PROJECT_NAME}>/toolchain/Android
        )
    endif()

    if(WIN32)
        set(QUARK_RUNTIME_DEVKIT_ARCHIVE "${CMAKE_SOURCE_DIR}/toolchain/windows/devkit/devkit.zip")
        set(QUARK_RUNTIME_DEVKIT_OUTPUT "${CMAKE_BINARY_DIR}/bin/$<CONFIG>/toolchain/windows/devkit")
        set(QUARK_RUNTIME_DEVKIT_STAMP "${CMAKE_BINARY_DIR}/devkit-$<CONFIG>.stamp")
        add_custom_command(
            OUTPUT "${QUARK_RUNTIME_DEVKIT_STAMP}"
            COMMAND ${CMAKE_COMMAND} -E make_directory "${QUARK_RUNTIME_DEVKIT_OUTPUT}"
            COMMAND ${CMAKE_COMMAND} -E copy
                "${QUARK_RUNTIME_DEVKIT_ARCHIVE}"
                "${QUARK_RUNTIME_DEVKIT_OUTPUT}/devkit.zip"
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${CMAKE_SOURCE_DIR}/toolchain/windows/devkit/share/licenses"
                "${QUARK_RUNTIME_DEVKIT_OUTPUT}/licenses"
            COMMAND ${CMAKE_COMMAND} -E touch "${QUARK_RUNTIME_DEVKIT_STAMP}"
            DEPENDS "${QUARK_RUNTIME_DEVKIT_ARCHIVE}"
                "${CMAKE_SOURCE_DIR}/toolchain/windows/devkit/share/licenses/README.md"
            VERBATIM
        )
        add_custom_target(QuarkRuntimeDevkitPackage ALL
            DEPENDS "${QUARK_RUNTIME_DEVKIT_STAMP}"
        )
        add_dependencies(${PROJECT_NAME} QuarkRuntimeDevkitPackage)
    endif()

    if(WIN32)
        if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(ARM64|arm64|aarch64)$")
            set(QUARK_D3D_REDIST_ARCH "arm64")
            set(QUARK_D3D_SYSTEM_DIR "System32")
        elseif(CMAKE_SIZEOF_VOID_P EQUAL 8)
            set(QUARK_D3D_REDIST_ARCH "x64")
            set(QUARK_D3D_SYSTEM_DIR "System32")
        else()
            set(QUARK_D3D_REDIST_ARCH "x86")
            set(QUARK_D3D_SYSTEM_DIR "SysWOW64")
        endif()
        find_file(QUARK_D3DCOMPILER_DLL
            NAMES d3dcompiler_47.dll
            PATHS
                "[HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Windows Kits\\Installed Roots;KitsRoot10]/Redist/D3D/${QUARK_D3D_REDIST_ARCH}"
                "$ENV{ProgramFiles\(x86\)}/Windows Kits/10/Redist/D3D/${QUARK_D3D_REDIST_ARCH}"
                "$ENV{WINDIR}/${QUARK_D3D_SYSTEM_DIR}"
            NO_DEFAULT_PATH
        )
        if(QUARK_D3DCOMPILER_DLL)
            message(STATUS "D3DCompiler runtime: ${QUARK_D3DCOMPILER_DLL}")
        else()
            set(QUARK_D3DCOMPILER_DLL "")
            message(WARNING "d3dcompiler_47.dll was not found; the D3D11 backend will rely on the system copy")
        endif()

        set(MINGW_RUNTIME_DLLS)
        if(NOT MSVC)
            set(MINGW_RUNTIME_DIR "${CMAKE_SOURCE_DIR}/quark-libs/QuarkCore/external/mingw64/bin")
            foreach(MINGW_RUNTIME IN ITEMS
                    libstdc++-6.dll
                    libgcc_s_seh-1.dll
                    libwinpthread-1.dll
                    glslang.dll
                    libglslang-default-resource-limits.dll
                    SPIRV.dll
                    libassimp-6.dll
                    libcurl-4.dll
                    libssl-4-x64.dll
                    libcrypto-4-x64.dll
                    libssl-3-x64.dll
                    libcrypto-3-x64.dll
                    libbrotlidec.dll
                    libbrotlicommon.dll
                    libidn2-0.dll
                    libunistring-5.dll
                    libiconv-2.dll
                    libcharset-1.dll
                    libintl-8.dll
                    libasprintf-0.dll
                    libcares-2.dll
                    libnghttp2-14.dll
                    libnghttp3-9.dll
                    libngtcp2-16.dll
                    libngtcp2_crypto_ossl-0.dll
                    libpsl-5.dll
                    libssh2-1.dll
                    libzstd.dll
                    libz-1.dll
                    zlib1.dll
                    libzlibwapi.dll
                    libminizip-1.dll
                    libbz2-1.dll
                    zlib1.dll)
                if(EXISTS "${MINGW_RUNTIME_DIR}/${MINGW_RUNTIME}")
                    list(APPEND MINGW_RUNTIME_DLLS "${MINGW_RUNTIME_DIR}/${MINGW_RUNTIME}")
                endif()
            endforeach()
        endif()

        add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory $<TARGET_FILE_DIR:${PROJECT_NAME}>
    )

        add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE:QuarkCore>
                $<TARGET_FILE:QuarkCore-OpenGL>
                $<TARGET_FILE:QuarkCore-D3D11>
                $<TARGET_FILE:imgui>
                $<TARGET_FILE:imgui-opengl>
                $<TARGET_FILE:imgui-vulkan>
                $<$<BOOL:${WIN32}>:$<TARGET_FILE:imgui-direct3d11>>
                $<$<BOOL:${WIN32}>:$<TARGET_FILE:imgui-direct3d12>>
                $<TARGET_FILE:SDL3::SDL3>
                $<TARGET_FILE:assimp::assimp>
                $<TARGET_FILE:ZLIB::ZLIB>
                $<TARGET_FILE:freetype>
                $<TARGET_FILE:OpenAL::OpenAL>
                "${VULKAN_RUNTIME_DLL}"
                ${QUARK_D3DCOMPILER_DLL}
                ${MINGW_RUNTIME_DLLS}
                $<TARGET_FILE_DIR:${PROJECT_NAME}>
        )
        add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_LINKER_FILE:SDL3::SDL3>
                $<TARGET_LINKER_FILE:freetype>
                $<TARGET_FILE_DIR:${PROJECT_NAME}>
        )
        if(MINGW)
            add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "$<TARGET_FILE:freetype>"
                    "$<TARGET_FILE_DIR:${PROJECT_NAME}>/libfreetype.dll"
                VERBATIM
            )
        endif()
        if(WIN32)
            add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    $<TARGET_FILE:SPIRV_Tools_lib>
                    $<TARGET_FILE_DIR:${PROJECT_NAME}>
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    $<TARGET_FILE:SPIRV_Tools_opt_lib>
                    $<TARGET_FILE_DIR:${PROJECT_NAME}>
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    $<TARGET_FILE:SPIRV_Tools_lib>
                    "$<TARGET_FILE_DIR:${PROJECT_NAME}>/SPIRV-Tools.dll"
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    $<TARGET_FILE:SPIRV_Tools_opt_lib>
                    "$<TARGET_FILE_DIR:${PROJECT_NAME}>/SPIRV-Tools-opt.dll"
            )
        endif()
        if(TARGET CURL::libcurl)
            add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "$<TARGET_FILE:CURL::libcurl>" $<TARGET_FILE_DIR:${PROJECT_NAME}>
            )
        endif()
        if(TARGET OpenSSL::SSL)
            add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "$<TARGET_FILE:OpenSSL::SSL>" "$<TARGET_FILE:OpenSSL::Crypto>"
                    $<TARGET_FILE_DIR:${PROJECT_NAME}>
            )
        endif()
        if(TARGET nghttp2::nghttp2)
            add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "$<TARGET_FILE:nghttp2::nghttp2>" $<TARGET_FILE_DIR:${PROJECT_NAME}>
            )
        endif()
    endif()

    if(UNIX)
        add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE:QuarkCore>
                $<TARGET_FILE:QuarkCore-OpenGL>
                $<TARGET_FILE:imgui>
                $<TARGET_FILE:imgui-opengl>
                $<TARGET_FILE:imgui-vulkan>
                $<TARGET_FILE:assimp::assimp>
                $<TARGET_FILE:freetype>
                $<TARGET_FILE:SDL3::SDL3>
                $<TARGET_FILE:OpenAL::OpenAL>
                $<TARGET_FILE_DIR:${PROJECT_NAME}>
            COMMENT "Copying shared libraries next to ${PROJECT_NAME} (Linux/macOS)..."
        )
        if(APPLE)
            add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    $<TARGET_FILE:CURL::libcurl>
                    $<TARGET_FILE:OpenSSL::SSL>
                    $<TARGET_FILE:OpenSSL::Crypto>
                    $<TARGET_FILE:nghttp2::nghttp2>
                    $<TARGET_FILE_DIR:${PROJECT_NAME}>
                COMMAND ${CMAKE_COMMAND} -E rm -f
                    "$<TARGET_FILE_DIR:${PROJECT_NAME}>/$<IF:$<CONFIG:Debug>,libcurl-d.4.dylib,libcurl.4.dylib>"
                COMMAND ${CMAKE_COMMAND} -E create_symlink
                    "$<TARGET_FILE_NAME:CURL::libcurl>"
                    "$<TARGET_FILE_DIR:${PROJECT_NAME}>/$<IF:$<CONFIG:Debug>,libcurl-d.4.dylib,libcurl.4.dylib>"
                COMMAND ${CMAKE_COMMAND} -E rm -f $<TARGET_FILE_DIR:${PROJECT_NAME}>/$<IF:$<CONFIG:Debug>,libassimpd.6.dylib,libassimp.6.dylib>
                COMMAND ${CMAKE_COMMAND} -E create_symlink $<TARGET_FILE_NAME:assimp::assimp> $<TARGET_FILE_DIR:${PROJECT_NAME}>/$<IF:$<CONFIG:Debug>,libassimpd.6.dylib,libassimp.6.dylib>
                COMMAND ${CMAKE_COMMAND} -E rm -f $<TARGET_FILE_DIR:${PROJECT_NAME}>/$<IF:$<CONFIG:Debug>,libfreetyped.6.dylib,libfreetype.6.dylib>
                COMMAND ${CMAKE_COMMAND} -E create_symlink $<TARGET_FILE_NAME:freetype> $<TARGET_FILE_DIR:${PROJECT_NAME}>/$<IF:$<CONFIG:Debug>,libfreetyped.6.dylib,libfreetype.6.dylib>
                COMMAND ${CMAKE_COMMAND} -E rm -f $<TARGET_FILE_DIR:${PROJECT_NAME}>/libopenal.1.dylib
                COMMAND ${CMAKE_COMMAND} -E create_symlink $<TARGET_FILE_NAME:OpenAL::OpenAL> $<TARGET_FILE_DIR:${PROJECT_NAME}>/libopenal.1.dylib
                COMMENT "Creating macOS shared library compatibility symlinks..."
            )
        else()
            add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E create_symlink $<TARGET_FILE_NAME:freetype> $<TARGET_FILE_DIR:${PROJECT_NAME}>/$<IF:$<CONFIG:Debug>,libfreetyped.so.6,libfreetype.so.6>
                COMMAND ${CMAKE_COMMAND} -E create_symlink $<TARGET_FILE_NAME:assimp::assimp> $<TARGET_FILE_DIR:${PROJECT_NAME}>/$<IF:$<CONFIG:Debug>,libassimpd.so.6,libassimp.so.6>
                COMMAND ${CMAKE_COMMAND} -E create_symlink $<TARGET_FILE_NAME:SDL3::SDL3> $<TARGET_FILE_DIR:${PROJECT_NAME}>/libSDL3.so.0
                COMMAND ${CMAKE_COMMAND} -E create_symlink $<TARGET_FILE_NAME:OpenAL::OpenAL> $<TARGET_FILE_DIR:${PROJECT_NAME}>/libopenal.so.1
                COMMENT "Creating shared library symlinks next to ${PROJECT_NAME} (Linux)..."
            )
            if(TARGET CURL::libcurl)
                add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different
                        "$<TARGET_FILE:CURL::libcurl>"
                        $<TARGET_FILE_DIR:${PROJECT_NAME}>
                    COMMAND ${CMAKE_COMMAND} -E rm -f
                        "$<TARGET_FILE_DIR:${PROJECT_NAME}>/$<IF:$<CONFIG:Debug>,libcurl-d.so.4,libcurl.so.4>"
                    COMMAND ${CMAKE_COMMAND} -E create_symlink
                        "$<TARGET_FILE_NAME:CURL::libcurl>"
                        "$<TARGET_FILE_DIR:${PROJECT_NAME}>/$<IF:$<CONFIG:Debug>,libcurl-d.so.4,libcurl.so.4>"
                    COMMENT "Copying libcurl next to ${PROJECT_NAME} (Linux)..."
                )
            endif()
        endif()
    endif()
endif()

if(QUARK_BUILD_TESTS)
    enable_testing()

    add_executable(QuarkEngineTests
        tests/test_main.cpp
        tests/plugin_event_stub.cpp
        tests/test_transform.cpp
        tests/test_hierarchy.cpp
        tests/test_light_registry.cpp
        tests/test_light_direction.cpp
        tests/test_save_game.cpp
        tests/test_scene_document.cpp
        tests/test_direct_texture.cpp
        tests/test_cpu_task_pool.cpp
        tests/test_canvas_system.cpp
        tests/test_physics.cpp
        tests/test_mip_chain.cpp
        tests/test_mesh_hash.cpp
        tests/test_shared_model_cache.cpp
        tests/test_bundled_devkit.cpp
        tests/test_editable_mesh.cpp
        tests/test_component_properties.cpp
        tests/test_script_lifecycle.cpp
        tests/test_sdk_api.cpp
        tests/test_script_project.cpp
        tests/test_script_sdk.cpp
        tests/test_script_diagnostics.cpp
        tests/test_audio.cpp
        tests/test_particles.cpp
        tests/test_post_process.cpp
        tests/test_directional_shadow.cpp
        tests/test_fog.cpp
        tests/test_localization.cpp
        tests/test_profiler.cpp
        tests/test_animation_clipboard.cpp
        tests/test_component_clipboard.cpp
        tests/test_hierarchy_filter.cpp
        tests/test_asset_references.cpp
        tests/test_asset_filter.cpp
        tests/test_pathfinding.cpp
        tests/test_plugin_api.cpp
        tests/test_project_templates.cpp
        tests/test_ui_controls.cpp
        tests/test_ui_navigation.cpp
        tests/test_scene_files.cpp
        tests/test_directory_scanner.cpp
        tests/test_displays.cpp
        tests/test_glyph_triangulator.cpp
        src/engine/scene_package.cpp
        src/engine/project_templates.cpp
        src/plugins/plugin_api.cpp
        src/engine/scene_runtime.cpp
        src/assets/asset_library.cpp
        src/engine/directory_scanner.cpp
        src/assets/asset_references.cpp
        src/project.cpp
        src/scene.cpp
        src/engine/material_loader.cpp
        src/models.cpp
        src/tex.cpp
        src/text_mesh.cpp
        src/engine/glyph_triangulator.cpp
        src/editor/editor_utils.cpp
        src/editor/editor_animation_clipboard.cpp
        src/editor/editor_component_clipboard.cpp
        src/editor/editor_hierarchy_filter.cpp
        src/editor/editor_asset_filter.cpp
        src/editor/apk_archive.cpp
        src/editor/android_installer.cpp
        src/editor/android_toolchain.cpp
        src/editor/file_hash.cpp
        tests/test_physics2d.cpp
        tests/test_sprites.cpp
        tests/test_light_2d.cpp
        tests/test_tilemap.cpp
        tests/test_touch_input.cpp
        tests/test_android_build.cpp
        tests/test_animator.cpp
        tests/test_animator_machines.cpp
        tests/test_animator_scripts.cpp
        tests/test_blend_tree.cpp
        tests/test_humanoid.cpp
        tests/test_skeletal_animation.cpp
        tests/test_version.cpp
        tests/test_update_checker.cpp
        tests/test_renderer_backend.cpp
    )

    target_include_directories(QuarkEngineTests PRIVATE
        ${CMAKE_SOURCE_DIR}/quark-libs/QuarkCore/include
        ${CMAKE_SOURCE_DIR}/quark-libs/QuarkCore/src
        ${CMAKE_SOURCE_DIR}/quark-libs/imgui/include
        ${CMAKE_SOURCE_DIR}/imgui
        ${CMAKE_SOURCE_DIR}/include
    )

    target_link_libraries(QuarkEngineTests PRIVATE QuarkEngineCore QuarkCore-Combined)
    target_precompile_headers(QuarkEngineTests REUSE_FROM QuarkEngineCore)
    if(MSVC)
        target_link_options(QuarkEngineTests PRIVATE "$<$<CONFIG:Debug>:/DEBUG:FASTLINK>")
    endif()

    if(WIN32)
        target_compile_definitions(QuarkEngineTests PRIVATE
            USE_LIBTYPE_SHARED
            IMGUI_API=__declspec\(dllimport\)
        )
        if(MINGW)
            target_link_libraries(QuarkEngineTests PRIVATE MinGW::winmm gdi32 MinGW::opengl32)
        else()
            target_link_libraries(QuarkEngineTests PRIVATE winmm gdi32 opengl32)
        endif()
    else()
        target_compile_definitions(QuarkEngineTests PRIVATE
            USE_LIBTYPE_SHARED
            "IMGUI_API=__attribute__((visibility(\"default\")))"
        )
        if(UNIX AND NOT APPLE)
            target_link_libraries(QuarkEngineTests PRIVATE GL m pthread dl rt X11)
        elseif(APPLE)
            target_link_libraries(QuarkEngineTests PRIVATE
                "-framework Cocoa"
                "-framework OpenGL"
                "-framework IOKit"
                "-framework CoreAudio"
                "-framework CoreVideo"
            )
        endif()
    endif()

    target_compile_definitions(QuarkEngineTests PRIVATE QUARKENGINE_BUILD QUARKCORE_STATIC)

    if(APPLE)
        set_target_properties(QuarkEngineTests PROPERTIES
            BUILD_RPATH "@loader_path"
            INSTALL_RPATH "@loader_path"
        )
    endif()

    add_test(NAME QuarkEngineTests COMMAND QuarkEngineTests)

    if(WIN32)
        add_custom_command(TARGET QuarkEngineTests POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE:QuarkCore-OpenGL>
                $<TARGET_FILE:QuarkCore-D3D11>
                $<TARGET_FILE:SDL3::SDL3>
                $<TARGET_FILE:assimp::assimp>
                $<TARGET_FILE:freetype>
                $<TARGET_FILE:OpenAL::OpenAL>
                "${VULKAN_RUNTIME_DLL}"
                ${MINGW_RUNTIME_DLLS}
                $<TARGET_FILE_DIR:QuarkEngineTests>
        )
        if(MINGW)
            add_custom_command(TARGET QuarkEngineTests POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "$<TARGET_FILE:freetype>"
                    "$<TARGET_FILE_DIR:QuarkEngineTests>/libfreetype.dll"
                VERBATIM
            )
        endif()
        if(WIN32)
            add_custom_command(TARGET QuarkEngineTests POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    $<TARGET_FILE:SPIRV_Tools_lib>
                    $<TARGET_FILE_DIR:QuarkEngineTests>
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    $<TARGET_FILE:SPIRV_Tools_opt_lib>
                    $<TARGET_FILE_DIR:QuarkEngineTests>
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    $<TARGET_FILE:SPIRV_Tools_lib>
                    "$<TARGET_FILE_DIR:QuarkEngineTests>/SPIRV-Tools.dll"
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    $<TARGET_FILE:SPIRV_Tools_opt_lib>
                    "$<TARGET_FILE_DIR:QuarkEngineTests>/SPIRV-Tools-opt.dll"
            )
        endif()
        if(TARGET CURL::libcurl)
            add_custom_command(TARGET QuarkEngineTests POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "$<TARGET_FILE:CURL::libcurl>"
                    $<TARGET_FILE_DIR:QuarkEngineTests>
            )
        endif()
        if(TARGET OpenSSL::SSL)
            add_custom_command(TARGET QuarkEngineTests POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    "$<TARGET_FILE:OpenSSL::SSL>"
                    "$<TARGET_FILE:OpenSSL::Crypto>"
                    $<TARGET_FILE_DIR:QuarkEngineTests>
            )
        endif()
    elseif(UNIX)
        add_custom_command(TARGET QuarkEngineTests POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE:QuarkCore>
                $<TARGET_FILE:QuarkCore-OpenGL>
                $<TARGET_FILE:assimp::assimp>
                $<TARGET_FILE:freetype>
                $<TARGET_FILE:SDL3::SDL3>
                $<TARGET_FILE:OpenAL::OpenAL>
                $<TARGET_FILE_DIR:QuarkEngineTests>
        )
        if(APPLE)
            add_custom_command(TARGET QuarkEngineTests POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    $<TARGET_FILE:CURL::libcurl>
                    $<TARGET_FILE:OpenSSL::SSL>
                    $<TARGET_FILE:OpenSSL::Crypto>
                    $<TARGET_FILE:nghttp2::nghttp2>
                    $<TARGET_FILE_DIR:QuarkEngineTests>
                COMMAND ${CMAKE_COMMAND} -E rm -f
                    "$<TARGET_FILE_DIR:QuarkEngineTests>/$<IF:$<CONFIG:Debug>,libcurl-d.4.dylib,libcurl.4.dylib>"
                COMMAND ${CMAKE_COMMAND} -E create_symlink
                    "$<TARGET_FILE_NAME:CURL::libcurl>"
                    "$<TARGET_FILE_DIR:QuarkEngineTests>/$<IF:$<CONFIG:Debug>,libcurl-d.4.dylib,libcurl.4.dylib>"
                COMMAND ${CMAKE_COMMAND} -E rm -f
                    "$<TARGET_FILE_DIR:QuarkEngineTests>/$<IF:$<CONFIG:Debug>,libassimpd.6.dylib,libassimp.6.dylib>"
                COMMAND ${CMAKE_COMMAND} -E create_symlink
                    "$<TARGET_FILE_NAME:assimp::assimp>"
                    "$<TARGET_FILE_DIR:QuarkEngineTests>/$<IF:$<CONFIG:Debug>,libassimpd.6.dylib,libassimp.6.dylib>"
                COMMAND ${CMAKE_COMMAND} -E rm -f
                    "$<TARGET_FILE_DIR:QuarkEngineTests>/$<IF:$<CONFIG:Debug>,libfreetyped.6.dylib,libfreetype.6.dylib>"
                COMMAND ${CMAKE_COMMAND} -E create_symlink
                    "$<TARGET_FILE_NAME:freetype>"
                    "$<TARGET_FILE_DIR:QuarkEngineTests>/$<IF:$<CONFIG:Debug>,libfreetyped.6.dylib,libfreetype.6.dylib>"
                COMMAND ${CMAKE_COMMAND} -E rm -f
                    "$<TARGET_FILE_DIR:QuarkEngineTests>/libopenal.1.dylib"
                COMMAND ${CMAKE_COMMAND} -E create_symlink
                    "$<TARGET_FILE_NAME:OpenAL::OpenAL>"
                    "$<TARGET_FILE_DIR:QuarkEngineTests>/libopenal.1.dylib"
                COMMENT "Creating macOS runtime library compatibility symlinks for tests..."
            )
        else()
            add_custom_command(TARGET QuarkEngineTests POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E rm -f
                    "$<TARGET_FILE_DIR:QuarkEngineTests>/$<IF:$<CONFIG:Debug>,libfreetyped.so.6,libfreetype.so.6>"
                COMMAND ${CMAKE_COMMAND} -E create_symlink
                    "$<TARGET_FILE_NAME:freetype>"
                    "$<TARGET_FILE_DIR:QuarkEngineTests>/$<IF:$<CONFIG:Debug>,libfreetyped.so.6,libfreetype.so.6>"
                COMMAND ${CMAKE_COMMAND} -E rm -f
                    "$<TARGET_FILE_DIR:QuarkEngineTests>/$<IF:$<CONFIG:Debug>,libassimpd.so.6,libassimp.so.6>"
                COMMAND ${CMAKE_COMMAND} -E create_symlink
                    "$<TARGET_FILE_NAME:assimp::assimp>"
                    "$<TARGET_FILE_DIR:QuarkEngineTests>/$<IF:$<CONFIG:Debug>,libassimpd.so.6,libassimp.so.6>"
                COMMAND ${CMAKE_COMMAND} -E rm -f
                    "$<TARGET_FILE_DIR:QuarkEngineTests>/libSDL3.so.0"
                COMMAND ${CMAKE_COMMAND} -E create_symlink
                    "$<TARGET_FILE_NAME:SDL3::SDL3>"
                    "$<TARGET_FILE_DIR:QuarkEngineTests>/libSDL3.so.0"
                COMMAND ${CMAKE_COMMAND} -E rm -f
                    "$<TARGET_FILE_DIR:QuarkEngineTests>/libopenal.so.1"
                COMMAND ${CMAKE_COMMAND} -E create_symlink
                    "$<TARGET_FILE_NAME:OpenAL::OpenAL>"
                    "$<TARGET_FILE_DIR:QuarkEngineTests>/libopenal.so.1"
                COMMENT "Creating Linux runtime library compatibility symlinks for tests..."
            )
            if(TARGET CURL::libcurl)
                add_custom_command(TARGET QuarkEngineTests POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different
                        "$<TARGET_FILE:CURL::libcurl>"
                        $<TARGET_FILE_DIR:QuarkEngineTests>
                    COMMAND ${CMAKE_COMMAND} -E rm -f
                        "$<TARGET_FILE_DIR:QuarkEngineTests>/$<IF:$<CONFIG:Debug>,libcurl-d.so.4,libcurl.so.4>"
                    COMMAND ${CMAKE_COMMAND} -E create_symlink
                        "$<TARGET_FILE_NAME:CURL::libcurl>"
                        "$<TARGET_FILE_DIR:QuarkEngineTests>/$<IF:$<CONFIG:Debug>,libcurl-d.so.4,libcurl.so.4>"
                    COMMENT "Copying libcurl next to tests (Linux)..."
                )
            endif()
        endif()
    endif()
endif()

if(BUILD_PLUGIN)
    add_library(MyPlugin SHARED
        plugins/MyPlugin/plugin.cpp
    )

    add_library(SceneDiagnostics SHARED
        plugins/SceneDiagnostics/plugin.cpp
    )

    add_library(ExamplePlugin SHARED
        plugins/ExamplePlugin/plugin.cpp
    )

    target_include_directories(MyPlugin PRIVATE
        ${CMAKE_SOURCE_DIR}/include
    )

    target_include_directories(SceneDiagnostics PRIVATE
        ${CMAKE_SOURCE_DIR}/include
    )

    target_include_directories(ExamplePlugin PRIVATE
        ${CMAKE_SOURCE_DIR}/include
    )

    if(WIN32)
        target_link_options(MyPlugin PRIVATE -Wl,--allow-shlib-undefined)
        target_link_options(SceneDiagnostics PRIVATE -Wl,--allow-shlib-undefined)
    endif()

    set_target_properties(MyPlugin PROPERTIES
        PREFIX ""
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>/plugins
        LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>/plugins
        ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>/plugins
    )

    set_target_properties(SceneDiagnostics ExamplePlugin PROPERTIES
        PREFIX ""
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>/plugins
        LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>/plugins
        ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>/plugins
    )

    if(UNIX)
        set_target_properties(MyPlugin PROPERTIES
            BUILD_RPATH "$ORIGIN/.."
            INSTALL_RPATH "$ORIGIN/.."
        )
        set_target_properties(SceneDiagnostics PROPERTIES
            PREFIX ""
            BUILD_RPATH "$ORIGIN/.."
            INSTALL_RPATH "$ORIGIN/.."
        )
    endif()
endif()

if(BUILD_ENGINE)
    add_library(ThreadMonitor SHARED
        plugins/ThreadMonitor/plugin.cpp
    )

    add_library(DeveloperTools SHARED
        plugins/DeveloperTools/plugin.cpp
    )

    target_include_directories(ThreadMonitor PRIVATE
        ${CMAKE_SOURCE_DIR}/include
    )

    target_include_directories(DeveloperTools PRIVATE
        ${CMAKE_SOURCE_DIR}/include
        ${CMAKE_SOURCE_DIR}/quark-libs/QuarkCore/external/SDL3/include
    )

    set_target_properties(ThreadMonitor PROPERTIES
        PREFIX ""
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>/plugins
        LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>/plugins
        ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>/plugins
    )

    set_target_properties(DeveloperTools PROPERTIES
        PREFIX ""
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>/plugins
        LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>/plugins
        ARCHIVE_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin/$<CONFIG>/plugins
    )

    if(UNIX)
        set_target_properties(ThreadMonitor PROPERTIES
            BUILD_RPATH "$ORIGIN/.."
            INSTALL_RPATH "$ORIGIN/.."
        )

        set_target_properties(DeveloperTools PROPERTIES
            BUILD_RPATH "$ORIGIN/.."
            INSTALL_RPATH "$ORIGIN/.."
        )
    endif()
endif()

find_package(Doxygen QUIET)
if(DOXYGEN_FOUND)
    add_custom_target(docs
        COMMAND Doxygen::doxygen ${CMAKE_SOURCE_DIR}/Doxyfile
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR}
        COMMENT "Generating API documentation in build-docs/html"
        VERBATIM
    )
endif()
