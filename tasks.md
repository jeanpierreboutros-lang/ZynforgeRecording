# Project Tasks

## Bug audit, 2026-12-04 (fixed 2026-12-05)

A seventh whole-codebase review at `920fa17` (eleven read-only reviewers, all 196 production source files) made 63 findings: 0 critical, 6 high, 20 medium, 37 low. The register is `ZynforgeRecording-audit-2026-12-04.md` beside the repository; never commit it, the repository is public. The owner said "Fix all" without answering the audit's eight questions, so the lead made those calls (the top two ADRs of [decisions.md](decisions.md)). Eight fixers worked on worktree branches, each finding tested red first, merged on `integrate/fix-2026-12-05` with two lead commits. Details are in CHANGELOG *Fixed — the 2026-12-04 review* and testing.md.

- [x] High: PLAY-01 (a FLAC session on a dying drive hung the app), EDIT-01 (a crossfade faded a grouped strip's whole clip), MIX-02 (Link on a recorded strip made the next RECORD refuse), ENG-01 (a monitor output re-clocked the interface), MIX-01 and HELP-01 (helper mode: a cue during the helper's STOP dropped arms and inputs; a device restart in place ended the take).
- [x] fcb4129 rework: SES-01, SES-04, DLG-02, MAIN-02 (with DLG-06): copy drives belong to the session they were picked in, on every route that makes a session folder; the dialog is single-instance and never writes stale drives; BACKUP ! resets with the session.
- [x] Recording: CAP-01 (StereoMix hole kept in time), CAP-02 (copies never delete a punch the primary failed), CAP-03 (Session Format & Recording during a save says so), CAP-04 (relative strip-move journals), CAP-05 (a copy's kept take says why).
- [x] Device and helper: ENG-02 (monitor output back after a loss), DLG-03 (DEVICE Apply during a take), HELP-02 (a dropped link wakes a waiting STOP), HELP-03 (a twin take started with the link down is re-linked), HELP-04 (a locked helper follower answers STOP truly), MAIN-01 (remote RECORD while the helper stops).
- [x] Playback: PLAY-02 (Paste overwrites), PLAY-03 (first block after a jump at large buffers), PLAY-04 (a clashing top strip counts), PLAY-05 (FLAC over 2 GiB at deep zoom).
- [x] EDIT: EDIT-02 (lanes repaint), EDIT-03 (peers follow only lined-up clips), EDIT-04 (row controls during a take), EDIT-05 (Consolidate lock message), EDIT-06 (pasted clip peaks after a punch), EDIT-07 (fit width).
- [x] Mixer and cues: MIX-03 (+ Cue / Update store held inputs), MIX-04 (one clip pip for all views), MIX-05 (cue recall keeps the pair's patch), MIX-06 and DLG-01 (one press, one menu, on strips and the setlist bar).
- [x] Console and remotes: NET-01 (monotonic link clock), NET-02 (desk channels by saved patch), NET-03 (A&H Bank Select), NET-04 and NET-05 (refused remote commands say why), NET-06 (a returning Mackie surface is refreshed), NET-07 (MCU time display during a take), NET-08 (OSC panel shows the live port).
- [x] Sessions: SES-02 (Open and New wait for a save), SES-03 (`verify_take.sh` and accented names), SES-05 (a Save As question no longer holds a take or Quit), SES-06 (crashed FLAC counted, never decoded whole), DLG-05 (New Session stays open when refused), DLG-07 (read-only mirror refused at pick), MAIN-07 ("Backup off" names the mirrors).
- [x] Main window and exports: MAIN-03 (SMART by volume id), MAIN-04 and MAIN-05 (pre-flight with a missing or not-yet-made folder), MAIN-06 (Option+Shift+1-4 on US/UK), MAIN-08 (tour names Option+R), DLG-04 (an error toast survives Tap STOP again), EXP-01 (marker saves kept, said and retried), EXP-02 (song export lists every warning), EXP-03 (Detect Songs skips muted clips), EXP-04 (QC floor ignores digital silence), EXP-05 (16-bit dither), EXP-06 (QC and Detect Songs cancel and progress).
- [x] Lead, on the merge: a mixer undo or redo keeps a stereo link the strips' audio was recorded in, and says so (`63b387b`, closes MIX-02's leftover); the MIXER's R pressed during a take says why, as EDIT's does (`aa63796`); Open and New Session wait out a plain save in flight instead of refusing (`f5d4944`: SES-02's first guard refused an open after any save, and broke *EDIT row fixes*); Backup & Mirror Drives closes with the main window (`329fa25`: ASan found its timer reading a window already gone).
- [x] Lead: full runs on `329fa25`: Release 2334 / 0, ASan/UBSan 2334 / 0 with no reports, TSan 2334 / 0 with no reports. Pushed; CI runs on that push (GitHub Actions). Installed `329fa25` on the development Mac (INSTALL.md; not opened yet, so its first launch asks for the microphone). The Mac mini still has `281c6c0`.
- [x] CI on `f5d4944` failed only the DLG-01 setlist-bar test on the runner's narrower virtual display; the test now fits its bar to the display.
- [ ] Owner: review the top two ADRs of [decisions.md](decisions.md): copy-drive ownership, no re-clock for a monitor output, helper ride-through, Paste overwrites, 16-bit TPDF dither, edit-group peers follow only lined-up clips, Link/Unlink refused on strips with audio (with the layout-restoring exception; reverting `dcb4ba5` alone gives the literal rule, and *EDIT row fixes* then needs its fixture to link through the engine), monotonic console clock, A&H Bank Select.
- [ ] Owner: run *2026-12-05 fix round* in [FIELD-TEST.md](FIELD-TEST.md) on the show rig, and the rehearsal take in SHOW-READINESS.md.
- [ ] Owner: set every tablet button that sends `/zynforge/record`, `/zynforge/play` or `/zynforge/scene` to send a value (1 on press); with the token alone they are now refused.

Left over (found while fixing):
- [ ] HELP-01: the helper relies on JUCE's own in-place restart; a device that comes back as a new device object within the 5 s grace still ends the helper's take. A loss reported from CoreAudio's thread now ends the take up to 5 s later than before.
- [ ] ENG-01: the DEVICE panel's own picks are not checked against the input's rate, and neither is JUCE's fallback to the default pair when the chosen devices are missing.
- [ ] MAIN-06: keyboard layouts other than US and UK (German, Spanish, ...) are not mapped for Option+Shift+1-4; AZERTY already works.
- [ ] EXP-01: Cmd+S does not itself retry an owed marker save (the 5 s retry and quit do), and a session-backup snapshot taken while a marker save is owed can copy the older `markers.json`.
- [ ] EXP-05: the export dialog does not say a 16-bit export is dithered.
- [ ] PLAY-03: with buffers above about 9000 samples a loop's wrap cue can still be missed and the wrap holds briefly (as before the fix).
- [ ] NET-08: when another app holds the OSC port the listener stays off (red text); there is no fall-back port.
- [ ] NET-02: strips whose saved patch is past the open device's inputs are not skipped: they take the desk channel of their saved request. A choice; confirm on a prep laptop.
- [ ] Look at on screen (tested headless only): the Session Format & Recording red footer (CAP-03), the `STEREO MIX HOLE` banner (CAP-01), the A&H scene numbers (no desk here).
- [ ] Flaky under load (seen by several teams, also on code they did not touch): *Take names fixes 2026-11-16* (two groups move strips right after a take without `waitForReportHashes`, refused "integrity hashes are still being written"); *Main window fixes / The strip menu's Delete asks first* ("Delete did not delete"); *Capture repairs / A backup unplugged while its files are hashed* (7, then 3 failures under load, then 0). Make each wait for the hash pass.
- [ ] Gate rules the teams suggested, not yet in `tools/invariants_audit.sh`: no `addMouseListener (this, true)` in Source/UI; no `currentTimeMillis` in ConsoleLink.cpp; no `listenedInput` in `setDeskChannelGain` or `forStripsHearing`; `openPlaybackReader` calls `watchAudio`; ScanInput.h uses `undoFlacIntSeek`; `openChosenDevice` and `reopenChosenDevice` call `outputTakesInputRate`; no `snapshotStrip (` outside `snapshotForCue` in MainComponentCues.cpp; every `connected.store (false)` in CaptureLink.cpp outside `disconnect()` sits under `replyLock`; a `createSessionFolderStructure` success status goes through `newSessionStatus`; no `setBackupDirectory ({})` / `setMirrors ({})` pair outside `clearCopyDrives`.

## New session clears the backup drive, 2026-12-04

- [x] File > New Session (dialog, Welcome, CSV, template, console) starts with no backup and no mirror; nothing on the old drives is touched; a refused New Session and Open keep them (ADR of 2026-12-04 in decisions.md). Reworked 2026-12-05: drives picked with no session open are kept by the next new session (see *Bug audit, 2026-12-04* above).
- [ ] Flaky under full-suite load: *Main window fixes / The strip menu's Delete asks first* failed once ("Delete did not delete") in the 2026-12-04 full run, passed 3 of 3 alone. Likely the delete waiting on the base take's background hash pass; make the test wait for the hashes, as other tests do.
- [x] Installed `fcb4129` on the development Mac on 2026-12-04; `4e0afa7` is in the Trash (INSTALL.md).
- [ ] Owner: pick each show's backup and mirror drives either with no session open, before making its session (the new session then keeps them), or after making it. Drives picked inside the last session are cleared by the next new session; the status line says so, and BACKUP OFF and pre-flight's red Backup row show it until new ones are picked (reworked 2026-12-05).

## Bug audit, 2026-11-22

The owner asked for a read of the whole codebase before the next show: "find real bugs, broken edge cases, and anything that falls over in front of a user". Seven reviewers read about 77,000 lines; every critical and high finding was re-checked by hand. 34 findings: 2 critical, 5 high, 7 medium, 20 low. The register is `ZynforgeRecording-audit-2026-11-22.md` beside the repository; never commit it, the repository is public. The owner said "GO FIX ALL": all are fixed in `a3ffc1b`, installed on the development Mac and pushed. Details are in CHANGELOG *Fixed — whole-codebase bug hunt, 2026-11-22*; the tests in testing.md.

- [x] C1: desk-macro STOP sent as the address alone is refused; valueless presses pair with their release (desk macros, and OSC `/zynforge/marker`).
- [x] C2: a punch on a strip with take parts but no main file no longer deletes them; such strips refuse every pass, and lead-ins delete only files they opened.
- [x] H1-H3: right-clicks never move faders or pans (`LeftClickOnly`); RECORD held for a save then LOCK still records; EDIT needs 5 px before a click becomes a clip edit.
- [x] H4, H5, M1, L1-L4: Convert to Stereo's own problems (shared channels, cues, undo, half-saved layout, status line, the last strip's stereo take).
- [x] M2-M7 and the remaining lows: right-click buttons, PATCH double-click, held rows after STOP, old-build helper, console TCP floods, song-export clipping, clock probe, MCU display, timecode truncation, speed-probe cancel, fade presets, crossfades, minimap, meter/chip right-click, Session Settings rate, File > Open scope, take claim, patch-save truth, lead-in origin, punch-recovery message.
- [ ] Owner: before the 2026-11-23 show, record a throwaway take on the show rig with `a3ffc1b` (all channels armed, backup on if used), STOP, play back; then `tools/verify_take.sh` on it.
- [ ] Owner: set the desk macro STOP key to send 1 on press (a STOP sent as the address alone is now refused).
- [ ] Owner: run *2026-11-22 Convert to Stereo and audit fixes* in [FIELD-TEST.md](FIELD-TEST.md).
- [ ] Keep the Trash until after the show: it holds `d1a9f86` (and the `e6a359f` build) as an instant fallback (INSTALL.md).
- [ ] ASan/UBSan and TSan runs on `a3ffc1b` (not run for this pass).
- [ ] The Mac mini still has `281c6c0`; the capture helper changed, so it needs the whole app.
- [ ] The EDIT zoom/FOLLOW and transport buttons still act on a right-click (they open no menu, so it was left; low risk).

## Convert to Stereo, 2026-11-22

The owner asked: "if I create a mono track for recording I need an option to convert this track to stereo without creating a new one, on the right-click menu", then "it should automatically reorder the input of the continuous channels, and output".

- [x] Right-click Convert to Stereo on a mono MIXER strip and a mono EDIT row name (`e6a359f`): the strip keeps its name, settings and cues; a right half `<name> R` is inserted after it; Link to next channel stays for joining two strips.
- [x] The strips on the following inputs and outputs (and saved soundcheck outputs) move one on, up to the first gap, wherever they sit in the strip order; cues follow (`a3ffc1b`).
- [x] A strip with audio stays mono and says why (RECORD would refuse a mono take under a stereo strip).
- [ ] Owner: try it on the show rig (FIELD-TEST.md).

## Design pass, 2026-11-17

This came from a design critique of the real window (rendered headless). The owner said "fix everything from the audit, and remove this amber", then asked for EDIT's zoom buttons on the right. It is on `main` and installed on the development Mac as `d1a9f86`, and the owner judged it on screen: "everything is good now".

- [x] Remove the moving amber light on MIXER strips during a take (the `ChannelStrip` spine glow).
- [x] A dead channel marks its own strip in MIXER, EDIT and the meterbridge. The banner shows one alarm per line, and a click shows the strip.
- [x] BACKUP state dot. Meter colours at -12 / -6 / -2 dBFS. One labelled scale per strip. "-∞ dB". The plate as labels over values, with EDIT LOCKED in EDIT during a take.
- [x] Dialog fixes: no extra title bars, wrapped shortcut rows, PATCH header names, Session Info file type.
- [x] Move EDIT's FOLLOW / H- / H+ / V- / V+ to the right of the transport row, beside MIXER / EDIT / PATCH.
- [ ] Owner: run *2026-11-17 design pass* in [FIELD-TEST.md](FIELD-TEST.md) on the real rig.
- [ ] Family tokens: Recording draws meter heat by dBFS (`brand::meterHeatAtDb`). The family `tokens.json` heat fractions should become 0.8 / 0.9 / 0.9667 so the generated `ForgeTokens.h` agrees.
- [ ] The Mac mini still has `281c6c0`.

## Bug audit, 2026-11-24

A sixth whole-codebase review at `b3810ac` made 41 findings (0 critical, 4 high, 17 medium, 20 low). All are fixed on eight branches merged on `main`, each tested red first (see the top ADR of [decisions.md](decisions.md) and testing.md).

- [ ] Owner: review the top ADR's decisions, above all the judgement call that a skipped cycle in a stopped-transport punch is filled and the punch kept, and that a cue recalled during a save holds its inputs.
- [x] Installed `4e0afa7` on the development Mac on 2026-11-24; older versions are in the Trash (INSTALL.md).
- [ ] Owner: run *2026-11-24 fix round* in [FIELD-TEST.md](FIELD-TEST.md) and the rehearsal take in SHOW-READINESS.md *Before the next show* on the show rig.
- [ ] The Mac mini still has `281c6c0`, which has the 72-second SMART fork bug: do not record on it until it gets `4e0afa7` or later.
- [ ] Left as found (out of scope): a twin follower's own failed STOP that finished before the leader's STOP still reads "stopped" on the leader; a cue recalled during a save loses its playhead move; in helper mode a cue recalled during the helper's STOP wait takes the during-take path (fixed 2026-12-05, MIX-01); a StereoMix try-lock miss near STOP drops that block from the mix; Cmd+X on a range clears the range current at its answer; `askChildrenToExit` signals every helper child after a failed launch.

## Second real show, 2026-11-23

- [x] `a3ffc1b` recorded 86 strips for 1 h 35 min through an RME HDSPe AoX, with no missed samples, no stall and no crash. Hashes finished on 2026-11-24, and `tools/verify_take.sh` passed every file (see *Second real show* in [SHOW-READINESS.md](SHOW-READINESS.md)).
- [x] The backup lost 16 s to three 7–9 s write pauses on its USB SSD. Every copy's ring now holds 20 s (2026-11-24, top ADR of [decisions.md](decisions.md)), tested red-first: *A backup drive that stops answering for 8 s loses nothing*.
- [x] 27 inputs at the noise floor all show were spare backup playback channels (owner, 2026-11-24).
- [x] Installed the 20 s rings (`e4e8d61`) on the development Mac on 2026-11-24. Every older version is in the Trash (INSTALL.md).
- [ ] Owner: turn Spotlight off on the take drives, and pick a backup drive that keeps up.
- [x] Digital drops on every channel about every 72 s (owner heard them in the stereo mix track): CoreAudio skipped 101 cycles, caused by the mid-take SMART poll's fork() of `diskutil`. Reproduced on the development Mac, fixed (no fork, SMART idle only, skipped cycles counted and filled, verify_take reads macOS's log, gate rule), tested red-first: *A cycle CoreAudio skips mid-take is counted as missed and written as silence*. Installed `11c3145` on the development Mac; the reproduction on it logged 0 overloads in 6 min 39 s (was 5).
- [ ] Owner: a 10-minute full-channel take with the backup on, then `verify_take.sh`, on the build that goes to the next show (no overload, `inputCyclesSkipped` 0).
- [ ] Owner: decide whether to crossfade the 118 drop moments in the 2026-11-23 multitrack (positions in the session scratchpad analysis, not in this public repo).

## First real show, 2026-11-14

- [x] `08fccd7` recorded 66 strips for 1 h 44 min through Dante Virtual Soundcard, with no missed samples, no stall and no crash (see *Decision as of 2026-11-17* in [SHOW-READINESS.md](SHOW-READINESS.md)).
- [x] Owner asked for take files named after the strips: done in `801536c` (*Take file names, 2026-11-16*).
- [x] The take's integrity hashes finished on 2026-11-17: `d1a9f86` opened the session and completed them in 60 minutes, and `tools/verify_take.sh` then passed every check (65 files, each re-hashed against the report).
- [x] The 20 s Dante drop at 33 min was the owner changing the network to bring in the stereo mix feed, silent until then (confirmed 2026-11-17). It was not a fault in the app, the cable or the adapter.

## Bug audit, 2026-11-16

A whole-codebase review at `801536c` made 72 findings (1 critical, 4 high, 18 medium, 49 low). All are fixed on seven branches merged on `main` (see testing.md and the top ADR of decisions.md).

