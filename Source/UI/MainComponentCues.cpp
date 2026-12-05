// Cue + setlist methods on MainComponent. Extracted from
// MainComponent.cpp as part of the 2026-05-24 god-class split.
//
// Includes: loadSetlistFromActiveSession / saveSetlistToActiveSession
// (.zfproj cue round-trip), jumpToCue / promptCueName /
// addCueAtTransport / renameCurrentCue / updateCueAtTransport (mutate
// the cue list), and printSetlist (browser-printable HTML).

#include "MainComponent.h"
#include "../Audio/AtomicFile.h"
#include "../Audio/VirtualSoundcheck.h"
#include "../Theme/DialogChrome.h"
#include "FloatingLaunch.h"
#include "RecordPosition.h"
#include "SessionProjPath.h"

using namespace zynforge;

// File-local helper -- moved with the cue methods that exclusively
// use it.
static zynforge::SetlistBar::StripSnapshot snapshotStrip (zynforge::TrackState& t)
{
    zynforge::SetlistBar::StripSnapshot s;
    s.stripId      = t.stripId;
    s.gainDb       = t.gainDb       .load (std::memory_order_relaxed);
    s.pan          = t.pan          .load (std::memory_order_relaxed);
    s.inputRouting = t.inputRouting .load (std::memory_order_relaxed);
    s.outputRouting= zynforge::vsc::showOutput (t);   // the show's patch, even during VSC
    s.muted        = t.muted        .load (std::memory_order_relaxed);
    s.soloed       = t.soloed       .load (std::memory_order_relaxed);
    s.monitor      = t.monitor      .load (std::memory_order_relaxed);
    s.armed        = t.armed        .load (std::memory_order_relaxed);
    return s;
}

void MainComponent::loadSetlistFromActiveSession()
{
    cues.clear();
    currentCueIndex = -1;

    // Older sessions saved cue UUIDs but not the corresponding strip UUIDs.
    // Rebind those legacy snapshots by their saved physical order once; newly
    // saved sessions then use portable identities normally. Never apply this
    // fallback to a strip that already has an authoritative session UUID.
    // Only a mixer file that was read can say a strip is legacy. Missing or
    // damaged, it says nothing, and the strips may have moved since the cue
    // was saved: rebinding by position then recalled one strip's mix onto
    // another. Each snapshot keeps its own uid, and recall finds the strip
    // by it or says it is not there.
    std::vector<bool> portableIds;
    bool mixRead = false;
    const auto mix = juce::JSON::parse (engine.getActiveSessionDir().getChildFile ("session_mix.json"));
    if (auto* strips = mix["strips"].getArray())
    {
        mixRead = true;
        for (const auto& strip : *strips)
        {
            const int index = (int) strip["index"];
            if (index < 0 || index >= 256) continue;
            if (index >= (int) portableIds.size()) portableIds.resize ((size_t) index + 1, false);
            portableIds[(size_t) index] = strip["uid"].toString().isNotEmpty();
        }
    }

    const auto proj = findSessionProj (engine.getActiveSessionDir());
    if (proj.existsAsFile())
    {
        const auto parsed = juce::JSON::parse (proj);
        if (auto* obj = parsed.getDynamicObject())
        {
            const auto v = obj->getProperty ("setlist");
            if (auto* arr = v.getArray())
            {
                for (const auto& item : *arr)
                {
                    if (auto* c = item.getDynamicObject())
                    {
                        zynforge::SetlistBar::Cue cue;
                        cue.name      = c->getProperty ("name").toString();
                        cue.samplePos = (juce::int64) (double) c->getProperty ("samplePos");

                        // Deserialize per-strip snapshot if present
                        // (cues saved by older builds without snapshots
                        // just leave the strips vector empty -- recall
                        // then skips strip restore).
                        const auto sv = c->getProperty ("strips");
                        if (auto* sa = sv.getArray())
                        {
                            for (const auto& sitem : *sa)
                            {
                                if (auto* so = sitem.getDynamicObject())
                                {
                                    zynforge::SetlistBar::StripSnapshot s;
                                    s.stripId      = so->getProperty ("uid").toString();
                                    const int physical = (int) cue.strips.size();
                                    if (mixRead && physical < engine.getRecorder().getNumTracks()
                                        && (physical >= (int) portableIds.size() || ! portableIds[(size_t) physical]))
                                        s.stripId = engine.getRecorder().getTrack (physical).stripId;
                                    s.gainDb       = (float) (double) so->getProperty ("gainDb");
                                    s.pan          = (float) (double) so->getProperty ("pan");
                                    s.inputRouting = (int)            so->getProperty ("in");
                                    s.outputRouting= (int)            so->getProperty ("out");
                                    s.muted        = (bool)           so->getProperty ("mute");
                                    s.soloed       = (bool)           so->getProperty ("solo");
                                    s.monitor      = (bool)           so->getProperty ("mon");
                                    s.armed        = (bool)           so->getProperty ("rec");
                                    cue.strips.push_back (s);
                                }
                            }
                        }
                        cues.push_back (std::move (cue));
                    }
                }
            }
        }
    }
    setlistBar.setCues (cues, currentCueIndex);

    // Restore playlists (Takes) from the .zfproj if present.
    // seedDefaultClips ran earlier and populated trackPlaylists with
    // Take 1; loadPlaylistsFromJson now overwrites that with whatever
    // the engineer had saved. Re-parse the .zfproj here -- the earlier
    // 'obj' was scoped to the setlist deserialise block above.
    {
        const auto proj = findSessionProj (engine.getActiveSessionDir());
        if (proj != juce::File{})
        {
            const auto parsed = juce::JSON::parse (proj);
            if (auto* root = parsed.getDynamicObject())
            {
                const auto pls = root->getProperty ("playlists");
                if (pls.isArray())
                {
                    engine.loadPlaylistsFromJson (pls);
                    engine.reconcileClipsWithMedia (root->getProperty ("mediaLengths"),
                                                    proj.getSiblingFile ("recording.session").existsAsFile());
                }
            }
        }
    }
}

