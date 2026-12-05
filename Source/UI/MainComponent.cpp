#include "MainComponent.h"
#include "../Audio/VirtualSoundcheck.h"
#include "../Theme/BrandColors.h"
#include "../Theme/BrandTokens.h"
#include "../Theme/DialogChrome.h"
#include "AddTracksDialog.h"
#include "AudioDeviceDialog.h"
#include "Meterbridge.h"
#include "NewSessionDialog.h"
#include "PatchPage.h"
#include "EditToolsBar.h"
#include "../Audio/PreflightProbes.h"
#include "../Audio/TakeNames.h"
#include "PreflightDialog.h"
#include "BackupMirrorDialog.h"
#include "SessionRecoveryDialog.h"
#include "MarkerListDialog.h"
#include "SessionInfoDialog.h"
#include "FloatingLaunch.h"
#include "SessionProjPath.h"
#include "RecordPosition.h"
#include "FloatingLaunch.h"

using namespace zynforge;

namespace
{
    juce::String localCaptureFinalizationError (AudioEngine& engine)
    {
        auto& recorder = engine.getRecorder();
        juce::StringArray failures;
        if (recorder.hasPrimaryFailed()) failures.add ("primary audio write failed");
        if (recorder.hasCaptureDeviceLost()) failures.add ("capture audio device stopped during take");
        if (recorder.hasBackupFailed()) failures.add ("backup audio write failed");
        if (recorder.anyMirrorFailed()) failures.add ("mirror audio write failed");
        if (recorder.getMirrorsSkippedAtStart() > 0) failures.add ("configured mirror did not open");
        if (recorder.hasRecoveryMarkerFailed()) failures.add ("recovery marker failed");
        if (recorder.hasSessionFolderLost())
            failures.add (recorder.isLostSessionFolderIncomplete()
                ? "the session folder went away during the take (renamed, moved or its drive unplugged) and writing to it "
                  "failed, so the take there is incomplete and has no report"
                : "the session folder was renamed or moved during the take, so the take was not finished and has no report "
                  "(its audio is intact: move the folder back and reopen it)");
        else if (recorder.hasReportWriteFailed()) failures.add ("integrity report could not be saved");
        if (recorder.hasPunchSpliceFailed()) failures.add ("punch could not be spliced; the original take was kept and the new audio is in Session File Backups/Unspliced Punch");
        if (engine.hasStereoMixWriteFailed())
        {
            const auto hole = engine.getStereoMixHoleSamples();
            const auto rate = engine.getSessionAudioRate() > 0.0 ? engine.getSessionAudioRate() : 48000.0;
            failures.add (hole > 0 ? "optional stereo mix has a hole of "
                                         + juce::String (juce::jmax (0.1, (double) hole / rate), 1)
                                         + " s where its drive paused (silence there, still in time with the tracks)"
                                   : juce::String ("optional stereo mix is incomplete"));
        }
        return failures.isEmpty() ? juce::String()
            : "Recording stopped, but finalization failed: " + failures.joinIntoString (", ");
    }
}

void MainComponent::updateMixerPlaceholder()
{
    // Only in MIX view (stripsViewport is the view's visibility proxy) and
    // only when there are no channels. The CTA reuses the Add-tracks flow.
    const bool inMix = stripsViewport.isVisible();
    const bool empty = engine.getRecorder().getNumTracks() == 0;
    const auto want = (inMix && empty) ? PlaceholderView::State::Empty
                                       : PlaceholderView::State::Hidden;
    if (mixerPlaceholder.getState() == want) return;

    if (want == PlaceholderView::State::Empty)
        mixerPlaceholder.showEmpty ("No channels yet",
            "Add tracks or open a session to start mixing.",
            "Add tracks",
            [this] { if (addChannelButton.onClick) addChannelButton.onClick(); });
    else
        mixerPlaceholder.clear();
}

void MainComponent::onRecordClicked()
{
    // A Save As, Move or Handoff question holds the session reservation for as
    // long as it is up. A take does not wait on it: it is answered Cancel, as
    // when a take starts behind it (SES-05).
    if (! engine.isRecording()) dropContinuePrompt ("a RECORD came in while it waited for an answer");
    const auto blocked = [this]
    {
        return captureMetadataPending || engine.isCaptureFinalizing()
            || (sessionIoBusy.load() && ! engine.isRecording());
    };
    if (blocked())
    {
        const bool settled = ! captureMetadataPending && ! engine.isCaptureFinalizing();
        // During a punch's tail this press ends the punch, and STOP comes here
        // too. Held, it would outlive the punch and start a take of its own.
        if (settled && punchSessionActive) { endPunchSession(); return; }
        // An autosave or layout write is over in moments and nobody chose to
        // start it, so it must not cost the engineer the press. Copies, exports
        // and a stop's finalization are not held: those can take far longer.
        // Only a press made here is held. A held press runs later with nothing
        // to say where it came from, and a remote must never run as a local one.
        const bool pressedHere = ! remoteStartInFlight && ! twinStartInFlight;
        const bool onlySaving = settled && pendingMetadataSaves != 0 && ! metadataContinuationReserved;
        if (pressedHere && onlySaving)
        {
            recordPressHeldAtMs = juce::jmax ((juce::uint32) 1, juce::Time::getMillisecondCounter());
            recordPressHeldRolling = engine.getPlayer().isPlaying();
            showStatus ("RECORD held -- starting as soon as this save finishes");
            return;
        }
        // A desk, tablet or twin press can't be held: its sender is told now
        // whether a take started, and a twin follower refused here misses the
        // leader's take for good. So it waits the save out here, for a moment,
        // and runs the save's completion itself. A press already held on this
        // Mac came first and keeps its turn: the remote one is refused.
        const bool waited = ! pressedHere && onlySaving && recordPressHeldAtMs == 0
                         && waitOutMetadataSaves (kRemoteRecordSaveWaitMs);
        if (! waited || blocked())
        {
            showRecordRefusal (recordBlockedReason (! pressedHere));
            return;
        }
    }
    recordRefusal.clear();
    // RECORD is a sequence: a press during a take (or a refused daemon state)
    // is consumed first; otherwise every pre-flight refusal runs before
    // anything is changed; then the take starts through the daemon, as a
    // selection punch, or locally (fresh / append / cursor punch).
    if (handleRecordPressDuringTake()) return;
    RecordStartPlan plan;
    if (! prepareRecordStart (plan)) return;
    if (plan.device.needed) { askBeforeDeviceRecord (plan); return; }
    if (cursorPunchNeedsAnswer (plan)) { askBeforeCursorPunch (plan); return; }
    runRecordPlan (plan);
}

// Meters move and files are good on the wrong device, so nothing later would
// catch this. It is asked here because a whole show can't be taken back.
void MainComponent::askBeforeDeviceRecord (const RecordStartPlan& plan)
{
    if (deviceRecordQuestion != nullptr) return;
    auto* aw = new juce::AlertWindow ("Record from this device?", plan.device.text,
                                      juce::MessageBoxIconType::NoIcon, this);
    aw->addButton ("Record", 1);
    // Return is the safe answer: a hurried press must not start this take.
    aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::returnKey),
                   juce::KeyPress (juce::KeyPress::escapeKey));
    aw->setLookAndFeel (&laf);   // grey ZynForge chrome, not JUCE default
    zynforge::closesForTake (aw);   // a take from elsewhere answers it: Cancel
    deviceRecordQuestion = aw;
    juce::Component::SafePointer<MainComponent> self (this);
    aw->enterModalState (true, juce::ModalCallbackFunction::create (
        [self, aw, session = plan.deviceSession, device = plan.device.device] (int answer)
    {
        std::unique_ptr<juce::AlertWindow> dispose (aw);
        if (self != nullptr) self->answerDeviceRecord (answer, session, device);
    }));
}

void MainComponent::answerDeviceRecord (int answer, const juce::String& session, const juce::String& device)
{
    if (answer == 0) return;
    engine.getDeviceAnswers().add (session, device);
    if (engine.isRecording())
    { showRecordRefusal ("The transport moved while RECORD was asking -- press RECORD again"); return; }
    // A rolling press means here, and here has gone by.
    if (engine.getPlayer().isPlaying())
    { showStatus ("Answered -- press RECORD again to record"); return; }
    // A fresh press through every refusal, because anything can have moved
    // while the question was open.
    onRecordClicked();
}

// A cursor takes one click to place and can be left anywhere, so on a stopped
// transport it is not yet a decision to replace audio. A rolling punch and a
// selected range are deliberate, and a remote press is refused further on.
bool MainComponent::cursorPunchNeedsAnswer (const RecordStartPlan& plan)
{
    return plan.punchAt >= 0
        && ! cursorPunchAnswered
        && ! engine.getPlayer().isPlaying()
        && ! recordPlanHasSelection (plan)
        && ! remoteStartInFlight && ! twinStartInFlight;
}

void MainComponent::askBeforeCursorPunch (const RecordStartPlan& plan)
{
    if (cursorPunchQuestion != nullptr) return;
    const auto& player = engine.getPlayer();
    const double sr = player.getSampleRate() > 0.0 ? player.getSampleRate() : 48000.0;
    const auto refusal = engine.punchRefusal (plan.punchAt, -1);
    auto* aw = new juce::AlertWindow (
        refusal.isEmpty() ? "Replace audio?" : "Can't replace audio here",
        refusal.isEmpty()
            ? "The EDIT cursor is at " + juce::String (plan.punchAt / sr, 1) + " s, inside the take.\n\n"
              "Replacing starts there on " + zynforge::counted (plan.armed, "armed track") + " and runs until you "
              "stop. It can't be undone.\n\nRecording after the take leaves everything as it is."
            : refusal + ".\n\nRecording after the take leaves everything as it is.",
        juce::MessageBoxIconType::NoIcon, this);
    // Return is the safe answer: a hurried press must never replace audio.
    aw->addButton ("Record After Take", 1, juce::KeyPress (juce::KeyPress::returnKey));
    if (refusal.isEmpty()) aw->addButton ("Replace From Cursor", 2);
    aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    aw->setLookAndFeel (&laf);   // grey ZynForge chrome, not JUCE default
    zynforge::closesForTake (aw);   // a take from elsewhere answers it: Cancel
    cursorPunchQuestion = aw;
    cursorPunchScope = questionScope();
    juce::Component::SafePointer<MainComponent> self (this);
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([self, aw] (int answer)
    {
        std::unique_ptr<juce::AlertWindow> dispose (aw);
        if (self != nullptr) self->answerCursorPunch (answer);
    }));
}

void MainComponent::answerCursorPunch (int answer)
{
    if (answer == 0 || ! stillInScope (cursorPunchScope)) return;
    // This is a fresh press through every refusal, because anything can have
    // moved while the question was open. A take or playback started since
    // would give the press another meaning, so it stops here.
    if (engine.isRecording() || engine.getPlayer().isPlaying())
    { showRecordRefusal ("The transport moved while RECORD was asking -- press RECORD again"); return; }
    if (answer == 1) engine.clearEditCursor();
    const juce::ScopedValueSetter<bool> answered (cursorPunchAnswered, answer == 2);
    onRecordClicked();
}

bool MainComponent::recordPlanHasSelection (const RecordStartPlan& plan)
{
    return plan.continueTake && engine.getPlayer().isRangeArmed();
}

bool MainComponent::recordPlanPunches (const RecordStartPlan& plan)
{
    return plan.punchAt >= 0 || recordPlanHasSelection (plan);
}

// A press may only start a take while it is still the engineer's intent. Past
// this, a stalled write would start a take long after they stopped waiting.
void MainComponent::releaseHeldRecordPress()
{
    static constexpr juce::uint32 kLongestHoldMs = 5000;
    if (recordPressHeldAtMs == 0 || pendingMetadataSaves != 0) return;
    const auto heldForMs = juce::Time::getMillisecondCounter() - recordPressHeldAtMs;
    recordPressHeldAtMs = 0;
    // LOCK pressed after RECORD ("start the show and lock it") does not take
    // the press back: it was made before the lock, so it starts as it would
    // have and the window stays locked. Dropping it here left the recorder
    // locked and idle without a word (audit 2026-11-22, H2).
    // Rolling, RECORD punches. Stopped, it appends. A press made in one state
    // never runs in the other.
    if (heldForMs > kLongestHoldMs) showStatus ("Saving took too long -- press RECORD again");
    else if (engine.getPlayer().isPlaying() != recordPressHeldRolling)
        showStatus ("The transport moved while RECORD was held -- press RECORD again");
    else
    {
        onRecordClicked();
        if (sessionLocked && engine.isRecording())
            showStatus ("LOCKED -- recording; click UNLOCK to resume control");
    }
}

// Names what holds RECORD up, so the engineer (or the twin's operator, who
// reads this on another Mac) knows whether to wait, cancel or check a drive.
juce::String MainComponent::recordBlockedReason (bool remote) const
{
    const auto from = ! remote ? juce::String()
                    : juce::String (twinStartInFlight ? "Twin" : "Remote") + " RECORD refused -- ";
    if (captureMetadataPending || engine.isCaptureFinalizing())
        return from + "the last take is still being finalized; RECORD again once it is saved";
    if (const auto job = sessionJobs.runningJob(); job.isNotEmpty())
        return from + "RECORD is waiting for the running " + job + " -- cancel it from the File menu";
    if (pendingMetadataSaves != 0)
        return remote ? from + "a session save did not finish within "
                             + juce::String (kRemoteRecordSaveWaitMs / 1000.0, 1)
                             + " s; check the session's drive, then RECORD again"
                      : juce::String ("RECORD is waiting for a session save to finish -- press it again when it has");
    return from + "a session file operation is still running; RECORD again when it ends";
}