- [ ] Owner: run *2026-11-16 fix round* in [FIELD-TEST.md](FIELD-TEST.md) on the real rig (the Mackie-during-a-punch, scene-in-PUNCH-mode, drive-gone strip move and DVS-restart steps above all).
- [ ] Owner: review the top ADR of [decisions.md](decisions.md), above all: strip moves wait up to ~2 h for the last take's hashes; a strip with two take files is silent and refused; the device restart waits 500 ms before input-only capture; remote/twin RECORD may pause the UI up to 1.5 s during an autosave; Duplicate overwrites; Detect Songs replaces its markers.
- [ ] Owner: install the same build on both Macs before a session moves between them (older builds don't see named take files).
- [ ] On the development Mac since `d1a9f86` (2026-11-17); not on the Mac mini.

Left on purpose or partly:
- [ ] The capture helper sends no status during a long STOP (a status built outside `commandLock` could report "recording" after STOP's reply). The window no longer freezes; RECORD meanwhile says the helper "has not said which audio device it holds".
- [ ] A handshake within about a second of the /tmp cleaner deleting the helper's key at midnight still fails once, before the helper writes it back. Helpers from before this build still lose their key after three days (they are replaced when idle).
- [ ] A helper of another build kept because a take was rolling is replaced only at the next attach, not when that take ends. Quitting an idle helper interrupts a post-STOP hash pass (it resumes on the next open).
- [ ] Per-strip pattern globs (`findTakeParts`, `nextContinuationPart`, `orphanedContinuation`, `takeIsMultiPart`, the stem and stereo-pair bounces) still run once per strip; they stat only matching files. `qcTimeline` calls `getTrackAudioFile` per strip.
- [ ] A tablet `/zynforge/stop` during a punch sends StopPlay (refused, a toast flashes) before StopRecord (ends the punch). An existing test pins that order.
- [ ] Backup and mirror file names in session.report.json keep their old names after a strip move until that copy catches up at its next take.
- [ ] OSC `/zynforge/marker` still refuses silently when a marker can't be placed (scene and desk macro now say why).
- [ ] EDIT-02's dim drawing and EDIT-03's scrolling are tested headless only; look at them in the running app.

## Take file names, 2026-11-16

Takes are named for their strips (`01 KiCK.wav`); see the ADR at the top of [decisions.md](decisions.md).

- [ ] Owner: run *Take file names (2026-11-16)* in [FIELD-TEST.md](FIELD-TEST.md): names in Finder and in a DAW import, a continue and a punch after a rename, a strip move, an old session.
- [ ] On the development Mac since `d1a9f86` (2026-11-17); not on the Mac mini.

## Bug audit, 2026-11-11

A second whole-codebase review made 82 findings (1 critical, 4 high, 28 medium, 49 low). All are fixed on six branches (engine, capture, remote, session, EDIT, main window) merged on `main`, two of them in part (below). What changed is at the top of *Unreleased* in [CHANGELOG.md](CHANGELOG.md), the choices made for the owner are in the top ADR of [decisions.md](decisions.md), and the results are in [testing.md](testing.md). The audit list itself stays outside the repository. Installed builds are in [INSTALL.md](INSTALL.md). None of it has run on real hardware.

- [x] Installed `08fccd7` on the development Mac (rollback `0e1bd8a`, see [INSTALL.md](INSTALL.md)). The mini still has `281c6c0`.
- [ ] Owner: run *2026-11-11 fix round* in [FIELD-TEST.md](FIELD-TEST.md) on the real rig. A device-pair take with the monitor output unplugged, a Dante or interface reconfigure mid-take, an OSC tablet STOP button sending a value, 29.97 drop-frame chase, Mackie touch faders, a real Yamaha CL/QL and a recording drive pulled mid-take are the ones no test can stand in for.
- [ ] Owner: change any tablet layout that sends `/zynforge/stop` with no value. Such a STOP is refused now; the button must send 1 on press and 0 on release, before the token.
- [ ] Owner: review the choices in the top ADR of [decisions.md](decisions.md), above all: the take runs input-only after a monitor output is lost, with a 5 s grace for the input; a valueless OSC STOP is refused; a remote or surface stop of playback is refused during a selection punch, so a Mackie-only rig ends the punch on the Mac; `/zynforge/scene 0` is a release; the Mackie fader floor is -60 dB; a backup snapshot is refused rather than restored in the app; a Batch Rename closed by a take applies nothing.

Fixed in part:

- [ ] EDIT: RECORD while a session's saved peaks still load keeps the lanes already loaded, drawn from memory, but lanes not loaded yet stay blank until STOP. Nothing reads the take's drive; drawing them during the take would.
- [ ] Prompts: native file panels (Save As, Move, Handoff, Import, the Welcome's folder pickers) can't be closed for a take: destroying one drops its callback. Save As, Move and Handoff no longer hold RECORD while open (`reserveForPickerAnswer`), so only Import and the Welcome's pickers still stand in front of STOP. The invariants gate leaves `FileChooser::launchAsync` out on purpose.

Found during the fixes, not fixed:

- [ ] 24-bit import goes through float, so samples above half scale come out 1 LSB low. `TrackExporter` already copies integers at the same rate; import could do the same.
- [ ] "Delete a template…" (a `PopupMenu`) is not marked `closesForTake`.
- [ ] Control Surfaces ▸ "Request ALL channel names" starts or switches the OSC listener and never puts it back. Same shape as the New Session from Console fix, but started by hand.
- [ ] Console connect requests names for channels 1 to max(8, track count) by number, so a strip patched to a higher desk channel gets no request.
- [ ] A helper that authenticates but is wedged still makes `connectCaptureDaemon` switch daemon mode off. Only a truly stuck helper (the relaunch during a long STOP) was fixed.
- [ ] JUCE 8.0.17's `AudioDeviceManager` drops `audioDeviceError` (`CallbackMaxSizeEnforcer`), so `deviceErrorSeen` and the watchdog's 300 ms after-error path never fire in the app; the helper is likely the same. *EngineFixTests*' error test passes only by calling `audioDeviceError` directly. In the window, ride-through's silent-stop check (no block for 500 ms) now covers the HAL-error case.
- [ ] The live EDIT waveform shows no ride-through gap until STOP. Cosmetic: the files and the report have it.
- [ ] DEVICE's output combo shows the first device when no output is open.
- [ ] An abandoned copy is always described as "stopped responding", even when it reached the 60 s drain limit while still progressing.
- [ ] The helper does report DISK STRUGGLING: `buildStatus` passes `estimateBytesPerSecondForArmedTracks()` at most once a second while recording (since `fe5280d`; the old note here was out of date). At 1 Hz it takes about 3 s of low keep-up to show (the recorder's comment assumes 2 Hz), and no test drives a struggling disk through the helper.
- [ ] The key handler ignores modifiers on some bindings: Cmd+M (marker), Cmd+A (solo with nothing focused), Ctrl+Cmd+Z (undo), Cmd+numpad minus (nudge), Option+Shift+R (arm) and Option+digits (cues). The shortcut sheet lists what they do today.
- [ ] Space during a rolling punch-out's finalization still says "Wait…". STOP there now keeps playback stopped.
- [ ] A suite earlier in the run leaves a "Welcome" dialog open. The UI fix tests now close it and log it; find which suite.
- [ ] `MainComponentMenu.cpp`: Memory Locations (53) refuses only when it opens. Harmless now that the list itself refuses Rename and Delete during a take.
- [ ] Test flake under load: *session.report.json includes SHA-256 per part file*. At a load around 80 the background hash thread can be starved past the test's 30 s.
- [ ] `MainComponent::askClosesForTake` could move to `FloatingLaunch.h` beside `closesForTake`, so dialogs outside `MainComponent` can use it.
- [ ] The new tests use the deprecated `createWriterFor` overloads too (see *JUCE 8.0.17-security* below).
- [ ] Build: since Xcode 27.2 (installed 2026-11-06) every `cmake -G Xcode` configure hangs in xcodebuild / SWBBuildService, because `clang-stat-cache` sticks in `stat()`. Workaround: `XCODE_XCCONFIG_FILE` naming a file that holds `SDK_STAT_CACHE_ENABLE = NO`, for configure and build; or Unix Makefiles (see [testing.md](testing.md)). Suggested: check in a one-line xcconfig under `tools/` and point the build instructions at it. CI runners are unaffected.

## Bug audit, 2026-11-04

A whole-codebase review made 75 findings, and all 75 are fixed on `main`. One of them, Add Tracks while a STOP finalizes, was already refused by the code; it keeps a small defensive change. The development Mac has it as `0e1bd8a` (installed 2026-11-04 evening); the mini still has `281c6c0`, and none of it has run on real hardware. What changed is at the top of *Unreleased* in [CHANGELOG.md](CHANGELOG.md), the choices made for the owner are in the 2026-11-04 ADR of [decisions.md](decisions.md) (*The conservative side…*), and the results are in [testing.md](testing.md).

- [x] Installed `0e1bd8a` on the development Mac (rollback `eca170e`, see [INSTALL.md](INSTALL.md)).
- [ ] Owner: run *2026-11-04 fix round* in [FIELD-TEST.md](FIELD-TEST.md) on the real rig. A helper take with a separate monitor output unplugged, an OSC tablet STOP button, 29.97 non-drop and 23.976 chase, and quitting or logging out while a take closes are the ones no test can stand in for.
- [ ] Owner: review the conservative choices in the 2026-11-04 ADR of [decisions.md](decisions.md) (*The conservative side…*), above all `/zynforge/record 0` no longer stopping, the fader value box on a double-click, and RECORD refused with the sessions drive gone.
- [x] Flaky test: *Twin recorder host / A daemon take found rolling offers a re-link, and a confirmed STOP reaches the follower* (and *A daemon STOP whose "stopped" status arrives before its reply still reaches the follower as a STOP*) could end with "This take ended without STOP". Closed 2026-11-11: it was a test-fixture leak, not a helper-mode defect. The test before it left `leaderTakeActive` set, and `TwinLink::start()` kept the last link's `lastEvent`. `start()` now clears the event and comparison, and the fixtures tick the link after `stop()` and before `start()`. Proven 20 of 20 runs under seven busy CPU loops. The two helper fixes from 2026-11-04 (a status built before STOP is dropped; the window adopts a rolling take only from a status received after the take it ended) stay.
- [ ] A copy read that hangs for good keeps its resume hash thread (and `runningScans`) alive, so Save As, Move, handoff and relocation wait in `waitForReportHashes` until cancelled. The primary's hashes are now published before that point. Decide what those jobs should wait for.
- [ ] Save As, Move and Handoff say they wait for hashes, but not how far along they are. "N of M files" needs a new `MultitrackRecorder` call.
- [ ] A marker dropped while Save As or Move copies goes to the source's `markers.json` (the markers save on their own) and may miss the copy.
- [ ] A Save As, Move or handoff copy brings a `WaveCache.wfm` keyed by the old absolute paths, so the copy rescans every waveform.
- [ ] A mount that has stopped answering can still hold the quit-time waveform cache save inside a write: no thread is ever killed.
- [ ] A deep-zoom repaint during a take still reads the file it draws (JUCE `getLevels` on the message thread). Since this round those reads go through the page cache.
- [ ] The Welcome screen's Create does not take `questionScope`, as New Session now does.
- [ ] Import with no session open still falls back to the internal disk when the chosen sessions drive is missing. RECORD now refuses there.
- [ ] Detect Songs: legacy two-file stereo pairs still listen to the L file only.
- [ ] A helper take start does not reset the window's header loudness (the start is in `startDaemonTake`, and `beginExternalTake` also runs on a reattach mid-take).
- [ ] A crashed helper continue keeps the old rule and comes back at its file position: the helper's recorder has no landing to write.
- [ ] Transport Sync shows "24 fps" and "30 fps" for 23.976 and 29.97 non-drop, and the timeline CSV labels samples at the nominal rate (`tx::frameRateFor`). Cosmetic and export only; chase and BWF use the real rate.
- [ ] The same-drive warning compares filesystems, so a backup on another APFS volume of the session's physical disk passes as separate.
- [x] The merged TSan run covers *Mixer and main window fixes*, where the LTC-source race it fixed shows only under ThreadSanitizer: its 1699 groups are `main`'s 1591 plus all four branches' new groups (19 + 36 + 21 + 32), 0 failures, no reports.
- [ ] Not verified: a clean configure with a real full JUCE clone from GitHub (no network was used). A full clone costs more than a shallow one, once per clean configure or CI cache miss. Revisions before this one, pinned with a shallow clone, need `-DFETCHCONTENT_SOURCE_DIR_JUCE` (or a one-line edit) to rebuild.
- [ ] CI: the new Release-job steps (Rosetta suite, tool tests, smoke launch, signing checks) have never run, because CI is blocked by billing. The smoke launch is unverified on a hosted runner, where microphone permission may behave differently; it may need a device-free flag. The runner's Xcode is not pinned.

## Three-hour take — 2026-11-04

`577592c` on the development Mac: 54 tracks, 3 h 01 min 35 s (522,966,016 samples in every file), 48 kHz 24-bit WAV through Dante Virtual Soundcard, to the same external exFAT SSD. STOP was pressed unattended at 02:51:43. The report shows 0 missed samples and 0 ms of device stall, and all 54 files are closed at the same length.

- [x] After STOP the rows on screen kept the whole take drawn (rows 1–5, one minute after STOP).
- [x] The owner found the zoomed-out waveform doubled: a bright level shape over a dim peak shape. It now draws one shape (*Fixed — after the three-hour take* in [CHANGELOG.md](CHANGELOG.md)).
- [x] Installed `eca170e` on the development Mac; it reopened this session with one shape per lane.
- [x] The read storm again: the drive read about 2.6 GB/s after STOP. The report's hashes finished 2 h 30 min after STOP and the waveform cache was saved 3 h 10 min after STOP, with the app left open. Found and fixed: the kernel's read-ahead for the 55 files scanned side by side outgrew memory and was dropped unread, and the scan threads slept at background priority. On the 4 h 10 min take every waveform now draws in 3 min 9 s after the session opens (ADR at the top of [decisions.md](decisions.md)).
- [ ] Owner: 55-track playback from that drive. Read at real-time speed through the cache, as playback reads, it cost the drive 195× (63 GB in one minute, 7 of 88 rounds late). With read-ahead off: 1.08×, none late. Playback is unchanged; changing it needs a listening test, and a slower drive would likely drop out.
- [ ] The report's hash pass runs at about 15 MiB/s on any drive: its 50 ms pause per 4 MiB lasts about 250 ms at background priority. 114 GB takes about 2 h.
- [ ] FLAC parts still scan through the cached playback reader.
- [ ] Rows scrolled off screen were not watched during the rescan; they showed the whole take once it finished.
- [ ] Run `tools/verify_take.sh` on this session (its hashes are written).

## First long take — 2026-11-03

`5c7a3e4` on the development Mac: 55 tracks, 4 h 10 min, 48 kHz 24-bit WAV through Dante Virtual Soundcard, to an external exFAT SSD. The report shows 0 missed samples and 0 ms of device stall, and every file holds 720,204,800 samples. No backup drive was used.

- [x] EDIT showed only the start of the take on the rows on screen after STOP: their live waveform was dropped before the rescan began. Fixed: only a scan issued after the hold releases it, and every holding row gets one.
- [x] The post-STOP rescan, the hashes and quit crawl on that drive. Fixed 2026-11-04 for the rescan (see *Three-hour take* above); the hashes stay paced. Scans now read through 512 KiB buffers (`Source/Audio/ScanInput.h`): on reopening the take that doubled the audio moved per second (18 MB/s against 9) but the drive still read about 3 GB/s for the app. With the app closed, a plain reader wastes 11–15× on those files with 512 KiB–4 MiB reads, from one thread or four, and about 2× with 1.5 KB reads. Likely exFAT through FSKit on macOS 26 with 55 interleaved files; not proven. Next: the same take and rescan on an APFS drive, then, for exFAT, whether capture can keep each track's file in large contiguous runs.
- [x] Installed `577592c` on the development Mac.
- [ ] On `577592c`, reopen the session and leave it until the rescan and hashes finish; time both, and the quit.
- [ ] Run `tools/verify_take.sh` on the session once its hashes are written. Quitting cancelled the first pass before any hash was saved; opening the session resumes it.
- [x] Why the app's reads were wasted far more than a test reader's on the same files: the app read 55 files side by side, and the kernel's read-ahead for that many outgrew memory. A reader doing the same cost 66×.
- [ ] Setting a thumbnail source now reads 512 KiB on the message thread instead of the header alone. Time a 55-track session's open and STOP settle on a spinning drive. Since 2026-11-04 that read goes through the page cache.
- [x] A new session's `WaveCache.wfm` is written with the previous session's peaks: this one holds 57 entries (21.8 MB), none for its own files. Fixed on `main` 2026-11-04 (*Bug audit* above): every session change now empties the in-memory peak caches before the new session's file loads, and quit no longer saves while they load.
- [ ] Owner: the take has 55 tracks where about 58 were expected. Check which strips were not armed.

## JUCE 8.0.17-security — 2026-11-03

`main` moved from JUCE 8.0.4 to 8.0.17-security, pinned by commit (ADR at the top of [decisions.md](decisions.md), results in [testing.md](testing.md)). The development Mac has it, now as `0e1bd8a`; the mini does not.

- [x] Pin 8.0.17-security; measure text with `GlyphArrangement::getStringWidth`; update the test audio format and the JSON depth-guard test for the new framework.
- [x] Release and ASan/UBSan 1586 / 0; the LOCK menu test fixed after a TSan run; CI green.
- [x] Full TSan run repeated at `5c7a3e4`: 1586 / 0. The built app smoke-launched and quit cleanly.
- [x] Installed `5c7a3e4` on the development Mac once the app had quit.
- [ ] Owner: run *JUCE 8.0.17-security* in [FIELD-TEST.md](FIELD-TEST.md) on the development Mac. macOS may ask for the microphone once.
- [ ] Owner: try the app on macOS 27 on a spare Apple-silicon Mac before any show Mac moves to it.
- [ ] Move the writers from the deprecated `createWriterFor` overloads to `AudioFormatWriterOptions`. They work and only warn; it touches the capture path, so it gets its own careful pass.
- [ ] libpng inside JUCE is still 1.6.37. It moves only with a JUCE release.
- [ ] JUCE 9: not taken. Check its licence terms before considering it.

## Found while reconciling the docs — 2026-11-03

Read in the source, not run or fixed.

- [ ] `SessionRecoveryDialog` first sorts by Size (`sortIndicesBy (3, false)`) while its header shows Modified (`setSortColumnId (4, false)`). The header's sort callback puts the rows right a moment later, so it only shows as a flicker, if at all.
- [x] `EditTimeRuler`'s double-click mapped with the player's rate and a 48 kHz fallback while it painted with `timelineRate()`. Closed 2026-11-11: `markerIndexAt` hit-tests at `timelineRate()`, skips markers not drawn, and takes the nearest flag first.
- [ ] `EditTimeRuler::pixelToSample` is unused and `setHeaderWidth` has no caller.

## Fix round after `d4a9a57` — 2026-11-03

A whole-codebase review, fixed on seven branches and merged to `main`. See the top of *Unreleased* in [CHANGELOG.md](CHANGELOG.md), the 2026-11-02 entries at the top of [decisions.md](decisions.md), and [testing.md](testing.md) for results. It is in the development Mac's `0e1bd8a`, not on the mini, and none of it has run on real hardware.

- [x] Device: the chosen device is saved, reopens at launch, shows under the clock, and RECORD asks before rolling on another. A device that stops calling back raises an alarm.
- [x] Punch and reads: a punch runs only where the timeline is the take file. A failed read fails the job, on every consumer.
- [x] Capture: copies follow strip moves from a log, pre-roll has room in the ring, a WAV tail survives a crash, the daemon's device is checked, and a helper's live session is told by a kernel lock.
- [x] Sessions: leaving a session whose drive is gone asks, a folder must look like a session, backups are found after a rename, and a handoff says when its project files failed.
- [x] Editing and export: exact same-rate exports, CLIPPED on any render over full scale, Consolidate in 32-bit float and cancellable, continues at the end of the arrangement, and Crop shortens the session.
- [x] EDIT: condemned rows rebuild, → Master moves the output alone, the mouse takes the clip you can see, jobs freeze the arrangement, and row size and lane are saved by strip.
- [x] Main window: the banner holds every alarm and takes turns, nothing modal opens over a take, the test tone is the engine's, and a stereo pair at the last channel follows one rule in all three views.
- [x] Console and remotes: only the desk ends SOUNDCHECK, cues hold the show patch, desk health comes from its probe, no remote can start a punch or land in one, and chase obeys LOCK.
- [ ] Owner: install a build from `main` on purpose, then run *2026-11-03 fix round* in [FIELD-TEST.md](FIELD-TEST.md) on the real rig.
- [ ] Decide: should a locked rig keep chasing house timecode? Today LOCK stops chase from starting, locating and stopping. It is one line in `serviceTimecodeChase` (ADR *Chase obeys LOCK*).
- [ ] Owner: measure how long a copy's first take after a strip move holds its ring on the slowest real drive. Its renames happen then, with the ring holding audio, so a very slow drive could cost that copy audio.
- [ ] Owner: on a real X32 / M32, prove the routing range and that a read straight after a write answers with the new patch. Either could need a code change: a value past 19 in a block, or a short wait before the read.
- [ ] Owner: on the SD5, note whether its probe is answered. A desk that never answers is a dialect finding, not a failure.

## Design critique fixes — 2026-11-02

Every finding of the critique of the design pass is fixed on `main`. See *Changed — after the design critique* in [CHANGELOG.md](CHANGELOG.md).

- [ ] Owner: run D.6 to D.10 in [FIELD-TEST.md](FIELD-TEST.md). A banner at the top of the window is the one to judge first: the old one sat directly above the strips and was larger.
- [x] Long alarm lists: the banner now takes turns, so the end of a long list is never cut off. See the round above.

## Cut to recorder and virtual soundcheck — 2026-11-02

The owner cut the app to a recorder and virtual soundcheck after a feature census. What went, what stayed and why are in the top ADR of [decisions.md](decisions.md) and under *Removed* in [CHANGELOG.md](CHANGELOG.md). This is merged to `main` and installed on the development Mac (see [INSTALL.md](INSTALL.md)). The Mac mini still has `281c6c0`, and the cut has not run on real hardware.

- [x] Removed: AAF, Noise Report, spectral auto-name, cloud upload, Session Mirror, NDI, the companion server, MP3 export, the Session Info text fields, the MIDI surface Device Type, dead buttons and dialog controls, the phase meter and TimelineStrip.
- [x] Removed: comping and take actions, Strip Silence, Normalize, Tab-to-transient and the Scrub tool. The playlist model stays, so sessions with several takes load, play and save.
- [x] Removed: VCAs, buses and aux sends, mix automation, the tempo map, time signature, cue tempo curves, Cue Fade, the click and MIDI clock.
- [x] Backup & Mirror Drives is one dialog with a backup format box, and Export Audio is one dialog for the four old export items.
- [x] EDIT row routing sets both sides as MIXER and PATCH do, and Ctrl+Cmd+C runs Crop.
- [x] A session from an earlier build keeps its original documents in `Session File Backups/Before Feature Removal/`.
- [x] Session copies skip writers' staging files, and a waveform cache that can't be read no longer fails a copy.
- [ ] Owner: install a build from `main` on purpose, then run *2026-11-02 cut* in [FIELD-TEST.md](FIELD-TEST.md) on the real rig, beside the fix-pass and market-moves acceptance below.

## Fix pass — 2026-11-01

Everything below landed on `main` on 2026-11-01. It is in the development Mac's `0e1bd8a`, not on the mini, and none of it has been tried on real hardware. See [CHANGELOG.md](CHANGELOG.md) for what changed and [testing.md](testing.md) for the results.

- [x] Punch safety: only a range selected in this run punches, and once; Loop makes no region; a parked playhead appends; a stopped cursor asks first; PUNCH mode has no arm state; a remote RECORD never punches; the header pill.
- [x] Main window: alarm banner, LOCK on custom mouse code and on quitting, report scans on their own runner, tracked Patch and Meterbridge windows, pre-roll control, OSC token in its panel, dead dialog controls removed.
- [x] Capture: one thread and ring per copy; STOP leaves a stalled copy behind; AIFF and FLAC crash repair; clips follow media after a crash; spliced results across several files; a full or read-only copy is left out and named.
- [x] Capture daemon: a lost daemon is a state with three answers; daemon STOP off the message thread; Reconnect Capture Daemon; reattach restores the session.
- [x] Sessions: mixer ownership on every save path; damaged files moved aside; Save As, Move and Handoff from a session that cannot be saved; Remove Last Capture to the Trash; cloud upload through a shell; the copy buffer on the heap.
- [x] Editing and export: undo keeps recordings; Crop and Ripple move the whole timeline; offline renders ignore master MUTE; checked final writes; windowed-sinc conversion with a phase table.
- [x] EDIT view: clip commands resolve targets in one place; the selection follows the clip; rows draw the file a clip plays; the waveform cache off the message thread; the arrangement frozen under a take.
- [x] Network and console: one JSON guard; a bounded OSC backlog; a remote marker budget; the show patch on disk before the desk moves; console state per session; numeric console addresses; `/stream.wav` through a stall; MCU bank refresh; the report file lock.
- [x] Engine and sync: stereo sends carry both channels; Trim-Follow follows a move; solo stays out of the stream bus; a mix bus stays off patched outputs; `PlaybackReader` and held jumps; whole-run MTC; session start timecode; MIDI clock follows a jump.
- [x] Threads: every `stopThread` takes `-1`, each `TimeSliceThread` is stopped before its destructor, `SerialWorker` replaces the `ThreadPool`, and a gate holds it.
- [ ] Owner: install a build from `main` on purpose, then run *2026-11-01 fix-pass acceptance* in [FIELD-TEST.md](FIELD-TEST.md) on the real rig.
- [ ] Owner: check Yamaha SCP scene notifications on a CL/QL/RIVAGE. Whether a desk pushes them unasked is UNVERIFIED.
- [ ] Decide: removing every strip from a saved session is refused, to keep the zero-strip rule without exceptions (see the ADR). Owner review welcome.
- [ ] Time a real multitrack conversion export on the show Mac. The roughly 18 minutes for a 3-hour 56-channel file set was measured under load.
- [x] Help text (`MainComponentHelp.cpp`) covers the *Replace audio?* question at a stopped cursor (`23d066e`).

## Market moves — 2026-11-01

The market review produced 13 items. Twelve are built or waiting on the owner; Windows was cancelled by the owner.

- [x] Scene follow in virtual soundcheck; desk macros; stereo pairs from the desk (X32 / M32 only); desk log and test kit.
- [x] Timestamped BWF on every WAV part and copy; channel names in raw files; clock source in pre-flight and the report; dead-channel alarm.
- [x] Export Reaper Project, Export DAWproject, Export Songs.
- [x] Twin Recorder link between two Macs.
- [x] `LICENSE`, `THIRD-PARTY-NOTICES.md`, `tools/notarize.sh`, Local Network usage string.
- [x] Cancelled by the owner: Windows port (ADR *macOS only*).
- [ ] Owner: run the *DiGiCo desk test kit* in FIELD-TEST.md at an SD5 and send back the log and the software version. Until then every DiGiCo address stays UNVERIFIED, including whether a Macro OSC device sends what the listener accepts.
- [ ] Owner: X32 / M32 check of `/config/chlink/N-M` and Scene Follow against a real desk.
- [ ] Decide: scene markers through LOCK on the OSC listener path (see the ADR).
- [ ] **Twin Recorder field test** (M): FIELD-TEST.md steps on the MacBook Pro and Mac mini, including a pulled cable mid-take on a disposable session. Tested over loopback only so far.
- [ ] **Twin status: dead-channel count.** `EngineStatus::channelAlarms` now exists; the twin status does not carry it yet. Add a count to `MacStatus`, `statusBody` and the panel.
- [ ] Owner: run *Capture metadata and dead-channel alarm* in FIELD-TEST.md on the real interface, including a real stream loss.
- [ ] Owner: open a real show's `.RPP` and a `.dawproject` in real DAWs.
- [ ] Owner: Apple Developer ID, then a real `tools/notarize.sh` run.
- [ ] Decide: JUCE licence tier before selling ([docs/SELLING-CHECKLIST.md](docs/SELLING-CHECKLIST.md)).
- [ ] Decide: `F_FULLFSYNC` for capture files. macOS `fsync` does not force the drive's cache.
- [ ] Twin: STOP during link loss, and Stop & Quit, leave the follower rolling by design. It is stopped by hand.

## October bug hunt — 2026-10-29

Seven read-only reviewers covered capture, the real-time engine, editing/renders, session I/O, the EDIT view, the main window and network (about 100 findings). All are fixed or closed, each with a test that fails on the old code (see [CHANGELOG.md](CHANGELOG.md) and [testing.md](testing.md)). 689 groups pass in Release, ASan/UBSan, TSan and CI.

- [x] Critical: Loop or playhead jumps during a punch overwrote audio past the punch-out (punch take now locks the playhead and loop); a refused punch/continue left its arm set (arms exclusive, consumed by every refusal); New Session under a live take re-patched it (refused at the mutation); one nested-bundle OSC packet crashed the listener (`OscPacketReceiver`).
- [x] Capture: rolling punches splice at the captured origin; per-copy splice rollback with an `Unspliced Punch` archive; empty punches are not failures; every refusal names its reason; remote arms race-free; pre-roll written per shard; the capture daemon pumps its run loop.
- [x] **Lead-ins deferred** (user decision): RECORD never writes silence; reserved part slots are filled after STOP; markers make a crash recoverable. ADR in [decisions.md](decisions.md).
- [x] Engine: requested input patch persisted, live wrap only; LTC decoder rewritten (real frames, fps from the frame period); locate CAS; held lanes on a missed try-lock; pans persisted; pair link syncs R; StripGains coalesced; MIDI clock Stop/SPP; -60 dB floor; NDI timecode.
- [x] EDIT view: no hidden automation edits; menus act on stereo halves and each peer's own clip; deep zoom draws only the visible slice; lock holds through finalization; plus 10 medium/low items.
- [x] Editing: range edits split every crossing clip; **split inside a fade is exact** (user decision: clip fade-ramp fields); paste undo; strips above the last Track_NN; analysis main-take filter; CSV import; trims, Strip Silence, handoff CSV, Tab-to-transient.
- [x] Session and main window: undo cleared on New Session; analysis refused during a take; crash recovery after daemon reattach; export stale indices; layout saves during jobs; stereo link/strip delete/patch/VCA/LOCK/DEVICE fixes; Welcome recents.
- [x] Closed as not reproducible: the AppleDouble `._X.zfproj` lookup (macOS hides those files from directory listings; filter kept as defence in depth).
- [x] Installed `281c6c0` on both Macs and packaged the universal DMG (see [INSTALL.md](INSTALL.md)). The development Mac moved to `fffab44` on 2026-11-02, then `d4a9a57`, then `9a40f54`, `5c7a3e4` (JUCE 8.0.17-security) and `577592c` on 2026-11-03, and `eca170e` and `0e1bd8a` on 2026-11-04.
- [ ] Physical checks on the installed build: see the October bug-hunt section in [FIELD-TEST.md](FIELD-TEST.md). Not launched on the mini yet.

## Handover back to Claude Code + structural-debt pass — 2026-10-29

Development moved from OpenAI Codex back to Claude Code. The working copy now lives at `/Volumes/PJ /zynforge/ZynforgeRecording` (exFAT). A read-only scan of `69aab9f` found structural debt that the repeated audit passes kept patching around rather than removing. Each item below lands as its own commit with a green full suite.

- [x] Sync the exFAT working copy: it was 31 commits behind `origin/main` and held an uncommitted early draft of `3e6104c` (verified fully superseded; kept as `git stash` "Codex uncommitted draft…"). `core.fileMode false`; `._*` ignored; stale Desktop-path build trees moved out of the repo.
- [x] Baseline on this Mac: universal Release build, **563 groups / 0 failures**, both gates clean.
- [x] Docs: CLAUDE.md holds rules only (dated status → `docs/history/CLAUDE-status-log-2026-09-10.md`, code-map notes → `architecture.md`); dated audit/field reports → `docs/history/`; all links re-pointed. `install_hooks.sh` wrote `Tools/` (wrong case).
- [x] EDIT strip drag: one `reorderTracks` on release with a drop indicator, instead of a full on-disk transaction per row crossed (each stopped the player and detached the audio callback on the message thread; the stereo second swap ignored failure). Shared `TrackOrder.h`; EDIT rows now rebuild on a changed stereo layout, not just counts; MIXER moves now rescan EDIT peaks. `Strip reorder` suite (6 groups) goes red against the old count check.
- [x] One `canMutateTimeline()` policy for the copy-pasted recording guards; one owned background-job runner (`SessionJobRunner`) for the pasted export/bounce launchers. Found and fixed on the way: a cancelled track export never released the session-I/O reservation (session wedged until restart), and both bounce workers held the structure lock for the whole render while the UI timer waited on it (app frozen for the bounce). Two new gate rules, *Session jobs* suite.
- [x] Audio callback: each strip's lane-driven inputs are resolved once per block under one automation try-lock (`resolvedMix`), and every consumer reads them (was up to six try-locks per strip per block, mixing curve and fader values within a block). Follow-up done the same day: the mix RULES now have one definition, `Source/Audio/MixKernel.h`, called by the callback and the stereo bounce, with a live-vs-bounce parity test and a gate rule against copies. The parity test found the live path reading lanes at the END of each block (one block late against the timeline and the bounce); fixed. The bounce now resolves all strips under one blocking lock per 512-sample step instead of up to five lock takes per strip per step.
- [x] UI ↔ engine lifetime and polling: `TrackState` is now `shared_ptr`-owned and every caching surface holds a keep-alive (the use-after-free class is closed structurally; ASan fails the new test without it); `reorderTracks` bumps the track generation both views poll; mixer undo compares an allocation-free fingerprint (shared field table, `MixerSnapshot.h`) instead of stringifying the mixer every 100 ms. Chose a polled generation over engine notifications (device restarts change tracks off the message thread) and the fingerprint over per-gesture undo commands — see the 2026-10-29 ADR.
- [x] `MainComponent` menu: `menuItemSelected` (525 lines) is now guards + a `MenuCommandTable` dispatch; the Session Settings dialog moved to its own file; dead handlers for ids nothing built (OSC 110–116, LTC/MTC 610–699, per-track export 100–199) and the dead `promptOscPort` removed; the menu test now proves every built item has a handler and no exact id sits in a range (the old hand-kept range list was stale).
- [x] `MainComponent::onRecordClicked` (394 lines) split into named stages with a `RecordStartPlan`; every refusal now runs before the routing auto-fix (a refused press used to rewrite and persist armed channels' input routing).
- [x] `MainComponent::timerCallback` (367 lines) is now a 10-step sequence of named methods, order preserved. Removed a redundant second `captureSupervisor.tick()` per tick (state-based, harmless). Corrected cadence comments that assumed a 24 Hz timer: it has always been 10 Hz, so the free-space estimate refreshes every 4.8 s, disk keep-up every 1.2 s, SMART every 72 s, and auto-arm needs 1.2 s of input -- behaviour deliberately unchanged (field-proven; the comments contradicted each other).
- [x] `MultitrackRecorder::startRecording` (786 lines) and `finishFinalization` (603 lines) are named stages over `TakeStart` / `TakeStop` / `SessionReport` (see architecture.md, *Inside the recorder*). Code moved unchanged; one helper (`opensOwnCaptureFile`) replaced four copies of the same test.
- [x] Companion server, console OSC (log + name capture) and MIDI control surface moved from `AudioEngine` into `RemoteControl`, owned by the engine by value (gate-checked). Not moved: preferences (`appProps`, ~150 uses; needs a persistence-layer design), and MTC/LTC/NDI/click, which the audio callback feeds.
- [ ] Split `MainComponent` (one class over 11 files) into controllers; split `EditTrackRow.h`.
- [x] UI timer: the free-space readout queried the session volume (stat + statfs) on every 10 Hz tick; now at most every 2 s. Left as is: the NDI send inside the audio callback (`NDIBridge.h`) -- whether it can block depends on the NDI SDK, which is not in the repo to verify.
- [x] Build: the recorder's code is one `ZynforgeCore` static library (compiled once) linked by the shipping app and by a new `ZynforgeRecordingTests` app; the recorder carries no test code (CI checks its symbols). CI runs Debug (arm64) and Release (universal) in parallel with a JUCE-keyed cache: ~26 min -> ~13.5 min.
- [ ] Organise test files by feature rather than by audit/month.

## Current follow-up and documentation — 2026-10-05

- [x] Deploy verified `443c769` to both Macs, replace the DMG, and remove 20 superseded app/installer/checksum items across both machines, including five temporary staging copies. Preserve sessions/settings/source.
- [ ] Complete mini startup acceptance: its launched process is waiting in CoreAudio device initialization.

- [x] Repair all 21 follow-up findings with pre-fix failing regressions; preserve the AIFF diagnosis correction and final-flush failure evidence.
- [x] Pass 563 groups in each full Release, TSan and ASan/UBSan/float-cast-overflow run, six auto-stop fixtures, both gates, universal signatures and no-device TERM/INT probes.
- [x] Install the exact `443c769` GUI/helper pair on the development Mac; preserve the previous app, verify complete bundle/binary equality, and leave the new app open after startup observation. See [INSTALL.md](INSTALL.md).
- [x] Observe isolated and installed main-component rendering with no new crash reports. The earlier microphone-consent startup block did not recur in these launches; this does not establish normal quit or interactive latency.
- [x] Reconcile all repository Markdown guides and their local links, distinguish current installation from historical evidence, and document ownership in [docs/README.md](docs/README.md).
- [ ] Measure physical 27-track capture/STOP and command latency with the intended interface/external drive; check all configured copies independently.
- [ ] Verify normal quit, native navigation/undo, long-take FOLLOW/zoom and pending original-take integrity hashes.
- [ ] Complete the exact 56-input rehearsal and unresolved Mac mini host investigation. Both Macs/DMG now use `443c769`; mini startup/device readiness still needs acceptance.


## Earlier full audit and deep STOP repair — 2026-10-05

- [x] Reconcile all eight specialist reports before changing production behavior; preserve the original application/session while working in isolated checkouts.
- [x] Establish the clean universal build and original 440-group baseline; record its capture-deletion failure instead of inheriting historical green counts.
- [x] Reproduce metadata blocking, retention/security/input/concurrency failures with deterministic red fixtures and sanitizer evidence.
- [x] Implement owned immutable metadata persistence and bounded layout coalescing; add truthful pending/completion handling and guarded lifecycle continuations.
- [x] Reproduce the remaining media-finalization block, split local STOP ownership and prepare/install/retire playback readers across explicit thread boundaries.
- [x] Run intermediate stage-one full ASan/UBSan and TSan suites (494 groups each, only the expected new media-blocking failure); run stage-two targeted main/concurrency assertions successfully.
- [x] Execute bounded disposable signal and real-ENOSPC probes; preserve their limited scope in the audit register.
- [x] Complete reviewer red cases and S3 full TSan and ASan/UBSan verification for native menu invalidation, local failed-take outcome parity, cached reader identity and async telemetry: 512 groups each, zero failures, no emitted sanitizer report files.
- [x] Build the repaired universal Release app/helper for arm64 and x86_64; verify bundle signatures and repair-3 design/invariant gates.
- [x] Reproduce preference reset/range-clear I/O amplification and stale persisted-send keys (R26/R27): Release red, four groups/38 failures, reset/range 1,537/61 reloads and 36 surviving fields; implement candidate batching/current-key cleanup after red.
- [x] Verify R26/R27 targeted Release green: four groups/zero failures, shared-cache semantics preserved, reset/range/public-growth reloads 5/5/10.
- [x] Complete all three S4 builds, design/invariant gates, universal GUI/helper architecture checks and strict signatures; record both executable hashes in the audit.
- [x] Complete S4 ASan/UBSan (516/0, no reports) and Apple leak comparison; retain identical nonzero framework cycles in baseline full/repaired Main and both clean S3 sanitizer checkpoints.
- [x] Reproduce R28/R29 with the corrected authoritative frame-boundary Release red (17 groups/6 failures); retain S4 TSan516/1 and initial deadline red16/3 as earlier evidence.
- [x] Freeze S5 source manifest (253 paths), complete three Xcode builds/gates/universal signatures and record source/GUI/helper hashes.
- [x] Verify S5 bounded serializer/completed-frame repairs with unchanged thresholds; full TSan and ASan/UBSan/float-cast-overflow each pass 519 groups/zero failures with no emitted sanitizer reports.
- [x] Freeze S6 source manifest/253 paths, record both executable identities and pass all three builds, gates, universal signatures and independent static review.
- [x] Verify the S6 explicit O_NONBLOCK repair: full Release, TSan and ASan/UBSan/float-cast-overflow each pass 519 groups/zero failures, no sanitizer reports, unchanged deadline threshold. Preserve the earlier S5 Release red.
- [x] Repeat final embedded-helper TERM/INT probes successfully within no-device/empty-capture scope.
- [x] Pass final S6 bounded disk-full export repeat (5/0, real ENOSPC, image detached) and repeat Main leak observation (28/0, same 288 allocations/18,816 bytes/three Apple cycles).
- [x] Resolve the earlier consent-gated startup observation: the later `443c769` isolated and installed launches reached main-component rendering. Preserve the original S6 blocked-smoke evidence; interactive navigation and normal quit remain open above.
- [ ] Complete a disposable 27-track record/STOP on the target interface/external drive and measure command latency; independently verify primary and configured copy outcomes.
- [ ] Resume/verify the preserved production take's pending hashes before calling integrity verification complete. Do not infer completion from the application's exit.
- [x] Install the matching S6 GUI/helper atomically on the development Mac after confirming both processes stopped; verify exact hashes/deep-strict signatures and preserve rollback `Zynforge Recording.app.backup-20261005-031802-before-audit`. Leave the app closed.
- [x] Record subsequent `443c769` startup evidence separately from S6; retain physical long-take and nonzero framework-leak residuals. Mini/distribution image unchanged.

Earlier S6 reports and commands: [October 5 audit register](docs/history/AUDIT-2026-10-05.md). Current follow-up: [repair register](docs/history/REVIEW-REPAIRS-2026-10-05.md).

## STOP responsiveness — 2026-10-04

- [x] Capture the development Mac hang: synchronous metadata backup blocked on external ExFAT while eight hash and four high-priority thumbnail readers run.
- [x] Bound and yield report hashing; cancel stale reads; lower thumbnail scan priority; add digest/cancellation regressions.
- [x] Validate universal build, 440 test groups, audit gates/signatures and affected-session view/save/quit smoke.
- [x] Install `55d62eb` and its matching helper on the development Mac; verify byte equality/signatures and reopen the stopped session. Retain the previous app for rollback.
- [ ] Repeat a fresh recording/STOP with the target interface and external drive; repeat mini device/startup acceptance after its `443c769` update.

## Documentation reconciliation — 2026-10-04

- [x] Review all 39 tracked Markdown files; reconcile current build, two-Mac installation, cleanup, validation and open hardware acceptance.
- [x] Correct component APIs, mark removed PeakTally historical, document October contracts, and replace links to removed installers.

## Installation and cleanup — 2026-10-04

- [x] Install tested `c563b00` app and matching helper on both Macs; verify executable hashes, signatures and successful launch. The user manually closed the mini app.
- [x] Package and verify the current universal DMG locally and on the mini.
- [x] Delete all inventoried old Recording apps, app backups and installers as requested: 31 items locally and 10 on the mini. Preserve recordings and settings. Historical backup/package paths below no longer exist locally.

## October 3 follow-up audit

- [x] Implement fixes and regression coverage for all 14 additional audit findings.
- [x] Validate universal Release app/helper, all 438 test groups, audit gates, signatures and a 30-second isolated startup smoke (2026-10-04).

## Field priorities carried forward — 2026-10-05

- [ ] Validate the October device-loss, desk reconnect, capture-alignment, replica, routing and edit cases on disposable hardware sessions in [FIELD-TEST.md](FIELD-TEST.md).
- [ ] Reopen the five-hour take on `c563b00`, zoom to a few-minute span, and capture visual evidence of detailed waveform rendering.
- [ ] Observe live FOLLOW/H/V zoom at the long-run checkpoints, then independently verify primary and backup media.
- [ ] Complete the planned 56-input exact-rig rehearsal in [SHOW-READINESS.md](SHOW-READINESS.md).
- [ ] Retain the separate Mac mini restart investigation and native AppKit geometry follow-up until evidence closes them.

## Historical delivery and remaining checks — 2026-10-02

Installation and retention statements in this dated section describe the state at that time. At the October 4 checkpoint both Macs had `c563b00` and the inventoried older packages were removed. Both Macs now have `443c769`; the later cleanup removed rollback bundles as recorded in INSTALL.md. Unchecked hardware tasks still apply unless superseded by the current field checklist.

- [x] Diagnose the blocky live waveform reported during a 55-channel, 10:42:37 Mac mini take. Verify all 55 primary RF64 files' frame counts and SHA-256 values against the final report; document the limits of that evidence in [FIELD-TEST-2026-10-01.md](docs/history/FIELD-TEST-2026-10-01.md).
- [x] Keep recent original-resolution peaks during long live takes, add ten-hour/ring-wrap regression coverage, build universal Release and pass 401 headless test groups with zero failures. Source commit `d2c5858`.
- [x] Package and verify the universal `d2c5858` DMG and checksum; install the matching app and helper on the Mac mini with a rollback copy and idle launch check. The development Mac retains `672456d`.
- [x] Inspect the interrupted `TEST 5 HOURS NEW` take read-only: 55 equal-sized WAV files, all headers readable, about 2:42:51 per file; no clean-stop report. Preserve the originals. Three Mac mini kernel panic reports show the same Apple PCIe `lan-1gb` completion timeout.
- [x] Complete a separate 55-channel, five-hour Mac mini take on installed `d2c5858`: `TEST NEWWWWWW` stopped normally at 5:00:11 on 2026-10-02, with no user-observed restart. The unattended helper pinned the session, completed two-tap STOP and confirmed `recording:false`; the report has zero missed samples and no capture/write failures. `afinfo` opened all 55 WAVs at the report's exact frame count; no independent re-hash or backup check was done.
- [x] Diagnose the blocky post-STOP waveform shown from that still-open take, including after H+ zoom. Saved Track 2 was below full scale; sparse peaks filled multi-second thumbnail columns. Source now shows a short-window median body with thin true-peak markers and invalidates stale cache files; local universal build and 403 test groups pass.
- [x] Package `98a645e` as a verified universal DMG and install the exact app and matching helper on the idle Mac mini. Preserve `d2c5858` at `/Applications/Zynforge Recording.app.backup-20261002-before-98a645e`; initial launch produced no crash report.
- [x] Reopen the preserved five-hour session on the Mac mini; the stale cache was replaced. Two screenshots show a thinner overview body with narrow true-peak markers instead of the old filled blocks.
- [x] Diagnose the H+ ceiling: a third screenshot stopped at roughly 16 minutes, and the user confirmed no further zoom was possible. Three 16× clamps caused it. Current source raises finalized-take zoom to 512×, keeps the live growing timeline at 16× and bounds grid/tempo ticks to the viewport; universal Release build and 404 test groups pass.
- [x] Package source commit `5026519` as a verified universal DMG and copy it with its checksum to the Mac mini; the target checksum and image verification passed.
- [x] Install the deeper-zoom changes on the mini (included in `c563b00`, installed 2026-10-04).
- [ ] Inspect Track 2 with the ruler spanning a few minutes on the updated mini. Live FOLLOW and long-take navigation remain separate checks.
- [ ] Mac mini host issue: preserve the interrupted session and panic reports. The user is handling the Mac mini restart separately and requested no Zynforge or audio-routing changes for this incident. The interrupted take used DVS input and Samsung monitor output; these are configuration facts, not a diagnosed cause.
- [ ] During a timed long live take on the updated build, observe FOLLOW scrolling, H/V zoom controls and waveform detail after three hours and near five hours. The completed take has a normal report and equal file lengths, but its post-STOP screenshot shows a display defect and does not document these exact live gestures or an independent SHA-256 match. Run the full verifier once `ffprobe` is available, or independently re-hash the preserved take. The interrupted run cannot satisfy this UI check.
- [ ] Run the planned 56-input, three-hour exact-rig rehearsal with backup and independent recorder checks before relying on this build as the sole show recorder.

- [x] Fix the latest capture audit: repeated daemon START, STOP lock contention, cumulative continuation reports and warnings, asynchronous hash/write failure visibility, handoff punch warnings, take verification, unattended STOP, and minimum window size. Source commit `672456d`; universal Release build and 399 headless test groups passed with zero failures.
- [x] Install the exact tested app with its matching capture helper at `/Applications/Zynforge Recording.app`; preserve the prior version at `/Applications/Zynforge Recording.app.backup-20260930-before-672456d`.
- [x] Package and push `Zynforge-Recording-672456d-macOS-universal.dmg` plus its SHA-256 file. Verify the read-only mount, exact installed-app match, both architectures and deep/strict signature.
- [ ] On each target Mac, run disposable device-loss, continued-take, punch and backup/mirror checks with the current build. Record actual results in [FIELD-TEST.md](FIELD-TEST.md); complete the exact-rig gates in [SHOW-READINESS.md](SHOW-READINESS.md) before relying on it as the sole show recorder.
- [ ] Extend take verification to compare against an independently recorded expected duration/channel map and validate external backup/mirror manifests. Current `verify_take.sh` checks primary files against the report, but the report cannot establish the intended performance length or independent copy health.

The dated sections below retain delivery history and older open checks. The current package and acceptance state are above; old test counts do not describe the latest build.

## Previous release notes

### Audit follow-up — 2026-09-29

- [x] Correct header allocation for safety controls, status and sample-rate warning; mark EDIT rows/ruler read-only during capture.
- [x] Finalise and alarm a daemon take on audio-device loss, measure daemon callback load and hold last daemon clock position on link loss.
- [x] Route linked stereo export from source channel count; reject incomplete two-mono pairs. Verify WAV/AIFF/FLAC take files against the manifest in both directions.
- [x] Build and install the verified universal app with its matching capture helper, preserving two rollback copies. Source suite: 398/0; idle smoke and static audits passed.
- [x] Package the updated installed bundle as `Zynforge-Recording-8d79ab8-macOS-universal.dmg` and verify its checksum, read-only mount, exact app copy, architectures and signature.
- [ ] Run a disposable real-device capture, device-loss, stale-right-file stereo export and three-hour waveform-follow acceptance pass on each target Mac.

## How to use this file

Claude and human developers share this file as the single source of truth for what's next, what's in flight, and what just shipped. Update at the end of every productive session:

- Move newly-started items from **Backlog** to **In Progress**.
- Move completed items from **In Progress** to **Recently Completed** with the date.
- Promote backlog items into **Current Priorities** when they become the next ~5 things to ship.
- Prune **Recently Completed** entries older than 14 days — full history lives in `CHANGELOG.md`.

Effort scale: **S** (≤1 hour), **M** (1–4 hours), **L** (half-day or more).

---

## Dated delivery history and remaining checks

### Whole-codebase audit fixes — 2026-09-24

- [x] Address the thirteen reviewed import, edited-continuation, recording-control, daemon EDIT, LOCK, export, bounce, verifier, disk estimate, FOLLOW, orphan-part and snap issues. Add regression coverage for continued clips, same-session trim preservation, daemon markers, LOCK and orphan parts, plus verifier fixtures. Universal Release build, source and installed suites: 397/0; invariant and design audits clean.
- [x] Install the verified audit-fix bundle with its matching helper after preserving the previous app in `/Applications/Zynforge Recording.app.backup-20260924-before-audit-fixes` and `/Users/jeanpierre/Zynforge-App-Backups/`. Exact bundle and deep-signature checks passed; existing DMGs remain unchanged.
- [ ] Validate the rebuilt installed app with a disposable active-session import, edited continuation, daemon waveform/marker, partial export/bounce and long rolling EDIT navigation on the target rig.

### Build packaging and installation — 2026-09-24

- [x] Package the audit-fix `3e6104c` installed build as a new universal two-Mac test DMG with checksum and in-image instructions. Verify the read-only mount, exact app match, both architectures and deep signature. Retain older DMGs.
- [x] Package `b2c1991` as a local universal DMG with its matching protocol-v3 helper. Verify CI, source tests, DMG checksum/read-only mount, exact bundle comparison, both architectures and deep/strict signatures. Preserve the older `0.2.0` DMG; see [INSTALL.md](INSTALL.md).
- [x] Install the newer local working-tree build with the long-take EDIT fix after confirming both processes stopped and preserving the old app. Verify exact copy, both architectures, signatures, 391 installed test groups and idle launch. Existing DMGs remain unchanged; see [INSTALL.md](INSTALL.md).
- [ ] Perform a disposable capture/punch/playback/backup check and long-take navigation check before using the new installation for important material. Developer ID notarization and exact-rig acceptance remain open.

### Punch, capture and import audit remediation — 2026-09-24

- [x] Restore interrupted punch originals without deleting sidecars; fail closed on missing backup/mirror bases or occupied stashes; keep pre-roll out of punch/continue; align newly armed tracks; gate selection capture at sample boundaries, suspend loop, preserve post-roll and switch monitoring to live input; import every channel from multichannel files. Universal Release build and 387/0 headless tests pass; both static audits are clean.
- [ ] Exercise a disposable real-device session with a short selected punch, manual rolling punch, loop playback initially on, a newly armed track, primary + backup/mirror and multichannel import. Confirm before/new/after playback, physical direct outputs, post-roll and file recovery after an intentionally interrupted disposable punch. Do not use an irreplaceable take for this check.

### Manual punch persistence — 2026-09-24

- [x] Fix rolling playhead targeting, one-press manual punch-out, original-container reuse across copies, splice rollback reporting, and local session-metadata save. Universal Release build and 378 tests pass locally.
- [ ] Verify the in-app manual punch fix on a disposable take: play from a stale cursor, press RECORD mid-take, press RECORD or STOP once to punch out, reopen the same session and confirm the original track file contains before/new/after audio and session metadata. Repeat with a changed capture format and with backup/mirrors before using it on irreplaceable material.

### EDIT live navigation — 2026-09-24

- [x] Stop the recording/playback playhead from overriding manual timeline pan or horizontal zoom; add an explicit FOLLOW return, keep vertical navigation independent, and document the controls. Source Release build and 373 tests pass locally.
- [x] Keep H/V zoom, minimap and FOLLOW usable during recording while row/ruler edits remain locked. Grow the live timeline horizontally after five minutes and preserve real elapsed time in the bounded waveform history across a three-hour take. Local universal Release build and 391 headless test groups pass.
- [ ] On a disposable multitrack take, verify vertical wheel/scrollbar, horizontal trackpad and Shift+wheel, H+/H-, V+/V-, Cmd+wheel, minimap drag, FOLLOW resume, and switching MIXER↔EDIT mid-take. Check GUI responsiveness and capture integrity on the actual rig before installation/show use.
- [ ] In a disposable long take, confirm the red waveform and playhead remain visible and FOLLOW keeps scrolling after 45 minutes and past three hours; reopen the session to compare the final file waveform and duration. Verify a long continuation starts at the correct position.

### Whole-codebase audit follow-up — 2026-09-23

- [x] Fix the 13 reported failure paths across daemon status truth, remote transport, backup retention, multipart/session bounds, handoff evidence, companion commands and long MP3 exports; add focused regressions. Universal Release build, 371 test groups / 0 failures, invariant and design audits clean.
- [x] Build and install `ccd755e` with its matching protocol-v3 helper; pass 371/0 tests from both built and installed bundles, strict signature/copy checks and idle launch. Preserve the previous installation at `/Applications/Zynforge Recording.app.backup-20260923-before-ccd755e` (2026-09-23). See [INSTALL.md](INSTALL.md).
- [ ] Rehearse daemon link loss and two-tap remote STOP on the actual control rig; automated tests do not certify physical capture or monitor routing.
- [ ] Trace transient AppKit "Invalid view geometry: width/height is negative" runtime faults seen during the 2026-09-23 smoke launch. The window rendered normally and no crash report appeared, but the startup layout warning needs a native UI pass.

### Confidence monitor and handoff — 2026-09-23

- [x] Add a token-protected read-only confidence page with stale/disconnected and writer-health alarms. The status feed selects daemon metrics during external capture; an optional sound requires an explicit tap in the observer browser.
- [x] Add a cancellable, background show-handoff export into a new/empty folder, with channel-map/timeline CSVs, per-file source/copy SHA-256 comparison, an incomplete marker and an explicitly scoped manifest.
- [x] Pass the local universal Release build, 364 test groups with zero failures, and both static audits for these changes. The build launches without a new crash report; manual phone and full-size handoff checks remain open.
- [ ] Run a large real-session handoff to a separate volume, independently inspect the package in a second DAW, and confirm the source backup/mirror drives separately. A transfer-verified manifest is not show-readiness approval.

### Show acceptance — current as of 2026-09-20

- [x] Fix all 16 findings from the 2026-09-20 recording-reliability follow-up: fresh-take collision protection, truthful daemon/redundancy failures, backup persistence, StereoMix capture, external-record transport guards, CaptureLink synchronization/handshake, arrangement-aware background edits, mixer-state persistence, disk telemetry, daemon reconfiguration recovery, autosave transactions, and unbounded Consolidate naming. See [AUDIT_FIXES_2026-09-20.md](docs/history/AUDIT_FIXES_2026-09-20.md).
- [x] Pass the universal Release build, 358 test groups with zero failures, invariant audit, design audit and final diff checks; pass [GitHub run 35538818050](https://github.com/jeanpierreboutros-lang/ZynforgeRecording/actions/runs/35538818050) for clean Debug/Release builds, tests and bundled-helper verification.
- [x] Installed that build and matching protocol-v3 helper at `/Applications/Zynforge Recording.app`, preserving the prior installation at `/Applications/Zynforge Recording.app.backup-20260920-before-protocol-v3`. See [INSTALL.md](INSTALL.md).
- [x] Update the living architecture, workflow, testing, field-test, show-readiness, component, changelog and installation documentation for the new behavior.
- [x] Commit application code as `fe5280d` and push it with the documentation-only delivery follow-up to `origin/main` on 2026-09-21.

- [x] Fix all 41 findings from the 2026-09-15 audit; pass 350 test groups on both slices of a fresh macOS-12 universal Release build and in ASan+UBSan Debug; pass Xcode analysis with no app-owned diagnostics, 27 invariants, design audit, strict bundle verification and GitHub Debug/Release CI. See [AUDIT_REPORT_2026-09-15.md](docs/history/AUDIT_REPORT_2026-09-15.md).
- [x] Accept the local Xcode 27 license and verify the universal arm64+x86_64 build, both architecture test runs, static analyzer, deployment load commands and final diff.
- [x] Review, commit/push and install application code `df5ad36` with the matching protocol-v2 daemon; preserve the former app at `/Applications/Zynforge Recording.app.backup-20260915-before-df5ad36`; verify exact-copy hashes/signature, installed 350/0 tests and native launch. See [INSTALL.md](INSTALL.md).
- [x] Update current documentation, operating guidance, deployment record and validation limits for the installed build.
- [ ] User to select MADI/Dante path, Mac/chassis, primary/backup storage and independent recorder. Confirmed: SD5, RME HDSPe AoX-D, 56 inputs, 48 kHz, approximately two hours.
- [ ] Perform the exact-rig three-hour acceptance rehearsal and inspect all primary/backup recordings. See [SHOW-READINESS.md](SHOW-READINESS.md). No show sign-off yet.
- [ ] Complete native UI, device-loss and crash/reattachment checks on disposable sessions.
- [x] Modernize `tools/verify_take.sh` for intentional continuation parts, complete hashes, file/report frame counts and capture-failure flags (2026-09-30). Expected performance duration/channel mapping and external backup/mirror manifests remain an open current priority above; exit 0 alone is not show acceptance.

The dated remediation sections below are historical; their test counts and completion claims do not replace the current rig-specific acceptance gates above.

### WHOLE-CODEBASE REMEDIATION — 2026-08-18 (all findings fixed)

**306 test groups / 0 failures**, Release build green, design + invariants gates CLEAN.

- [x] **Session replacement and persistence** (L) — guarded every New/Open/CSV/Console/template/document path; native `.zfproj` launch; exact mixer shrink/reset; corrupt-mix fallback; playlist restore ordering; save failures cancel switch/close/quit; autosave no longer misses non-undo state.
- [x] **Transactional session files** (L) — Save As clones only into a new/empty folder, saves first, copies cancellably, and switches only after success; relocation uses the same owned worker and distinguishes cleanup warnings; competing record/play/strip/bounce work is transition-gated.
- [x] **Capture and multipart correctness** (L) — all armed primary writers must open; failed punch starts restore stashes; remote record requires a usable live input; numeric continuation ordering; missing trailing parts fail closed; player readers are lifetime-locked + prebuffered; long streaming bounces stay 64-bit and in-memory wrappers refuse overflow.
- [x] **Remote truth and security** (M) — Generic OSC state changes require a per-start token; unauthenticated console dialects are read-only; companion transport commands run on the message thread and return the actual result; MIDI/TCP running status survives socket chunks; wrap-safe remote clocks.
- [x] **Templates, folders and UI edges** (M) — default template works in Welcome + File New; explicit template creates a new session; unique/scaffolded folder creation; active-session delete clears state; invalid embedded Inter assets removed in favour of native sans + valid bundled JetBrains Mono.
- [ ] **Hardware/manual acceptance remains** — run `FIELD-TEST.md` §9 plus the existing RF64/console/device checks before calling the build show-ready on a specific rig.

### NETWORK FOLDER AUDIT — 2026-08-14 (all 15 fixed, shipped)

**302 test groups / 0 failures** (4 new), both gates CLEAN.

- [x] **HIGH: a console dropping its TCP link aborted the app** (M) — reader clears its own flag, `disconnect()` early-returned before the join, destructor destroyed a joinable `std::thread` → `std::terminate`. Proven live: injected regression gives `exit=134` after 209/302 groups.
- [x] **HIGH: companion server read freed `TrackState`s** (M) — `condemnAllStrips` protects components, not network threads. Added `MultitrackRecorder::structureLock`.
- [x] **HIGH: console scene markers died ~10 s after connect** (S) — `/xremote` expires; `subscribe()` was sent once. Heartbeat renewal, watchdogs folded in as deadlines.
- [x] **MED** (M) — patch stash counted replies not distinct blocks (desk stranded on card returns); unvalidated wire index; stereo pairs half-updated from every remote surface; Session Mirror could never authenticate; capture daemon wedged by a dozing GUI.
- [x] **LOW** (S) — accept-loop error handling, unknown `/cmd` → 400, device rate changes for the audition stream + NDI, MIDI running status + system-common framing, SCP quote escaping, atomic connected flag, NDI partial-init leak.
- [x] **Invariants rule 12** — no `std::thread` join skipped by an early flag return. Found 2 more sites the moment it existed. Verified red/green.


### THE SEVEN SKIPPED FILES — 2026-08-14 (all 14 fixed, shipped)

The files the dialogs pass had only *grepped*. Reading them found the worst bug of the audit series.
**298 test groups / 0 failures**, both gates CLEAN. Every source surface in the app has now been read.

- [x] **HIGH: a mirror drive could overwrite the take it protects** (M) — mirror paths share the primary's shape, so the sessions root as a mirror root put two writers on every take file. `mirrorRootRejection` + enforcement in the picker AND at record start; 5 regression tests.
- [x] **MED** (M) — skipped mirrors now reported in the banner (`anyMirrorFailed` structurally couldn't see them); `setMirrors` reports its mid-take refusal instead of being persisted anyway; "Generate click track" no longer kills the click for a render that never happened; toggle chips use `brand::onSignal` (white-on-solo-yellow was ~1.2:1); export defaults to the session's rate; Session Properties' name field no longer pretends to rename.
- [x] **Invariants rule 11** — `Theme/` may not hardcode white/black outside `BrandColors.h`. Closes the design gate's own blind spot (it excludes `Theme/`). Verified red against the original line.
- [x] **LOW** (S) — Cancel result code, focus/Return wiring, scrollable+capped mirror list, `drawAlertBox` comment vs code + hardcoded text rect, non-uniform icon scaling, meter-bar baselines, dead members.


### DIALOGS + THEME AUDIT — 2026-08-13 (all 6 fixed, shipped)

The last unread surface. **293 test groups / 0 failures**, both gates CLEAN.

- [x] **HIGH: the DEVICE panel could stop a live take** (M) — three combo handlers reconfigured the device with no recording guard; the panel is a non-modal floating window that can be open when RECORD is pressed. Guarded at every mutation + Cancel/dtor revert, and the combos now grey out mid-take via a 4 Hz state watch.
- [x] **Invariants rule 8 added — and it found 3 MORE unguarded sites** reading had missed (`applySessionSampleRate`, both new-session device pushes). Verified to go red against an injected regression.
- [x] **Medium/Low** (S) — `compactPath` labelling external drives as `~`; raw-`this` captures in `MarkerListDialog` + `TimelineStrip`; sub-44.1k rates displaying as 44.1 kHz; `NoiseReportDialog`'s comparator now floors non-finite keys.
- [x] **Not line-by-line read**: `ZynForgeLookAndFeel`, `Icons.h`, `ExportDialog`, `ClickSettingsDialog`, `MirrorDrivesDialog`, `TimecodeSyncDialog`, `SessionPropertiesDialog` — **done 2026-08-14**, 14 findings, all fixed.


### INTEGRITY-MANIFEST RACE — 2026-08-13 (fixed)

- [x] **`session.report.json` could describe the previous take** (M) — overlapping post-stop SHA threads raced to write one report and the slower won; a punch splice also replaces the take *while* an earlier hash thread reads it. Report generation is now claimed per SESSION and process-wide. Surfaced as a ~1-in-5 flake in `PunchRecordTests`; 15 consecutive clean runs since. This one matters more than its size: the integrity manifest is the product's headline trust claim.
- [ ] **Flaky tests are load-bearing signal here** — this was visible only as an intermittent failure, and the first instinct (re-run it) would have buried a real data-integrity bug. Treat a flake as a defect until proven otherwise.


### MULTI-CONSOLE SUPPORT — 2026-08-13 (shipped)

Console control rebuilt on a transport seam so support isn't capped at OSC desks, with the value-dense read-only features generalised across families and every write gated behind a handshake. **293 test groups / 0 failures.** ADR: *Ship console families you can't test, safely*.

- [x] **Transport + dialect seam** (L) — `ConsoleTransport` (OSC/UDP, SCP text/TCP, MIDI/TCP) + `ConsoleDialect` + risk-tiered `ConsoleProfile`; `ConsoleLink` is now a pure state machine. X32/M32 behaviour unchanged.
- [x] **READ tier across families** (M) — channel names -> strip names, scene/snapshot recall -> named marker. Wired into the console-connect flow.
- [x] **New profiles** (M) — Behringer WING, DiGiCo SD/Quantum, Yamaha CL/QL/RIVAGE/DM, Allen & Heath dLive/Avantis/SQ.
- [x] **Handshake write-gate** (M) — `canWrite() = dialectTrusted || dialectConfirmed`; untrusted dialects are read-only until the desk answers the probe. Menu items grey accordingly (added to the menu-state signature, since the handshake resolves asynchronously after connect).
- [x] **Test-suite robustness** (S) — `ConsoleLinkTests` indexed a vector without a size check, so a regression segfaulted the binary and hid every later test.
- [ ] **⚠ THE DIALECTS ARE UNVERIFIED** — WING / DiGiCo / Yamaha / A&H address tables come from published protocol conventions, not hardware. The gate makes a wrong guess degrade to read-only, but first contact with each desk will need a session with the console in front of you: confirm names arrive, confirm a scene recall drops a marker, then decide whether to promote the dialect to `dialectTrusted`.
- [ ] **X32 hardware pass still outstanding** — routing enum indices + AES50 head-amp mapping. Unchanged by this work.

### PROCESS HARDENING — 2026-08-13 (shipped)

Acting on the two engineering items from the market-position review: stop fixing bug *instances*, and make the UI testable.

- [x] **Invariants CI gate** (M) — `tools/invariants_audit.sh`, 7 rules over the bug classes that five audit passes each re-violated somewhere new. Wired into CI (before the build) and a pre-commit hook (`tools/install_hooks.sh`; hooks aren't tracked by git). Every rule verified to go RED against an injected regression — 2 of the 7 were initially blind and fixed before landing. ADR: *Enforce bug CLASSES in CI, not in prose*.
- [x] **The sweep behind it found 5 more open sites** (M) — meterbridge never condemned (3rd `TrackState&` cacher, 12 Hz window); crash-orphaned `.punchbase` sidecar loaded as part 1 of the take (+ phantom noise-report row); Crop's multi-part guard was `.wav`-only; a 2nd unlocked `TrackState::name` write; transport bar's fallback record path hardcoded the Music folder.
- [x] **`EditPage::TrackRow` made publicly declared + directly tested** (M) — `EditTrackRowTests.cpp` (5 groups) covers the meter-condemn contract, the stale-index guard and stereo routing display. Reverting the stale-index fix **crashes the test binary in `TrackRow::updatePollState`** — the production UAF, reproduced. 286 groups / 0 failures.
- [x] **Fixed cross-test pollution** (S) — test-mode engines share one throwaway `.settings`, so per-strip writes leaked between suites (this broke *Player maps files by Track_NN index*). Documented in `testing.md`; suites that mutate strip state must `clearAllStripOverrides()` on setup + teardown.
- [ ] **Remaining from the market review** (L) — (1) **verify the X32 on hardware or pull the claim** — untested desk control is the largest liability and the cheapest fix; (2) decide the console strategy (deep on X32/M32/WING vs drop OSC control and lean on Dante/VSC); (3) Windows is the reach question and it's a project, not a port.

### EDIT-VIEW AUDIT — 2026-08-12 (all 16 fixed, shipped)

The follow-up the 2026-08-11 hunt deferred: `EditTrackRow.h` (4,087 lines), `EditPage`, the time ruler, and the MIXER strip where the two views must stay linked. **16 defects (2 High, 7 Medium, 7 Low), all fixed.** Build green, **281 test groups / 0 failures**, design audit CLEAN, smoke-tested. See the CHANGELOG *EDIT-view audit* entry and `decisions.md` *EDIT-view audit — a fix is only fixed where it was applied*.

- [x] **High** (M) — EDIT rows never detached their `LedMeter`s before a TrackState free (the `condemnAllStrips` hazard, fixed three times on the MIXER and never applied here); dragging an automation point past a neighbour consumed the neighbour (stale `draggingPointIdx` across a sorted-lane reinsert).
- [x] **Medium** (M) — reopening a same-strip-count session bypassed `WaveCache.wfm` (caller-ordering bug, now self-gated); edit-group clip edits broadcast the source row's clip INDEX to peers (now resolved by timeline overlap); the empty-session lane span disagreed with the ruler in three different ways (now one shared helper); a stereo pair at an odd physical index showed blank routing combos; the EDIT colour picker and BOTH views' rename didn't mirror onto the stereo partner; both rename handlers wrote `TrackState::name` unlocked.
- [x] **Low** (S) — crossfade drag now broadcasts to edit-group peers and refuses a degenerate ≤2-sample overlap; no undo snapshot for a click that arms no drag; `list` guarded in two unchecked spots; reorder-drag index bounds-checked; `decimateInPlace` keeps its odd tail; quit skips a redundant wave-cache write.
- [ ] **Still unaudited** (S) — the dialog classes (`AddTracksDialog`, `NewSessionDialog`, `WelcomeDialog`, `AudioDeviceDialog`, `PatchPage`, the report dialogs) and `Source/Theme/`. Neither has had a line-by-line pass.

### WHOLE-CODEBASE BUG HUNT — 2026-08-11 (all 36 fixed, shipped)

Single-reader pass over the audio core, recorder, player, clip/bounce engine, session IO, main UI control paths, network layer and capture daemon → **36 defects (4 Blockers, 7 High, 13 Medium, 12 Low), all fixed in one pass**. Build green, **278 test groups / 0 failures** (269 → 278), design audit CLEAN, smoke-tested (120 MB / 7 % with a session, no crash reports). Full list in the CHANGELOG *whole-codebase bug hunt* entry; the *why* in `decisions.md` *Whole-codebase bug hunt — the message thread is a show-critical resource*.

- [x] **Blockers** (M) — stereo-mix bounce reading past the end of the track vector (`jmax(recorder, player)` bound + unchecked `getTrack`); `querySmartStatus` able to hang the UI forever (`readAllProcessOutput` has no timeout, so the `waitForProcessToFinish` after it was dead code) — now wait-then-read + kill, **and** off the message thread; the pre-flight write-speed probe writing 16 MB to the take's own volume mid-record; every take overwriting the previous take's `StereoMix.wav`.
- [x] **High** (L) — export + Save As moved to an owned/joined worker thread (both froze the app for minutes); `applySessionTemplate` not resetting `clickTrackIndex`, which permanently disabled Generate Click Track; the capture daemon resizing recorder vectors from the socket thread under a live audio callback (this closes the deferred item below); `removeStripAt` not shifting `strip_stereo_`/`strip_uid_`, which re-formed stereo pairs on the wrong strips and broke cue-by-`stripId` recall; `/stream.wav` hardcoded to 48 kHz; imports written at the source rate instead of the session rate.
- [x] **Medium / Low** (L) — punch no longer permanently rewrites the arm layout; mirrors count toward the disk-rate estimate; the BigClock free-space readout follows the real volume + real format; transient nav + timeline CSV cover FLAC/AIFF; a continue adopts the existing take's container; partial console gain captures aren't persisted as complete; `seedDefaultClips` grows rather than resizes down; companion worker cap + stream resync + constant-time token; offline renders read automation under a blocking lock; remote RECORD honours the Local Storage override; plus the 12 Lows (`.punchbase` globs, orphan swap temps, partial-export files, FLAC 32-bit clamp, same-rate export copy, duplicate flush timer, master mute gating the click, toast severity, session listing, empty-session head-amp guard, starved stereo-R FIFO).
- [x] **Master mute is the selected speaker-pair kill** (2026-09-23) — it gates the click and now also silences direct strip/stream routes that overlap the master hardware outputs, while unrelated FOH/direct outputs remain live. Regression coverage locks both sides of that boundary.
- [x] **Not covered by this pass** — `EditTrackRow.h`, `EditPage`, `ChannelStrip` and the ruler were picked up by the **2026-08-12 EDIT-view audit** above (16 findings). The dialog classes + `Theme/` remain unread.

### 10-AREA DEEP AUDIT + RE-AUDIT — 2026-07-10 (fixes shipped)
Ten-area parallel read-only audit of the whole codebase → 120 findings (7 Blockers, 33 High, 48 Medium, 32 Low), fixed in three verified batches. Then an **11-agent re-audit** (10 areas + a cross-cutting concurrency slot) re-read everything to catch regressions the fix pass introduced — it found **2 Blockers (both my own regressions) + ~8 High + ~16 Medium + ~16 Low**, fixed in three more batches. A **third, focused six-agent re-audit** then re-read the re-audit's own diff (the fix passes kept regressing) and found more — see below. Build green, **269 test groups / 0 failures**.
- [x] **Third re-audit — regressions from the fix pass + PatchPage coexistence** (M) — six agents re-read the prior diff. Fixed: markers on a continue/punch used `getSamplesSinceStart` not `getRecordTimelineSamples` (landed early); `swapTracks` renamed only `Track_NN.wav` (stranded `_partXX`/FLAC/AIFF parts → wrong channel on reorder); Generate Click Track aborted on the first press (guard ran before the strip was marked playback-only); `condemnAllStrips` was still missing from three TrackState-freeing paths (New Session / New-from-Template / New-from-CSV); NewSession bit-depth didn't reconcile on open (32f→Flac24); Lows (timecode mode-switch race, superseded-bounce false "failed", recovery `_part` double-count); and the **PatchPage/toolbar device-dialog can both be live** (double device-state snapshot + Cancel fight) — now single-instance at the `launch()` choke point. New regression tests: *swapTracks renames continuation parts*, *marker during a continue lands on the timeline*. See the CHANGELOG *third re-audit* entry + `decisions.md` *Third re-audit — the fix passes keep regressing*.
- [x] **Re-audit fixes (batches 1-3)** (L) — see the CHANGELOG *re-audit after the fix pass* entry + `decisions.md` *Re-audit … incomplete-fix lesson*. Both Blockers (continue-record-silent `isPlainDefault` length clause; PatchPage device-dialog modal freeze) + the incomplete-fix Highs/Mediums (QC multi-part, `condemnAllStrips` on every shrink, LOCK gates the menu bar, click-track identity by name+routing, MTC→LTC chase, sticky edit-cursor markers, click-regen-during-record guard, reorder pair-safety + waveform re-scan, companion socket-close, cancellable bounce, SessionMirror change-detection, ConsoleLink 0..1 gain clamp, export-hole error, RECORD disk-guard bytes-per-sample, EditPage trackGen watch, armed-bus FIFO, ts.name lock, first-boot DEVICE Cancel, NewSession FLAC/32f, recovery FLAC count, MTC full-frame rate, tutorial-leak, ConsoleLink socket order). New regression test: *Continue-record grows the take*.
- [x] **Batch 1 — all 7 Blockers + audio-correctness/export Highs + related Mediums** (L) — build green, **266 test groups / 0 failures**. See the CHANGELOG *10-area deep audit* entry. Root-cause clusters closed: `seedDefaultClips` clip/comp wipe (reorder + stop + OSC-stop), recorder backup/mirror failover (`WriterChannel::active`), stale `clickTrackIndex` cross-session file delete, cue-recall arm/routing guards, DEVICE-cancel input kill, meterbridge + strip-timer UAFs, multi-part/FLAC/AIFF export+load, clip-aware monitor==render, mute/pan automation on routed+aux+stream feeds. New regression tests: swapTracks preserves edits, splitClipAt fade geometry.
- [x] **Batch 2 — record-safety, transport-sync, network Highs/Mediums** (L) — LOCK gates keyboard; Open/Export gated while recording; timecode chase inert while recording + MTC freewheel-timeout (stoppable again); recovery dialog defers Welcome/auto-reopen (no more Delete-nukes-loaded-session); offline bounce on an owned+joined thread (no quit UAF); companion `/stream.wav` writability-timeout + refcounted consumers + working RECORD; SessionMirror parses the real schema; MIDI-clock follows tempo map; trim-follow re-baseline guard; OSC drop-marker names the right marker; Help Quick Start replays the tutorial.
- [x] **Batch 3 — linked views, analysis, dialogs (High/Medium/Low)** (L) — `setTrackStereo` bumps trackGen (MIXER/EDIT/meterbridge re-collapse the pair) + record-guarded; PATCH name-repaint + stereo-R bound check; QC all-channel + NaN/Inf-safe; noise/song-detect multi-part + `.punchbase` + FLAC; pre-flight headroom bytes-per-sample; Audio-Device monitor-bus revert on Cancel; mirror-drive blank-root + keep-unmounted; Click-Settings live values; PatchPage device-dialog leak; Export bit-depth persistence; Welcome focus + FLAC/32f; companion XSS + setlist-name escape; Tab-transient real SR; EDIT monitor-button sync; FastHash mid-read-error; ChannelStrip async raw-`this` UAF captures; console_state.json range clamp.
- [ ] **DEFERRED — needs domain input / hardware (not silent regressions, called out explicitly):**
  - **X32 AES50 head-amp capture (High)** — capture/restore polls only local preamps 0-31; AES50 stage-box head-amps (32-79/80-127) need a channel→source map + **hardware verification** (JP owes X32 verify). A blind fix risks writing wrong gains to the desk. Left as the documented local-preamp assumption.
  - ~~**Capture-daemon `SetTrackCount` race**~~ — **FIXED 2026-08-11**: `handleCommand` now brackets the resize with `removeAudioCallback`/`addAudioCallback` (as `AudioEngine::setStripCount` already did) and refuses mid-take with a real error reply.
  - **Reorder across a mono/stereo boundary (High, from the re-audit)** — currently REFUSES the pair-splitting step (safe, no corruption); a proper block-rotation to actually move a logical strip past a pair is a follow-up.
  - **Remaining cosmetic / intentional Lows** — EDIT-view fit-to-window custom-row height, memory-location recall centering (~380 px), renamed-marker ruler idle staleness, beyond-end marker stacking; MCU motor-fader touch echo; LTC 29.97 NDF drift; loop-wrap silence gap; deleted-middle-part playback shift; recovery double-open (openSessionFolder runs twice, no data harm); bare-`4` shadows toggle-snap. Remote RECORD → fresh session was removed by the 2026-09-23 audit follow-up. Low user impact; batch when convenient.

### WHOLE-CODEBASE BUG-HUNT + HARDENING PASS — 2026-07-05
- [x] **72-finding audit + fix sweep** (L) — 8-way parallel audit (audio core, recorder/file-IO, network/MIDI, capture daemon, analyzers/DSP, AAF, main UI, EDIT/dialogs) → 72 defects, all fixed. Build green, **264 test groups / 0 failures**. See the CHANGELOG *whole-codebase bug-hunt* entry for the per-area list and `decisions.md` *Shared `.settings` writers reload-to-REPLACE, not merge*. Headline fixes: recorder `startRecording` fails closed on writer-open failure; pre-roll fanned to backup+mirror; FIFO overflow length-pads to preserve inter-track sync; capture Start/Stop await the daemon's real reply + no stale-status kill of a rolling take; audio-thread races (tempoMap / clearAutomationForTrack / stereoMixWriter / session-unload UAF) locked with try-lock-in-reader; companion worker-thread UAF + off-thread transport fixed; menu 260/261 collision (dead "Upload to cloud" that wiped the default template) moved to 959/960; ChannelStrip delete-timer UAF; cue **Fade** recall by `stripId`; AAF DIFAT chain for >7 MB containers.
  - **⚠ FLAGGED FOR JP — behaviour-sensitive changes (confirm or revert):**
    - **Overlapping clips now SUM on playback** (was last-clip-wins) to match the offline bounce, so monitor == render. Non-overlapping playback unchanged. Confirm this is the wanted semantics for hand-built overlaps.
    - **Two-tap "protect the take" guard extended** to the RECORD button's stop-while-recording and to menu **Delete Selected Strip(s)** (menu Delete now confirms like the Delete key). Adds one confirm tap — confirm the UX.
    - **Go-to-start / go-to-end are now inert during a take** (they moved the playhead mid-record, risking punch-out/live-capture desync).
    - Capture `startRecording`/`stopRecording` now return the daemon's actual ack (false on failure/timeout) instead of socket-write success; SIGTERM/SIGINT now finish a rolling take before stopping.
  - **Deferred / out-of-scope (noted, not fixed):** (a) if a channel's **primary** writer dies mid-take, its backup/mirror for that channel also stop (pre-existing drain `continue`); (b) unify the five shared `PropertiesFile` instances onto one instance (would retire the reload-replace dance); (c) real >4 GiB RF64 still needs a hardware take (unchanged).

- [x] **Idle-CPU look (2026-07-05)** — BigClockPanel breathe pulse dropped to 15 Hz + scoped to its border band; BigClockPanel + PerfDashboard made `setOpaque(true)` so they stop dragging `MainComponent::paint` (both now profile at ~1 sample). **Decision: idle left at ~5% for now (JP).** Profiling showed steady-state idle (device running) is NOT these panels — it's diffuse: the CoreAudio device callback (an Avid **proxy** device on the dev machine since no RME; a native RME should be lighter) + the per-strip meter/UI-timer swarm (LedMeter 30 Hz, VcaPanel 20 Hz, MasterStrip/transport/MainComponent 10 Hz). (The earlier "5%→0.2%" reading was an artifact — that instance had no session/device, Welcome + pending mic prompt.)
- [ ] **UI-refresh / meter-timer consolidation** (M, deferred) — the real lever for idle CPU: drive all meters/strips from ONE coalesced timer instead of a per-strip timer swarm, throttle meter repaints toward zero when there's no signal, and confirm the meter components are opaque. Scope as its own task; only worth doing if idle CPU becomes a real constraint on the target rig.

### FIELD REPORT — first live gig ("llilwatan", 2026-06-12) — missedSamples:0, no crashes
- [x] **Record stereo tracks as ONE stereo file** (L) — DONE 2026-06-13 (ADR in decisions.md). All four phases shipped: recorder opens one 2-ch writer per pair + drains both FIFOs into one interleaved `Track_NN.wav` (byte/roll/RF64/pre-roll × channels); channel-aware `SessionPlayer` (2-ch file → two shared-reader tracks, ch0/ch1); `ArrangementSource` + `bounceStereoPairToWav` resolve L/R from the one file; EDIT `TrackRow` draws ch0/ch1 lanes (`stereoOneFile`); import writes one interleaved file (`writeStereo`); legacy two-mono sessions still work via channel sniffing. New `AudioCallbackTests` case (file is 2-ch, no `Track_02.wav`, player routes both channels) + legacy bounce test stays green. 243 groups / 0 failures.
  - **Stereo clip-edit coherence (correction 2026-06-13):** the per-clip context-menu ops (lock / duplicate / delete / consolidate) now mirror to `editGroupPeers()` like clip gain already did, so a collapsed stereo row edits BOTH channels and the pair stays in sync. Consolidating a stereo pair flattens each channel to its own mono consolidated file (the R reads file channel 1 via `ArrangementSource`, read back at ch 0 cross-track) — it stays stereo, not mono. Range ops (split / heal / range-consolidate) were already covered via `tracksToEditPhysical()`. **Normalize too (2026-06-13):** per-clip normalize now applies ONE shared gain to the pair — the new `clipNormalizeGainDb` computes (but doesn't apply) the gain; the UI takes the **min across peers** (loudest channel lands at target, image preserved) and sets it on both halves. For a native-stereo pair the L's 2-ch file already spans both channels; the R slot returns NaN (no own file) so the L's gain wins. Tested (`clipNormalizeGainDb spans both channels of a native-stereo file`, 244 groups / 0 failures).
- [x] **Waveform build too slow after record/load** — thumb-cache scan thread runs at Priority::high (2026-06-13), AND (2026-06-14) the post-stop scan no longer blanks the lane: the live-capture envelope (built for free during the take) is now **held on screen as a provisional coarse waveform until the real thumbnail finishes scanning**, then snaps to full resolution. So the waveform appears *instantly* on stop instead of "building" — the coarse-first-pass the previous note predicted, realised via the existing envelope (no extra disk read). Dims hot-orange → ember during the hold to read as "finalising". **Session LOAD too (2026-06-14):** the thumbnail cache is sharded across 4 parallel scan threads (assigned by `Track_NN % 4`), so a cold/un-cached multitrack session scans concurrently (~up to 4× faster first-paint) instead of serially on one thread; `WaveCache.wfm` stores one section per shard (rev 3). See decisions.md *Waveform scanning is sharded across N parallel caches*.
- [x] **VU meter refresh too slow** — 60 Hz while transport active + faster fall ballistics. Done 2026-06-13.
- [x] **Fader scroll-wheel jumps / inaccurate** — new `FineFader` (channel + VCA + master): fixed 0.5 dB per wheel notch, Shift = 0.1 dB, trackpad-delta accumulation. Master scroll re-enabled (precise trim can't yank it). Done 2026-06-13.
- [x] **EDIT view auto-scrolls while recording** — playhead + page-scroll now track `getSamplesSinceStart()` on the grow-to-fit timeline during a take. Done 2026-06-13.


- [x] **Per-session persistence consolidation / schema** (M) — **Done.** Aux **sends**, `strip_isbus_*`, `strip_vca_*`, and `strip_editgroup_*` are all out of global `appProps` and authoritative in `session_mix.json`; the engine no longer reads/writes any of them to appProps (they also went stale after a reorder, since `swapTracks` never swapped them). `session_mix.json` carries `formatVersion` (v1) and the loader is hardened against corrupt/truncated files (unparseable → ignored, absurd `trackCount` → clamped to 256, out-of-range index → skipped). The automation `safe`/`vTrim`/`pTrim` flags already round-trip via the `.zfproj` snapshot — never leaked. Covered by an extended save→load→save round-trip test + a corrupt-file resilience test + a device-restart regression test.
- [ ] **Field-test the unified dialog chrome** (S) — the 2026-05-23 chrome pass shipped untested in a live rehearsal. Walk through every dialog (AudioDevice, NewSession, AddTracks, Export Audio, Backup & Mirror Drives, Session Settings, Session Info, Marker List) and every `AlertWindow.showAsync` site (reorder-during-playback, sample-rate mismatch, lock-against-overwrite, OSC bind failure). Look for clipping, divider misalignment, button width regressions.
- [x] **Companion server TLS** (M) — **Resolved 2026-06-05: tunnel-based, no in-app TLS.** JUCE has no server-side TLS; bundling one + a self-signed cert is a worse security/UX trade than fronting loopback with a tunnel (Tailscale / Cloudflare / `ssh -L`) that gives real CA-backed TLS for free. Companion stays loopback-only (`startCompanionServerOnLan` stays unwired), the host UI warns if ever exposed, and README documents the tunnel recipes. See `decisions.md` *Companion server is loopback-only…* (TLS resolution).
- [ ] **Field-verify RF64 on a real >4 GiB take** (S) — RF64 for WAV shipped 2026-06-05 (no more multi-part splits; periodic header flush for crash-safety). A unit test can't write 4 GiB, so record a real take past 4 GiB (approximately 8.3 h mono or 4.1 h stereo at 24-bit/48 kHz; separate track count does not shorten this per-file limit) and confirm: (a) it's a single `Track_01.wav` that opens in Pro Tools / Reaper / Logic with full length; (b) `file` / a hex peek shows the `RF64` + `ds64` header; (c) a hard-kill mid-take leaves a file that still opens to ~the last-flush point. See `decisions.md` *RF64 for WAV via JUCE + periodic header flush*. **NOTE 2026-06-09:** the 6 h 15 m soak (session "test rf64") already satisfies (a-pending-DAW) + (b) + integrity; that historical run does not validate the September build or the planned SD5 rig; complete current acceptance separately on disposable data.
- [ ] **Eyeball the live REC dashboard during a take** (S) — Fix 3 of plan `6e4f6fe` (PerfDashboard `kHz · smp` header, `AUDIO` callback-load row, record-red grow) is shipped + unit-tested but **not yet seen on screen during a real recording**. Record a 10–15 s armed take and confirm the dashboard enlarges with a red border and shows `48.0 kHz · <buffer> smp` + live AUDIO%. (Screenshot attempt 2026-06-09 was occluded by a stray Finder/AirDrop window.) **While there:** check which CoreAudio device a session reopens onto — saw `HALC_ProxyIOContext … overload` / `proxy failed (nope)` from an **Avid** proxy device (RME HDSPe wasn't connected); confirm sessions don't silently bind to the wrong/underrunning device.

## In Progress

- [~] **Live-recorder multi-part take model** (JP, 2026-06-14) — "a take is a sequence of files" (continue-recording + safe splitting), the way live multitrack recorders work. Replaces the destructive punch splice for the continue case; **never modifies an existing file** (only adds finalised parts), so capture carries no new corruption risk.
  - **Phase 1 — seamless multi-part PLAYBACK (DONE):** `SessionPlayer` stitches `Track_NN.wav` + `Track_NN_partXX.wav` into one continuous take via `ConcatReader` (load groups files per index; total length = sum). Fixes the old "only part 1 plays" gap. `MultiPartPlaybackTests` (loads-as-one-track + seamless-across-boundary). Read-only.
  - **Phase 2 — continue recording = a new part (DONE):** RECORD-continue records `Track_NN_partXX.<ext>` after the take (recorder `armContinue` + `nextContinuationPart`) instead of splicing — the existing file is **byte-identical untouched** (test asserts the SHA). All copies (primary/backup/mirror) continue as parts. `onRecordClicked`: append (no cursor / cursor at end) -> continue-as-part; mid-take cursor on a single-file take -> punch-splice; multi-part mid-take -> continue (splice can't do parts). EDIT view draws the whole take across parts (`ConcatReader` via `thumbnail.setReader`, shared `Source/Audio/MultiPartReader.h`). `PunchRecordTests` continue case + `MultiPartPlaybackTests`. 255/0. Splice now only serves the mid-take punch.
  - **Phase 3 — cumulative report DONE; `Fade Files/` remains optional.** As of `672456d`, `session.report.json` enumerates and hashes every on-disk continuation part and retains earlier capture warnings. Rendering crossfades into a separate `Fade Files/` folder is still a low-priority option because fades work non-destructively in real time.

## Backlog

- [x] **New Session must mean EMPTY** (DONE 2026-06-14: `clearAllStripOverrides` now also resets persisted `stripCount`->0, so a cleared/new session no longer revives last gig's strip count on relaunch)
  <sub>(original note retained in git history)</sub>
- [ ] **Field report from tonight's live event** (S) — first real gig on the frozen build (`/Applications/Zynforge Recording.app`, commit b22b39b, 242/0, daemon OFF). Capture: pre-flight screen on real hardware, any warnings, post-show QC output, general stability.

- [x] **Audit finding: cross-thread `TrackState::name` read** (DONE 2026-06-14: SpinLock + get/setNameThreadSafe; cross-thread read + every write routed through it)
  <sub>(original note retained in git history)</sub>

- [~] **Capture-process split, phase 0: boundary hygiene** (M) — **mostly DONE 2026-06-10.** Canonical serialisable `EngineStatus` (`Source/Audio/EngineStatus.h`) + `AudioEngine::captureStatus()` + JSON round-trip (`EngineStatusTests`). Migrated onto it: companion `/state.json`, AND the header readouts (PerfDashboard CPU/disk/buffer/missed + BigClock loudness/disk) now read one per-tick snapshot instead of scattered getters. **Remaining (small):** the per-track meter loop + the record-status string still read `getRecorder().getTrack()` directly; per-track meters (LedMeter holds `TrackState&`) are best migrated alongside Phase 1 when the strip components change anyway.
- [x] **Capture-process split, phase 1a: wire protocol contract** — `Source/Network/CaptureProtocol.h` (newline-JSON cmd/reply/status, Hello version handshake, `Command` vocabulary, `status` wraps `EngineStatus`). Header-only, transport-free, `CaptureProtocolTests`. Done 2026-06-10.
- [x] **Capture-process split, phase 1b: local-socket transport** — `Source/Network/CaptureLink.{h,cpp}`: `CaptureServer` + `CaptureClient` over `juce::StreamingSocket`, persistent newline-JSON, auto Hello handshake, thread-safe pushes. `CaptureLinkTests` (real loopback; 0/15 stress). Done 2026-06-10. Transport only — not wired to a recorder.
- [x] **Capture-process split, phase 1c: `zynforge-capture` binary** — DONE 2026-06-12. `Source/Capture/CaptureDaemon.{h,cpp}` + `CaptureMain.cpp`, console CMake target `ZynforgeCapture`. Capture-only (playback refused); SIGTERM-clean; `CaptureDaemonTests` records a verified take entirely over the wire (no-device test mode). Binary smoke-tested: listens, records config, exits clean.
- [x] **Capture-process split, phase 1d: GUI supervisor + flagged routing** — DONE 2026-06-12 (code). `CaptureSupervisor` + Session menu 958 + appProps `useCaptureDaemon` (default OFF); RECORD routes through the daemon when enabled; status-line surfacing; watchdog tick in the UI timer. **Remaining before default-ON: JP's 64-ch hardware soak.**
- [x] **Capture-process split, phase 2: supervision + mid-take reattach** — DONE 2026-06-12 (code). GUI quit leaves a rolling take recording (Quit verb refused mid-take by the daemon); restarted GUI attach-first reattaches and adopts the take; watchdog reports death once, loud mid-take. End-to-end tested against the real binary (`CaptureSupervisorTests`). **Field validation rides the same 64-ch soak as 1d.**
- [ ] **Console link: verify against a real X32/M32** (S) — `ConsoleLinkTests` pins every message to the public X32 OSC protocol, but the routing-enum indices (CARD1-8 = 16) and `/headamp` reply format need one confirmation pass on hardware before relying on it at a gig. Also decide the head-amp index mapping for AES50-sourced channels (currently assumes head-amp N = strip N, i.e. local preamps).
- [ ] **Console profiles: wire the large-format desks** (L) — the `ConsoleProfile` architecture (2026-06-10 ADR) makes consoles pluggable; X32 is the reference. To give DiGiCo / Yamaha / SSL / A&H over-the-wire control (beyond "use the console's native VSC") needs: a **second transport** for non-OSC desks (Yamaha **SCP over TCP**, A&H **MIDI/TCP**), each desk's repatch + gain command set, and **hardware to verify**. Decide per console whether to trigger the desk's native VSC mode / recall a scene vs. per-input repatch. Scope each as its own mini-project with its own test plan; don't fake repatch for a desk we can't talk to.
- [x] **Console link: timeout on a partial routing-query reply** (DONE 2026-06-14: ConsoleLink is a juce::Timer; ~1.2-1.5s watchdog aborts cleanly on a lost reply, opGen invalidates stale timers)
  <sub>(original note retained in git history)</sub>
- [ ] **Pre-flight: clock-source check** (S) — surface the device's clock source (internal vs word/AES50/MADI) in the checklist; JUCE doesn't expose it portably, so this needs a CoreAudio property read.
- [ ] **Expand audio-thread test harness, round 8** (M) — `Source/Tests/AudioCallbackTests.cpp` now covers monitor-bus routing, master gain/mute, solo isolation, hard-pan L/R, stereo-pair summing, recorder write path, pre-roll history backfill, BWF bext metadata, marker drop during record, stream-bus output sum, loop-region playback wrap, punch-record arm mapping and equal-power crossfade across overlapping clips, via the `recordTestSession` + `fillPlaybackBuffer` playback feed. **Remaining gaps / ideas**: sample-rate-mismatch playback resample (N/A — player doesn't resample by design). Position-windowed punch entry/exit lives in `MainComponent::servicePunch` (UI timer) — not reachable from the headless engine harness.
- [ ] **Auto-arm-on-input-detect mode** (M) — optional setting where a strip arms itself when persistent signal is detected (useful for first-time pre-show configuration).
- [ ] **Extend accessibility across the UI** (L, in progress) — `PlaceholderView` set the baseline (title/description + VoiceOver announcement + focusable CTA). **Done (each headless-tested):** `ChannelStrip` (strip named after channel; R/I/M/S + gain/pan/routing titled), `TransportBar` (6 icon buttons + focus group), `SetlistBar` (cue arrows/combo/buttons), `EditToolsBar` (5 raw-Component tools → button-role handler + keyboard Return/Space + titles), `MasterStrip` (gain/mute/mono-stereo/output). **Remaining — clean control-level (same pattern):** EditPage zoom +/- buttons. **Remaining — bigger (custom handlers):** `PatchMatrix` as an accessible routing *table* (per-cell `AccessibilityCellInterface` + keyboard grid nav), live meter values via `AccessibilityValueInterface`, and the EDIT clip lanes. See the accessibility rule in `coding-standards.md`. Note: live VoiceOver verification (Cmd+F5) still needed — tests assert names are set, not what's spoken.

- [ ] **Field soak: throughput ceiling + RF64 on real hardware** (S, recurring) — headless tests now prove 64-ch write integrity (0 missed) + the RF64 split policy, but the real >4 GiB single-file RF64 take and a 96–128 ch @ 96k soak under real disk load need a rig. Recipe in `FIELD-TEST.md` (*Throughput + RF64 — field soak*). **Verification is now turnkey:** `tools/verify_take.sh [session]` checks split-files / full-length open / RF64+ds64 header / `missedSamples:0` / sha256-manifest match in one pass (exits non-zero on any problem). Only the physical record + DAW-open + hard-kill-survivor steps remain human/hardware. Run before relying on either in production.

### Explicit non-goals (do not implement)

- [ ] ~~Per-track plugin slots / AU / VST hosting~~ — explicitly rejected. See `decisions.md` *No plugin hosting*. Recorded here so future contributors don't relitigate.

## Recently Completed

### 2026-06-16 — EDIT waveform/ruler, flat design, crash + About fixes, design-system follow-through
- [x] **EDIT time-ruler tracks horizontal scroll** (S) — the fixed-width ruler now subtracts the wave viewport's `getViewPositionX()` from its time→x map, so ticks / playhead / edit-cursor / markers stay glued to the audio when zoomed in and scrolled (they used to drift right by exactly the scroll amount). The inverse map (marker hit-test / shift-drag punch) follows. Tick loop starts at the first scrolled-in index. Locked by `EditRulerScrollTests`. (`a612bc2`)
- [x] **Pro Tools-style EDIT waveform** (M) — each clip is a light channel-coloured block with the waveform drawn DARK on top at honest levels (gentle 1.5× auto-gain cap, no over-amplified hiss); replaced the always-on forge-heat "barcode". Clip gain just SCALES the waveform (no gain line; handle on hover). Live-capture envelope stays orange (recording = STATE), dims to the channel colour on stop. See CHANGELOG.
- [x] **Continue a take + punch anywhere** (M) — STOP parks the transport at the take end so RECORD resumes by appending a `Track_NN_partXX` continuation (stitched by `ConcatReader`); the live waveform now builds WHILE continuing/punching (self-armed per row each tick). Punch-in works on multi-part takes (whole take flattened via concat reader). Fixed the punch drawing at the take END instead of the cursor, and the post-stop waveform not refreshing without a mouse move.
- [x] **FLAT design — every surface solid, no gradients** (M) — `verticalGradient` returns a degenerate solid; every direct gradient + glossy sheen converted to a solid fill. Convey depth with `lift`/`sink` + 1px edges; bright orange reserved for STATE. See CHANGELOG + design.md.
- [x] **Design-system audit follow-through** (S) — opacity fully tokenised (`alpha::soft/half/strong`; a raw `withAlpha` float now FAILS the gate), spacing ratchet added (raw-int `reduced()` can't grow past 169), mono type scale (`type::monoStamp/monoCounter`). `design_audit.sh` now 7 rules, CLEAN.
- [x] **Crash on relaunch after unclean shutdown** (S) — `SessionRecoveryDialog`'s descending sort returned `!less-than` (invalid strict-weak-ordering) → hardened `std::sort` SIGABRT'd with equal-sized recoverable sessions, exactly when recovery is needed. Comparator now swaps operands; `SessionRecoverySortTests` locks it.
- [x] **Cmd+A selection shows immediately in EDIT** (S) — select-all / clear-selection now repaint the EDIT rows right away (the highlight used to wait for a mouse move; the mixer strips already did this).
- [x] **About dialog © + forge icon** (S) — `©` / `×` mojibake fixed with `String::fromUTF8`; the About box switched from `NoIcon` to `InfoIcon` so the forge-mark badge stamps on it like the other prompts.
- [x] **Docs sweep** (S) — README / CLAUDE / design.md / architecture / coding-standards / FIELD-TEST + component docs synced for flat design, the PT waveform, continue/punch, and the tightened gate; stale gradient / `setHeatWaveFill` language removed.

### 2026-06-14 (later) — punch-in recording + cold-load parallel scan + EDIT fixes
Historical implementation note: the 2026-06-14 punch limitations below were superseded by the 2026-09-24 punch/recovery work; use [decisions.md](decisions.md) and [testing.md](testing.md) for the current contract.
- [x] **Punch-in recording** (L) — record into a region and **keep the audio before the punch-in and after the punch-out**, replacing only the punched middle. Capture-safe by design: the real-time recorder is unchanged (records a clean fresh `Track_NN`), the existing take is stashed to a sidecar before the writer truncates, and on stop an **offline splice** (`Source/Audio/PunchSplice.h`) rebuilds `base[0,punchIn) + newTake + base[after]` via temp + atomic swap — a failure reverts to the pre-punch take, never corrupts it. **Every copy is spliced** (primary + backup + each mirror) so all drives stay byte-identical (JP decision); the splice runs after `closeWriters()` but before the async SHA thread, so the session report's length + SHA describe the spliced file with no JSON surgery. Multi-part (auto-split) bases are refused. Tested: `PunchSpliceTests` (5) + `PunchRecordTests` (2 — on-disk before+new+after, report length+SHA match). 252/0. **Trigger (2026-06-14 follow-up):** the **normal RECORD button** now continues into a loaded session — `onRecordClicked` punches at the edit cursor / appends at the end instead of always spinning up a new session (the original complaint: "can't continue recording in an existing file"). PUNCH mode + loop region is the second, position-windowed path. **Deferred:** pre-roll monitoring of the existing track; a new empty track armed during a continue lands at 0 (no base to offset); "redo from scratch" = New Session.
- [x] **Waveforms no longer vanish when recording other tracks** (S) — arming + rolling kept only the armed rows on the live envelope; the rest keep their existing waveform.
- [x] **Faster cold session LOAD** (M) — waveform cache sharded across 4 parallel scan threads (`Track_NN % 4`); ~up to 4× faster first-paint on an un-cached multitrack session. `WaveCache.wfm` rev 3 (one section per shard).
- [x] **Instant waveform on record-stop** (S) — the live capture envelope is held as a provisional waveform until the real thumbnail scans in.
- [x] **EDIT selection readout legible + New Session dialog overlap/badge + BigClock crisp** (S) — see CHANGELOG.

### 2026-06-14 — mixer density + view modes + click-drag faders + design re-tone + audit fixes + crash fix
- [x] **Compact channel strips + GRID view** (M) — per-preset floor/ceil widths (XS 48/78, S 58/100, M 70/120, L 150/280; targetPerPage 24/16/12/8), Pro-Tools-tight fader cluster (dB ruler + 30px fader + 16/26px meter centred, name room preserved), inter-strip gap trimmed to 4px. New toolbar **GRID** toggle shows 24 faders as a 12-col × 2-row table (vertical scroll), persisted in appProps. L preset shows the full channel name at 8/page.
- [x] **Faders are click-drag-only** (S) — channel/VCA/bus/master faders ignore the scroll wheel (`FineFader::mouseWheelMove` propagates to parent) and the cap snaps to the pointer (`setSliderSnapsToMousePosition(true)`); no more accidental trackpad nudges.
- [x] **EDIT double-click to create an empty track** (S) — single-click no longer spawns a track; clip-gain cap enlarged + machined for grab accuracy.
- [x] **Playback routing by `Track_NN` index** (M) — `SessionPlayer::loadSession` maps files to strips by filename index (not load order) and fills gaps with silent tracks, so an imported stereo file lands on its own stereo strip instead of two mono strips. Regression test added.
- [x] **Design re-tone: orange means STATE, not chrome** (M) — `meterHot`/bright orange reserved for live signal; chrome routed through ember-subdued `structuralForge()`. design_audit.sh CI gate stays CLEAN (zero token violations). ADR in `decisions.md`.
- [x] **App-wide ZynForge LookAndFeel** (S) — `setDefaultLookAndFeel` in MainComponent ctor (reset in dtor) so every AlertWindow prompt carries the forge-mark badge + correct typeface; prompts stay neutral grey. ADR in `decisions.md`.
- [x] **New app icon + splash** (S) — RECORDING mark baked into `.icns` (needs full `rm -rf build` reconfigure since juceaide builds the icon at CMake configure time).
- [x] **Audit engineering fixes** (M) — ConsoleLink routing-query timeout (juce::Timer watchdog), cross-thread `TrackState::name` SpinLock, New-Session-means-empty `stripCount` reset, EditPage god-class split (`EditTrackRow.h` carries `TrackRow` + `TimelineMapper`, EditPage.cpp now ~869 lines).
- [x] **SIGABRT crash fix** (S) — `LedMeter::paint` produced a negative-width bar area at compact meter widths (16px mono / 26px stereo); labels now auto-drop below 30px so the bar never goes negative. Root-caused from the compact-fader change.
- [x] **Field-test checklist** (S) — `FIELD-TEST-AUDIT.md` (RF64 >4GiB, throughput soak, real X32/M32 link incl. new timeout, native-stereo routing regression, mixer UI, faders/prompts/identity, dashboard/pre-flight).

### 2026-06-10 (night) — capture-split Phase 0 + partXX de-flake + console-profile refactor + EDIT playhead
- [x] **Capture-split Phase 0 (first increment)** (M) — canonical `EngineStatus` boundary + `captureStatus()` + JSON round-trip; companion `/state.json` migrated onto it. `EngineStatusTests`.
- [x] **De-flaked `session.report.json` partXX enumeration** (S) — per-shard drain lock; was 2/30, now 0/50 + 0/25. Latent production race in stopRecording's flush too.
- [x] **Console link is profile-based** (L) — pluggable `ConsoleProfile` per console family; X32 reference + native-VSC profiles for DiGiCo/Yamaha/SSL/A&H; connect-dialog picker. ADR in `decisions.md`.
- [x] **EDIT ruler/lane playhead alignment** (S) — shared inset-aware mapping helpers; the two playheads now line up at any zoom.

### 2026-06-10 (later) — stereo-import fidelity + master-strip fix + debug pass
- [x] **Imported stereo file behaves as ONE stereo track everywhere** (M) — pan spread hard-L/R on import; pairing persisted to `session_mix.json` on import (survives reopen, no re-split); Meterbridge collapses to one stereo meter; *Export individual tracks* lists one "(stereo)" row; export/bounce writes one interleaved stereo file (`TrackExporter::exportStereoPair` + `AudioEngine::bounceStereoPairToWav`). Storage stays mono-per-channel by design. `StereoExportTests` + a bounce-pair case in `AudioCallbackTests`.
- [x] **Master fader value box no longer overlaps the etched "ZYNFORGE" mark** (S) — `MasterStrip::resized()` reserves the bottom mark band (shared `kMarkBandH`).
- [x] **Debug pass on the new code** (S) — fixed a real ConsoleLink reconnect bug (`DatagramSocket::shutdown()` invalidates the handle; now recreated per connect) + guarded a test null-deref that SIGSEGV'd the suite (surfaced by the new crash telemetry on next launch). Suite 198 → 225 groups across the day, all green.

### 2026-06-10 — "advanced + better results" feature run (CI, pre-flight, QC, songs, crash telemetry, console link)
- [x] **GitHub Actions CI** (S) — macos-14 build + full headless suite on every push/PR to main; test report uploads as an artifact; JUCE FetchContent cached. (`bd909d2`)
- [x] **Measured pre-flight checklist** (M) — disk write speed measured against armed-config demand (1.5× margin), mirror drives verified mounted *and writable*, live CPU callback load, session-vs-device SR mismatch, signal presence on armed inputs. `Source/Audio/PreflightProbes.h` + `PreflightTests`. (`aeaa51f`)
- [x] **Post-show QC report** (M) — per-track peak / LUFS-I / clipping events with timecode / noise floor; sortable dialog + text report in `Export Files/`; reads `missedSamples` from the integrity manifest. `QcAnalyzer.h` + `QcReportDialog.h` + `QcAnalyzerTests`. (`f1ccef4`)
- [x] **Detect songs → markers** (M) — multi-track quorum envelope scan (≥ 2 tracks active at once = music, so crowd noise on ambient mics doesn't fool it); drops "Song N" markers. `SongDetector.h` + `SongDetectorTests`. (`ebaa8dc`)
- [x] **Crash telemetry on launch** (S) — new `Zynforge*.ips` since last run surfaces a notice with summary + Copy details + Reveal in Finder. `CrashReportScan.h` + `CrashScanTests`. (`f0be9a6`)
- [x] **X32/M32 console link** (L) — soundcheck ⇄ stage repatch (query-and-stash, never assumes the show patch) + head-amp gain capture/restore persisted in the session's `console_state.json`; full state machine unit-tested through a transport seam. (`06a7d48`)
- [x] **Capture-process split ADR** — phased design (boundary hygiene → daemon → reattach) recorded in `decisions.md`; phases in Backlog. Suite grew 198 → 220 groups across the run, all green.

### 2026-06-09 (evening) — memory-efficiency pass on the offline paths
- [x] **Windowed offline renders** (M) — bounce stems / bounce stereo mix / Consolidate no longer materialise the arrangement in RAM (was one flat buffer per track ≈ 2 GB for a 3-hour mono track, plus a full-length stereo buffer for the mix; capped at 2³¹ samples). New windowed core in `AudioEngineClips.cpp` (`forEachArrangementWindow` / `forEachStereoMixWindow`, 64k-sample windows = a multiple of the 512-sample automation step, so output is sample-identical) + streaming `bounceTrackArrangementToWav` / `bounceStereoMixToWav` used by File ▸ Bounce; `consolidateRange` streams only the selected range. `renderTrackArrangement` / `renderStereoMix` remain as buffer-returning wrappers over the same core (tests unchanged, 198/0).
- [x] **Transient-cache build streams** (S) — `TransientDetector::detectInFile` read up to 30 min into one buffer (~345 MB/track at 48k); now overlapped ~60 s chunks (~12 MB) with cross-chunk refractory dedupe.
- [x] **`SessionPlayer::extraReaders` pruned** (S) — cross-track/consolidate readers no longer accumulate until session close; unreferenced ones are dropped on every `setTrackClips` (destroyed outside `clipsLock` so the reader-thread unregister never stalls the audio thread's try-lock).

### 2026-06-09 — de-flake + hardware verification of the report/idle-CPU/readout plan
- [x] **De-flaked the volume-automation playback test** (S) — `AudioCallbackTests.cpp` "Volume automation attenuates the playback output by position" flaked ~1-in-3 with no code fault. Root cause: the player reads through a `BufferingAudioReader` that buffers a window around the *current* position on a background thread; the test warmed the buffer at 0, seeked to 40000 for the quiet tail, then seeked **back** to 0 — by then the window had moved, so the loud-head read sometimes returned silence and `high > 0.20` flaked. Reordered: measure the loud head first while warm at 0, then warm the tail before sampling the quiet point. **6 consecutive full-suite runs clean (198 groups, 0 failures).** Test-only. (`31a2a84`)
- [x] **Hardware-verified the 2026-06-04 report/idle-CPU/readout plan (`6e4f6fe`)** (S) — the plan (post-record CPU burst, idle FFT-of-silence, live REC readout) was already implemented; this session confirmed it on the rig:
  - **Fix 1 (report-on-stop + sha flip):** the real 6 h 15 m / 2-track / 4.3 GB **RF64 soak** `session.report.json` shows `sha256Pending:false`, both SHA-256 digests filled, `missedSamples:0` — exactly the large-take case that originally produced no report.
  - **Fix 2 (idle-CPU spectrum gating):** app with the 2-track session loaded held a steady **~5–7% CPU** (vs the ~45% pre-fix baseline). MiniSpectrum silence-gate + ChannelStrip change-only labels confirmed in the shipped binary.
  - **Fix 3 (live REC dashboard):** getters / `setDeviceInfo` / `kHz · smp` header / `AUDIO` callback-load row all confirmed shipped + unit-tested. **Live on-screen check still pending** — moved to Current Priorities.
- [x] **Build clean + full suite 198/0 (ran 6×)**, app launches/runs stably, graceful quit, CoreAudio healthy, no crash logs. Stale plan file `pure-jumping-milner.md` deleted.

### 2026-06-08 (afternoon) — companion fixes, autosave/backup, hash speedup, test isolation, AAF phase 1
- [x] **Companion server fixed end-to-end** — two stacked bugs found via the user's browser test: (1) **menu item was dead code** — "Start companion server on :9000…" used id 270, which sits inside the `menuItemSelected` dispatch range `261..289`, so clicks were routed to the template handler and the companion code never ran. Moved to id 950 (and the Auto-Save item, same latent trap at 283, to 951); `MenuDispatchTests` now fails if a marquee static item's id lands in a dispatch range. (2) **SIGPIPE kill** — once it started, the first browser hit killed the app (signal 13, no crash report): the server wrote to a client socket the browser had closed. Fixed with `std::signal(SIGPIPE, SIG_IGN)` at startup (`Main.cpp`). Companion wiring is also now fully tested (`CompanionServerTests`: token gate + page token-threading + `/state.json` reflects engine + `/cmd` mutates engine + `/stream.wav` serves WAV). (`6e8aea1`, `a81f106`)
- [x] **Auto-save + full backup-session** (M) — Session ▸ Auto-Save & Backup… (Off/1/2/5/10/15 min, default 5). Periodically writes the session AND drops a complete restorable **backup session** (`Session File Backups/<Name>_<stamp>/` with `.zfproj`+`session_mix.json`+`session_settings.json`+`markers.json`, NOT the audio), pruned to 10. Originally gated on undo count; the 2026-08-18 remediation deliberately saves every interval because record/routing/cue/import changes can bypass undo. `Source/Audio/SessionBackup.h` (headless-tested). (`2bbb8a1`, `89a27cc`)
- [x] **Post-stop hashing ~100× faster** (S) — hardware `CC_SHA256` (`Source/Audio/FastHash.h`) + parallel-per-file + utility QoS. 4.31 GB hashed in ~2.8 s vs ~480 s for the pair before; digests byte-identical to `shasum`. (`c728787`)
- [x] **Test-harness isolation fix** (S) — the in-binary tests were persisting throwaway temp-session paths into the user's REAL `.settings` (`activeSessionDir`/`recentSession_*`), making the app come up on a deleted scratch session (and a post-launch ⌘S fall through to Save-As). Test-mode engines now use a throwaway `zynforge-test.settings` in temp; launch guard ignores temp/non-existent session dirs; recent list filters them. (`51441a2`, `d9f68c4`)
- [x] **AAF export — phases 1, 2a, 2b** (L, in progress) — the full **verifiable** foundation is built + round-trip-tested: MS-CFB container (`CompoundFile.h`, `1f5193c`); object-model primitives — AUID, MobID, storedForm, value encoders, `properties`-stream codec (`Aaf/AafTypes.h`, `Aaf/AafProperties.h`, `5c6ecfc`); object-graph→CFB assembler (`Aaf/AafObject.h`, `303dfb4`). **Blocked for the last mile (phase 2c):** the real AAF composition graph (Header/ContentStorage/Mobs/Slots/Sequence/SourceClip/Descriptor) needs the SMPTE class/property AUID registry + in-file **meta-dictionary** byte-correct, which can't be reconstructed reliably without a **reference `.aaf`** (a Pro Tools export) — and there's no pyaaf2/SDK/DAW reachable from this machine to validate against. ADR in `decisions.md`. Next action is JP's: drop one sample `.aaf` in the repo.
- [x] **Field-soak tooling** — `tools/verify_take.sh` (turnkey RF64/integrity check), `tools/soak_monitor.sh` (unattended CPU/RAM/RF64 watch), `tools/auto_stop.sh` (clean stop via companion). (`748ebfe`, `d574217`, `b700a1c`)

### 2026-06-08 — RF64 / 6 h+ stability field soak PASSED
- [x] **>4 GiB single-file RF64 + multi-hour stability soak** (field) — real overnight capture (session "test rf64", 2 tracks, 48 k/32-float, 6 h 15 m). Both files crossed 4 GiB and promoted to **RF64 + ds64**, single continuous file (no `_partNN`), open at full length (22473.61 s, byte-identical). `missedSamples: 0`, sha256 manifest matches on-disk (verified via `tools/verify_take.sh`). Stability: **0 crashes**, RAM flat ~124–131 MB over the whole run (no leak), CPU steady. The remaining sub-item (96–128 ch @ 96k throughput soak) and the in-DAW open are still open. Note: post-stop sha256 took ~8 min for 8.6 GB at background QoS — flagged for the hash-speedup change.

### 2026-06-08 — Green-bucket + companion-security pass
- [x] **Finish splitting `MainComponent.cpp`** (M) — the ctor (685), dtor, and `rebuildStrips` (352) moved verbatim into a new `MainComponentInit.cpp` (a clean cut — no file-local statics/anon-namespace to untangle, so no member-init refactor was actually needed). `MainComponent.cpp` 1837 → 718 lines. Build clean, 183 groups pass, GUI constructs + lays out strips without crash. (this commit)
- [x] **EDIT zoom-button accessibility** (S) — the four `V+/V-/H+/H-` zoom buttons now carry spoken titles (Vertical/Horizontal zoom in/out) + tooltip help text; headless test builds EditPage in engine test mode. AutomationToolbar accessibility was already done (stale entry). (`bcff48a`)
- [x] **Audio-thread harness round 8** (M) — two new headless tests: automation WRITE thinning (60 Hz fader stream collapses to the requested spacing, monotonic, in-range) and equal-power crossfade across two overlapping clips (renderTrackArrangement sums to ~V at the edges, ~√2·V at the seam, no dropout). SR-mismatch resample is N/A (player doesn't resample by design; guard reads the live device so it's not headless-reachable). (`9e7df2b`)
- [x] **Audio-stream encryption — resolved** (M) — not a new cipher: `/stream.wav` inherits the loopback + token + tunnel-TLS architecture. The real gap was the served page not threading the token onto `/state.json`, `/cmd`, `/stream.wav` (client 401'd against its own server); fixed + locked by `CompanionServerTests.cpp`. See `decisions.md` *Audio-stream confidentiality*.

### 2026-06-07 — Control surfaces + capture-core + design-system pass
- [x] **Headless menu-dispatch test net** (M) — instead of extracting a free menu model, `MainComponent` is now test-constructible (`s_testConstruct` gates the ctor's timers / deferred dialogs / `setMacMainMenu`); `MenuDispatchTests.cpp` walks `getMenuForIndex(0..4)` recursively and asserts no id is reused and none falls in the per-track-export dispatch range. Would have caught both the id-250 and id-130 collisions. (`7670d96`)
- [x] **MIDI control surfaces — full MCU** (L) — bidirectional Mackie/FaderPort: faders↔gain, mute/solo/arm + LEDs, V-pot pan + rings, meters, scribble names, bank/channel paging, **master fader, jog-wheel scrub, 7-seg time display**. Pure helpers headless-tested (`McuProtocol` + `MidiControlSurface`). OSC removed in favour of the Control Surfaces hub. (`96dc69c` + earlier)
- [x] **Report-on-stop reliability + idle CPU + live REC readout** (M) — `session.report.json` now written synchronously on stop with low-priority background sha256; per-strip spectra idle-gate; prominent in-REC audio-load/buffer/SR/disk readout. (`6e4f6fe`)
- [x] **Design system to 10/10** (M) — full token sweep (0 raw colours/fonts/uncatalogued alphas outside the theme), Toast gained a red `Error` variant, `design.md` gained a Component Reference with state×variant matrices. (`9a75bab`, `3fcd789`)

### 2026-06-04 — EDIT Pro Tools-parity pass + undo/keyboard fixes
- [x] **Mixer undo** (M) — fader/pan/mute/solo/rename/recolour/routing are now undoable via a coalesced 10 Hz poll (`pollMixerUndo`) that records one `MixerSnapshotAction` once a change settles (~300 ms); recording is excluded; `editUndo` flushes any pending change first. Resolves the priority raised earlier the same day.
- [x] **Keyboard reliability** (S) — Cmd+Z/Cmd+Shift+Z/Cmd+R/Cmd+X/C/V/Cmd+E now match on key code (not `getTextCharacter` under Cmd, which silently broke Cmd+Z); undo/redo handled early. Full `keyPressed` audit done.
- [x] **Delete confirmation + result-code fix** (S) — Delete on a clip/range pops a "Delete recording?" confirm; fixed the AlertWindow first-button = id 1 (not 0) inversion that made confirm a no-op (also in `removeLastCapture`).
- [x] **PT-parity edit features** (L) — **Strip Silence** (slider settings box: threshold/min-silence/min-clip/pad; engine `stripSilence`), **Heal Separation** (Cmd+H; `healSeparationAt/Range`), **Consolidate** (range + per-clip; `consolidateRange`), **clip-gain corner fader** (drag to ride, Alt-click resets to 0 dB, waveform scales with gain), **Zoom to Selection** (E; `EditPage::zoomToSamples`), **numeric selection readout** in the ruler, **clip menu** Rename/Consolidate (engine `setClipName`). All undoable.
- [x] **Export "Export failed" fix** (S) — `exportTracksTo` reads from `Audio Files/` (was the session root).

### 2026-06-04 — EDIT-page overhaul + menu/persistence/launch bug-fix pass
- [x] **Frozen greyed-out menus — root cause** (S) — `MainComponent` is the macOS `MenuBarModel` but never called `menuItemsChanged()`, so the native menu cached its enabled states from the empty launch state forever (Undo/Redo, all of Edit, Track, Export stayed grey even after a session loaded / edits were made / strips selected). New `refreshMenuStateIfChanged()` polls a signature of every menu-gating condition from the 10 Hz timer and refreshes on change. **This was the "nothing works since day 1" bug.**
- [x] **Empty app on launch** (M) — the app restored the active-session *dir* (for Save) but never loaded its *content*, so it came up with 0 channels and everything that needs tracks/a loaded player was disabled. New `openSessionFolder()` (canonical full open) + auto-reopen of the last session in `showStartupWelcome` + a "size the mixer from loaded audio when there's no `session_mix.json`" recovery fallback. Fixed the incomplete Welcome `onOpen` (was `loadSession` only).
- [x] **"Export failed"** (S) — `exportTracksTo` searched the session root for `Track_*.wav`; recordings live in `Audio Files/`. Now searches the subfolder (legacy root fallback). Fixed both Export All + Export Individual.
- [x] **Aux sends leaked across sessions** (S) — sends were in global `appProps` keyed by index; now per-session in `session_mix.json` (`setTrackSend` no longer writes appProps; loader no longer reads them). Verified: 139 test groups, 0 failures.
- [x] **EDIT clips render as DAW region blocks** (M) — each clip is a bordered block with a name-header bar and **its own waveform** (mapped to the clip's file region, so move/slip-trim show the right audio). Removed the yellow clip-start cut-flags; gap-masking; continuous thumbnail kept only as the no-clips fallback.
- [x] **EDIT: pinned header on horizontal scroll** (M) — the row header (swatch/name/R-I-S-M/VIEW/meter/routing) used to scroll off at zoom>1. Now floats pinned via `paintHeader(g, headerOriginX())` + a `ScrollViewport` that re-pins on scroll; mouse gates routed through `inWavePane/inSwatch/inNameZone`.
- [x] **EDIT: markers lane, snap-on-drag, timeline grid** (M) — markers lane draws real markers (was 6 fake ticks + literal "markers"); Snap now applies to clip Move + trim drags (was split-at-playhead only); faint 1-2-5s grid behind the clips.
- [x] **EDIT: PT tool keys + merged cursor + reliable Delete + slim meter** (M) — single-key tools `S/T/R/G/F/B`, `Cmd+E` Separate; stopped-transport merges the playhead + edit cursor into one line; `switchView` grabs keyboard focus so Delete/tool keys arrive; header meter slimmed 80→22 px.
- [x] **Menu split: Edit vs Track** (S) — Edit = timeline/audio editing only; new **Track** menu for channel/strip management (cut/copy/paste/delete strips, solo, batch rename/colour, selection). Menu bar now `File · Edit · Track · Session · Help`.
- [x] **Channels default to neutral grey + gradient colour picker** (S) — new strips are grey (`brand::stripDefaultGrey`) not the per-index personality wash; `StripColourPicker` is a hue×shade gradient with the original pinned as swatch 0 + an OK button; "Custom…" selector removed.

### 2026-06-03
- [x] **Audio-thread test harness — round 7 (stream bus, loop wrap, punch record)** (M) — 3 new tests closing the last round-4 gaps: stream-bus output sum + drop-out; loop-region playback wrap (stays in-window, wraps backward, keeps sounding); punch-record arm mapping (only punch-armed tracks reach disk). The punch test caught a real bug: `setTrackPunchArmed` wiped lower tracks' punch-arms when growing the vector — fixed to preserve existing flags. Total tests 128 → 131, 0 failures. See `CHANGELOG.md`.
- [x] **Audio-thread test harness — round 6 (playback feed)** (M) — closed the round-4 gaps that needed a loaded `playerScratch` feed. New `recordTestSession()` + `fillPlaybackBuffer()` helpers record real `Track_NN.wav` files via the capture path, then drive deterministic playback through the callback. 5 new tests: session playback reaches the monitor sum; VCA gain attenuates playback on the monitor sum + on a routed hardware output; volume automation attenuates by playhead position; aux send routes playback through a bus track to its output. Total tests 123 → 128, 0 failures. See `CHANGELOG.md`.

### 2026-05-25
- [x] **Auto-split on WAV/AIFF/FLAC chunk-size ceiling** (M) — new `Track_NN_part02.<ext>` rollover when a writer approaches its format's chunk-size ceiling (3.9 GiB WAV/FLAC, 1.9 GiB AIFF). Both primary and backup writers roll independently. ADR in `decisions.md` explains why auto-split over RF64 promotion. Test count 77 → 79. See `CHANGELOG.md`.
- [x] **Audio-thread test harness — round 5 (markers, clip latch, output mute)** (M) — marker drop during record (engine entry point), no-context returns -1, sequential drops auto-increment; master clip latch sets at peak ≥ 0.999, stays sticky across blocks, clears via direct atomic store; `outputMuted` round-trip per strip. Total tests 71 → 77. See `CHANGELOG.md`.
- [x] **Audio-thread test harness — round 4 (pre-roll + BWF metadata)** (M) — pre-roll history backfill round-trip (low-amp pre-record segment lands at the front of the WAV, high-amp live segment lands at the tail); pre-roll = 0 baseline; BWF `bext` chunk metadata round-trip (originator, origination date / time / description). Total tests 68 → 71. See `CHANGELOG.md`.
- [x] **Audio-thread test harness — round 3 (recorder write path)** (M) — 6 new tests drive the IO callback while recording into a temp dir, then read `Track_NN.wav` back and assert length + content + `session.report.json`. Total tests 62 → 68, 0 failures. See `CHANGELOG.md`.
- [x] **Audio-thread test harness — round 2 (9 more tests)** (M) — solo isolation (incl. solo-overrides-mute), VCA mute/solo gating, VCA group state round-trip, click engine follows monitor bus, hard-pan L/R, stereo-pair summing. Total tests 53 → 62, 0 failures. Surfaced an engine design note: VCA *gain* applies only on the per-strip output-routing path (not monitor sum). See `CHANGELOG.md`.
- [x] **Audio-thread test harness — first 8 tests** (M) — new `AudioCallbackTests.cpp` drives `audioDeviceIOCallbackWithContext` headlessly with synthetic buffers. Covers monitor-bus routing (including the just-shipped `setMasterOutputs` fix), master gain/mute, per-track mute, silence invariants. New `AudioEngine::prepareForTests(sr, blockSize)` lets tests set up scratch buffers without a real device. Test count 45 → 53. See `CHANGELOG.md`.
- [x] **Configurable monitor bus outputs** (M) — real-time click, NDI transmit, and Companion stream now route through `masterOutL` / `masterOutR` instead of hardcoded 0+1. New Monitor Bus card in the Audio Device dialog with L + R pickers; stale MON tooltip fixed. See `CHANGELOG.md`.
- [x] **Per-session workspace layouts auto-save** (M) — view / strip width / VCA-panel visibility / EDIT zoom now write into `.zfproj` on every change. New `saveUILayoutToActiveSession` + `EditPage::onZoomChanged` wiring. See `CHANGELOG.md`.
- [x] **Default session template** (S) — File ▸ Templates ▸ Set default template; the starred `.zftemplate` is auto-applied after every File ▸ New Session. See `CHANGELOG.md`.
- [x] **Stereo VCA / Edit Group persistence fix** (S) — `setTrackVcaGroup` / `setTrackEditGroup` now propagate to the R half of stereo pairs so assignments survive relaunch. Menu labels read "(L+R)" on stereo strips. See `CHANGELOG.md`.
- [x] **MainComponent split, parts 5 + 6 (tools + multi-selection)** (M) — extracted 467-line `MainComponentTools.cpp` (click track, punch, noise, soundcheck report, session properties) and 306-line `MainComponentStrips.cpp` (multi-selection ops). MainComponent.cpp down to 1590 lines (5522 → 1590 across the split day, -71 %). See `CHANGELOG.md`.
- [x] **Closed stale "crash recovery dialog on launch" priority** (S) — `offerSessionRecovery` + `SessionRecoveryDialog` already implement this; row removed from priorities.

### 2026-05-24
- [x] **MainComponent split, part 4 (help / onboarding)** (M) — extracted 343-line `MainComponentHelp.cpp`; MainComponent.cpp down to 2335 lines. See `CHANGELOG.md`.
- [x] **Keyboard automation-point navigation in EDIT** (S) — Left/Right walks focused point, Up/Down nudges value, Delete removes; undo-wrapped; focus ring in paint. See `CHANGELOG.md`.
- [x] **Marker keyboard shortcuts (`Cmd+1..9`)** (S) — was already implemented in `MainComponentKeys.cpp`; closed stale backlog row. Pro Tools-style Memory Location recall (zoom + visibleTracks) carries through.
- [x] **Tooltip pass on EditPage TrackRow + 4 component docs + alpha catalog + timer change-detection + spacing token sweep** (M) — round-2 audit punch list. See `CHANGELOG.md`.
- [x] **Automation phase 6 -- drag-handle continuous curve editing** (M) — new `AutomationPoint::tension` field, curve-aware lane rendering, draggable midpoint handles, `setAutomationTensionAt`, legacy ExpUp/ExpDown auto-mapped on load. Resolves the phase 5 deferral. See `CHANGELOG.md`.
- [x] **Automation phase 5 -- advanced write controls** (L) — Touch/Latch/Write dropdown, SUSPEND + PUNCH toggles with shift-drag range on the time ruler, WRITE point thinning, per-track Automation Safe lock with header LED, `safe`/`vTrim`/`pTrim` persisted in `.zfproj`. See `CHANGELOG.md`.

### 2026-05-23 (later in day)
- [x] **Phase 1 live-show safety pass** (M) — Record button shape distinctness, global PeakTally bar, STOP-while-recording two-tap guard, touch-target stacking at XS, brandOrange consolidation. See `CHANGELOG.md`.

### 2026-05-23
- [x] **Unified dialog chrome** (M) — extracted `Source/Theme/DialogChrome.h`; refactored 9 dialogs + `AlertWindow` LookAndFeel override.
- [x] **Motion + feedback polish** (M) — BigClock pulse, hover lifts on strips, `Toast` component, path-drawn cue arrows.
- [x] **Gradient sweep** (S) — every flat `g.fillAll(...)` replaced with `brand::verticalGradient(...)`.
- [x] **Design system audit fixes** (M) — personality saturation, `brandOrange` surfaced on the BigClock, `shadow::elev*` + `onSignal()` helpers, `h_subhead` + `h_hero` font sizes.
- [x] **Takes persistence + stable strip UUIDs + .zfproj `formatVersion=2` + reorder-during-playback modal** (M) — fixed two real data-loss bugs.

### Earlier
- *(see `CHANGELOG.md` for the full shipped history.)*
