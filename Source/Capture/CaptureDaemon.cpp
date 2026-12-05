#include "CaptureDaemon.h"
#include "DeviceState.h"
#include "HelperBuild.h"
#include "../Audio/DisplayText.h"
#include "../Audio/TakeNames.h"

#include <chrono>
#include <condition_variable>

namespace zynforge::capture
{
    CaptureDaemon::~CaptureDaemon() { stop(); }

    bool CaptureDaemon::start (int port, int numInputs)
    {
        stop();

        // Publish stable logical storage before registration can deliver the
        // first callback. The device may expose fewer physical inputs.
        recorder.setTrackCount (numInputs);

        // The port first: a device can take seconds to open, and a window that
        // hears nothing takes that for a helper that will never answer. The
        // handshake is the server's own; commands and status wait on this lock.
        std::unique_lock<std::mutex> opening (commandLock);
        server.onCommand = [this] (const Command& c) { handleCommand (c); };
        // Named once, from the executable as it is now: an update that
        // replaces the file later must not change what this helper says it is.
        if (buildId.isEmpty()) buildId = helperbuild::idOf (helperbuild::ownHelper());
        server.buildId = buildId;
        if (! server.listen (port))
        {
            juce::Logger::writeToLog ("[capture] listen failed on port " + juce::String (port));
            return false;
        }
        running.store (true);
        statusThread = std::thread ([this] { statusLoop(); });

        if (! testMode.load())
        {
            // Inputs only -- the daemon never plays back. The Mac's default
            // input is only a starting point: the window's ConfigureCapture
            // names the show's interface. A default that won't open (hogged by
            // another app, a Bluetooth mic gone, an aggregate missing a member)
            // is no device yet, not a helper that can't start; RECORD refuses
            // until a device is running ("capture audio device is stopped").
            const auto err = deviceManager.initialiseWithDefaultDevices (numInputs, 0);
            if (err.isNotEmpty())
                juce::Logger::writeToLog ("[capture] no default input yet: " + err);
            deviceManager.addAudioCallback (this);
        }
        else if (registerCallbackForTests)
            registerCallbackForTests();
        return true;
    }

    void CaptureDaemon::stop()
    {
        if (! running.exchange (false))
            return;
        // The take outlives everything else in the teardown order: stop the
        // recorder FIRST so files close + the manifest is written, then take
        // down comms + device.
        if (recorder.isRecording()) recorder.stopRecording();
        // Closing the client interrupts a status write stuck on a peer that
        // stopped reading; join only after that write can return.
        server.stop();
        if (statusThread.joinable()) statusThread.join();
        takeClaim.release();
        if (! testMode.load())
        {
            deviceManager.removeAudioCallback (this);
            deviceManager.closeAudioDevice();
        }
    }

    // JUCE's device manager belongs to the message thread: CoreAudio's device
    // list and rate changes reach it there, from CaptureMain's run loop. A
    // command arrives on the reader thread, so its device work is handed over
    // and waited for. Abandoned only when the helper is stopping, which is the
    // message thread's own work, so the two never overlap.
    bool CaptureDaemon::runDeviceWork (const std::function<void()>& work)
    {
        auto* messages = juce::MessageManager::getInstanceWithoutCreating();
        if (messages == nullptr) return false;
        if (messages->isThisTheMessageThread()) { work(); return true; }

        struct Job
        {
            std::mutex lock;
            std::condition_variable done;
            bool finished { false }, abandoned { false };
        };
        auto job = std::make_shared<Job>();
        if (! juce::MessageManager::callAsync ([job, &work]
            {
                const std::lock_guard<std::mutex> g (job->lock);
                if (job->abandoned) return;
                work();
                job->finished = true;
                job->done.notify_all();
            }))
            return false;

        std::unique_lock<std::mutex> g (job->lock);
        while (! job->finished)
        {
            if (! running.load())
            {
                job->abandoned = true;
                return false;
            }
            job->done.wait_for (g, std::chrono::milliseconds (50));
        }
        return true;
    }

