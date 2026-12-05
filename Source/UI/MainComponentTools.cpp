// Session utility methods on MainComponent. Extracted from
// MainComponent.cpp as part of the 2026-05-25 god-class split (part 5).
//
// Includes: togglePunchMode + servicePunch (loop-region punch-in/out),
// writeSoundcheckReport (JSON dump of
// per-track levels and band energies), showSessionInfo (read-only summary).

#include "MainComponent.h"
#include "../Audio/AtomicFile.h"
#include "../Audio/CrashReportScan.h"
#include "../Audio/QcAnalyzer.h"
#include "../Audio/SongDetector.h"
#include "../Audio/SpectrumBands.h"
#include "../Capture/DeviceState.h"
#include "FloatingLaunch.h"
#include "QcReportDialog.h"
#include "SessionInfoDialog.h"
#include "SessionProjPath.h"

#include <algorithm>
#include <map>
#include <set>

using namespace zynforge;

namespace
{
    // A song scan's markers replacing the last scan's, as one undo step. Each
    // direction takes out one set, by id, and puts the other back. What it
    // takes out is kept as it is then, so a marker renamed since survives the
    // next redo; one deleted since does not come back.
    struct SongMarkersAction final : public juce::UndoableAction
    {
        SongMarkersAction (MarkersManager& m, std::vector<Marker> replaced, std::vector<Marker> dropped)
            : markers (m), before (std::move (replaced)), after (std::move (dropped)) {}

        bool perform() override
        {
            if (firstRun) { firstRun = false; return true; }   // already applied
            swapIn (before, after);
            return true;
        }
        bool undo() override { swapIn (after, before); return true; }

        void swapIn (std::vector<Marker>& out, const std::vector<Marker>& in)
        {
            std::vector<Marker> kept, taken;
            for (const auto& m : markers.getAll())
            {
                const bool goes = std::any_of (out.begin(), out.end(),
                                               [&m] (const Marker& o) { return o.runtimeId == m.runtimeId; });
                (goes ? taken : kept).push_back (m);
            }
            out = std::move (taken);
            kept.insert (kept.end(), in.begin(), in.end());
            markers.replaceAll (std::move (kept));
        }

        MarkersManager& markers;
        std::vector<Marker> before, after;
        bool firstRun { true };
    };

    // Where each take plays on the timeline, by file: every clip of every strip
    // that plays it. QC reads the take files, and their sample positions stop
    // being timeline positions after a Crop, a Ripple Delete or a moved clip. A
    // take some strip plays whole, never arranged, is left out: file time is then
    // timeline time.
    std::map<juce::String, std::vector<qc::TimelineSpan>> qcTimeline (AudioEngine& engine)
    {
        std::map<juce::String, std::vector<qc::TimelineSpan>> placed;
        std::set<juce::String> whole;
        const int tracks = juce::jmax (engine.getRecorder().getNumTracks(), engine.getPlayer().getNumTracks());
        for (int t = 0; t < tracks; ++t)
        {
            const auto* clips = engine.tryClipsFor (t);
            juce::File own;
            bool ownLooked = false;
            const auto ownTake = [&]
            {
                if (! ownLooked) { own = engine.getTrackAudioFile (t); ownLooked = true; }
                return own;
            };
            if (clips == nullptr)
            {
                // Every clip deleted plays none of the take; never arranged, all of it.
                if (const auto take = ownTake(); take != juce::File())
                {
                    if (engine.isTrackArrangementEmpty (t)) placed[take.getFullPathName()];
                    else                                    whole.insert (take.getFullPathName());
                }
                continue;
            }
            for (const auto& c : *clips)
            {
                const auto file = c.audioFile != juce::File() ? c.audioFile : ownTake();
                if (file == juce::File() || c.fileLengthSamples <= 0) continue;
                placed[file.getFullPathName()].push_back ({ c.fileStartSamples, c.fileLengthSamples, c.timelineStartSamples });
            }
        }
        for (const auto& file : whole) placed.erase (file);
        return placed;
    }
}

void MainComponent::togglePunchMode()
{
    const bool on = ! engine.isPunchModeOn();
    if (on && daemonModeActive())
    {
        showStatus ("PUNCH mode needs in-process capture -- the capture daemon cannot punch");
        return;
    }
    engine.setPunchModeOn (on);
    if (on)
    {
        auto& player = engine.getPlayer();
        const auto pos = player.getPositionSamples();
        // Only crossing into the range punches, never turning the mode on
        // inside it.
        wasInsidePunch = player.isRangeArmed() && pos >= player.getLoopStart() && pos < player.getLoopEnd();
        showStatus (player.isRangeArmed()
                        ? "Punch mode ON -- press PLAY; the armed tracks punch through the selected range"
                        : "Punch mode ON -- select a range in EDIT, then press PLAY");
    }
    else
    {
        // Only a punch ends here. A live take keeps its two-tap STOP.
        const bool punchRolling = (punchWindowTakeActive || punchSessionActive) && engine.isRecording();
        if (punchRolling) stopActiveCaptureAsync (false);
        if (! punchRolling && ! captureMetadataPending) showStatus ("Punch mode OFF");
    }
}

// A punch take holds the playhead (SessionPlayer::setSeekLocked), so the
// player ignores jumps. Say so rather than doing nothing visible.
bool MainComponent::playheadLockedForPunch()
{
    if (! engine.getPlayer().isSeekLocked()) return false;
    showStatus ("Punch recording -- the playhead stays put until STOP");
    return true;
}

