#pragma once

#include <juce_audio_devices/juce_audio_devices.h>

#include "../Audio/CallbackWatchdog.h"
#include "../Audio/CycleGapDetector.h"
#include "../Audio/MultitrackRecorder.h"
#include "../Audio/RideThrough.h"
#include "../Network/CaptureIdentity.h"
#include "../Network/CaptureLink.h"

#include <atomic>
#include <functional>
#include <mutex>
#include <thread>

namespace zynforge { class EngineFixTests; }
namespace zynforge { class CapturePathTests; }
namespace zynforge { class CaptureHelperTests; }
namespace zynforge { class CaptureFix20261116Tests; }
namespace zynforge { class Fix20261124HelperTests; }
namespace zynforge { class Fix20261205EngineTests; }

namespace zynforge::capture
{
    // Phase 1c of the capture-process split: the engine of the headless
    // `zynforge-capture` daemon. Owns the audio device callback + the
    // MultitrackRecorder + a CaptureServer, and maps protocol Commands to
    // recorder actions. CAPTURE-ONLY by design: playback (virtual
    // soundcheck) stays in the GUI process -- the point of the daemon is
    // that a GUI death never stops a take, and playback dying with the GUI
    // is acceptable.
    //
    // Threading: commands are handled inline on the CaptureServer reader
    // thread (exactly one exists at a time), serialised against the status
    // ticker by `commandLock`. Hello and Ping are answered without it, so a
    // new window is never held by an old window's STOP. The audio callback touches only the
    // recorder's RT-safe path. The device manager is the exception: JUCE
    // runs its own device-change handling on the message thread (CaptureMain's
    // main loop), so every command that opens, changes or detaches the device
    // hands that work to the message thread and waits (runDeviceWork). A
    // restart CoreAudio asks for (kAudioDevicePropertyDeviceHasChanged) stops
    // the device from CoreAudio's own notification thread, though, inside
    // JUCE's device locks; JUCE starts it again 100 ms later on the message
    // thread. So audioDeviceStopped only holds the take open (ride-through,
    // HELP-01), and a take that is not taken back ends on the status thread
    // (serviceRideThrough), never inside JUCE's callback. Test
    // mode skips the device; tests feed blocks via processTestBlock,
    // mirroring the GUI suite's CallbackFixture.
    class CaptureDaemon final : public juce::AudioIODeviceCallback
    {
    public:
        CaptureDaemon() = default;
        ~CaptureDaemon() override;

        // Test seam: skip AudioDeviceManager entirely. Call before start().
        void setTestModeNoDevice (bool noDevice) { testMode = noDevice; }

        // Bring up the server (and, outside test mode, the audio device).
        // numInputs requests that many device input channels; the recorder's
        // track count follows SetTrackCount commands (default = numInputs).
        bool start (int port, int numInputs = 32);
        void stop();
        bool isRunning() const noexcept   { return running.load(); }
        int  getPort() const noexcept     { return server.getPort(); }
        bool isRecording() const noexcept { return recorder.isRecording(); }
        // The take still needs this process: rolling, closing its files, or a
        // STOP whose reply has not gone out yet. CaptureMain waits on this
        // before it tears the server down, or STOP's reply is lost and the
        // window takes a clean STOP for a dead helper.
        bool holdsTake() const noexcept
        {
            return recorder.isRecording() || recorder.isFinalizing() || stopsInFlight.load() > 0;
        }

        MultitrackRecorder& getRecorder() noexcept { return recorder; }
        // What this helper names itself in the hello (HelperBuild.h). Empty
        // until start(), which takes it from the executable if nobody set it.
        void setBuildId (const juce::String& id) { buildId = id; }

        // Fired (on the command/reader thread) when a Quit command is
        // accepted -- only ever while idle; a rolling take refuses Quit.
        // CaptureMain wires this to its exit flag. Don't call stop() from
        // inside it (reader-thread self-join); set a flag and return.
        std::function<void()> onQuitRequest;

        // Test seams (mirror AudioEngine::prepareForTests + the fixture's
        // input feed): prepare the recorder without a device, then push
        // synthetic input blocks as if the callback fired.
        void prepareForTests (double sampleRate, int blockSize, int numInputs);
        void dropLinkForTests() { server.dropClient(); }
        void setDeviceNameForTests (const juce::String& name) { noteDevice (name); }
        // Opens devices of this type instead of the system's: the real device
        // paths run with nothing reaching CoreAudio. Call before start().
        void useDeviceTypeForTests (std::unique_ptr<juce::AudioIODeviceType> type);
        std::atomic<int> configuresForTests { 0 };
        std::atomic<int> filesKeptForTests { 0 };   // status-loop passes that kept the /tmp files
        juce::String identityRefreshNoteForTests() const { return server.identityRefreshNoteForTests(); }
        std::function<void()> beforeStartForTests;
        std::function<void()> beforeStopReplyForTests;
        // Runs on STOP's thread while the take's files are being closed.
        std::function<void()> duringStopFinalizationForTests;
        // Runs after STOP's own status has gone out and before its reply.
        std::function<void()> betweenStopStatusAndReplyForTests;
        // Runs on the status thread between building a status and sending it.
        std::function<void (const EngineStatus&)> afterStatusBuiltForTests;
        void processTestBlock (const float* const* inputs, int numChannels, int numSamples);

        // juce::AudioIODeviceCallback
        void audioDeviceIOCallbackWithContext (const float* const* inputChannelData,
                                               int numInputChannels,
                                               float* const* outputChannelData,
                                               int numOutputChannels,
                                               int numSamples,
                                               const juce::AudioIODeviceCallbackContext&) override;
        void audioDeviceAboutToStart (juce::AudioIODevice*) override;
        void audioDeviceStopped() override;
        void audioDeviceError (const juce::String&) override;

