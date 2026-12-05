// MainComponent's 10 Hz refresh callback + transport-label sync.
// Extracted from MainComponent.cpp as part of the 2026-05-24 god-
// class split so the high-traffic timer path is editable without
// scrolling past 5000 lines of menu / layout / setup code.

#include "MainComponent.h"
#include "AudioDeviceDialog.h"
#include "FloatingLaunch.h"
#include "../Audio/VirtualSoundcheck.h"
#include "RecordPosition.h"
#include "Meterbridge.h"

using namespace zynforge;

static juce::String samplesToTimecode (juce::int64 samples, double sr)
{
    if (sr <= 0.0) return "00:00";
    const auto seconds = (juce::int64) (samples / sr);
    return juce::String::formatted ("%02lld:%02lld", seconds / 60, seconds % 60);
}

// The banner splits alarms where two spaces join them, so text from outside
// (a channel name, a copy's description) gets one space between words.
static juce::String singleSpaced (const juce::String& text)
{
    juce::StringArray words;
    words.addTokens (text, " \t\r\n", "");
    words.removeEmptyStrings();
    return words.joinIntoString (" ");
}

void MainComponent::timerCallback()
{
    // The 10 Hz UI heartbeat (startTimerHz in MainComponentInit). Each step is
    // a named method below; order matters (strips rebuild before they are
    // synced, the status snapshot is taken once and feeds the header and the
    // show-day warnings).
    serviceCaptureDaemonLink();
    serviceModalsAroundTakes();
    twinLink.tick();
    updateTwinStatusLabel();
    // Every way a session can change passes here within a tick.
    consoleLink.setSessionDir (engine.getActiveSessionDir(), ! engine.isTakeOnDisk());
    // Keep the macOS menu's greyed/enabled states in sync with reality
    // (Undo/Redo, Edit, Track, Export) -- they're cached until we ask for a
    // refresh, so without this they freeze in the empty launch state.
    refreshMenuStateIfChanged();
    // Coalesce any mixer change into a single undo step once it settles.
    pollMixerUndo();
    // Periodic auto-save + timestamped backup of the active session.
    serviceAutosave();
    syncFloatingPanelButtons();
    rebuildStripsIfLayoutChanged();
    updateStatusPills();
    serviceChosenDevice();
    updatePunchPill();
    updateSoundcheckState();
    updateNextCueCountdown();

    if (uiLayoutSavePending && ! sessionIoBusy.load()) requestUILayoutSave();

    cancelAnalysisForTake();
    if (! engine.isRecording()) punchWindowTakeActive = false;
    if (engine.isPunchModeOn())
        servicePunch();
    if (punchSessionActive)
        servicePunchSession();

    syncStripsWithEngine();
    updateTransportLabels();

    const bool playing = engine.isPlaying();
    surfaceAsyncReportFailure();

    const double deviceSR = tickDeviceRate();
    // Warn if the device's actual rate (e.g. the incoming Dante / wordclock)
    // doesn't match the session's intended rate -- a silent rate mismatch
    // would record everything at the wrong speed / pitch.
    checkDeviceSampleRate (deviceSR);
    // External timecode chase: drive the transport from incoming LTC / MTC.
    serviceTimecodeChase();
    serviceTrimFollowNotice();
    serviceBusRoutingNotice();

    // Auto-arm on input detect -- only meaningful while NOT recording. Arms a
    // strip after 12 ticks (1.2 s at 10 Hz) of input above -40 dBFS. Cheap;
    // skipped instantly when the flag is off.
    if (! engine.isRecording())
        engine.serviceAutoArm (12, 0.01f /* -40 dBFS */);

    updateClockAndDiskCadence (deviceSR);

    // Phase-0 status boundary: take ONE EngineStatus snapshot and feed the
    // header readouts and warnings from it. captureStatus applies the daemon's
    // receive timestamp and link-loss invalidation; reading lastStatus directly
    // would paint a dead daemon's final healthy metrics indefinitely.
    const auto status = engine.captureStatus();
    updateHeaderFromStatus (status, playing);
    updateCaptureWarnings (status);
}

void MainComponent::serviceCaptureDaemonLink()
{
    // Capture-daemon watchdog + status (Phase 1d/2); cheap when inactive. tick()
    // is state-based, so the second call the old body made per tick was redundant.
    if (useCaptureDaemon)
    {
        captureSupervisor.tick();
        serviceLostDaemon();
        const auto receivedAt = captureSupervisor.lastStatusAtMs();
        if (captureSupervisor.isAttached() && receivedAt != 0)
        {
            const auto daemonStatus = captureSupervisor.lastStatus();
            engine.setExternalCaptureStatus (daemonStatus, receivedAt);
            // A delayed status must not turn a disconnected/unknown take into
            // a healthy recording or clear a take whose state is unknown.
            if (juce::Time::currentTimeMillis() - receivedAt <= 2000)
            {
                if (daemonStatus.recording)
                {
                    // Not from a status older than the take this window just ended.
                    if (! daemonTakeAdopted && receivedAt > daemonTakeEndedAtMs)
                    {
                        // This window's own RECORD, answered after it stopped
                        // waiting: not a take that outlived a crash.
                        const bool lateAnswer = daemonStartUnansweredMs != 0;
                        adoptDaemonTake (daemonStatus, ! lateAnswer);
                        if (lateAnswer)
                            showStatus ("DAEMON recording -> " + juce::File (daemonStatus.sessionPath).getFileName()
                                        + "  (the capture daemon answered RECORD late)");
                    }
                }
                else if (daemonStartUnansweredMs != 0)
                {
                    // A status from before the daemon reached the START proves
                    // nothing, so only time settles this one.
                    if (juce::Time::getMillisecondCounter() - daemonStartUnansweredMs >= 10000)
                        giveUpOnUnansweredStart();
                }
                else if (engine.isExternalRecording() && ! captureMetadataPending)
                    // It ended without a STOP from here. Nothing else would load it.
                    endDaemonTake (daemonStatus.captureDeviceLost
                                       ? "Capture device stopped during the take; the daemon closed it"
                                       : "", false, {});
            }
        }
        // Keep idle capture pre-roll following the GUI's device/arm layout.
        // Identical configurations are cached and cause no IPC or reinitialisation.
        if (! engine.isRecording() && captureSupervisor.isAttached()) configureCaptureDaemon();
    }
}

// Nothing modal stands over a rolling take: a modal swallows the click on STOP
// and takes Space. A take can start behind one -- a desk, OSC, twin or daemon
// RECORD, a punch window -- so this window's marked prompts close while it
// rolls (closesForTake), and launch notices held for the take come back once
// its files are final.
void MainComponent::serviceModalsAroundTakes()
{
    if (engine.isRecording())
    {
        zynforge::closeModalsForTake();
        return;
    }
    if (engine.isTakeOnDisk()) return;
    if (crashScanHeld)
    {
        crashScanHeld = false;
        scanForCrashReports();
    }
    if (! heldCrashReports.isEmpty())
        showCrashReportNotice (std::exchange (heldCrashReports, {}));
    if (recoveryOfferHeld)
    {
        recoveryOfferHeld = false;
        offerSessionRecovery();
    }
}

void MainComponent::syncFloatingPanelButtons()
{
    // Header "tab" buttons (DEVICE / PATCH / METERS) light up while their
    // floating panel is open and clear when it closes. The non-modal panels
    // only HIDE themselves on their close box, so reap any hidden one here
    // (delete + forget) so the button state -- and memory -- stays correct
    // whether the engineer closed it via the tab or the panel's own X.
    auto syncTab = [] (juce::Component::SafePointer<juce::DialogWindow>& dlg,
                       zynforge::IconButton& btn)
    {
        if (auto* w = dlg.getComponent())
            if (! w->isVisible() && ! w->isMinimised())   // closed via its X (not just minimised)
                { delete w; dlg = nullptr; }
        btn.setToggleState (dlg.getComponent() != nullptr, juce::dontSendNotification);
    };
    syncTab (deviceDialog, deviceButton);
    syncTab (patchDialog,  patchButton);
    syncTab (metersDialog, metersButton);
}