void MainComponent::runRecordPlan (RecordStartPlan& plan)
{
    const bool punch = recordPlanPunches (plan);
    // A press on this Mac can punch on purpose. A remote start cannot: nobody
    // here chose that cursor, and a punch replaces audio in this Mac's take.
    if (punch && (twinStartInFlight || remoteStartInFlight))
    {
        remotePunchRefused = true;
        showRecordRefusal (juce::String (twinStartInFlight ? "Twin" : "Remote")
                           + " RECORD refused -- this Mac would punch into its take; clear the EDIT cursor or selection and stop playback");
        return;
    }
    applyRecordAutoRouting (plan);
    // A take into a new folder makes a new session. An earlier session's drives
    // go before it opens, while the setters can still answer; drives picked for
    // the next session become this one's once it rolls (owner, 2026-12-05).
    const bool newSession = ! plan.continueTake && plan.dir != engine.getActiveSessionDir();
    const auto drivesNote = newSession && ! copyDrivesForNextSession() ? clearCopyDrives() : juce::String();
    // Steps from the session this take is leaving would land on its clips.
    const bool leavesLoadedSession = engine.getPlayer().isLoaded() && engine.getPlayer().getSessionDir() != plan.dir;
    if (daemonModeActive()) startDaemonTake (plan);
    else if (! startSelectionPunch (plan)) startLocalTake (plan);
    if (newSession && engine.isRecording())
    {
        ownCopyDrives (plan.dir);
        if (drivesNote.isNotEmpty())
            statusLabel.setText (statusLabel.getText() + "; " + drivesNote, juce::dontSendNotification);
    }
    // A punch edits this Mac's own take, so it is not a take the twin joins.
    // This Mac's capture is already running before the link hears of it.
    if (! punch && engine.isRecording()) twinLink.noteLocalTakeStarted();
    if (leavesLoadedSession && engine.isRecording()) undoManager.clearUndoHistory();
    if (plan.device.answered && engine.isRecording())
        engine.getDeviceAnswers().move (plan.deviceSession, plan.dir.getFullPathName(), plan.device.device);
}

// A RECORD-triggered selection punch is in flight (pre-roll / recording /
// post-roll) -- a press ends it: punch out if recording (splices the take),
// then stop the transport and tear down.
void MainComponent::endPunchSession()
{
    const bool wasRecording = engine.isRecording();
    if (wasRecording)
    {
        // The callback admitted only [in, out), so what this press replaced
        // runs from the punch-in to where the transport is now, and nothing
        // when it is still in the pre-roll. Said once the files are final.
        auto& player = engine.getPlayer();
        const double sr = player.getSampleRate() > 0.0 ? player.getSampleRate() : 48000.0;
        const auto at = juce::jlimit (punchInSample, juce::jmax (punchInSample, punchOutSample),
                                      player.getPositionSamples());
        const auto secs = [sr] (juce::int64 samples) { return juce::String ((double) samples / sr, 1) + " s"; };
        const auto replaced = at <= punchInSample
            ? juce::String ("Punch ended before the punch-in -- nothing was replaced")
            : "Punch ended -- replaced from the punch-in at " + secs (punchInSample) + " to " + secs (at)
                  + (at >= punchOutSample ? " (the whole selection)" : "");
        juce::Component::SafePointer<MainComponent> self (this);
        stopActiveCaptureAsync (false, [self, replaced] (bool saved)
        {
            if (self != nullptr && saved)
                self->showStatus (replaced + (self->lastSavedUndoUnits < 0 ? "; newer changes remain unsaved" : ""));
        });
    }
    engine.stopPlayback();
    engine.setPunchModeOn (false);
    punchSessionActive = false;
    if (! wasRecording) statusLabel.setText ("Punch ended", juce::dontSendNotification);
}

bool MainComponent::handleRecordPressDuringTake()
{
    if (punchSessionActive) { endPunchSession(); return true; }

    // A punch, by hand or by the PUNCH window, ends on one press.
    if ((manualPunchActive || punchWindowTakeActive) && engine.isRecording())
    {
        stopArmedAtMs = 0;
        stopActiveCaptureAsync (false);
        return true;
    }
    if (! engine.isRecording()) manualPunchActive = false;

    // The engineer selected crash-surviving daemon capture.  If that daemon
    // dies or disconnects, never silently fall back to the in-process recorder
    // on the next RECORD press -- that would look protected while it is not.
    if (useCaptureDaemon && ! captureSupervisor.isAttached())
    {
        // The press asks for the daemon back. If that leaves a take to look
        // after, or no daemon, it has done all it can do.
        reconnectCaptureDaemon();
        if (engine.isRecording() || captureMetadataPending || ! captureSupervisor.isAttached())
            return true;
    }

    // StereoMix is produced by the in-process audio callback. The capture
    // daemon intentionally owns the device exclusively and cannot produce
    // that auxiliary file yet, so fail before arming rather than silently
    // completing a take with the requested deliverable missing.
    if (daemonModeActive() && engine.getRecordStereoMix())
    {
        showRecordRefusal ("Stereo stream-mix recording is unavailable in capture-daemon mode; disable it or use in-process capture");
        return true;
    }

    // Phase 1d: a rolling daemon take stops over the wire.
    if (daemonModeActive() && captureSupervisor.isDaemonRecording())
    {
        onStopClicked();
        return true;
    }

    if (engine.isRecording())
    {
        // Two-tap "protect the take" guard -- same pattern onStopClicked uses.
        // A stray press must not end a live take. First tap arms (toast); a
        // second tap within 2 s actually stops. Shares stopArmedAtMs with
        // onStopClicked so the two stop surfaces stay consistent. Unlike
        // onStopClicked this does NOT
        // rewind -- it keeps the take parked at its end so a subsequent RECORD
        // continues/appends (the live-recorder convention).
        const auto now = juce::Time::getMillisecondCounter();
        constexpr juce::uint32 kArmWindowMs = 2000;
        if (stopArmedAtMs == 0 || (now - stopArmedAtMs) > kArmWindowMs)
        {
            stopArmedAtMs = now;
            toast.showNow ("Tap STOP again to end the recording", Toast::Kind::Warning);
            statusLabel.setText ("STOP armed -- tap again within 2 s to end the take",
                                 juce::dontSendNotification);
            return true;
        }
        stopArmedAtMs = 0;

        stopActiveCaptureAsync (false);
        noteTwinStopIfEnded();
        return true;
    }
    return false;
}

double MainComponent::recordGuardSampleRate()
{
    auto& player = engine.getPlayer();
    return player.isLoaded() && player.getSampleRate() > 0.0 ? player.getSampleRate() : pendingSampleRate;
}

bool MainComponent::prepareRecordStart (RecordStartPlan& plan)
{
    // Pre-flight: surface why recording wouldn't capture anything BEFORE
    // we open writers + flip the engine into recording state.
    auto& recorder = engine.getRecorder();
    const int numTracks = recorder.getNumTracks();
    if (numTracks == 0)
    {
        showRecordRefusal ("Add a channel with +CH before recording.");
        return false;
    }

    auto* device = engine.getDeviceManager().getCurrentAudioDevice();
    if (device == nullptr)
    {
        showRecordRefusal ("No audio device open -- pick one with DEVICE.");
        return false;
    }
    const int numInputs = device->getActiveInputChannels().countNumberOfSetBits();
    if (numInputs == 0)
    {
        showRecordRefusal ("Device has 0 active inputs -- open DEVICE and enable inputs.");
        return false;
    }

    // Count armed tracks. The routing auto-fix for armed strips whose input
    // lies outside the device runs only after every refusal below has passed
    // (applyRecordAutoRouting) -- it used to rewrite and persist routing even
    // when the press was then refused for the clock, stereo mix or disk space.
    int armed = 0;
    for (int i = 0; i < numTracks; ++i)
        if (recorder.getTrack (i).armed.load (std::memory_order_relaxed)) ++armed;
    if (armed == 0)
    {
        showRecordRefusal ("Arm at least one track (R button) before recording.");
        return false;
    }

    if (! daemonModeActive() && engine.getRecordStereoMix())
    {
        bool hasStreamSource = false;
        for (int i = 0; i < numTracks; ++i)
            hasStreamSource = hasStreamSource
                           || recorder.getTrack (i).streamSend.load (std::memory_order_relaxed);
        if (! hasStreamSource)
        {
            showRecordRefusal ("StereoMix is enabled but no channel is sent to STREAM; enable a STREAM send before recording");
            return false;
        }
    }

    // HARD GUARD: never start a take while the device clock disagrees with
    // the session rate. A silent mismatch captures every track at the wrong
    // speed + pitch -- unrecoverable -- so we refuse to arm the writers and
    // re-surface the warning dialog. This is the app's top data-integrity
    // protection; it cannot be bypassed from the record button.
    {
        const double sessionSR = recordGuardSampleRate();
        const double devSR = device->getCurrentSampleRate();
        if (devSR > 0.0 && std::abs (devSR - sessionSR) > 1.0)
        {
            const auto khz = [] (double sr)
            {
                const double k = sr / 1000.0;
                return ((k == std::floor (k)) ? juce::String ((int) k)
                                              : juce::String (k, 1)) + " kHz";
            };
            showRecordRefusal ("Recording blocked -- device " + khz (devSR)
                               + " != session " + khz (sessionSR)
                               + ". Match the clock first.");
            // Re-arm so the dialog pops again, unless it is still up: a desk or
            // the twin pressing again and again stacked one per press.
            if (sampleRateNotice == nullptr || ! sampleRateNotice->isCurrentlyModal (false)) srMismatchWarned = 0.0;
            checkDeviceSampleRate (devSR);   // show the explanatory warning
            return false;                    // <-- do NOT start recording
        }
    }

    // Everything from here on stats the session's drive on this thread. A drive
    // that is only asleep answers within this; a dead mount must not take the
    // window with it. Copies are no concern here: they open after go-live.
    const auto activeSession = engine.getActiveSessionDir();
    if (! zynforge::VolumeProbe::answersWithin (activeSession != juce::File() ? activeSession : getSessionsRoot(),
                                                recordDriveWaitMs, recordDriveReaderForTests != nullptr
                                                                       ? recordDriveReaderForTests
                                                                       : zynforge::VolumeProbe::readVolume))
    {
        showRecordRefusal ("The session's drive is not answering -- check it before recording");
        return false;
    }

    planRecordPosition (plan);
    plan.dir = plan.continueTake ? engine.getActiveSessionDir() : makeNewSessionDir();
    // No folder: Local Storage was chosen but its drive is not there
    // (makeNewSessionDir would otherwise have fallen back to the internal disk).
    if (plan.dir == juce::File())
    {
        showRecordRefusal ("Local Storage is not connected: " + missingLocalStorage()
                           + " -- connect its drive, or choose another in File > New Session");
        return false;
    }

    // A new folder goes in the sessions folder the engineer chose. With its
    // drive unplugged the engine falls back to ~/Music, and the take would land
    // on the boot disk with nothing said. Better a refusal that names the drive.
    if (! plan.continueTake)
    {
        const auto chosen = configuredSessionsRoot();
        if (zynforge::folderDriveMissing (chosen) && plan.dir.isAChildOf (getSessionsRoot()))
        {
            showRecordRefusal ("The sessions drive is not connected (" + chosen.getFullPathName()
                               + ") -- connect it, or choose another storage folder in File > New Session");
            return false;
        }
    }
    plan.numTracks = numTracks;
    plan.armed = armed;

    // A press that may not punch stops here, before a selection punch moves the
    // playhead. A remote press is refused for punching at all, further on, and
    // a stopped cursor is answered in its question: only that question can
    // clear the cursor, and RECORD must still be able to append.
    if (recordPlanPunches (plan) && ! remoteStartInFlight && ! twinStartInFlight && ! cursorPunchNeedsAnswer (plan))
    {
        const auto refusal = recordPlanHasSelection (plan)
            ? engine.punchRefusal (engine.getPlayer().getLoopStart(), engine.getPlayer().getLoopEnd())
            : engine.punchRefusal (plan.punchAt, -1);
        if (refusal.isNotEmpty())
        {
            showRecordRefusal (refusal);
            return false;
        }
    }

    // Disk-space pre-flight -- abort if the drive can't hold at least
    // 30 minutes at current SR × armed-track count × bit depth (assume
    // 24-bit if unknown). Surface the actual free GB so the engineer
    // knows what to clear.
    {
        const juce::int64 wantBytes = recordHeadroomBytes (device->getCurrentSampleRate(), plan.armed,
                                                           engine.getRecorder().getCaptureFormat());
        const auto        volume    = plan.dir.getParentDirectory();
        const juce::int64 freeBytes = volume.getBytesFreeOnVolume();
        if (zynforge::preflight::freeSpaceKnown (freeBytes, volume.getVolumeTotalSize()) && freeBytes < wantBytes)
        {
            showRecordRefusal ("Drive has only " + juce::String (bytesToGB (freeBytes), 1)
                               + " GB free -- < 30 min headroom. Clear space before recording.");
            return false;
        }
    }

    // Last, so nobody is asked about a press that was going to be refused. Only
    // this Mac can answer: nobody at a desk or a twin can see which device this is.
    plan.deviceSession = activeSession.getFullPathName();
    plan.device = engine.getRecordDeviceQuestion (plan.deviceSession);
    if (plan.device.needed && (remoteStartInFlight || twinStartInFlight))
    {
        remoteDeviceRefusal = plan.device.refusal;
        showRecordRefusal (juce::String (twinStartInFlight ? "Twin" : "Remote") + " RECORD refused -- "
                           + plan.device.refusal);
        return false;
    }

    return true;
}

