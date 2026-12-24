if(NOT QUARK_SOURCE_DIR OR NOT QUARK_SDK_DIR)
    message(FATAL_ERROR "StageSdk.cmake needs QUARK_SOURCE_DIR and QUARK_SDK_DIR")
endif()

set(QUARK_CORE_DIR "${QUARK_SOURCE_DIR}/quark-libs/QuarkCore")
set(QUARK_SDK_INCLUDE_DIR "${QUARK_SDK_DIR}/include")

function(quark_stage_headers sourceDir destinationDir)
    if(NOT IS_DIRECTORY "${sourceDir}")
        message(FATAL_ERROR "SDK header directory is missing: ${sourceDir}")
    endif()
    file(COPY "${sourceDir}/" DESTINATION "${destinationDir}"
        FILES_MATCHING
            PATTERN "*.h"
            PATTERN "*.hpp"
            PATTERN "*.inl")
endfunction()

quark_stage_headers("${QUARK_SOURCE_DIR}/include" "${QUARK_SDK_INCLUDE_DIR}")
quark_stage_headers("${QUARK_CORE_DIR}/include" "${QUARK_SDK_INCLUDE_DIR}")
quark_stage_headers("${QUARK_CORE_DIR}/external/SDL3/include" "${QUARK_SDK_INCLUDE_DIR}")
quark_stage_headers("${QUARK_CORE_DIR}/external/OpenAL/include" "${QUARK_SDK_INCLUDE_DIR}")
quark_stage_headers("${QUARK_SOURCE_DIR}/quark-libs/imgui/include" "${QUARK_SDK_INCLUDE_DIR}")

file(COPY "${QUARK_SOURCE_DIR}/quark-libs/script-imgui" DESTINATION "${QUARK_SDK_DIR}")
file(COPY "${QUARK_SOURCE_DIR}/plugins/ExamplePlugin" DESTINATION "${QUARK_SDK_DIR}/plugins")

file(COPY "${QUARK_CORE_DIR}/external/Vulkan/include/vulkan" "${QUARK_CORE_DIR}/external/Vulkan/include/vk_video"
    DESTINATION "${QUARK_SDK_INCLUDE_DIR}"
    FILES_MATCHING
        PATTERN "*.h")

if(NOT EXISTS "${QUARK_SDK_INCLUDE_DIR}/QuarkEngine/SDK.h")
    message(FATAL_ERROR "SDK staging did not produce QuarkEngine/SDK.h in ${QUARK_SDK_INCLUDE_DIR}")
endif()