void MainComponent::rebuildStripsIfLayoutChanged()
{
    const int n = engine.getRecorder().getNumTracks();
    // Rebuild when the track COUNT changes OR the track SET was replaced
    // (device restart recreates TrackStates at the same count) -- either
    // way the cached TrackState& in each strip would otherwise dangle.
    if (n != lastTrackCount
        || engine.getRecorder().getTrackGeneration() != lastTrackGen)
        rebuildStrips();
}

void MainComponent::serviceChosenDevice()
{
    const auto now = juce::Time::getMillisecondCounter();
    if ((juce::int32) (now - nextDeviceCheckMs) < 0) return;
    nextDeviceCheckMs = now + 1000;

    const auto state = engine.getDeviceState();
    showDeviceState (state);
    // An open left the monitor output off for its rate (ENG-01): said once.
    if (const auto why = engine.takeMonitorOutputNotice(); why.isNotEmpty()) showStatus (why);

    const bool transportQuiet = ! engine.isRecording() && ! engine.isCaptureFinalizing() && ! engine.isPlaying()
                             && ! punchSessionActive && ! sessionIoBusy.load()
                             && ! zynforge::AudioDeviceDialog::isOpen() && deviceRecordQuestion == nullptr;
    if (! zynforge::devicechoice::shouldReopen (state, transportQuiet) || ! deviceReopenPacing.due (now)) return;

    juce::String error;
    if (engine.reopenChosenDevice (error))
    {
        deviceReopenPacing.reset();
        showDeviceState (engine.getDeviceState());
        const auto why = engine.takeMonitorOutputNotice();   // the input is back, its output still can't be (ENG-01)
        showStatus (why.isNotEmpty() ? why : "Back on " + state.chosenNow);
    }
    else
    {
        deviceReopenPacing.failed (now);
        showStatus (state.chosenNow + " is connected but would not open: " + error);
    }
}

void MainComponent::showDeviceState (const zynforge::devicechoice::DeviceState& state)
{
    using namespace zynforge::devicechoice;
    const bool wrong = isWrongDevice (state);
    deviceLabel.setText (labelText (state), juce::dontSendNotification);
    deviceLabel.setColour (juce::Label::textColourId, wrong ? brand::alertAmber : brand::textTertiary);
    const auto line = wrongDeviceLine (state);
    deviceLabel.setTooltip (line.isNotEmpty() ? line + ". RECORD asks before it rolls."
                                              : state.active + " is the input device a take records from.");
    // Said once, when it happens. A rig left unplugged during prep stays amber
    // above, but it must not keep taking the status line away.
    if (line != deviceLineShown)
    {
        deviceLineShown = line;
        if (line.isNotEmpty()) showStatus (line);
    }
}

void MainComponent::updateStatusPills()
{
    // DANTE detection -- flag the active audio device when its name
    // contains 'Dante' / 'DVS' (Audinate's Dante Virtual Soundcard).
    {
        juce::String txt;
        if (auto* d = engine.getDeviceManager().getCurrentAudioDevice())
        {
            // On a device pair the active device goes by the output's name, and
            // what matters for a recorder is what it records from.
            const auto input = engine.getDeviceManager().getAudioDeviceSetup().inputDeviceName;
            const auto deviceName = input.isNotEmpty() ? input : d->getName();
            if (deviceName.containsIgnoreCase ("Dante") || deviceName.containsIgnoreCase ("DVS"))
                txt = "DANTE * " + deviceName;
        }
        if (danteLabel.getText() != txt)
        { danteLabel.setText (txt, juce::dontSendNotification); resized(); }
        danteLabel.setTooltip (txt);
    }
}

// PUNCH mode must read from across the room, and a menu tick does not. The
// quieter state is the same warning about the next RECORD: it will replace
// audio, not add to it. The answer comes from the rules RECORD itself uses.
void MainComponent::updatePunchPill()
{
    auto& player = engine.getPlayer();
    juce::String text;
    if (engine.isPunchModeOn() && ! punchSessionActive)
        text = "PUNCH MODE";
    else if (! engine.isRecording() && player.isLoaded() && ! daemonModeActive())
    {
        const bool rolling = player.isPlaying();
        const auto cursor  = engine.getEditCursorSample();
        const auto pos     = manualRecordPosition (rolling, player.getPositionSamples(), cursor);
        if (player.isRangeArmed())
            text = "RECORD PUNCHES RANGE";
        // The timeline is never shorter than a take, so no take length is
        // needed here. Reading one takes the lock the audio thread only tries,
        // and a miss there is a block of silence on every output.
        else if (manualRecordPunches (rolling, cursor, pos, 0, player.getTotalLengthSamples()))
            text = rolling ? "RECORD PUNCHES HERE" : "RECORD PUNCHES AT CURSOR";
    }
    if (punchPill.getText() == text) return;
    punchPill.setText (text, juce::dontSendNotification);
    punchPill.setVisible (text.isNotEmpty());
    const bool mode = text == "PUNCH MODE";
    punchPill.setColour (juce::Label::backgroundColourId,
                         mode ? brand::alertAmber : juce::Colours::transparentBlack);
    punchPill.setColour (juce::Label::textColourId,
                         mode ? brand::onSignal (brand::alertAmber) : brand::alertAmber);
    resized();
}

// Both states are read every tick rather than set where they change: a session
// open, an undo and a console reply can each change them.
void MainComponent::updateSoundcheckState()
{
    const bool outputsMoved = zynforge::vsc::hasSavedPatch (engine);
    if (vscButton.getToggleState() != outputsMoved)
    {
        vscButton.setToggleState (outputsMoved, juce::dontSendNotification);
        vscButton.setButtonText (outputsMoved ? "VSC ON" : "VSC");
    }

    const bool deskOnCard = consoleLink.isOnSoundcheckPatch();
    if (soundcheckPill.isVisible() != deskOnCard)
    {
        soundcheckPill.setVisible (deskOnCard);
        resized();
    }
}

void MainComponent::updateNextCueCountdown()
{
    // LCD countdown to next cue -- only when a setlist exists AND the
    // player is rolling. Pre-show or scrub state shows blank so the
    // chip doesn't lie about a still session.
    {
        juce::String txt;
        if (engine.getPlayer().isPlaying() && ! cues.empty())
        {
            const auto pos = engine.getPlayer().getPositionSamples();
            const auto sr  = engine.getPlayer().getSampleRate();
            // The next one on the timeline. The list can be in any order once
            // cues are moved up or down or added out of order.
            const zynforge::SetlistBar::Cue* next = nullptr;
            for (const auto& c : cues)
                if (c.samplePos > pos && (next == nullptr || c.samplePos < next->samplePos)) next = &c;
            if (next != nullptr && sr > 0.0)
            {
                const double secs = (double) (next->samplePos - pos) / sr;
                const int totalSec = juce::jmax (0, (int) secs);
                const int mins  = totalSec / 60;
                const int secsR = totalSec % 60;
                txt = "Next: " + next->name + " in " + juce::String (mins)
                    + juce::String::formatted (":%02d", secsR);
            }
        }
        if (nextCueLabel.getText() != txt)
            nextCueLabel.setText (txt, juce::dontSendNotification);
    }

    // The first cue brings the setlist row in; deleting the last takes it away.
    if (cues.empty() != setlistBar.isCollapsed()) resized();
}