void MainComponent::planRecordPosition (RecordStartPlan& plan)
{
    // CONTINUE vs FRESH take. If a session is loaded, RECORD continues INTO it
    // (punch-in) instead of spinning up a throwaway new session -- this is how
    // you "keep recording on an existing take". The freshly-recorded audio is
    // spliced into each armed track's take at the edit cursor; with no cursor
    // set it APPENDS at the end (continue where the take stopped). Audio before
    // the punch-in and after the punch-out is preserved. A fresh, no-session
    // record (or daemon mode, which can't punch) still starts a new session.
    const auto activeDir = engine.getActiveSessionDir();
    const auto activeAudioDir = activeDir.getChildFile ("Audio Files");
    const auto takeScanDir = activeAudioDir.isDirectory() ? activeAudioDir : activeDir;
    const bool existingTakeMedia = takeScanDir.isDirectory()
        && ! zynforge::takenames::trackFilesWithExtension (takeScanDir, "wav;flac;aif;aiff").isEmpty();
    auto& player = engine.getPlayer();
    // Continuing joins these strips to that session's tracks, so it needs that
    // session's mixer. One pinned but not loaded gets a new folder instead.
    plan.continueTake = activeDir.isDirectory()
                        && engine.mixerBelongsTo (activeDir)
                        && (player.isLoaded() || existingTakeMedia)
                        && ! daemonModeActive();
    if (! plan.continueTake) return;

    // While playback rolls, a manual punch uses its CURRENT playhead. The EDIT
    // cursor may still hold the place where playback began; using it here
    // silently turns an intended punch into an append/new part. When stopped,
    // the explicitly placed EDIT cursor remains the insertion point. Anything
    // else APPENDS a NEW PART (Track_NN_partXX), which never touches the
    // existing file. Punches work on MULTI-PART takes too: the splice reads the
    // whole take (Track_NN + its parts) via ConcatReader and flattens it.
    const bool rolling = player.isPlaying();
    const auto cursor  = engine.getEditCursorSample();
    const auto pos     = manualRecordPosition (rolling, player.getPositionSamples(), cursor);
    if (manualRecordPunches (rolling, cursor, pos, engine.getCaptureLengthSamples(),
                             player.getTotalLengthSamples()))
    {
        plan.punchAt = pos;
        plan.continueAppend = false;
    }
    else
        plan.continueAppend = true;
}

void MainComponent::applyRecordAutoRouting (RecordStartPlan& plan)
{
    auto& recorder = engine.getRecorder();
    const int numTracks = plan.numTracks;
    auto* device = engine.getDeviceManager().getCurrentAudioDevice();
    const int numInputs = device != nullptr ? device->getActiveInputChannels().countNumberOfSetBits() : 0;
    // Auto-fix any armed strip whose inputRouting points outside the device's
    // actual input count -- fall back to a sequential wrap so the engineer
    // doesn't have to open PATCH to start recording.
    int autoRouted = 0;
    for (int i = 0; i < numTracks; ++i)
    {
        auto& t = recorder.getTrack (i);
        const bool isArmed = t.armed.load (std::memory_order_relaxed);
        // What the strip hears on this device: a saved patch past a smaller
        // device's inputs already wraps live and must not be overwritten here.
        const int dev = engine.getEffectiveInputRouting (i);
        if (isArmed && (dev < 0 || dev >= numInputs))
        {
            const int target = numInputs > 0 ? (i % numInputs) : 0;
            engine.setTrackInputRouting (i, target);
            ++autoRouted;
        }
    }
    plan.autoRouted = autoRouted;
}

// The daemon outlives this process. The take's folder gets this mixer before it
// rolls, because a relaunch has nothing else to load the take's strips from.
// plan.dir is this mixer's session or a new folder (makeNewSessionDir), never
// another session's.
bool MainComponent::saveMixerToTakeFolder (const juce::File& dir)
{
    if (! dir.isDirectory() && dir.createDirectory().failed()) return false;
    auto snapshot = captureMetadataSnapshot (dir, false);
    snapshot.mixerOwner = dir;
    return zynforge::writeSessionMetadata (snapshot).ok;
}

// Phase 1d (flagged): route the take through the capture daemon. The GUI keeps
// its own device open for monitoring/meters/playback; the daemon writes the
// files, so a GUI death can no longer stop the take.
void MainComponent::startDaemonTake (const RecordStartPlan& plan)
{
    auto& recorder = engine.getRecorder();
    juce::String configureRefusal;
    const bool configured = configureCaptureDaemon (&configureRefusal);
    // The daemon's own reason, when it refused this setup: "Press RECORD again"
    // would only get the same answer.
    if (! configured && configureRefusal.isNotEmpty())
    {
        juce::StringArray words;   // text from outside, one space between words (singleSpaced)
        words.addTokens (configureRefusal, " \t\r\n", "");
        words.removeEmptyStrings();
        showRecordRefusal ("Daemon refused RECORD: it could not apply this window's audio device and tracks ("
                           + words.joinIntoString (" ") + ")");
        return;
    }
    // This window's meters run from its own device, so nothing on screen would
    // show a daemon recording some other one.
    const auto ownDevice = engine.getDeviceManager().getAudioDeviceSetup().inputDeviceName;
    if (const auto wrongDevice = captureSupervisor.deviceMismatch (ownDevice); wrongDevice.isNotEmpty())
    { showRecordRefusal (wrongDevice); return; }
    if (! configured)
    { showRecordRefusal ("Daemon recording refused: could not apply the selected device, routing and backup configuration"); return; }
    const bool mixerInTakeFolder = saveMixerToTakeFolder (plan.dir);
    juce::BigInteger arms;
    for (int i = 0; i < plan.numTracks; ++i)
        if (recorder.getTrack (i).armed.load (std::memory_order_relaxed))
            arms.setBit (i);
    requestDaemonTake (plan.dir, plan.numTracks, arms, plan.armed, mixerInTakeFolder);
}

void MainComponent::requestDaemonTake (const juce::File& dir, int numTracks, const juce::BigInteger& arms,
                                       int armed, bool mixerInTakeFolder)
{
    const double rate = captureSupervisor.lastStatus().sampleRate > 0.0
                            ? captureSupervisor.lastStatus().sampleRate : pendingSampleRate;
    zynforge::bwf::TimeAnchor timecode;
    juce::String refusal;
    bool unanswered = false;
    // Before asking: once the daemon rolls, this thread stays off its volume.
    auto& markers = engine.getMarkers();
    const auto markerSession = markers.getSessionDir();
    const auto markerRate    = markers.getSampleRate();
    const SessionPins pinsBefore { engine.getActiveSessionDir(), engine.getMixerSession(), engine.getLastCapture(),
                                   markerSession, markerRate };
    markers.setContext (dir, rate);
    if (captureSupervisor.startRecording (dir, numTracks, (int) engine.getRecorder().getCaptureFormat(), arms,
                                          engine.getTimecodeAnchor (timecode) ? timecode.toJson() : juce::var(),
                                          &refusal, &unanswered,
                                          engine.getDeviceManager().getAudioDeviceSetup().inputDeviceName))
    {
        engine.setExternalCaptureStatus (captureSupervisor.lastStatus(),
                                         captureSupervisor.lastStatusAtMs());
        lastCaptureFinalizationError.clear();
        engine.beginExternalTake (dir, rate);
        engine.claimMixerFor (dir);
        engine.noteLastCapture (dir, {});
        engine.snapshotCaptureInputGains();
        daemonTakeAdopted = true;
        statusLabel.setText ("DAEMON recording " + juce::String (armed) + "/"
                             + juce::String (numTracks) + " tracks -> " + dir.getFileName()
                             + (mixerInTakeFolder ? "  (take survives a GUI crash)"
                                                  : "  (mixer not saved to the take folder)"),
                             juce::dontSendNotification);
    }
    else if (unanswered)
    {
        // Not a refusal. The window must not call this failed and move on while
        // the daemon rolls into a session it does not know about.
        lastCaptureFinalizationError.clear();
        beforeUnansweredStart = pinsBefore;
        engine.beginExternalTake (dir, rate);
        engine.claimMixerFor (dir);
        engine.noteLastCapture (dir, {});
        engine.snapshotCaptureInputGains();
        daemonStartUnansweredMs = juce::jmax ((juce::uint32) 1, juce::Time::getMillisecondCounter());
        showStatus ("Daemon has not answered RECORD yet -- the take may be rolling");
    }
    else
    {
        markers.setContext (markerSession, markerRate);
        showRecordRefusal (refusal.isNotEmpty() ? "Daemon refused RECORD: " + refusal
                                                : juce::String ("Daemon record failed -- check Session > Capture daemon."));
    }
}

// Ten seconds of silence said no take rolled. The new folder stays on disk; it
// holds a mixer and no audio, and nothing here deletes a session folder.
void MainComponent::giveUpOnUnansweredStart()
{
    daemonStartUnansweredMs = 0;
    engine.setExternalRecording (false);
    const auto& before = beforeUnansweredStart;
    engine.setActiveSessionDir (before.session);
    engine.claimMixerFor (before.mixer);
    if (before.lastCapture != juce::File())
    {
        engine.noteLastCapture (before.lastCapture, {});
        engine.noteLastCaptureId (before.lastCapture);
    }
    else
    {
        engine.forgetLastCapture();
    }
    engine.getMarkers().setContext (before.markers, before.markerRate);
    showStatus ("Daemon did not start the take");
}

bool MainComponent::startSelectionPunch (const RecordStartPlan& plan)
{
    auto& recorder = engine.getRecorder();
    // ── Pro Tools-style SELECTION punch in/out ─────────────────────────────
    // If there's a selection (loop region) on a loaded take, RECORD does a
    // proper punch in AND out: roll the transport from a PRE-ROLL lead-in
    // (you hear the existing track), auto punch-IN at the selection start,
    // auto punch-OUT at its end, then play a POST-ROLL tail and stop. The
    // position-windowed record + splice is servicePunch(); this just rolls the
    // transport into it. No selection -> fall through to the cursor/append
    // continue below.
    {
        auto& player = engine.getPlayer();
        if (recordPlanHasSelection (plan))
        {
            const double sr  = player.getSampleRate() > 0.0 ? player.getSampleRate() : 48000.0;
            const auto   in  = player.getLoopStart();
            const auto   out = player.getLoopEnd();
            const int    preRollSec  = juce::jmax (2, engine.getRecorder().getPreRollSeconds());
            const juce::int64 preRollS  = (juce::int64) (preRollSec * sr);
            const juce::int64 postRollS = (juce::int64) (2.0 * sr);

            engine.stopPlayback();
            player.setPositionSamples (juce::jmax ((juce::int64) 0, in - preRollS));
            engine.setPunchModeOn (true);
            punchInSample     = in;
            punchOutSample    = out;
            punchPostRollEnd  = out + postRollS;
            // Open the take before transport rolls. The audio callback admits
            // only input samples in [in,out), including a sub-block range, so
            // message-thread timer jitter cannot miss or extend the punch.
            engine.setCaptureWindow (in, out);
            engine.armPunchIn (in);
            if (! engine.startRecording (plan.dir))
            {
                engine.clearCaptureWindow();
                recorder.cancelPunchIn();
                engine.setPunchModeOn (false);
                showRecordRefusal (recorder.getStartError().isNotEmpty() ? recorder.getStartError()
                    : "Selection punch refused -- check take and backup/mirror copies");
                return true;
            }
            // One selection, one punch. Left armed, the same range would take
            // the next RECORD too, say the one meant to continue the show.
            player.disarmRange();
            lastCaptureFinalizationError.clear();
            punchSessionActive = true;
            wasInsidePunch    = false;
            engine.startPlayback();
            const auto notice = legacyTakeNamesNotice (plan.dir);
            statusLabel.setText ("Punch-in armed -- in " + juce::String (in / sr, 1)
                                 + "s, out " + juce::String (out / sr, 1)
                                 + "s, pre-roll " + juce::String (preRollSec) + "s"
                                 + (notice.isNotEmpty() ? " -- " + notice : juce::String()),
                                 juce::dontSendNotification);
            return true;
        }
    }

    return false;
}

juce::String MainComponent::legacyTakeNamesNotice (const juce::File& session)
{
    const auto strips = engine.getRecorder().getStripsKeepingLegacyNames();
    if (strips.empty() || session == legacyTakeNamesNoticeSession) return {};
    legacyTakeNamesNoticeSession = session;
    juce::StringArray numbers;
    for (const int strip : strips) numbers.add (juce::String (strip + 1));
    return strips.size() == 1
        ? "Strip " + numbers[0] + " keeps its " + zynforge::takenames::legacyStem (strips[0])
              + " file names: its take started before it was named"
        : "Strips " + numbers.joinIntoString (", ") + " keep Track_NN file names: their takes started before they were named";
}

