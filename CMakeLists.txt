cmake_minimum_required(VERSION 3.22)
project(QualiaEQ VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if (MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()

file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/VERSION" QEQ_VERSION_STRING LIMIT_COUNT 1)
string(STRIP "${QEQ_VERSION_STRING}" QEQ_VERSION_STRING)
string(REGEX MATCH "^[0-9]+\\.[0-9]+\\.[0-9]+" QEQ_VERSION_NUMERIC "${QEQ_VERSION_STRING}")

include(FetchContent)
FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(JUCE)

set(QEQ_DSP_SOURCES
    src/dsp/Curves.cpp
    src/dsp/Design.cpp)

juce_add_plugin(QualiaEQ
    COMPANY_NAME "Qualia Audio Lab"
    BUNDLE_ID "com.qualiaaudiolab.qualiaeq"
    PLUGIN_MANUFACTURER_CODE Qual
    PLUGIN_CODE QlEq
    FORMATS VST3 Standalone
    PRODUCT_NAME "QualiaEQ"
    VERSION "${QEQ_VERSION_NUMERIC}"
    IS_SYNTH FALSE
    NEEDS_MIDI_INPUT FALSE
    NEEDS_MIDI_OUTPUT FALSE
    IS_MIDI_EFFECT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    VST3_CATEGORIES Fx EQ
    COPY_PLUGIN_AFTER_BUILD FALSE)

juce_generate_juce_header(QualiaEQ)

juce_add_binary_data(QualiaEQData SOURCES
    resources/fonts/Inter-Regular.otf
    resources/fonts/Inter-SemiBold.otf)

set(QEQ_PLUGIN_SOURCES
    src/PluginProcessor.cpp
    src/PluginEditor.cpp
    src/ui/Theme.cpp
    src/ui/Analyser.cpp
    src/ui/ResponseDisplay.cpp
    src/ui/FilePanel.cpp
    src/ui/TonePanel.cpp
    src/analysis/ToneAnalysis.cpp
    src/OfflineRender.cpp
    ${QEQ_DSP_SOURCES})

target_sources(QualiaEQ PRIVATE ${QEQ_PLUGIN_SOURCES})

target_compile_definitions(QualiaEQ PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    POCKETFFT_NO_MULTITHREADING=1
    QEQ_VERSION="${QEQ_VERSION_STRING}")

target_link_libraries(QualiaEQ
    PRIVATE
        QualiaEQData
        juce::juce_audio_utils
        juce::juce_dsp
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)

if (MSVC)
    target_compile_options(QualiaEQ PRIVATE /bigobj)
endif()

# ASIO for the standalone app (Windows). Point QEQ_ASIO_SDK_DIR at the Steinberg ASIO SDK
# folder that contains common/iasiodrv.h.
set(QEQ_ASIO_SDK_DIR "" CACHE PATH "Steinberg ASIO SDK root (contains common/iasiodrv.h)")
if (WIN32 AND QEQ_ASIO_SDK_DIR AND EXISTS "${QEQ_ASIO_SDK_DIR}/common/iasiodrv.h")
    message(STATUS "QualiaEQ: ASIO enabled (${QEQ_ASIO_SDK_DIR})")
    target_compile_definitions(QualiaEQ PUBLIC JUCE_ASIO=1)
    target_include_directories(QualiaEQ PUBLIC "${QEQ_ASIO_SDK_DIR}/common")
elseif (WIN32)
    message(WARNING "QualiaEQ: ASIO SDK not found - standalone will have no ASIO")
endif()

# ---- offline accuracy verification (no JUCE) ----
add_executable(qeq_verify tools/verify.cpp ${QEQ_DSP_SOURCES})
target_compile_definitions(qeq_verify PRIVATE POCKETFFT_NO_MULTITHREADING=1)

# ---- line-up tone detection test on synthetic tape headers (no JUCE) ----
add_executable(qeq_tonetest tools/tonetest.cpp src/analysis/ToneAnalysis.cpp ${QEQ_DSP_SOURCES})
target_compile_definitions(qeq_tonetest PRIVATE POCKETFFT_NO_MULTITHREADING=1)

# ---- optional headless UI snapshot tool (development only) ----
option(QEQ_BUILD_SNAPSHOT "Build the UI snapshot tool" OFF)
if (QEQ_BUILD_SNAPSHOT)
    juce_add_console_app(qeq_snapshot PRODUCT_NAME "qeq_snapshot")
    juce_generate_juce_header(qeq_snapshot)
    target_sources(qeq_snapshot PRIVATE tools/snapshot.cpp ${QEQ_PLUGIN_SOURCES})
    target_compile_definitions(qeq_snapshot PRIVATE
        JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 POCKETFFT_NO_MULTITHREADING=1 QEQ_SNAPSHOT=1 JUCE_MODAL_LOOPS_PERMITTED=1
        QEQ_VERSION="${QEQ_VERSION_STRING}")
    target_link_libraries(qeq_snapshot PRIVATE QualiaEQData juce::juce_audio_utils juce::juce_dsp
        juce::juce_recommended_config_flags)
endif()
