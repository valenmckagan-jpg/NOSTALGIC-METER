cmake_minimum_required(VERSION 3.22)
project(NostalgicLowEnd VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# El plugin no necesita instalar nada extra de Microsoft en la PC del usuario
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

if (DEFINED JUCE_LOCAL)
    add_subdirectory(${JUCE_LOCAL} JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.12
        GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()

juce_add_plugin(NostalgicLowEnd
    PRODUCT_NAME "Nostalgic Low End Master"
    COMPANY_NAME "Nostalgic Plugins"
    BUNDLE_ID com.nostalgicplugins.lowend
    PLUGIN_MANUFACTURER_CODE Nstg
    PLUGIN_CODE NsLe
    FORMATS VST3
    VST3_CATEGORIES Fx Mastering
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE)

juce_add_binary_data(NostalgicLowEndData SOURCES
    Assets/negro.jpg
    Assets/aluminio.jpg
    Assets/perilla.png
    Assets/Michroma-Regular.ttf)

target_sources(NostalgicLowEnd PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp)

target_compile_definitions(NostalgicLowEnd PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(NostalgicLowEnd
    PRIVATE
        NostalgicLowEndData
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

if (MSVC)
    target_compile_options(NostalgicLowEnd PRIVATE /utf-8)
endif()

if (NOSTALGIC_PRUEBAS)
    juce_add_console_app(Pruebas PRODUCT_NAME "Pruebas")
    target_sources(Pruebas PRIVATE Pruebas/Pruebas.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp)
    target_include_directories(Pruebas PRIVATE Source)
    target_compile_definitions(Pruebas PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1 JucePlugin_Name="Nostalgic Low End Master" JucePlugin_VersionString="${PROJECT_VERSION}")
    target_link_libraries(Pruebas PRIVATE NostalgicLowEndData juce::juce_audio_utils juce::juce_recommended_config_flags)
endif()