void MainComponent::startLocalTake (const RecordStartPlan& plan)
{
    auto& recorder = engine.getRecorder();
    // Continue: append a new part (safe, no file touched), or punch-in at the
    // cursor (splice). No-op for tracks with no take (they record fresh).
    if (plan.continueTake)
    {
        if (plan.continueAppend)
            // Continue the timeline from the end of the existing take so the
            // clock + playhead carry on instead of restarting at 0.
            engine.armContinue (engine.getCaptureLengthSamples());
        else
            engine.armPunchIn (plan.punchAt);
    }

    // As in daemon mode: the strips this take records into go into the session
    // before it rolls, or a crash brings back only the strips of the last save
    // (strips added since would have audio on disk and no strip). A failed
    // write never stops RECORD; STOP saves everything again.
    if (! saveMixerToTakeFolder (plan.dir))
        juce::Logger::writeToLog ("[ZF] RECORD: the mixer could not be written to " + plan.dir.getFullPathName()
                                  + " before the take");

    if (engine.startRecording (plan.dir))
    {
        lastCaptureFinalizationError.clear();
        manualPunchActive = plan.continueTake && ! plan.continueAppend;
        const double sr = engine.getPlayer().getSampleRate() > 0.0
                              ? engine.getPlayer().getSampleRate() : 48000.0;
        auto msg = ! plan.continueTake
                 ? juce::String ("Recording ") + juce::String (plan.armed) + "/"
                       + juce::String (plan.numTracks) + " tracks -> " + plan.dir.getFileName()
                 : plan.continueAppend
                 ? juce::String ("Continuing take -- recording a new part on ")
                       + zynforge::counted (plan.armed, "track")
                       + (engine.getPlayer().hasLoopRegion() ? " (select the range again to punch it)" : "")
                 : juce::String ("Punch-in ") + zynforge::counted (plan.armed, "track") + " at " + juce::String (plan.punchAt / sr, 1) + " s";
        if (plan.autoRouted > 0)
            msg << " (auto-routed " << plan.autoRouted << ")";
        // Free-space pre-flight: warn loudly if the engineer is about to
        // start a take with very little room on either the primary or
        // backup volume. Pre-show beats mid-show discovery every time.
        // The time left itself lives on the clock, where it stays current.
        const int mins = engine.getEstimatedMinutesRemaining();
        if (mins > 0 && mins < 30)
            msg << " -- ! DISK " << recordTimeText (mins * 60.0) << " left";
        if (const auto notice = legacyTakeNamesNotice (plan.dir); notice.isNotEmpty())
            msg << " -- " << notice;
        statusLabel.setText (msg, juce::dontSendNotification);
    }
    else
    {
        showRecordRefusal (recorder.getStartError().isNotEmpty() ? recorder.getStartError()
                           : plan.continueTake && ! plan.continueAppend
                           ? "Punch refused -- could not safely open the existing take or writer files"
                           : "Failed to start recording -- could not open writer files.");
    }
}

void MainComponent::onPlayClicked()
{
    if (captureMetadataPending || pendingMetadataSaves != 0)
    { showStatus ("Wait for session finalization / saving before playing"); return; }
    // During a continue / punch record the player is LOADED, so without this
    // guard clicking PLAY (or transportBar->onRequestPlay) would start
    // playback concurrently with the live recording. The spacebar handler
    // checks isRecording() first; match that here so PLAY is inert while
    // recording -- STOP / RECORD end the take.
    if (engine.isRecording())
    {
        statusLabel.setText ("Recording -- press STOP to end the take before playing.",
                             juce::dontSendNotification);
        return;
    }

    auto& player = engine.getPlayer();
    if (! player.isLoaded())
    {
        statusLabel.setText ("Load a session first", juce::dontSendNotification);
        return;
    }

    if (player.isPlaying())
    {
        engine.stopPlayback();
        statusLabel.setText ("Paused", juce::dontSendNotification);
    }
    else
    {
        startPlaybackFromCursor();
    }
}

// PLAY and Space are one gesture. Pro Tools-style: if the engineer has placed
// the edit cursor, playback starts there instead of from wherever the player
// happened to be paused. Without a cursor (-1) the player resumes from its
// current position as before.
void MainComponent::startPlaybackFromCursor()
{
    auto& player = engine.getPlayer();
    const auto cursor = engine.getEditCursorSample();
    if (cursor >= 0)
        player.setPositionSamples (cursor);

    engine.startPlayback();
    // The engine refuses with nothing ahead, as a two-tap RECORD stop leaves it.
    if (player.isPlaying()) statusLabel.setText ("Playing -> " + player.getSessionName(), juce::dontSendNotification);
    else if (const auto rate = engine.getPlaybackRateRefusal(); rate.isNotEmpty()) showStatus ("PLAY refused -- " + rate);
    else                    showStatus ("Nothing to play from here -- locate back into the take");
}

void MainComponent::onStopClicked()
{
    recordPressHeldAtMs = 0;   // STOP after a held RECORD means don't start
    if (captureMetadataPending)
    {
        // A punch-out that kept playing restarts playback when its files are
        // final, and a selection punch that reached its out point plays its
        // post-roll then. STOP now means stop: neither starts.
        const bool postRollCancelled = punchSessionActive;
        if (postRollCancelled)
        {
            punchSessionActive = false;
            engine.setPunchModeOn (false);
            engine.stopPlayback();
        }
        const bool resumeCancelled = std::exchange (punchResumePending, false);
        showStatus (resumeCancelled || postRollCancelled
                        ? "Recording stopped; finalization pending -- playback will not restart"
                        : "Recording stopped; finalization pending");
        return;
    }
    if (punchSessionActive)
    {
        onRecordClicked(); // a deliberate selection punch ends in one press
        return;
    }
    // A normal live take gets a two-tap STOP guard against accidental cuts.
    // A deliberate punch is different, by hand or by the PUNCH window: one
    // press punches out at that point, preserving the rest of the original take.
    if (engine.isRecording() && ! manualPunchActive && ! punchWindowTakeActive)
    {
        const auto now = juce::Time::getMillisecondCounter();
        constexpr juce::uint32 kArmWindowMs = 2000;

        if (stopArmedAtMs == 0 || (now - stopArmedAtMs) > kArmWindowMs)
        {
            // First tap -- arm. Don't actually stop yet.
            stopArmedAtMs = now;
            toast.showNow ("Tap STOP again to end the recording", Toast::Kind::Warning);
            statusLabel.setText ("STOP armed -- tap again within 2 s to stop recording",
                                 juce::dontSendNotification);
            return;
        }
        // Second tap within window -- disarm and fall through to stop.
        stopArmedAtMs = 0;
    }
    else
    {
        stopArmedAtMs = 0;
    }

    stopActiveCaptureAsync (true);
    noteTwinStopIfEnded();
}

bool MainComponent::stopActiveCapture (bool stopPlaybackAndRewind, bool persistMetadata)
{
    auto& recorder = engine.getRecorder();
    const bool localRecording = recorder.isRecording();
    const bool resumeManualPlayback = localRecording && manualPunchActive
        && ! stopPlaybackAndRewind && engine.getPlayer().isPlaying();
    const auto resumeAt = engine.getPlayer().getPositionSamples();

    bool sessionStateSaved = true;
    juce::String finalizationError;
    if (localRecording)
    {
        engine.stopRecording();
        manualPunchActive = false;
        finalizationError = localCaptureFinalizationError (engine);
        if (finalizationError.isNotEmpty()) sessionStateSaved = false;
        const auto session = engine.getActiveSessionDir();
        if (! session.isDirectory() || (persistMetadata && ! saveSessionStateTo (session)))
            sessionStateSaved = false;
    }

    if (stopPlaybackAndRewind)
    {
        engine.stopPlayback();
        engine.getPlayer().rewind();
    }
    statusLabel.setText (stopPlaybackAndRewind && engine.getPlayer().isLoaded()
                            ? "Stopped" : "Idle",
                         juce::dontSendNotification);
    if (! sessionStateSaved)
    {
        showStatus (finalizationError.isNotEmpty()
            ? finalizationError
            : recorder.hasPunchSpliceFailed()
                ? "Punch could not be spliced into the take -- original audio was retained; check disk and session files"
            : recorder.hasReportWriteFailed()
                ? "Recording stopped, but the integrity report could not be saved -- check disk permissions / free space"
            : lastMetadataSaveError.isNotEmpty()
                ? "Recording stopped, but session state could not be saved: " + lastMetadataSaveError
                : "Recording stopped, but session state could not be saved -- check disk permissions / free space");
        return false;
    }
    if (resumeManualPlayback)
    {
        engine.getPlayer().setPositionSamples (resumeAt);
        engine.startPlayback();
    }
    return true;
}

void MainComponent::saveFinalizedCaptureMetadata (bool mediaOk, juce::String mediaError,
                                                  std::function<void (bool)> completion)
{
    // The take's files are final: a cue recalled meanwhile gets its inputs now,
    // before RECORD is free again and before this save writes the mix.
    applyHeldCueInputs();
    juce::Component::SafePointer<MainComponent> self (this);
    captureMetadataPending = true;
    lastCaptureFinalizationError.clear();
    enqueueMetadataSave (engine.getActiveSessionDir(), {},
        [self, mediaOk, mediaError, completion] (bool saved)
        {
            if (self == nullptr) return;
            self->captureMetadataPending = false;
            if (self->pendingMetadataSaves == 0)
            {
                self->sessionIoBusy.store (false);
                self->engine.setSessionTransitionActive (false);
            }
            const bool ok = mediaOk && saved;
            self->lastCaptureFinalizationError = ok ? juce::String()
                : ! mediaOk ? mediaError
                : "Recording stopped, but session metadata could not be saved"
                    + (self->lastMetadataSaveError.isNotEmpty() ? ": " + self->lastMetadataSaveError
                                                                : juce::String());
            self->showStatus (ok
                ? self->lastSavedUndoUnits < 0
                    ? "Recording stopped; captured state saved, newer changes remain unsaved"
                    : "Recording stopped and session saved"
                : self->lastCaptureFinalizationError);
            if (completion) completion (ok);
        });
    if (captureMetadataPending) showStatus ("Recording stopped; finalization pending");
}

// STOP for a take the daemon owns. "Took it down" needs the daemon's word, or
// proof that no daemon exists: anything less leaves the take called rolling.
void MainComponent::stopDaemonCapture (bool rewind, std::function<void (bool)> completion)
{
    const auto link = captureSupervisor.isAttached() ? LostDaemon::back : resolveLostDaemon();
    if (link == LostDaemon::gone)
    {
        endDaemonTake (kDaemonGoneMidTake, rewind, std::move (completion));
        return;
    }
    if (link == LostDaemon::unknown)
    {
        lastCaptureFinalizationError = "Daemon did not confirm STOP; take may still be recording";
        showStatus (lastCaptureFinalizationError);
        if (completion) completion (false);
        return;
    }
    // Pending until the daemon answers, however long its disks take. A status
    // that says the take ended meanwhile must not start a second follow-up.
    captureMetadataPending = true;
    showStatus ("Stopping -- the capture daemon is closing its files");
    juce::Component::SafePointer<MainComponent> self (this);
    captureSupervisor.stopRecordingAsync ([self, rewind, completion]
        (zynforge::capture::CaptureSupervisor::StopResult result)
    {
        if (self == nullptr) return;
        self->captureMetadataPending = false;
        if (! result.clean && ! result.stopped)
        {
            self->twinStopFollowsDaemon = false;
            self->lastCaptureFinalizationError = "Daemon did not confirm STOP; take may still be recording";
            self->showStatus (self->lastCaptureFinalizationError);
            if (completion) completion (false);
            return;
        }
        self->endDaemonTake (result.clean ? juce::String()
                                          : result.error.isNotEmpty() ? result.error
                                          : juce::String ("Recording stopped, but daemon finalisation failed"),
                             rewind, completion);
    });
}

void MainComponent::endDaemonTake (juce::String error, bool rewind, std::function<void (bool)> completion)
{
    const auto recordEnd = engine.getRecordTimelineSamples();
    engine.setExternalRecording (false);
    if (std::exchange (twinStopFollowsDaemon, false)) twinLink.noteLocalStopAccepted();
    daemonTakeAdopted = false;
    daemonTakeEndedAtMs = juce::Time::currentTimeMillis();
    daemonStartUnansweredMs = 0;
    const auto session = engine.getActiveSessionDir();
    if (! session.isDirectory())
    {
        // A removable volume can vanish while the daemon holds its files open.
        // The audio stop may have worked, but nowhere is left to save to.
        if (error.isEmpty())
            error = "Recording stopped, but session state could not be saved -- check disk permissions / free space";
        saveFinalizedCaptureMetadata (false, error, std::move (completion));
        return;
    }

    // Reading a long take back belongs on a worker, exactly as for a local STOP.
    juce::Component::SafePointer<MainComponent> self (this);
    const bool previousBusy = sessionIoBusy.load();
    captureMetadataPending = true;
    sessionIoBusy.store (true);
    const bool accepted = engine.finishExternalTakeAsync (session, recordEnd,
        [self, session, error, rewind, completion] (bool loaded)
        {
            if (self == nullptr) return;
            self->engine.noteLastCaptureId (session);
            if (rewind)
            {
                self->engine.stopPlayback();
                self->engine.getPlayer().rewind();
            }
            const auto why = error.isNotEmpty() || loaded ? error
                : juce::String ("Recording stopped, but media could not be reopened");
            self->saveFinalizedCaptureMetadata (why.isEmpty(), why, completion);
        });
    if (! accepted)
    {
        captureMetadataPending = false;
        sessionIoBusy.store (previousBusy);
        lastCaptureFinalizationError = "Capture finalization was not accepted; check the recording state";
        showStatus (lastCaptureFinalizationError);
        if (completion) completion (false);
    }
}