    // Message thread. Opening a device restarts it, and a restart starts the
    // pre-roll history over, so a configure that changes only names, arms,
    // routes or copies leaves the running device alone.
    juce::String CaptureDaemon::reopenDevice (const juce::XmlElement& state, double wantedRate, int trackCount,
                                              const std::function<void()>& applyTracks)
    {
        // A reopened device stops the recorder. The command refused this
        // already; the device work must not depend on that.
        if (recorder.isRecording()) return "stop recording before configuration";
        const auto wanted = state.toString();
        const bool sameDevice = deviceAvailable.load() && deviceManager.getCurrentAudioDevice() != nullptr
                             && wanted == appliedDeviceState
                             && deviceManager.getAudioDeviceSetup().inputDeviceName
                                    == state.getStringAttribute ("audioInputDeviceName");
        const bool resize = trackCount != recorder.getNumTracks();
        if (sameDevice && ! resize)
        {
            applyTracks();
            return {};
        }

        // removeAudioCallback waits out any callback in flight, so the resize
        // below has the recorder's track vectors to itself.
        deviceManager.removeAudioCallback (this);
        if (! sameDevice)
        {
            appliedDeviceState.clear();
            const auto error = deviceManager.initialise (256, 0, &state, false);
            if (error.isNotEmpty())
            {
                // Keep the previously usable callback alive after a rejected
                // reconfiguration. The device manager may have retained or
                // recovered its old device.
                deviceManager.addAudioCallback (this);
                return error;
            }
            auto* device = deviceManager.getCurrentAudioDevice();
            if (device == nullptr || std::abs (device->getCurrentSampleRate() - wantedRate) > 0.5)
            {
                deviceManager.addAudioCallback (this);
                return "requested capture sample rate unavailable";
            }
            appliedDeviceState = wanted;
        }
        recorder.setTrackCount (trackCount);
        applyTracks();
        deviceManager.addAudioCallback (this);
        return {};
    }

    void CaptureDaemon::useDeviceTypeForTests (std::unique_ptr<juce::AudioIODeviceType> type)
    {
        const auto name = type->getTypeName();
        deviceManager.addAudioDeviceType (std::move (type));
        deviceManager.setCurrentAudioDeviceType (name, false);
    }

    void CaptureDaemon::prepareForTests (double sampleRate, int blockSize, int numInputs)
    {
        currentSampleRate.store (sampleRate);
        currentBlockSize .store (blockSize);
        recorder.prepare (sampleRate, blockSize, numInputs);
        deviceAvailable.store (true);
    }

    void CaptureDaemon::processTestBlock (const float* const* inputs, int numChannels, int numSamples)
    {
        callbackCount.fetch_add (1, std::memory_order_relaxed);
        recorder.processBlock (inputs, numChannels, numSamples);
    }

    void CaptureDaemon::audioDeviceAboutToStart (juce::AudioIODevice* device)
    {
        cycleGapsStale.store (true, std::memory_order_release);
        const auto sr     = device->getCurrentSampleRate();
        const auto block  = device->getCurrentBufferSizeSamples();
        const auto input  = deviceManager.getAudioDeviceSetup().inputDeviceName;
        const int  inputs = device->getActiveInputChannels().countNumberOfSetBits();
        // A take held open for its device (HELP-01). Preparing the recorder
        // would end it, so it never is: the take's own device back as it was
        // carries the take on, the time away written first as silence (the
        // callback). Anything else runs silent, and is prepared for once the
        // take is over (settleDeviceRestart).
        if (recorder.isRecording())
        {
            const std::lock_guard<std::mutex> r (rideLock);
            if (ride.active)
            {
                noteDevice (input);
                deviceAvailable.store (true);
                audioLoadPct.store (0.0f);
                if (! ride.closing && input == takeDevice.input
                    && ridethrough::takesBack (takeDevice.rate, takeDevice.inputs, takeDevice.block, sr, block, inputs))
                {
                    ride = {};
                    recorder.setAudioWorkgroup (device->getWorkgroup());
                    rideOutcome.store ((int) ridethrough::Outcome::resumed, std::memory_order_relaxed);
                    watchdogExcusePending.store (true, std::memory_order_relaxed);
                    resumeGapPending.store (true, std::memory_order_release);
                    deviceRideThrough.store (false, std::memory_order_release);
                }
                else deviceRestartPending.store (true);
                return;
            }
        }
        // prepare() finalises a running take. Keep the loss visible if the
        // device restarts without delivering audioDeviceStopped first.
        if (recorder.isRecording())
        {
            captureDeviceLost.store (true);
            recorder.markCaptureDeviceLost();
        }
        currentSampleRate.store (sr);
        currentBlockSize .store (block);
        deviceInputs     .store (inputs);
        {
            // A STOP closing the take's files on the command thread leaves the
            // recorder as it is (prepare returns at once), and the next take
            // was written at this device's rate under the old rate's header.
            // Asked under the lock STOP's start takes, so the two can't pass
            // each other. Prepared once the files are final, as AudioEngine
            // defers its device configuration (settleDeviceRestart).
            const juce::ScopedLock structure (recorder.getStructureLock());
            if (recorder.isFinalizing())
                deviceRestartPending.store (true);
            else
            {
                deviceRestartPending.store (false);
                recorder.prepare (sr, block, recorder.getNumTracks() > 0 ? recorder.getNumTracks()
                                            : device->getActiveInputChannels().countNumberOfSetBits());
            }
        }
        recorder.setAudioWorkgroup (device->getWorkgroup());
        noteDevice (input);
        deviceAvailable.store (true);
        audioLoadPct.store (0.0f);
    }