void MainComponent::servicePunch()
{
    auto& player = engine.getPlayer();
    if (! player.isLoaded()) return;
    const auto pos    = player.getPositionSamples();
    if (punchSessionActive)
    {
        if (sessionIoBusy.load()) return;
        // Selection recording opened before pre-roll began. The audio callback
        // admitted exactly [in,out), so this timer only finalises the file and
        // starts post-roll; it no longer decides which samples hit disk.
        if (engine.isRecording() && pos < punchOutSample && ! player.isPlaying())
        {
            // The transport stopped short of the out point, whatever stopped
            // it: the punch ends here, as STOP ends it. No post-roll, no
            // playback starting by itself, and only what was crossed replaced.
            const bool nothingReplaced = pos <= punchInSample;
            juce::Component::SafePointer<MainComponent> self (this);
            stopActiveCaptureAsync (false, [self, nothingReplaced] (bool saved)
            {
                if (self == nullptr || ! saved) return;
                self->showStatus (nothingReplaced
                    ? "Punch stopped before the punch-in -- nothing was replaced"
                    : "Punch stopped early -- replaced from the punch-in to where the transport stopped");
            });
            engine.stopPlayback();
            engine.setPunchModeOn (false);
            punchSessionActive = false;
            return;
        }
        if (engine.isRecording() && pos >= punchOutSample)
        {
            juce::Component::SafePointer<MainComponent> self (this);
            stopActiveCaptureAsync (false, [self] (bool saved)
            {
                if (self == nullptr || ! self->punchSessionActive) return;
                if (! saved)
                {
                    self->engine.stopPlayback();
                    self->engine.setPunchModeOn (false);
                    self->punchSessionActive = false;
                    return;
                }
                auto& playback = self->engine.getPlayer();
                playback.setPositionSamples (self->punchOutSample);
                self->engine.startPlayback();
            });
        }
        return;
    }
    // A range nobody selected this run never punches, even in PUNCH mode.
    const auto inside = player.isRangeArmed() && pos >= player.getLoopStart() && pos < player.getLoopEnd();

    // A save owns the session and the engine refuses a take until it ends, so
    // the punch-in waits for it. A window that passes first is reported, not
    // skipped in silence. A rolling take is never held: its punch-out runs.
    if (sessionIoBusy.load() && ! engine.isRecording())
    {
        if (inside && player.isPlaying()) punchInWaiting = true;
        else if (punchInWaiting)
        {
            punchInWaiting = false;
            showStatus ("Punch-in missed -- a session save ran through the whole punch window");
        }
        return;
    }
    punchInWaiting = false;

    if (inside && ! wasInsidePunch && player.isPlaying())
    {
        // Crossed into the punch window -- punch-in on every track armed right
        // now, as the R buttons show: startRecording freezes those arms as in
        // any take. Fresh audio goes into the CURRENT session and is spliced
        // into the existing take at the punch-in point (audio before the
        // punch-in and after the punch-out is preserved). The rest keep
        // playing back.
        if (! engine.isRecording())
        {
            const auto sessionDir = engine.getActiveSessionDir();
            if (! sessionDir.isDirectory())
            {
                // No take to punch into -- punch-in only overdubs an existing
                // session. (A fresh recording uses normal RECORD.)
                showStatus ("Punch-in needs a loaded session with a take");
                wasInsidePunch = inside;
                return;
            }
            if (sessionLocked || daemonModeActive())
            {
                showStatus (sessionLocked ? "Punch-in refused -- session is LOCKed"
                                          : "Punch-in refused -- the capture daemon cannot punch");
                wasInsidePunch = inside;
                return;
            }
            // Rolling, so there is no asking. An answer already given stands.
            const auto deviceQuestion = engine.getRecordDeviceQuestion (sessionDir.getFullPathName());
            if (deviceQuestion.needed)
            {
                showStatus ("Punch-in refused -- " + deviceQuestion.refusal);
                wasInsidePunch = inside;
                return;
            }
            // Multi-part takes (auto-split, or built up by continue-recording)
            // are fine now: the splice reads the whole take via ConcatReader and
            // flattens it on stop, so no refusal here.
            // Splice at the ACTUAL playhead where recording begins (one timer
            // tick past loopStart), so the captured audio lands at the right
            // timeline position instead of being nudged earlier to loopStart.
            const auto punchAt = player.getPositionSamples();
            engine.armPunchIn (punchAt);
            // The callback ends the capture at the out point to the sample.
            // This timer only closes the take, whenever it next gets to run.
            engine.setCaptureWindow (punchAt, player.getLoopEnd());
            if (! engine.startRecording (sessionDir))
            {
                engine.clearCaptureWindow();
                engine.getRecorder().cancelPunchIn();
                const auto why = engine.getRecorder().getStartError();
                showRecordRefusal ("Punch-in failed -- existing take is untouched"
                                   + (why.isNotEmpty() ? " (" + why + ")" : juce::String()));
                wasInsidePunch = inside;
                return;
            }
            punchWindowTakeActive = true;
            lastCaptureFinalizationError.clear();
        }
    }
    else if ((! inside || ! player.isPlaying()) && punchWindowTakeActive && engine.isRecording())
    {
        // Crossed out, or the transport stopped short of the punch-out -- stop
        // recording cleanly (the splice replaces the punched region; audio
        // after the punch-out is preserved). A take this window did not open
        // is not its to end.
        juce::Component::SafePointer<MainComponent> self (this);
        stopActiveCaptureAsync (false, [self] (bool saved)
        {
            if (self == nullptr || saved) return;
            self->engine.stopPlayback();
            self->engine.setPunchModeOn (false);
            self->punchSessionActive = false;
        });
    }
    wasInsidePunch = inside;
}

void MainComponent::servicePunchSession()
{
    if (captureMetadataPending) return;
    // Drives a RECORD-button-triggered selection punch through its tail.
    // servicePunch() above does the actual in/out record; this just ends the
    // session: once recording has stopped (punched out) and the post-roll has
    // played, OR the take reached its end, OR the user stopped, stop the
    // transport and tear the punch arming down.
    auto& player = engine.getPlayer();
    const auto pos = player.getPositionSamples();
    const bool punchedOut = ! engine.isRecording();
    const bool done = (! player.isPlaying())
                   || (punchedOut && pos >= punchPostRollEnd)
                   || (pos >= player.getTotalLengthSamples());
    if (! done) return;

    const bool hadCapture = engine.isRecording();
    if (hadCapture) stopActiveCaptureAsync (false); // safety net
    engine.stopPlayback();
    engine.setPunchModeOn (false);
    punchSessionActive = false;
    if (! hadCapture && lastCaptureFinalizationError.isEmpty()) showStatus ("Punch complete");
}

// Analysis reads every take file in full on the capture drive. Never while a
// take (local or daemon) is writing there, or beside another session job.
bool MainComponent::refuseAnalysisNow()
{
    if (engine.isRecording() || captureMetadataPending)
    { showStatus ("Analysis runs after recording stops -- it reads every take file"); return true; }
    if (sessionIoBusy.load())
    { showStatus ("Wait for the session operation to finish"); return true; }
    if (analysisBusy.load())
    { showStatus ("An analysis is already running"); return true; }
    return false;
}

// RECORD must never wait for a report, so a scan holds its own reservation
// rather than the session's, and the take cancels the scan. Polled from the
// timer because a take can start from the button, a remote or a punch window.
void MainComponent::cancelAnalysisForTake()
{
    if (analysisBusy.load() && engine.isRecording()) analysisJobs.cancel();
}

// A report dialog is modal: over a live take it would stand between the
// engineer and STOP.
bool MainComponent::analysisResultWanted (const juce::File& scannedSession)
{
    if (engine.isRecording() || captureMetadataPending)
    {
        showStatus ("Analysis stopped for the take -- run it again after recording");
        return false;
    }
    if (engine.getActiveSessionDir() != scannedSession)
    {
        showStatus ("Analysis finished for the previous session; nothing was changed");
        return false;
    }
    return true;
}

