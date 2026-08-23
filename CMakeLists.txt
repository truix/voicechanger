cmake_minimum_required(VERSION 3.20)
project(VerdantVoice LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(IMGUI_DIR ${CMAKE_SOURCE_DIR}/third_party/imgui)
set(ORT_DIR   ${CMAKE_SOURCE_DIR}/third_party/onnxruntime)

add_library(imgui STATIC
    ${IMGUI_DIR}/imgui.cpp
    ${IMGUI_DIR}/imgui_draw.cpp
    ${IMGUI_DIR}/imgui_tables.cpp
    ${IMGUI_DIR}/imgui_widgets.cpp
    ${IMGUI_DIR}/backends/imgui_impl_win32.cpp
    ${IMGUI_DIR}/backends/imgui_impl_dx11.cpp
)
target_include_directories(imgui PUBLIC ${IMGUI_DIR} ${IMGUI_DIR}/backends)

add_executable(VerdantVoice WIN32
    src/main.cpp
    src/app.cpp
    src/ui/theme.cpp
    src/ui/widgets.cpp
    src/audio/audio_engine.cpp
    src/voice/rvc_engine.cpp
    src/voice/pipeline.cpp
)

target_include_directories(VerdantVoice PRIVATE
    src
    ${CMAKE_SOURCE_DIR}/third_party
    ${ORT_DIR}/include
)

target_link_directories(VerdantVoice PRIVATE ${ORT_DIR}/lib)

target_link_libraries(VerdantVoice PRIVATE
    imgui
    onnxruntime
    d3d11 dxgi dwmapi ole32 uuid winmm comdlg32 shell32 urlmon
)

target_compile_definitions(VerdantVoice PRIVATE
    UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN
)

if(MSVC)
    target_compile_options(VerdantVoice PRIVATE /W3 /utf-8 /EHsc)
    target_compile_options(imgui PRIVATE /utf-8)
endif()

# Offline validation harness
add_executable(test_convert
    src/test_convert.cpp
    src/voice/rvc_engine.cpp
)
target_include_directories(test_convert PRIVATE src ${CMAKE_SOURCE_DIR}/third_party ${ORT_DIR}/include)
target_link_directories(test_convert PRIVATE ${ORT_DIR}/lib)
target_link_libraries(test_convert PRIVATE onnxruntime)
target_compile_definitions(test_convert PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
if(MSVC)
    target_compile_options(test_convert PRIVATE /utf-8 /EHsc)
endif()
add_custom_command(TARGET test_convert POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${ORT_DIR}/lib/onnxruntime.dll ${ORT_DIR}/lib/onnxruntime_providers_shared.dll ${ORT_DIR}/lib/DirectML.dll
        $<TARGET_FILE_DIR:test_convert>)

# Full-pipeline validation harness (drives real AudioEngine + Pipeline)
add_executable(test_live
    src/test_live.cpp
    src/voice/rvc_engine.cpp
    src/voice/pipeline.cpp
    src/audio/audio_engine.cpp
)
target_include_directories(test_live PRIVATE src ${CMAKE_SOURCE_DIR}/third_party ${ORT_DIR}/include)
target_link_directories(test_live PRIVATE ${ORT_DIR}/lib)
target_link_libraries(test_live PRIVATE onnxruntime winmm ole32)
target_compile_definitions(test_live PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
if(MSVC)
    target_compile_options(test_live PRIVATE /utf-8 /EHsc)
endif()
add_custom_command(TARGET test_live POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${ORT_DIR}/lib/onnxruntime.dll ${ORT_DIR}/lib/onnxruntime_providers_shared.dll ${ORT_DIR}/lib/DirectML.dll
        $<TARGET_FILE_DIR:test_live>)

# Copy runtime DLLs next to the exe
add_custom_command(TARGET VerdantVoice POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${ORT_DIR}/lib/onnxruntime.dll
        ${ORT_DIR}/lib/onnxruntime_providers_shared.dll
        ${ORT_DIR}/lib/DirectML.dll
        $<TARGET_FILE_DIR:VerdantVoice>
)
