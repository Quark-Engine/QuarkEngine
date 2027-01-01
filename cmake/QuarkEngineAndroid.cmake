add_subdirectory(quark-libs/QuarkCore)

add_library(QuarkCoreRuntime SHARED src/engine/quark_core_exports.cpp)
target_compile_definitions(QuarkCoreRuntime
    PRIVATE QUARKCORE_BUILD_DLL
    PUBLIC QC_ENABLE_OPENGL QC_ENABLE_GLES)
target_include_directories(QuarkCoreRuntime PUBLIC ${CMAKE_SOURCE_DIR}/quark-libs/QuarkCore/include)
target_link_libraries(QuarkCoreRuntime PRIVATE
    "-Wl,--whole-archive"
    QuarkCore-Combined
    "-Wl,--no-whole-archive")
set_target_properties(QuarkCoreRuntime PROPERTIES OUTPUT_NAME "QuarkCore")

add_library(QuarkEngineRuntime SHARED ${QUARK_ENGINE_RUNTIME_SOURCES} src/engine/android_platform.cpp)
target_include_directories(QuarkEngineRuntime PRIVATE
    ${CMAKE_SOURCE_DIR}/quark-libs/imgui/include
    ${CMAKE_SOURCE_DIR}/imgui
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/include
)
target_compile_definitions(QuarkEngineRuntime PRIVATE
    QUARKENGINE_RUNTIME_BUILD
    BUILD_LIBTYPE_SHARED
    IMGUI_IMPL_OPENGL_ES3
    "QUARK_ENGINE_SOURCE_DIR=\"${CMAKE_SOURCE_DIR}\""
    "IMGUI_API=__attribute__((visibility(\"default\")))"
    "IMGUI_IMPL_API=__attribute__((visibility(\"default\")))"
)
target_link_libraries(QuarkEngineRuntime PRIVATE
    QuarkCoreRuntime
    SDL3::SDL3
    freetype
    OpenAL::OpenAL
    ${QC_ANDROID_GLES_LIB}
    ${QC_ANDROID_EGL_LIB}
    ${QC_ANDROID_LOG_LIB}
    ${QC_ANDROID_ANDROID_LIB})
set_target_properties(QuarkEngineRuntime PROPERTIES OUTPUT_NAME "QuarkEngine")

add_library(main SHARED src/platform/android_main.cpp)
target_link_libraries(main PRIVATE QuarkEngineRuntime SDL3::SDL3)