void MainComponent::syncStripsWithEngine()
{
    // Keep each strip's input/output combos in sync with engine state --
    // the PATCH page can mutate routing behind the strip's back. Also
    // refresh name + colour so changes made from the EDIT view show up. A
    // device change moves neither the strip count nor the generation, and what
    // a combo reads depends on the channels this device has.
    const int inputs  = engine.getCurrentDeviceInputCount();
    const int outputs = engine.getCurrentDeviceOutputCount();
    const bool deviceChanged = inputs != stripsInputs || outputs != stripsOutputs;
    stripsInputs  = inputs;
    stripsOutputs = outputs;
    for (size_t k = 0; k < strips.size(); ++k)
    {
        auto& s = strips[k];
        if (s == nullptr) continue;
        if (deviceChanged)
        {
            s->setAvailableInputs  (inputs);
            s->setAvailableOutputs (outputs);
        }
        s->refreshRoutingSelection();
        s->refreshAppearance();
    }
}

void MainComponent::surfaceAsyncReportFailure()
{
    auto& recorder = engine.getRecorder();
    if (recorder.isRecording()) asyncReportFailureShown = false;
    else if (recorder.hasAsyncReportFailure() && ! asyncReportFailureShown)
    {
        asyncReportFailureShown = true;
        showStatus ("Integrity report hashing or final write failed; check session.report.json and the take files");
    }
}

void MainComponent::updateClockAndDiskCadence (double deviceSR)
{
    auto& recorder = engine.getRecorder();
    auto& player   = engine.getPlayer();
    auto& markers  = engine.getMarkers();
    BigClockPanel::Mode m = BigClockPanel::Mode::Idle;
    juce::int64 elapsed = 0;
    double      timerSR = deviceSR;
    // Which drives the SMART readings are for. Paths only, unless one changed.
    noteSmartDrives();
    // A marker list a drive did not take is written again every few seconds,
    // on a thread of its own, until it lands.
    markers.retryOwedWrites();

    if (engine.isRecording())
    {
        m = BigClockPanel::Mode::Recording;
        // Timeline position (continues from the take end on a continue), not the
        // new file's raw length, so the clock carries on instead of restarting.
        elapsed = takeClockSamples();
        timerSR = takeClockRate (deviceSR);
        shownTakeRate = timerSR;

        // No record-time refresh here: a take reads its own volume probes.
        ++diskTick;
        // Disk keep-up every 12 ticks (1.2 s): three consecutive smoothed
        // samples below ~85 % of the expected bytes/sec (a few seconds,
        // plus EMA lag) flip the "disk struggling" flag so the status bar
        // warns before missed samples start landing.
        // The rate is only wanted for a take in this process, and with no take
        // here it would stat a backup path that may be why a take is struggling.
        if ((diskTick % 12) == 0)
            recorder.updateDiskHealth (recorder.isRecording()
                                           ? recorder.estimateBytesPerSecondForArmedTracks() : 0);
        // No SMART poll here. It ran every 72 s of a take and launched
        // `diskutil` with fork(), which froze this process long enough for
        // CoreAudio to skip an IO cycle: the 2026-11-23 show lost a buffer on
        // every channel each time. A take keeps the reading taken before it.
    }
    else if (engine.isPlaying())
    {
        m = BigClockPanel::Mode::Playing;
        elapsed = player.getPositionSamples();
        timerSR = player.getSampleRate();
    }
    else if (! engine.isCaptureFinalizing())
    {
        // Idle. The record-time figure every 48 ticks (4.8 s at 10 Hz): the
        // drive can fill between takes (an export, a copy in the Finder).
        if ((++diskTick % 48) == 0)
            refreshIdleRecordTime();
        // SMART, idle only (it launches a process): soon after launch or a
        // drive change, then every 720 ticks (72 s). On a background thread:
        // `diskutil info` takes 50-200 ms and can hang on a dead volume.
        if (++smartIdleTick >= smartPollAtTick)
            pollSmartStatusAsync();
    }

    bigClock.setMode (m);
    bigClock.setElapsed (elapsed, timerSR);
    bigClock.setMarkers (markers.getCount());

    bool anyArmed = false;
    for (int i = 0, count = recorder.getNumTracks(); i < count; ++i)
    {
        if (recorder.getTrack (i).armed.load (std::memory_order_relaxed))
        {
            anyArmed = true;
            break;
        }
    }
    bigClock.setArmedReady (anyArmed && ! engine.isRecording() && ! engine.isPlaying());
    // EDIT's timeline locks for a take, so the plate says it under REC. It
    // follows the take, not every lock: a metadata save holds the lock too.
    bigClock.setEditLocked (currentView == View::Edit
                            && (engine.isRecording() || engine.isCaptureFinalizing()));
}

void MainComponent::updateHeaderFromStatus (const zynforge::EngineStatus& status, bool playing)
{
    // captureStatus applies the daemon's receive timestamp and link-loss
    // invalidation. Reading lastStatus directly here would bypass both and
    // paint a dead daemon's final healthy metrics indefinitely.
    const bool rec = status.recording;
    // Capture locks timeline mutations, but navigation must remain available
    // to inspect a rolling take or a pending metadata save. Media jobs still
    // own the entire editor; metadata persistence only locks its mutations.
    // JUCE delivers mouse events to a disabled component, so a job needs the
    // read-only lock as well: it is what makes the rows click-through.
    if (editPage != nullptr)
    {
        editPage->setReadOnlyWhileRecording (rec || engine.isRecording() || sessionIoBusy.load()
                                             || captureMetadataPending || sessionLocked);
        const bool enableEditor = (! sessionIoBusy.load() || pendingMetadataSaves != 0 || captureMetadataPending) && ! sessionLocked;
        if (editPage->isEnabled() != enableEditor)
            editPage->setEnabled (enableEditor);
    }

    // Free space on the volume the take ACTUALLY lands on. This used to
    // hardcode ~/Music/Zynforge Sessions, so an engineer recording to an
    // external drive (the `sessionsRoot` override, or any session opened from
    // elsewhere) watched the free-space figure for the wrong disk all show.
    // The query is a stat + statfs on the session volume -- the drive taking
    // the heaviest writes during a show, often a slow USB/exFAT or network
    // volume where either call can stall. Free space at GB resolution does
    // not need 10 Hz: re-query at most every 2 s, or at once when the session
    // directory changes.
    if (engine.isTakeOnDisk())
    {
        cachedFreeGB = status.primaryFreeBytes >= 0 ? bytesToGB (status.primaryFreeBytes) : -1.0;
        lastDiskQueryMs = 0;
    }
    else
    {
        const auto active = engine.getActiveSessionDir();
        const auto nowMs  = juce::Time::getMillisecondCounter();
        if (active != diskQueryDir || nowMs - lastDiskQueryMs >= 2000 || lastDiskQueryMs == 0)
        {
            diskQueryDir    = active;
            lastDiskQueryMs = juce::jmax ((juce::uint32) 1, nowMs);
            // With no session folder the next take lands in the chosen sessions
            // folder. With its drive unplugged a free-space read walks up to
            // /Volumes, on the boot disk, so the clock says the drive is missing
            // instead of showing another disk's space (RECORD refuses too).
            const auto sessRoot = active.isDirectory() ? active : getSessionsRoot();
            sessionsDriveMissing = sessRoot != active && zynforge::folderDriveMissing (configuredSessionsRoot());
            const auto bytesFree = sessRoot.exists() ? sessRoot.getBytesFreeOnVolume()
                                                      : juce::File ("/").getBytesFreeOnVolume();
            cachedFreeGB = sessionsDriveMissing ? -1.0 : bytesToGB (bytesFree);
        }
    }
    const double freeGB = cachedFreeGB;

    // This estimate groups copies by physical volume and selects the first
    // volume to fill. Dividing one drive's free space by the aggregate write
    // rate makes independent backup/mirror drives look needlessly scarce.
    // Between takes the figure is pre-flight's, worked out for one session, arm
    // count and set of copies. A take ends it -- the drive is hours fuller --
    // and so does a change to any of those; the clock then shows free space.
    if (rec) idleEstimateFor.clear();
    const bool estimateStands = rec || (idleEstimateFor.isNotEmpty() && idleEstimateFor == idleEstimateKey());
    const double remainingSec = estimateStands ? (double) status.minutesRemaining * 60.0 : 0.0;

    // Missed samples belong to the take and its session: the clock keeps them
    // after STOP while that session is open, and nowhere else.
    if (rec && status.missedSamples > 0) missedSamplesSession = engine.getActiveSessionDir();
    const bool missedHere = missedSamplesSession != juce::File() && missedSamplesSession == engine.getActiveSessionDir();
    const juce::int64 missedShown = rec || missedHere ? status.missedSamples : 0;
    bigClock.setDiskInfo (freeGB,
                          status.lastWriteMs,
                          missedShown,
                          remainingSec,
                          status.primaryDiskStale ? BigClockPanel::DiskReading::PrimaryStale
                          : status.copyDiskStale  ? BigClockPanel::DiskReading::CopyStale
                          : ! rec && sessionsDriveMissing ? BigClockPanel::DiskReading::DriveMissing
                                                  : BigClockPanel::DiskReading::Fresh);
    perfDashboard.setLoudness (status.integratedLufs,
                               status.momentaryLufs,
                               status.truePeakDb);
    perfDashboard.setMetrics (status.audioLoadPct,
                              (float) status.diskMBPerSec,
                              status.ringFillPct,
                              missedShown);
    perfDashboard.setDeviceInfo (status.sampleRate,
                                 status.blockSize);
    perfDashboard.setRecording (rec);
    updateBackupButton (status);
    for (auto& strip : strips) strip->setTakeRolling (rec);
    // Drives per-strip meter refresh: full rate while recording or
    // playing, throttled to ~8 Hz when stopped (see TrackState.h).
    gTransportActive.store (rec || playing, std::memory_order_relaxed);
    // Re-lay-out the header once when REC toggles so the dashboard resizes.
    if (rec != dashWasRecording)
    {
        dashWasRecording = rec;
        resized();
    }
}

