cmake_minimum_required(VERSION 3.22)

project(AutoRider VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ---- JUCE ----
# Скачай JUCE 7 (https://github.com/juce-framework/JUCE) и укажи путь
# одной из двух строк:
#   set(JUCE_PATH "C:/JUCE")                      # Windows
#   set(JUCE_PATH "~/SDK/JUCE")                   # macOS / Linux
# либо просто клонируй репозиторий в папку JUCE рядом с проектом.
if (EXISTS "${CMAKE_CURRENT_LIST_DIR}/JUCE")
    add_subdirectory(JUCE)
elseif (DEFINED JUCE_PATH)
    add_subdirectory(${JUCE_PATH})
else()
    message(FATAL_ERROR
        "Не найден JUCE. Склонируй его в папку JUCE рядом с проектом "
        "(git clone https://github.com/juce-framework/JUCE) "
        "или задай -DJUCE_PATH=путь/к/JUCE")
endif()

juce_add_plugin(AutoRider
    COMPANY_NAME        "YourName"
    PLUGIN_MANUFACTURER_CODE Yrnm
    PLUGIN_CODE         Ardr
    FORMATS             VST3 AU Standalone   # AU — только macOS, можно убрать
    PRODUCT_NAME        "AutoRider")

target_sources(AutoRider PRIVATE
    PluginProcessor.cpp
    PluginEditor.cpp)

target_compile_definitions(AutoRider PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0)

target_link_libraries(AutoRider
    PRIVATE
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