// No STOP press ran, so nothing else resets the transport, and the session
// has never been saved if this was its first take.
void MainComponent::localTakeInterrupted()
{
    stopArmedAtMs = 0;
    manualPunchActive = false;
    if (punchSessionActive)
    {
        engine.setPunchModeOn (false);
        punchSessionActive = false;
    }
    saveFinalizedCaptureMetadata (false, "Capture device stopped during the take; check the audio and the device", {});
}

void MainComponent::stopActiveCaptureAsync (bool rewind, std::function<void (bool)> completion)
{
    if (captureMetadataPending)
    {
        showStatus ("Recording stopped; finalization pending");
        if (completion) completion (false);
        return;
    }
    juce::Component::SafePointer<MainComponent> self (this);

    if (engine.getRecorder().isRecording())
    {
        // Media finalization owns the recorder/player until its UI completion.
        // Keep session mutations guarded before capture publishes recording=false,
        // but let the engine own its worker lease and reader lifetimes.
        const bool resumeManualPlayback = manualPunchActive && ! rewind && engine.getPlayer().isPlaying();
        const auto resumeAt = engine.getPlayer().getPositionSamples();
        const bool previousBusy = sessionIoBusy.load();
        captureMetadataPending = true;
        punchResumePending = resumeManualPlayback;
        sessionIoBusy.store (true);
        const bool accepted = engine.stopRecordingAsync (
            [self, rewind, resumeManualPlayback, resumeAt, completion] (bool mediaOk)
            {
                if (self == nullptr) return;
                auto mediaError = localCaptureFinalizationError (self->engine);
                mediaOk = mediaOk && mediaError.isEmpty();
                // Two takes on one strip's number reopen as silence, and say which.
                if (const auto clashes = self->engine.getPlayer().loadClashes();
                    ! mediaOk && mediaError.isEmpty() && ! clashes.isEmpty())
                    mediaError = "Recording stopped, but the session did not reopen whole: " + clashes.joinIntoString ("; ");
                if (! mediaOk && mediaError.isEmpty())
                    mediaError = "Recording stopped, but media could not be finalized or reopened";
                if (rewind)
                {
                    self->engine.stopPlayback();
                    self->engine.getPlayer().rewind();
                }
                else if (resumeManualPlayback && mediaOk && self->punchResumePending)
                {
                    self->engine.getPlayer().setPositionSamples (resumeAt);
                    self->engine.startPlayback();
                }
                self->punchResumePending = false;
                self->saveFinalizedCaptureMetadata (mediaOk, std::move (mediaError), completion);
            });
        if (! accepted)
        {
            captureMetadataPending = false;
            punchResumePending = false;
            sessionIoBusy.store (previousBusy);
            lastCaptureFinalizationError = "Capture finalization was not accepted; check the recording state";
            showStatus (lastCaptureFinalizationError);
            // No callback is promised by a rejected engine request. Preserve
            // the stopped/failed outcome without running another STOP.
            if (completion) completion (false);
            return;
        }
        manualPunchActive = false;
        showStatus ("Recording stopped; finalization pending");
        return;
    }

    if (engine.isRecording() || captureSupervisor.isDaemonRecording())
    {
        stopDaemonCapture (rewind, std::move (completion));
        return;
    }
    const bool mediaOk = stopActiveCapture (rewind, false);
    // The banner already stands for a failed take; an idle STOP repeats nothing.
    if (completion) completion (mediaOk && lastCaptureFinalizationError.isEmpty());
}

std::optional<bool> MainComponent::handleRemoteTransport (
    zynforge::AudioEngine::RemoteTransportAction action, juce::String& error)
{
    if (sessionLocked)
    {
        error = "session is locked; unlock on the host";
        return false;
    }
    using A = zynforge::AudioEngine::RemoteTransportAction;
    if (action == A::TogglePlay || action == A::StartPlay || action == A::StopPlay)
    {
        if (captureMetadataPending || pendingMetadataSaves != 0)
        {
            // A stop while a punch's files close still means "don't roll on":
            // it cancels the post-roll or the punch-out's playback restart, as
            // STOP on the Mac does (onStopClicked), and the answer stays true
            // about the take: it is still being finalized.
            if (captureMetadataPending && action == A::StopPlay && (punchSessionActive || punchResumePending))
                onStopClicked();
            error = "session finalization or saving is pending";
            return false;
        }
        // A punch ends with STOP, which splices what it caught and stops the
        // transport. Stopping playback under it (a tablet's PLAY release, a
        // surface STOP or PLAY) cut a selection punch short and rolled on by
        // itself, and left a manual punch recording over the take with the
        // transport stopped and nothing lit to say so.
        const bool stopsPlayback = action == A::StopPlay || (action == A::TogglePlay && engine.isPlaying());
        const bool manualPunchRolling = manualPunchActive && engine.isRecording();
        if (stopsPlayback && (punchSessionActive || manualPunchRolling))
        {
            error = juce::String (punchSessionActive ? "a selection punch" : "a punch")
                  + " is running; STOP on the Mac ends it";
            showStatus ("Remote stop of playback refused -- " + error);
            return false;
        }
        // Rolling into the selected range in PUNCH mode opens a punch, and no
        // remote may start one.
        if (action != A::StopPlay && engine.isPunchModeOn() && ! engine.isPlaying())
        {
            error = "PUNCH mode is on; start playback on the host";
            showStatus ("Remote PLAY refused -- PUNCH mode is on");
            return false;
        }
        return std::nullopt;
    }

    const bool recording = engine.isRecording();
    if (action == A::StopAll || action == A::StopRecord
        || (action == A::ToggleRecord && recording))
    {
        if (! recording)
        {
            recordPressHeldAtMs = 0;
            if (captureMetadataPending)
            {
                // As above: no post-roll or playback restart after a remote STOP.
                if (punchSessionActive || punchResumePending) onStopClicked();
                error = "recording stopped; finalization pending";
                return false;
            }
            // A failed take stays reported, but it never holds up stopping
            // the playback that is rolling now.
            if (action == A::StopAll) onStopClicked();
            if (lastCaptureFinalizationError.isNotEmpty())
            { error = lastCaptureFinalizationError; return false; }
            return true;
        }
        // Every remote surface uses the same two-tap guard as the local STOP.
        // A first tap is not a successful stop and must not be ACKed as one.
        onStopClicked();
        if (engine.isRecording())
        {
            error = captureMetadataPending ? "recording stopping; finalization pending"
                  : stopArmedAtMs != 0     ? "STOP armed; send STOP again within 2 seconds"
                  : "capture stop or session finalization failed; check the host";
            return false;
        }
        if (captureMetadataPending)
        { error = "recording stopped; finalization pending"; return false; }
        if (lastCaptureFinalizationError.isNotEmpty())
        { error = lastCaptureFinalizationError; return false; }
        return true;
    }

    if (action == A::StartRecord || action == A::ToggleRecord)
    {
        // A helper take reads as recording until the helper answers STOP (its
        // status a moment longer), so a press while the last take was still
        // closing was ACKed as a start and nothing started (audit 2026-12-04
        // MAIN-01). Refused and said; never held, as the desk was told no take
        // started.
        const bool helperRolling = daemonModeActive() && captureSupervisor.isDaemonRecording();
        if ((recording || helperRolling) && (captureMetadataPending || captureSupervisor.isStopInFlight()))
        {
            error = "previous take still stopping; send RECORD again once it has closed";
            showRecordRefusal ("Remote RECORD refused -- the previous take is still stopping; "
                               "RECORD again once it has closed");
            return false;
        }
        if (recording) return true;
        if (useCaptureDaemon && ! captureSupervisor.isAttached())
        {
            error = "capture daemon is unavailable";
            showRecordRefusal ("Remote RECORD refused -- capture daemon is unavailable");
            return false;
        }
        // A daemon take this window has not adopted yet still rolls, and a
        // press there is a STOP, which a remote start must never turn into.
        if (helperRolling) return true;
        // During a punch's post-roll a RECORD press would end the punch.
        if (punchSessionActive)
        {
            error = "a punch is in progress on the host";
            // Pre-flight never ran, so nothing else puts this on screen
            // (audit 2026-12-04 NET-05).
            showRecordRefusal ("Remote RECORD refused -- a punch is in progress; STOP on the Mac ends it");
            return false;
        }

        const juce::ScopedValueSetter<bool> remoteStart (remoteStartInFlight, true);
        remotePunchRefused = false;
        remoteDeviceRefusal.clear();
        onRecordClicked();
        if (engine.isRecording()) return true;
        error = remotePunchRefused               ? "RECORD would punch into the take; clear the cursor or selection on the host"
              : remoteDeviceRefusal.isNotEmpty() ? remoteDeviceRefusal
              : pendingMetadataSaves != 0        ? "session finalization or saving is pending"
                                                 : "recording could not start; check the host pre-flight message";
        return false;
    }

    return std::nullopt;
}

void MainComponent::onLockToggled()
{
    sessionLocked = ! sessionLocked;
    applyLockState();
}

void MainComponent::applyLockState()
{
    engine.setControlsLocked (sessionLocked.load());
    const bool e = ! sessionLocked;

    deviceButton .setEnabled (e);
    backupButton .setEnabled (e);
    vscButton    .setEnabled (e);
    patchButton  .setEnabled (e);
    metersButton .setEnabled (e);
    // LOCK alone greys + CH. Its click refuses a take itself, and nothing turns
    // it back on at STOP: greyed here by an UNLOCK during a take, it stayed grey.
    addChannelButton.setEnabled (e);
    setlistBar.setEnabled (e);
    if (transportBar != nullptr) transportBar->setEnabled (e);
    if (masterStrip != nullptr) masterStrip->setEnabled (e);

    for (auto& s : strips) if (s != nullptr) s->setEnabled (e);
    if (editPage != nullptr)
    {
        editPage->setEnabled (e && (! sessionIoBusy.load() || pendingMetadataSaves != 0 || captureMetadataPending));
        // Rows and ruler take the mouse by hand, so disabling them is not enough.
        editPage->setReadOnlyWhileRecording (sessionLocked || engine.isRecording()
                                             || pendingMetadataSaves != 0 || captureMetadataPending);
        if (auto* tools = editPage->getEditToolsBar()) tools->setEnabled (e);
    }
    // Floating panels that change the mix or the patch lock with the rest.
    if (patchDialog != nullptr) patchDialog->setEnabled (e);
    if (deviceDialog != nullptr) deviceDialog->setEnabled (e);
    if (twinDialog != nullptr) twinDialog->setEnabled (e);
    // A click on a meter clears its clip evidence, which the report reads.
    if (metersDialog != nullptr) metersDialog->setEnabled (e);

    lockButton.setButtonText (sessionLocked ? "UNLOCK" : "LOCK");
    lockButton.setToggleState (sessionLocked, juce::dontSendNotification);
    showStatus (sessionLocked && recordPressHeldAtMs != 0
                    ? "LOCKED -- RECORD is held and starts as soon as this save finishes"
                : sessionLocked ? "LOCKED -- click UNLOCK to resume control"
                              : engine.isRecording()  ? "Recording"
                              : engine.isPlaying()    ? "Playing"
                                                      : "Idle");
}

// The header tab and the menu open the same one window. Only a tracked window
// is reached by LOCK and by the reaper that frees it after its close box.
void MainComponent::openPatchWindow()
{
    if (auto* w = patchDialog.getComponent()) { w->toFront (true); return; }
    patchDialog = zynforge::PatchPage::launch (engine);
    if (patchDialog != nullptr) patchDialog->setEnabled (! sessionLocked);
}

void MainComponent::openMetersWindow()
{
    if (auto* w = metersDialog.getComponent()) { w->toFront (true); return; }
    metersDialog = zynforge::Meterbridge::launch (engine);
    if (metersDialog != nullptr) metersDialog->setEnabled (! sessionLocked);
}

void MainComponent::forgetSessionUiState()
{
    lastCaptureFinalizationError.clear();
    recordRefusal.clear();
    recordPressHeldAtMs = 0;   // that press meant the session that just left
    deviceLossForgotten = deviceLossLatched;
    cues.clear();
    currentCueIndex = -1;
    setlistBar.setCues (cues, currentCueIndex);
    wasInsidePunch = false;
    analysisJobs.cancel();
}

void MainComponent::onVscClicked()
{
    // This repatches and saves every output, which setTrackLinkedRouting
    // refuses during a take for the same reason.
    if (engine.isRecording() || captureMetadataPending)
    { showStatus ("Virtual Soundcheck waits until the take has stopped"); return; }

    if (zynforge::vsc::hasSavedPatch (engine)) { restoreOutputPatch(); return; }

    const int strips = engine.getRecorder().getNumTracks();
    if (strips <= 0) { showStatus ("No strips to repatch"); return; }

    juce::Component::SafePointer<MainComponent> self (this);
    const auto repatch = [self, scope = questionScope()]
    {
        if (self == nullptr || ! self->stillInScope (scope)) return;
        if (self->engine.isRecording() || self->captureMetadataPending)
        { self->showStatus ("Virtual Soundcheck waits until the take has stopped"); return; }
        const auto before = self->beginMixerUndo();
        const int moved = zynforge::vsc::repatch (self->engine);
        self->commitMixerUndo ("Virtual Soundcheck", before);
        self->lastTrackCount = -1;
        self->showStatus ("Virtual Soundcheck -- " + self->vscReachText (moved));
    };
    if (confirmForTests) { confirmForTests (repatch); return; }
    const int silent = zynforge::vsc::stripsWithNoOutput (engine);
    const auto shared = zynforge::vsc::sharedOutputs (engine, true);
    askClosesForTake (
        juce::MessageBoxOptions()
            .withIconType (juce::MessageBoxIconType::QuestionIcon)
            .withTitle ("Virtual Soundcheck")
            .withMessage ("Repatch " + zynforge::counted (strips, "strip")
                          + " so each output matches its input? Playback then reaches the desk "
                            "on the live input channels.\n\n"
                          + (silent > 0 ? zynforge::counted (silent, "strip") + " will reach nothing: "
                                          "this device has no output for "
                                          + (silent == 1 ? "its input" : "their inputs") + ".\n\n"
                                        : juce::String())
                          + (shared.empty() ? juce::String()
                                            : zynforge::vsc::outputList (shared) + (shared.size() == 1 ? " gets" : " get")
                                              + " more than one strip, because those strips share an input: "
                                                "the desk hears them summed on that channel.\n\n")
                          + "The current output patch is kept. Press VSC ON to go back to it.")
            .withButton ("Repatch")
            .withButton ("Cancel"),
        [repatch] (int result) { if (result == 1) repatch(); });
}

