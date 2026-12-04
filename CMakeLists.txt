cmake_minimum_required(VERSION 3.22)
project(LogicSnapshots VERSION 0.1.0 LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

enable_testing()
add_library(snap_core STATIC core/Model.cpp core/Engine.cpp core/Serialize.cpp core/mcu/Mcu.cpp core/osc/Osc.cpp)
set_target_properties(snap_core PROPERTIES POSITION_INDEPENDENT_CODE ON)
add_executable(core_tests tests/tests.cpp)
target_link_libraries(core_tests PRIVATE snap_core)
add_test(NAME core COMMAND core_tests)

# SNAP_COMPILE_CHECK builds the plugin as VST3 off macOS, only to catch compile errors.
option(SNAP_COMPILE_CHECK "Compile the plugin code on a non-Apple machine" OFF)
if(APPLE OR SNAP_COMPILE_CHECK)
    if(APPLE)
        set(SNAP_FORMAT AU)
    else()
        set(SNAP_FORMAT VST3)
    endif()
    include(FetchContent)
    FetchContent_Declare(JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.4)
    FetchContent_MakeAvailable(JUCE)

    juce_add_plugin(Snapshots
        PRODUCT_NAME "Snapshots"
        PLUGIN_MANUFACTURER_CODE Jshf
        PLUGIN_CODE Snps
        FORMATS ${SNAP_FORMAT}
        AU_MAIN_TYPE kAudioUnitType_Effect
        COPY_PLUGIN_AFTER_BUILD ${APPLE})
    target_sources(Snapshots PRIVATE plugin/Processor.cpp plugin/Editor.cpp plugin/ControlPort.cpp
        plugin/mcu/McuLink.cpp plugin/osc/OscLink.cpp)
    target_compile_definitions(Snapshots PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
    target_link_libraries(Snapshots
        PRIVATE snap_core juce::juce_audio_utils
        PUBLIC juce::juce_recommended_config_flags)
endif()