juce::String MainComponent::captureProjectPatchJson() const
{
    juce::DynamicObject::Ptr obj (new juce::DynamicObject());
    juce::Array<juce::var> arr;
    for (const auto& c : cues)
    {
        juce::DynamicObject::Ptr entry (new juce::DynamicObject());
        entry->setProperty ("name",      c.name);
        entry->setProperty ("samplePos", (double) c.samplePos);

        juce::Array<juce::var> stripArr;
        for (const auto& s : c.strips)
        {
            juce::DynamicObject::Ptr st (new juce::DynamicObject());
            st->setProperty ("uid",    s.stripId);
            st->setProperty ("gainDb", (double) s.gainDb);
            st->setProperty ("pan",    (double) s.pan);
            st->setProperty ("in",     s.inputRouting);
            st->setProperty ("out",    s.outputRouting);
            st->setProperty ("mute",   s.muted);
            st->setProperty ("solo",   s.soloed);
            st->setProperty ("mon",    s.monitor);
            st->setProperty ("rec",    s.armed);
            stripArr.add (juce::var (st.get()));
        }
        entry->setProperty ("strips", juce::var (stripArr));

        arr.add (juce::var (entry.get()));
    }
    obj->setProperty ("setlist",   juce::var (arr));
    // Persist playlists (Takes) -- RAM-only before this fix
    // meant every alternate take was lost on app quit.
    obj->setProperty ("playlists",  engine.playlistsToJson());
    obj->setProperty ("mediaLengths", engine.mediaLengthsToJson());
    // .zfproj schema version: 2 introduced playlists + stable strip
    // IDs. Older saves read transparently.
    obj->setProperty ("formatVersion", 3);
    obj->setProperty ("updatedAt",     juce::Time::getCurrentTime().toISO8601 (true));

    return juce::JSON::toString (juce::var (obj.get()));
}

bool MainComponent::saveSetlistToActiveSession (bool writeBackup) const
{
    if (pendingMetadataSaves != 0) return false;
    zynforge::SessionMetadataSnapshot snapshot;
    snapshot.directory = engine.getActiveSessionDir();
    snapshot.projectPatchJson = captureProjectPatchJson();
    snapshot.mixerOwner = engine.getMixerSession();
    snapshot.backup = writeBackup;
    return zynforge::writeSessionMetadata (snapshot).ok;
}

