# Timbra for Windows (also builds on macOS for development).
#   cmake -B build -A x64                           (Windows, newest Visual Studio)
#   cmake -B build -DTIMBRA_JUCE_DIR=/path/to/JUCE   (use a local JUCE checkout)
#   cmake --build build --config Release
cmake_minimum_required(VERSION 3.22)
project(Timbra VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(TIMBRA_JUCE_DIR "" CACHE PATH "Local JUCE checkout (empty = download JUCE 8)")
if(TIMBRA_JUCE_DIR)
    add_subdirectory(${TIMBRA_JUCE_DIR} juce)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.17-security
        GIT_SHALLOW ON)
    FetchContent_MakeAvailable(JUCE)
endif()

juce_add_gui_app(Timbra
    PRODUCT_NAME "Timbra"
    COMPANY_NAME "Timbra"
    BUNDLE_ID "org.pope.timbra"
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/../Resources/AppIcon-1024.png"
    VERSION ${PROJECT_VERSION})

juce_generate_juce_header(Timbra)

target_sources(Timbra PRIVATE
    Source/Main.cpp
    Source/Model.cpp
    Source/Strip.cpp
    Source/Engine.cpp
    Source/Plugins.cpp
    Source/SendOutput.cpp
    Source/Session.cpp
    Source/Shortcuts.cpp
    Source/Recovery.cpp
    Source/Export.cpp
    Source/M4aWriter.cpp
    Source/Cleanup.cpp
    Source/Stems.cpp
    Source/Dialogs.cpp
    Source/MasterMenus.cpp
    Source/MainComponent.cpp
    Source/SelfTest.cpp)

target_compile_definitions(Timbra PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:Timbra,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:Timbra,JUCE_VERSION>"
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_PLUGINHOST_VST3=1
    JUCE_PLUGINHOST_AU=$<BOOL:${APPLE}>
    JUCE_WASAPI=1
    JUCE_DIRECTSOUND=1
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_MODAL_LOOPS_PERMITTED=1)

target_link_libraries(Timbra
    PRIVATE
        juce::juce_audio_processors
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

# M4A export uses Windows Media Foundation (Source/M4aWriter.cpp).
if(WIN32)
    target_link_libraries(Timbra PRIVATE mfplat mfreadwrite mfuuid)
endif()

# ASIO: TIMBRA_ASIO_SDK_DIR points at the unzipped Steinberg ASIO SDK (GPLv3 option; the release
# workflow downloads it). The folder holding iasiodrv.h is found wherever the SDK keeps it.
set(TIMBRA_ASIO_SDK_DIR "" CACHE PATH "Steinberg ASIO SDK folder (empty = build without ASIO)")
if(TIMBRA_ASIO_SDK_DIR)
    file(GLOB_RECURSE TIMBRA_ASIO_HEADER "${TIMBRA_ASIO_SDK_DIR}/iasiodrv.h")
    if(NOT TIMBRA_ASIO_HEADER)
        message(FATAL_ERROR "iasiodrv.h not found under TIMBRA_ASIO_SDK_DIR=${TIMBRA_ASIO_SDK_DIR}")
    endif()
    list(GET TIMBRA_ASIO_HEADER 0 TIMBRA_ASIO_HEADER)
    get_filename_component(TIMBRA_ASIO_INCLUDE "${TIMBRA_ASIO_HEADER}" DIRECTORY)
    target_compile_definitions(Timbra PRIVATE JUCE_ASIO=1)
    target_include_directories(Timbra PRIVATE "${TIMBRA_ASIO_INCLUDE}")
endif()

# Split Stems: the recorder-stems tool (Tools/stems/recorder_stems.cpp on demucs.cpp + Eigen),
# built next to Timbra when TIMBRA_DEMUCS_DIR points at a demucs.cpp checkout with Eigen in
# vendor/eigen. The release workflow fetches both at pinned versions.
set(TIMBRA_DEMUCS_DIR "" CACHE PATH "demucs.cpp checkout (empty = build without Split Stems)")
if(TIMBRA_DEMUCS_DIR)
    set(D ${TIMBRA_DEMUCS_DIR})
    add_executable(recorder-stems
        ${CMAKE_CURRENT_SOURCE_DIR}/../Tools/stems/recorder_stems.cpp
        ${D}/src/crosstransformer.cpp ${D}/src/dsp.cpp ${D}/src/encdec.cpp ${D}/src/layers.cpp
        ${D}/src/lstm.cpp ${D}/src/model_apply.cpp ${D}/src/model_inference.cpp ${D}/src/model_load.cpp)
    target_include_directories(recorder-stems PRIVATE ${D}/src ${D}/cli-apps ${D}/vendor/eigen)
    target_compile_definitions(recorder-stems PRIVATE NDEBUG _USE_MATH_DEFINES)
    if(MSVC)
        target_compile_options(recorder-stems PRIVATE /O2 /fp:fast /arch:AVX2 /bigobj /W0)
    else()
        target_compile_options(recorder-stems PRIVATE -O3 -ffast-math -w)
    endif()
    set_target_properties(recorder-stems PROPERTIES RUNTIME_OUTPUT_DIRECTORY $<TARGET_FILE_DIR:Timbra>)
    add_dependencies(Timbra recorder-stems)
endif()