void MainComponent::runQcAnalysis()
{
    if (refuseAnalysisNow()) return;
    const auto sessionDir = engine.getActiveSessionDir();
    if (! sessionDir.isDirectory())
    {
        showStatus ("Open or create a session before running QC");
        return;
    }

    const auto takes = zynforge::qc::sessionTakeEntries (sessionDir);
    if (takes.empty())
    {
        showStatus ("No recorded audio to QC -- record a take first.");
        return;
    }

    showStatus ("Running post-show QC (peak / LUFS / clipping / noise floor)...");

    // Snapshot names so the worker never touches engine state.
    juce::StringArray names;
    for (int i = 0; i < engine.getRecorder().getNumTracks(); ++i)
        names.add (engine.getRecorder().getTrack (i).name);
    const auto timeline = qcTimeline (engine);

    juce::Component::SafePointer<MainComponent> self (this);
    analysisJobs.start ([self, sessionDir, takes, names, timeline] (const std::atomic<bool>& cancel)
                        -> zynforge::SessionJobRunner::Completion
    {
        // A take stops a scan, and so does the engineer's own Cancel.
        const auto stopped = [self]
        {
            if (self == nullptr) return;
            self->showStatus (self->engine.isRecording() || self->captureMetadataPending
                                  ? "QC stopped: a take started. No report was written."
                                  : "QC cancelled. No report was written.");
        };

        const auto step = std::atomic_load (&MainComponent::analysisStepForTests);
        std::vector<zynforge::qc::TrackQc> results;
        for (size_t k = 0; k < takes.size(); ++k)
        {
            const auto& take = takes[k];
            const int idx = take.trackIndex;
            // A show can be 100 GB on a slow drive: say where the scan is, and
            // how to stop it.
            juce::MessageManager::callAsync ([self, line = "QC: reading track " + juce::String ((int) k + 1) + " of "
                                                           + juce::String ((int) takes.size())
                                                           + " (File > Cancel post-show QC to stop)"]
            { if (self != nullptr) self->showStatus (line); });
            if (step != nullptr) (*step)();
            // A take with no main file to read, or two that claim the strip,
            // is reported as not read, never left out.
            zynforge::qc::TrackQc q;
            if (take.problem.isNotEmpty()) { q.file = take.file; q.error = take.problem; }
            else q = zynforge::qc::analyzeFile (take.file, &cancel);
            if (cancel.load (std::memory_order_relaxed)) return stopped;
            q.trackIndex = idx;
            q.name = (idx < names.size() && names[idx].isNotEmpty()) ? names[idx]
                   : take.file != juce::File() ? take.file.getFileNameWithoutExtension()
                                               : juce::String ("Track ") + juce::String (idx + 1);
            if (take.file != juce::File())
                if (const auto placed = timeline.find (take.file.getFullPathName()); placed != timeline.end())
                {
                    q.arranged = true;
                    q.timeline = placed->second;
                }
            results.push_back (std::move (q));
        }

        // Recorder dropout count from the integrity manifest, if present.
        juce::int64 missed = -1;
        const auto reportFile = sessionDir.getChildFile ("session.report.json");
        if (reportFile.existsAsFile())
        {
            const auto v = juce::JSON::parse (reportFile);
            if (v.hasProperty ("missedSamples"))
                missed = (juce::int64) v.getProperty ("missedSamples", -1);
        }

        if (cancel.load (std::memory_order_relaxed)) return stopped;

        // Write the morning-after text report next to the exports.
        const auto exportDir = sessionDir.getChildFile ("Export Files");
        exportDir.createDirectory();
        const auto stamp = juce::Time::getCurrentTime().formatted ("%Y-%m-%d_%H%M%S");
        const auto reportTxt = exportDir.getChildFile ("QC Report " + stamp + ".txt");
        const bool reportSaved = zynforge::atomicfile::writeText (
            reportTxt, zynforge::qc::reportText (sessionDir.getFileName(), results, missed));

        juce::String summary = zynforge::qc::statusSummary (results, missed)
            + (reportSaved ? ". Saved " + reportTxt.getFileName() + "."
                           : ". WARNING: report file could not be saved.");

        return [self, summary, results, sessionDir] () mutable
        {
            if (self == nullptr || ! self->analysisResultWanted (sessionDir)) return;
            self->showStatus (summary);
            zynforge::QcReportDialog::launch (std::move (results));
        };
    }, "post-show QC");
}

void MainComponent::promptConsoleConnect()
{
    if (consoleLink.isConnected())
    {
        consoleLink.disconnect();
        showStatus ("Console link closed");
        return;
    }

    // Disconnecting opens nothing; the connect prompt is a modal.
    if (waitsForTake ("Console connect")) return;

    auto* props = engine.getAppProps();
    const auto lastHost = props != nullptr
        ? props->getValue ("consoleHost", "192.168.1.10")
        : juce::String ("192.168.1.10");
    const int lastProfile = props != nullptr ? props->getIntValue ("consoleProfile", 0) : 0;

    // After a lost link this is the way to its warning, which otherwise stood
    // until a reconnect worked (all show, with the desk gone for good).
    const bool linkLost = consoleLink.wasLinkLost();
    auto* aw = new juce::AlertWindow ("Connect to console",
                                      (linkLost ? "The link to " + consoleLink.getLostHost() + " was lost. Connect "
                                                  "again, or Dismiss Warning to clear CONSOLE LINK LOST.\n\n"
                                                : juce::String())
                                      + "Pick your console family and enter its IP. The X32 / M32 "
                                        "is driven fully over OSC (repatch + head-amp gains); the "
                                        "large-format desks use their own Virtual Soundcheck mode.",
                                      juce::MessageBoxIconType::NoIcon);
    aw->setLookAndFeel (&laf);   // grey ZynForge chrome, not JUCE default

    const auto profiles = zynforge::consoleProfiles();
    juce::StringArray profileNames;
    for (auto& p : profiles) profileNames.add (p.displayName);
    aw->addComboBox ("console", profileNames, "Console:");
    if (auto* cb = aw->getComboBoxComponent ("console"))
        cb->setSelectedItemIndex (juce::jlimit (0, profileNames.size() - 1, lastProfile),
                                  juce::dontSendNotification);

    aw->addTextEditor ("host", lastHost, "Console IP:");
    dialog::primeNameEditor (*aw, "host");
    aw->addButton ("Connect", 1, juce::KeyPress (juce::KeyPress::returnKey));
    if (linkLost) aw->addButton ("Dismiss Warning", 2);
    aw->addButton ("Cancel",  0, juce::KeyPress (juce::KeyPress::escapeKey));
    zynforge::closesForTake (aw);

    juce::Component::SafePointer<MainComponent> self (this);
    aw->enterModalState (true,
        juce::ModalCallbackFunction::create ([self, aw, profiles] (int result)
        {
            std::unique_ptr<juce::AlertWindow> dispose (aw);
            if (self == nullptr) return;
            if (result == 2)
            {
                self->consoleLink.disconnect();   // nothing open: clears the report only
                self->showStatus ("Console link warning dismissed -- names and scene markers stay off until you connect");
                return;
            }
            if (result != 1) return;
            const auto host = aw->getTextEditorContents ("host").trim();
            if (host.isEmpty()) return;

            const int profileIdx = aw->getComboBoxComponent ("console") != nullptr
                ? juce::jlimit (0, (int) profiles.size() - 1,
                                aw->getComboBoxComponent ("console")->getSelectedItemIndex())
                : 0;
            self->consoleLink.setProfile (profiles[(size_t) profileIdx].kind);

            if (! self->consoleLink.connect (host))
            {
                self->showStatus (zynforge::oscwire::normaliseSourceIp (host).isEmpty()
                    ? "Enter the console's IP address as numbers, like 192.168.1.50"
                    : "Console link failed -- check the IP and the network");
                return;
            }
            zynforge::updateSettings (self->engine.getAppProps(), [&] (juce::PropertiesFile& p)
            {
                p.setValue ("consoleHost", host);
                p.setValue ("consoleProfile", profileIdx);
            });
            // Pull the channel names straight away so the session labels
            // itself the moment the desk is reachable.
            if (self->consoleLink.getProfile().canReadNames)
            {
                const int n = juce::jlimit (1, 64,
                    juce::jmax (8, self->engine.getRecorder().getNumTracks()));
                self->consoleLink.requestChannelNames (n);
            }

            // For a native-VSC desk, point the engineer at the console.
            if (! self->consoleLink.getProfile().canRepatch
                && self->consoleLink.getProfile().note.isNotEmpty())
                self->showStatus (self->consoleLink.getProfile().displayName + " -- "
                            + self->consoleLink.getProfile().note);
            self->loadConsoleStateAfterConnect (host);
        }), false);
}