void MainComponent::jumpToCue (int index)
{
    if (index < 0 || index >= (int) cues.size()) return;
    currentCueIndex = index;
    setlistBar.setCues (cues, currentCueIndex);

    const auto& cue = cues[(size_t) index];

    auto& player = engine.getPlayer();
    if (! playheadLockedForPunch())   // the mixer recall below still runs
        player.setPositionSamples (cue.samplePos);

    // Recall the mixer state captured with this cue: gain / pan /
    // input + output routing / mute / solo / mon / arm -- for every
    // strip the cue knows about. Strips beyond the snapshot length
    // (added after the cue was saved) are left untouched.
    auto& rec = engine.getRecorder();
    const int total = rec.getNumTracks();
    // 250 ms soft-takeover -- short enough to feel snappy on a cue
    // jump, long enough to avoid an audible zipper / click when
    // gain or pan jumps by 6+ dB.
    constexpr double kCueRecallSeconds = 0.25;

    // Stable-ID lookup: pre-v2 cues (no stripId) fall back to array
    // index. v2+ cues match by UUID so reordering strips no longer
    // silently scrambles the cue.
    auto resolveTarget = [&] (const zynforge::SetlistBar::StripSnapshot& s,
                               int fallbackIdx) -> int
    {
        if (s.stripId.isNotEmpty())
        {
            for (int j = 0; j < total; ++j)
                if (rec.getTrack (j).stripId == s.stripId)
                    return j;
            return -1;   // strip was deleted since the cue was saved
        }
        return fallbackIdx < total ? fallbackIdx : -1;
    };

    // Arm state + input routing decide what is being CAPTURED. A cue recall
    // must never change them mid-record -- a cue saved with a track disarmed
    // (or pointed at a different input) would silently stop / re-source capture
    // on that track for the rest of the take. Mix state (gain/pan/mute/solo/
    // monitor) is always safe to move. A cue's output is the show patch, so
    // Virtual Soundcheck decides where it lands.
    //
    // A pair linked now is ONE strip, whatever it was when the cue was taken,
    // so its R half follows L as linking makes it (AudioEngine::setTrackStereo):
    // R's own snapshot gives only its pan, which is the image. Replaying R's
    // snapshot put back its fader, mute and input from before the link, so the
    // pair recorded and played R from somewhere nobody could see.
    const bool recording = engine.isRecording();
    // After STOP, until the take's files are final, the engine refuses an
    // input patch (setTrackInputRouting), as MIXER and PATCH do. A cue recalled
    // then moves everything else at once; its inputs wait in heldCueInputs, the
    // status line says so, and they land as the save ends (applyHeldCueInputs),
    // before RECORD can start again. Dropped without a word, the next take
    // recorded the previous cue's inputs.
    const bool finalizing = ! recording && engine.isCaptureFinalizing();
    // [helper] STOP accepted and the helper still closing its files: the engine
    // counts its take as rolling until it answers (externalRecording, cleared in
    // endDaemonTake), so it refuses arms and inputs, but the take has ended. The
    // cue's arms and inputs wait for the save as above. Taken for a rolling
    // take, they were dropped under a status saying "recording", and the next
    // take recorded the previous song's arm set and inputs.
    const bool helperStopping = recording && captureMetadataPending && engine.isExternalRecording();
    const bool hold = finalizing || helperStopping;
    const bool rolling = recording && ! helperStopping;
    heldCueInputs.clear();
    const auto heldFor = [this, &rec] (int track) -> HeldCueInput&
    {
        for (auto& h : heldCueInputs)
            if (h.track == track) return h;
        heldCueInputs.push_back ({ rec.getTrack (track).stripId, track });
        return heldCueInputs.back();
    };
    const auto patchInput = [this, &rec, hold, &heldFor] (int track, int input, int output)
    {
        if (! hold) { engine.setTrackInputRouting (track, input); return; }
        auto& t = rec.getTrack (track);
        if (t.inputRouting.load (std::memory_order_relaxed) == juce::jmax (-1, input)) return;
        auto& h = heldFor (track);
        h.input = input;
        h.output = output;
    };
    const auto pairedLeft = [&rec, total] (int t)
    { return t >= 0 && t + 1 < total && rec.getTrack (t).isStereo.load (std::memory_order_relaxed); };
    const int n = (int) cue.strips.size();
    int missing = 0;   // snapshots whose strip is not in this mixer
    juce::String wrapNotice;   // a recalled pair whose R runs off this device
    for (int i = 0; i < n; ++i)
    {
        const auto& s = cue.strips[(size_t) i];
        const int target = resolveTarget (s, i);
        if (target < 0) { ++missing; continue; }

        engine.setTrackPanRamped (target, s.pan, kCueRecallSeconds);
        if (pairedLeft (target - 1)) continue;

        const bool pair = pairedLeft (target);
        for (int half = target; half <= target + (pair ? 1 : 0); ++half)
        {
            engine.setTrackGainDbRamped (half, s.gainDb, kCueRecallSeconds);
            auto& t = rec.getTrack (half);
            t.muted  .store (s.muted,   std::memory_order_relaxed);
            t.soloed .store (s.soloed,  std::memory_order_relaxed);
            t.monitor.store (s.monitor, std::memory_order_relaxed);
            if (! recording)
                t.armed.store (s.armed, std::memory_order_relaxed);
            else if (helperStopping && t.armed.load (std::memory_order_relaxed) != s.armed)
                heldFor (half).armed = s.armed;
        }

        // -2 is the default patch, the strip's own channel. The setter clamps
        // it to -1, so it is written as that channel or the strip was unpatched.
        const int input = s.inputRouting == -2 ? target : s.inputRouting;
        if (! pair)
        {
            if (! rolling) patchInput (target, input, s.outputRouting);
            zynforge::vsc::recallOutput (engine, target, s.outputRouting);
            continue;
        }
        // R is always L + 1. The cue's channels go in as they were saved, as a
        // link keeps them: on a smaller device the live wrap decides what a
        // channel past its last one hears (effectiveInputRouting), the status
        // line says so (pairWrapNotice), and the show rig still records what
        // was patched. Moved onto this device's last two here, the pair's show
        // patch was saved one channel down.
        const int output = s.outputRouting;
        if (! rolling)
        {
            patchInput (target,     input,                      output);
            patchInput (target + 1, input < 0 ? -1 : input + 1, output >= 0 ? output + 1 : output);
            if (! hold && wrapNotice.isEmpty()) wrapNotice = engine.pairWrapNotice (target);
        }
        zynforge::vsc::recallOutput (engine, target,     output);
        zynforge::vsc::recallOutput (engine, target + 1, output >= 0 ? output + 1 : output);
    }
    lastTrackCount = -1;   // force strip refresh so combos + buttons redraw

    updateTransportLabels();
    if (n > 0 && missing == n)
    {
        showStatus ("Cue " + juce::String (index + 1) + " '" + cue.name + "' mix not recalled -- none of its "
                    + zynforge::counted (n, "strip") + " is in this mixer (deleted, or the mixer file was lost)");
        return;
    }
    showStatus ("Cue " + juce::String (index + 1) + " '" + cue.name + "' recalled -- "
                + juce::String (n - missing) + " strips"
                + (missing > 0 ? "; " + zynforge::counted (missing, "strip") + " in the cue not found" : juce::String())
                + (rolling ? " (arm + input held -- recording)"
                   : heldCueInputs.empty() ? ""
                   : helperStopping ? " (arms and inputs held until the take is saved)"
                   : " (inputs held until the take is saved)")
                + (wrapNotice.isNotEmpty() ? "; " + wrapNotice : juce::String()));
}