void MainComponent::askClosesForTake (const juce::MessageBoxOptions& options, std::function<void (int)> answered)
{
    auto& lf = options.getAssociatedComponent() != nullptr ? options.getAssociatedComponent()->getLookAndFeel()
                                                           : juce::LookAndFeel::getDefaultLookAndFeel();
    auto* box = lf.createAlertWindow (options.getTitle(), options.getMessage(),
                                      options.getButtonText (0), options.getButtonText (1), options.getButtonText (2),
                                      options.getIconType(), options.getNumButtons(), options.getAssociatedComponent());
    if (! answered) answered = [] (int) {};
    if (box == nullptr) { answered (0); return; }
    zynforge::closesForTake (box);
    box->enterModalState (true, juce::ModalCallbackFunction::create (std::move (answered)), true);
}

// What a soundcheck patch reaches, in one sentence for the status line.
juce::String MainComponent::vscReachText (int moved)
{
    const int silent = zynforge::vsc::stripsWithNoOutput (engine);
    if (silent == 0) return zynforge::counted (moved, "strip") + " repatched: outputs now match inputs";
    return zynforge::counted (moved, "strip") + " repatched, but " + zynforge::counted (silent, "strip")
         + " reach nothing: this device has no output for "
         + (silent == 1 ? "its input" : "their inputs");
}

void MainComponent::restoreOutputPatch()
{
    juce::Component::SafePointer<MainComponent> self (this);
    const auto restore = [self, scope = questionScope()]
    {
        if (self == nullptr || ! self->stillInScope (scope)) return;
        if (self->engine.isRecording() || self->captureMetadataPending)
        { self->showStatus ("Restoring outputs waits until the take has stopped"); return; }
        const auto before = self->beginMixerUndo();
        const int moved = zynforge::vsc::restore (self->engine);
        self->commitMixerUndo ("Restore Outputs", before);
        self->lastTrackCount = -1;
        self->showStatus ("Outputs restored on " + zynforge::counted (moved, "strip"));
    };
    if (confirmForTests) { confirmForTests (restore); return; }
    askClosesForTake (
        juce::MessageBoxOptions()
            .withIconType (juce::MessageBoxIconType::QuestionIcon)
            .withTitle ("Restore Outputs")
            .withMessage ("Put every output back to the patch from before Virtual Soundcheck? "
                          "Playback stops reaching the desk on the input channels.")
            .withButton ("Restore")
            .withButton ("Cancel"),
        [restore] (int result) { if (result == 1) restore(); });
}

void MainComponent::onBackupClicked()
{
    if (engine.isRecording() || sessionIoBusy.load())
    {
        showStatus (engine.isRecording() ? "Stop recording to change the backup folder"
                                         : "Wait for the session operation to finish");
        return;
    }

    juce::Component::SafePointer<MainComponent> self (this);
    zynforge::BackupMirrorDialog::launch (engine, {
        [self] (const juce::String& refusal)
        {
            if (self != nullptr) self->showStatus (refusal);
        },
        [self] (const juce::File& dir) { return self != nullptr && self->applyBackupFolder (dir); },
        // Applied: the drives are the open session's, or the next one's when
        // none is open (owner, 2026-12-05).
        [self] { if (self != nullptr) self->ownCopyDrives (self->engine.getActiveSessionDir()); } });
}

bool MainComponent::applyBackupFolder (const juce::File& dir)
{
    // The dialog can close after a take started behind it.
    if (! engine.setBackupDirectory (dir))
    {
        showStatus ("Backup folder not changed -- a take is rolling or finalizing");
        return false;
    }
    // The dialog sets the mirrors first, so these are the ones that copy now.
    const auto mirrors = (int) engine.getMirrors().size();
    showStatus (dir != juce::File() ? "Backup folder -> " + dir.getFileName()
                : mirrors == 0      ? juce::String ("Backup off -- takes are written to the session's drive only")
                : mirrors == 1      ? juce::String ("Backup off -- the mirror drive still copies the takes")
                                    : "Backup off -- " + juce::String (mirrors) + " mirror drives still copy the takes");
    return true;
}

void MainComponent::showStatus (const juce::String& msg)
{
    statusLabel.setText (msg, juce::dontSendNotification);
    // Also surface the message as a non-modal toast so the engineer
    // catches feedback even when their eyes are on the strips, not the
    // footer. Pick the Kind from the message tone, by severity:
    //   Error   (red)   -- hard failures the engineer MUST act on
    //                      (disk full / out of space, device lost,
    //                      could-not-write, generic "error").
    //   Warning (amber) -- recoverable / confirm-again prompts.
    //   Info    (grey)  -- neutral feedback.
    if (msg.isNotEmpty())
    {
        // The live-warning strings ("! SAMPLE-RATE MISMATCH", "! PRIMARY WRITE
        // FAILED", ...) all start with '!', and several hard failures used
        // wording none of the old substrings matched -- "Recording blocked ...",
        // "Export INCOMPLETE", "PARTIAL capture NOT saved" all rendered as
        // neutral grey Info, which is exactly backwards for the messages the
        // engineer most needs to catch mid-show.
        const bool bang     = msg.trimStart().startsWithChar ('!');
        const bool hardFail = bang
                           || msg.containsIgnoreCase ("error")
                           || msg.containsIgnoreCase ("disk full")
                           || msg.containsIgnoreCase ("out of space")
                           || msg.containsIgnoreCase ("device lost")
                           || msg.containsIgnoreCase ("lost the audio")
                           || msg.containsIgnoreCase ("could not")
                           || msg.containsIgnoreCase ("couldn't")
                           || msg.containsIgnoreCase ("unable to")
                           || msg.containsIgnoreCase ("blocked")
                           || msg.containsIgnoreCase ("failed")
                           || msg.containsIgnoreCase ("incomplete")
                           || msg.containsIgnoreCase ("not saved");
        const bool warn     = msg.containsIgnoreCase ("can't")
                           || msg.containsIgnoreCase ("fail")
                           || msg.containsIgnoreCase ("mismatch")
                           || msg.containsIgnoreCase ("timed out")
                           || msg.containsIgnoreCase ("partial")
                           || msg.containsIgnoreCase ("stop record");
        const auto kind = hardFail ? Toast::Kind::Error
                        : warn     ? Toast::Kind::Warning
                                   : Toast::Kind::Info;
        toast.show (msg, kind);
    }
}



void MainComponent::removeLastCapture()
{
    if (sessionIoBusy.load()) { showStatus ("Wait for the session file operation to finish"); return; }
    if (engine.isRecording()) { showStatus ("Stop recording before removing a capture"); return; }
    // The recorded capture, never a guess from folder dates: an older session
    // that was only opened looks newest, and a capture can live anywhere.
    const auto target = engine.getLastCapture();
    if (target == juce::File())
    {
        showStatus ("No recorded capture to remove -- it has been removed or moved, or nothing was recorded");
        return;
    }
    if (sessionIoBusy.load()) { showStatus ("Wait for the session operation to finish"); return; }
    // Nothing is reserved while the question is up: a desk or twin RECORD must
    // still start, and Quit must not wait on it. A take that starts closes it
    // (as Cancel). The answer is checked against the capture it asked about,
    // and deleteCaptureSession refuses under a take or a session job.
    auto* aw = new juce::AlertWindow ("Remove last capture?", lastCapturePrompt (target),
                                      juce::MessageBoxIconType::NoIcon, this);
    aw->setLookAndFeel (&laf);
    aw->addButton ("Move to Trash", 1);
    aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    zynforge::closesForTake (aw);
    juce::Component::SafePointer<MainComponent> self (this);
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([self, aw, target] (int result)
    {
        std::unique_ptr<juce::AlertWindow> dispose (aw);
        if (self == nullptr || result != 1) return;
        if (self->engine.getLastCapture() != target)
        {
            self->showStatus ("The last capture changed while that question was open -- nothing was removed");
            return;
        }
        self->deleteCaptureSession (target);
    }), false);
}

juce::File MainComponent::testTrashFolder()
{
    return juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("zynforge-test-trash");
}

juce::String MainComponent::lastCapturePrompt (const juce::File& target)
{
    return "Move the whole session \"" + target.getFileName() + "\" to the Trash?\n\n"
         + target.getFullPathName() + "\n\nThis is the session the last take was recorded into.";
}

bool MainComponent::deleteCaptureSession (const juce::File& target)
{
    if (engine.isRecording() || sessionIoBusy.load() || helperHoldsSession (target))
    { showStatus ("Stop recording and finish session operations before removing a capture"); return false; }
    const bool deletingActive = target == engine.getActiveSessionDir();
    const auto moveToTrash = [&target]
    {
        if (! zynforge::isolatedSettings.load()) return target.moveToTrash();
        const auto slot = testTrashFolder().getChildFile (juce::Uuid().toString());
        return slot.createDirectory().wasOk() && target.moveFileTo (slot.getChildFile (target.getFileName()));
    };
    if (! zynforge::MultitrackRecorder::removeSessionAfterCancellingReports (target, moveToTrash))
    { showStatus ("Couldn't move that folder to the Trash; nothing was removed"); return false; }
    // Forget it, so a second press finds nothing rather than an older session.
    engine.forgetLastCapture();
    if (deletingActive)
    {
        condemnAllStrips();
        engine.clearSessionState();
        forgetSessionUiState();
        engine.setStripCount (0);
        lastTrackCount = -1;
        undoManager.clearUndoHistory();
        updateTransportLabels(); explicitDocumentOpened = false; showStartupWelcome();
    }
    showStatus ("Moved to the Trash: " + target.getFileName());
    return true;
}