// What pre-flight's idle record-time figure depends on: the session, the arm
// count, the format and every copy's destination.
juce::String MainComponent::idleEstimateKey()
{
    auto& rec = engine.getRecorder();
    int armed = 0;
    for (int i = 0, n = rec.getNumTracks(); i < n; ++i)
        if (rec.getTrack (i).armed.load (std::memory_order_relaxed)) ++armed;
    juce::String key;
    key << engine.getActiveSessionDir().getFullPathName() << '|' << armed << '|' << (int) rec.getCaptureFormat()
        << '|' << rec.getBackupDirectory().getFullPathName() << '|' << (int) rec.getBackupCaptureFormat();
    for (const auto& m : rec.getMirrors()) key << '|' << m.root.getFullPathName() << '|' << (int) m.format;
    return key;
}

juce::File MainComponent::configuredSessionsRoot() const
{
    if (auto* props = engine.getAppProps())
        if (const auto chosen = props->getValue ("sessionsRoot"); chosen.isNotEmpty()
                                                                  && juce::File::isAbsolutePath (chosen))
            return juce::File (chosen);
    return {};
}

// What the header says about the backup is read fresh, never remembered from
// the dialog that picked the folder. A take's writers know how it is going.
// Between takes a probe thread watches the folder, so a dead mount never reaches
// this tick. The chip shows it as a state dot (backupchip), set only on a change.
void MainComponent::updateBackupButton (const zynforge::EngineStatus& status)
{
    constexpr int kProbePeriodMs = 2000, kProbeStaleMs = 6000;
    const auto folder = engine.getRecorder().getBackupDirectory();
    const bool configured = folder.getFullPathName().isNotEmpty();
    if (folder != backupProbeFolder)
    {
        backupProbeFolder = folder;
        backupProbe.reset (configured ? new VolumeProbe (folder, VolumeProbe::readFolder, kProbePeriodMs) : nullptr);
    }

    backupchip::Facts facts;
    facts.configured   = configured;
    facts.recording    = status.recording;
    facts.backupActive = status.backupActive;
    facts.backupFailed = status.backupFailed;
    if (configured && ! status.recording && ! status.backupFailed && backupProbe != nullptr)
    {
        const auto reading = backupProbe->latest();
        if (reading.atMs <= 0.0) return;   // no answer yet, so nothing new to say
        facts.driveAnswering = reading.totalBytes > 0
                            && juce::Time::getMillisecondCounterHiRes() - reading.atMs < kProbeStaleMs;
    }
    const auto state = backupchip::stateFor (facts);
    if (backupChipShown && state == backupChipState) return;
    backupChipShown = true;
    backupChipState = state;
    backupButton.setButtonText (backupchip::labelFor (state));
    backupButton.setStatusDot (backupchip::dotFor (state));
    backupButton.setDescription (backupchip::describe (state));
}

