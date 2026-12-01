cmake_minimum_required (VERSION 3.22)

# Oldest macOS the app runs on. Must be set before project(), otherwise the build machine's
# own macOS version becomes the minimum (1.0.0 and 1.0.1 only opened on macOS 26).
set (CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "Minimum macOS version")

project (BR41NROD VERSION 1.2.0 LANGUAGES C CXX)

set (CMAKE_CXX_STANDARD 20)
set (CMAKE_CXX_STANDARD_REQUIRED ON)

# ---------------------------------------------------------------------------
# Core: plain C++, no JUCE. MIDI decoding, diagnostics, lock-free FIFO.
# ---------------------------------------------------------------------------
add_library (br41nrod_core STATIC
    core/Describe.cpp
    core/Analyzers.cpp
    core/Routing.cpp
    core/Clock.cpp
    core/Arp.cpp
    core/MidiFile.cpp
    core/HttpLite.cpp
    core/Groove.cpp)
target_include_directories (br41nrod_core PUBLIC core)
target_compile_features (br41nrod_core PUBLIC cxx_std_20)

option (BR41NROD_BUILD_TESTS "Build core tests" ON)
if (BR41NROD_BUILD_TESTS)
    enable_testing()
    find_package (Threads REQUIRED)
    add_executable (CoreTests tests/CoreTests.cpp)
    target_link_libraries (CoreTests PRIVATE br41nrod_core Threads::Threads)
    add_test (NAME CoreTests COMMAND CoreTests)
endif()

option (BR41NROD_BUILD_APP "Build the JUCE application" ON)
if (NOT BR41NROD_BUILD_APP)
    return()
endif()

# ---------------------------------------------------------------------------
# JUCE: use ./JUCE (git submodule) if present, else download the pinned version.
# ---------------------------------------------------------------------------
if (EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
    add_subdirectory (JUCE)
elseif (DEFINED SWTD_JUCE_PATH)
    add_subdirectory ("${SWTD_JUCE_PATH}" JUCE)
else()
    include (FetchContent)
    FetchContent_Declare (JUCE
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.10
        GIT_SHALLOW ON)
    FetchContent_MakeAvailable (JUCE)
endif()

juce_add_gui_app (BR41NROD
    PRODUCT_NAME "BR41NROD"
    COMPANY_NAME "SWTD AUDIO"
    BUNDLE_ID "com.swtdaudio.br41nrod"
    VERSION ${PROJECT_VERSION}
    ICON_BIG "${CMAKE_CURRENT_SOURCE_DIR}/resources/icon.png"
    NEEDS_CURL FALSE
    NEEDS_WEB_BROWSER FALSE
    PLIST_TO_MERGE "<plist><dict><key>NSLocalNetworkUsageDescription</key><string>The phone remote lets your phone control BR41NROD over your Wi-Fi.</string></dict></plist>")

target_sources (BR41NROD PRIVATE
    app/Lang.cpp
    app/Main.cpp
    app/AppCore.cpp
    app/MainComponent.cpp
    app/MidiEngine.cpp
    app/MonitorPage.cpp
    app/MonitorParts.cpp
    app/Platform.cpp
    app/RigPage.cpp
    app/RemoteServer.cpp
    app/Session.cpp
    app/Soundcheck.cpp
    app/SoundcheckPage.cpp
    third_party/qrcodegen/qrcodegen.cpp
    app/ShowRecorder.cpp
    app/StageView.cpp
    app/ZonesPage.cpp)

juce_add_binary_data (BR41NROD_Web SOURCES app/RemotePage.html)

target_include_directories (BR41NROD PRIVATE app swtd-core third_party/qrcodegen)

target_compile_definitions (BR41NROD PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:BR41NROD,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:BR41NROD,JUCE_VERSION>")

option (BR41NROD_SELFTEST "Test builds only: feed synthetic MIDI for UI checks" OFF)
if (BR41NROD_SELFTEST)
    target_compile_definitions (BR41NROD PRIVATE BR41NROD_SELFTEST=1)
endif()

target_link_libraries (BR41NROD
    PRIVATE
        br41nrod_core
        BR41NROD_Web
        juce::juce_audio_basics
        juce::juce_audio_formats
        juce::juce_audio_devices
        juce::juce_events
        juce::juce_graphics
        juce::juce_gui_basics
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