void MainComponent::confirmAndQuit()
{
    // File > Quit refuses under LOCK; the close box and Cmd+Q come straight
    // here, and Return on the dialog below would end a locked take.
    if (sessionLocked)
    { showStatus ("LOCKED -- click UNLOCK before quitting"); return; }
    if (pendingMetadataSaves != 0 || captureMetadataPending)
    { showStatus ("Session saving is still finishing -- quit again after completion"); return; }
    // A take its device ended is closed on the STOP worker, and quitting now
    // would wait for every file on this thread, with the take's own save lost.
    if (engine.isCaptureFinalizing())
    { showStatus ("The take is still closing its files -- quit again when it has finished"); return; }
    // A Save As / Move / Handoff question waiting for an answer is answered
    // Cancel, and the Quit goes on (SES-05). A running job is asked to stop.
    if (sessionIoBusy.load() && (! dropContinuePrompt ("Quit was chosen while it waited for an answer")
                                 || sessionIoBusy.load()))
    {
        sessionJobs.cancel();
        showStatus ("Cancelling session file operation -- quit again when it finishes");
        return;
    }
    // The dialog has to tell the truth about a lost daemon, so look first.
    if (lostDaemonTakeUnknown() && resolveLostDaemon() == LostDaemon::gone)
    {
        endDaemonTake (kDaemonGoneMidTake, false, {});
        return;
    }
    const bool recording = engine.isRecording() || captureSupervisor.isDaemonRecording();
    const auto activeDir = engine.getActiveSessionDir();
    const bool hasActiveSession = engine.hasSessionFolder() && engine.mixerBelongsTo (activeDir);

    // Recording in progress is its own conversation -- two buttons,
    // primary "Stop & Quit" / Cancel. No Save question because the
    // engineer is mid-take and saving doesn't make sense yet.
    // Explicit addButton return values -- MessageBoxOptions' index-based
    // result mapping is unreliable across platforms (see the three-button
    // dialog below), which made the bare "Quit" button do nothing.
    if (lostDaemonTakeUnknown())
    {
        constexpr int kQuit = 1, kCancel = 2;
        auto* aw = new juce::AlertWindow ("Capture daemon is not answering",
                                          "A take may still be rolling in the capture daemon, and it cannot be "
                                          "stopped from here. Quitting does not stop it.",
                                          juce::MessageBoxIconType::WarningIcon, this);
        aw->setLookAndFeel (&laf);
        aw->addButton ("Quit, Leave It Rolling", kQuit);
        aw->addButton ("Cancel", kCancel, juce::KeyPress (juce::KeyPress::escapeKey));
        juce::Component::SafePointer<MainComponent> self (this);
        // modal-over-take-ok: this is the way out of a take the window cannot stop.
        aw->enterModalState (true, juce::ModalCallbackFunction::create ([self, aw] (int result)
        {
            std::unique_ptr<juce::AlertWindow> dispose (aw);
            if (result != kQuit || self == nullptr) return;
            self->leaveLostDaemon();
            if (auto* app = juce::JUCEApplication::getInstance()) app->quit();
        }), false);
        return;
    }
    if (recording)
    {
        constexpr int kStopQuit = 1, kCancel = 2;
        auto* aw = new juce::AlertWindow ("Recording is still rolling",
                                          "A recording is in progress.\n"
                                          "Stop the recording cleanly and quit?",
                                          juce::MessageBoxIconType::WarningIcon, this);   // -> forge-mark badge (LAF)
        aw->setLookAndFeel (&laf);   // grey ZynForge chrome, not JUCE default
        aw->addButton ("Stop & Quit", kStopQuit, juce::KeyPress (juce::KeyPress::returnKey));
        aw->addButton ("Cancel",      kCancel,   juce::KeyPress (juce::KeyPress::escapeKey));
        juce::Component::SafePointer<MainComponent> self (this);
        // modal-over-take-ok: Stop & Quit is the take's own way out.
        aw->enterModalState (true,
            juce::ModalCallbackFunction::create ([self, aw, activeDir] (int result)
            {
                std::unique_ptr<juce::AlertWindow> dispose (aw);
                if (result == kCancel || self == nullptr) return; // stay in app
                self->stopActiveCaptureAsync (false, [self] (bool ok)
                {
                    if (! ok || self == nullptr) return;
                    if (auto* app = juce::JUCEApplication::getInstance()) app->quit();
                });
            }),
            false);
        return;
    }

    if (sessionFolderIsMissing())
    {
        juce::Component::SafePointer<MainComponent> self (this);
        offerLeaveMissingSession ("Quit Without Saving", [self]
        {
            if (self == nullptr) return;
            // A remote RECORD may have started behind this dialog; that take
            // gets the proper Stop & Quit, not a bare teardown.
            if (self->engine.isRecording() || self->captureSupervisor.isDaemonRecording())
            {
                self->confirmAndQuit();
                return;
            }
            if (auto* app = juce::JUCEApplication::getInstance()) app->quit();
        });
        return;
    }

    // No active session -- nothing to save. Two buttons.
    if (! hasActiveSession)
    {
        constexpr int kQuit = 1, kCancel = 2;
        auto* aw = new juce::AlertWindow ("Quit ZynForge Recording?",
                                          "No active session. Any unsaved app state will be lost.",
                                          juce::MessageBoxIconType::QuestionIcon, this);   // -> forge-mark badge (LAF)
        aw->setLookAndFeel (&laf);   // grey ZynForge chrome, not JUCE default
        aw->addButton ("Quit",   kQuit,   juce::KeyPress (juce::KeyPress::returnKey));
        aw->addButton ("Cancel", kCancel, juce::KeyPress (juce::KeyPress::escapeKey));
        zynforge::closesForTake (aw);   // a take behind it closes it with 0: stay
        juce::Component::SafePointer<MainComponent> self (this);
        aw->enterModalState (true,
            juce::ModalCallbackFunction::create ([aw, self] (int result)
            {
                std::unique_ptr<juce::AlertWindow> dispose (aw);
                if (result != kQuit) return;         // Cancel, or closed for a take: stay in app
                // A remote RECORD may have started behind this dialog; that
                // take gets the proper Stop & Quit, not a bare teardown.
                if (self != nullptr
                    && (self->engine.isRecording() || self->engine.isCaptureFinalizing()
                        || self->captureSupervisor.isDaemonRecording()))
                {
                    self->confirmAndQuit();
                    return;
                }
                if (auto* app = juce::JUCEApplication::getInstance())
                    app->quit();
            }),
            false);
        return;
    }

    // Pro Tools-style three-button save-on-quit dialog. Button order
    // matches the Pro Tools convention the engineer expects:
    //   [Don't Save]  [Cancel]  [Save]
    //
    // Using AlertWindow::addButton with explicit return values is
    // critical here. MessageBoxOptions' index-based return mapping
    // proved unreliable -- in earlier builds Cancel was triggering
    // 'Don't Save' behaviour and vice versa because juce::AlertWindow
    // doesn't number index-added buttons the way the docs suggest on
    // every platform. Explicit IDs leave no room for confusion.
    constexpr int kDontSave = 1;
    constexpr int kCancel   = 2;
    constexpr int kSave     = 3;

    auto* aw = new juce::AlertWindow ("Save changes to \"" + activeDir.getFileName()
                                       + "\" before closing?",
                                      "Your session state, take history, cues and "
                                      "markers will be written to the session folder.",
                                      juce::MessageBoxIconType::QuestionIcon,   // -> forge-mark badge (LAF)
                                      this);
    aw->setLookAndFeel (&laf);   // grey ZynForge chrome, not JUCE default
    aw->addButton ("Don't Save", kDontSave);
    aw->addButton ("Cancel",     kCancel, juce::KeyPress (juce::KeyPress::escapeKey));
    aw->addButton ("Save",       kSave,   juce::KeyPress (juce::KeyPress::returnKey));
    zynforge::closesForTake (aw);   // a take behind it closes it with 0, as Cancel

    juce::Component::SafePointer<MainComponent> self (this);
    aw->enterModalState (true,
        juce::ModalCallbackFunction::create ([self, aw, activeDir] (int result)
        {
            std::unique_ptr<juce::AlertWindow> dispose (aw);

            if ((result != kSave && result != kDontSave) || self == nullptr)
                return;                              // abort the quit, stay in app

            if (self->pendingMetadataSaves != 0 || self->engine.isRecording() || self->engine.isCaptureFinalizing())
            { self->showStatus ("Quit cancelled -- recording or saving began while the dialog was open"); return; }
            if (result == kSave)
            {
                self->metadataContinuationReserved = true;
                self->setEnabled (false);
                self->enqueueMetadataSave (activeDir, {}, [self] (bool ok)
                {
                    if (self == nullptr) return;
                    self->metadataContinuationReserved = false;
                    self->setEnabled (true);
                    if (ok)
                        if (auto* app = juce::JUCEApplication::getInstance()) app->quit();
                });
                return;
            }
            if (result == kDontSave)
                if (auto* app = juce::JUCEApplication::getInstance()) app->quit();
        }),
        false);
}

static juce::String checklistFormatName (zynforge::CaptureFormat format)
{
    using F = zynforge::CaptureFormat;
    return format == F::Wav24       ? "WAV/24"
         : format == F::Wav16       ? "WAV/16"
         : format == F::Wav32Float  ? "WAV/32f"
         : format == F::Aiff24      ? "AIFF/24"
         : format == F::Aiff16      ? "AIFF/16"
         : format == F::Aiff32Float ? "AIFF/32f"
         : format == F::Flac24      ? "FLAC/24"
         : format == F::Flac16      ? "FLAC/16"
                                    : "?";
}

juce::String MainComponent::backupChecklistRow (bool onSessionDrive, bool driveMissing)
{
    const auto backupDir = engine.getRecorder().getBackupDirectory();
    const bool backupConfigured = backupDir.getFullPathName().isNotEmpty();
    const bool backupWriterActive = captureSupervisor.isDaemonRecording()
                                      ? captureSupervisor.lastStatus().backupActive
                                      : engine.getRecorder().isBackupActive();
    const bool backupWritable = ! engine.isRecording() && backupConfigured
                                  && zynforge::preflight::withinTime (zynforge::preflight::kDriveWaitMs,
                                         [backupDir, stall = preflightStallForTests]
                                         {
                                             if (stall) stall();
                                             return zynforge::preflight::volumeWritable (backupDir);
                                         }).value_or (false);
    using BackupState = zynforge::preflight::RedundancyReadiness;
    const auto backupState = zynforge::preflight::redundancyReadiness (
        engine.isRecording(), backupConfigured, backupWritable, backupWriterActive);
    const auto format = checklistFormatName (engine.getRecorder().getBackupCaptureFormat());
    // Writable, but on the session's own drive: one failure takes both copies.
    const bool shared = onSessionDrive && backupState == BackupState::ConfiguredWritable;
    juce::String row;
    row << (shared ? "[!]  "
            : backupState == BackupState::Active
              || backupState == BackupState::ConfiguredWritable ? "[OK]  " : "[X]  ")
        << "Backup:      ";
    if (backupState == BackupState::NotConfigured) row << "not configured";
    else if (shared)
        row << backupDir.getFullPathName() << " (writable, but on the same drive as the session -- not an independent copy, "
            << format << ")";
    else if (backupState == BackupState::ConfiguredWritable)
        row << backupDir.getFullPathName() << " (configured + writable, " << format << ")";
    else if (backupState == BackupState::ConfiguredUnavailable)
        row << backupDir.getFullPathName() << (driveMissing ? " (drive not connected, " : " (NOT writable / missing, ")
            << format << ")";
    else if (backupState == BackupState::Active) row << "writer active (" << format << ")";
    else row << "configured but NOT WRITING (" << format << ")";
    return row;
}

// A desk nobody has read and one that can't be read are not a clean bill of
// health, so only a patch the desk confirmed gets the tick.
zynforge::PreflightRow MainComponent::deskPatchRow() const
{
    using Row = zynforge::PreflightRow;
    return { consoleLink.isOnSoundcheckPatch() ? Row::Status::warning
           : consoleLink.getPatch() == zynforge::ConsoleLink::Patch::Stage ? Row::Status::ok
                                                                           : Row::Status::info,
             "Desk patch", consoleLink.deskPatchText() };
}

zynforge::PreflightRow MainComponent::deskLinkRow() const
{
    using Row = zynforge::PreflightRow;
    using Health = zynforge::ConsoleLink::Health;
    if (! consoleLink.isConnected() && consoleLink.wasLinkLost())
        return { Row::Status::warning, "Desk link",
                 "lost -- " + consoleLink.getLostHost() + " stopped answering; reconnect from the Console menu" };
    const auto health = consoleLink.getHealth();
    // A dialect nobody has verified may never answer its probe, and a warning
    // that is always up on that rig teaches the engineer to skip this list.
    const bool unverified = health == Health::NotAnswered && ! consoleLink.getProfile().dialectTrusted;
    return { health == Health::Answering ? Row::Status::ok
           : health == Health::CannotTell || unverified ? Row::Status::info
                                                        : Row::Status::warning,
             "Desk link", consoleLink.healthText() };
}

