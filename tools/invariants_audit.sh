#!/usr/bin/env bash
# ZynForge Recording — INVARIANTS gate.
#
# Sibling to design_audit.sh (which guards the brand/design system). This one
# guards the CORRECTNESS invariants that four separate audit passes each found
# violated in a NEW place after being "fixed" in an old one.
#
# The lesson that produced this file: `condemnAllStrips` was fixed four times
# across four call sites over three audits, while the identical hazard sat open
# in two other components nobody thought to check. Documentation didn't stop
# that. A grep that fails the build does.
#
# Every rule below is a bug CLASS with at least one shipped defect behind it.
# When you add a legitimate exception, add it to that rule's allow-list with a
# comment saying why -- don't loosen the pattern.
#
# Usage: Tools/invariants_audit.sh     (exit 0 = clean, 1 = violation)

set -uo pipefail
cd "$(dirname "$0")/.." || exit 1

SCOPE="Source/UI Source/Audio Source/Network Source/Capture"
FAIL=0

red()   { printf '\033[31m%s\033[0m\n' "$1"; }
green() { printf '\033[32m%s\033[0m\n' "$1"; }

# report <rule> <explanation> <matches>
report() {
    local rule="$1" why="$2" hits="$3"
    if [[ -n "$hits" ]]; then
        red "✗ $rule"
        printf '   %s\n' "$why"
        printf '%s\n' "$hits" | sed 's/^/     /'
        FAIL=1
    else
        green "✓ $rule"
    fi
}

# ── 1. Every consumer of a cached TrackState& must be condemnable ───────────
# A component that stores `TrackState&` (or TrackState*) and runs a timer will
# read freed memory when the recorder vector shrinks, until whatever rebuilds
# it next ticks. Three components hit this: ChannelStrip, EditPage::TrackRow,
# Meterbridge. Each must expose a detach/invalidate/condemn entry point, and
# MainComponent::condemnAllStrips() must call ALL of them.
CACHERS=$(grep -rln "TrackState& *[a-zA-Z_]*;" $SCOPE --include=*.h 2>/dev/null | sort)
MISSING=""
for f in $CACHERS; do
    grep -q "detach\|invalidate\|condemn" "$f" || MISSING+="$f (stores TrackState& with no detach/invalidate/condemn)"$'\n'
    # Structural guard (2026-10-29): the cached reference must also hold a
    # keep-alive, taken in the constructor from weak_from_this(), so a track
    # the recorder drops stays valid until this surface is rebuilt.
    grep -q "std::shared_ptr<TrackState> keepAlive" "$f" \
        || MISSING+="$f (stores TrackState& without a std::shared_ptr<TrackState> keepAlive)"$'\n'
    impl="${f%.h}.cpp"
    { grep -q "keepAlive (s.weak_from_this().lock())" "$f" \
      || { [ -f "$impl" ] && grep -q "keepAlive (s.weak_from_this().lock())" "$impl"; }; } \
        || MISSING+="$f (keepAlive is never taken from the cached TrackState)"$'\n'
done
report "cached TrackState& consumers expose a detach hook" \
       "add detach()/invalidate() AND wire it into MainComponent::condemnAllStrips()" \
       "$(printf '%s' "$MISSING")"

# Guard the wiring itself: condemnAllStrips must reach all three surfaces.
# Strip comment lines first -- a commented-out call satisfied this check and
# let an injected regression through on the gate's own self-test.
CONDEMN_BODY=$(sed -n '/void MainComponent::condemnAllStrips/,/^}/p' Source/UI/MainComponentStrips.cpp 2>/dev/null \
               | sed 's,//.*,,')
WIRE=""
grep -q "s->invalidate()"            <<<"$CONDEMN_BODY" || WIRE+="condemnAllStrips no longer condemns the MIXER strips"$'\n'
grep -q "condemnAllRows"             <<<"$CONDEMN_BODY" || WIRE+="condemnAllStrips no longer condemns the EDIT rows"$'\n'
grep -q "Meterbridge::condemnAllMeters" <<<"$CONDEMN_BODY" || WIRE+="condemnAllStrips no longer condemns the meterbridge"$'\n'
report "condemnAllStrips covers every TrackState& surface" \
       "all three views cache a TrackState& on a timer; missing one reopens the UAF" \
       "$(printf '%s' "$WIRE")"

