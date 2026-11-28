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
    Source/Session.cpp
    Source/MainComponent.cpp
    Source/SelfTest.cpp)

target_compile_definitions(Timbra PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:Timbra,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:Timbra,JUCE_VERSION>"
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_WASAPI=1
    JUCE_DIRECTSOUND=1
    JUCE_USE_MP3AUDIOFORMAT=1)

target_link_libraries(Timbra
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
        juce::juce_gui_extra
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
