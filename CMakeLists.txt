# HOT-STEP LINK -- DAW bridge to a local HOT-Step server
# Copyright (C) 2026 A&E Concepts. Licensed under AGPL-3.0-or-later (see LICENSE).
# Open source: self-contained, depends only on JUCE, the vendored MIT headers in third_party and clap-juce-extensions (MIT) (see THIRD_PARTY_NOTICES.md).
cmake_minimum_required(VERSION 3.22)

set(PLUGIN_TARGET "HOTSTEP_LINK")
set(PLUGIN_CODE   "Hslk")

project(${PLUGIN_TARGET} VERSION 0.5.27)
# project(VERSION) is the single version source: juce_add_plugin inherits it as JucePlugin_VersionString;
# the console test app gets the same define below.
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# CLAP via clap-juce-extensions (MIT), pinned to the same commit and patch as the MDMAchine suite.
include(FetchContent)
FetchContent_Declare(clap-juce-extensions
    GIT_REPOSITORY https://github.com/free-audio/clap-juce-extensions
    GIT_TAG        55525c9858d4b25687be7759a5e0f70eccef218e
    # one combined patch: host param rescan after stateLoad, and stateLoad returns false for a chunk
    # that is not a JUCE state (clap-validator state-invalid-random). Fails configure if it no longer applies.
    PATCH_COMMAND ${CMAKE_COMMAND} "-DPATCH_FILE=${CMAKE_CURRENT_SOURCE_DIR}/cmake/patches/clap-juce-extensions-state.patch" -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/patches/apply_git_patch.cmake")
FetchContent_MakeAvailable(clap-juce-extensions)

if(DEFINED ENV{JUCE_DIR})
    set(_hslink_juce_default "$ENV{JUCE_DIR}")
else()
    set(_hslink_juce_default "${CMAKE_CURRENT_SOURCE_DIR}/../JUCE")
endif()
set(JUCE_DIR "${_hslink_juce_default}" CACHE PATH "Path to a JUCE 8 checkout (env JUCE_DIR, else ../JUCE, else FetchContent)")
# Default contract stub for live tests; override at runtime with env HSLINK_STUB.
set(_hslink_stub_default "${CMAKE_CURRENT_SOURCE_DIR}/../HOT-Step-CPP/server/scripts/daw-contract-stub.mjs")
# First existing wins: a HOT-Step-CPP checkout one, two or three levels above this repo, then
# env HOTSTEP_CPP_DIR. If none exists the default stays the first path and the live tests
# print SKIPPED and exit 77 (never a pass).
# The stub in this repo comes first: it is a superset of the HOT-Step-CPP one (it adds the
# trunc, slow, badid and slowsubmit caption modes), and the HOT-Step-CPP copy alone fails
# 7 checks of the takes group (3 T-D, 4 Y1-E) that need those modes (card link-stub-download-cluster-1214).
set(_hslink_stub_candidates
    "${CMAKE_CURRENT_SOURCE_DIR}/tests/stub/daw-contract-stub.mjs"
    "${CMAKE_CURRENT_SOURCE_DIR}/../HOT-Step-CPP/server/scripts/daw-contract-stub.mjs"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../HOT-Step-CPP/server/scripts/daw-contract-stub.mjs"
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../HOT-Step-CPP/server/scripts/daw-contract-stub.mjs"
    "$ENV{HOTSTEP_CPP_DIR}/server/scripts/daw-contract-stub.mjs")
foreach(_c IN LISTS _hslink_stub_candidates)
    if(EXISTS "${_c}")
        get_filename_component(_hslink_stub_default "${_c}" ABSOLUTE)
        break()
    endif()
endforeach()
set(HSLINK_STUB_DEFAULT "${_hslink_stub_default}" CACHE FILEPATH "Default daw-contract-stub.mjs for live tests (HOT-Step-CPP checkout one to three levels above this repo, or env HOTSTEP_CPP_DIR)")
# A cached path from an older configure that no longer exists must not keep the tests skipping.
if(NOT EXISTS "${HSLINK_STUB_DEFAULT}" AND EXISTS "${_hslink_stub_default}")
    set(HSLINK_STUB_DEFAULT "${_hslink_stub_default}" CACHE FILEPATH "Default daw-contract-stub.mjs for live tests" FORCE)
endif()
# A build folder configured before the repo stub was preferred caches the HOT-Step-CPP copy: move it over.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/stub/daw-contract-stub.mjs"
   AND HSLINK_STUB_DEFAULT MATCHES "HOT-Step-CPP/server/scripts/daw-contract-stub\\.mjs$")
    get_filename_component(_hslink_stub_default "${CMAKE_CURRENT_SOURCE_DIR}/tests/stub/daw-contract-stub.mjs" ABSOLUTE)
    set(HSLINK_STUB_DEFAULT "${_hslink_stub_default}" CACHE FILEPATH "Default daw-contract-stub.mjs for live tests" FORCE)