    // A device restart that came while a take's files were closing, applied
    // now they are final: the callback is taken off and put back, so JUCE runs
    // audioDeviceAboutToStart again and the recorder is prepared for the
    // device as it runs now. That is the message thread's work, and the
    // command lock is let go meanwhile: the message thread can be waiting for
    // it (audioDeviceStopped at the end of a take).
    void CaptureDaemon::settleDeviceRestart (std::unique_lock<std::mutex>& commandGuard)
    {
        if (testMode.load() || ! deviceRestartPending.load()) return;
        commandGuard.unlock();
        runDeviceWork ([this]
        {
            // A take rolling or closing again settles it at its own end.
            if (! deviceRestartPending.load() || recorder.isRecording() || recorder.isFinalizing()) return;
            if (deviceManager.getCurrentAudioDevice() == nullptr)
            {
                deviceRestartPending.store (false);   // stopped since: its next start prepares
                return;
            }
            deviceManager.removeAudioCallback (this);
            deviceManager.addAudioCallback (this);
        });
        commandGuard.lock();
    }

    void CaptureDaemon::noteDevice (const juce::String& name)
    {
        const std::lock_guard<std::mutex> g (deviceNameLock);
        deviceName = name;
    }

    juce::String CaptureDaemon::heldDevice() const
    {
        const std::lock_guard<std::mutex> g (deviceNameLock);
        return deviceName;
    }

    void CaptureDaemon::audioDeviceStopped()
    {
        cycleGapsStale.store (true, std::memory_order_release);
        deviceAvailable.store (false);
        noteDevice ({});
        audioLoadPct.store (0.0f);
        // A stopped callback cannot deliver any more samples. A restart in
        // place (a driver reconfigured, a clock re-lock) is the device back in
        // a moment, and the take waits for it, as in the window (HELP-01).
        // Otherwise finalise now so status never continues to claim a healthy,
        // rolling take. Normal shutdown stops the recorder before detaching
        // the callback.
        if (recorder.isRecording() && ! holdTakeForDevice())
        {
            const std::lock_guard<std::mutex> g (commandLock);
            if (recorder.isRecording())
            {
                captureDeviceLost.store (true);
                recorder.markCaptureDeviceLost();
                recorder.stopRecording();
            }
        }
        recorder.setAudioWorkgroup ({});
    }

    void CaptureDaemon::audioDeviceIOCallbackWithContext (const float* const* inputChannelData,
                                                          int numInputChannels,
                                                          float* const* outputChannelData,
                                                          int numOutputChannels,
                                                          int numSamples,
                                                          const juce::AudioIODeviceCallbackContext& context)
    {
        callbackCount.fetch_add (1, std::memory_order_relaxed);
        // A take held open for its device: what runs meanwhile is not that
        // device as it was, and nothing of it is captured (HELP-01).
        if (deviceRideThrough.load (std::memory_order_acquire))
        {
            for (int ch = 0; ch < numOutputChannels; ++ch)
                if (outputChannelData[ch] != nullptr)
                    juce::FloatVectorOperations::clear (outputChannelData[ch], numSamples);
            return;
        }
        const auto cbStart = juce::Time::getHighResolutionTicks();
        if (cycleGapsStale.exchange (false, std::memory_order_acq_rel)) cycleGaps.reset();
        const double rateNow = currentSampleRate.load (std::memory_order_relaxed);
        // Back from a device stop: the time it was away goes in first, as
        // silence counted as missed, so the take stays on the clock.
        juce::int64 rideGap = 0;
        if (resumeGapPending.exchange (false, std::memory_order_acq_rel) && recorder.isRecording())
        {
            rideGap = ridethrough::gapFrames (lastCaptureTicks.load (std::memory_order_relaxed),
                                              lastCaptureBlock.load (std::memory_order_relaxed), cbStart, rateNow);
            if (rideGap > 0)
            {
                recorder.addCaptureGap (rideGap);
                rideGapFrames.fetch_add (rideGap, std::memory_order_relaxed);
            }
        }
        // A cycle CoreAudio skipped goes in as silence before this block,
        // counted as missed (capture only: nothing here follows playback).
        if (const auto skipped = cycleGaps.onBlock (context.hostTimeNs, numSamples, rateNow); skipped > 0 && rideGap == 0)
            recorder.noteSkippedInputCycle (juce::jmin (skipped, (juce::int64) (rateNow * 30.0)), true);
        const float* routed[256] {};
        const int count = juce::jmin (256, recorder.getNumTracks());
        for (int ch = 0; ch < count; ++ch)
        {
            int input = recorder.getTrack (ch).inputRouting.load();
            if (input == -2) input = ch;
            if (input >= 0 && input < numInputChannels) routed[ch] = inputChannelData[input];
        }
        recorder.processBlock (routed, count, numSamples);
        if (recorder.isRecording())
        {
            lastCaptureTicks.store (cbStart, std::memory_order_relaxed);
            lastCaptureBlock.store (numSamples, std::memory_order_relaxed);
        }
        // Capture-only: silence any outputs the device forced on us.
        for (int ch = 0; ch < numOutputChannels; ++ch)
            if (outputChannelData[ch] != nullptr)
                juce::FloatVectorOperations::clear (outputChannelData[ch], numSamples);
        const double sr = currentSampleRate.load (std::memory_order_relaxed);
        if (sr > 0.0 && numSamples > 0)
        {
            const auto elapsed = juce::Time::highResolutionTicksToSeconds (
                juce::Time::getHighResolutionTicks() - cbStart);
            const float pct = (float) juce::jlimit (0.0, 100.0,
                                                    elapsed * sr * 100.0 / numSamples);
            const float prev = audioLoadPct.load (std::memory_order_relaxed);
            audioLoadPct.store (pct > prev ? pct : prev * 0.85f + pct * 0.15f,
                                std::memory_order_relaxed);
        }
    }