// The take's save has ended (saveFinalizedCaptureMetadata): the inputs a cue
// recalled during it go in now, by the strip the cue resolved, and the output
// is written again after its input, as jumpToCue does (VSC follows the input).
// Taken whole, so a held patch never reaches any take but the next.
void MainComponent::applyHeldCueInputs()
{
    const auto held = std::exchange (heldCueInputs, {});
    if (held.empty()) return;
    auto& rec = engine.getRecorder();
    const auto find = [&rec] (const HeldCueInput& h)
    {
        if (h.track >= 0 && h.track < rec.getNumTracks() && rec.getTrack (h.track).stripId == h.stripId)
            return h.track;
        if (h.stripId.isNotEmpty())
            for (int j = 0; j < rec.getNumTracks(); ++j)
                if (rec.getTrack (j).stripId == h.stripId) return j;
        return -1;
    };
    for (const auto& h : held)
    {
        const int track = find (h);
        if (track < 0) continue;   // strips can't be deleted or moved while a take saves
        if (h.armed) rec.getTrack (track).armed.store (*h.armed, std::memory_order_relaxed);
        if (! h.input) continue;
        engine.setTrackInputRouting (track, *h.input);
        zynforge::vsc::recallOutput (engine, track, h.output);
    }
    lastTrackCount = -1;   // the strips' input boxes redraw
}

