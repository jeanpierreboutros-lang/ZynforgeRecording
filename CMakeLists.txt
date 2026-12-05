cmake_minimum_required(VERSION 3.22)

# Toolchain-affecting macOS settings must precede project()/enable_language().
# Otherwise a clean build performs compiler detection for the host OS and may
# silently emit a binary that cannot run on the documented minimum release.
if(APPLE AND NOT CMAKE_OSX_ARCHITECTURES)
    set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "Universal binary" FORCE)
endif()

if(APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
    # Xcode 27 removed macOS 11 from its supported deployment-target range and
    # refuses to configure/analyse an Xcode project below 12.0.
    set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "" FORCE)
endif()

project(ZynforgeRecording VERSION 0.2.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

include(FetchContent)
FetchContent_Declare(
    JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    # Immutable commit for JUCE 8.0.17-security. A mutable release tag lets an
    # upstream retag silently replace code in a clean build.
    GIT_TAG        dabd5ad13cd869cba41046947fffc8e5ce5cd662
    # A full clone, never GIT_SHALLOW: a shallow clone fetches only branch
    # tips, so a commit pin checks out only while that commit IS a tip, and a
    # clean configure fails as soon as its branch moves on (the 8.0.4 pin of
    # every earlier revision already does). A full clone reaches any commit on
    # a branch or a tag.
)
FetchContent_MakeAvailable(JUCE)

# JUCE 8.0.4 through 8.0.17-security bundle a libFLAC revision that performs
# pointer arithmetic on nullptr when escape coding is disabled. It normally
# happens to work, but is undefined behaviour and is caught by UBSan during
# every FLAC write. Apply the exact guard used by current upstream libFLAC until
# a JUCE release carries it, and fail configuration if the pinned dependency no
# longer matches either the vulnerable or corrected form.
set(ZYNFORGE_JUCE_FLAC_ENCODER
    "${juce_SOURCE_DIR}/modules/juce_audio_formats/codecs/flac/libFLAC/stream_encoder.c")
file(READ "${ZYNFORGE_JUCE_FLAC_ENCODER}" ZYNFORGE_JUCE_FLAC_SOURCE)
set(ZYNFORGE_FLAC_UB_OLD "raw_bits_per_partition+sum,")
set(ZYNFORGE_FLAC_UB_FIXED "do_escape_coding ? raw_bits_per_partition+sum : NULL,")
string(FIND "${ZYNFORGE_JUCE_FLAC_SOURCE}" "${ZYNFORGE_FLAC_UB_FIXED}"
       ZYNFORGE_FLAC_FIXED_AT)
if(ZYNFORGE_FLAC_FIXED_AT EQUAL -1)
    string(FIND "${ZYNFORGE_JUCE_FLAC_SOURCE}" "${ZYNFORGE_FLAC_UB_OLD}"
           ZYNFORGE_FLAC_OLD_AT)
    if(ZYNFORGE_FLAC_OLD_AT EQUAL -1)
        message(FATAL_ERROR "Pinned JUCE libFLAC no longer matches the audited encoder patch")
    endif()
    string(REPLACE "${ZYNFORGE_FLAC_UB_OLD}" "${ZYNFORGE_FLAC_UB_FIXED}"
           ZYNFORGE_JUCE_FLAC_SOURCE "${ZYNFORGE_JUCE_FLAC_SOURCE}")
    file(WRITE "${ZYNFORGE_JUCE_FLAC_ENCODER}" "${ZYNFORGE_JUCE_FLAC_SOURCE}")
    message(STATUS "Applied upstream libFLAC null-pointer arithmetic guard")
endif()

juce_add_gui_app(ZynforgeRecording
    PRODUCT_NAME                  "Zynforge Recording"
    COMPANY_NAME                  "ZynForge"
    BUNDLE_ID                     "com.zynforge.recording"
    ICON_BIG                      "${CMAKE_CURRENT_SOURCE_DIR}/Source/Theme/AppIcon.png"
    # Register .zfproj as our session document so Finder shows the ZynForge
    # icon (JUCE points the document type's CFBundleTypeIconFile at the app
    # Icon) and double-clicking one opens the app, instead of a blank page.
    DOCUMENT_EXTENSIONS           "zfproj"
    VERSION                       ${PROJECT_VERSION}
    HARDENED_RUNTIME_ENABLED      TRUE
    HARDENED_RUNTIME_OPTIONS      "com.apple.security.device.audio-input"
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT    "Zynforge Recording needs audio input access to record."
    # macOS 15+ blocks local-network traffic for an app without this text: the
    # console link, desk macros and twin link all depend on it.
    PLIST_TO_MERGE                "<plist><dict><key>NSLocalNetworkUsageDescription</key><string>Zynforge Recording talks to your mixing console and to a second recorder on the local network.</string></dict></plist>"
)

juce_generate_juce_header(ZynforgeRecording)

# Bundled font for tabular numerals. UI text uses JUCE's native sans face;
# the former "Inter" files were GitHub HTML error pages, not fonts.
# Both ship with the binary so the brand identity is locked across macOS
# versions and per-user font settings. License: SIL Open Font License.
juce_add_binary_data(ZynforgeFonts SOURCES
    Source/Theme/Fonts/JetBrainsMono-Regular.ttf
    Source/Theme/Fonts/JetBrainsMono-Bold.ttf
)

# ── ZynforgeCore: the recorder's code, compiled ONCE ───────────────────────
# Everything except Main.cpp and the tests. The shipping app and the test
# runner both link it; neither recompiles it. The JUCE modules are linked
# PRIVATE so their sources compile into this library only, and the resulting
# include paths / module definitions are re-exported to consumers so they
# compile against the identical JUCE configuration.
add_library(ZynforgeCore STATIC
    Source/UI/MainComponent.cpp
    Source/UI/MainComponentInit.cpp
    Source/UI/MainComponentTimer.cpp
    Source/UI/MainComponentKeys.cpp
    Source/UI/MainComponentLayout.cpp
    Source/UI/MainComponentCues.cpp
    Source/UI/MainComponentEdit.cpp
    Source/UI/MainComponentSessionIO.cpp
    Source/UI/MainComponentMenu.cpp
    Source/UI/MainComponentHelp.cpp
    Source/UI/MainComponentTools.cpp
    Source/UI/MainComponentStrips.cpp
    Source/UI/MainComponentTwin.cpp
    Source/UI/SessionSettingsDialog.cpp
    Source/Network/CaptureLink.cpp
    Source/Capture/CaptureDaemon.cpp
    Source/Capture/CaptureSupervisor.cpp
    Source/Network/ConsoleLink.cpp
    Source/Network/DeskMacro.cpp
    Source/UI/ChannelStrip.cpp
    Source/UI/LedMeter.cpp
    Source/UI/StripColourPicker.cpp
    Source/UI/ExportDialog.cpp
    Source/UI/ExportSongsDialog.cpp
    Source/UI/PatchPage.cpp
    Source/UI/EditPage.cpp
    Source/UI/AudioDeviceDialog.cpp
    Source/UI/MasterStrip.cpp
    Source/UI/AddTracksDialog.cpp
    Source/UI/NewSessionDialog.cpp
    Source/UI/WelcomeDialog.cpp
    Source/UI/PerfDashboard.cpp
    Source/UI/SessionInfoDialog.cpp
    Source/UI/SetlistBar.cpp
    Source/Network/RemoteControl.cpp
    Source/Network/TwinLink.cpp
    Source/UI/Meterbridge.cpp
    Source/UI/TransportBar.cpp
    Source/UI/BigClockPanel.cpp
    Source/Audio/AudioEngine.cpp
    Source/Audio/AudioEngineClips.cpp
    Source/Audio/AudioImport.cpp
    Source/Audio/ClockSource.cpp
    Source/Audio/MultitrackRecorder.cpp
    Source/Audio/SessionPlayer.cpp
    Source/Audio/Markers.cpp
    Source/Audio/StripColours.cpp
    Source/Audio/StripGains.cpp
    Source/Audio/StripNames.cpp
    Source/Audio/StripRouting.cpp
    Source/Audio/SongExport.cpp
    Source/Audio/TrackExporter.cpp
    Source/Audio/OscRemote.cpp
    Source/Audio/MidiControlSurface.cpp
    Source/Theme/ZynForgeLookAndFeel.cpp
)

target_include_directories(ZynforgeCore PUBLIC Source)

target_compile_definitions(ZynforgeCore PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    JUCE_REPORT_APP_USAGE=0
)

target_link_libraries(ZynforgeCore
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_devices
        juce::juce_audio_formats
        juce::juce_gui_extra
        juce::juce_dsp
        juce::juce_osc
        juce::juce_cryptography
    PUBLIC
        ZynforgeFonts
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags
)

target_include_directories(ZynforgeCore INTERFACE
    $<TARGET_PROPERTY:ZynforgeCore,INCLUDE_DIRECTORIES>)
target_compile_definitions(ZynforgeCore INTERFACE
    $<TARGET_PROPERTY:ZynforgeCore,COMPILE_DEFINITIONS>)

# ── The shipping recorder: Main.cpp + ZynforgeCore, no test code ──────────
target_sources(ZynforgeRecording PRIVATE
    Source/Main.cpp
)

target_compile_definitions(ZynforgeRecording PRIVATE
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:ZynforgeRecording,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:ZynforgeRecording,JUCE_VERSION>"
)

target_link_libraries(ZynforgeRecording PRIVATE ZynforgeCore)

# ── ZynforgeRecordingTests: the unit-test runner app ───────────────────────
# Same core library, plus Source/Tests. A GUI app because the suites build
# real components and pump the message loop. Run:
#   "ZynforgeRecordingTests_artefacts/<cfg>/Zynforge Recording Tests.app/
#    Contents/MacOS/Zynforge Recording Tests" [--test-filter=...]
juce_add_gui_app(ZynforgeRecordingTests
    PRODUCT_NAME                  "Zynforge Recording Tests"
    COMPANY_NAME                  "ZynForge"
    BUNDLE_ID                     "com.zynforge.recording.tests"
    VERSION                       ${PROJECT_VERSION}
)

target_sources(ZynforgeRecordingTests PRIVATE
    Source/Tests/TestMain.cpp
    Source/Tests/AsyncStopAuditTests.cpp
    Source/Tests/AudioCallbackTests.cpp
    Source/Tests/AudioImportTests.cpp
    Source/Tests/AuditFixTests.cpp
    Source/Tests/AuditSecurityTests.cpp
    Source/Tests/CaptureDaemonTests.cpp
    Source/Tests/CaptureEngineRepairTests.cpp
    Source/Tests/CaptureFix20261116Tests.cpp
    Source/Tests/CaptureFixTests.cpp
    Source/Tests/CaptureHelperTests.cpp
    Source/Tests/CaptureLinkTests.cpp
    Source/Tests/CaptureMetaTests.cpp
    Source/Tests/CapturePathTests.cpp
    Source/Tests/CaptureProtocolTests.cpp
    Source/Tests/CaptureSupervisorTests.cpp
    Source/Tests/ChannelAlarmTests.cpp
    Source/Tests/ChannelCsvTests.cpp
    Source/Tests/ChannelStripAccessibilityTests.cpp
    Source/Tests/DisplayTextTests.cpp
    Source/Tests/ConcurrencyAuditTests.cpp
    Source/Tests/ConsoleLinkTests.cpp
    Source/Tests/ConsoleTransportTests.cpp
    Source/Tests/ConsoleVscTests.cpp
    Source/Tests/CrashScanTests.cpp
    Source/Tests/DialogAuditTests.cpp
    Source/Tests/EditIntegrityTests.cpp
    Source/Tests/EditPageAccessibilityTests.cpp
    Source/Tests/EditRowFixTests.cpp
    Source/Tests/EditRulerScrollTests.cpp
    Source/Tests/EditToolsBarAccessibilityTests.cpp
    Source/Tests/EditTrackRowTests.cpp
    Source/Tests/EditViewFixTests.cpp
    Source/Tests/EditingFixTests.cpp
    Source/Tests/EngineFixTests.cpp
    Source/Tests/EngineFix20261116Tests.cpp
    Source/Tests/Fix20261122EditTests.cpp
    Source/Tests/Fix20261124EditTests.cpp
    Source/Tests/Fix20261205EditTests.cpp
    Source/Tests/Fix20261122ExportTests.cpp
    Source/Tests/Fix20261122NetworkTests.cpp
    Source/Tests/Fix20261122RecorderTests.cpp
    Source/Tests/Fix20261122StripTests.cpp
    Source/Tests/Fix20261124SessionTests.cpp
    Source/Tests/Fix20261205SessionTests.cpp
    Source/Tests/Fix20261124NetTests.cpp
    Source/Tests/Fix20261124MixerTests.cpp
    Source/Tests/Fix20261205MixerTests.cpp
    Source/Tests/Fix20261124HelperTests.cpp
    Source/Tests/Fix20261205NetTests.cpp
    Source/Tests/Fix20261205EngineTests.cpp
    Source/Tests/EngineDeviceTests.cpp
    Source/Tests/EngineMixSafetyTests.cpp
    Source/Tests/EngineReviewRepairTests.cpp
    Source/Tests/EngineStateTests.cpp
    Source/Tests/EngineStatusTests.cpp
    Source/Tests/FastHashTests.cpp
    Source/Tests/LivePeakHistoryTests.cpp
    Source/Tests/LiveWaveContinueTests.cpp
    Source/Tests/LiveWaveTests.cpp
    Source/Tests/MainTransportRegressionTests.cpp
    Source/Tests/MarkerTests.cpp
    Source/Tests/MasterStripAccessibilityTests.cpp
    Source/Tests/McuProtocolTests.cpp
    Source/Tests/MenuDispatchTests.cpp
    Source/Tests/MultiPartPlaybackTests.cpp
    Source/Tests/NetFix20261116Tests.cpp
    Source/Tests/NetworkAuditTests.cpp
    Source/Tests/NetworkFixTests.cpp
    Source/Tests/NetworkStateTests.cpp
    Source/Tests/OctoberRegressionTests.cpp
    Source/Tests/OscRemoteTests.cpp
    Source/Tests/PlaceholderViewTests.cpp
    Source/Tests/PlayFix20261116Tests.cpp
    Source/Tests/Fix20261124PlayTests.cpp
    Source/Tests/Fix20261205PlayTests.cpp
    Source/Tests/PlaylistBoundaryTests.cpp
    Source/Tests/PreflightTests.cpp
    Source/Tests/PunchRecordTests.cpp
    Source/Tests/PunchSessionGuardTests.cpp
    Source/Tests/MainWindowGuardTests.cpp
    Source/Tests/MainWindowFixTests.cpp
    Source/Tests/MainWindowFix20261116Tests.cpp
    Source/Tests/Fix20261124MainTests.cpp
    Source/Tests/Fix20261205MainTests.cpp
    Source/Tests/MixerFixTests.cpp
    Source/Tests/MixerFix20261116Tests.cpp
    Source/Tests/PunchSpliceTests.cpp
    Source/Tests/QcAnalyzerTests.cpp
    Source/Tests/RecorderPlayerTests.cpp
    Source/Tests/RecordingIntegrityTests.cpp
    Source/Tests/ReviewCaptureRepairTests.cpp
    Source/Tests/ReviewFloatFinalizeTests.cpp
    Source/Tests/ReviewNetworkRepairTests.cpp
    Source/Tests/ReviewPersistenceRepairTests.cpp
    Source/Tests/ReviewUiFormatRepairTests.cpp
    Source/Tests/SeptemberRegressionTests.cpp
    Source/Tests/SessionBackupTests.cpp
    Source/Tests/SessionFixTests.cpp
    Source/Tests/SessionFix20261116Tests.cpp
    Source/Tests/SessionJobsTests.cpp
    Source/Tests/SessionRecoverySortTests.cpp
    Source/Tests/SessionSafetyTests.cpp
    Source/Tests/SetlistBarAccessibilityTests.cpp
    Source/Tests/SettingsBatchAuditTests.cpp
    Source/Tests/ShowHandoffTests.cpp
    Source/Tests/SongDetectorTests.cpp
    Source/Tests/StereoConvertTests.cpp
    Source/Tests/StereoExportTests.cpp
    Source/Tests/StripLifetimeTests.cpp
    Source/Tests/TimecodeTests.cpp
    Source/Tests/TimelineEditTests.cpp
    Source/Tests/SessionInterchangeTests.cpp
    Source/Tests/SongExportTests.cpp
    Source/Tests/TimelineExportTests.cpp
    Source/Tests/TakeSafetyTests.cpp
    Source/Tests/TakeNameTests.cpp
    Source/Tests/DesignRenderHarness.cpp
    Source/Tests/Design20261117StripTests.cpp
    Source/Tests/Design20261117AlarmsTests.cpp
    Source/Tests/Design20261117PanelsTests.cpp
    Source/Tests/TakeNamesFix20261116Tests.cpp
    Source/Tests/TrackReorderTests.cpp
    Source/Tests/TwinLinkTests.cpp
    Source/Tests/TwinLinkHostTests.cpp
    Source/Tests/MixKernelTests.cpp
    Source/Tests/TransportBarAccessibilityTests.cpp
    Source/Tests/UiFixTests.cpp
    Source/Tests/Fix20261124CaptureTests.cpp
    Source/Tests/Fix20261205CapTests.cpp
)

target_compile_definitions(ZynforgeRecordingTests PRIVATE
    JUCE_APPLICATION_NAME_STRING="$<TARGET_PROPERTY:ZynforgeRecordingTests,JUCE_PRODUCT_NAME>"
    JUCE_APPLICATION_VERSION_STRING="$<TARGET_PROPERTY:ZynforgeRecordingTests,JUCE_VERSION>"
)

target_link_libraries(ZynforgeRecordingTests PRIVATE ZynforgeCore)

# ── zynforge-capture: headless capture daemon (capture-split Phase 1c) ──────
# Owns the audio device + MultitrackRecorder out-of-process; the GUI talks to
# it over the local-socket CaptureProtocol. Console app -- no UI, no fonts.
juce_add_console_app(ZynforgeCapture
    PRODUCT_NAME                  "zynforge-capture"
    COMPANY_NAME                  "ZynForge"
    MICROPHONE_PERMISSION_ENABLED TRUE
    MICROPHONE_PERMISSION_TEXT    "zynforge-capture records audio input."
)

target_sources(ZynforgeCapture PRIVATE
    Source/Capture/CaptureMain.cpp
    Source/Capture/CaptureDaemon.cpp
    Source/Audio/ClockSource.cpp
    Source/Audio/MultitrackRecorder.cpp
    Source/Network/CaptureLink.cpp
)

target_compile_definitions(ZynforgeCapture PRIVATE
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_APPLICATION_NAME_STRING="zynforge-capture"
    JUCE_APPLICATION_VERSION_STRING="${PROJECT_VERSION}"
)

target_link_libraries(ZynforgeCapture PRIVATE
    juce::juce_audio_devices
    juce::juce_audio_formats
    juce::juce_cryptography
    juce::juce_recommended_config_flags
    juce::juce_recommended_lto_flags
    juce::juce_recommended_warning_flags
)

# The capture supervisor's installed-layout contract is
#   Zynforge Recording.app/Contents/MacOS/ZynforgeCapture
# A normal `cmake --build` previously produced the helper only in a separate
# artefacts directory, so copying/distributing the apparently complete .app
# made daemon mode fail with "binary not found". Make the GUI target depend on
# the helper and embed it in every built app bundle.
# The test runner embeds the helper the same way, so the daemon suites
# exercise the shipping discovery path (Contents/MacOS/ZynforgeCapture).
if(APPLE)
    # The seal is the one tools/notarize.sh ships, hardened runtime with the
    # audio-input entitlement, so every local build runs the configuration a
    # release does. A plain seal here left a build hardened or not depending
    # on whether Xcode re-signed after this step, and each flip changed the
    # app's identity and brought the microphone prompt back. The test runner
    # is not hardened; its helper is sealed like the shipping one.
    set(ZYNFORGE_HELPER_SEAL --options runtime
        --entitlements "${CMAKE_CURRENT_SOURCE_DIR}/tools/entitlements/ZynforgeCapture.entitlements")
    foreach(app ZynforgeRecording ZynforgeRecordingTests)
        if(app STREQUAL "ZynforgeRecording")
            set(app_seal --options runtime
                --entitlements "${CMAKE_CURRENT_SOURCE_DIR}/tools/entitlements/ZynforgeRecording.entitlements")
        else()
            set(app_seal)
        endif()
        add_dependencies(${app} ZynforgeCapture)
        add_custom_command(TARGET ${app} POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different
                    "$<TARGET_FILE:ZynforgeCapture>"
                    "$<TARGET_BUNDLE_DIR:${app}>/Contents/MacOS/ZynforgeCapture"
            # Unix Makefiles leave GUI bundles with only the linker's executable
            # signature: resources are unsealed, and copying the helper afterwards
            # also invalidates any earlier bundle signature. Give local/CI builds a
            # complete ad-hoc seal after embedding. Xcode or a release pipeline can
            # replace this with the configured Developer ID signature afterwards.
            COMMAND /usr/bin/codesign --force --sign - ${ZYNFORGE_HELPER_SEAL}
                    "$<TARGET_BUNDLE_DIR:${app}>/Contents/MacOS/ZynforgeCapture"
            COMMAND /usr/bin/codesign --force --sign - ${app_seal}
                    "$<TARGET_BUNDLE_DIR:${app}>"
            COMMENT "Embedding ZynforgeCapture and sealing the ${app} bundle"
            VERBATIM)
    endforeach()
endif()