    void CaptureDaemon::handleCommand (const Command& c)
    {
        // Hello (the server already greeted) and Ping need nothing of the
        // recorder. A window relaunched while another reader's STOP holds the
        // command lock closing every file must not wait on it: its reader
        // would sit here and every command it sends after would time out.
        if (c.action == Action::Hello || c.action == Action::Ping) return;
        std::unique_lock<std::mutex> g (commandLock);
        commandGeneration.fetch_add (1, std::memory_order_acq_rel);
        const auto sendReplyUnlocked = [this, &g] (const Reply& reply)
        {
            g.unlock();
            {
                const std::lock_guard<std::mutex> order (sendOrder);
                server.sendReply (reply);
            }
            g.lock();
        };
        const auto sendStatusUnlocked = [this, &g] (const EngineStatus& status)
        {
            g.unlock();
            {
                const std::lock_guard<std::mutex> order (sendOrder);
                server.sendStatus (status);
            }
            g.lock();
        };
        switch (c.action)
        {
            case Action::Hello:           // answered above, without the lock
            case Action::Ping:
                break;

            case Action::StartRecording:
            {
                Reply r; r.id = c.id;
                const juce::File dir (c.sessionDir);
                // The window checked its last status. Only here is the answer
                // current: the device can fall back between that and this.
                const auto wantedDevice = c.configuration.getProperty ("expectedDevice", "").toString();
                // A device restart a STOP has not yet applied: never a take at
                // the rate before it.
                settleDeviceRestart (g);
                if (recorder.isRecording())              { r.error = "capture is already recording"; }
                else if (c.sessionDir.isEmpty())         { r.error = "no sessionDir"; }
                else if (! testMode.load() && ! deviceAvailable.load())
                    { r.error = "capture audio device is stopped"; }
                else if (wantedDevice.isNotEmpty() && wantedDevice != heldDevice())
                    { r.error = "capture holds " + heldDevice() + ", not " + wantedDevice; }
                else
                {
                    if (beforeStartForTests) beforeStartForTests();
                    dir.createDirectory();
                }
                // The take's claim, before recording.session exists and before
                // anything about this take is set up. Crash recovery and a
                // window that lost its helper tell a live session from a
                // crashed one by it, so a take that rolled unclaimed could be
                // listed as crashed and offered for deletion. A probe holds it
                // for an instant (hold() waits that out); a few tries cover a
                // slow one. Anything that keeps it is another helper writing
                // into this folder, or a /tmp folder this helper can't use.
                const bool mayStart = r.error.isEmpty();
                bool claimed = false;
                for (int attempt = 0; mayStart && ! claimed && attempt < kTakeClaimTries; ++attempt)
                {
                    if (attempt > 0) juce::Thread::sleep (kTakeClaimRetryMs);
                    claimed = takeClaim.hold (dir);
                }
                if (mayStart && ! claimed)
                    r.error = "the capture helper could not claim this session's take (another capture helper "
                              "may be recording into this folder, or its private folder in /tmp can't be "
                              "written); nothing was recorded";
                if (claimed)
                {
                    // Continue into a new part even after reattaching/restarting
                    // the GUI. Existing takes must never be truncated.
                    const auto audio = dir.getChildFile ("Audio Files");
                    for (const auto& file : zynforge::takenames::trackFiles (audio))
                        if (zynforge::takenames::mainNumber (file) > 0)
                        { recorder.armContinue (0); break; }
                    bwf::TimeAnchor timecode;
                    if (bwf::TimeAnchor::fromJson (c.configuration, timecode))
                        recorder.setTimeReferenceHint (timecode);
                    else
                        recorder.clearTimeReferenceHint();
                    // The name the running device started under: the setup
                    // itself belongs to the message thread.
                    recorder.setClockDevice (heldDevice());
                    {
                        // The device this take waits for if it stops (HELP-01).
                        const std::lock_guard<std::mutex> rideGuard (rideLock);
                        takeDevice = { heldDevice(), currentSampleRate.load(), currentBlockSize.load(), deviceInputs.load() };
                        ride = {};
                        deviceRideThrough.store (false, std::memory_order_release);
                        resumeGapPending.store (false, std::memory_order_relaxed);
                        lastCaptureTicks.store (0, std::memory_order_relaxed);
                        rideGapFrames.store (0, std::memory_order_relaxed);
                        rideOutcome.store ((int) ridethrough::Outcome::none, std::memory_order_relaxed);
                    }
                    if (recorder.startRecording (dir))
                    { captureDeviceLost.store (false); r.ok = true; }
                    else r.error = recorder.getStartError().isNotEmpty()
                                     ? recorder.getStartError() : "recorder failed to start";
                }
                sendStatusUnlocked (buildStatus());
                sendReplyUnlocked (r);
                break;
            }

            case Action::StopRecording:
            {
                // Counted until this command returns: its reply goes out after
                // the files close, and the helper must not exit in between.
                stopsInFlight.fetch_add (1);
                const juce::ScopeGuard stopAnswered { [this] { stopsInFlight.fetch_sub (1); } };
                // The recorder's stopRecording in its parts, as AudioEngine
                // runs it.
                if (recorder.beginFinalization())
                {
                    const juce::ScopeGuard finalized { [this] { recorder.endFinalization(); } };
                    if (duringStopFinalizationForTests) duringStopFinalizationForTests();
                    recorder.finishFinalization();
                }
                const bool clean = ! recorder.hasPrimaryFailed()
                                && ! captureDeviceLost.load()
                                && ! recorder.hasBackupFailed()
                                && ! recorder.anyMirrorFailed()
                                && recorder.getMirrorsSkippedAtStart() == 0
                                && ! recorder.hasRecoveryMarkerFailed()
                                && ! recorder.hasReportWriteFailed();
                Reply r; r.ok = clean; r.completed = true; r.id = c.id;
                if (! clean)
                {
                    juce::StringArray failures;
                    if (recorder.hasPrimaryFailed()) failures.add ("primary audio write failed");
                    if (captureDeviceLost.load()) failures.add ("capture audio device stopped during take");
                    if (recorder.hasBackupFailed()) failures.add ("backup audio write failed");
                    if (recorder.anyMirrorFailed()) failures.add ("mirror audio write failed");
                    if (recorder.getMirrorsSkippedAtStart() > 0) failures.add ("configured mirror did not open");
                    if (recorder.hasRecoveryMarkerFailed()) failures.add ("recovery marker failed");
                    if (recorder.hasReportWriteFailed()) failures.add ("integrity report failed");
                    r.error = "recording stopped, but finalisation failed: " + failures.joinIntoString (", ");
                }
                // The device restarted while the files closed: prepared for it
                // before the window hears the take ended and can start the next.
                settleDeviceRestart (g);
                // A STOP during a ride-through ends the wait with the take.
                endRideThrough();
                if (beforeStopReplyForTests) beforeStopReplyForTests();
                sendStatusUnlocked (buildStatus());
                if (betweenStopStatusAndReplyForTests) betweenStopStatusAndReplyForTests();
                sendReplyUnlocked (r);
                break;
            }

            case Action::ArmTrack:
                if (! recorder.isRecording() && c.trackIndex >= 0 && c.trackIndex < recorder.getNumTracks())
                    recorder.getTrack (c.trackIndex).armed.store (c.boolValue,
                                                                  std::memory_order_relaxed);
                break;

            case Action::SetCaptureFormat:
                recorder.setCaptureFormat ((CaptureFormat) c.intValue);
                break;

            case Action::SetTrackCount:
            {
                Reply r; r.id = c.id;
                if (c.intValue == recorder.getNumTracks())
                { r.ok = true; sendReplyUnlocked (r); break; }
                if (recorder.isRecording())
                {
                    // setTrackCount is a no-op while recording anyway; say so
                    // rather than silently ignoring the command.
                    r.error = "refusing to resize tracks mid-take";
                    sendReplyUnlocked (r);
                    break;
                }
                // setTrackCount ADDS/REMOVES entries in the recorder's tracks +
                // fifos vectors, and the CoreAudio callback reads those same
                // vectors every block -- resizing under it is a use-after-free
                // on the audio thread. Detach the callback for the resize,
                // exactly like AudioEngine::setStripCount does on the GUI side.
                // (removeAudioCallback blocks until any in-flight callback
                // returns, so after it we're the sole owner.) The device
                // manager is the message thread's, so that is where it runs.
                const auto resize = [this, count = juce::jlimit (1, 256, c.intValue)]
                {
                    if (! testMode.load()) deviceManager.removeAudioCallback (this);
                    recorder.setTrackCount (count);
                    if (! testMode.load()) deviceManager.addAudioCallback (this);
                };
                if (testMode.load()) resize();
                else if (! runDeviceWork (resize)) { r.error = "capture helper is stopping"; sendReplyUnlocked (r); break; }
                r.ok = true;
                sendReplyUnlocked (r);
                break;
            }

            case Action::SetSessionDir:
                // Reserved for Phase 1d (pre-arming the session before the
                // start command); StartRecording carries the dir today.
                break;

            case Action::ConfigureCapture:
            {
                Reply r; r.id = c.id;
                configuresForTests.fetch_add (1);
                if (recorder.isRecording()) { r.error = "stop recording before configuration"; sendReplyUnlocked (r); break; }
                const auto& cfg = c.configuration;
                auto* tracks = cfg["tracks"].getArray();
                if (tracks == nullptr || tracks->isEmpty() || tracks->size() > 256)
                { r.error = "invalid track configuration"; sendReplyUnlocked (r); break; }
                // Names, arms, routes, pre-roll and copies: none of it needs the
                // device stopped, and all of it lands in one go.
                const auto applyTracks = [&]
                {
                    for (int i = 0; i < tracks->size(); ++i)
                    {
                        auto& t = recorder.getTrack (i); const auto& v = (*tracks)[i];
                        t.setNameThreadSafe (v["name"].toString()); t.stripId = v["uid"].toString();
                        t.inputRouting.store ((int) v["input"]); t.armed.store ((bool) v["armed"]);
                        t.isStereo.store ((bool) v["stereo"]);
                    }
                    recorder.setPreRollSeconds (juce::jlimit (0, 30, (int) cfg["preRoll"]));
                    recorder.setBackupDirectory (juce::File (cfg["backup"].toString()));
                    recorder.setBackupCaptureFormat ((CaptureFormat) (int) cfg["backupFormat"]);
                    std::vector<MultitrackRecorder::MirrorConfig> mirrors;
                    if (auto* ms = cfg["mirrors"].getArray())
                        for (const auto& m : *ms)
                            mirrors.push_back ({ juce::File (m["root"].toString()), (CaptureFormat) (int) m["format"] });
                    recorder.setMirrors (mirrors);
                };
                if (testMode.load())
                {
                    recorder.setTrackCount (tracks->size());
                    applyTracks();
                    r.ok = true; sendReplyUnlocked (r); break;
                }
                auto xml = juce::parseXML (cfg["deviceState"].toString());
                if (xml == nullptr) { r.error = "missing device configuration"; sendReplyUnlocked (r); break; }
                keepInputsOnly (*xml);
                juce::String error;
                const double wantedRate = cfg["sampleRate"];
                if (! runDeviceWork ([&] { error = reopenDevice (*xml, wantedRate, tracks->size(), applyTracks); }))
                    error = "capture helper is stopping";
                if (error.isNotEmpty()) { r.error = error; sendReplyUnlocked (r); break; }
                r.ok = true; sendReplyUnlocked (r); break;
            }

            case Action::StartPlayback:
            case Action::StopPlayback:
            {
                // Capture-only daemon: playback lives in the GUI process.
                Reply r; r.id = c.id; r.error = "daemon is capture-only; playback is GUI-side";
                sendReplyUnlocked (r);
                break;
            }

            case Action::Quit:
            {
                Reply r; r.id = c.id;
                if (recorder.isRecording())
                {
                    // Protect the take: a Quit can't stop a rolling record.
                    r.error = "refusing to quit mid-take; StopRecording first";
                    sendReplyUnlocked (r);
                }
                else
                {
                    r.ok = true;
                    // Send the ack BEFORE tripping the quit flag, so the reply
                    // is guaranteed on the wire before the main loop can tear
                    // the server down (which would otherwise race the reply).
                    sendReplyUnlocked (r);
                    if (onQuitRequest) onQuitRequest();
                }
                break;
            }
        }
    }