// Show-night state saved with the session (stage patch + gains) comes back
// automatically on VSC day. During a take that read would go to the take's
// drive from this thread, so it waits: the 10 Hz tick loads it after STOP.
void MainComponent::loadConsoleStateAfterConnect (const juce::String& host)
{
    const auto sess = engine.getActiveSessionDir();
    const bool mayRead = ! engine.isTakeOnDisk();
    consoleLink.setSessionDir (sess, mayRead);
    if (mayRead && sess.isDirectory() && consoleLink.loadFrom (sess))
        showStatus ("Console link open: " + host + " -- loaded saved patch + gains from session");
}

void MainComponent::wireConsoleLink()
{
    juce::Component::SafePointer<MainComponent> self (this);
    consoleLink.onStatus = [self] (const juce::String& s)
    { if (self != nullptr) self->showStatus (s); };

    // A channel name lands on the matching strip, so takes arrive labelled
    // instead of "1, 2, 3". Routed through the engine's capture-aware path so
    // "New session from console" can also collect names for channels that
    // don't exist yet.
    consoleLink.onChannelName = [self] (int ch1, const juce::String& name)
    {
        if (self == nullptr || name.trim().isEmpty()) return;
        self->engine.getRemotes().onConsoleChannelName (ch1, name.trim());
    };

    consoleLink.onSceneRecalled = [self] (int sceneIdx, const juce::String& sceneName)
    {
        if (self != nullptr)
            self->engine.getRemotes().onConsoleScene (sceneIdx, sceneName, zynforge::scenefollow::Path::ConsoleLink);
    };

    consoleLink.onStereoLink = [self] (int leftCh1, bool linked)
    { if (self != nullptr) self->engine.getRemotes().onConsoleStereoLink (leftCh1, linked); };

    // Saved when the capture is complete, however long the desk took. A fixed
    // wait decided once and said "captured" for replies that came after it.
    // Only a COMPLETE capture is saved: a partial one would restore only some
    // channels and leave the rest at soundcheck settings.
    consoleLink.onGainCaptureFinished = [self] (bool complete)
    {
        if (self == nullptr) return;
        auto& link = self->consoleLink;
        const int got = link.getLastCaptureReplyCount();
        if (! complete)
        {
            // The link put back the last complete set, if there was one.
            const juce::String kept (link.isGainCaptureComplete() ? " The gains captured before are kept for Restore." : "");
            self->showStatus ((got == 0 ? juce::String ("No head-amp replies from the console -- gains not saved")
                                        : juce::String (got) + " of the requested head-amp gains came back -- PARTIAL capture "
                                          "NOT saved. Check the console link and capture again.") + kept);
            return;
        }
        const auto sess = self->engine.getActiveSessionDir();
        if (self->engine.isTakeOnDisk())
        {
            link.saveInBackground (sess);
            self->showStatus (juce::String (got) + " head-amp gains captured");
        }
        else if (sess.isDirectory() && link.saveTo (sess))
            self->showStatus (juce::String (got) + " head-amp gains captured -> "
                              + zynforge::ConsoleLink::kStateFileName);
        else
            self->showStatus (juce::String (got) + " head-amp gains captured, but NOT saved -- open a session and capture again");
    };

    consoleLink.onTraffic = [self] (const juce::String& line)
    { if (self != nullptr) self->engine.getRemotes().logOsc (line); };

    consoleLink.takeHoldsDesk = [self]
    { return self != nullptr && (self->engine.isTakeOnDisk() || self->captureMetadataPending); };
}

// A repatch or a head-amp write changes what the take records, so neither goes
// to the desk while one rolls, whoever asks.
bool MainComponent::refuseConsoleWriteDuringTake()
{
    if (! engine.isRecording() && ! captureMetadataPending) return false;
    showStatus ("Console changes wait until the take has stopped");
    return true;
}

void MainComponent::consoleToggleSoundcheck()
{
    if (refuseConsoleWriteDuringTake()) return;
    if (! consoleLink.isConnected()) { showStatus ("Connect to the console first"); return; }
    const auto sess = engine.getActiveSessionDir();
    consoleLink.setSessionDir (sess);
    if (consoleLink.isOnSoundcheckPatch())
        consoleLink.exitSoundcheck();
    else if (! sess.isDirectory())
        showStatus ("Open a session first -- the show patch is saved with it before the console moves");
    else
        consoleLink.enterSoundcheck();
}

// Pre-flight's fix for a desk on the soundcheck patch. The checklist stays
// open while the desk can move (the menu bar is live behind it), so this
// never toggles: a desk already back on stage is left where it is.
void MainComponent::consoleReturnToStage()
{
    if (refuseConsoleWriteDuringTake()) return;
    if (! consoleLink.isConnected()) { showStatus ("Connect to the console first"); return; }
    if (! consoleLink.isOnSoundcheckPatch())
    {
        showStatus ("The desk is already back on the stage patch");
        return;
    }
    consoleLink.setSessionDir (engine.getActiveSessionDir());
    consoleLink.exitSoundcheck();
}

void MainComponent::consoleCheckDeskPatch()
{
    if (! consoleLink.isConnected()) { showStatus ("Connect to the console first"); return; }
    consoleLink.setSessionDir (engine.getActiveSessionDir(), ! engine.isTakeOnDisk());
    consoleLink.checkDeskPatch();
}