    private:
        friend class ReviewCaptureStartupTests;
        friend class zynforge::EngineFixTests;
        friend class zynforge::CapturePathTests;
        friend class zynforge::CaptureHelperTests;
        friend class zynforge::CaptureFix20261116Tests;
        friend class zynforge::Fix20261124HelperTests;
        friend class zynforge::Fix20261205EngineTests;
        std::function<void()> registerCallbackForTests;
        void handleCommand (const Command&);
        bool runDeviceWork (const std::function<void()>& work);
        juce::String reopenDevice (const juce::XmlElement& state, double wantedRate, int trackCount,
                                   const std::function<void()>& applyTracks);
        void statusLoop();
        // ── A take outlives a restart of its device (HELP-01) ──────────
        // As in the window (AudioEngine, ADR 2026-11-11, RideThrough.h): a
        // device that stops under a take whose input is still listed holds
        // the take open (capture paused) for ridethrough::kGraceMs. The same
        // device back at the take's rate, inputs and buffer carries it on,
        // the time away written as silence and counted as missed. Anything
        // else that starts meanwhile runs silent, and is prepared for once
        // the take is over. Not back in time: the take ends as a device loss,
        // on the status thread. Runs from the status loop at 10 Hz; tests
        // pass their own clock.
        void serviceRideThrough (juce::uint32 nowMs);
        bool holdTakeForDevice();          // audioDeviceStopped, any thread
        void endRideThrough();             // the take is over: the callback captures again
        juce::String rideNotice();
        EngineStatus buildStatus();
        bool watchCallback();
        void releaseFinishedTake();
        void noteDevice (const juce::String& name);
        juce::String heldDevice() const;
        void settleDeviceRestart (std::unique_lock<std::mutex>& commandGuard);

        juce::AudioDeviceManager deviceManager;
        MultitrackRecorder       recorder;
        CaptureServer            server;

        std::mutex        commandLock;     // command handling vs status build
        // A status is built under commandLock and sent after it is released,
        // so a STOP can run, and send its reply, in between. Every command but
        // Hello and Ping bumps this under commandLock; status and reply sends
        // take sendOrder, and a status built before the last command is dropped.
        // Otherwise a "still recording" status lands after STOP's reply and
        // the window takes the finished take for a rolling one.
        std::atomic<juce::uint64> commandGeneration { 0 };
        std::mutex        sendOrder;
        std::thread       statusThread;
        std::atomic<bool> running   { false };
        std::atomic<bool> testMode  { false };
        std::atomic<double> currentSampleRate { 0.0 };
        std::atomic<int>    currentBlockSize  { 0 };
        // Audio thread only; a device start or stop raises cycleGapsStale
        // (AudioEngine has the same pair, see CycleGapDetector.h).
        zynforge::CycleGapDetector cycleGaps;
        std::atomic<bool>   cycleGapsStale { true };
        std::atomic<float>  audioLoadPct { 0.0f };
        std::atomic<bool>   deviceAvailable { false };
        std::atomic<bool>   captureDeviceLost { false };
        std::atomic<juce::uint32> callbackCount { 0 };
        std::atomic<bool>   deviceErrorSeen { false };
        CallbackWatchdog    callbackWatchdog;              // under commandLock
        double              lastDiskHealthUpdateMs { 0.0 }; // under commandLock
        identity::TakeClaim takeClaim;                      // under commandLock
        // START refuses when the claim can't be held after these tries.
        static constexpr int kTakeClaimTries   = 4;
        static constexpr int kTakeClaimRetryMs = 50;
        mutable std::mutex  deviceNameLock;   // JUCE owns the setup; the status thread may not read it
        juce::String        deviceName;       // set while a device runs
        juce::String        appliedDeviceState; // message thread: the setup the last configure opened
        std::atomic<int>    stopsInFlight { 0 };
        // The device (re)started while a take's files were closing, so the
        // recorder could not be prepared for it (MultitrackRecorder::prepare
        // returns while finalizing). Set on the message thread; STOP and START
        // prepare for the running device once the files are final.
        std::atomic<bool>   deviceRestartPending { false };
        juce::String        buildId;

        // HELP-01. The device the take started on, and the wait for it. Under
        // rideLock, which is taken alone or inside commandLock, never around
        // anything slow.
        struct TakeDevice
        {
            juce::String input;
            double rate { 0.0 };
            int block { 0 }, inputs { 0 };
        };
        struct RideThrough
        {
            bool active { false };
            bool closing { false };   // ending as a device loss: nothing starting now carries it on
            juce::uint32 startedMs { 0 };
            juce::uint64 id { 0 };
        };
        std::mutex                rideLock;
        TakeDevice                takeDevice;
        RideThrough               ride;
        juce::uint64              rideSequence { 0 };
        std::atomic<int>          deviceInputs { 0 };                 // active inputs of the device that runs
        std::atomic<bool>         deviceRideThrough { false };        // the callback captures nothing
        std::atomic<bool>         resumeGapPending { false };         // the next block writes the gap first
        std::atomic<bool>         watchdogExcusePending { false };    // the wait was no stall
        std::atomic<juce::int64>  lastCaptureTicks { 0 };             // audio thread
        std::atomic<int>          lastCaptureBlock { 0 };
        std::atomic<juce::int64>  rideGapFrames { 0 };                // silence written this take
        std::atomic<int>          rideOutcome { 0 };                  // ridethrough::Outcome

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CaptureDaemon)
    };
}