    // audioDeviceStopped, from the message thread or CoreAudio's. Whether the
    // take waits for its device instead of ending now (HELP-01).
    bool CaptureDaemon::holdTakeForDevice()
    {
        const std::lock_guard<std::mutex> r (rideLock);
        if (ride.active) return true;   // a stand-in, or the device again, stopped: still waiting
        if (testMode.load() || takeDevice.input.isEmpty()) return false;   // nothing to wait for
        // The device list is the message thread's. On it, an input that has
        // left the list is gone, not restarting. A stop from CoreAudio's own
        // thread is a restart it asked for, and the grace decides.
        if (juce::MessageManager::existsAndIsCurrentThread())
        {
            auto* type = deviceManager.getCurrentDeviceTypeObject();
            if (type == nullptr || ! type->getDeviceNames (true).contains (takeDevice.input)) return false;
        }
        ride = {};
        ride.active = true;
        ride.startedMs = juce::Time::getMillisecondCounter();
        ride.id = ++rideSequence;
        rideOutcome.store ((int) ridethrough::Outcome::waiting, std::memory_order_relaxed);
        deviceRideThrough.store (true, std::memory_order_release);
        return true;
    }

    // The status thread, 10 Hz; tests pass their own clock. A take not taken
    // back within the grace ends as the device loss it always was: here, on a
    // thread of the helper's own, never inside JUCE's device callback.
    void CaptureDaemon::serviceRideThrough (juce::uint32 nowMs)
    {
        juce::uint64 id = 0;
        {
            const std::lock_guard<std::mutex> r (rideLock);
            if (! ride.active || ride.closing) return;
            // A take already over (a STOP that ran as the wait began) has
            // nothing left to wait for.
            const bool takeOver = ! recorder.isRecording() && ! recorder.isFinalizing();
            if (! takeOver && (juce::int32) (nowMs - ride.startedMs) < (juce::int32) ridethrough::kGraceMs) return;
            ride.closing = true;   // a device that starts from here runs silent
            id = ride.id;
        }
        std::unique_lock<std::mutex> g (commandLock);
        {
            const std::lock_guard<std::mutex> r (rideLock);
            if (! ride.active || ride.id != id) return;   // a STOP ended it meanwhile
        }
        commandGeneration.fetch_add (1, std::memory_order_acq_rel);
        if (recorder.isRecording())
        {
            captureDeviceLost.store (true);
            recorder.markCaptureDeviceLost();
            recorder.stopRecording();
        }
        // A device that started meanwhile is prepared for, now the files are final.
        settleDeviceRestart (g);
        endRideThrough();
    }