void MainComponent::consoleCaptureGains()
{
    if (! consoleLink.isConnected()) { showStatus ("Connect to the console first"); return; }
    consoleLink.setSessionDir (engine.getActiveSessionDir(), ! engine.isTakeOnDisk());
    // jlimit(1, ...) turned an empty session into a 1-channel poll, which then
    // "captured" a single head-amp and saved it as the show's gains.
    const int tracks = engine.getRecorder().getNumTracks();
    if (tracks <= 0)
    {
        showStatus ("No channels yet -- build the session before capturing head-amp gains");
        return;
    }
    const int n = juce::jlimit (1, 32, tracks);
    // Saved by consoleLink.onGainCaptureFinished (wireConsoleLink).
    consoleLink.captureGains (n);
}

void MainComponent::consoleRestoreGains()
{
    if (refuseConsoleWriteDuringTake()) return;
    if (! consoleLink.isConnected()) { showStatus ("Connect to the console first"); return; }
    consoleLink.setSessionDir (engine.getActiveSessionDir());
    if (consoleLink.getCapturedGains().empty())
    {
        showStatus ("No captured gains in this session -- capture them on show night first");
        return;
    }
    consoleLink.restoreGains();
}

// Order matters: strips cannot be resized once the engine reports a take, so the
// session has to be adopted first.
void MainComponent::adoptRollingDaemonTake (const zynforge::EngineStatus& status, juce::int64 receivedAtMs)
{
    daemonStartUnansweredMs = 0;
    daemonTakeAdopted = true;
    engine.setExternalCaptureStatus (status, receivedAtMs);
    // Before the take is marked as rolling: the session swap refuses under one,
    // which is also what makes a reattach in the same window leave the mixer be.
    adoptDaemonTakeSession (status);
    if (status.sessionPath.isNotEmpty())
        engine.beginExternalTake (juce::File (status.sessionPath), status.sampleRate);
    else
        engine.setExternalRecording (true);
    twinLink.noteLocalTakeAdopted();
}

void MainComponent::connectCaptureDaemon (bool announceReattach)
{
    captureSupervisor.onDaemonDied = [this] (bool wasRecording)
    {
        // The link may have dropped while the daemon continues to capture.
        // Retain the transport guard, but never show its old metrics as live.
        engine.invalidateExternalCaptureStatus();
        engine.setExternalRecording (wasRecording);
        daemonLinkLost = true;
        nextDaemonProbeMs = juce::Time::getMillisecondCounter();
        daemonProbeDelayMs = 1000;
        showStatus (wasRecording
            ? "!! CAPTURE DAEMON UNAVAILABLE MID-TAKE -- may still be recording. Reconnect and verify before touching storage."
            : "Capture daemon connection lost or process exited.");
    };
    // A daemon of another build kept at attach (rolling, or too busy to show
    // it was idle) is swapped for this build's by the supervisor's tick, never
    // under a take this window has in hand.
    captureSupervisor.mayReplaceOtherBuild = [this]
    {
        return ! engine.isRecording() && ! engine.isCaptureFinalizing() && ! captureMetadataPending
            && pendingMetadataSaves == 0 && daemonStartUnansweredMs == 0 && ! daemonLinkLost;
    };
    captureSupervisor.onOtherBuildReplaced = [this] (bool started)
    {
        daemonTakeAdopted = false;
        showStatus (started
            ? "Capture daemon from another build of this app replaced -- RECORD now runs in this build's daemon."
            : "The capture daemon from another build of this app quit, but this build's could not be started ("
                  + captureSupervisor.lastConnectError + "). RECORD tries again.");
    };

    if (! captureSupervisor.connectOrLaunch (captureDaemonPort))
    {
        useCaptureDaemon = false;
        showStatus ("Capture daemon unavailable -- RECORD now runs inside this app, with no crash protection.");
        if (! s_testConstruct)   // the status line says it too, so a take may close it
            askClosesForTake (juce::MessageBoxOptions()
                                  .withIconType (juce::MessageBoxIconType::WarningIcon)
                                  .withTitle ("Recording without the capture daemon")
                                  .withMessage (captureSupervisor.lastConnectError
                                      + "\n\nRECORD now runs inside this app, so a crash here ends the take. "
                                        "Turn the capture daemon back on from the Session menu to try again.")
                                  .withButton ("OK"),
                              {});
        return;
    }

    // Phase 2: if a daemon left rolling by a previous GUI is mid-take,
    // adopt it -- the engineer sees the take immediately.
    juce::Thread::sleep (250);   // let the first status push land
    if (captureSupervisor.isDaemonRecording())
    {
        adoptDaemonTake (captureSupervisor.lastStatus(), announceReattach);
        // Kept because it is rolling (connectOrLaunch replaces only an idle one).
        if (captureSupervisor.helperIsOtherBuild())
            showStatus ("REATTACHED to a take rolling in a capture daemon from another build of this app -- "
                        "STOP closes it normally. This build's daemon takes over once it is idle.");
    }
    // Kept because it could not be shown to be idle: it sent no status (one
    // closing a take sends none until it is done), or it did not answer Quit.
    // Named here, refused for RECORD, and replaced once it is idle.
    else if (captureSupervisor.keepsOtherBuild())
        showStatus ("A capture daemon from another build of this app is still busy -- it is replaced with this "
                    "build's as soon as it is idle. RECORD waits until then.");
    else
        showStatus (captureSupervisor.didReplaceOtherBuild()
            ? "Capture daemon from another build of this app replaced -- RECORD now runs out-of-process."
            : captureSupervisor.didLaunch()
            ? "Capture daemon launched (experimental) -- RECORD now runs out-of-process."
            : "Attached to running capture daemon -- RECORD now runs out-of-process.");
}

void MainComponent::adoptDaemonTake (const zynforge::EngineStatus& status, bool announce)
{
    adoptRollingDaemonTake (status, captureSupervisor.lastStatusAtMs());
    if (announce)
        showStatus ("REATTACHED to a rolling capture-daemon take -- STOP closes it normally.");
}

MainComponent::LostDaemon MainComponent::resolveLostDaemon()
{
    using Reattach = zynforge::capture::CaptureSupervisor::Reattach;
    switch (captureSupervisor.reattach())
    {
        case Reattach::attached:
            daemonLinkLost = false;
            daemonTakeAdopted = false;   // the next fresh status says what it is doing
            return LostDaemon::back;
        case Reattach::nothingThere:
        {
            // Nothing listening proves nothing while a helper still holds the
            // take's claim: one that is exiting closes its port first and its
            // files last. Calling it gone would start recovery on files it is
            // still closing.
            const auto status = captureSupervisor.lastStatus();
            const auto session = status.sessionPath.isNotEmpty() ? juce::File (status.sessionPath)
                                                                 : engine.getActiveSessionDir();
            if (session != juce::File() && zynforge::capture::identity::TakeClaim::isHeld (session))
                break;
            daemonLinkLost = false;
            captureSupervisor.forgetRollingTake();
            return LostDaemon::gone;
        }
        case Reattach::noAnswer:
            break;
    }
    // A probe of a daemon that will not answer waits out the handshake on this
    // thread, so the retries back off.
    daemonProbeDelayMs = juce::jmin (daemonProbeDelayMs * 2, (juce::uint32) 30000);
    nextDaemonProbeMs = juce::Time::getMillisecondCounter() + daemonProbeDelayMs;
    return LostDaemon::unknown;
}