endif()
if(EXISTS "${JUCE_DIR}/CMakeLists.txt")
    add_subdirectory(${JUCE_DIR} ${CMAKE_BINARY_DIR}/JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(juce GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.12 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(juce)
endif()

juce_add_plugin(${PLUGIN_TARGET}
    COMPANY_NAME             "HOT-Step"
    BUNDLE_ID                com.hotstep.link
    PLUGIN_MANUFACTURER_CODE Hstp
    PLUGIN_CODE              ${PLUGIN_CODE}
    FORMATS                  VST3 Standalone CLAP AU
    AU_MAIN_TYPE             kAudioUnitType_Effect
    PRODUCT_NAME             "HOT-STEP LINK"
    IS_SYNTH                 FALSE
    NEEDS_MIDI_INPUT         FALSE
    NEEDS_MIDI_OUTPUT        FALSE
    IS_MIDI_EFFECT           FALSE
    COPY_PLUGIN_AFTER_BUILD  FALSE
    # macOS only (ignored on Windows): the HOT-Step server address is plain http.
    PLIST_TO_MERGE           "<plist><dict><key>NSAppTransportSecurity</key><dict><key>NSAllowsArbitraryLoads</key><true/></dict><key>NSLocalNetworkUsageDescription</key><string>HOT-STEP LINK connects to your Hot-Step server on your network.</string></dict></plist>"
)

clap_juce_extensions_plugin(TARGET ${PLUGIN_TARGET}
    CLAP_ID       "com.mdmachine.hotstep-link"
    CLAP_FEATURES "audio-effect" "utility")
# clap-juce-extensions builds its own _CLAP target, which JUCE does not give the generated
# VERSIONINFO resource (VST3 and Standalone get it). Add the same .rc so the .clap file shows the version.
if(WIN32)
    target_sources(${PLUGIN_TARGET}_CLAP PRIVATE
        "${CMAKE_CURRENT_BINARY_DIR}/${PLUGIN_TARGET}_artefacts/JuceLibraryCode/${PLUGIN_TARGET}_resources.rc")
endif()

target_sources(${PLUGIN_TARGET} PRIVATE
    source/PluginProcessor.cpp source/PluginProcessor.h
    source/PluginEditor.cpp    source/PluginEditor.h
    source/CollectionStore.cpp source/CollectionStore.h
    source/PromptHistory.cpp   source/PromptHistory.h
    source/ExclusiveFile.cpp   source/ExclusiveFile.h
    source/DeletedFolder.cpp   source/DeletedFolder.h
    source/TempoMeasure.cpp    source/TempoMeasure.h
    source/TakeStretch.cpp     source/TakeStretch.h
    source/TakeEdit.cpp        source/TakeEdit.h
    source/TakePeaks.cpp       source/TakePeaks.h
    source/WavTempoTag.cpp     source/WavTempoTag.h
    source/TakeEditorPanel.cpp source/TakeEditorPanel.h
    source/FactoryPresets.h)

# Only the plugin source folder and the vendored headers (third_party) are on the include path.
target_include_directories(${PLUGIN_TARGET} PRIVATE source third_party)

target_compile_definitions(${PLUGIN_TARGET} PUBLIC
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0 NOMINMAX=1 WIN32_LEAN_AND_MEAN=1)

target_link_libraries(${PLUGIN_TARGET} PRIVATE
    juce::juce_audio_utils juce::juce_audio_processors juce::juce_dsp
    PUBLIC juce::juce_recommended_config_flags juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags)

# Standalone app only: our own app class (source/StandaloneApp.cpp) so a test launch can keep the
# app's settings file in a scratch folder (HSLINK_STANDALONE_SETTINGS_DIR, see source/StandaloneSettings.h).
# The flag makes JUCE skip its stock app class; the VST3, CLAP and AU targets are unchanged.
if(TARGET ${PLUGIN_TARGET}_Standalone)
    target_sources(${PLUGIN_TARGET}_Standalone PRIVATE source/StandaloneApp.cpp source/StandaloneSettings.h)
    target_compile_definitions(${PLUGIN_TARGET}_Standalone PRIVATE JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1)
endif()

# Console tests: host sync (R1b) and capture ring + WAV writer (R2a).
# -DHSLINK_TEETH=BAD_SYNC, NO_RESAMPLE, NO_GAIN, NO_AUD_RESAMPLE, BAD_PPQ, NO_XFADE, NO_LOOP_END, NO_REGION, NO_SOURCE_GATE, KEY_IN_STATE, NO_MODEL, NO_SEED_KEY, NO_PEAKS, NO_LYRICS, NO_CAPTION_STATE, NO_POLL_GATE, BAD_PACK, NO_AB, NO_SANITIZE, NO_ROLE, EA_BYPASS_CUT, EA_FLAG_FIRST, EA_BYPASS_PUBLISH, NO_TEMPO_GATE, MIDI_SINGLE_TEMPO, URL_LEAK, URL_TYPED_SAVE, NO_PHASE, EA_NO_TRY, MIDI_CLEAN_FRESH, TAG_BPMKNOWN or PRESETS
# builds a deliberately broken copy.
juce_add_console_app(HSLINK_Tests PRODUCT_NAME "HSLINK_Tests")
target_sources(HSLINK_Tests PRIVATE
    tests/HslinkTests.cpp source/PluginProcessor.cpp source/PluginEditor.cpp source/CollectionStore.cpp source/PromptHistory.cpp
    source/ExclusiveFile.cpp source/DeletedFolder.cpp source/TempoMeasure.cpp source/TakeStretch.cpp
    source/TakeEdit.cpp source/TakePeaks.cpp source/TakeEditorPanel.cpp source/WavTempoTag.cpp)
target_include_directories(HSLINK_Tests PRIVATE source third_party)
target_compile_definitions(HSLINK_Tests PRIVATE
    HSLINK_STUB_DEFAULT_PATH="${HSLINK_STUB_DEFAULT}"
    HSLINK_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures"
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 HSLINK_TEST_HOOKS=1
    JucePlugin_Name="HOT-STEP LINK" JucePlugin_VersionString="${PROJECT_VERSION}" NOMINMAX=1 WIN32_LEAN_AND_MEAN=1)
if(HSLINK_TEETH)
    target_compile_definitions(HSLINK_Tests PRIVATE HSLINK_TEETH_${HSLINK_TEETH}=1)
endif()
target_link_libraries(HSLINK_Tests PRIVATE
    juce::juce_audio_utils juce::juce_audio_processors juce::juce_dsp
    juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# Console test for MIDI drum export: GM note per hit type and take-relative velocity.
# -DHSLINK_TEETH=MIDI_ONE_NOTE builds the old one-note export; MIDI_NO_GATE drops the onset gate.
juce_add_console_app(HSLINK_MidiDrumTest PRODUCT_NAME "HSLINK_MidiDrumTest")
target_sources(HSLINK_MidiDrumTest PRIVATE tests/MidiDrumTest.cpp source/TempoMeasure.cpp)
target_include_directories(HSLINK_MidiDrumTest PRIVATE source)
target_compile_definitions(HSLINK_MidiDrumTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 NOMINMAX=1 WIN32_LEAN_AND_MEAN=1)
if(HSLINK_TEETH)
    target_compile_definitions(HSLINK_MidiDrumTest PRIVATE HSLINK_TEETH_${HSLINK_TEETH}=1)
endif()
target_link_libraries(HSLINK_MidiDrumTest PRIVATE juce::juce_audio_basics juce::juce_audio_formats juce::juce_recommended_config_flags)

# Console test for the chord export (C2). -DHSLINK_TEETH=CHORD_NO_SMOOTH, CHORD_ROOT_SWAP or CHORD_LOW_FLOOR (CHORD_NO_KEY informational: no fixture where the key bonus decides).
juce_add_console_app(HSLINK_MidiChordTest PRODUCT_NAME "HSLINK_MidiChordTest")
target_sources(HSLINK_MidiChordTest PRIVATE tests/MidiChordTest.cpp)
target_include_directories(HSLINK_MidiChordTest PRIVATE source)
target_compile_definitions(HSLINK_MidiChordTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 NOMINMAX=1 WIN32_LEAN_AND_MEAN=1)
if(HSLINK_TEETH)
    target_compile_definitions(HSLINK_MidiChordTest PRIVATE HSLINK_TEETH_${HSLINK_TEETH}=1)
endif()
target_link_libraries(HSLINK_MidiChordTest PRIVATE juce::juce_audio_basics juce::juce_audio_formats juce::juce_recommended_config_flags)

# Console test for the pure helpers in ChordExport.h (names, tables, key signature, key detection, scale
# membership, voicing, fft). Teeth: -DHSLINK_CHORDHELPERS_SRC=<dir holding a mutated ChordExport.h and
# MidiExport.h>; that directory is searched before source/, so each mutant must make a check FAIL.
juce_add_console_app(HSLINK_ChordHelpersTest PRODUCT_NAME "HSLINK_ChordHelpersTest")
target_sources(HSLINK_ChordHelpersTest PRIVATE tests/ChordHelpersTest.cpp)
if(HSLINK_CHORDHELPERS_SRC)
    target_include_directories(HSLINK_ChordHelpersTest BEFORE PRIVATE ${HSLINK_CHORDHELPERS_SRC})
endif()
target_include_directories(HSLINK_ChordHelpersTest PRIVATE source)
target_compile_definitions(HSLINK_ChordHelpersTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 NOMINMAX=1 WIN32_LEAN_AND_MEAN=1)
target_link_libraries(HSLINK_ChordHelpersTest PRIVATE juce::juce_audio_basics juce::juce_audio_formats juce::juce_recommended_config_flags)

# Console test for WarpMarkers::warpedCropRange (which part of the warped render a cropped Apply-warp export
# keeps). Teeth: -DHSLINK_WARPCROP_SRC=<dir holding a mutated WarpMarkers.h>; that directory is searched
# before source/, so each mutant must make a check FAIL.
juce_add_console_app(HSLINK_WarpCropTest PRODUCT_NAME "HSLINK_WarpCropTest")
target_sources(HSLINK_WarpCropTest PRIVATE tests/WarpCropTest.cpp)
if(HSLINK_WARPCROP_SRC)
    target_include_directories(HSLINK_WarpCropTest BEFORE PRIVATE ${HSLINK_WARPCROP_SRC})
endif()
target_include_directories(HSLINK_WarpCropTest PRIVATE source)
target_compile_definitions(HSLINK_WarpCropTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 NOMINMAX=1 WIN32_LEAN_AND_MEAN=1)
target_link_libraries(HSLINK_WarpCropTest PRIVATE juce::juce_audio_basics juce::juce_recommended_config_flags)

# Console test for TempoMeasure (analyse / onsets / levelName) on synthetic click and kick tracks. Teeth:
# -DHSLINK_TEMPO_SRC=<dir holding a mutated TempoMeasure.cpp and TempoMeasure.h>; that directory supplies
# the source file and is searched before source/, so each mutant must make a check FAIL.
juce_add_console_app(HSLINK_TempoMeasureTest PRODUCT_NAME "HSLINK_TempoMeasureTest")
target_sources(HSLINK_TempoMeasureTest PRIVATE tests/TempoMeasureTest.cpp)
if(HSLINK_TEMPO_SRC)
    target_sources(HSLINK_TempoMeasureTest PRIVATE ${HSLINK_TEMPO_SRC}/TempoMeasure.cpp)
    target_include_directories(HSLINK_TempoMeasureTest BEFORE PRIVATE ${HSLINK_TEMPO_SRC})
else()
    target_sources(HSLINK_TempoMeasureTest PRIVATE source/TempoMeasure.cpp)
endif()
target_include_directories(HSLINK_TempoMeasureTest PRIVATE source)
target_compile_definitions(HSLINK_TempoMeasureTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 NOMINMAX=1 WIN32_LEAN_AND_MEAN=1)
target_link_libraries(HSLINK_TempoMeasureTest PRIVATE juce::juce_audio_basics juce::juce_recommended_config_flags)

# Console test for the melody export (M2) and the shared hits/melody origin (G1).
# HSLINK_MELODY_OLD_API=1 on this target builds against the pre-origin notes API (teeth).
juce_add_console_app(HSLINK_MidiMelodyTest PRODUCT_NAME "HSLINK_MidiMelodyTest")
target_sources(HSLINK_MidiMelodyTest PRIVATE tests/MidiMelodyTest.cpp)
target_include_directories(HSLINK_MidiMelodyTest PRIVATE source)
target_compile_definitions(HSLINK_MidiMelodyTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 NOMINMAX=1 WIN32_LEAN_AND_MEAN=1)
target_link_libraries(HSLINK_MidiMelodyTest PRIVATE juce::juce_audio_basics juce::juce_audio_formats juce::juce_recommended_config_flags)

# Console test for SPEC-4 slice 1, the prompt history store (no UI).
# HSLINK_TEETH=PH_NODEDUP builds addCaption without the duplicate move (must fail).
juce_add_console_app(HSLINK_PromptHistoryTest PRODUCT_NAME "HSLINK_PromptHistoryTest")
target_sources(HSLINK_PromptHistoryTest PRIVATE tests/PromptHistoryTest.cpp source/PromptHistory.cpp)
target_include_directories(HSLINK_PromptHistoryTest PRIVATE source)
target_compile_definitions(HSLINK_PromptHistoryTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 NOMINMAX=1 WIN32_LEAN_AND_MEAN=1)
if(HSLINK_TEETH)
    target_compile_definitions(HSLINK_PromptHistoryTest PRIVATE HSLINK_TEETH_${HSLINK_TEETH}=1)
endif()
target_link_libraries(HSLINK_PromptHistoryTest PRIVATE juce::juce_core juce::juce_recommended_config_flags)

# Console test for the WAV tempo tag injector (acid + smpl chunks).
juce_add_console_app(HSLINK_WavTagTest PRODUCT_NAME "HSLINK_WavTagTest")
target_sources(HSLINK_WavTagTest PRIVATE tests/WavTempoTagTest.cpp source/WavTempoTag.cpp)
target_include_directories(HSLINK_WavTagTest PRIVATE source)
target_compile_definitions(HSLINK_WavTagTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 NOMINMAX=1 WIN32_LEAN_AND_MEAN=1)
target_link_libraries(HSLINK_WavTagTest PRIVATE juce::juce_core juce::juce_recommended_config_flags)

# Console test for the CLAP state-load verdict (accept / reject, params unchanged on reject).
juce_add_console_app(HSLINK_ClapVerdictTest PRODUCT_NAME "HSLINK_ClapVerdictTest")
target_sources(HSLINK_ClapVerdictTest PRIVATE
    tests/ClapVerdictTest.cpp source/PluginProcessor.cpp source/PluginEditor.cpp source/CollectionStore.cpp source/PromptHistory.cpp
    source/ExclusiveFile.cpp source/DeletedFolder.cpp source/TempoMeasure.cpp source/TakeStretch.cpp
    source/TakeEdit.cpp source/TakePeaks.cpp source/TakeEditorPanel.cpp source/WavTempoTag.cpp)
target_include_directories(HSLINK_ClapVerdictTest PRIVATE source third_party)
target_compile_definitions(HSLINK_ClapVerdictTest PRIVATE
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    JucePlugin_Name="HOT-STEP LINK" JucePlugin_VersionString="${PROJECT_VERSION}" NOMINMAX=1 WIN32_LEAN_AND_MEAN=1)
target_link_libraries(HSLINK_ClapVerdictTest PRIVATE
    juce::juce_audio_utils juce::juce_audio_processors juce::juce_dsp
    juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# Console test for prepareToPlay at a new rate on a live processor (44.1 -> 96 -> 48 kHz).
juce_add_console_app(HSLINK_SampleRateChangeTest PRODUCT_NAME "HSLINK_SampleRateChangeTest")
target_sources(HSLINK_SampleRateChangeTest PRIVATE
    tests/SampleRateChangeTest.cpp source/PluginProcessor.cpp source/PluginEditor.cpp source/CollectionStore.cpp source/PromptHistory.cpp
    source/ExclusiveFile.cpp source/DeletedFolder.cpp source/TempoMeasure.cpp source/TakeStretch.cpp
    source/TakeEdit.cpp source/TakePeaks.cpp source/TakeEditorPanel.cpp source/WavTempoTag.cpp)
target_include_directories(HSLINK_SampleRateChangeTest PRIVATE source third_party)
target_compile_definitions(HSLINK_SampleRateChangeTest PRIVATE
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    JucePlugin_Name="HOT-STEP LINK" JucePlugin_VersionString="${PROJECT_VERSION}" NOMINMAX=1 WIN32_LEAN_AND_MEAN=1)
target_link_libraries(HSLINK_SampleRateChangeTest PRIVATE
    juce::juce_audio_utils juce::juce_audio_processors juce::juce_dsp
    juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# The take editor's export path end to end (requestTakeEdit, renderEditFile, tags, failures).
juce_add_console_app(HSLINK_EditorExportTest PRODUCT_NAME "HSLINK_EditorExportTest")
target_sources(HSLINK_EditorExportTest PRIVATE
    tests/EditorExportTest.cpp source/PluginProcessor.cpp source/PluginEditor.cpp source/CollectionStore.cpp source/PromptHistory.cpp
    source/ExclusiveFile.cpp source/DeletedFolder.cpp source/TempoMeasure.cpp source/TakeStretch.cpp
    source/TakeEdit.cpp source/TakePeaks.cpp source/TakeEditorPanel.cpp source/WavTempoTag.cpp)
target_include_directories(HSLINK_EditorExportTest PRIVATE source third_party)
target_compile_definitions(HSLINK_EditorExportTest PRIVATE
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 HSLINK_TEST_HOOKS=1
    JucePlugin_Name="HOT-STEP LINK" JucePlugin_VersionString="${PROJECT_VERSION}" NOMINMAX=1 WIN32_LEAN_AND_MEAN=1)
target_link_libraries(HSLINK_EditorExportTest PRIVATE
    juce::juce_audio_utils juce::juce_audio_processors juce::juce_dsp
    juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# SPEC-4 slice 2: prompt history in the editor (tag chips, record on send, 1400x900 snapshot).
juce_add_console_app(HSLINK_PromptUiTest PRODUCT_NAME "HSLINK_PromptUiTest")
target_sources(HSLINK_PromptUiTest PRIVATE
    tests/PromptUiTest.cpp source/PluginProcessor.cpp source/PluginEditor.cpp source/CollectionStore.cpp source/PromptHistory.cpp
    source/ExclusiveFile.cpp source/DeletedFolder.cpp source/TempoMeasure.cpp source/TakeStretch.cpp
    source/TakeEdit.cpp source/TakePeaks.cpp source/TakeEditorPanel.cpp source/WavTempoTag.cpp)
target_include_directories(HSLINK_PromptUiTest PRIVATE source third_party tests)
target_compile_definitions(HSLINK_PromptUiTest PRIVATE
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 HSLINK_TEST_HOOKS=1
    JucePlugin_Name="HOT-STEP LINK" JucePlugin_VersionString="${PROJECT_VERSION}" NOMINMAX=1 WIN32_LEAN_AND_MEAN=1)
target_link_libraries(HSLINK_PromptUiTest PRIVATE
    juce::juce_audio_utils juce::juce_audio_processors juce::juce_dsp
    juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# SPEC-7 slice 1: take editor A/B (untouched take vs edit) in EditorAudition.
# Env HSLINK_COMPARE_MUTANT=1|2|3 injects the teeth faults at run time.
juce_add_console_app(HSLINK_CompareOriginalTest PRODUCT_NAME "HSLINK_CompareOriginalTest")
target_sources(HSLINK_CompareOriginalTest PRIVATE
    tests/CompareOriginalTest.cpp source/PluginProcessor.cpp source/PluginEditor.cpp source/CollectionStore.cpp source/PromptHistory.cpp
    source/ExclusiveFile.cpp source/DeletedFolder.cpp source/TempoMeasure.cpp source/TakeStretch.cpp
    source/TakeEdit.cpp source/TakePeaks.cpp source/TakeEditorPanel.cpp source/WavTempoTag.cpp)
target_include_directories(HSLINK_CompareOriginalTest PRIVATE source third_party tests)
target_compile_definitions(HSLINK_CompareOriginalTest PRIVATE
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 HSLINK_TEST_HOOKS=1
    JucePlugin_Name="HOT-STEP LINK" JucePlugin_VersionString="${PROJECT_VERSION}" NOMINMAX=1 WIN32_LEAN_AND_MEAN=1)
target_link_libraries(HSLINK_CompareOriginalTest PRIVATE
    juce::juce_audio_utils juce::juce_audio_processors juce::juce_dsp
    juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# The take editor panel Apply flow with callback fakes (options sent, reports, no host tempo).
juce_add_console_app(HSLINK_TakeEditorFlowTest PRODUCT_NAME "HSLINK_TakeEditorFlowTest")
target_sources(HSLINK_TakeEditorFlowTest PRIVATE
    tests/TakeEditorFlowTest.cpp source/PluginProcessor.cpp source/PluginEditor.cpp source/CollectionStore.cpp source/PromptHistory.cpp
    source/ExclusiveFile.cpp source/DeletedFolder.cpp source/TempoMeasure.cpp source/TakeStretch.cpp
    source/TakeEdit.cpp source/TakePeaks.cpp source/TakeEditorPanel.cpp source/WavTempoTag.cpp)
target_include_directories(HSLINK_TakeEditorFlowTest PRIVATE source third_party)
target_compile_definitions(HSLINK_TakeEditorFlowTest PRIVATE
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 HSLINK_TEST_HOOKS=1
    JucePlugin_Name="HOT-STEP LINK" JucePlugin_VersionString="${PROJECT_VERSION}" NOMINMAX=1 WIN32_LEAN_AND_MEAN=1)
target_link_libraries(HSLINK_TakeEditorFlowTest PRIVATE
    juce::juce_audio_utils juce::juce_audio_processors juce::juce_dsp
    juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# Console test for host bypass while a job is still sending its source upload.
juce_add_console_app(HSLINK_BypassUploadTest PRODUCT_NAME "HSLINK_BypassUploadTest")
target_sources(HSLINK_BypassUploadTest PRIVATE
    tests/BypassUploadTest.cpp source/PluginProcessor.cpp source/PluginEditor.cpp source/CollectionStore.cpp source/PromptHistory.cpp
    source/ExclusiveFile.cpp source/DeletedFolder.cpp source/TempoMeasure.cpp source/TakeStretch.cpp
    source/TakeEdit.cpp source/TakePeaks.cpp source/TakeEditorPanel.cpp source/WavTempoTag.cpp)
target_include_directories(HSLINK_BypassUploadTest PRIVATE source third_party)
target_compile_definitions(HSLINK_BypassUploadTest PRIVATE
    HSLINK_STUB_DEFAULT_PATH="${HSLINK_STUB_DEFAULT}"
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0
    JucePlugin_Name="HOT-STEP LINK" JucePlugin_VersionString="${PROJECT_VERSION}" NOMINMAX=1 WIN32_LEAN_AND_MEAN=1)
target_link_libraries(HSLINK_BypassUploadTest PRIVATE
    juce::juce_audio_utils juce::juce_audio_processors juce::juce_dsp
    juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)

# Full host close span (editor delete to last plugin-owned thread exit) with an upload in flight.
juce_add_console_app(HSLINK_CloseSpanTest PRODUCT_NAME "HSLINK_CloseSpanTest")
target_sources(HSLINK_CloseSpanTest PRIVATE
    tests/CloseSpanTest.cpp source/PluginProcessor.cpp source/PluginEditor.cpp source/CollectionStore.cpp source/PromptHistory.cpp
    source/ExclusiveFile.cpp source/DeletedFolder.cpp source/TempoMeasure.cpp source/TakeStretch.cpp
    source/TakeEdit.cpp source/TakePeaks.cpp source/TakeEditorPanel.cpp source/WavTempoTag.cpp)
target_include_directories(HSLINK_CloseSpanTest PRIVATE source third_party)
target_compile_options(HSLINK_CloseSpanTest PRIVATE /Zi)
target_link_options(HSLINK_CloseSpanTest PRIVATE /DEBUG)
target_compile_definitions(HSLINK_CloseSpanTest PRIVATE
    HSLINK_STUB_DEFAULT_PATH="${HSLINK_STUB_DEFAULT}"
    JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 HSLINK_TEST_HOOKS=1
    JucePlugin_Name="HOT-STEP LINK" JucePlugin_VersionString="${PROJECT_VERSION}" NOMINMAX=1 WIN32_LEAN_AND_MEAN=1)
target_link_libraries(HSLINK_CloseSpanTest PRIVATE
    juce::juce_audio_utils juce::juce_audio_processors juce::juce_dsp
    juce::juce_recommended_config_flags juce::juce_recommended_warning_flags)