void MainComponent::updateCaptureWarnings (const zynforge::EngineStatus& status)
{
    constexpr int kRecordTimeNoticeMinutes = 30, kRecordTimeDangerMinutes = 10;
    const bool rec = status.recording;
    // The recorder holds this until the next take, but it belongs to the
    // session it happened in.
    if (rec || ! status.captureDeviceLost) deviceLossForgotten = false;
    deviceLossLatched = status.captureDeviceLost;
    const bool deviceLost = status.captureDeviceLost && ! deviceLossForgotten;
    // Live show-day warnings -- only while recording, refreshed at the
    // timer cadence. Both flags clear automatically when the condition
    // recovers (e.g. swap drives + the new primary write succeeds, or
    // disk catches back up). Status bar is the engineer's first read.
    const bool warningsLive = rec || deviceLost || (useCaptureDaemon && engine.isRecording());
    if (warningsLive)
    {
        const bool primFail   = status.primaryFailed;
        const bool backupFail = status.backupFailed;
        const bool mirrorFail = status.mirrorFailed;
        const bool recoveryFail = status.recoveryMarkerFailed;
        const bool mixFail = ! useCaptureDaemon && engine.hasStereoMixWriteFailed();
        const bool diskTrouble = status.diskStruggling;
        const bool samplesMissed = status.missedSamples > 0;
        // A daemon closing its files answers no status until it is done.
        const bool daemonUnavailable = status.source == "daemon-unavailable" && ! captureSupervisor.isStopInFlight();
        const bool smartBad = (smartPrimaryStatus == (int) MultitrackRecorder::SmartStatus::Failing)
                           || (smartBackupStatus  == (int) MultitrackRecorder::SmartStatus::Failing);
        // A mirror that never OPENED (drive absent, or a root that would have
        // collided with the take) creates no Mirror entry, so anyMirrorFailed()
        // -- which walks the entries -- structurally cannot see it. Without this
        // the engineer runs the whole show believing they have a copy they don't.
        const int mirrorsSkipped = status.mirrorsSkipped;
        auto channelAlarms = status.channelAlarms;
        for (auto& alarm : channelAlarms) alarm.name = singleSpaced (alarm.name);
        const auto inputAlarms = channelalarm::bannerText (channelAlarms);
        const bool primaryNotAnswering = status.primaryDiskStale && status.source != "daemon-unavailable";
        // RECORD only asks for 30 minutes of room, so a long show can get here.
        const int minutesLeft = rec ? status.minutesRemaining : 0;   // 0 = no estimate
        const bool timeRunningOut = minutesLeft > 0 && minutesLeft <= kRecordTimeDangerMinutes;
        const bool timeShort      = minutesLeft > kRecordTimeDangerMinutes && minutesLeft <= kRecordTimeNoticeMinutes;
        const bool deviceStalled = status.deviceStalled || status.deviceStallMs > 0;
        // Only a desk that was answering. One that never did may simply not
        // answer probes, and a notice that is always up teaches nothing.
        const bool consoleSilent = consoleLink.isConnected()
                                && consoleLink.getHealth() == zynforge::ConsoleLink::Health::Silent;
        if (primaryNotAnswering || status.copyDiskStale || daemonUnavailable || deviceLost || deviceStalled || primFail || backupFail || mirrorFail || recoveryFail || mixFail
            || diskTrouble || samplesMissed || smartBad || mirrorsSkipped > 0 || inputAlarms.isNotEmpty()
            || ! status.copyProblems.isEmpty() || timeRunningOut || timeShort || consoleSilent || status.preRollNotice.isNotEmpty()
            || status.deviceNotice.isNotEmpty())
        {
            // Most serious first. Two spaces end each alarm: that is how the
            // banner tells them apart, and a '!' is what makes one a danger.
            juce::String warn;
            if (deviceLost) warn << "!! CAPTURE DEVICE STOPPED -- take ended; inspect audio and reconnect  ";
            if (status.deviceStalled) warn << "!! NO AUDIO FROM THE DEVICE -- the take is open but nothing is being captured; check the interface  ";
            else if (deviceStalled)   warn << "! DEVICE STOPPED FOR " << juce::String (status.deviceStallMs / 1000.0, 1)
                                           << " s -- that time is not in the take  ";
            // A take held open through a device stop. It names the device, and a
            // name with two spaces in it would split the alarm in two.
            if (status.deviceNotice.isNotEmpty()) warn << singleSpaced (status.deviceNotice) << "  ";
            if (daemonUnavailable) warn << "!! DAEMON STATUS UNAVAILABLE -- take may still be rolling; reconnect and verify  ";
            if (primFail)    warn << "! PRIMARY WRITE FAILED -- recording on backup/mirror  ";
            if (primaryNotAnswering) warn << "! PRIMARY DRIVE NOT ANSWERING -- free space unknown  ";
            if (samplesMissed) warn << "! " << status.missedSamples << " SAMPLES MISSED -- the take has gaps  ";
            if (timeRunningOut) warn << "! " << recordTimeText (minutesLeft * 60.0) << " OF RECORD TIME LEFT -- a drive is nearly full  ";
            if (timeShort) warn << recordTimeText (minutesLeft * 60.0) << " of record time left  ";
            warn << inputAlarms;
            if (smartBad)    warn << "! SMART FAILING -- replace this drive  ";
            if (backupFail)  warn << "! BACKUP WRITE FAILED -- primary recording continues  ";
            if (mirrorFail)  warn << "! MIRROR WRITE FAILED -- check mirror drive  ";
            if (recoveryFail) warn << "! CRASH-RECOVERY MARKER NOT WRITING -- protect power  ";
            if (mixFail)
            {
                // A drive that paused past the mix's queue: silence in the mix, still in time (CAP-01).
                const auto hole = engine.getStereoMixHoleSamples();
                const auto rate = engine.getSessionAudioRate() > 0.0 ? engine.getSessionAudioRate() : 48000.0;
                if (hole > 0) warn << "! STEREO MIX HOLE " << juce::String (juce::jmax (0.1, (double) hole / rate), 1)
                                   << " s -- its drive paused; multitracks continue  ";
                else          warn << "! STEREO MIX NOT WRITING -- multitracks continue  ";
            }
            if (mirrorsSkipped > 0)
                warn << "! " << mirrorsSkipped << " MIRROR"
                     << (mirrorsSkipped == 1 ? "" : "S") << " NOT WRITING -- drive missing "
                                                            "or folder unusable  ";
            if (status.copyDiskStale) warn << "! A COPY'S DRIVE IS NOT ANSWERING -- its free space is unknown  ";
            for (const auto& problem : status.copyProblems) warn << "! " << singleSpaced (problem) << "  ";
            if (diskTrouble) warn << "! DISK STRUGGLING -- missed samples imminent  ";
            if (consoleSilent) warn << "CONSOLE NOT ANSWERING -- scene markers have stopped  ";
            warn << singleSpaced (status.preRollNotice);
            activeCaptureWarning = warn.trim();
            statusLabel.setText (activeCaptureWarning, juce::dontSendNotification);
        }
        else if (activeCaptureWarning.isNotEmpty())
        {
            if (statusLabel.getText() == activeCaptureWarning)
                statusLabel.setText (rec ? "Recording" : "Idle", juce::dontSendNotification);
            activeCaptureWarning.clear();
        }
    }
    else if (activeCaptureWarning.isNotEmpty())
    {
        if (statusLabel.getText() == activeCaptureWarning)
            statusLabel.setText ("Idle", juce::dontSendNotification);
        activeCaptureWarning.clear();
    }
    // The faulted strips say so themselves, for as long as the banner names them.
    static const std::vector<channelalarm::Alarm> noAlarms;
    applyStripAlarms (warningsLive ? status.channelAlarms : noAlarms);
    refreshAlarmBanner();
}

// Each view ignores a level it already shows, so a steady tick allocates and
// repaints nothing. A strip, row or meterbridge column built since the last
// tick picks its level up here.
void MainComponent::applyStripAlarms (const std::vector<channelalarm::Alarm>& live)
{
    auto& recorder = engine.getRecorder();
    const int n = recorder.getNumTracks();
    stripalarm::mapTracks (live, n,
                           [&recorder, n] (int t)
                           { return t + 1 < n && recorder.getTrack (t).isStereo.load (std::memory_order_relaxed); },
                           stripAlarmLevels);
    stripAlarmTargets = stripalarm::revealTargets (live);
    for (auto& strip : strips)
        if (strip != nullptr)
        {
            const int t = strip->getStripIndex();
            strip->setInputAlarm (t >= 0 && t < n ? stripAlarmLevels[(std::size_t) t] : stripalarm::Level::None);
        }
    if (editPage != nullptr) editPage->setInputAlarms (stripAlarmLevels);
    Meterbridge::setInputAlarms (stripAlarmLevels);
}

// A click on a channel line in the banner: the strip comes into view where the
// engineer is looking, MIXER or EDIT. Nothing else moves.
void MainComponent::revealStrip (int track)
{
    if (track < 0) return;
    if (currentView == View::Edit && editPage != nullptr) { editPage->revealTrack (track); return; }
    for (auto& strip : strips)
    {
        if (strip == nullptr) continue;
        const int first = strip->getStripIndex();
        if (track != first && ! (strip->isStereo() && track == first + 1)) continue;
        const auto b = strip->getBounds();
        auto pos = stripsViewport.getViewPosition();
        const int w = stripsViewport.getMaximumVisibleWidth(), h = stripsViewport.getMaximumVisibleHeight();
        // Its header first: a strip taller than the view (a scrollbar's worth)
        // keeps its name in sight.
        if (b.getX() < pos.x || b.getWidth() > w)       pos.x = b.getX();
        else if (b.getRight() > pos.x + w)              pos.x = b.getRight() - w;
        if (b.getY() < pos.y || b.getHeight() > h)      pos.y = b.getY();
        else if (b.getBottom() > pos.y + h)             pos.y = b.getBottom() - h;
        stripsViewport.setViewPosition (pos);
        return;
    }
}