// The timer's half: a daemon that is alive comes back by itself, and one that
// died is known to have died, without the engineer having to ask.
void MainComponent::serviceLostDaemon()
{
    if (! daemonLinkLost || captureSupervisor.isAttached() || captureSupervisor.isStopInFlight()) return;
    if ((juce::int32) (juce::Time::getMillisecondCounter() - nextDaemonProbeMs) < 0) return;
    if (resolveLostDaemon() == LostDaemon::gone && engine.isExternalRecording())
        endDaemonTake (kDaemonGoneMidTake, false, {});
}

bool MainComponent::lostDaemonTakeUnknown() const
{
    return useCaptureDaemon && ! captureSupervisor.isAttached()
        && (engine.isExternalRecording() || captureSupervisor.isDaemonRecording());
}

void MainComponent::reconnectCaptureDaemon()
{
    if (captureSupervisor.isStopInFlight())
    {
        showStatus ("Wait for STOP to finish");
        return;
    }
    const auto link = captureSupervisor.isAttached() ? LostDaemon::back : resolveLostDaemon();
    if (link == LostDaemon::back)
    {
        showStatus ("Capture daemon reconnected.");
        return;
    }
    if (link == LostDaemon::unknown)
    {
        showStatus ("Capture daemon is not answering, and something holds its port. Any take it was rolling "
                    "has not been stopped. Turn the capture daemon off to record in-process.");
        return;
    }
    if (engine.isExternalRecording())
    {
        endDaemonTake (kDaemonGoneMidTake, false, {});
        return;
    }
    // Nothing is listening, so a launch here cannot be a twin.
    showStatus (captureSupervisor.connectOrLaunch (captureDaemonPort)
        ? "Capture daemon restarted -- RECORD runs out-of-process again."
        : "Capture daemon could not be restarted. Turn it off to record in-process.");
}

// Never stops anything: the daemon cannot be reached. Whatever it was doing it
// goes on doing, and this window stops claiming to know.
void MainComponent::leaveLostDaemon()
{
    captureSupervisor.forgetRollingTake();
    engine.invalidateExternalCaptureStatus();
    engine.setExternalRecording (false);
    daemonTakeAdopted = false;
    daemonLinkLost = false;
}

void MainComponent::disableCaptureDaemon()
{
    captureSupervisor.shutdown();
    useCaptureDaemon = false;
    zynforge::updateSettings (engine.getAppProps(), [] (juce::PropertiesFile& p)
                              { p.setValue ("useCaptureDaemon", false); });
}

void MainComponent::toggleCaptureDaemon()
{
    if (captureSupervisor.isStopInFlight())
    {
        showStatus ("Wait for STOP to finish");
        return;
    }
    if (useCaptureDaemon)
    {
        if (lostDaemonTakeUnknown() && resolveLostDaemon() == LostDaemon::gone && engine.isExternalRecording())
            endDaemonTake (kDaemonGoneMidTake, false, {});
        if (lostDaemonTakeUnknown())
        {
            constexpr int kTurnOff = 1, kCancel = 2;
            auto* aw = new juce::AlertWindow ("Capture daemon is not answering",
                                              "A take may still be rolling in the capture daemon. Turning daemon "
                                              "mode off does not stop it, and this window will no longer watch it.",
                                              juce::MessageBoxIconType::WarningIcon, this);
            aw->setLookAndFeel (&laf);
            aw->addButton ("Turn Off, Leave It Rolling", kTurnOff);
            aw->addButton ("Cancel", kCancel, juce::KeyPress (juce::KeyPress::escapeKey));
            juce::Component::SafePointer<MainComponent> self (this);
            // modal-over-take-ok: asked only while a lost daemon may own the take, so
            // no local take can start behind it; Cancel is the default answer.
            aw->enterModalState (true, juce::ModalCallbackFunction::create ([self, aw] (int result)
            {
                std::unique_ptr<juce::AlertWindow> dispose (aw);
                if (result != kTurnOff || self == nullptr) return;
                self->leaveLostDaemon();
                self->disableCaptureDaemon();
                self->showStatus ("Capture daemon off. Any take it was rolling was NOT stopped.");
            }), false);
            return;
        }
        if (captureSupervisor.isDaemonRecording())
        {
            showStatus ("Daemon take rolling -- STOP it before disabling the capture daemon.");
            return;
        }
        disableCaptureDaemon();
        showStatus ("Capture daemon disabled -- recording is in-process again.");
        return;
    }

    // An in-process take is rolling: the helper would open the device beside
    // it, and connecting holds this window for seconds. The menu greys it too.
    if (engine.isRecording() || engine.isCaptureFinalizing() || captureMetadataPending)
    {
        showStatus ("The capture daemon can be turned on after the take has stopped");
        return;
    }
    useCaptureDaemon = true;
    connectCaptureDaemon (true);
    zynforge::updateSettings (engine.getAppProps(), [this] (juce::PropertiesFile& p)
                              { p.setValue ("useCaptureDaemon", useCaptureDaemon); });
}

bool MainComponent::configureCaptureDaemon (juce::String* refusal)
{
    if (refusal != nullptr) refusal->clear();
    auto& manager = engine.getDeviceManager();
    auto* device = manager.getCurrentAudioDevice();
    if (device == nullptr) return false;
    auto config = captureDaemonSettings();
    auto* o = config.getDynamicObject();
    o->setProperty ("deviceState", zynforge::capture::liveDeviceState (manager, *device)->toString());
    o->setProperty ("sampleRate", device->getCurrentSampleRate());
    o->setProperty ("captureDevice", manager.getAudioDeviceSetup().inputDeviceName);
    return captureSupervisor.configureCapture (config, refusal);
}

juce::var MainComponent::captureDaemonSettings()
{
    auto* o = new juce::DynamicObject();
    juce::var config (o);
    auto& rec = engine.getRecorder();
    o->setProperty ("preRoll", rec.getPreRollSeconds());
    o->setProperty ("backup", rec.getBackupDirectory().getFullPathName());
    o->setProperty ("backupFormat", (int) rec.getBackupCaptureFormat());
    juce::Array<juce::var> tracks, mirrors;
    for (int i = 0; i < rec.getNumTracks(); ++i)
    {
        auto& t = rec.getTrack (i); auto* s = new juce::DynamicObject();
        s->setProperty ("name", t.getNameThreadSafe()); s->setProperty ("uid", t.stripId);
        s->setProperty ("input", engine.getEffectiveInputRouting (i)); s->setProperty ("armed", t.armed.load());
        s->setProperty ("stereo", t.isStereo.load());
        tracks.add (juce::var (s));
    }
    for (const auto& m : rec.getMirrors())
    {
        auto* s = new juce::DynamicObject(); s->setProperty ("root", m.root.getFullPathName());
        s->setProperty ("format", (int) m.format); mirrors.add (juce::var (s));
    }
    o->setProperty ("tracks", tracks); o->setProperty ("mirrors", mirrors);
    return config;
}

