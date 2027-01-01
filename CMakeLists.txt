cmake_minimum_required(VERSION 3.22)
if(APPLE)
    project(DRMR VERSION 1.1.0 LANGUAGES C CXX OBJC OBJCXX)
else()
    project(DRMR VERSION 1.1.0 LANGUAGES C CXX)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
option(DRMR_PLUGIN "Build the plugin" ON)
option(DRMR_TESTS "Build the engine tests" OFF)

file(GLOB ENGINE CONFIGURE_DEPENDS Source/engine/*.cpp Source/engine/content/*.cpp Source/engine/session/*.cpp)

if(DRMR_PLUGIN)
    if(DEFINED JUCE_DIR_LOCAL)
        add_subdirectory(${JUCE_DIR_LOCAL} juce)
    else()
        include(FetchContent)
        FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 9.0.7 GIT_SHALLOW TRUE)
        FetchContent_MakeAvailable(JUCE)
    endif()

    if(IOS)
        set(FORMATS AUv3 Standalone)
    else()
        set(FORMATS Standalone)     # desktop build is only for previewing the screen while developing
    endif()

    juce_add_plugin(DRMR
        COMPANY_NAME "maxxpower18"
        BUNDLE_ID "com.maxxpower18.drmr"
        PLUGIN_MANUFACTURER_CODE DrmR
        PLUGIN_CODE DRMR
        PRODUCT_NAME "DRMR"
        FORMATS ${FORMATS}
        IS_SYNTH FALSE
        NEEDS_MIDI_INPUT TRUE
        NEEDS_MIDI_OUTPUT TRUE
        IS_MIDI_EFFECT TRUE
        AU_MAIN_TYPE kAudioUnitType_MIDIProcessor
        EDITOR_WANTS_KEYBOARD_FOCUS TRUE
        MICROPHONE_PERMISSION_ENABLED FALSE
        REQUIRES_FULL_SCREEN FALSE
        BACKGROUND_AUDIO_ENABLED TRUE
        TARGETED_DEVICE_FAMILY "2"
        IPAD_SCREEN_ORIENTATIONS UIInterfaceOrientationLandscapeLeft UIInterfaceOrientationLandscapeRight UIInterfaceOrientationPortrait UIInterfaceOrientationPortraitUpsideDown
        ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/Assets/AppIcon.png")

if(IOS)
    set_target_properties(DRMR PROPERTIES XCODE_ATTRIBUTE_IPHONEOS_DEPLOYMENT_TARGET "16.0")
endif()

    juce_add_binary_data(DRMRAssets SOURCES
        Assets/BigShoulders-Black.ttf Assets/Barlow-Medium.ttf Assets/Barlow-Bold.ttf)

    target_sources(DRMR PRIVATE ${ENGINE}
        Source/plugin/Processor.cpp
        Source/plugin/Editor.cpp
        Source/plugin/PreviewKit.cpp
        Source/plugin/Presets.cpp)
    if(IOS)
        target_sources(DRMR PRIVATE Source/plugin/MidiDrag.mm)
        set_source_files_properties(Source/plugin/MidiDrag.mm PROPERTIES COMPILE_FLAGS "-fobjc-arc")
        target_link_libraries(DRMR PRIVATE "-framework UIKit" "-framework UniformTypeIdentifiers")
    else()
        target_sources(DRMR PRIVATE Source/plugin/MidiDrag.cpp)
    endif()

    target_compile_definitions(DRMR PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_DISPLAY_SPLASH_SCREEN=0 $<$<BOOL:${DRMR_SCREENS}>:JUCE_MODAL_LOOPS_PERMITTED=1>)
    target_link_libraries(DRMR
        PRIVATE DRMRAssets juce::juce_audio_utils juce::juce_audio_processors juce::juce_gui_extra
        PUBLIC juce::juce_recommended_config_flags)
endif()

if(DRMR_TESTS)
    enable_testing()
    add_library(DrmrTestEngine STATIC ${ENGINE})
    target_include_directories(DrmrTestEngine PUBLIC Source/engine)
    foreach(test EngineTests PlaybackRegression SessionsRegression TransitionTests)
        add_executable(${test} tests/${test}.cpp)
        target_link_libraries(${test} PRIVATE DrmrTestEngine)
        add_test(NAME ${test} COMMAND ${test})
    endforeach()
endif()

option(DRMR_SCREENS "Build the screenshot tool" OFF)
if(DRMR_SCREENS)
    foreach(tool Screens PluginCheck ProcessorRegression)
        juce_add_console_app(${tool})
        target_sources(${tool} PRIVATE tools/${tool}.cpp)
        target_include_directories(${tool} PRIVATE $<TARGET_PROPERTY:DRMR,INCLUDE_DIRECTORIES>)
        target_compile_definitions(${tool} PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1 $<TARGET_PROPERTY:DRMR,COMPILE_DEFINITIONS>)
        target_link_libraries(${tool} PRIVATE DRMR DRMRAssets)
    endforeach()
endif()