    void CaptureDaemon::endRideThrough()
    {
        const std::lock_guard<std::mutex> r (rideLock);
        ride = {};
        deviceRideThrough.store (false, std::memory_order_release);
    }

    juce::String CaptureDaemon::rideNotice()
    {
        const std::lock_guard<std::mutex> r (rideLock);
        const double gapSeconds = takeDevice.rate > 0.0
            ? (double) rideGapFrames.load (std::memory_order_relaxed) / takeDevice.rate : 0.0;
        return ridethrough::notice ((ridethrough::Outcome) rideOutcome.load (std::memory_order_relaxed),
                                    takeDevice.input, gapSeconds);
    }

    void CaptureDaemon::audioDeviceError (const juce::String&)
    {
        deviceErrorSeen.store (true, std::memory_order_relaxed);
    }

    // The take outlives its window, so this runs with nobody attached too. It
    // only reports: a device that comes back must find its take still rolling.
    bool CaptureDaemon::watchCallback()
    {
        // A take held open for its device says so in its own notice, and the
        // wait goes in the files as silence: it is no stall (HELP-01).
        if (deviceRideThrough.load (std::memory_order_acquire)) return false;
        const bool rolling = recorder.isRecording();
        const auto nowMs = juce::Time::getMillisecondCounter();
        if (watchdogExcusePending.exchange (false, std::memory_order_relaxed)) callbackWatchdog.excuse (nowMs);
        const bool stalled = callbackWatchdog.update (rolling, callbackCount.load (std::memory_order_relaxed),
                                                      nowMs, deviceErrorSeen.load (std::memory_order_relaxed));
        if (! rolling) deviceErrorSeen.store (false, std::memory_order_relaxed);
        else           recorder.noteDeviceStall (callbackWatchdog.stalledMs (nowMs));
        return stalled;
    }