void MainComponent::refreshAlarmBanner()
{
    constexpr juce::uint32 kRefusalShownMs = 8000;
    if (recordRefusal.isNotEmpty()
        && (engine.isRecording()
            || juce::Time::getMillisecondCounter() - recordRefusalShownMs > kRefusalShownMs))
        recordRefusal.clear();

    // Red is for a take in trouble, so it still means something when it shows.
    // A refused press and the quiet "no signal yet" notice, which has no '!',
    // are amber. A failed finalization stays up after STOP, until the next take
    // or another session. The banner covers everything else in this row, so
    // whatever would be hidden under it goes in here.
    using Alarm = AlarmBanner::Alarm;
    using Level = AlarmBanner::Level;
    std::vector<Alarm> alarms;
    // A channel line also says which strip a click brings into view.
    for (const auto& alarm : AlarmBanner::splitAlarms (activeCaptureWarning))
        alarms.push_back ({ alarm, alarm.startsWithChar ('!') ? Level::Danger : Level::Notice,
                            stripalarm::revealTrackFor (alarm, stripAlarmTargets) });
    if (lastCaptureFinalizationError.isNotEmpty())
        alarms.push_back ({ lastCaptureFinalizationError, Level::Danger });
    // Nothing can roll at the wrong rate from idle: RECORD refuses. A take that
    // is already rolling is the one in trouble.
    if (sampleRateWarning.isNotEmpty())
        alarms.push_back ({ sampleRateWarning, engine.isRecording() ? Level::Danger : Level::Notice });
    // A failing drive read before the take; once one rolls, its warnings say it.
    if (const auto smart = smartIdleAlarm(); smart.isNotEmpty() && ! activeCaptureWarning.contains ("SMART FAILING"))
        alarms.push_back ({ smart, engine.isRecording() ? Level::Danger : Level::Notice });
    collectTwinAlarms (twinLink.snapshot(), alarms);
    // A TCP desk that dropped its link said so once, on the status line. The
    // names and scene markers stopped with it, so it stands here until the
    // link is made again. A console can't threaten the take: a notice.
    if (consoleLink.wasLinkLost() && ! consoleLink.isConnected())
        alarms.push_back ({ "CONSOLE LINK LOST -- " + consoleLink.getLostHost()
                                + " stopped answering; names and scene markers have stopped. Reconnect from the Console menu",
                            Level::Notice });
    if (recordRefusal.isNotEmpty()) alarms.push_back ({ recordRefusal, Level::Notice });
    alarmBanner.show (std::move (alarms));
}

// While a take rolls on either Mac, a link in trouble means the second copy may
// not be there, and that raises the banner on its own. The rest only comes along
// on a banner already up: the header pill says it well enough until something
// covers the pill. A link that dropped reports no peer, so the peer's state is
// the last one heard.
void MainComponent::collectTwinAlarms (const zynforge::twin::Snapshot& link,
                                       std::vector<zynforge::AlarmBanner::Alarm>& alarms)
{
    using Level = AlarmBanner::Level;
    if (link.state == zynforge::twin::LinkState::Off) twinPeerRolling = false;
    else if (link.peer.has_value()) twinPeerRolling = link.peer->recording;
    const bool rolling = engine.isRecording() || twinPeerRolling;

    juce::StringArray trouble, quiet;
    if (link.level == 2)
        trouble.add ("! " + link.headline + (link.detail.isNotEmpty() ? " -- " + link.detail : juce::String()));
    else if (link.level == 1 && link.warnings.isEmpty())
        quiet.add (link.headline);
    for (int i = 0; i < link.warnings.size(); ++i)
    {
        if (i < link.setupWarnings) quiet.add ("TWIN: " + link.warnings[i]);
        else                        trouble.add ("! TWIN: " + link.warnings[i]);
    }

    if (rolling)
        for (const auto& alarm : trouble) alarms.push_back ({ alarm, Level::Danger });
    if (alarms.empty()) return;
    if (! rolling)
        for (const auto& alarm : trouble) alarms.push_back ({ alarm, Level::Notice });
    for (const auto& alarm : quiet) alarms.push_back ({ alarm, Level::Notice });
}

void MainComponent::showRecordRefusal (const juce::String& reason)
{
    recordRefusal = reason;
    recordRefusalShownMs = juce::Time::getMillisecondCounter();
    refreshAlarmBanner();
    alarmBanner.bringIntoView (reason);
    // The banner is the one place for this. Only a reason the banner cuts short
    // also goes to the status line: a press never goes unanswered.
    if (! alarmBanner.isFullyShown (reason)) showStatus (reason);
}

// The volume a folder is on, by statfs identity; 0 when the folder is not
// there. The internal disk's folders sit on /System/Volumes/Data under other
// names (/Users, /private/var), so a path says nothing about its drive.
static juce::uint64 smartVolumeOf (const juce::File& folder)
{
    if (folder == juce::File()) return 0;
    if (const auto hook = std::atomic_load (&MainComponent::smartVolumeForTests)) return (*hook) (folder);
    const auto reading = VolumeProbe::readVolume (folder);
    return reading.rootExists ? reading.volumeId : 0;
}

// smartVolumeOf on a thread of its own: a folder whose drive does not answer
// within waitMs is on no volume this window can vouch for.
static juce::uint64 smartVolumeWithin (const juce::File& folder, int waitMs)
{
    struct Answer
    {
        juce::WaitableEvent       done { true };
        std::atomic<juce::uint64> volume { 0 };
    };
    auto answer = std::make_shared<Answer>();
    if (! juce::Thread::launch ([answer, folder]
                                {
                                    answer->volume.store (smartVolumeOf (folder));
                                    answer->done.signal();
                                }))
        return 0;
    return answer->done.wait (waitMs) ? answer->volume.load() : 0;
}

// The folders the SMART readings are for: the open session's, or with none
// open the folder the next session is made in (RECORD makes one there), and
// the backup's. A reading stays for a folder on the volume it was read from, so
// the session RECORD makes keeps it, and goes for a folder anywhere else. The
// drive is read again soon either way. This runs every tick, during takes too:
// it compares paths, and asks a drive (smartVolumeWithin) only when a folder
// has changed.
void MainComponent::noteSmartDrives()
{
    auto session = engine.getActiveSessionDir();
    if (session == juce::File()) session = zynforge::newSessionsRoot (engine);
    const auto backup = engine.getRecorder().getBackupDirectory();
    if (session == smartPrimaryFor && backup == smartBackupFor) return;

    // A reading belongs to the volume it was read from, by its statfs id, and
    // a folder on that volume keeps it, whatever its path: RECORD with no
    // session makes a folder of its own, and on the internal disk a path test
    // dropped the reading for the whole take. Asked only when a folder changes,
    // for at most a quarter second; a folder that does not answer is not that
    // drive.
    const auto onVolume = [] (const juce::File& folder, juce::uint64 volume)
    {
        return volume != 0 && smartVolumeWithin (folder, 250) == volume;
    };
    if (session != smartPrimaryFor)
    {
        smartPrimaryFor = session;
        if (! onVolume (session, smartPrimaryVolume))
        {
            smartPrimaryStatus.store (-1, std::memory_order_relaxed);
            smartPrimaryVolume = 0;
        }
    }
    if (backup != smartBackupFor)
    {
        smartBackupFor = backup;
        if (! onVolume (backup, smartBackupVolume))
        {
            smartBackupStatus.store (-1, std::memory_order_relaxed);
            smartBackupVolume = 0;
        }
    }
    smartPollAtTick = juce::jmin (smartPollAtTick, smartIdleTick + 10);   // 1 s of idle
}