void MainComponent::showPreflightChecklist()
{
    // Every check below goes to the drives, from this thread.
    if (engine.isTakeOnDisk())
    {
        showStatus ("Pre-flight reads the drives -- run it before the take or after STOP");
        return;
    }
    auto* device = engine.getDeviceManager().getCurrentAudioDevice();
    const int numInputs  = device != nullptr
        ? device->getActiveInputChannels().countNumberOfSetBits()  : 0;
    const int numOutputs = device != nullptr
        ? device->getActiveOutputChannels().countNumberOfSetBits() : 0;
    const double sr      = device != nullptr ? device->getCurrentSampleRate()      : 0.0;
    const int blockSize  = device != nullptr ? device->getCurrentBufferSizeSamples() : 0;

    const int total = engine.getRecorder().getNumTracks();
    int armed = 0;
    for (int i = 0; i < total; ++i)
        if (engine.getRecorder().getTrack (i).armed.load (std::memory_order_relaxed)) ++armed;

    using zynforge::preflight::withinTime;
    using zynforge::preflight::kDriveWaitMs;
    const auto sess   = engine.getActiveSessionDir();
    const auto sessionState = withinTime (kDriveWaitMs, [sess] { return sess.isDirectory(); });
    const bool hasSes = sessionState.value_or (false);
    // A session open with its folder gone, its drive pulled, is not "no
    // session": the way out is to reconnect the drive, not a new session.
    const bool sessionMissing = ! hasSes && sessionState.has_value() && engine.mixerBelongsTo (sess);
    // With no session open, where the next one is made: the chosen folder even
    // with its drive unplugged, never the ~/Music that stands in for it.
    const auto root   = hasSes || sessionMissing ? sess.getParentDirectory() : zynforge::newSessionsRoot (engine);
    // A folder not made yet (the first RECORD makes it) reads from the nearest
    // folder above it, on the drive it will be made on. Only a drive that is
    // not plugged in reads as nothing.
    const auto freeBytes = withinTime (kDriveWaitMs, [root]
    {
        if (zynforge::folderDriveMissing (root)) return juce::int64 (0);
        auto existing = root;
        while (! existing.exists() && existing.getParentDirectory() != existing)
            existing = existing.getParentDirectory();
        return existing.getBytesFreeOnVolume();
    });
    const double freeGB = bytesToGB (freeBytes.value_or (0));
    // Every drive the record-time estimate stats from this thread -- the
    // session's, the backup's and each mirror's -- is asked first, in one wait
    // with a limit. The volume ids it brings back say which copies share the
    // session's drive, where a second copy is no second copy at all. A drive
    // that is not plugged in reads as the volume /Volumes is on, the boot disk,
    // so it gets no id and is said as what it is.
    const auto backupFolder = engine.getRecorder().getBackupDirectory();
    const auto mirrors = engine.getMirrors();
    std::vector<juce::File> drives { hasSes || sessionMissing ? sess : root, backupFolder };
    for (const auto& m : mirrors) drives.push_back (m.root);
    struct DriveRead { juce::uint64 volume { 0 }; bool missing { false }; };
    const auto volumes = withinTime (kDriveWaitMs, [drives, stall = preflightStallForTests]
    {
        if (stall) stall();
        std::vector<DriveRead> reads;
        for (const auto& drive : drives)
        {
            DriveRead read;
            read.missing = zynforge::folderDriveMissing (drive);
            if (! read.missing && drive.getFullPathName().isNotEmpty())
                read.volume = zynforge::VolumeProbe::readVolume (drive).volumeId;
            reads.push_back (read);
        }
        return reads;
    });
    const auto onSessionDrive = [&volumes] (size_t index)
    {
        return volumes.has_value() && index < volumes->size() && (*volumes)[0].volume != 0
            && (*volumes)[index].volume == (*volumes)[0].volume;
    };
    const auto driveMissing = [&volumes] (size_t index)
    {
        return volumes.has_value() && index < volumes->size() && (*volumes)[index].missing;
    };
    const bool estimateAnswers = sessionState.has_value() && freeBytes.has_value() && volumes.has_value();
    const auto fmt    = engine.getRecorder().getCaptureFormat();
    const auto fmtStr = checklistFormatName (fmt);

    // Headroom at the active configuration, by the rule RECORD refuses on, so
    // this list can never call a disk fine that RECORD then turns away.
    const auto wantBytes = recordHeadroomBytes (sr, juce::jmax (1, armed), fmt);
    // The clock's own estimate when there is one, so the two can't disagree.
    // It stats every drive from this thread, so only once they have answered.
    if (estimateAnswers)
    {
        engine.refreshDiskMinutesRemaining();
        idleEstimateFor = idleEstimateKey();
    }
    const int estimated = engine.getEstimatedMinutesRemaining();
    const double headroomMinutes = estimated > 0 ? (double) estimated
                                 : wantBytes > 0 ? (freeGB * 1.0e9 / (double) wantBytes) * 30.0 : 0.0;

    using Row = zynforge::PreflightRow;
    auto chk = [] (bool ok, bool warn = false)
    {
        return ok ? Row::Status::ok : warn ? Row::Status::warning : Row::Status::failed;
    };

    std::vector<Row> rows;
    const auto deviceState = engine.getDeviceState();
    const auto wrongDevice = zynforge::devicechoice::wrongDeviceLine (deviceState);
    rows.push_back ({ chk (device != nullptr && wrongDevice.isEmpty(), device != nullptr), "Audio device",
                      wrongDevice.isNotEmpty() ? wrongDevice
                          : device != nullptr ? deviceState.active : juce::String ("(none)") });
    rows.push_back ({ chk (sr > 0.0), "Sample rate",
                      juce::String ((int) sr) + " Hz, buffer " + juce::String (blockSize) + " samples" });
    rows.push_back ({ chk (numInputs > 0),  "Inputs",  juce::String (numInputs) + " active" });
    rows.push_back ({ chk (numOutputs > 0), "Outputs", juce::String (numOutputs) + " active" });
    rows.push_back ({ chk (total > 0), "Channel strips", juce::String (total) });
    rows.push_back ({ chk (armed > 0), "Armed for record", juce::String (armed) + " / " + juce::String (total) });
    rows.push_back ({ chk (hasSes), "Active session", hasSes                     ? sess.getFileName()
                                                    : sessionMissing           ? "folder missing: " + sess.getFullPathName()
                                                                                     + " -- reconnect its drive"
                                                    : sessionState.has_value() ? juce::String ("(none)")
                                                                               : juce::String ("drive not answering") });
    rows.push_back ({ cues.empty() ? Row::Status::info : Row::Status::ok, "Setlist cues",
                      cues.empty() ? juce::String ("none (optional)") : juce::String ((int) cues.size()) });
    rows.push_back ({ chk (preflightDiskOk (freeGB, wantBytes, armed), freeGB > 1.0), "Disk free",
                      driveMissing (0) ? "drive not connected: " + root.getFullPathName()
                                       : juce::String (freeGB, 1) + " GB (" + recordTimeText (headroomMinutes * 60.0)
                                             + " at " + fmtStr + ")" });
    rows.push_back ({ chk (! engine.isRecording()), "Status",
                      engine.isRecording() ? juce::String ("RECORDING ROLLING")
                                           : engine.getPlayer().isPlaying() ? juce::String ("Playing back")
                                                                            : juce::String ("Idle") });
    rows.push_back (Row::fromLine (backupChecklistRow (onSessionDrive (1), driveMissing (1))));
    if (consoleLink.isConnected() || consoleLink.wasLinkLost())
        rows.push_back (deskLinkRow());
    if (consoleLink.isConnected() || consoleLink.isOnSoundcheckPatch())
        rows.push_back (deskPatchRow());
    if (zynforge::vsc::hasSavedPatch (engine))
    {
        const int silent = zynforge::vsc::stripsWithNoOutput (engine);
        const auto shared = zynforge::vsc::sharedOutputs (engine, false);
        rows.push_back ({ Row::Status::warning, "Output patch",
                          "on Virtual Soundcheck" + (silent > 0 ? ", " + zynforge::counted (silent, "strip")
                                                                  + " with no output on this device"
                                                                : juce::String())
                              + (shared.empty() ? juce::String()
                                                : ", " + zynforge::vsc::outputList (shared)
                                                  + (shared.size() == 1 ? " carries" : " carry")
                                                  + " more than one strip, summed at the desk") });
    }

    if (device != nullptr)
    {
        const auto input = engine.getDeviceManager().getAudioDeviceSetup().inputDeviceName;
        const auto dn = input.isNotEmpty() ? input : device->getName();
        if (dn.containsIgnoreCase ("Dante") || dn.containsIgnoreCase ("DVS"))
            rows.push_back ({ Row::Status::ok, "Dante network", "active (" + dn + ")" });
    }

    // ── Measured probes (not just configuration snapshots) ─────────────

    // CPU headroom: the real CoreAudio callback load right now.
    const float cpuPct = engine.getAudioLoadPct();
    rows.push_back ({ chk (cpuPct < 50.0f, cpuPct < 80.0f), "CPU (audio callback)", juce::String (cpuPct, 1) + " %" });

    // Session SR vs device SR -- a mismatched virtual soundcheck plays
    // at the wrong pitch/speed, and RECORD refuses it. The rate RECORD checks,
    // before the first take too: that one used to pass here, then be refused.
    if (sr > 0.0)
    {
        const double sessionSr = recordGuardSampleRate();
        const bool matches = std::abs (sessionSr - sr) < 1.0;
        rows.push_back ({ chk (matches), "Session SR matches device",
                          juce::String ((int) sessionSr) + " Hz"
                              + (matches ? juce::String() : ", device at " + juce::String ((int) sr) + " Hz -- RECORD refuses") });
    }

    // Asked on the probe's own thread: a stalled driver costs this checklist
    // the wait below, and then reads as "not available".
    constexpr int kClockReadWaitMs = 250;
    rows.push_back (Row::fromLine (zynforge::clocksource::preflightRow (engine.readClockSource (kClockReadWaitMs))));

    // Signal presence on armed channels (peaks are live at line check).
    if (armed > 0)
    {
        int withSignal = 0;
        for (int i = 0; i < total; ++i)
        {
            auto& t = engine.getRecorder().getTrack (i);
            if (t.armed.load (std::memory_order_relaxed)
                && t.peak.load (std::memory_order_relaxed) > 0.001f)   // > -60 dBFS
                ++withSignal;
        }
        rows.push_back ({ chk (withSignal == armed, withSignal > 0), "Signal on armed inputs",
                          juce::String (withSignal) + " / " + juce::String (armed) });
    }

    // Measured write speed of the session volume vs what the armed
    // configuration demands (uncompressed worst case, with 1.5x margin
    // for filesystem jitter mid-show).
    const double needMBps = zynforge::preflight::requiredWriteMBps (sr, juce::jmax (1, armed),
                                                                    captureBytesPerSample (fmt));
    const auto needText = juce::String (needMBps, 1) + " MB/s for " + juce::String (juce::jmax (1, armed)) + " ch";
    if (engine.isRecording())
    {
        // NEVER probe mid-take. measureWriteSpeedMBps writes 16 MB
        // synchronously, on the message thread, into the volume the take is
        // streaming to -- it steals write bandwidth from the capture (a real
        // dropout risk) and freezes the UI for the duration. Pre-flight is a
        // pre-show tool; while rolling we report the requirement only.
        rows.push_back ({ Row::Status::warning, "Disk write speed",
                          "not measured while recording (the probe would write 16 MB to the take's volume), need " + needText });
    }
    else if (hasSes || (! sessionMissing && root.isDirectory()))
    {
        const auto speedDir = hasSes ? sess : root;
        const auto measured = withinTime (zynforge::preflight::kSpeedTestWaitMs, [speedDir]
                                          { return zynforge::preflight::measureWriteSpeedMBps (speedDir); });
        const double gotMBps = measured.value_or (-1.0);
        rows.push_back ({ chk (gotMBps > needMBps * 1.5, gotMBps > needMBps), "Disk write speed (measured)",
                          measured.has_value() ? juce::String (juce::roundToInt (gotMBps)) + " MB/s (need " + needText + ")"
                                               : "did not finish in time (need " + needText + ")" });
        if (const int preRoll = engine.getRecorder().getPreRollSeconds(); preRoll > 0 && measured.has_value())
            rows.push_back (zynforge::preRollRow (preRoll, engine.getRecorder().preRollSecondsThatFit(), gotMBps, needMBps));
    }
    else
    {
        // Never left out without a word: the probe writes into the folder,
        // and there is none to write into.
        rows.push_back ({ Row::Status::warning, "Disk write speed",
                          (sessionMissing   ? juce::String ("not measured -- the session folder is missing")
                           : driveMissing (0) ? juce::String ("not measured -- the drive is not connected")
                                              : "not measured -- " + root.getFullPathName() + " is made at the first RECORD")
                              + ", need " + needText });
    }

    // Every configured mirror drive: mounted AND actually writable.
    for (size_t mirrorIndex = 0; mirrorIndex < mirrors.size(); ++mirrorIndex)
    {
        const auto& m = mirrors[mirrorIndex];
        const auto item = "Mirror " + m.root.getFullPathName();
        if (engine.isRecording())
        {
            rows.push_back ({ Row::Status::warning, item, "write probe skipped while recording" });
        }
        else
        {
            const auto answer = withinTime (kDriveWaitMs, [root = m.root, stall = preflightStallForTests]
            {
                if (stall) stall();
                return zynforge::preflight::volumeWritable (root);
            });
            const bool w = answer.value_or (false);
            const bool shared = w && onSessionDrive (2 + mirrorIndex);
            rows.push_back ({ shared ? Row::Status::warning : chk (w), item,
                              shared ? juce::String ("writable, but on the same drive as the session -- not an independent copy")
                              : w ? juce::String ("writable")
                              : driveMissing (2 + mirrorIndex) ? juce::String ("drive not connected")
                              : answer.has_value() ? juce::String ("NOT writable / missing")
                                                   : juce::String ("drive not answering") });
        }
    }

    // Each problem gets the one control that deals with it.
    juce::Component::SafePointer<MainComponent> self (this);
    const auto run = [self] (std::function<void (MainComponent&)> action) -> std::function<void()>
    {
        return [self, action] { if (self != nullptr) action (*self.getComponent()); };
    };
    const auto offer = [&rows] (const std::function<bool (const juce::String&)>& matches,
                                const char* label, std::function<void()> action)
    {
        for (auto& row : rows)
            if (row.isProblem() && matches (row.item)) { row.fixLabel = label; row.fix = action; }
    };
    const auto named = [] (std::initializer_list<const char*> items)
    {
        return [list = juce::StringArray (items.begin(), (int) items.size())] (const juce::String& item)
        { return list.contains (item); };
    };
    offer (named ({ "Audio device", "Sample rate", "Inputs", "Outputs", "Session SR matches device" }), "Device",
           run ([] (MainComponent& m) { if (m.deviceDialog.getComponent() == nullptr) m.onDeviceClicked(); }));
    offer (named ({ "Channel strips" }), "Add", run ([] (MainComponent& m) { m.addChannelButton.triggerClick(); }));
    offer (named ({ "Armed for record" }), "Mixer", run ([] (MainComponent& m) { m.switchView (View::Mix); }));
    if (! sessionMissing)   // its drive only needs plugging back in
        offer (named ({ "Active session" }), "New", run ([] (MainComponent& m) { m.menuItemSelected (5, 0); }));
    offer (named ({ "Backup" }), "Backup", run ([] (MainComponent& m) { m.onBackupClicked(); }));
    offer ([] (const juce::String& item) { return item.startsWith ("Mirror "); }, "Backup",
           run ([] (MainComponent& m) { m.onBackupClicked(); }));
    offer (named ({ "Signal on armed inputs" }), "Patch", run ([] (MainComponent& m) { m.openPatchWindow(); }));
    // The checklist stays open while the desk moves; this button only ever
    // brings it back, whatever the desk did meanwhile.
    offer (named ({ "Desk patch" }), "To stage", run ([] (MainComponent& m) { m.consoleReturnToStage(); }));
    offer (named ({ "Output patch" }), "Restore", run ([] (MainComponent& m) { m.restoreOutputPatch(); }));

    zynforge::PreflightDialog::launch (std::move (rows));
}

void MainComponent::onDeviceClicked()
{
    if (auto* w = deviceDialog.getComponent())
    {
        delete w;                      // second click closes the non-modal window
        deviceDialog = nullptr;
        return;
    }
    deviceDialog = zynforge::AudioDeviceDialog::launch (engine);
}