    // One place for every way a take ends: STOP, device loss, a device restart.
    void CaptureDaemon::releaseFinishedTake()
    {
        if (! recorder.isRecording() && ! recorder.isFinalizing()) takeClaim.release();
    }

    EngineStatus CaptureDaemon::buildStatus()
    {
        // A device restart on the main thread clears the shards and can replace
        // the tracks under everything read below.
        const juce::ScopedLock structure (recorder.getStructureLock());
        releaseFinishedTake();
        const auto nowMs = juce::Time::getMillisecondCounterHiRes();
        if (! recorder.isRecording())
        {
            recorder.updateDiskHealth (0);
            lastDiskHealthUpdateMs = nowMs;
        }
        else if (nowMs - lastDiskHealthUpdateMs >= 1000.0)
        {
            recorder.updateDiskHealth (recorder.estimateBytesPerSecondForArmedTracks());
            lastDiskHealthUpdateMs = nowMs;
        }
        EngineStatus s;
        s.recording      = recorder.isRecording();
        s.sessionPath    = recorder.getActiveSessionDir().getFullPathName();
        s.positionSamples = recorder.getRecordTimelineSamples();
        s.elapsedSamples = recorder.getSamplesSinceStart();
        const auto disk = recorder.readDiskEstimate();
        s.minutesRemaining = disk.minutes;
        s.primaryFreeBytes = disk.primaryFreeBytes;
        s.primaryDiskStale = disk.primaryStale;
        s.copyDiskStale    = disk.copyStale;
        s.sampleRate     = currentSampleRate.load();
        s.blockSize      = currentBlockSize.load();
        s.audioLoadPct    = audioLoadPct.load();
        s.captureDeviceLost = captureDeviceLost.load();
        s.deviceStalled  = watchCallback();
        s.deviceStallMs  = recorder.getDeviceStallMs();
        s.captureDevice  = heldDevice();
        s.diskMBPerSec   = bytesToMB (recorder.getDiskBytesPerSec());
        s.ringFillPct    = recorder.getRingFillPct();
        s.lastWriteMs    = recorder.getLastWriteMs();
        s.missedSamples  = recorder.getMissedSamples();
        s.numTracks      = recorder.getNumTracks();
        s.captureFormat  = (int) recorder.getCaptureFormat();
        s.backupActive   = recorder.isBackupActive();
        s.primaryFailed  = recorder.hasPrimaryFailed();
        s.backupFailed   = recorder.hasBackupFailed();
        s.mirrorFailed   = recorder.anyMirrorFailed();
        s.mirrorsSkipped = recorder.getMirrorsSkippedAtStart();
        s.recoveryMarkerFailed = recorder.hasRecoveryMarkerFailed();
        s.reportWriteFailed = recorder.hasReportWriteFailed();
        s.diskStruggling = recorder.isDiskStruggling();
        s.channelAlarms  = recorder.evaluateChannelAlarms();
        s.copyProblems   = recorder.getCopyProblems();
        s.preRollNotice  = recorder.isRecording() ? recorder.getPreRollNotice() : juce::String();
        s.deviceNotice   = recorder.isRecording() ? rideNotice() : juce::String();
        s.tracks.reserve ((size_t) s.numTracks);
        for (int i = 0; i < s.numTracks; ++i)
        {
            auto& t = recorder.getTrack (i);
            TrackStatus ts;
            ts.name  = t.name;
            ts.peak  = t.peak .load (std::memory_order_relaxed);
            ts.rms   = t.rms  .load (std::memory_order_relaxed);
            ts.armed = t.armed.load (std::memory_order_relaxed);
            ts.stereoLeft = t.isStereo.load (std::memory_order_relaxed);
            if (ts.armed) ++s.armedTracks;
            s.tracks.push_back (std::move (ts));
        }
        return s;
    }