// Query SMART health for the session + backup drives on a BACKGROUND thread.
// MultitrackRecorder::querySmartStatus launches `diskutil info`, which takes
// 50-200 ms on a healthy drive and can stall far longer on a network mount or
// a spun-down disk. Only ONE probe is ever in flight; the results are published
// on the message thread, for the folders they were read for.
void MainComponent::pollSmartStatusAsync()
{
    // Never while audio runs for a take or playback: launching a process can
    // cost the audio thread its deadline (2026-11-23 show).
    if (engine.isRecording() || engine.isPlaying() || engine.isCaptureFinalizing())
        return;
    noteSmartDrives();
    if (smartQueryInFlight.exchange (true, std::memory_order_acq_rel))
        return;   // a previous probe is still waiting on a slow drive; this poll stays due
    smartPollAtTick = smartIdleTick + 720;

    const auto sessionDir = smartPrimaryFor;
    const auto backupDir  = smartBackupFor;
    struct Reading { int status { -1 }; juce::uint64 volume { 0 }; };

    juce::Component::SafePointer<MainComponent> self (this);
    juce::Thread::launch ([self, sessionDir, backupDir, gate = smartGate.gate]
    {
        // RECORD or PLAY can come while the first drive is read: asked again
        // right before each diskutil starts. It reads only the engine's atomics.
        const auto stillIdle = [gate]
        {
            const std::lock_guard<std::mutex> hold (gate->lock);
            const auto* e = gate->engine;
            return e != nullptr && ! e->isRecording() && ! e->isPlaying() && ! e->isCaptureFinalizing();
        };
        const auto hook = std::atomic_load (&MainComponent::smartQueryForTests);
        // Nothing: not read, because something started rolling.
        const auto read = [&stillIdle, &hook] (const juce::File& folder) -> std::optional<Reading>
        {
            if (folder == juce::File()) return Reading {};   // none configured
            Reading reading;
            reading.volume = smartVolumeOf (folder);
            if (hook != nullptr)
            {
                if (! stillIdle()) return std::nullopt;
                reading.status = (*hook) (folder);
                return reading;
            }
            const auto status = MultitrackRecorder::querySmartStatusIfIdle (folder, stillIdle);
            if (! status.has_value()) return std::nullopt;
            reading.status = (int) *status;
            return reading;
        };
        const auto prim = read (sessionDir);
        const auto back = prim.has_value() ? read (backupDir) : std::nullopt;

        // Publish on the message thread through the SafePointer so a quit
        // mid-probe can't write into a freed MainComponent.
        juce::MessageManager::callAsync ([self, sessionDir, backupDir, prim, back]
        {
            if (self == nullptr) return;
            auto& window = *self;
            window.smartQueryInFlight.store (false, std::memory_order_release);
            // A folder changed meanwhile is read again by the poll it made due.
            if (prim.has_value() && sessionDir == window.smartPrimaryFor)
            {
                window.smartPrimaryStatus.store (prim->status, std::memory_order_relaxed);
                window.smartPrimaryVolume = prim->volume;
            }
            if (back.has_value() && backupDir == window.smartBackupFor)
            {
                window.smartBackupStatus.store (back->status, std::memory_order_relaxed);
                window.smartBackupVolume = back->volume;
            }
            // A drive left unread for a take is read soon after it.
            if (! prim.has_value() || ! back.has_value())
                window.smartPollAtTick = juce::jmin (window.smartPollAtTick, window.smartIdleTick + 10);
        });
    });
}

// A failing drive read between takes. Before RECORD it stands on the banner, so
// the drive can be changed before the show; a take's own warnings carry it once
// one rolls. Amber at idle: red is for a take in trouble.
juce::String MainComponent::smartIdleAlarm() const
{
    constexpr int failing = (int) MultitrackRecorder::SmartStatus::Failing;
    const bool session = smartPrimaryStatus.load (std::memory_order_relaxed) == failing;
    const bool backup  = smartBackupStatus .load (std::memory_order_relaxed) == failing;
    if (! session && ! backup) return {};
    return juce::String ("! SMART FAILING -- replace the ")
         + (session && backup ? "session and backup drives" : session ? "session drive" : "backup drive")
         + " before recording";
}

// Between takes the clock shows pre-flight's record-time figure for as long as
// what it was worked out for stands (idleEstimateKey). The drive can fill
// meanwhile, so the figure is worked out again every 4.8 s. That stats every
// destination from this thread, and a stat on a dead mount blocks until the OS
// gives up: each drive is asked first on a thread of its own, and the figure is
// worked out only once all have answered, as pre-flight does. One that does
// not answer in 10 s takes the figure down: the clock shows free space instead
// of a time nobody can vouch for. Never while a take is on disk.
void MainComponent::refreshIdleRecordTime()
{
    if (engine.isTakeOnDisk() || idleEstimateFor.isEmpty() || idleEstimateFor != idleEstimateKey())
        return;
    if (idleRecordTimeInFlight)
    {
        if (juce::Time::getMillisecondCounter() - idleRecordTimeAskedMs > 10000)
            idleEstimateFor.clear();
        return;
    }
    std::vector<juce::File> drives { engine.getActiveSessionDir(), engine.getRecorder().getBackupDirectory() };
    for (const auto& mirror : engine.getMirrors()) drives.push_back (mirror.root);
    idleRecordTimeInFlight = true;
    idleRecordTimeAskedMs = juce::Time::getMillisecondCounter();
    ++idleRecordTimeReads;

    juce::Component::SafePointer<MainComponent> self (this);
    juce::Thread::launch ([self, drives, key = idleEstimateFor]
    {
        for (const auto& drive : drives)
            if (drive.getFullPathName().isNotEmpty())
                (void) zynforge::VolumeProbe::readVolume (drive);
        juce::MessageManager::callAsync ([self, key]
        {
            if (self == nullptr) return;
            auto& window = *self;
            window.idleRecordTimeInFlight = false;
            // Still between takes, and still the figure pre-flight worked out.
            if (window.engine.isTakeOnDisk() || window.idleEstimateFor != key || key != window.idleEstimateKey())
                return;
            window.engine.refreshDiskMinutesRemaining();
        });
    });
}

// A take held open through a device stop (ride-through) records at the rate it
// started at. The stand-in device JUCE opened meanwhile, or none at all, says
// nothing about it: reading that doubled a 96 kHz take's clock and raised a
// false SAMPLE-RATE MISMATCH beside the notice that the device is held.
double MainComponent::tickDeviceRate()
{
    if (engine.isRidingThroughDeviceStop())
        if (const double take = engine.getTakeSampleRate(); take > 0.0)
            return take;
    if (auto* device = engine.getDeviceManager().getCurrentAudioDevice())
        return device->getCurrentSampleRate();
    return 48000.0;
}

// Timeline position (continues from the take end on a continue), not the new
// file's raw length, so the clock carries on instead of restarting.
juce::int64 MainComponent::takeClockSamples()
{
    auto& player = engine.getPlayer();
    return punchSessionActive && player.isPlaying() ? player.getPositionSamples()
                                                    : engine.getRecordTimelineSamples();
}

double MainComponent::takeClockRate (double deviceRate)
{
    if (useCaptureDaemon && captureSupervisor.isDaemonRecording())
    {
        const auto remote = engine.captureStatus();
        if (remote.source == "daemon" && remote.sampleRate > 0.0)
            return remote.sampleRate;
    }
    return deviceRate;
}

void MainComponent::updateTransportLabels()
{
    auto& player = engine.getPlayer();
    // The session, not the player: a new session has no audio until its first
    // take has stopped.
    const bool sessionOpen = engine.hasSessionFolder();
    sessionLabel.setText (sessionOpen || player.isLoaded()
                              ? "Session: " + (sessionOpen ? engine.getActiveSessionDir().getFileName() : player.getSessionName())
                                    + " (" + juce::String (engine.getRecorder().getNumTracks()) + " tr)"
                              : juce::String ("No session loaded"),
                          juce::dontSendNotification);

    // The player stands still through a plain take, so this clock follows the
    // take instead, or it would sit frozen beside the big one.
    if (engine.isRecording())
    {
        transportLabel.setText (samplesToTimecode (takeClockSamples(), shownTakeRate), juce::dontSendNotification);
        return;
    }
    const auto sr  = player.getSampleRate();
    const auto pos = samplesToTimecode (player.getPositionSamples(), sr);
    const auto tot = samplesToTimecode (player.getTotalLengthSamples(), sr);
    transportLabel.setText (pos + " / " + tot, juce::dontSendNotification);
}