void MainComponent::scanForCrashReports()
{
    auto* props = engine.getAppProps();
    if (props == nullptr) return;
    // A daemon take adopted at launch, after the GUI crashed, is exactly when
    // STOP must stay clickable. The scan waits for STOP; the baseline is not
    // moved, so a quit before then still shows it next time.
    if (engine.isRecording() || captureSupervisor.isDaemonRecording())
    {
        crashScanHeld = true;
        return;
    }

    // First-ever run: don't dump historic reports on a fresh install --
    // just set the baseline and start watching from here.
    const double lastMs = props->getDoubleValue ("lastCrashScanMs", 0.0);
    zynforge::updateSettings (props, [] (juce::PropertiesFile& p)
                              { p.setValue ("lastCrashScanMs", (double) juce::Time::getCurrentTime().toMilliseconds()); });
    if (lastMs <= 0.0) return;

    const auto reports = zynforge::crashscan::findNewReports (
        zynforge::crashscan::reportsDirectory(), juce::Time ((juce::int64) lastMs));
    if (! reports.isEmpty())
        showCrashReportNotice (reports);
}

void MainComponent::showCrashReportNotice (const juce::Array<juce::File>& reports)
{
    if (reports.isEmpty()) return;
    // Never over a rolling take; serviceModalsAroundTakes shows it after STOP.
    if (engine.isRecording() || captureSupervisor.isDaemonRecording())
    {
        heldCrashReports = reports;
        return;
    }
    const auto newest = reports.getFirst();
    juce::String body;
    body << "ZynForge Recording crashed since the last run ("
         << reports.size() << " report" << (reports.size() == 1 ? "" : "s") << ").\n\n"
         << zynforge::crashscan::summarize (newest)
         << "\nCopy the details into a GitHub issue, or reveal the report in Finder.";

    auto* aw = new juce::AlertWindow ("Crash detected", body,
                                      juce::MessageBoxIconType::WarningIcon);
    aw->setLookAndFeel (&laf);
    aw->addButton ("Copy details",     1);
    aw->addButton ("Reveal in Finder", 2);
    aw->addButton ("Dismiss",          0, juce::KeyPress (juce::KeyPress::escapeKey));
    zynforge::closesForTake (aw);
    juce::Component::SafePointer<MainComponent> self (this);
    aw->enterModalState (true, juce::ModalCallbackFunction::create (
        [aw, newest, reports, self] (int result)
        {
            std::unique_ptr<juce::AlertWindow> dispose (aw);
            // Closed because a take started behind it: show it again after STOP.
            if (result == 0 && self != nullptr && self->engine.isRecording())
                self->heldCrashReports = reports;
            if (result == 1)
                juce::SystemClipboard::copyTextToClipboard (
                    zynforge::crashscan::summarize (newest)
                    + "\nFull report: " + newest.getFullPathName());
            else if (result == 2)
                newest.revealToUser();
        }));
}

void MainComponent::detectSongsToMarkers()
{
    if (refuseAnalysisNow()) return;
    const auto sessionDir = engine.getActiveSessionDir();
    if (! sessionDir.isDirectory())
    {
        showStatus ("Open or create a session before detecting songs");
        return;
    }

    const auto voices = engine.songScanVoices();
    if (voices.empty())
    {
        showStatus ("No recorded audio to scan -- record a take first.");
        return;
    }
    const auto arrangement = juce::JSON::toString (engine.playlistsToJson());

    showStatus ("Detecting songs (multi-track quorum scan)...");

    juce::Component::SafePointer<MainComponent> self (this);
    analysisJobs.start ([self, voices, sessionDir, arrangement] (const std::atomic<bool>& cancel)
                        -> zynforge::SessionJobRunner::Completion
    {
        const zynforge::songs::Params params;        // -40 dB / 4 s gap / 60 s min / quorum 2
        double sr = 48000.0;
        bool readFailed = false;
        juce::String unreadable;
        const auto step = std::atomic_load (&MainComponent::analysisStepForTests);
        const auto flags = zynforge::songs::scanVoices (voices, params, sr, &cancel, &readFailed, &unreadable,
                                                        [self, step] (int done, int total)
        {
            juce::MessageManager::callAsync ([self, line = "Detecting songs: strip " + juce::String (done + 1) + " of "
                                                           + juce::String (total) + " (File > Cancel song detection to stop)"]
            { if (self != nullptr) self->showStatus (line); });
            if (step != nullptr) (*step)();
        });
        if (cancel.load (std::memory_order_relaxed))
            return [self]
            {
                if (self == nullptr) return;
                self->showStatus (self->engine.isRecording() || self->captureMetadataPending
                                      ? "Song detection stopped: a take started"
                                      : "Song detection cancelled; no markers were added");
            };
        if (readFailed)
            return [self, sessionDir, unreadable]
            {
                if (self != nullptr && self->analysisResultWanted (sessionDir))
                    self->showStatus ("Song detection failed: "
                                      + (unreadable.isNotEmpty() ? unreadable : juce::String ("a take"))
                                      + " could not be read. Check the session's drive; no markers were added");
            };
        const auto found = zynforge::songs::detect (flags, sr, params);

        return [self, found, sessionDir, arrangement]
        {
            if (self == nullptr || ! self->analysisResultWanted (sessionDir)) return;
            if (found.empty())
            {
                self->showStatus ("No songs detected -- try Marker List to add them by hand.");
                return;
            }
            // Markers are a timeline edit: a take may have started during the scan.
            if (! self->canMutateTimeline ("adding song markers")) return;
            if (juce::JSON::toString (self->engine.playlistsToJson()) != arrangement)
            {
                self->showStatus ("The arrangement changed during the scan; no markers were added");
                return;
            }
            std::vector<juce::int64> starts;
            for (const auto& s : found) starts.push_back (s.startSample);
            const int n = self->placeSongMarkers (starts);
            const int replaced = self->lastSongMarkersReplaced;
            self->showStatus (juce::String (n) + " song marker" + (n == 1 ? "" : "s")
                              + (replaced > 0 ? " replaced the last scan's " + juce::String (replaced)
                                                    + " (Cmd+Z brings them back)"
                                              : juce::String (" dropped"))
                              + " -- rename them in the Marker List.");
        };
    }, "song detection");
}