    void CaptureDaemon::statusLoop()
    {
        // 10 Hz status push while a client is attached. Plain thread -- the
        // daemon has no message loop to depend on.
        int sinceFilesKept = 0;
        while (running.load())
        {
            // A take held open for its device that is not back in time.
            serviceRideThrough (juce::Time::getMillisecondCounter());
            // About once a second, attached or not: the files this helper keeps
            // in the shared /tmp folder (its key, the claims marker, a take's
            // claim) stay fresh for the system's /tmp cleaner, and come back if
            // it removed them.
            if (++sinceFilesKept >= 10)
            {
                sinceFilesKept = 0;
                filesKeptForTests.fetch_add (1, std::memory_order_relaxed);
                server.keepIdentityFiles();
                const std::lock_guard<std::mutex> g (commandLock);
                takeClaim.refresh();
            }
            if (server.hasClient())
            {
                EngineStatus snapshot;
                juce::uint64 builtAt = 0;
                {
                    const std::lock_guard<std::mutex> g (commandLock);
                    snapshot = buildStatus();
                    builtAt = commandGeneration.load (std::memory_order_acquire);
                }
                if (afterStatusBuiltForTests) afterStatusBuiltForTests (snapshot);
                // Socket writes can wait on a connected peer that stopped
                // reading. Never hold the command lock across that wait: STOP
                // must still be able to finalise a rolling take. A command that
                // ran since the build may already have replied: the next pass
                // sends what it left instead (see commandGeneration).
                const std::lock_guard<std::mutex> order (sendOrder);
                if (commandGeneration.load (std::memory_order_acquire) == builtAt)
                    server.sendStatus (snapshot);
            }
            else
            {
                // A take outlives its GUI: keep watching, or a fault that comes
                // and goes while nobody is attached never reaches the report.
                const std::lock_guard<std::mutex> g (commandLock);
                releaseFinishedTake();
                recorder.evaluateChannelAlarms();
                watchCallback();
            }
            for (int i = 0; i < 10 && running.load(); ++i)
                juce::Thread::sleep (10);
        }
    }
}