# ── 2. getTrack() must never be bounded by a player-derived count ───────────
# player.getNumTracks() comes from FILES ON DISK; recorder.getNumTracks() is the
# mixer. Bounding a TrackState loop on jmax(recorder, player) indexed past the
# end of the vector whenever a session had more takes than strips (crashed the
# stereo-mix bounce). jmax is fine as a pure range CHECK -- flag it only in
# functions that also dereference getTrack().
HITS=""
while IFS= read -r file; do
    [[ -z "$file" ]] && continue
    if grep -q "jmax (recorder.getNumTracks(), player.getNumTracks())" "$file" \
       && grep -q "recorder.getTrack (" "$file"; then
        # Narrow it: flag only when the jmax result feeds a loop that derefs.
        BAD=$(awk '/jmax \(recorder.getNumTracks\(\), player.getNumTracks\(\)\)/{n=NR; name=$0}
                   /recorder\.getTrack \(/{ if (n && NR-n < 40) print FILENAME": "NR": deref within 40 lines of a jmax(recorder,player) bound" }' "$file")
        [[ -n "$BAD" ]] && HITS+="$BAD"$'\n'
    fi
done < <(grep -rl "player.getNumTracks()" $SCOPE 2>/dev/null)
report "no getTrack() bounded by a player-derived count" \
       "the MIXER is authoritative for anything reading mixer state" \
       "$(printf '%s' "$HITS")"

# ── 3. TrackState::name is written only through the locked setter ───────────
# A raw `state.name = ...` races getNameThreadSafe() off the message thread --
# a torn/freed juce::String. Two sites shipped this.
# `=` not followed by `=` (an == comparison is a message-thread READ, which the
# TrackState contract explicitly allows), and never a comment line.
HITS=$(grep -rn "state\.name *=[^=]\|st\.name *=[^=]\|\.getTrack ([^)]*)\.name *=[^=]" $SCOPE 2>/dev/null \
       | grep -v "setNameThreadSafe" \
       | grep -v ":[0-9]*: *//")
report "TrackState::name written only via setNameThreadSafe" \
       "raw assignment races the locked read" \
       "$HITS"

# ── 4. Take files are named and found through TakeNames.h ──────────────────
# Since 2026-11-16 a take is "NN Label.<ext>" or "Track_NN.<ext>" (TakeNames.h).
# A "Track_*" glob misses every named take, and a hand-built "Track_%02d" stem
# names a file nothing finds. Clip labels ("Track_03", "Track_03 continued")
# and export file names ("Track_03 - KiCK.wav") are not take files.
# Before names: a .wav-only glob silently skipped FLAC/AIFF sessions, and a bare
# Track_* glob let SessionPlayer stitch a crash-orphaned .punchbase sidecar into
# the take as part 1; takenames::takeAudioFiles holds both rules now.
HITS=$(grep -rnE 'findChildFiles[^;]*"Track_' $SCOPE 2>/dev/null)
report "no Track_* globs: list take files with takenames::" \
       "use takenames::trackFiles / takeAudioFiles / trackFilesWithExtension" \
       "$HITS"

HITS=$(grep -rnE '"Track_%02d|"Track_" *\+' $SCOPE 2>/dev/null \
      | grep -v 'Source/Audio/TakeNames.h' \
      | grep -vE '^[^:]+:[0-9]+:[[:space:]]*//' \
      | grep -v '"Track_%02d - "' \
      | grep -vE '(c|appended)\.name ')
report "take stems come from TakeNames.h" \
       "use takenames::freshStem / StemIndex / existingStem, not a hand-built Track_NN" \
       "$HITS"

# The tools find takes too. soak_monitor.sh kept a Track_* glob when names came
# in, and every soak of a named take logged "NOTHING TO WATCH" (2026-11-24). A
# tool line that matches Track_ takes by a glob or pattern must match "NN Name"
# takes on the same line. Comments and the tools' own tests are not scanned.
HITS=$(grep -nE 'Track_(\*|\[|\\d)' tools/*.sh tools/*.py 2>/dev/null \
      | grep -vE '^tools/(invariants_audit\.sh|test_[^:]*\.py):' \
      | grep -vE '^[^:]+:[0-9]+:[[:space:]]*#' \
      | grep -vE '\[0-9\]\[0-9\] |\[0-9\]\{2,3\}|\\d\{\{?2,3\}')
report "no Track_* globs in tools/: a take is NN Name too" \
       "match \"NN Name\" takes on the same line (TAKE_STEM_RE in verify_take.sh, newest_take in soak_monitor.sh)" \
       "$HITS"

# ── 5. New sessions honour the Local Storage override ───────────────────────
# Record entry points (OSC, transport bar) hardcoded
# ~/Music/Zynforge Sessions, so a remote-triggered take landed on the wrong
# drive. AudioEngine::getSessionsRoot() is the single resolver.
HITS=$(grep -rn 'getChildFile ("Zynforge Sessions")' $SCOPE 2>/dev/null \
       | grep -v "AudioEngine.cpp")
report "sessions root resolved via AudioEngine::getSessionsRoot()" \
       "hardcoding ~/Music ignores the engineer's Local Storage override" \
       "$HITS"

# ── 6. Shared .settings writers reload-to-REPLACE ───────────────────────────
# Five PropertiesFile instances share one file; a bare reload() MERGES, so a
# key another writer just deleted comes back on the next save.
# reload() is only legal as the second half of a clear()+reload() pair, so look
# at the PRECEDING line rather than the match itself.
HITS=$(grep -rn -B1 -- "->reload();" $SCOPE 2>/dev/null \
       | awk '/->reload\(\);$/ { if (prev !~ /clear\(\)/) print; } { prev = $0 }')
report "no bare reload() on the shared settings file" \
       "use reloadAppPropsBeforeWrite() / reloadReplace() -- a plain reload merges" \
       "$HITS"

# ── 8. Device reconfiguration is guarded against a live take ───────────────
# setAudioDeviceSetup()/initialise() RESTART the device, and
# AudioEngine::audioDeviceStopped -> recorder.release() -> stopRecording(). So
# ANY caller that reconfigures the device mid-take silently ENDS it. The DEVICE
# panel let you stop a show by nudging the buffer-size combo.
# AudioEngine's own ctor/init calls are exempt (there's no take at boot).
HITS=""
while IFS= read -r m; do
    [[ -z "$m" ]] && continue
    f="${m%%:*}"; ln="${m#*:}"; ln="${ln%%:*}"
    [[ "$f" == *"AudioEngine.cpp" ]] && continue          # boot-time init
    # The guard must be nearby: same function, so look back 40 lines for an
    # isRecording()/blockedWhileRecording() check. Comments stripped so a
    # commented-out guard can't satisfy it.
    START=$(( ln > 40 ? ln - 40 : 1 ))
    WIN=$(sed -n "${START},${ln}p" "$f" 2>/dev/null | sed 's,//.*,,')
    grep -q "isRecording\|blockedWhileRecording" <<<"$WIN" || HITS+="$m"$'\n'
done < <(grep -rn "setAudioDeviceSetup (\|deviceManager.initialise (\|getDeviceManager().initialise (" $SCOPE 2>/dev/null)
report "device reconfiguration is guarded against a live take" \
       "setAudioDeviceSetup/initialise restart the device, which stops the recorder" \
       "$(printf '%s' "$HITS")"

# ── 11. Theme/ must not hardcode a foreground over a caller's accent ───────
# The DESIGN gate bans bare Colours::white/black -- but it EXCLUDES Theme/,
# because Theme/ is where the sanctioned helpers live. That exclusion is how
# ZynForgeLookAndFeel::drawToggleButton shipped a hardcoded white letter over
# whatever accent the call site set: correct only for record red, and about
# 1.2:1 (unreadable) on solo yellow -- the chip an engineer scans mid-show.
# A LookAndFeel paints for EVERY call site, so a wrong constant there is the
# most expensive place in the codebase to put one.
#
# Sanctioned producers of raw white/black are the two helpers themselves:
#   brand::gloss(a)   -- specular sheen
#   brand::onSignal(bg) -- picks the legible foreground FROM the background
# Anything else in Theme/ that names Colours::white/black must justify itself
# in the allow-list below.
HITS=""
while IFS= read -r m; do
    [[ -z "$m" ]] && continue
    f="${m%%:*}"
    # BrandColors.h defines gloss() and onSignal(); those ARE the sanctioned
    # producers. Everything else in Theme/ is a call site.
    [[ "$f" == *"BrandColors.h" ]] && continue
    HITS+="$m"$'\n'
done < <(grep -rn "Colours::white\|Colours::black" Source/Theme 2>/dev/null \
         | sed 's,//.*,,' | grep "Colours::")
report "Theme/ paints accents via brand::onSignal, not hardcoded white/black" \
       "a LookAndFeel paints for every call site -- a fixed foreground over a caller-supplied accent is unreadable on half the palette" \
       "$(printf '%s' "$HITS")"

# ── 12. A std::thread member is never left unjoined behind a flag check ────
# Destroying a joinable std::thread calls std::terminate() -- the whole process
# aborts, no crash dialog, no save. The trap is a reader thread that clears its
# OWN run flag when the peer disconnects: a teardown written as
#
#     if (! running.exchange (false)) return;   // <- skips everything below
#     socket->close();
#     if (reader.joinable()) reader.join();
#
# then early-returns without joining, and the destructor aborts. This shipped
# twice: CaptureLink fixed it in 2026, the console TCP transports repeated it,
# and a Yamaha/A&H desk dropping its link killed the app on the next Connect or
# on quit. Join UNCONDITIONALLY; the flag decides whether to do work, never
# whether to join.
HITS=""
while IFS= read -r m; do
    [[ -z "$m" ]] && continue
    f="${m%%:*}"; ln="${m#*:}"; ln="${ln%%:*}"
    # The candidate line itself must be CODE, not a comment describing the
    # anti-pattern. (Rules 1-7 were once blind to a commented-out call; this is
    # the same mistake mirrored -- a comment producing a false positive.)
    CODE=$(sed -n "${ln}p" "$f" 2>/dev/null | sed 's,//.*,,')
    grep -q "exchange *(false)) *return" <<<"$CODE" || continue
    END=$(( ln + 15 ))
    WIN=$(sed -n "${ln},${END}p" "$f" 2>/dev/null | sed 's,//.*,,')
    grep -q "\.join *()" <<<"$WIN" && HITS+="$m"$'\n'
done < <(grep -rn "exchange (false)) return\|exchange(false)) return" $SCOPE 2>/dev/null)
report "no std::thread join is skipped by an early flag return" \
       "destroying a joinable std::thread calls std::terminate() -- join unconditionally" \
       "$(printf '%s' "$HITS")"

# ── 13. Deferred callbacks never retain naked owner pointers ────────────────
# Timer::callAfterDelay callbacks are independent Timer objects. They can fire
# after a fast quit has destroyed MainComponent. A raw [this] capture shipped
# in every startup callback and made quit-during-launch a UAF window.
HITS=""
while IFS= read -r m; do
    [[ -z "$m" ]] && continue
    f="${m%%:*}"; rest="${m#*:}"; ln="${rest%%:*}"
    WIN=$(sed -n "${ln},$((ln + 2))p" "$f" 2>/dev/null | sed 's,//.*,,' )
    grep -q '\[this' <<<"$WIN" && HITS+="$m"$'\n'
done < <(grep -rn "Timer::callAfterDelay" Source/UI/MainComponent*.cpp 2>/dev/null)
report "MainComponent delayed callbacks use SafePointer" \
       "a delayed raw this capture can fire after fast-quit destroys the window" \
       "$(printf '%s' "$HITS")"

# MessageManager jobs may execute after the owner's destructor. AudioEngine's
# shared async handle is the only sanctioned capture in these adapters.
HITS=$(grep -rn "MessageManager::callAsync" Source/Audio Source/Network 2>/dev/null \
       | grep -E '\[eng(,|\])')
report "queued engine callbacks capture the invalidatable async handle" \
       "a raw AudioEngine pointer in a queued callback becomes UAF on shutdown" \
       "$HITS"

HITS=""
grep -q "performRemoteTransport (AudioEngine::RemoteTransportAction::StartRecord" Source/Audio/OscRemote.cpp \
    || HITS+=$'\nSource/Audio/OscRemote.cpp: OSC record bypasses AudioEngine\047s host boundary'
grep -q "performRemoteTransport (action, error)" Source/Network/DeskMacro.cpp \
    || HITS+=$'\nSource/Network/DeskMacro.cpp: desk macro transport bypasses AudioEngine\047s host boundary'
report "remote transports share the host interception boundary" \
       "daemon mode must intercept OSC and desk record and stop instead of operating the local recorder" \
       "$HITS"

HITS=""
grep -q "pathsafety::isSameOrDescendant (source, dest)" Source/UI/MainComponentSessionIO.cpp \
    || HITS="Source/UI/MainComponentSessionIO.cpp: Save As uses lexical source/destination containment"
grep -q "child.isSymbolicLink()" Source/UI/MainComponentSessionIO.cpp \
    || HITS+=$'\nSource/UI/MainComponentSessionIO.cpp: session copy follows directory symlinks'
report "session copies reject canonical recursion and symlink traversal" \
       "lexical paths let a symlink recurse into the source or copy private files from outside the session" \
       "$HITS"

# Component-owned asynchronous UI callbacks must carry a SafePointer.  Event
# handlers stored by the component itself are synchronous and intentionally not
# covered; only independent timers, menus, choosers, callouts and modal alerts
# can outlive their owner.
HITS=""
while IFS= read -r m; do
    [[ -z "$m" ]] && continue
    f="${m%%:*}"; rest="${m#*:}"; ln="${rest%%:*}"
    WIN=$(sed -n "${ln},$((ln + 8))p" "$f" 2>/dev/null | sed 's,//.*,,' )
    if grep -q '\[this' <<<"$WIN" && ! grep -q 'SafePointer' <<<"$WIN"; then
        HITS+="$m"$'\n'
    fi
done < <(grep -rn -E "MessageManager::callAsync|Timer::callAfterDelay|showAsync|showMenuAsync|launchAsynchronously|launchAsync" Source/UI 2>/dev/null)
report "asynchronous component callbacks carry a SafePointer" \
       "menus, choosers, callouts and modal callbacks can fire after their owning view is destroyed" \
       "$(printf '%s' "$HITS")"

HITS=""
EXPORT_BODY=$(sed -n '/void MainComponent::startExportTracksTo/,/^}/p' \
              Source/UI/MainComponentSessionIO.cpp 2>/dev/null)
grep -q "sessionJobs.reserve()" <<<"$EXPORT_BODY" \
    || HITS="Source/UI/MainComponentSessionIO.cpp: background track export is not marked busy"
grep -q "sessionJobs.launch (" <<<"$EXPORT_BODY" \
    || HITS+=$'\nSource/UI/MainComponentSessionIO.cpp: background track export bypasses the session job runner (which owns the busy release)'
report "background exports hold the session-I/O exclusion gate" \
       "without the gate, Save As/session switching can overlap an export and a second export can block the UI joining a multi-hour encode" \
       "$HITS"

HITS=""
IMPORT_LAUNCH=$(sed -n '/void MainComponent::onImportAudioFiles/,/^}/p' \
              Source/UI/MainComponentSessionIO.cpp 2>/dev/null)
IMPORT_BODY=$(sed -n '/void MainComponent::completeAudioImport/,/^}/p' \
              Source/UI/MainComponentSessionIO.cpp 2>/dev/null)
grep -q "completeAudioImport (fc.getResults())" <<<"$IMPORT_LAUNCH" \
    || HITS="Source/UI/MainComponentSessionIO.cpp: picker bypasses the guarded import completion"
grep -q "sessionJobs.launch (" <<<"$IMPORT_BODY" \
    || HITS+=$'\nSource/UI/MainComponentSessionIO.cpp: audio import no longer runs on the owned worker'
grep -q "audioimport::importFiles" <<<"$IMPORT_BODY" \
    || HITS+=$'\nSource/UI/MainComponentSessionIO.cpp: audio decode/resample has returned to the message thread'
report "audio import stays off the message thread" \
       "decoding/resampling a show-length file inline freezes every control and meter until import ends" \
       "$HITS"

# Session/project metadata and user-facing exports must be staged before
# replacement. A direct replaceWithText truncates an existing file first, so a
# disk-full/crash error destroys the last known-good state.
HITS=$(grep -rn "replaceWithText" $SCOPE --include='*.cpp' --include='*.h' 2>/dev/null \
       | grep -v 'Source/Audio/AtomicFile.h')
report "persistent text writes use atomic replacement" \
       "direct replaceWithText can truncate the previous session/report on failure" \
       "$HITS"

HITS=""
grep -q "installCompletedExport" Source/Audio/TrackExporter.cpp \
    || HITS+=$'\nSource/Audio/TrackExporter.cpp: track export no longer installs transactionally'
grep -q "installBounce" Source/Audio/AudioEngineClips.cpp \
    || HITS+=$'\nSource/Audio/AudioEngineClips.cpp: bounce no longer installs transactionally'
report "long renders are cancellable and transactionally installed" \
       "UI-thread rendering freezes the show UI, while early destination deletion loses the previous deliverable on failure" \
       "$HITS"

# Session-file jobs run ONLY on SessionJobRunner, which releases the
# session-I/O reservation on every worker exit path before the completion
# runs. Eight hand-written std::thread launches each owned their own release;
# the track export's cancel path returned before posting it and left the
# session busy forever after a quit-cancel. A raw thread here reopens that.
# SerialWorker is exempt: it runs cache housekeeping and holds no reservation.
HITS=$(grep -rn "std::thread *(" Source/UI --include='*.cpp' --include='*.h' 2>/dev/null \
       | sed 's,//.*,,' | grep "std::thread *(" | grep -v 'Source/UI/SessionJobRunner.h' \
       | grep -v 'Source/UI/SerialWorker.h')
RUNNER_RELEASE=$(sed -n '/MessageManager::callAsync/,/});/p' Source/UI/SessionJobRunner.h 2>/dev/null \
                 | sed 's,//.*,,' | grep -n "busy.store (false)\|if (done) done()" | cut -d: -f2 | tr -d ' ' | tr '\n' '|')
[[ "$RUNNER_RELEASE" == "state->busy.store(false);|if(done)done();|" ]] \
    || HITS+=$'\nSource/UI/SessionJobRunner.h: the completion no longer releases the reservation before running'
report "session jobs release their reservation structurally" \
       "a worker that owns its own busy release can skip it on an early return and wedge every session operation" \
       "$HITS"

# A UI worker must never hold the recorder's structure lock across a render:
# the 10 Hz timer's captureStatus() takes it, so the whole UI freezes until
# the render ends. Renderers snapshot strips under a brief lock of their own.
HITS=$(grep -rn "getStructureLock" Source/UI --include='*.cpp' --include='*.h' 2>/dev/null \
       | sed 's,//.*,,' | grep "getStructureLock")
report "UI workers never hold the structure lock across a render" \
       "a bounce holding it froze the message thread (captureStatus) for the whole render" \
       "$HITS"

# The mix rules have ONE definition, Source/Audio/MixKernel.h, shared by the
# audio callback and the offline bounce. A pan law, solo gate, fader floor or
# master gain re-derived in either file is how the two drifted.
HITS=$(grep -nE 'MathConstants<double>::halfPi|anySolo *\?|kFaderFloorDb|decibelsToGain.*masterState' \
       Source/Audio/AudioEngine.cpp Source/Audio/AudioEngineClips.cpp 2>/dev/null \
       | grep -vE '^[^:]+:[0-9]+: *//')
report "mix rules live only in MixKernel.h" \
       "a second copy of a rule lets live playback and the bounce disagree" \
       "$HITS"

# Remote control (console OSC, desk macros, MIDI control surface) is ONE
# by-value AudioEngine member, RemoteControl. By value: their threads call back
# through engine.getRemotes(), and a unique_ptr is already reset while the
# object it owned is being destroyed. One member: the engine doesn't regrow
# its own copies of the servers.
HITS=$(sed 's,//.*,,' Source/Audio/AudioEngine.h 2>/dev/null \
       | grep -nE "unique_ptr<(OscRemote|MidiControlSurface)>")
grep -qE '^ *RemoteControl +remotes' Source/Audio/AudioEngine.h \
    || HITS+=$'\nSource/Audio/AudioEngine.h: RemoteControl is not a by-value member named remotes'
report "remote control is one by-value engine member" \
       "a remote thread calling back during teardown would dereference a reset pointer" \
       "$HITS"

HITS=""
grep -q "eng.setRecordStereoMix (stereoMixB.getToggleState())" Source/UI/SessionSettingsDialog.cpp \
    || HITS="Source/UI/SessionSettingsDialog.cpp: optional stereo-mix recorder has no user-facing control"
grep -q "stereoMixWriter->write" Source/Audio/AudioEngine.cpp \
    && grep -q "stereoMixWriteFailed.store (true" Source/Audio/AudioEngine.cpp \
    || HITS+=$'\nSource/Audio/AudioEngine.cpp: stereo-mix FIFO/write failure is ignored'
report "optional stereo-mix capture is controllable and failure-visible" \
       "an unreachable option or ignored writer failure produces no mix while the operator believes it is enabled" \
       "$HITS"

# juce::OSCReceiver parses on its own thread with no #bundle depth cap; one
# nested-bundle datagram from any LAN host overflowed that thread's stack and
# crashed the app. Every OSC socket goes through OscPacketReceiver. (Its
# Listener / MessageLoopCallback types, spelled juce::OSCReceiver::..., are fine.)
HITS=$(grep -rnE 'juce::OSCReceiver([^:]|$)' $SCOPE 2>/dev/null | grep -vE '^[^:]+:[0-9]+:[[:space:]]*//')
report "OSC datagrams are parsed by the depth-capped OscPacketReceiver" \
       "use OscPacketReceiver (Source/Network/OscPacketReceiver.h), never juce::OSCReceiver" \
       "$HITS"

# juce::JSON::parse recurses with no depth cap, so text off a socket reaches it
# only through linesocket::parseJson. Two parsers here once skipped the guard
# while the docs said every parser ran it, and a third trusted a guard that had
# fallen out of step with the parser. Loading a File is local session state.
HITS=$(grep -rnE 'JSON::(parse|fromString)' Source/Network Source/Capture 2>/dev/null \
       | grep -vE '^[^:]+:[0-9]+:[[:space:]]*//' \
       | grep -v '^Source/Network/LineSocket\.h:' \
       | grep -vE '^Source/Network/ConsoleLink\.cpp:[0-9]+:.*JSON::parse \(f\)')
report "network text reaches juce::JSON::parse only through the depth guard" \
       "call linesocket::parseJson (Source/Network/LineSocket.h), never juce::JSON::parse, on anything off a socket" \
       "$HITS"

HITS=$(grep -rnE '(^|[^A-Za-z_])stopThread \(' Source --include='*.h' --include='*.cpp' --include='*.mm' \
       | grep -v '^Source/Tests/' | grep -v 'stopThread (-1)')
HITS="$HITS$(grep -rnE 'juce::ThreadPool' Source --include='*.h' --include='*.cpp' \
       | grep -v '^Source/Tests/' | grep -v '^Source/UI/SerialWorker\.h:')"
report "no thread can be killed by force" \
       "JUCE kills a thread that outlives a stopThread timeout (0 kills at once), locks held and writes half done; a ThreadPool does it after 500 ms. Use stopThread (-1), and stop a juce::TimeSliceThread before its destructor does it with 2 s" \
       "$HITS"

# 2026-11-23 show: a drive-health poll launched `diskutil` with
# juce::ChildProcess (fork()) every 72 s of a take. fork() froze the whole
# process long enough for CoreAudio to skip an IO cycle, and every channel
# lost a buffer each time. A tool is launched with posix_spawn only
# (runToolOutput in MultitrackRecorder.cpp, CaptureSupervisor), never mid-take.
HITS=$(grep -rnE 'ChildProcess|(^|[^A-Za-z_.>:])(fork|vfork|popen|system)[[:space:]]*\(' Source \
           --include='*.h' --include='*.cpp' --include='*.mm' \
       | grep -v '^Source/Tests/' | grep -vE '^[^:]+:[0-9]+:[[:space:]]*(//|\*)')
report "no process is launched with fork()" \
       "fork() (juce::ChildProcess, popen, system) froze the recorder long enough for CoreAudio to skip a cycle (2026-11-23 show). Launch a tool with posix_spawn (runToolOutput in MultitrackRecorder.cpp), and never while a take or playback rolls" \
       "$HITS"

HITS=""
grep -q 'COMMAND /usr/bin/codesign --force --sign -' CMakeLists.txt \
    || HITS="CMakeLists.txt: local app bundle is not resealed after the capture helper is embedded"
report "packaged app is sealed after helper embedding" \
       "copying the helper after link invalidates the bundle signature and makes strict verification fail" \
       "$HITS"

HITS=""
DEPLOY_LINE=$(grep -n 'CMAKE_OSX_DEPLOYMENT_TARGET "12.0"' CMakeLists.txt | head -1 | cut -d: -f1)
PROJECT_LINE=$(grep -n '^project(' CMakeLists.txt | head -1 | cut -d: -f1)
if [[ -z "$DEPLOY_LINE" ]]; then
    HITS="CMakeLists.txt: deployment target is outside Xcode 27's supported macOS 12.0+ range"
elif [[ -z "$PROJECT_LINE" || "$DEPLOY_LINE" -ge "$PROJECT_LINE" ]]; then
    HITS="CMakeLists.txt: deployment target is assigned after project(), too late for compiler/toolchain initialization"
fi
report "deployment target is accepted by the supported Xcode toolchain" \
       "Xcode 27 rejects macOS 11, while a target assigned after project() silently links a clean build for the host OS" \
       "$HITS"

# A worker's stack is 512 KiB on macOS. A 1 MiB array in a function that ran on
# a job thread faulted on entry, so Save As, Handoff and cross-volume Move took
# the app down. Large buffers go on the heap.
HITS=$(grep -rnE '(std::array<[a-zA-Z_:0-9 ]+, *[0-9]+ *\* *1024|(char|float|double|juce::uint8) +[a-zA-Z_]+\[[0-9]+ *\* *1024\])' $SCOPE 2>/dev/null \
    | grep -vE '^[^:]+:[0-9]+:[[:space:]]*//')
report "no megabyte buffers on a thread's stack" \
       "use std::vector or juce::HeapBlock; a worker thread has only 512 KiB of stack" \
       "$HITS"

# Every PropertiesFile shares one .settings file and saves its whole copy, so a
# UI writer that skips the reload silently undoes a strip's patch or name.
HITS=$(grep -rn 'saveIfNeeded' Source/UI 2>/dev/null | grep -vE '^[^:]+:[0-9]+:[[:space:]]*//' \
    | grep -v '^Source/UI/TwinRecorderDialog\.h:')
report "UI settings writes reload first" \
       "use zynforge::updateSettings (Source/Audio/SettingsFile.h); TwinRecorderDialog reloads through its host" \
       "$HITS"

# The recorder's strips are not always a session's mixer, and a write of an
# unloaded mixer replaced a whole show's session_mix.json with zero strips. So
# only SessionMixFile.h names that file for writing. The listed files read it,
# copy it into backups or journal it; they never write the in-memory mixer.
HITS=$(grep -rnE '"session_mix\.json"' $SCOPE 2>/dev/null \
    | grep -vE '^[^:]+:[0-9]+:[[:space:]]*//' \
    | grep -vE '^Source/Audio/(SessionMixFile|SessionBackup|SessionRemovedData|ShowHandoff|TrackFileTransaction)\.h:' \
    | grep -vE '^Source/UI/(MainComponentCues|MainComponentHelp)\.cpp:')
grep -q 'sessionmix::refusal' Source/UI/SessionMetadataWriter.h \
    || HITS+=$'\nSource/UI/SessionMetadataWriter.h: the metadata writer no longer applies the mixer guard'
grep -q 'sessionmix::write' Source/Audio/AudioEngine.cpp \
    || HITS+=$'\nSource/Audio/AudioEngine.cpp: the engine no longer writes the mix through the mixer guard'
report "session_mix.json is written only through the mixer guard" \
       "use sessionmix::write (Source/Audio/SessionMixFile.h); it refuses a mixer that is not this session's" \
       "$HITS"

# ── A take's status never waits on a drive ──────────────────────────────────
# A stat on a dead mount blocks until the OS gives up. The 10 Hz UI tick runs on
# the thread STOP needs, and the daemon's status runs under the lock its STOP
# needs, so a copy's hung NAS froze the window and held the take. Take readings
# come from the recorder's volume probes (readDiskEstimate), which only load
# atomics. The lines allowed below are the between-takes free-space read,
# behind isTakeOnDisk. hasSessionFolder is how a tick asks whether there is a
# session. The SMART poll and the idle record-time figure ask their drives on
# threads of their own, and the figure (which stats every destination) is
# worked out only in refreshIdleRecordTime, once they have answered.
FS_CALLS='isDirectory\(\)|existsAsFile\(\)|\.exists\(\)|getBytesFreeOnVolume|getVolumeTotalSize|estimateMinutesRemaining'
HITS=$(grep -n "getCaptureLengthSamples" Source/UI/MainComponentTimer.cpp 2>/dev/null | sed 's,//.*,,' | grep "getCaptureLengthSamples")
report "the 10 Hz tick reads no take length" \
       "getTrackLengthSamples takes the lock the audio thread only tries, and a miss is a block of silence" \
       "$HITS"

HITS=$(sed -n '/void AudioEngine::noteLastCapture (/,/^    }/p' Source/Audio/AudioEngine.cpp 2>/dev/null \
       | sed 's,//.*,,' | grep -E "$FS_CALLS|loadFile")
report "noting a capture reads nothing back from the take's volume" \
       "it runs as the take rolls, on the thread that is STOP" \
       "$HITS"

HITS=$(sed -n '/EngineStatus CaptureDaemon::buildStatus/,/^    }/p' Source/Capture/CaptureDaemon.cpp 2>/dev/null \
       | grep -E "$FS_CALLS" | sed 's,^,buildStatus: ,')
TICK=$(grep -nE "$FS_CALLS" Source/UI/MainComponentTimer.cpp 2>/dev/null \
       | grep -vE 'active\.isDirectory\(\) \? active|sessRoot\.exists\(\)|getBytesFreeOnVolume\(\);|^[0-9]+:[[:space:]]*//')
[[ -n "$TICK" ]] && HITS+=$'\n'"Source/UI/MainComponentTimer.cpp:$TICK"
TICK=$(awk '/^void MainComponent::refreshIdleRecordTime/ { inside = 1 }
            inside && /^}/ { inside = 0 }
            ! inside && /refreshDiskMinutesRemaining/ && ! /^[[:space:]]*\/\// { print NR ": " $0 }' \
       Source/UI/MainComponentTimer.cpp 2>/dev/null)
grep -q '^void MainComponent::refreshIdleRecordTime' Source/UI/MainComponentTimer.cpp \
    || TICK+=$'\n'"refreshIdleRecordTime moved; point this rule at it"
[[ -n "$TICK" ]] && HITS+=$'\n'"Source/UI/MainComponentTimer.cpp (record time outside refreshIdleRecordTime):$TICK"
# EDIT's own 24 Hz timer runs on that thread too, through finalization.
grep -q 'void EditPage::timerCallback' Source/UI/EditPage.cpp \
    || HITS+=$'\nSource/UI/EditPage.cpp: the EDIT timer moved; point this rule at it'
EDIT_TICK=$(sed -n '/void EditPage::timerCallback/,/^    }/p' Source/UI/EditPage.cpp 2>/dev/null \
            | sed 's,//.*,,' | grep -E "$FS_CALLS")
[[ -n "$EDIT_TICK" ]] && HITS+=$'\n'"Source/UI/EditPage.cpp (timerCallback): $EDIT_TICK"
# The autosave check runs on that tick too. While a take's files close after a
# device loss nothing is recording and no job holds the slot, and it used to
# stat the folder there and even queue a save into it (2026-11-24, MAIN-04).
AUTOSAVE=$(sed -n '/void MainComponent::serviceAutosave/,/^}/p' Source/UI/MainComponentSessionIO.cpp 2>/dev/null | sed 's,//.*,,')
if [[ -z "$AUTOSAVE" ]]; then
    HITS+=$'\n'"Source/UI/MainComponentSessionIO.cpp: serviceAutosave moved; point this rule at it"
else
    grep -q 'isTakeOnDisk' <<<"$AUTOSAVE" \
        || HITS+=$'\n'"Source/UI/MainComponentSessionIO.cpp (serviceAutosave): no isTakeOnDisk guard"
    AUTOSAVE_FS=$(grep -E "$FS_CALLS" <<<"$AUTOSAVE")
    [[ -n "$AUTOSAVE_FS" ]] && HITS+=$'\n'"Source/UI/MainComponentSessionIO.cpp (serviceAutosave): $AUTOSAVE_FS"
fi
report "a take's status path reads no disk" \
       "read recorder.readDiskEstimate(), or gate an idle-only read behind engine.isTakeOnDisk()" \
       "$(sed '/^$/d' <<<"$HITS")"

# ── The device test tone stays on the monitor pair ──────────────────────────
# JUCE's test sound mixes into every output after the callback, so it reached
# every desk return, past master MUTE and over a rolling take.
report "the device test goes through the engine" \
       "use AudioEngine::playTestTone, which sounds on the master pair only" \
       "$(grep -rn --include='*.cpp' --include='*.h' 'playTestSound' $SCOPE)"

# ── A failed read is a failure ──────────────────────────────────────────────
# JUCE's readers fill a short read with zeros and return true, so a render on a
# dropping drive reported success over digital silence. Only ConcatReader::create
# and openCheckedReader can see that. Playback and drawing may go without: a bad
# block plays as silence there. The direct opens allowed below read only a file's
# format and length, never its samples, except ScanInput.h, which only draws: its
# readers stay inside MultiPartReader.h and EditTrackRow.h.
HITS=$(grep -rn 'createUnchecked' $SCOPE 2>/dev/null \
       | grep -vE 'Source/Audio/(MultiPartReader\.h|SessionPlayer\.cpp)|Source/UI/EditTrackRow\.h')
HITS+=$(grep -rnE 'scanio::|createForScan' $SCOPE 2>/dev/null \
       | grep -vE 'Source/Audio/(MultiPartReader|ScanInput)\.h|Source/UI/EditTrackRow\.h' \
       | grep -vE 'Source/UI/EditPage\.cpp:[0-9]+:.*scanio::(start|pause|resume)ScanThread')
HITS+=$(grep -rnE '\.createReaderFor \(' $SCOPE 2>/dev/null \
       | grep -vE 'Source/Audio/(CheckedAudioReader\.h|MultiPartReader\.h|MultitrackRecorder\.cpp|SessionInterchange\.h|ScanInput\.h)|Source/UI/MainComponentSessionIO\.cpp|^[^:]+:[0-9]+:[[:space:]]*//')
report "whatever writes or reports from audio opens it checked" \
       "use ConcatReader::create or openCheckedReader; a length or format probe joins the allow-list here" \
       "$HITS"

# Waveform scans and the SHA-256 pass read whole takes past the page cache. On
# an external exFAT drive the cache's read-ahead for a session's files was
# thrown away before use: 2.7 GB/s from the drive for a few MB/s of audio.
HITS=""
grep -q 'uncached::FileInput::open (file)' Source/Audio/ScanInput.h 2>/dev/null \
    || HITS+="Source/Audio/ScanInput.h: scanio::openStream no longer opens uncached::FileInput"$'\n'
grep -q 'uncached::FileInput::open (f)' Source/Audio/FastHash.h 2>/dev/null \
    || HITS+="Source/Audio/FastHash.h: fileSha256 no longer opens uncached::FileInput"$'\n'
grep -q 'scanio::startScanThread' Source/UI/EditPage.cpp 2>/dev/null \
    || HITS+="Source/UI/EditPage.cpp: scan threads no longer start through scanio::startScanThread"$'\n'
# ...and read nothing while a take is on disk: it is the take's drive.
grep -q 'scanio::pauseScanThread' Source/UI/EditPage.cpp 2>/dev/null \
    || HITS+="Source/UI/EditPage.cpp: scan threads no longer pause while a take is on disk"$'\n'
HITS+=$(grep -nE 'FileInputStream|createInputStream' Source/Audio/ScanInput.h Source/Audio/FastHash.h 2>/dev/null \
        | grep -vE '^[^:]+:[0-9]+:[[:space:]]*//|InputStream\* createInputStream')
HITS+=$(grep -rnE 'setiopolicy_np|setpriority \(' Source/UI/EditPage.cpp Source/Audio/ScanInput.h 2>/dev/null \
        | grep -vE '^[^:]+:[0-9]+:[[:space:]]*//')
report "whole-file scans and hashes read past the page cache" \
       "open them with uncached::FileInput (UncachedFileInput.h); start scan threads with scanio::startScanThread" \
       "$HITS"

# ── Nothing modal stays in front of a take that starts behind it ───────────
# A take can start behind an open prompt (desk macro, OSC, Mackie, twin,
# helper, punch window). A modal swallows the click on STOP and takes Space.
# The 2026-11-11 audit found ~40 prompts across five areas that stayed up
# for the whole take after the 11-04 fix marked only one area's. Every modal
# entry in Source/UI must be marked closesForTake / launchClosesForTake /
# askClosesForTake within the 14 lines above it (or 3 below), or carry a
# "modal-over-take-ok:" comment saying why it may stay (the take's own ways
# out). AlertWindow::showAsync and showMessageBoxAsync open a message later
# and can never be marked, so they count as unmarked. Native file panels
# (FileChooser::launchAsync) can't be closed without losing their callback
# and are out of scope.
HITS=""
for f in $(grep -rlE 'enterModalState|launchAsync *\(|launchAsynchronously|showAsync *\(|showMessageBoxAsync' \
           Source/UI --include='*.cpp' --include='*.h' 2>/dev/null | grep -v 'FloatingLaunch.h'); do
    out=$(awk -v F="$f" '
        { raw[NR] = $0; code = $0; sub(/\/\/.*/, "", code); c[NR] = code }
        END {
            for (i = 1; i <= NR; i++) {
                if (c[i] !~ /enterModalState *\(|\.launchAsync *\(|launchAsynchronously|showAsync *\(|showMessageBoxAsync/) continue
                if (c[i] ~ /[Cc]hooser->launchAsync/) continue
                ok = 0
                for (j = i - 14; j <= i + 3; j++)
                    if (j > 0 && j <= NR && (c[j] ~ /closesForTake|askClosesForTake/ || raw[j] ~ /modal-over-take-ok:/)) ok = 1
                if (c[i] ~ /showAsync *\(|showMessageBoxAsync/) ok = 0
                if (! ok) printf "%s:%d: %s\n", F, i, substr(raw[i], 1, 110)
            }
        }' "$f")
    [[ -n "$out" ]] && HITS+="$out"$'\n'
done
report "every modal closes for a take started behind it" \
       "mark it with closesForTake / launchClosesForTake / askClosesForTake (FloatingLaunch.h), or say why with a modal-over-take-ok: comment" \
       "$HITS"

# ── Playback reads its clip lists without the editors' lock ─────────────────
# A clip edit held clipsLock while the render tried it, and every miss was a
# block of silence on every output (2026-11-24, PLAY-01). The render now reads
# a published ClipSet; clipsLock belongs to the editors only.
HITS=""
for fn in renderBlock prepareJump cueUpcoming; do
    BODY=$(sed -n "/SessionPlayer::$fn (/,/^    }/p" Source/Audio/SessionPlayer.cpp 2>/dev/null | sed 's,//.*,,')
    if [[ -z "$BODY" ]]; then
        HITS+=$'\n'"Source/Audio/SessionPlayer.cpp: $fn moved; point this rule at it"
    elif grep -q 'clipsLock' <<<"$BODY"; then
        HITS+=$'\n'"Source/Audio/SessionPlayer.cpp ($fn): takes clipsLock"
    fi
done
report "playback reads clip lists without the editors' lock" \
       "the render, prepareJump and cueUpcoming read the published ClipSet; take clipsLock only on the editing side" \
       "$(sed '/^$/d' <<<"$HITS")"

# ── A SMART reading follows its volume, not a path ──────────────────────────
# To a path test the internal disk's folders are /Users and /private/var, and
# to statfs they are /System/Volumes/Data: a take that RECORD started in a new
# folder there lost the drive's SMART reading for the whole take (2026-12-05,
# MAIN-03). noteSmartDrives compares statfs volume ids.
HITS=""
BODY=$(sed -n '/^void MainComponent::noteSmartDrives/,/^}/p' Source/UI/MainComponentTimer.cpp 2>/dev/null | sed 's,//.*,,')
if [[ -z "$BODY" ]]; then
    HITS="Source/UI/MainComponentTimer.cpp: noteSmartDrives moved; point this rule at it"
elif grep -qE 'isAChildOf|getParentDirectory|volumeMountPointFor' <<<"$BODY"; then
    HITS="Source/UI/MainComponentTimer.cpp (noteSmartDrives): decides a drive by its path"
fi
report "a SMART reading follows its volume id, not a path" \
       "compare the folder's statfs id (smartVolumeWithin) with the id the reading was taken on" \
       "$HITS"

# ── A 16-bit export is dithered ─────────────────────────────────────────────
# JUCE's 16-bit writers keep the top 16 bits of an int32, a plain shift, so a
# deeper source handed to them straight was floored (2026-12-05, EXP-05). Each
# float write in TrackExporter.cpp sits beside the 16-bit choice.
HITS=""
WRITES=$(sed 's,//.*,,' Source/Audio/TrackExporter.cpp 2>/dev/null | grep -cE 'writeFromFloatArrays|writeFromAudioSampleBuffer')
CHOICES=$(sed 's,//.*,,' Source/Audio/TrackExporter.cpp 2>/dev/null | grep -cE 'SixteenBitDither::wanted')
if (( WRITES > CHOICES )); then
    HITS="Source/Audio/TrackExporter.cpp: $WRITES float writes, $CHOICES with the 16-bit dither choice"
fi
report "a 16-bit export is dithered" \
       "write 16-bit through SixteenBitDither when SixteenBitDither::wanted (writer); 24-bit and float stay bit-exact" \
       "$HITS"

echo
if [[ $FAIL -eq 0 ]]; then
    green "invariants audit: CLEAN"
else
    red "invariants audit: VIOLATIONS — see above"
fi
exit $FAIL