// Compare the device's live sample rate against the session's intended rate
// and warn once per distinct mismatch. A silent mismatch (e.g. the incoming
// Dante clock running 44.1k while the session was created at 48k) would
// capture every track at the wrong speed/pitch, so this is a data-integrity
// guard. We don't pop a modal mid-take (a status-line warning still shows);
// the dialog fires while stopped, which is when the engineer can fix it.
void MainComponent::checkDeviceSampleRate (double deviceSampleRate)
{
    auto setWarning = [this] (const juce::String& warning) { sampleRateWarning = warning; };
    if (deviceSampleRate <= 0.0) { setWarning ({}); return; }

    // With no session there is no rate to disagree with: 48 kHz here is only a
    // launch default, so the next session starts from what the device runs at.
    // A session pinned from the last run but not loaded yet is the same: its
    // rate arrives when it opens (restoreSessionDocuments), and until then the
    // default would raise a mismatch on every launch on a rig not at 48 kHz.
    // RECORD in that gap starts a new folder, which takes the device's rate.
    const bool sessionLoaded = engine.hasSessionFolder() && engine.mixerBelongsTo (engine.getActiveSessionDir());
    if (! sessionLoaded && ! engine.getPlayer().isLoaded() && ! engine.isRecording())
    {
        pendingSampleRate = deviceSampleRate;
        engine.setSessionSampleRate (deviceSampleRate);
        srMismatchWarned = 0.0;
        setWarning ({});
        return;
    }

    // The session's authoritative rate: once a take is loaded that's the
    // recorded files' rate; otherwise it's the rate the session was created
    // at. Either way the comparison catches ANY divergence -- 44.1 / 48 /
    // 88.2 / 96 / 176.4 / 192 -- since it's a numeric difference, not a
    // fixed list.
    const double sessionSR = recordGuardSampleRate();

    // Keep the engine's record-guard rate in lockstep with what we display,
    // so AudioEngine::startRecording refuses a mismatched take from ANY caller.
    engine.setSessionSampleRate (sessionSR);

    const auto fmt = [] (double sr)
    {
        const double k = sr / 1000.0;
        return ((k == std::floor (k)) ? juce::String ((int) k) : juce::String (k, 1)) + " kHz";
    };

    if (std::abs (deviceSampleRate - sessionSR) <= 1.0)
    {
        setWarning ({});   // matched
        srMismatchWarned = 0.0;                                 // re-arm the dialog
        return;
    }

    // Stands in the alarm banner while mismatched.
    // ASCII only -- sample-rate mismatch must stay legible in every UI face.
    // (it rendered as mojibake); the banner's colour carries the alarm.
    setWarning ("! SAMPLE-RATE MISMATCH  device " + fmt (deviceSampleRate)
                + "  vs  session " + fmt (sessionSR) + "  - recording blocked, PLAY refused");

    // One-shot modal, once per distinct device rate, and never mid-take. Never
    // a second one over the first: the banner already says it.
    if (std::abs (deviceSampleRate - srMismatchWarned) < 1.0 || engine.isRecording()
        || (sampleRateNotice != nullptr && sampleRateNotice->isCurrentlyModal (false)))
        return;
    srMismatchWarned = deviceSampleRate;

    auto* aw = new juce::AlertWindow ("Sample-Rate Mismatch",
        "The audio device is running at " + fmt (deviceSampleRate)
        + ", but this session is at " + fmt (sessionSR) + ".\n\n"
        "Recording or playing now would be at the wrong speed and pitch. "
        "Match the device clock (or the incoming Dante / wordclock) to "
        + fmt (sessionSR) + ", or start a new session at "
        + fmt (deviceSampleRate) + ".",
        juce::MessageBoxIconType::WarningIcon);
    aw->setLookAndFeel (&laf);   // grey ZynForge chrome, not JUCE-default navy
    aw->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    zynforge::closesForTake (aw);   // a take that starts behind it gets the banner instead
    sampleRateNotice = aw;
    aw->enterModalState (true, juce::ModalCallbackFunction::create (
        [aw] (int) { std::unique_ptr<juce::AlertWindow> dispose (aw); }), false);
}

// Say so when Trim-Follow is holding a channel back. Shown when the set
// changes, so a desk reading on a channel with no reference is reported as it
// arrives; the Session menu item keeps the count on show.
void MainComponent::serviceTrimFollowNotice()
{
    const auto notice = engine.isTrimFollowEnabled() ? engine.getTrimFollowNotice() : juce::String();
    if (notice == lastTrimFollowNotice) return;
    lastTrimFollowNotice = notice;
    if (notice.isNotEmpty()) showStatus (notice);
}

// A bus held off its outputs is a routing change the engineer did not ask for,
// so say so as it happens. The master strip keeps showing it.
void MainComponent::serviceBusRoutingNotice()
{
    const auto notice = engine.getBusRoutingNotice();
    if (notice == lastBusRoutingNotice) return;
    lastBusRoutingNotice = notice;
    if (notice.isNotEmpty()) showStatus (notice);
}

// Drive the transport from an external timecode master (LTC decoded off an
// audio input, or MTC over MIDI). When the chase source is live we follow it:
// start playback, and resync the playhead whenever it drifts more than ~80 ms
// from the incoming timecode (otherwise free-run so it doesn't stutter). When
// the master parks/stops, we stop the playback we started.
void MainComponent::serviceTimecodeChase()
{
    // Never chase during a live take. startPlayback is already guarded, but the
    // playhead re-seek below (setPositionSamples every tick) would still yank
    // the transport mid-record -- summing the old take into the monitor and
    // desyncing capture. House timecode often runs all night, so a chase left
    // enabled must stay inert while recording.
    if (engine.isRecording())
    {
        chaseWasLive = false;
        chaseParked  = false;
        return;
    }

    if (engine.getChaseMode() == zynforge::AudioEngine::ChaseMode::Off)
    {
        chaseWasLive = false;
        chaseParked  = false;
        return;
    }

    // LOCK holds the transport against every remote, chase included: it neither
    // starts, locates nor stops anything until the session is unlocked. A
    // session job owns the player, so chase waits for that a tick at a time.
    if (engine.areControlsLocked())
    {
        if (! chaseParked)
        {
            chaseParked = true;
            showStatus ("Chase is holding: session is locked");
        }
        return;
    }
    if (sessionIoBusy.load()) return;

    const bool live = engine.isChaseLive();
    const auto parkReason = live ? engine.getChaseParkReason() : juce::String();
    if (parkReason.isNotEmpty())
    {
        // Leave the playhead alone: a locate would clamp to the session end,
        // PLAY would refuse, and every manual locate would be undone a tenth
        // of a second later. Stop what chase started, once, and say why.
        if (! chaseParked)
        {
            chaseParked = true;
            if (chaseWasLive && engine.isPlaying()) engine.stopPlayback();
            showStatus (parkReason);
        }
    }
    else if (live)
    {
        chaseParked = false;
        const double sr = engine.getPlayer().getSampleRate() > 0.0
                            ? engine.getPlayer().getSampleRate() : pendingSampleRate;
        const juce::int64 target = engine.getChaseTargetSamples();

        // Locate BEFORE starting: startPlayback refuses with nothing ahead of
        // the playhead (STOP parks it at the take end).
        const juce::int64 cur   = engine.getPlayer().getPositionSamples();
        const juce::int64 slack = (juce::int64) (0.08 * sr);   // 80 ms lock window
        if (std::llabs ((long long) (cur - target)) > slack)
            engine.getPlayer().setPositionSamples (target);

        if (! engine.isPlaying())
            engine.startPlayback();
    }
    else if (chaseWasLive && engine.isPlaying() && ! engine.isKeepRollingOnSyncLoss())
    {
        // Timecode master stopped -> park the transport (unless the engineer
        // chose to keep rolling through a sync dropout).
        engine.stopPlayback();
    }
    chaseWasLive = live;
}