// What a cue stored now (+ Cue, Update) keeps for a strip. A recalled cue's
// arms and inputs still held for the take's save are what the mixer is set to,
// so they go in: read from TrackState alone, a cue stored in that window kept
// the previous song's inputs, and was saved with them.
zynforge::SetlistBar::StripSnapshot MainComponent::snapshotForCue (int track)
{
    auto& t = engine.getRecorder().getTrack (track);
    auto s = snapshotStrip (t);
    for (const auto& h : heldCueInputs)
    {
        if (h.track != track || h.stripId != t.stripId) continue;
        if (h.input) s.inputRouting = *h.input;
        if (h.armed) s.armed = *h.armed;
    }
    return s;
}

void MainComponent::promptCueName (const juce::String& title,
                                   const juce::String& initial,
                                   std::function<void (const juce::String&)> onAccept)
{
    auto* aw = new juce::AlertWindow (title,
                                      "Cue name:",
                                      juce::MessageBoxIconType::NoIcon);
    aw->setLookAndFeel (&laf);   // grey ZynForge chrome, not JUCE default
    aw->addTextEditor ("cueName", initial, juce::String{});
    dialog::primeNameEditor (*aw, "cueName");
    aw->addButton ("OK",     1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    // A take started behind the prompt closes it. The answer is then "no name
    // typed": a cue being added keeps its suggested name, as it does when + Cue
    // is pressed during a take, and a rename does nothing.
    zynforge::closesForTake (aw);

    juce::Component::SafePointer<MainComponent> self (this);
    aw->enterModalState (true,
        juce::ModalCallbackFunction::create ([self, aw, accept = std::move (onAccept)] (int result)
        {
            std::unique_ptr<juce::AlertWindow> dispose (aw);
            if (self == nullptr) return;
            if (result != 1)
            {
                if (self->engine.isRecording() && accept) accept ({});
                return;
            }
            const auto name = aw->getTextEditorContents ("cueName").trim();
            if (accept) accept (name);
        }),
        false);
}

void MainComponent::addCueAtTransport()
{
    if (! engine.hasSessionFolder())
    {
        showStatus (noFolderText ("Open or create a session before adding cues", "adding cues"));
        return;
    }
    const auto pos = currentPlayheadSamples (engine);
    const auto suggested = "Song " + juce::String ((int) cues.size() + 1);

    const auto addCue = [this, pos] (const juce::String& name)
    {
        zynforge::SetlistBar::Cue c;
        c.name      = name.isEmpty()
                         ? juce::String ("Song " + juce::String ((int) cues.size() + 1))
                         : name;
        c.samplePos = pos;

        // Snapshot the current mixer state so recalling this cue later
        // restores fader, pan, mute/solo/mon/arm, and routing for every
        // strip.
        auto& rec = engine.getRecorder();
        const int total = rec.getNumTracks();
        c.strips.reserve ((size_t) total);
        for (int i = 0; i < total; ++i)
            c.strips.push_back (snapshotForCue (i));

        cues.push_back (std::move (c));
        currentCueIndex = (int) cues.size() - 1;
        setlistBar.setCues (cues, currentCueIndex);
        saveCueChanges ("Added cue '" + cues.back().name + "' at "
                    + juce::String ((double) pos / timelineRate(), 2)
                    + " s (mix snapshot captured)");
    };

    // A modal stands between the engineer and STOP, so during a take the cue
    // keeps its suggested name until there is time to change it.
    if (engine.isRecording()) { addCue (suggested); return; }
    promptCueName ("Add Cue", suggested, [this, addCue, scope = questionScope()] (const juce::String& name)
    {
        if (stillInScope (scope)) addCue (name);
    });
}

// What currentPlayheadSamples counts in. A first take has no player rate yet.
double MainComponent::timelineRate()
{
    return juce::jmax (1.0, engine.isRecording() ? shownTakeRate : engine.getPlayer().getSampleRate());
}

void MainComponent::renameCurrentCue()
{
    if (currentCueIndex < 0 || currentCueIndex >= (int) cues.size())
    {
        showStatus ("Pick a cue first, then right-click to rename");
        return;
    }
    if (engine.isRecording())
    {
        showStatus ("Rename the cue after the take -- its prompt would stand in front of STOP");
        return;
    }
    const auto idx     = currentCueIndex;
    const auto current = cues[(size_t) idx].name;

    promptCueName ("Rename Cue", current, [this, idx, scope = questionScope()] (const juce::String& name)
    {
        if (name.isEmpty() || ! stillInScope (scope)) return;
        if (idx < 0 || idx >= (int) cues.size()) return;
        cues[(size_t) idx].name = name;
        setlistBar.setCues (cues, currentCueIndex);
        saveCueChanges ("Renamed cue -> '" + name + "'");
    });
}

void MainComponent::updateCueAtTransport()
{
    if (currentCueIndex < 0 || currentCueIndex >= (int) cues.size())
    {
        showStatus ("Pick a cue first, then Update to move it");
        return;
    }
    const auto pos = currentPlayheadSamples (engine);
    auto& cue = cues[(size_t) currentCueIndex];
    cue.samplePos = pos;

    // Re-capture every strip's state. Update means 'whatever the mixer
    // looks like NOW is what this cue should recall to in the future'.
    auto& rec = engine.getRecorder();
    const int total = rec.getNumTracks();
    cue.strips.clear();
    cue.strips.reserve ((size_t) total);
    for (int i = 0; i < total; ++i)
        cue.strips.push_back (snapshotForCue (i));

    setlistBar.setCues (cues, currentCueIndex);
    saveCueChanges ("Cue '" + cue.name + "' updated -- "
                + juce::String ((double) pos / timelineRate(), 2) + " s, "
                + juce::String (total) + " strip mix snapshotted");
}

void MainComponent::printSetlist()
{
    if (engine.isRecording() || captureMetadataPending)
    { showStatus ("Printing the setlist waits until the take has stopped"); return; }
    if (cues.empty()) { showStatus ("No cues to print"); return; }

    const auto dir = engine.getActiveSessionDir();
    const auto target = dir.isDirectory()
        ? dir.getChildFile ("setlist.html")
        : juce::File::getSpecialLocation (juce::File::userDesktopDirectory)
              .getChildFile ("zynforge_setlist.html");

    const auto sr = engine.getPlayer().getSampleRate();
    const auto sessNameRaw = dir.isDirectory() ? dir.getFileName() : juce::String ("Session");
    // Escape like the cue names below -- a folder named "Fest <Main> & Co"
    // otherwise broke/truncated the <title>/<h1>.
    const auto sessName = sessNameRaw.replace ("&", "&amp;")
                                     .replace ("<", "&lt;").replace (">", "&gt;");

    juce::String html;
    html << "<!doctype html><html><head><meta charset=\"utf-8\"><title>"
         << sessName << " setlist</title>"
         << "<style>"
         << "body{font:14pt -apple-system,Helvetica;background:#fff;color:#000;margin:24pt}"
         << "h1{font-size:22pt;margin:0 0 4pt 0}"
         << "h2{font-size:11pt;color:#888;font-weight:normal;margin:0 0 18pt 0}"
         << "table{border-collapse:collapse;width:100%}"
         << "th{text-align:left;padding:6pt 8pt;background:#eee;border-bottom:1pt solid #888;font-size:10pt}"
         << "td{padding:6pt 8pt;border-bottom:1pt solid #ccc}"
         << ".n{text-align:right;color:#555;font-variant-numeric:tabular-nums}"
         << ".cue{font-weight:600}"
         << "@media print{body{margin:12pt}}"
         << "</style></head><body>"
         << "<h1>" << sessName << "</h1>"
         << "<h2>Setlist - " << juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H:%M")
         << " * " << (int) cues.size() << " cue" << (cues.size() == 1 ? "" : "s")
         << "</h2>"
         << "<table><thead><tr><th class=\"n\">#</th><th>Cue</th><th>Time</th><th class=\"n\">Strips</th></tr></thead><tbody>";

    for (size_t i = 0; i < cues.size(); ++i)
    {
        const auto& c = cues[i];
        juce::String timeStr;
        if (sr > 0.0)
        {
            const double secs = (double) c.samplePos / sr;
            const int mins = (int) secs / 60;
            const double sec = secs - mins * 60;
            timeStr = juce::String::formatted ("%02d:%06.3f", mins, sec);
        }
        html << "<tr><td class=\"n\">" << (int) (i + 1) << "</td>"
             << "<td class=\"cue\">" << c.name.replace ("&", "&amp;").replace ("<", "&lt;") << "</td>"
             << "<td>" << timeStr << "</td>"
             << "<td class=\"n\">" << (int) c.strips.size() << "</td></tr>";
    }
    html << "</tbody></table></body></html>";

    if (zynforge::atomicfile::writeText (target, html))
    {
        target.startAsProcess();    // open in default browser
        showStatus ("Setlist -> " + target.getFileName() + " (printable)");
    }
    else
        showStatus ("Setlist export failed -- previous file was preserved");
}