// A scan run again replaces the "song" markers the last one dropped: a second
// full set on top of the first doubled every song boundary. One undo step, and
// the engineer's own markers stay.
int MainComponent::placeSongMarkers (const std::vector<juce::int64>& songStarts)
{
    auto& markers = engine.getMarkers();
    std::vector<Marker> kept, replaced, dropped;
    for (const auto& m : markers.getAll())
        (m.type == "song" ? replaced : kept).push_back (m);
    int n = 0;
    for (const auto start : songStarts)
    {
        Marker m;
        m.sampleOffset = start;
        m.name = "Song " + juce::String (++n);
        m.type = "song";
        dropped.push_back (m);
        kept.push_back (std::move (m));
    }
    lastSongMarkersReplaced = (int) replaced.size();
    markers.replaceAll (std::move (kept));
    undoManager.beginNewTransaction ("Detect Songs");
    undoManager.perform (new SongMarkersAction (markers, std::move (replaced), std::move (dropped)));
    return n;
}

void MainComponent::writeSoundcheckReport()
{
    // Nothing writes to the session volume while a take is rolling.
    if (engine.isRecording() || captureMetadataPending)
    { showStatus ("The soundcheck report waits until the take has stopped"); return; }
    const auto sessionDir = engine.getActiveSessionDir();
    if (! sessionDir.isDirectory())
    {
        showStatus ("Open or create a session before writing a soundcheck report");
        return;
    }

    auto& rec = engine.getRecorder();
    const double sr = engine.getDeviceManager().getCurrentAudioDevice() != nullptr
        ? engine.getDeviceManager().getCurrentAudioDevice()->getCurrentSampleRate()
        : 48000.0;

    juce::DynamicObject::Ptr root (new juce::DynamicObject());
    root->setProperty ("generatedAt", juce::Time::getCurrentTime().toISO8601 (true));
    root->setProperty ("sampleRate",  sr);

    juce::Array<juce::var> arr;
    for (int i = 0; i < rec.getNumTracks(); ++i)
    {
        const auto& t = rec.getTrack (i);
        const auto bands = spectrumbands::measure (t, sr);

        juce::DynamicObject::Ptr o (new juce::DynamicObject());
        o->setProperty ("track",        i + 1);
        o->setProperty ("name",         t.name);
        o->setProperty ("peak",         (double) t.peak.load());
        o->setProperty ("rms",          (double) t.rms .load());
        o->setProperty ("clipCount",    t.clipCount.load());
        o->setProperty ("bandSub",      (double) bands.sub);
        o->setProperty ("bandLow",      (double) bands.low);
        o->setProperty ("bandMid",      (double) bands.mid);
        o->setProperty ("bandHigh",     (double) bands.high);
        o->setProperty ("bandAir",      (double) bands.air);
        o->setProperty ("stereo",       t.isStereo.load());
        arr.add (juce::var (o.get()));
    }
    root->setProperty ("strips", juce::var (arr));

    const auto reportFile = sessionDir.getChildFile ("soundcheck.report.json");
    showStatus (zynforge::atomicfile::writeText (
                    reportFile, juce::JSON::toString (juce::var (root.get())))
                    ? "Soundcheck report -> " + reportFile.getFileName()
                    : "Soundcheck report NOT saved -- check permissions / free space");
}

void MainComponent::showSessionInfo()
{
    // Everything below reads the session's drive, from this thread.
    if (engine.isTakeOnDisk())
    {
        showStatus ("Session Info reads the session's drive -- open it after the take");
        return;
    }
    const auto sessionDir = engine.getActiveSessionDir();
    if (! sessionDir.isDirectory())
    {
        showStatus ("Open or create a session first");
        return;
    }

    // The file type is the container alone: the bit depth has its own field
    // beside it, and "WAV 24-bit" next to "24-bit" said it twice.
    auto formatLabel = [] (int code) -> juce::String
    {
        using F = CaptureFormat;
        switch ((F) code)
        {
            case F::Wav16: case F::Wav24: case F::Wav32Float:    return "WAV";
            case F::Aiff16: case F::Aiff24: case F::Aiff32Float: return "AIFF";
            case F::Flac16: case F::Flac24:                      return "FLAC";
        }
        return "--";
    };

    SessionInfoDialog::Fields fields;
    // The folder's name is the session's (title bar, status line, recent list);
    // a Save As copy's project still carries the source's. The rate is the one
    // the session runs at now, not the one it was created with.
    fields.name = sessionDir.getFileName();
    {
        const auto sr = engine.getPlayer().isLoaded() && engine.getPlayer().getSampleRate() > 0.0
                            ? engine.getPlayer().getSampleRate() : engine.getSessionSampleRate();
        fields.sampleRate = sr > 0.0
            ? juce::String (sr / 1000.0, 1) + " kHz"
            : juce::String ("--");
    }
    {
        // The project file holds the format the session was created with.
        // The recorder holds the one in use, and only this session is open.
        const int fmt = (int) engine.getRecorder().getCaptureFormat();
        fields.captureFormat = formatLabel (fmt);
        fields.bitDepth = (fmt == (int) CaptureFormat::Wav16 || fmt == (int) CaptureFormat::Aiff16 || fmt == (int) CaptureFormat::Flac16) ? "16-bit"
                        : (fmt == (int) CaptureFormat::Wav32Float || fmt == (int) CaptureFormat::Aiff32Float)              ? "32-bit float"
                                                                                                                          : "24-bit";
    }

    SessionInfoDialog::launch (fields);
}

void MainComponent::promptStreamOutputs()
{
    auto* aw = new juce::AlertWindow ("Stream Bus Output",
                                      "The stream bus sums every strip with a STREAM send. Pick the "
                                      "output pair it feeds. Off leaves it for StereoMix.wav alone.",
                                      juce::MessageBoxIconType::NoIcon);
    aw->setLookAndFeel (&laf);

    juce::StringArray pairs ("Off");
    const int outputs = engine.getCurrentDeviceOutputCount();
    for (int left = 0; left + 1 < outputs; left += 2)
        pairs.add ("Out " + juce::String (left + 1) + "-" + juce::String (left + 2));
    aw->addComboBox ("pair", pairs, "Output:");
    if (auto* box = aw->getComboBoxComponent ("pair"))
        box->setSelectedItemIndex (juce::jlimit (0, pairs.size() - 1, (engine.getStreamOutputL() + 2) / 2),
                                   juce::dontSendNotification);
    aw->addButton ("Apply",  1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    zynforge::closesForTake (aw);

    // The route is per session, so an answer for one never lands on the next.
    juce::Component::SafePointer<MainComponent> self (this);
    aw->enterModalState (true, juce::ModalCallbackFunction::create ([self, aw, scope = questionScope()] (int result)
    {
        std::unique_ptr<juce::AlertWindow> dispose (aw);
        if (self == nullptr || result != 1) return;
        if (! self->stillInScope (scope))
        {
            self->showStatus ("Stream bus output not changed -- the session changed while the dialog was open");
            return;
        }
        const int index = aw->getComboBoxComponent ("pair")->getSelectedItemIndex();
        const int left  = index > 0 ? (index - 1) * 2 : -1;
        self->engine.setStreamOutputs (left, left >= 0 ? left + 1 : -1);
        self->showStatus (left >= 0 ? "Stream bus -> Out " + juce::String (left + 1) + "-" + juce::String (left + 2)
                                    : juce::String ("Stream bus has no output"));
    }));
}
