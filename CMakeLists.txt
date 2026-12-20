cmake_minimum_required(VERSION 3.24)
project(GHOVLZ_DAW VERSION 0.52.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
# Keep dependencies static across reconfigures, including after RtMidi is fetched.
set(BUILD_SHARED_LIBS OFF)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

include(FetchContent)

# SDL owns the desktop window and events only. Keep audio on the DAW's own backends.
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
set(SDL_AUDIO OFF CACHE BOOL "" FORCE)
set(SDL_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_Declare(SDL3
    URL https://github.com/libsdl-org/SDL/releases/download/release-3.2.28/SDL3-3.2.28.tar.gz
    URL_HASH SHA256=1330671214d146f8aeb1ed399fc3e081873cdb38b5189d1f8bb6ab15bbc04211
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(SDL3)

set(JSON_BuildTests OFF CACHE BOOL "" FORCE)
FetchContent_Declare(nlohmann_json
    GIT_REPOSITORY https://github.com/nlohmann/json.git
    GIT_TAG v3.11.3
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(nlohmann_json)

FetchContent_Declare(Catch2
    GIT_REPOSITORY https://github.com/catchorg/Catch2.git
    GIT_TAG v3.7.1
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(Catch2)

if(NOT WIN32)
set(RTMIDI_BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(RTMIDI_BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
FetchContent_Declare(rtmidi
    GIT_REPOSITORY https://github.com/thestk/rtmidi.git
    GIT_TAG 6.0.0
    GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(rtmidi)
endif()

FetchContent_Declare(miniaudio
    GIT_REPOSITORY https://github.com/mackron/miniaudio.git
    GIT_TAG 0.11.22
    GIT_SHALLOW TRUE)
FetchContent_GetProperties(miniaudio)
if(NOT miniaudio_POPULATED)
    FetchContent_Populate(miniaudio)
endif()

FetchContent_Declare(stb
    URL https://codeload.github.com/nothings/stb/tar.gz/9600522de53973336fa033a289858a4354cbb04c
    URL_HASH SHA256=8546b1281cf61e4b5229e9eb05055d765f1b076f6ba03aab377df09a20fb613b
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_GetProperties(stb)
if(NOT stb_POPULATED)
    FetchContent_Populate(stb)
endif()

set(SMTG_ENABLE_VST3_PLUGIN_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SMTG_ENABLE_VST3_HOSTING_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SMTG_ENABLE_VSTGUI_SUPPORT OFF CACHE BOOL "" FORCE)
set(SMTG_CREATE_MODULE_INFO OFF CACHE BOOL "" FORCE)
set(SMTG_RUN_VST_VALIDATOR OFF CACHE BOOL "" FORCE)
set(SMTG_CREATE_PLUGIN_LINK OFF CACHE BOOL "" FORCE)
set(SMTG_CREATE_BUNDLE_FOR_WINDOWS ON CACHE BOOL "" FORCE)
FetchContent_Declare(vst3sdk
    GIT_REPOSITORY https://github.com/steinbergmedia/vst3sdk.git
    GIT_TAG v3.8.1_build_84
    GIT_SHALLOW TRUE
    GIT_SUBMODULES "base;cmake;pluginterfaces;public.sdk")
FetchContent_GetProperties(vst3sdk)
if(NOT vst3sdk_POPULATED)
    FetchContent_Populate(vst3sdk)
endif()

set(SDK_ROOT "${vst3sdk_SOURCE_DIR}")
list(APPEND CMAKE_MODULE_PATH "${SDK_ROOT}/cmake/modules")
include(SMTG_VST3_SDK)
smtg_setup_platform_toolset()
smtg_setup_symbol_visibility()
include_directories(${SDK_ROOT})
smtg_create_lib_base_target()
smtg_create_pluginterfaces_target()
smtg_create_public_sdk_common_target()
target_sources(sdk_common PRIVATE "${SDK_ROOT}/public.sdk/source/common/memorystream.cpp")
smtg_create_public_sdk_target()
if(MINGW)
    # The SDK's optional Data Exchange helper calls std::aligned_alloc, which
    # the Windows CRT lacks. Neither test plug-in uses this helper.
    get_target_property(_sdk_sources sdk SOURCES)
    list(FILTER _sdk_sources EXCLUDE REGEX "/utility/dataexchange[.]cpp$")
    set_property(TARGET sdk PROPERTY SOURCES "${_sdk_sources}")
endif()
target_sources(sdk PRIVATE "${SDK_ROOT}/public.sdk/source/vst/vstsinglecomponenteffect.cpp")
set_source_files_properties("${SDK_ROOT}/public.sdk/source/vst/vstsinglecomponenteffect.cpp"
    PROPERTIES COMPILE_DEFINITIONS PROJECT_INCLUDES_VSTEDITCONTROLLER=1)
smtg_create_public_sdk_hosting_target()
if(WIN32)
    target_sources(sdk_hosting PRIVATE "${SDK_ROOT}/public.sdk/source/vst/hosting/module_win32.cpp")
elseif(APPLE)
    enable_language(OBJCXX)
    target_sources(sdk_hosting PRIVATE "${SDK_ROOT}/public.sdk/source/vst/hosting/module_mac.mm")
    target_link_libraries(sdk_hosting PUBLIC "-framework Cocoa" "-framework CoreFoundation")
else()
    target_sources(sdk_hosting PRIVATE "${SDK_ROOT}/public.sdk/source/vst/hosting/module_linux.cpp")
    target_link_libraries(sdk_hosting PUBLIC dl)
endif()

set(GHOVLZ_VST3_LIBS sdk sdk_hosting sdk_common base pluginterfaces)

if(MSVC)
    add_compile_definitions(NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
endif()

set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
foreach(cfg DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
    string(TOUPPER ${cfg} cfg_u)
    set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_${cfg_u} "${CMAKE_BINARY_DIR}/bin/${cfg}")
endforeach()

add_library(ghovlz_core STATIC
    src/core/RtGuard.cpp src/core/Assets.cpp
    src/dsp/Devices.cpp
    src/dsp/Tuner.cpp
    src/dsp/Presets.cpp
    src/dsp/Chains.cpp
    src/dsp/LayerRack.cpp src/dsp/RackFile.cpp
    src/dsp/PresetFile.cpp
    src/dsp/Arc.cpp src/dsp/WaveData.cpp src/dsp/WaveFile.cpp src/dsp/ArcTables.cpp src/dsp/WaveModifiers.cpp src/dsp/EnvelopeFit.cpp
    src/io/WavFile.cpp
    src/model/Project.cpp src/model/Portable.cpp src/model/Recovery.cpp src/model/MidiFile.cpp src/model/MidiRead.cpp
    src/engine/DrumAnalysis.cpp src/engine/PitchAnalysis.cpp src/engine/StemSplit.cpp
    src/engine/Engine.cpp src/engine/TabMonitor.cpp src/engine/VocalPitch.cpp
    src/host/PluginHost.cpp src/host/PluginCatalog.cpp src/host/AuditionWorker.cpp
    src/audio/FakeBackend.cpp)
target_include_directories(ghovlz_core PUBLIC "${CMAKE_SOURCE_DIR}/src")
target_link_libraries(ghovlz_core PUBLIC nlohmann_json::nlohmann_json ${GHOVLZ_VST3_LIBS})
if(UNIX AND NOT APPLE)
    target_link_libraries(ghovlz_core PUBLIC pthread dl)
endif()

if(WIN32)
    set(GHOVLZ_VST3_MAIN "${SDK_ROOT}/public.sdk/source/main/dllmain.cpp")
elseif(APPLE)
    set(GHOVLZ_VST3_MAIN "${SDK_ROOT}/public.sdk/source/main/macmain.cpp")
else()
    set(GHOVLZ_VST3_MAIN "${SDK_ROOT}/public.sdk/source/main/linuxmain.cpp")
endif()
smtg_add_vst3plugin(GhovlzTestGain PACKAGE_NAME "GHOVLZ Test Gain" SOURCES_LIST plugins/Gain.cpp "${GHOVLZ_VST3_MAIN}")
target_link_libraries(GhovlzTestGain PRIVATE sdk sdk_common base pluginterfaces)
smtg_add_vst3plugin(GhovlzTestInstrument PACKAGE_NAME "GHOVLZ Test Instrument" SOURCES_LIST plugins/Gain.cpp "${GHOVLZ_VST3_MAIN}")
target_compile_definitions(GhovlzTestInstrument PRIVATE GHOVLZ_INSTRUMENT_FIXTURE=1)
target_link_libraries(GhovlzTestInstrument PRIVATE sdk sdk_common base pluginterfaces)
get_target_property(_instrument_path GhovlzTestInstrument SMTG_PLUGIN_PACKAGE_PATH)
smtg_add_vst3plugin(GhovlzCrash PACKAGE_NAME "GHOVLZ Crash" SOURCES_LIST plugins/Crash.cpp "${GHOVLZ_VST3_MAIN}")
target_link_libraries(GhovlzCrash PRIVATE sdk sdk_common base pluginterfaces)

add_executable(GhovlzPluginScan scanner/main.cpp)
target_link_libraries(GhovlzPluginScan PRIVATE ghovlz_core ${GHOVLZ_VST3_LIBS})
if(WIN32)
    target_sources(ghovlz_core PRIVATE src/host/LegacyPlugin.cpp)
    add_library(GhovlzLegacyGain MODULE plugins/LegacyGain.cpp)
    target_include_directories(GhovlzLegacyGain PRIVATE "${CMAKE_SOURCE_DIR}/src")
    set_target_properties(GhovlzLegacyGain PROPERTIES PREFIX "" OUTPUT_NAME "GHOVLZ Legacy Gain")
endif()
if(UNIX AND NOT APPLE)
    target_link_libraries(GhovlzPluginScan PRIVATE pthread dl)
endif()

add_library(ghovlz_ui STATIC src/ui/Paint.cpp src/ui/StudioPrompt.cpp src/ui/VocalEditor.cpp src/ui/GuitarTab.cpp src/ui/Studio.cpp src/ui/LayerEditing.cpp src/ui/AgentPlan.cpp src/ui/EditPlan.cpp src/ui/MidiPlan.cpp src/ui/MidiAudition.cpp src/ui/PresetAudition.cpp src/ui/LibraryAudition.cpp src/ui/MidiLibrary.cpp src/ui/MidiDrop.cpp src/ui/FilePreview.cpp src/ui/WaveDrop.cpp src/ui/SoundDraft.cpp src/ui/AssistantWork.cpp
    src/ui/RebuildRequest.cpp src/ui/RebuildSession.cpp src/ui/Rebuild.cpp src/ui/ProjectMemory.cpp src/ui/Monitor.cpp src/ui/ScopeAnalysis.cpp src/ui/MixAnalysis.cpp src/ui/ArcEditor.cpp src/ui/WaveEdit.cpp src/ui/WaveGhost.cpp src/ui/WaveSample.cpp
    src/ui/Selection.cpp src/ui/ArrangementDrag.cpp src/ui/Automation.cpp src/ui/DeviceEditing.cpp src/ui/Envelope.cpp
    src/ui/AutomationTake.cpp src/ui/Recording.cpp src/ui/Controllers.cpp src/ui/PluginBrowser.cpp
    src/ui/NativeBrowser.cpp src/ui/DeviceSearch.cpp src/ui/DeviceTransfer.cpp src/ui/DeviceTags.cpp
    src/ui/LibraryInsert.cpp src/ui/LibrarySearch.cpp src/ui/PreviewBank.cpp src/ui/BankBrowser.cpp
    src/ui/EffectGraph.cpp src/ui/Meter.cpp src/ui/SoftwareCanvas.cpp src/app/LocalControl.cpp)
target_include_directories(ghovlz_ui PRIVATE "${stb_SOURCE_DIR}")
set_source_files_properties(src/core/Assets.cpp PROPERTIES COMPILE_DEFINITIONS "GHOVLZ_ASSETS_DIR=\"${CMAKE_SOURCE_DIR}/assets\"")
target_link_libraries(ghovlz_ui PUBLIC ghovlz_core)
target_link_libraries(GhovlzPluginScan PRIVATE ghovlz_ui)

# Resolve only our own test bundles, without scanning parent directories at startup.
get_target_property(_gain_path GhovlzTestGain SMTG_PLUGIN_PACKAGE_PATH)
get_target_property(_crash_path GhovlzCrash SMTG_PLUGIN_PACKAGE_PATH)
add_executable(GhovlzTests tests/Tests.cpp tests/ArcTests.cpp tests/ArcVintageTests.cpp tests/ArcModernTests.cpp tests/ChainTests.cpp tests/EditingTests.cpp
    tests/AutomationTests.cpp tests/TakeTests.cpp tests/RecordingTests.cpp
    tests/MidiLearnTests.cpp tests/ControllerTests.cpp tests/DriveTests.cpp tests/PluginEditTests.cpp
    tests/CatalogTests.cpp tests/ProbeTests.cpp tests/BrowserTests.cpp tests/LegacyTests.cpp
    tests/DeviceTransferTests.cpp tests/NativeBrowserTests.cpp tests/DeviceSearchTests.cpp
    tests/LibrarySearchTests.cpp tests/LibraryInsertTests.cpp tests/LibraryDragTests.cpp
    tests/ClipSafetyTests.cpp tests/TakeSafetyTests.cpp tests/CompTests.cpp tests/PunchTests.cpp tests/TrackGroupTests.cpp tests/LinkedTests.cpp tests/ExportTests.cpp tests/WorkflowTests.cpp tests/LayerRackTests.cpp tests/RackFileTests.cpp tests/RackBrowserTests.cpp tests/RackEditTests.cpp
    tests/ArrangementDragTests.cpp tests/RoutingTests.cpp tests/SessionTests.cpp tests/GlobalTests.cpp
    tests/PianoTests.cpp tests/RecoveryTests.cpp tests/AudioPanelTests.cpp
    tests/TrackOffsetTests.cpp tests/TrackOffsetUiTests.cpp tests/AsioFormatTests.cpp
    tests/TapeTests.cpp tests/AnalogTests.cpp tests/ColorPanelTests.cpp tests/AgentPlanTests.cpp tests/SoundDraftTests.cpp tests/EditPlanTests.cpp tests/MidiPlanTests.cpp tests/MidiAuditionTests.cpp tests/PresetAuditionTests.cpp tests/LibraryAuditionTests.cpp tests/BankBrowserTests.cpp tests/PluginProgramTests.cpp tests/AuditionWorkerTests.cpp tests/PreviewMonitorTests.cpp tests/AssistantWorkTests.cpp tests/PerformanceTests.cpp tests/ProjectMemoryTests.cpp tests/MonitorTests.cpp tests/ScopeTests.cpp tests/AnalogCompatibilityTests.cpp
    tests/PeakEffectsTests.cpp tests/StereoEffectsTests.cpp tests/ShapeEffectsTests.cpp tests/EffectReadingTests.cpp tests/GuitarTabTests.cpp tests/VocalPitchTests.cpp tests/TunerTests.cpp tests/LocalControlTests.cpp
    tests/MidiFileTests.cpp tests/MidiReadTests.cpp tests/MidiLibraryTests.cpp tests/MidiDropTests.cpp tests/PitchAnalysisTests.cpp tests/DrumAnalysisTests.cpp tests/MixAnalysisTests.cpp
    tests/TomDetectionTests.cpp tests/CymbalDetectionTests.cpp tests/DrumScoreTests.cpp
    src/app/AgentKeys.cpp src/app/StudioCodex.cpp tests/AgentKeyTests.cpp tests/StudioCodexTests.cpp
    tests/WaveDataTests.cpp tests/WaveFileTests.cpp tests/ArcTableTests.cpp tests/WaveEditTests.cpp tests/WaveSampleTests.cpp tests/WaveModifierTests.cpp tests/EnvelopeFitTests.cpp
    tests/RebuildTests.cpp tests/RebuildSessionTests.cpp
    tests/StemSplitTests.cpp tests/DrumMachineTests.cpp tests/RemixTests.cpp tests/OutputRoutingTests.cpp tests/Arrange44Tests.cpp tests/Workspace45Tests.cpp tests/Portable50Tests.cpp tests/Display47Tests.cpp tests/Device48Tests.cpp)
if(WIN32)
    target_compile_definitions(GhovlzTests PRIVATE GHOVLZ_TEST_VST2="$<TARGET_FILE:GhovlzLegacyGain>")
    add_library(GhovlzLegacyInstrument MODULE plugins/LegacyGain.cpp)
    target_include_directories(GhovlzLegacyInstrument PRIVATE "${CMAKE_SOURCE_DIR}/src")
    target_compile_definitions(GhovlzLegacyInstrument PRIVATE GHOVLZ_INSTRUMENT_FIXTURE=1)
    set_target_properties(GhovlzLegacyInstrument PROPERTIES PREFIX "" OUTPUT_NAME "GHOVLZ Test Instrument")
    target_compile_definitions(GhovlzTests PRIVATE GHOVLZ_TEST_VST2_INSTRUMENT="$<TARGET_FILE:GhovlzLegacyInstrument>")
    add_dependencies(GhovlzTests GhovlzLegacyGain GhovlzLegacyInstrument)
    target_link_libraries(GhovlzTests PRIVATE advapi32 user32 gdi32 ole32)
endif()
target_compile_definitions(GhovlzTests PRIVATE GHOVLZ_TEST_INSTRUMENT="${_instrument_path}" GHOVLZ_TEST_GAIN="${_gain_path}"
    GHOVLZ_TEST_CRASH="${_crash_path}" GHOVLZ_TEST_SCANNER="$<TARGET_FILE:GhovlzPluginScan>")
target_link_libraries(GhovlzTests PRIVATE ghovlz_ui Catch2::Catch2WithMain)
add_dependencies(GhovlzTests GhovlzTestGain GhovlzTestInstrument GhovlzCrash GhovlzPluginScan)

if(WIN32)
    option(GHOVLZ_WITH_ASIO "Build the ASIO backend. The SDK is downloaded into the build tree unless GHOVLZ_ASIO_SDK_DIR is set." ON)
else()
    option(GHOVLZ_WITH_ASIO "Build the ASIO backend. Windows only." OFF)
endif()
set(GHOVLZ_ASIO_SDK_DIR "" CACHE PATH "Local ASIO SDK directory containing common/asio.h. Leave empty to download it into the build tree.")

set(GHOVLZ_STUDIO_CODEX "" CACHE FILEPATH "Private studio build only. Absolute path to a trusted Windows Codex CLI. Leave empty for the portable.")
add_executable(GhovlzDAW
    src/app/main.cpp src/app/AgentKeys.cpp
    src/app/PlatformSDL.cpp src/app/Loading.cpp src/app/AgentClient.cpp src/app/ProcessUsage.cpp
    src/audio/AudioIO.cpp
    src/audio/AsioBackend.cpp
    src/midi/MidiIO.cpp)
if(WIN32)
    target_sources(GhovlzDAW PRIVATE src/ui/Direct2DCanvas.cpp)
    target_link_libraries(GhovlzDAW PRIVATE d3d11 d3dcompiler dxgi d2d1 dwrite windowscodecs ole32 uuid avrt winhttp advapi32 user32 gdi32)
    if(GHOVLZ_STUDIO_CODEX)
        if(NOT IS_ABSOLUTE "${GHOVLZ_STUDIO_CODEX}" OR NOT EXISTS "${GHOVLZ_STUDIO_CODEX}")
            message(FATAL_ERROR "Expected an absolute path to the Codex CLI")
        endif()
        target_sources(GhovlzDAW PRIVATE src/app/StudioCodex.cpp)
        set_source_files_properties(src/app/AgentClient.cpp PROPERTIES
            COMPILE_DEFINITIONS "GHOVLZ_STUDIO_CODEX=L\"${GHOVLZ_STUDIO_CODEX}\"")
    endif()
endif()
target_include_directories(GhovlzDAW PRIVATE "${miniaudio_SOURCE_DIR}")
target_link_libraries(GhovlzDAW PRIVATE ghovlz_ui SDL3::SDL3-static)
if(WIN32)
    target_link_libraries(GhovlzDAW PRIVATE winmm)
    target_sources(GhovlzTests PRIVATE tests/WinMidiTests.cpp)
    target_link_libraries(GhovlzTests PRIVATE winmm)
else()
    target_link_libraries(GhovlzDAW PRIVATE rtmidi)
endif()
add_dependencies(GhovlzDAW GhovlzPluginScan)
if(GHOVLZ_WITH_ASIO)
    if(NOT WIN32)
        message(FATAL_ERROR "GHOVLZ_WITH_ASIO is the Windows ASIO host. Configure it on Windows.")
    endif()
    set(_ghovlz_asio "${GHOVLZ_ASIO_SDK_DIR}")
    if(NOT _ghovlz_asio)
        set(_ghovlz_asio_zip "${CMAKE_BINARY_DIR}/asio-sdk/ASIO-SDK_2.3.4_2025-10-15.zip")
        set(_ghovlz_asio_root "${CMAKE_BINARY_DIR}/asio-sdk")
        if(NOT EXISTS "${_ghovlz_asio_root}/ASIOSDK/common/asio.h")
            message(STATUS "Downloading the ASIO SDK into the build tree")
            file(DOWNLOAD
                https://download.steinberg.net/sdk_downloads/ASIO-SDK_2.3.4_2025-10-15.zip
                "${_ghovlz_asio_zip}"
                EXPECTED_HASH SHA256=d5ebf0c20dd2c5f43771fd0c1418f4b361bf52434ee670097cfa6b3a335e2eca
                SHOW_PROGRESS
                STATUS _ghovlz_asio_status)
            list(GET _ghovlz_asio_status 0 _ghovlz_asio_code)
            if(NOT _ghovlz_asio_code EQUAL 0)
                message(FATAL_ERROR "ASIO SDK download failed: ${_ghovlz_asio_status}. Set GHOVLZ_ASIO_SDK_DIR to a local copy.")
            endif()
            file(ARCHIVE_EXTRACT INPUT "${_ghovlz_asio_zip}" DESTINATION "${_ghovlz_asio_root}")
        endif()
        set(_ghovlz_asio "${_ghovlz_asio_root}/ASIOSDK")
    endif()
    if(NOT EXISTS "${_ghovlz_asio}/common/asio.h")
        message(FATAL_ERROR "GHOVLZ_ASIO_SDK_DIR does not contain common/asio.h: ${_ghovlz_asio}")
    endif()
    target_compile_definitions(GhovlzDAW PRIVATE GHOVLZ_WITH_ASIO=1)
    target_compile_definitions(GhovlzTests PRIVATE GHOVLZ_WITH_ASIO=1 GHOVLZ_ASIO_TEST=1)
    target_sources(GhovlzTests PRIVATE src/audio/AsioBackend.cpp tests/AsioBackendTests.cpp)
    foreach(host IN ITEMS GhovlzDAW GhovlzTests)
        target_include_directories(${host} PRIVATE "${_ghovlz_asio}/common")
        target_link_libraries(${host} PRIVATE advapi32 ole32 uuid)
    endforeach()
    message(STATUS "ASIO backend enabled from ${_ghovlz_asio}")
endif()
if(UNIX AND NOT APPLE)
    target_link_libraries(GhovlzDAW PRIVATE asound pthread)
endif()
set_target_properties(GhovlzDAW PROPERTIES OUTPUT_NAME "GHOVLZ DAW")

include(CTest)
add_test(NAME ghovlz_tests COMMAND GhovlzTests)
add_test(NAME native_window COMMAND GhovlzDAW --window-smoke)
set_tests_properties(native_window PROPERTIES ENVIRONMENT "SDL_VIDEO_DRIVER=dummy" TIMEOUT 60)
add_test(NAME no_juce COMMAND ${CMAKE_COMMAND} -DGHOVLZ_SOURCE_DIR=${CMAKE_SOURCE_DIR} -P ${CMAKE_SOURCE_DIR}/cmake/NoJuce.cmake)
find_package(Python3 COMPONENTS Interpreter)
if(Python3_Interpreter_FOUND)
    add_test(NAME no_asio_sdk COMMAND ${Python3_EXECUTABLE} ${CMAKE_SOURCE_DIR}/tools/check_no_asio_sdk.py)
endif()
set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT GhovlzDAW)
