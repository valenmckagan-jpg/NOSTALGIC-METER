cmake_minimum_required(VERSION 3.22)
project(NostalgicMeterPro VERSION 2.0.0 LANGUAGES C CXX)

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

juce_add_plugin(NostalgicMeterPro
    PRODUCT_NAME "Meter Pro V2"
    COMPANY_NAME "Nostalgic Plugins"
    BUNDLE_ID com.nostalgicplugins.meterpro
    PLUGIN_MANUFACTURER_CODE Nstg
    PLUGIN_CODE NsMp
    FORMATS VST3
    VST3_CATEGORIES Fx Analyzer
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS FALSE
    COPY_PLUGIN_AFTER_BUILD FALSE)

juce_add_binary_data(NostalgicMeterProData SOURCES
    Assets/negro.jpg
    Assets/aluminio.jpg
    Assets/vuL.jpg
    Assets/vuR.jpg
    Assets/perilla.png
    Assets/Michroma-Regular.ttf)

target_sources(NostalgicMeterPro PRIVATE
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/LevelView.cpp)

target_compile_definitions(NostalgicMeterPro PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(NostalgicMeterPro
    PRIVATE
        NostalgicMeterProData
        juce::juce_audio_utils
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

if (MSVC)
    target_compile_options(NostalgicMeterPro PRIVATE /utf-8)
endif()

# El mismo medidor como programa independiente, con eleccion de placa, driver ASIO y entradas
juce_add_gui_app(NostalgicMeterProApp
    PRODUCT_NAME "Meter Pro V2"
    COMPANY_NAME "Nostalgic Plugins"
    BUNDLE_ID com.nostalgicplugins.meterpro.app
    ICON_BIG Assets/icono.png
    MICROPHONE_PERMISSION_ENABLED TRUE)
target_sources(NostalgicMeterProApp PRIVATE
    App/Main.cpp
    App/AudioHost.cpp
    Source/PluginProcessor.cpp
    Source/PluginEditor.cpp
    Source/LevelView.cpp)
target_compile_definitions(NostalgicMeterProApp PRIVATE
    JUCE_ASIO=1
    JUCE_WASAPI=1
    JUCE_DIRECTSOUND=0
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JucePlugin_Name="Meter Pro V2"
    JucePlugin_VersionString="${PROJECT_VERSION}")
target_link_libraries(NostalgicMeterProApp PRIVATE
    NostalgicMeterProData
    juce::juce_audio_utils
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags)
if (MSVC)
    target_compile_options(NostalgicMeterProApp PRIVATE /utf-8)
endif()

if (NOSTALGIC_PRUEBAS)
    juce_add_console_app(Pruebas PRODUCT_NAME "Pruebas")
    target_sources(Pruebas PRIVATE Pruebas/Pruebas.cpp App/AudioHost.cpp Source/PluginProcessor.cpp Source/PluginEditor.cpp Source/LevelView.cpp)
    target_include_directories(Pruebas PRIVATE Source)
    target_compile_definitions(Pruebas PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_MODAL_LOOPS_PERMITTED=1 JucePlugin_Name="Meter Pro V2" JucePlugin_VersionString="${PROJECT_VERSION}")
    target_link_libraries(Pruebas PRIVATE NostalgicMeterProData juce::juce_audio_utils juce::juce_recommended_config_flags)
endif()
