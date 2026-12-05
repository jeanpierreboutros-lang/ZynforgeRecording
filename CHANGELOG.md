# Changelog

All notable user-facing changes to ZynForge Recording are recorded here.

The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/). Versioning targets [Semantic Versioning](https://semver.org/spec/v2.0.0.html), though the project is pre-1.0 and minor / patch boundaries are pragmatic.

## How this file is maintained

- Add new entries under `## [Unreleased]` as you ship changes.
- When cutting a release, rename the section to `## [X.Y.Z] – YYYY-MM-DD` and start a fresh `## [Unreleased]`.
- Use the categories below. If none apply, the entry probably isn't user-visible and doesn't belong here.
- Keep entries terse but specific. Link to commits or `decisions.md` ADRs when context matters.

**Categories:** `Added` · `Changed` · `Fixed` · `Removed` · `Deprecated` · `Security`.

---

## [Unreleased]

### Changed — backup and mirror drives belong to the session they were picked in, 2026-12-05
- **Drives picked before the session is made now stay with it.** The 2026-12-04 change cleared the backup and mirrors on every New Session, so drives picked with no session open (Backup & Mirror Drives has a mode for exactly that) were wiped by the next New Session, with only BACKUP OFF to show it. Now Apply in Backup & Mirror Drives (the BACKUP button, or pre-flight's Fix) records whose drives they are: the open session's, or the next session's when none is open. A new session keeps drives picked for the next session and clears drives picked for an earlier one, and the status line says "backup and mirror drives cleared -- pick this show's drives".
- **Every way a new session folder is made follows the same rule:** File ▸ New Session (dialog, Welcome, CSV, template, console), a RECORD with no session open (from the Mac, a desk or the twin), Import with no session, and Save As with no session. Before, the last three kept the last show's drives. Settings from an older build count as an earlier session's, so they are cleared once. Opening a session still keeps the drives.
- To carry the last show's drives into the next session on purpose, close the session and press Apply in Backup & Mirror Drives. See *Backup and mirror drives belong to the session they were picked in* in [decisions.md](decisions.md).

### Changed — what to know, 2026-12-05 review
- **Paste writes over what is under it**, as Duplicate already did, in one undo step; refused over a locked clip. A paste onto a recorded strip used to play both clips summed (+6 dB or a comb) in VSC and every export. To layer two takes, use two strips.
- **Link to next channel, Unlink and the PATCH ST pill refuse a strip that already has audio**, with Convert to Stereo's wording, because the next RECORD refused the take in the other layout. Add a stereo (or mono) channel for the next take instead. Strips with no audio, and a link that puts strips back on their take files' layout, still work.
- **A grouped strip follows a clip edit only where its clip lines up** with the edited one; otherwise it is left alone and the status line counts the strips skipped. Before, a 2 s clip edit could move, trim, fade or delete a grouped strip's whole-song clip.
- **The interface is never re-clocked for a monitor output.** An output that can't run at the interface's rate (an HDMI display or AirPods beside a 96 kHz interface) is left off, and the status line says so, until the rates match or another output is picked in DEVICE.
- **The capture helper rides through a device restart in place** like the app without it: up to 5 s of silence, counted as missed, instead of an ended take.
- **16-bit exports are dithered** (TPDF), from 24-bit or float takes, any rate change and every song render. 24-bit and float exports stay bit-exact.
- **Generic OSC RECORD, PLAY and SCENE need a value**, as STOP already did: sent with the token alone they are refused and the status line says so. Set every tablet button to send 1 on press.
- **Allen & Heath scene numbers include the bank**, so scene 129 and up mark the right scene. Not yet checked on a desk.
- See *The 2026-12-04 review fix round* in [decisions.md](decisions.md) for the choices behind these.

### Fixed — the 2026-12-04 review: 63 findings, 2026-12-05
A seventh whole-codebase review found 63 issues (0 critical, 6 high, 20 medium, 37 low); all are fixed, each with a test that failed first, except where only hardware can show it (see *2026-12-05 fix round* in [FIELD-TEST.md](FIELD-TEST.md)).

**Recording**
- **StereoMix.wav keeps the tracks' clock.** When the session drive paused for more than about 0.7 s, the mix dropped blocks with nothing in their place and ran early for the rest of the take. Its queue now holds 20 s; a longer pause leaves silence in its place, and the banner says `STEREO MIX HOLE` with its length.
- **A punch never makes a backup delete punch audio.** If the session drive failed a punch, the backup and mirrors deleted the punch they had recorded. Every drive now keeps its pre-punch take and archives its punch audio in Session File Backups, and a copy that kept its pre-punch take says why instead of calling it "a gap".
- Session Format & Recording applied while the last take is still being saved used to close as if it worked and change nothing. It now stays open and says to apply again once the save is done.
- A session whose strip move was cut short by a crash opens again after the session folder was moved, renamed or opened on another Mac.
- A FLAC take a crash left unfinished is counted when the session opens, and on a drive that can't be written it opens without freezing the window.

**Device and the capture helper**
- A monitor output that could not run at the interface's rate moved the interface to another rate at launch (and ended a helper take rolling on it). The interface now opens alone; see *Changed* above.
- A monitor output lost in a take that then ended as a device loss comes back after the take.
- DEVICE's Apply is greyed during a take. After a ride-through, Apply no longer saves "no output" or stops the monitor output coming back.
- The capture helper no longer ends a take on a device restart in place (Dante Virtual Soundcard reconfigured, a clock re-lock).
- A helper that died just as STOP began could leave "Stopping..." up for 10 minutes. It no longer can.
- A desk or tablet RECORD sent while the helper was still closing the last take was answered as started and recorded nothing. It is refused, and the banner says to RECORD again once the take has closed.
- **Twin:** a leader take started while the link was down is re-linked when it comes back, so the leader's STOP stops the follower. A locked follower in helper mode whose own STOP is closing answers the leader's STOP truly, not "locked".

**Playback**
- **A FLAC session on a drive that dies no longer hangs the app.** The reader looped for ever, so STOP, Open and Quit hung and only a force-quit worked. Tracks now go silent and the app keeps answering.
- With a 4096 buffer or larger, a clip starting just after a locate, PLAY from a marker or a loop wrap no longer loses its first block.
- The last strip still shows when two take files claim it.
- A single-file FLAC take over 2 GiB draws the right waveform at deep zoom.

**EDIT**
- **The crossfade handle no longer fades a grouped strip's whole clip.** A grouped strip gets the crossfade only where its own two clips make one; otherwise it is left alone and counted.
- All lanes redraw at once after undo, redo and group edits; before, other lanes kept drawing the old clips while stopped.
- During a take, the EDIT row's M, S and I work, a meter click clears its clip, and R and the routing boxes say why they wait.
- Consolidate refused by a locked clip says "A locked clip is in the range -- unlock it first", not "Consolidation failed".
- A pasted clip's waveform redraws after a punch rewrites its file.
- At fit zoom the session's end no longer hides under the scrollbar.

**Mixer and cues**
- **With the capture helper, a cue recalled while the helper closes a STOPped take holds its arms and inputs** until the save ends. They were dropped, the status line said "held -- recording", and the next take recorded the last song's arms and inputs.
- Update or + Cue while a recalled cue's inputs are held stores the held inputs, not the last song's.
- A cue recalled on a smaller prep interface no longer moves a stereo pair's saved patch.
- Clearing a clip on one meter clears it in the MIXER, the meterbridge and EDIT alike.
- Shift- or Cmd-click on a strip's background toggles it once, so multi-select sticks. A right-click on a strip or on the setlist bar opens one menu; a second menu's pick used to repeat Delete Channel or Delete cue.
- The MIXER's R pressed during a take says "Stop recording before changing record arms", as EDIT's does.

**Console, remotes and surfaces**
- Setting the Mac's clock no longer stops X32 renewals and scene markers or raises a false CONSOLE NOT ANSWERING: the link times itself with the monotonic clock.
- Desk names, Trim-Follow, and Generic colour, mute and arm go to the strip patched to that desk channel. On a smaller prep device every strip used to get desk channel 1's or 2's name.
- Refused remote commands say why: a Generic PLAY or STOP the recorder refuses, a remote RECORD during a punch's pre-roll or post-roll, a tablet arm and a Mackie ARM during a take.
- A Mackie surface that is power-cycled or replugged gets its lights, names and faders back, and its time display counts during a take.
- Every OSC panel shows the port the listener is really on, and Apply on any of them moves it.

**Sessions and backup drives**
- The Backup & Mirror Drives dialog opens once, and refuses to write the last show's drives back over a New Session made behind it.
- A red BACKUP ! from the last take's failed backup clears when a session is made or opened, or another backup folder is picked.
- Open and New Session during a session save wait it out, and during a session job refuse and say so, instead of reporting a false AUTO-SAVE FAILED (and a song export started then could render the new session into the old one's files).
- A Save As, Move or Handoff "needs a decision" question no longer holds off a take or a Quit: RECORD or Quit answers it Cancel.
- File ▸ New Session stays open with what was typed when Create is refused.
- A mirror folder on a drive that can't be written is refused when it is picked.
- "Backup off" says when a mirror still copies the takes.

**Main window, pre-flight and exports**
- A failed or stuck marker save is kept, said once in red, retried every 5 s and at quit, and its landing is said. A stuck save on one dead drive no longer stops markers saving for every other session.
- A SMART warning about the internal disk stays up when RECORD makes a new session folder there.
- Pre-flight with the open session's drive unplugged says the folder is missing and to reconnect it (it said "no session"); before the sessions folder exists, Disk free reads the drive it will be on (it said 0.0 GB in red).
- Option+Shift+1-4 stores an EDIT zoom preset on US and UK keyboards.
- "Tap STOP again" no longer throws away an error toast it covered.
- The song export status line lists every warning, not only CLIPPED. Detect Songs skips muted and zero-length clips instead of failing. The QC noise floor no longer reads -120 dBFS on takes with silent lead-ins.
- QC and Detect Songs show progress on the status line and can be cancelled from the File menu.
- The Quick Start tour names Option+R for arming the selected strips.
- Quitting with Backup & Mirror Drives open no longer leaves the panel reading the closed window's engine (found by ASan on the merge).

**Tools**
- `tools/verify_take.sh` no longer calls a take with an accented strip name an "unlisted take file" on exFAT or HFS+.

### Changed — a new session starts with no backup drive, 2026-12-04
- **New Session clears the backup and mirror drives.** They were app-wide settings, so a new session kept writing its copies to the previous show's backup drive. Every New Session path (dialog, Welcome, CSV, template, console) now starts with BACKUP OFF and no mirrors, so you pick this show's drive. Only the setting is cleared: nothing on the old drive is deleted. A refused New Session and opening an existing session keep the drives as they were. (Reworked on 2026-12-05, above: drives picked with no session open now stay with the next session.)

### Fixed — the 2026-11-24 review: 41 findings, 2026-11-24
A sixth whole-codebase review found 41 issues (0 critical, 4 high, 17 medium, 20 low); all are fixed, each with a test that failed first. See the top ADR of [decisions.md](decisions.md).
- **Skipped CoreAudio cycles (gaps in the same day's fix):** StereoMix.wav now gets the same silence as the tracks, so it no longer drifts ahead of the multitrack. A skip can no longer make a punch be discarded, and skips outside a punch's captured window are not counted against it. A driver whose buffer is bigger than asked for is no longer read as skipping every cycle.
- **SMART drive health actually works:** it was asked about the session folder, not the drive, so it never read anything. It now reads the drive while idle, never during a take, and a failing drive shows before RECORD.
- **Cues:** a cue recalled while a take is being saved holds its inputs and patches them before the next RECORD, instead of silently leaving the old inputs for the next take.
- **EDIT:** the crossfade handle makes a real crossfade (it made a level bump of up to +6 dB). A right-click no longer clears the clip selection, so Delete can't hit the wrong thing. Edge drags no longer read the disk on every mouse move. Waveforms no longer carry into another session. Clip lock protects clip gain. Locked group peers refuse fades. A pasted clip draws its own channel. Cmd-wheel zoom follows the axis. Fit-to-window sizing is right. Tool buttons and the minimap ignore right-clicks. The dim existing take is drawn per clip during a continue.
- **Playback:** clip edits during playback no longer drop blocks on every output, loop wraps no longer stutter when a clip starts just after the loop start, the Markers list stays current, and a playback read can never return audio from another position.
- **Sessions:** Save As refuses if the session drive vanished while its panel was open. Refused Save As and handoff leave no empty folders. Names starting with "~" or "." work. Autosave never touches a take that is still closing. Export Timeline CSV refuses if a take started behind its panel. A take that fails to open at load is named.
- **Capture helper:** replacing an older helper waits until it has let go, instead of failing with "another program may hold the port" and turning helper mode off (this was also an intermittent CI failure). In helper mode, a sample-rate change during STOP is applied before the next take.
- **Main window:** the clock and the sample-rate alarm keep the take's rate through a device hold. The idle TIME LEFT refreshes.
- **Network:** a twin follower still saving answers the leader with the real outcome. A desk macro sending 1.0 says it needs an integer. Named OSC markers on different buttons no longer cancel each other.
- **Mixer:** the meterbridge scrolls to reach all strips, the pan readout follows every pan change, the Add Tracks row removal is safe, and a backup folder pick never hangs the window on a stuck drive.
- **Tools:** `verify_take.sh` says "could not check" instead of a false green, covers every pass, and counts only the capturing process (the report now names it, `captureProcess`). `soak_monitor.sh` watches named take files.

### Fixed — digital drops every 72 s while recording, 2026-11-24
- **Every 72 s of a take, every channel lost a 10.7 ms buffer.** The drive-health (SMART) poll ran `diskutil` during the take through a fork(). That froze the app long enough for CoreAudio to skip an audio cycle ("skipping cycle due to overload"), and the 2026-11-23 show logged 101 of them. The poll now runs only when nothing is recording or playing, and the app never forks.
- **A skipped CoreAudio cycle can no longer pass unseen.** The app reads each buffer's timestamp. Lost frames count as missed (MISSED on the plate, the report's `missedSamples`), are named in the report (`inputCyclesSkipped`, `inputSkippedFrames`), and go into a live take as silence so every track stays on time. The show's report said 0 missed.
- `tools/verify_take.sh` fails a take with skipped cycles, or with CoreAudio overloads in macOS's log during the take. Run on the 2026-11-23 show, it reports the 101.
- The invariants gate refuses `juce::ChildProcess`, `popen`, `system` and `fork` in app code. See *No fork, and a skipped CoreAudio cycle is caught and filled* in [decisions.md](decisions.md).

### Changed — copies ride out 20 s drive pauses, 2026-11-24
- Every copy's buffer (primary, backup, each mirror) now holds 20 s of live audio instead of about 5.5 s. In the 2026-11-23 show a USB backup SSD took 7 to 9 s to finish its writes three times and the backup lost 16 s; the same pauses now lose nothing.
- The extra room only uses memory the pre-roll leaves under the existing 1 GiB limit, so the pre-roll that fits is unchanged. Ring memory during a take is now about 660 MB at 86 channels on two copies (was about 180 MB).
- A backup whose drive dies outright is now marked failed about 20 s after it stops rather than about 5.5 s. DISK STRUGGLING still warns within a few seconds. See *Every copy's ring holds 20 s of live audio* in [decisions.md](decisions.md).

### Added — Convert to Stereo, 2026-11-22

- **Right-click ▸ Convert to Stereo** on a mono strip in MIXER, or on a mono row's channel name in EDIT, turns that strip into a stereo strip in place. It keeps its name, number, colour, fader, arm and cues; a right half named "<name> R" is added straight after it and hears the next input. Unlike Link to next channel, the neighbouring channel is not taken, and every strip keeps its takes. To make room, every strip that sits on the following inputs moves one input on (In 6 becomes In 7, and so on), wherever it is in the strip order, and likewise outputs, up to the first gap in the numbering, so no two strips end up sharing a channel; the status line says how many moved. Saved cues move the same way and give the pair its stereo image, the session saves at once, and the undo history is cleared (an older undo step would have split the pair). A strip that already has audio stays mono (the status line says why), because a recorded mono take can't continue as a stereo strip.

### Fixed — whole-codebase bug hunt, 2026-11-22

A read of the whole codebase found 34 problems (2 critical, 5 high, 7 medium, 20 low); all are fixed here, with Convert to Stereo's own seven folded into the entry above.

**Recording and transport**
- **Desk macros:** a STOP key must now send 1 on press (0 on release). A STOP with no value is refused and the status line says why, so one held key can no longer end a take. Other keys that send only their address act once per press, not on press and again on release; the Generic OSC `/zynforge/marker` does the same, so a held button drops one marker.
- A punch on a strip whose main take file was missing could delete that strip's earlier audio. Recording now refuses any pass on such a strip, names the leftover part files, and touches nothing. A backup or mirror holding such files sits out the take and keeps them.
- RECORD pressed during a save and then LOCK no longer drops the take without a word: the press still starts when the save ends, and the window stays locked.
- After a crash or a full drive, a punched new track's silent lead-in could start a fraction of a second early. It now lines up where the punch actually began recording.
- When an interrupted punch could not be put back, the app said it had been. It now says it failed, which file or folder caused it, and what to do.
- Capture helper: if an older helper from before an app update is still busy when the app opens, the status line says so, RECORD waits instead of starting a take on it, and it is replaced by this build's helper as soon as it is idle. RECORD is also refused with a reason if the helper can't mark the take as its own.

**Mixer, PATCH and setlist**
- A right-click on a channel or master fader no longer jumps the level to the pointer, and two quick right-clicks no longer reset it to 0 dB. Pan knobs don't turn on a right-click either. The strip menu still opens.
- A right-click on R, I, M or S (MIXER and EDIT), or on the master's MUTE or ST, no longer presses the button.
- A right-click on a setlist button no longer updates, adds, recalls or steps to another cue, so Rename and Delete act on the cue you were on.
- A double-click or right-click on a PATCH dot no longer leaves the channel with no input and no output.
- The PATCH stereo button, and MIXER's Link to next channel on the last strip, now say why they can't link instead of doing nothing.
- A right-click on a meter (to open the strip menu) no longer clears CLIP xN; only a left click does. The same in EDIT and the meterbridge.
- A right-click on a strip's colour chip opens only the strip menu, not the colour palette under it.
- Session Settings no longer switches the session to 48 kHz when you Apply a pre-roll or format change on a session whose rate isn't in the list. The box shows the real rate (or Keep current), and the rate changes only when you pick a new one.

**EDIT**
- A click on a clip no longer nudges, trims, fades or changes the gain of it, or of its stereo half and edit-group clips. The mouse now has to move 5 pixels before a clip edit starts, and before the Range tool selects a range. On a long show seen whole, one pixel was several seconds.
- Right after STOP, while the waveforms reload, EDIT shows each clip's edges, name, selection and fades over the just-recorded waveform, and a clip you move or delete takes its part of the waveform with it. Before, clips were invisible until the reload finished but could still be clicked, moved and deleted.
- A fade-in or fade-out preset from the clip menu that is longer than the clip has room for is shortened to fit; both halves of a stereo strip and every edit-group clip get the same fade, and the status line says so. Before, it silently did nothing, or changed only some of them.
- A short clip placed inside a longer one no longer shows a crossfade, and dragging there no longer fades out the end of the long clip.
- The minimap box now marks exactly the part of the timeline on screen beside the track headers, and clicking the minimap centres that moment in the visible area.

**Sessions, export and consoles**
- File ▸ Open no longer replaces a session that was opened from Finder while its folder panel was up.
- Export Songs at a different sample rate now warns when the converted files went over full scale and CLIPPED. Before, it only caught overs that were there before the conversion.
- Pre-flight's clock-source line, and the take report, can no longer show the previous interface's clock just after a device change.
- Pre-flight: a disk speed test that does not finish in time now stops and deletes its test file, instead of carrying on writing 16 MB to the session drive in the background.
- On a Mackie Control surface, the time display now lines up with its HOURS / MINUTES / SECONDS / FRAMES groups, and shows the frame the playhead is in instead of rounding up.
- Timeline CSV export: marker, cue and clip timecodes show the frame the position is in, not the next one.
- Yamaha and Allen & Heath console links: a flood of console messages can no longer swamp the app (the extra ones are dropped and counted), and a desk that stops reading can no longer freeze the window.
- Console patch: a STAGE/SOUNDCHECK change saved during a take now says the session is being updated, reports if that save fails, and a session whose file could not be updated is kept for the next try.

### Changed — design pass, 2026-11-17

From a design critique of the real window and dialogs, rendered headless; the owner said "fix everything, and remove this amber".

- **Removed: the moving amber light on MIXER strips during a take.** An armed strip's left edge no longer lights or pulses; it keeps its channel colour, and the armed R shows the take. (EDIT's still 3 px edge on a recording track is unchanged.)
- **A dead channel marks its own strip** in MIXER, EDIT and the meterbridge: red outline, red header band and INPUT LOST; a channel with no signal yet gets an amber NO SIGNAL tag. Clicking a channel alarm in the banner scrolls to the strip.
- **The alarm banner shows one alarm per line** with a warning mark (filled = danger, outlined = notice), "+N more" when they don't all fit, and a click lists them all. No more 3-second turns.
- **The BACKUP button shows its state** with a dot: BACKUP OFF (amber) when no backup is set, steel idle, green while writing, red when a write failed.
- **Meter colours follow recording levels:** green up to -12 dBFS, ember to -6, orange to -2, white-hot above. Before, ember started at -18.
- **One labelled scale per strip:** the meter's signed dBFS scale (0, -6 ... -60); the fader shows ticks with only 0 labelled. The infinity mark no longer sits on top of -60, and minus infinity reads "-∞ dB" everywhere.
- **The clock plate reads as labels over values:** MISSED (red "N!" on a miss), LAST WRITE, MARKERS, FREE and a large TIME LEFT. In EDIT during a take the plate says EDIT LOCKED; nothing covers the ruler.
- **EDIT:** FOLLOW / H- / H+ / V- / V+ moved off the waveforms to the right of the transport row, beside the view tabs (where MIXER shows GRID and strip width); I/R/S/M buttons on a row are bigger.
- **Readability:** strip numbers, scales and the performance panel are at least 11 pt; a narrow window's routing boxes show "Mst" / "9-10" instead of "-> ..."; meterbridge numbers no longer run into the names.
- **Dialogs:** Backup & Mirror Drives and Keyboard shortcuts lost their extra blue-grey title bar; shortcut rows wrap so nothing is cut; "+ Add mirror drive..." is a grey secondary button with a hint when there are none; Session Info's File type no longer repeats the bit depth; PATCH header names use two lines or an ellipsis, and the corner arrow matches the app's.

Everything from here down to the "take files are named for their strips" section came from a whole-codebase review on 2026-11-16 (72 findings: 1 critical, 4 high, 18 medium, 49 low), all fixed. The choices are in the top ADR of [decisions.md](decisions.md).

### Changed — what to know, 2026-11-16 review

- **A surface or tablet can't stop playback under a punch.** During any punch (RECORD on the Mac while playing, a cursor punch, a selection punch), Mackie STOP/PLAY, a tablet PLAY release and any remote stop of playback are refused: "STOP on the Mac ends it". A remote STOP still ends the punch. Before, a Mackie STOP during a manual punch stopped playback while the punch kept recording over the original take.
- **PUNCH mode and remote locates.** With a range armed and playback rolling, Scene Follow, `/zynforge/scene`, desk macro jumps and the jog wheel can't land before or inside the range.
- **Strip moves and deletes** wait until the last take's integrity hashes are written (up to about 2 h after a long take; the message says it ends on its own), are refused while the session's drive is unplugged, and now carry Consolidate renders, CLIP warnings and the LTC strip with the strip. session.report.json follows the move.
- **New Session never falls back to ~/Music** when you chose a sessions folder: with its drive unplugged it says "Drive not connected" and waits.
- **Two files for one strip** (a Finder duplicate, a "Keep Both" copy, or a `Track_05.wav` an older build wrote beside `05 KiCK.wav`): that strip stays silent and RECORD, punch and strip moves on it are refused, naming both files. Files in the session folder itself count as takes only when named `Track_NN`. Install the same build on every Mac before sessions cross between them.
- **Duplicate overwrites** what lies where the copy lands (undoable); refused over a locked clip. **Detect Songs** run again replaces its earlier song markers (Cmd+Z brings them back). **QC** shows timeline times.
- **Use Take Stamp** needs the timecode running first. The **LTC strip** belongs to the session.
- **A remote or twin RECORD during an autosave** waits up to 1.5 s and starts, instead of being refused.
- **Capture helper:** an idle helper you only attached to quits with the app; one from another build is replaced when idle; the window no longer freezes when it reattaches during a long helper STOP; macOS's three-day /tmp cleaner can no longer lock you out of a running helper.
- **Twin:** FOLLOWER NOT STOPPED / NOT STARTED when the link drops before the follower confirms; a slow re-link is retried.
- **OSC:** a blank desk name never erases a strip's name; desk colour and Generic mute/arm go to the strip hearing desk channel N; `/zynforge/scene "Verse"` recalls Verse; a wrong token says so; Apply with the same port keeps the token.
- **Keyboard:** no click leaves focus on a header, setlist, strip, master or EDIT-tool control, so a stray Return or Space can't turn LOCK off, recall a cue, re-press MUTE or pick a tool.
- **Welcome** saves only the device side you picked. **Session Settings** and **Import** do nothing to a session opened behind them. **Opening a session's own Audio Files folder** is refused.

### Fixed — 2026-11-16 review

- Capture: the audio callback no longer takes any lock; the report names strips as they were at RECORD; a continue start, EDIT refresh and STOP list the take folder once instead of once per strip (61 listings to 2 for a 60-strip EDIT refresh); a render or peak file left under a number no longer names the next take there.
- Engine: a CoreAudio restart in place during a take keeps its outputs; a fader move during a cue recall no longer leaves pans part-way; a .zfproj save no longer contends with playback; a remote PLAY starts from the EDIT cursor; a refused marker says why.
- Playback and EDIT: a slow first read after STOP no longer reports the take unreadable; loop playback keeps a clip that starts just before the loop end; a strip whose take won't open still counts; a lost mixer file no longer rebinds cues to other strips; RECORD during the post-STOP rescan keeps the earlier take drawn; E and Cmd+1..9 scroll right during a continue; an unchanged WaveCache.wfm is no longer rewritten at every open; a helper status gap no longer wipes the live waveform.
- Sessions: import into a new session uses the session's rate; a failed Recover at launch keeps its reason on screen; a refused launch document falls back to the Welcome.
- Main window: a PUNCH-window take ends on one press; STOP during a punch's finalization cancels its post-roll; a punch's end says what was replaced; pre-flight checks the rate RECORD checks; one rate notice at a time; Move selected up/down greys during a take; tooltips match.
- Console: X32 routing pushed by the desk refreshes the patch; a timed-out head-amp capture keeps the earlier set; new Mackie ports apply on Save; CONSOLE LINK LOST clears on a deliberate disconnect.
- Mixer: Backup & Mirror and pre-flight say "drive not connected" for an unplugged copy; clearing a stereo strip's name keeps both halves unnamed (`Track_NN`).

---

### Changed — take files are named for their strips, 2026-11-16

- **A take file carries its strip's name**: `01 KiCK.wav`, `02 SNARE.wav`, `65 MIX LR.wav`, instead of `Track_01.wav`. The number keeps desk order in Finder and keeps two strips with the same name apart. The name is the strip's name when RECORD started; renaming a strip later does not rename its files, and a continue, a punch and every auto-split part keep the take's name (`01 KiCK_part02.wav`). Moving a strip renumbers its files and keeps the name.
- Characters that trip a file system or a DAW import (`/ \ : * ? " ' < > | [ ] ; , . # _`) become spaces or are dropped: "VOX 1, LEAD" records as `03 VOX 1 LEAD.wav`, "GTR 80's" as `04 GTR 80s.wav`. Names are cut at 64 bytes.
- A strip with no name of its own (its number, the default) keeps `Track_NN.wav`, and sessions recorded before this keep their files as they are; both open, play, continue, punch and export as before.
- Imported files and Consolidate renders take the track's name too (`05 Intro.wav`, `03 SNARE_consolidated_1.wav`). Export file names (`Track_01 - KiCK.wav`) are unchanged.
- `tools/verify_take.sh` checks named takes the same way it checks `Track_NN` ones.

---

Everything from here down to the next rule came from a second whole-codebase review on 2026-11-11. It made 82 findings (1 critical, 4 high, 28 medium, 49 low), fixed on six branches (engine, capture, remote, session, EDIT, main window) and merged on `main`. All 82 are closed except two that are fixed in part: lanes not yet loaded at RECORD stay blank until STOP (EDIT), and native file panels can't be closed for a take (prompts). None of it has run on real hardware. Installed builds are in [INSTALL.md](INSTALL.md). The choices the fixes made where the owner may want otherwise are in the top ADR of [decisions.md](decisions.md).

### Changed — what to know, 2026-11-11 review

- **Generic OSC STOP needs a value.** A tablet button sends `/zynforge/stop 1 <token>` on press and `/zynforge/stop 0 <token>` on release. A STOP with no value is refused, and the status line and the OSC log say why (at most once a second). A button that sent the address alone sent the same packet on press and on release, so one press counted as both STOP taps. Control Surfaces ▸ Open Sound Control says so under the token. The desk macro port is unchanged.
- **`/zynforge/scene 0` is a release.** A 0 (int or float) on `/zynforge/marker` or `/zynforge/scene` means a button was let go, so scene 0 can't be recalled over Generic OSC. A numeric press drops one marker with an automatic name; a string names it.
- **Mackie faders.** A fader under your hand is left to it: the app sends it no position while it is touched, and one when you let go. The bottom of travel is the engine's -60 dB floor (it was -65, which the engine could not hold, so the motor pushed back up). Unity sits at about 83 % of travel instead of 84 %.
- **A selection punch ends with STOP only.** During one, a tablet PLAY release, a remote PLAY toggle and the Mackie STOP and PLAY buttons are refused ("STOP ends it"). A remote STOP still ends the punch. A Mackie-only rig ends a selection punch on the Mac. Mackie STOP is also refused while a metadata save is pending, like the other remote ways to stop playback.
- **A take outlives its monitor output.** On a device pair (input and monitor output on different devices), headphones pulled, a display asleep, a headset gone or a CoreAudio restart no longer end the take. It carries on from the input alone until STOP, with no monitoring; see *device and engine* below.

### Fixed — recording, the capture helper and the twin, 2026-11-11 review

- A backup or mirror writing a long silent lead-in after STOP, or while it joins a take, is no longer called "stopped responding" and left behind. It stays in this take and the next. STOP's 60 s limit for a copy now counts from when that copy finished opening.
- The last take's integrity hashes pause while the next take records, helper takes included, and resume after STOP. They kept reading the recording drive whenever the next take went to another folder.
- A punch or continue stopped before any audio arrived writes no silent "take" for newly armed tracks.
- A refused RECORD no longer leaves the last take's report waiting for its hashes until the session is reopened.
- No false DISK STRUGGLING at the start of a take while a backup or mirror is still opening.
- A pulled recording drive is no longer called "intact" at STOP: a copy whose writes failed or whose drive is gone is called incomplete. A copy put back at RECORD after an interrupted punch says it sits out this take and joins the next.
- A strip whose silent lead-in couldn't be written keeps its clips and its length. The STOP banner and the session-open toast name it and say it stays silent until the drive has room (they said it "plays early"). It plays again once there is room and the session is reopened.
- The Twin panel no longer shows the last link's event or comparison after Disconnect and Connect. The flaky twin test in tasks.md was state left by the test before it, not a helper defect; it is fixed and passed 20 of 20 runs under load.
- The capture helper starts with none of the window's open files and sockets. Twin and OSC can listen on their ports again after it starts, a relaunched follower window hears the leader's STOP, and the helper no longer holds files the window had open.
- After the leader's window restarts under a rolling helper take and re-links, both Macs compare the take, and both reports carry the peer's numbers.
- A window relaunched during a long helper STOP attaches to the helper. It said "Something else answers on port…" and switched daemon mode off.
- A follower in helper mode that gets the leader's STOP during its own STOP waits for it and reports how it ended, not "capture stop failed".
- The helper starts when the Mac's default input fails to open. When it can't start, the window gives the real reason: the port only when the helper could not listen, otherwise "quit while starting (exit code N)" or "did not answer within 2 seconds".

### Fixed — device and engine, 2026-11-11 review

- **An in-process take on a device pair keeps rolling when the device stops but its input is still there** (headphones pulled, display asleep, headset gone, a CoreAudio restart, or a failed hardware call that silently stops the pair). The banner reads "AUDIO DEVICE STOPPED -- the take is held open while <input> comes back". The input is opened again on its own, at the take's rate and buffer, and capture goes on. The stretch it missed is written as silence into every track and into `StereoMix.wav`, and counted as missed samples, so every file stays on the clock and the report says how much. The banner then reads "MONITOR OUTPUT LOST -- the take continues on <input> with n s of silence in it; no monitor output until STOP", or "AUDIO DEVICE RESTARTED" when the same pair came back. Monitoring returns by itself after STOP once the output is listed. The take still ends as a device loss when the input itself is gone, is not back within 5 s, or comes back at another rate, input count or a larger buffer. A punch never rides through.
- RECORD pressed while CoreAudio restarts the device is refused: "the audio device has stopped -- RECORD waits until it runs again". A restart landing on a RECORD press could close the new take with no alarm and freeze the window.
- PLAY, remote PLAY and timecode chase refuse when the device runs at another rate than the session, and say why; the desk got the show at the wrong speed and pitch. The banner reads "recording blocked, PLAY refused".
- Virtual Soundcheck reaches outputs past 64. The app opened at most 64, so a strip patched past them sent nothing and was said to have no output. It opens up to 256 at launch, on a reopen and after DEVICE Cancel, and the panel lists up to 256.
- The buffer size chosen in DEVICE survives a relaunch and an automatic reopen. The rate is still never saved.
- A device's id is learned even when coreaudiod was slow to answer the first time, and a later Apply no longer erases a saved one.
- 29.97 drop-frame chase no longer relocates about once a minute over MTC, and BWF stamps under drop-frame chase are frame-accurate.
- The chased playhead no longer runs 1.5 to 3.5 frames behind the master.
- LUFS in the header and the QC report use the BS.1770 K-weighting filter. They read 0.1 to 0.26 LU low.
- Recording `StereoMix.wav` no longer takes a lock in the audio callback, and a failed write to it is reported.
- Virtual Soundcheck no longer drops blocks when three clips read one file at once after a loop or a clip cue.
- Closing DEVICE without Apply leaves the master output where it is. It moved it back to where it was when the panel opened, even during a take.
- DEVICE's input meter shows the device's input. It stayed dead on a working interface, and showed playback during VSC.

### Fixed — console and remotes, 2026-11-11 review

- Desk channel names land on the strips that listen to that desk channel, after a strip move or with a patch that is not one-to-one, as Trim-Follow does. Create Session from Console still names by number.
- A tablet MARKER button drops one marker per press, not two.
- Yamaha SCP requests go out with bare parameter paths, and an ERROR reply no longer counts as the desk answering the probe.
- Junk OSC traffic costs the listener far less time: a refused packet is decoded once, and its refusal text is built only when a report goes out.
- A head-amp capture is saved when it completes, however long it takes. One that took longer than 1.5 s said "captured" and was never saved.
- A Yamaha or Allen & Heath desk that drops its TCP link raises an amber "CONSOLE LINK LOST" notice on the banner, and pre-flight says so, until the link is made again.
- A selection punch stopped early never restarts playback by itself, and says whether anything was replaced ("nothing was replaced", or replaced up to the stop) instead of "Punch complete".
- New Session from Console puts the OSC listener back as it was, on every way out, and a tablet keeps its token.
- Pre-flight's To stage button only ever takes the desk out of soundcheck. It toggled, so it could send the desk to the soundcheck patch.

### Fixed — sessions and exports, 2026-11-11 review

- A snapshot folder inside `Session File Backups` no longer opens as a session, from Finder, File ▸ Open or a launch reopen. The refusal names the session it belongs to and how to restore it: close that session, then copy the snapshot's files into it. Retention deletes only snapshot folders that hold nothing but copied documents; any other is kept, takes no place among the 10, and is reported once a run.
- After a crash, strips added since the last save come back with the session, with default names and patch (a stereo file as a linked pair), and the app says so. A local RECORD saves the mixer into the take's folder before it rolls, and Recover saves the grown mixer.
- New Session, Export Audio, Export Songs, Session Info, Session Settings, the Welcome, and every session question (replace, close, folder missing, Auto-Save, template name, continue from disk, damaged files, recovery Delete) close as Cancel when a take starts behind them. Session Settings no longer floats over other apps. A damaged-files prompt closed this way says the good copies stay in `Session File Backups`.
- An open Save As, Move or Handoff folder panel no longer refuses RECORD, twin and desk RECORD included, and no longer blames "saving". The answer is refused, with the reason, if a take started, the session changed or a job took the session meanwhile. A second panel names the one already open.
- A stereo-mix bounce or a New Session from CSV answered after another session opened does nothing and says why.
- New Session writes `<folder>.zfproj`, and New Session, Session Info and Save As copies name the session by its folder. Session Info shows the rate the session runs at.
- A session name over 200 bytes is refused plainly at New Session and Save As. A renamed folder too long to save in says so, instead of "check permissions / free space".
- The Welcome stays open when an Open or a Create fails, and its Create leaves the audio devices alone unless a picker was changed.
- A session on read-only media with nothing changed no longer shows AUTO-SAVE FAILED at every interval. A real change still warns.
- Export Audio ▸ Raw takes writes WAVs with the take's BWF time stamp and channel names. A one-channel export of a stereo strip keeps its own name; a pair from two mono takes names both.
- Importing a multichannel file reads and resamples it once, not once per channel, so a large poly file imports far faster. A source still imports whole or not at all.
- Detect Songs fails the scan when a take will not open, and names the file.
- Default marker names count from 1 in each session.
- New Session from Template opens the template the menu shows after a template was saved or deleted; one deleted since is refused. The menu's ticks follow a saved default.
- The ticks on Auto-arm on input detect and Snap edits to zero-crossing change when toggled.
- The capture helper can't be switched on during an in-process take or while it closes its files.
- An open "Remove last capture?" no longer refuses a desk or twin RECORD, or makes Cmd+Q name a job that isn't running. It closes as Cancel for a take, and its answer does nothing if the last capture changed meanwhile.

### Fixed — EDIT, 2026-11-11 review

- Every EDIT prompt closes as Cancel when a take starts behind it: Crop, Delete recording, Delete channel, a new marker's name, Add Cue, Rename Cue, Rename clip, clip gain Set value, the strip colour picker, the strip-reorder notice, the ruler's Rename marker, and Memory Locations with its Rename. An Add Cue prompt closed this way still adds the cue under its suggested name. During a take Memory Locations greys Rename and Delete ("after the take") and refuses them at OK too, and a ruler double-click does nothing.
- A double-click on the ruler renames the marker drawn there, the nearest flag first. With markers close together it renamed an earlier one.
- Undo or redo of Crop or Ripple Delete no longer duplicates a cue updated since, brings back cues or markers deleted since, or puts back old names. A cue updated or a marker moved since keeps its own place; one only renamed moves with the step, under its new name.
- A continued take's peaks replace the shorter take's, in memory and in `WaveCache.wfm`. Both grew with every set.
- Rename clip and Clip gain ▸ Set value act on the clip they were opened on, wherever it now sits. If it is gone, moved, trimmed or can't be told apart, they do nothing and say so.
- H+ / H- and Cmd+] / Cmd+[ zoom around the playhead when it is on screen, otherwise around the middle of the view; they kept the left edge, so the view jumped. Cmd+[ is now the exact reverse of Cmd+].
- Quitting while `WaveCache.wfm` is being written no longer loses it: the save runs on, up to its 5 s limit.
- Cmd+C on a selected clip during a take is refused ("Copy the clip after the take"). It read the take's drive on the main thread.
- RECORD while a session's saved peaks still load keeps the lanes that had loaded, drawn from memory, and reads nothing from the take's drive. *Fixed in part:* lanes not loaded yet stay blank until STOP.
- A range drawn on a grouped strip shades every strip that Delete, Cut, Separate, Heal and Consolidate will cut.
- A loaded setlist with no cue picked reads "(pick a cue)", not "(empty setlist)".

### Fixed — mixer and main window, 2026-11-11 review

- Any prompt open when a take starts from a desk, OSC, Mackie, the twin, the helper or a punch window closes as Cancel, so STOP and Space work: RECORD's device and cursor-punch questions, VSC Repatch, Restore Outputs, Quit, Save / Don't Save / Cancel, About, the capture-helper notice, Batch Rename, Batch Colour, every colour picker, the DEVICE panel and the Recover sessions list. A Batch Rename closed this way applies nothing and says so; Batch Colour and the pickers keep colours already applied. Colour pickers and Track ▸ Colour Selected refuse during a take. The Stop & Quit question and the quit with a lost helper stay up on purpose: they are the take's own ways out. *Fixed in part:* native file panels (Save As, Move, Handoff, Import, the Welcome's folder pickers) can't be closed for a take, because macOS drops their answer; Save As, Move and Handoff no longer hold RECORD meanwhile (above).
- +CH, and pre-flight's Add, come back after STOP when the session was unlocked during the take.
- STOP during a rolling punch-out's finalization keeps playback stopped and says so. Playback restarted by itself when it ended. Space still says to wait.
- A channel name with two spaces stays one alarm in the banner.
- Help ▸ Keyboard Shortcuts lists every shortcut as the keys really work, and the tour describes the real header.
- The soundcheck report's spectrum bands are live for the right half of a stereo pair.
- After STOP the header shows LUFS and true peak again. DROP shows only while a take rolls, and the clock's MISSED SAMPLES stays only while that take's session is open.
- Toasts wrap long messages by word and grow upward, stay up longer when they wrap, merge notices that differ only in a number (the newest wins), and keep at most 3 waiting, dropping the oldest of the least urgent first. They cut messages at about 50 characters and queued without limit.
- Mixer undo covers edit-group changes, a link's group change included.
- Batch Rename and Batch Colour give a stereo pair one row ("In 1-2"). Rename writes only the rows you changed (R gets "name R"), colour goes to both halves, and Return applies.
- PATCH shows an output past the device's last one as an amber "OFF / NOT ON DEVICE" row with a numbered dot, as MIXER and EDIT show "Out N (off)"; a click there sends the strip to the master.
- Patch and routing clicks during a take say "Patch is locked while a take records -- change it after STOP". They did nothing and said nothing.
- The MASTER meter reads after the master fader and MUTE.
- An output two strips share is marked "N STRIPS" in PATCH, and the VSC question and pre-flight's soundcheck row name it.

### Fixed — tools and build, 2026-11-11 review

- `tools/verify_take.sh` runs its Python isolated, so it is safe to run from any folder.
- The invariants gate has a 40th rule: every modal in `Source/UI` closes for a take started behind it, or says why it may stay.

---

Everything from here down to the next rule came from a whole-codebase review on 2026-11-04. All 75 of its findings are closed on `main`; one (Add Tracks while a STOP finalizes) was already refused and keeps a small defensive change. The development Mac has it as `0e1bd8a`; the mini still has `281c6c0`. None of it has run on real hardware. The choices the fixes made where the owner may want otherwise are in the 2026-11-04 ADR of [decisions.md](decisions.md).

### Fixed — recording and the capture helper, 2026-11-04 review

- In capture-helper mode, a status the helper built just before STOP could reach the window after STOP's answer. The window then took the finished take for a rolling one, offered a twin follower a re-link, and told it the take ended without STOP, so the follower kept recording. Statuses built before a command are now dropped, and the window takes up a rolling take only from a status received after the last take it ended (a status can be lost under load, which left the window holding an old "recording" one).
- With the capture helper on, unplugging headphones, a display going to sleep or a USB headset going away no longer ends the take. The helper opened the window's monitor output along with its inputs, and lost the take with it. It now opens inputs only.
- With the capture helper on, arming, renaming or re-routing a strip between songs no longer restarts the helper's device, so the next take keeps its full pre-roll. Those changes also answer at once.
- STOP after the helper was told to quit (Activity Monitor, a kill, Ctrl-C) is confirmed as usual. The window no longer reports the helper gone mid-take, and recovery no longer runs on files still being closed.
- Logging out, restarting or shutting down the Mac with a helper take rolling finishes that take properly, headers and report written, instead of leaving it to be repaired. One quit signal from anything else still leaves the take rolling.
- The helper opens and changes its device on its own main thread only. A device that came or went during a configure or a RECORD could crash it.
- Cmd-Q right after the interface dropped says the take is still closing its files and to quit again once it has, instead of offering Save and then hanging. A logout or restart asked for meanwhile is refused the same way.
- Reopening a session the helper is still hashing no longer reads the whole take a second time from the window.
- RECORD with no session open and the chosen sessions drive unplugged is refused, naming the drive. It used to record onto the Mac's own disk without a word. The idle clock reads NO DRIVE, and the Welcome screen shows the chosen folder with "Drive not connected".
- After STOP, the banner and `session.report.json` say the other copies have the audio when another copy really holds it. They said no other copy had it. A copy that lost even one track no longer counts as holding another copy's loss.
- 32-bit float AIFF capture no longer forces every open file to disk every 5 s.
- RECORD on a strip whose take still sits in the session folder itself, from an older build, is refused with the reason. It used to record into `Audio Files/` and hide the old take. Move those files into `Audio Files/`, or record into a new session.
- A session folder renamed or moved during a take raises a red banner line naming it, while putting it back still helps. Still gone at STOP, STOP says the take was not finished there and why, writes nothing at the old path, and the take is offered for recovery where it now is.
- The report's clip counts and last clip position per track describe the take, not soundcheck or playback. A continue adds to the earlier pass.
- A refused RECORD keeps the last take's copy lines on the banner, and names the real cause: a take a fresh take would replace, or an existing take that could not be read. Both used to say "mixed formats".
- With the recording drive pulled, the clock shows no record time instead of the boot disk's.
- A crash or power cut while a punch is being installed no longer loses the punch, or stitches an old part onto the spliced take. A punch not yet committed is kept in `Session File Backups/Interrupted Punch*`.
- Ejecting the backup while the report's hashes run no longer fails a good primary. The backup's hashes are owed, and finish the next time the session opens with that drive connected. A reopened session hashes its primary first, so a missing or hung backup drive no longer holds the primary's hashes back.
- Generic OSC: letting go of a momentary button never counts, and STOP presses within 250 ms count once. A tablet STOP button needs two separate presses, as STOP always does. `/zynforge/record 0` is a release and no longer stops a take: stopping over Generic OSC is `/zynforge/stop` only.
- Twin Recorder: a follower whose helper is still closing its last take refuses the leader's next RECORD and says why ("press RECORD there once it has finished"), instead of answering "already recording, now linked".
- Twin Recorder: after a follower's window crashed or relaunched during a helper take, the leader's STOP stops the follower's take again. A take the link did not start is still left rolling, and the leader is told why.

### Fixed — playback and the engine, 2026-11-04 review

- Chase against 29.97 non-drop or 23.976 timecode no longer skips back about 80 ms every 80 s, and takes recorded against it carry BWF times that a 29.97 or 23.976 DAW session places correctly. LTC at 24 or 30 non-drop takes about a quarter second more to LOCK. MTC at a pulled-down rate is told apart after 10 s of running, with one chase correction then.
- An MTC full frame, sent when the master locates or scrubs while stopped, no longer plays bits of the session or starts playback that never stops. It sets the time only, and chase moves once the master runs.
- Undo or redo after a continued take no longer moves the new audio later or lays it over a duplicate. A continued take that crashed comes back where it played, at the end of the arrangement.
- A crossfade between two close cuts of one take plays in Virtual Soundcheck as it bounces, without a drop-out.
- When the chosen interface comes back, it opens at its own rate and buffer, not the stand-in's.
- A marker dropped just before or during a capture-helper STOP no longer vanishes.
- The header's integrated loudness and true peak start afresh at each take and each session, and adding, deleting or moving a channel keeps them. A capture-helper take does not reset them yet.
- Adding, deleting or moving a channel just before the downbeat keeps the full pre-roll, and Virtual Soundcheck playback carries on. A strip move during playback now resumes from where it was; it used to stop.
- StereoMix.wav lines up with the track files from sample 0, pre-roll included.

### Fixed — EDIT and sessions, 2026-11-04 review

- While a take rolls, and until STOP has closed its files, EDIT's waveform scans read nothing from disk. A scan that RECORD paused carries on after STOP from where it stopped.
- Zoomed in close during playback, EDIT redraws from memory again, not from the take drive. The uncached waveform reads that came after `eca170e` had reached those redraws too.
- A new session's `WaveCache.wfm` holds only its own peaks, and memory no longer grows with each session opened in a run. Quit no longer spoils that file while it loads, and waits at most 5 s to save it on a slow drive, leaving the old file if it can't.
- Moving a strip while a long session's waveforms are still appearing draws each strip's own audio, and saves that.
- An import into a file name a delete had freed draws the imported audio, not the deleted strip's.
- +CH, a link or unlink, or a delete during the post-STOP rescan no longer blanks the lanes back to what had been scanned so far.
- A natively recorded stereo pair reads its file once to draw both lanes, not twice.
- Renames, fader moves, patch changes and cue stores made during a long Save As or Move are in the copy. If the copy can't take them, Save As stays in the source with the changes and says so.
- Export Audio, Export Songs and New Session, answered after another session opened behind them, do nothing and say why. Export Songs also refuses when the songs moved while it was open.
- Restore Backup brings back cues, edits and layout for a Save As copy or a renamed folder. A save that landed behind the prompt made it silently open the newer project. Auto-save restarts its interval at every session open.
- A raw export of an unlinked stereo take writes each strip's own channel, whatever was ticked. A mono strip on a two-channel file exports the channel it plays.
- Detect Songs listens to each strip's own channel of a shared stereo file, and to both sides of a stereo strip.
- Save As, Move and Show Handoff say they are waiting for the take's integrity hashes, rather than "copying", while they wait.

### Fixed — mixer and main window, 2026-11-04 review

- Pressing ST after MONO on the master plays stereo again, on the pair the output list shows. A mono master on Out 2 goes back to Out 1-2.
- The master's output list never reads Off while the mix plays somewhere else. When the saved pair is not on this device, the list says where the mix plays, as "Out 3-4 (saved Out 9-10)".
- Transport Sync, Control Surfaces, Desk Macro, Import Channel Names, Console: connect, Stream Bus Output, Auto-Save & Backup and the Help items are grey during a take. A panel left open closes by itself, as Cancel, when a take starts behind it from OSC, a desk macro, the twin, the helper or a punch window.
- After a crash with a helper take rolling, the relaunched window holds the crash notice and the recovery list until STOP, and does not read the sessions folder during the take.
- A fader's dB value box opens on a double-click. Return applies and a click elsewhere cancels. A word typed there no longer sends the fader to 0 dB.
- A grouped pan move no longer collapses a stereo pair, and a pair's L knob leaves its R alone. Stereo strips are left out of grouped pan.
- The backup can be turned off from Backup & Mirror Drives, with the × on its row.
- A backup or mirror on the session's own drive is named as such, in amber, in Backup & Mirror Drives and as a warning in pre-flight.
- Backup & Mirror Drives opens within 1.5 s over a drive that stopped answering, and says which.
- Pre-flight can no longer freeze the window on a mirror drive that stopped answering.
- After STOP the idle clock reads DISK FREE until pre-flight runs again. It kept pre-flight's record time from before the take.
- No false Sample-Rate Mismatch at launch on a rig not at 48 kHz.
- Recalling an older cue no longer splits a linked pair, and no longer unpatches strips on their default input.
- Clicking the colour chip of a strip outside the selection colours that strip only.
- A stereo strip's dB readout and CLIP count include its right half.
- After a stereo pair, the Meterbridge numbers its columns as MIXER, EDIT and PATCH do.
- Transport Sync lists LTC sources by strip number, name and the input they hear, one per stereo pair.
- Twin Recorder: Disconnect needs a second press within 2 s while either Mac rolls. Between takes one press, as before.
- Red text in Desk Macro and the Twin Recorder panel is readable on the dialog grey, and the mirror list shows its scrollbar.
- "Next: ..." names the next cue on the timeline, not the next in the list.
- A session open refused after the mixer was cleared no longer leaves frozen meters or stale pairs.

### Fixed — tools and build, 2026-11-04 review

- `verify_take.sh` checks the primary on its own hashes. A backup or mirror hash that failed or is owed is a yellow note, not a failure. A report still pending says hashes are made only while the app has the session open. Given no session, with no recorded capture in the app's settings, it says it is checking the session the app last had open, which may not be the show.
- Every local build is sealed like a release: hardened runtime with the audio-input entitlement, on the app and the capture helper. Builds no longer come out hardened or plain depending on whether Xcode re-signed them, a flip that changed the app's identity and brought the microphone prompt back. The next install may ask once more.
- A clean build fetches JUCE as a full clone, so the commit pin keeps working after the security branch moves on.
- CI also runs the suite under Rosetta, the tool tests, a launch-and-quit of the Release app, and checks the helper's architectures and both binaries' signing. CI is blocked by billing, so none of this has run there yet.
- INSTALL.md's Developer ID section shows its commands; an unclosed code block had swallowed the Rollback section.

---

### Changed — framework

- Built on JUCE 8.0.17-security instead of 8.0.4. It brings JUCE's macOS 26 work and its security fixes: files with a malformed channel count or metadata can no longer crash the app on open, received OSC bundles and parsed JSON have nesting limits, and malformed text is handled safely. zlib inside JUCE moves from 1.2.3 to 1.3.1. Not yet tried on macOS 27. The development Mac has it, now as `eca170e`; the mini does not.
- THIRD-PARTY-NOTICES lists the HarfBuzz (10.1.0) and zlib copyright this JUCE carries.

### Changed — look, 2026-11-04

- Every scrollbar draws like the timeline overview under the EDIT lanes: an ember outline over a faint ember fill. EDIT's vertical scrollbar was grey beside the amber overview.

### Fixed — after the three-hour take, 2026-11-04

Found on `577592c` after a 3 h 01 min, 54-track take on the same exFAT drive. The take recorded with no missed samples.

- The post-STOP waveform rebuild on an external exFAT drive takes minutes, not hours. Two causes, both measured on that drive:
  - **Read-ahead thrown away.** macOS read ahead for every take the scans had open, more than memory holds, and dropped most of it unread: the drive read up to 66× what the scans asked for, about 2.7 GB/s for a few MB/s of audio. Waveform scans and the report's SHA-256 pass now read takes past the page cache (`Source/Audio/UncachedFileInput.h`). How the files lie on the disk made no difference: files written side by side, preallocated or alone all read back the same.
  - **Sleeping scan threads.** At background priority macOS lets a thread's timers fire up to about 64 ms late, and JUCE's thumbnail threads wait 1 ms after every pass over their files, so they slept about 90% of the time. They now run at utility priority, whose reads still sit in a low-priority disk tier below recording, playback and saves.

  On the 4 h 10 min, 55-track take (114 GB), every waveform was drawn in 3 min 9 s after the session opened, with the drive reading what the app asked for. With the first fix alone it took 24 min 16 s; the old build needed 3 h 10 min for the smaller three-hour take. The report's hash pass is unchanged (about 15 MiB/s; see *Three-hour take* in [tasks.md](tasks.md)).
- A zoomed-out EDIT lane draws one waveform. It drew a bright shape for the typical level with a dim peak shape behind it, which read as two waveforms on top of each other. The single shape is the quadratic mean of 16 short peak windows per screen column: sustained and dense passages keep their height, and a lone transient lifts its column a little instead of filling it with a solid block. Closer in, the native waveform draws as before. Display only; the audio is untouched.

### Fixed — after the first long take, 2026-11-03

Found on `5c7a3e4` after a 4 h 10 min, 55-track take on an external exFAT drive. The take itself recorded with no missed samples.

- After STOP, every EDIT row keeps the waveform it drew live until its own rescan of the finished file is done. The rows on screen could drop it at once and show the take only as fast as the rescan read it: the first two and a half minutes of a four-hour take, five minutes after STOP.
- The waveform rescan reads through 512 KiB buffers instead of one tiny read per waveform column. That did **not** fix the slow rescan on that drive. With the take reopened, `577592c` still read about 3 GB/s from it while moving about 18 MB/s of audio (`5c7a3e4`: 2.7 GB/s for about 9 MB/s), so the rescan, the report's SHA-256 pass and quitting stay slow there. With the app closed, a plain test reader wastes 11–15× on those files with large reads, so the waste comes from the drive, not the app: likely exFAT as macOS 26 serves it (FSKit), holding 55 files that grew side by side. Not proven, and still open: see *First long take* in [tasks.md](tasks.md).

Everything from here down to the next rule came in on 2026-11-02 and 2026-11-03, after `d4a9a57`. It is in `9a40f54` and every later build on the development Mac (now `eca170e`), not in the Mac mini's `281c6c0`, and none of it has been tried on real hardware.

### Added — the device a take records from

- The audio device you choose is saved and comes back at launch, even if it is not the Mac's default. If it is away, the Mac's default stands in and the input name turns amber. When it comes back it is reopened as soon as nothing is rolling. A take is never interrupted for it.
- RECORD asks before it rolls on a device that is not the one you chose, or with armed strips whose patched inputs are not on this device. The answer holds for that session and device until you quit or the chosen device comes back. A remote or twin RECORD is refused with the reason. A build updated from an earlier one has no saved choice yet, so RECORD asks until you Apply a device in DEVICE.
- The input device a take records from is always on the main screen, under the transport clock.
- A device that stops sending audio during a take now raises an alarm within about 2 s, and the take stays open. The time with no audio stays on the banner and goes into the session report.

### Added — console, long jobs and EDIT

- **Console: check the desk's patch** settles whether the desk is on SOUNDCHECK without writing anything to it, and a saved SOUNDCHECK is checked when the link comes up.
- The console menu, Save Console Log and pre-flight show whether the desk is answering. If it stops during a take, an amber notice says scene markers have stopped.
- A long export, bounce, import, copy or Consolidate can be stopped from the top of the File menu, and RECORD names what it is waiting for.
- Export Timeline CSV lists the clips, so markers can be lined up with audio that has moved.
- EDIT row heights and lanes stay with their strip and save with the session.

### Fixed — punch and failed reads

- A punch on an edited arrangement replaced the wrong audio. A punch now runs only where the timeline is the take file. Anywhere else RECORD refuses, naming the strip and the reason, and nothing is written. Recording after the take still works.
- A failed read during an export, bounce, song export, Consolidate, QC, Detect Songs, import or punch became silence and was reported as a success. It is now a failure, and no file claiming to be complete is left. A punch keeps its original.
- A punch splice that ran out of disk on its last buffer could pass as finished. It now rolls back.
- FLAC takes past 2 GiB play, draw and export from the right place, in every part up to the 3.9 GiB limit.

### Fixed — capture copies and the capture daemon

- A strip moved or deleted with a backup or mirror configured no longer puts a different channel on that copy. Each copy follows every strip move at its next take, on its own, even if it was offline when the strip moved. A copy that cannot follow sits the take out and says why. That first take does the copy's renames while its buffer holds the audio, so a very slow drive could cost that copy audio. The loss would be on that copy alone and would be reported.
- With the capture daemon on, RECORD is refused if the daemon holds a different audio device from the window, which could happen after an interface dropped and came back. The daemon is told again.
- Daemon RECORD works straight after launch, with no device chosen in that run.
- Pre-roll no longer costs live audio on a slow drive. The memory for live audio now grows with the pre-roll, up to the existing limit. Past that limit the pre-roll is shortened, keeping its newest seconds, with a notice on screen, in the report and in pre-flight.
- Session Recovery never lists or deletes a session a capture helper is still writing, even if this window could not connect to it. File > Open and Remove Last Capture refuse it too.
- A WAV take a crash left gets its last seconds back on reopen. StereoMix.wav now shows its length while it records, so a crash no longer leaves it reading as empty.
- A track's silent lead-in that cannot be written no longer stops a session opening, and no longer blames a punch.
- The window no longer force-kills a capture helper that is slow to open its device.
- The idle record-time figure reads the open session's drive, and counts two copies on one drive.
- A take file or punch that closes short on a full drive is reported, not called clean.
- If macOS refuses a thread to a backup or mirror, that copy leaves the take by name.
- The report no longer calls a backup clean when it failed after STOP, and lists every mirror file for tracks not armed in the last pass.
- Hashes a quit cut short are finished the next time the session opens.
- Stereo strips survive a window relaunch onto a rolling daemon take whose mixer could not be saved.
- A daemon START that never rolled leaves the window on the session it was on.

### Fixed — sessions

- With the session's drive gone, Quit said there was no active session, and Open, New and templates replaced the session without asking. They now ask, name the folder and say that reconnecting the drive keeps your changes. Return cancels. Close Session stays available in this state.
- Handoff, Export, Move, Crop, markers and cues name a missing drive instead of saying no session is open.
- A handoff whose DAW projects could not be written no longer reads "Verified handoff ready". The status names the missing files and the manifest records them.
- A template or handoff channel map made during Virtual Soundcheck now holds the show patch, not the soundcheck patch.
- Save As and Move say so when the new folder would not open, and Move reports unsaved changes that could not be carried even when the old folder could not be removed.
- A session copy now checks the size of the file on disk, so a tail lost to a full drive fails the copy.
- A session pinned but not loaded no longer produces a handoff or DAW project from empty memory.
- Backups are offered after Save As, after a rename, and when the folder name holds a comma or semicolon.
- File > Open refuses a folder that is not a session instead of making it one.
- New Session from CSV or console says when its first save failed. So does a session replaced by a rolling daemon take when its unsaved work could not be saved first.
- More than 50 templates no longer land on other menu commands. The menu shows the first 50 by name.
- A take into a new folder no longer inherits the previous session's clip edits or undo steps.

### Fixed — editing and export

- Paste Strip Settings changed only the left half of a stereo strip, and carried soundcheck state from one strip to another. Copy and Paste now carry both halves of a stereo strip.
- A raw export of a two-mono stereo pair went through a low-pass at the session rate, and a same-rate 24-bit export could come out one step low on high samples. Raw exports at the session rate are now bit-exact.
- Renders over full scale clipped without a word, and Consolidate could turn clean playback into distortion. Any render over full scale now says CLIPPED on the status line, and Consolidate renders in 32-bit float, so it plays exactly as it did.
- A long export, bounce or Consolidate blocked RECORD with the wrong message and had no way to stop it. Consolidate could not be cancelled at all.
- A continue after Crop or Ripple landed hours along the timeline, and a continue past a duplicated clip played on top of it. It now lands at the end of the arrangement.
- Crop left the session as long as the take. It now shortens the session to what it kept.
- Detect Songs could not find a song with one voice. A channel-name CSV with a header could lose channel 1. A raw export of an unlinked right strip alone reported its source missing. QC skipped root-level takes once Audio Files existed.

### Fixed — EDIT view

- **Opening a session the same size as the current one no longer freezes EDIT.** Rows kept the old session's names, R, I, S and M states and routing over dead meters until a strip was added or removed. The same goes for re-reading the open session and for a delete that was refused.
- **Choosing → Master no longer takes the strip's input with it.** In MIXER, EDIT and when clearing an output in PATCH, it moves the output alone, on both halves of a pair. RECORD used to repatch that strip to a different input. Picking a real channel still sets both sides, and clearing an input by hand still clears both.
- EDIT no longer asks the drive whether the session folder exists while a take finalizes, so a failing drive can't freeze the window at STOP.
- The mouse now takes the clip you can see. A clip on top of another is the one selected, moved, muted or deleted. At a split seam each clip's edge is grabbed from its own side, and both ends of a crossfade stay reachable.
- Clip drags and double-clicks no longer land during an export, bounce, Save As or Move, where they could leave stems out of line or vanish when the copy reopened.
- Right-clicking a channel's name opens the row's menu. It now holds both lane and row size, and an empty lane offers the same, which is the way back from Markers on a small row. A Markers lane says so, and shows a rolling take. Help describes it.
- Adding, deleting or linking a channel no longer resets every row's height and lane.
- The Fade tool's squares can be dragged.
- The last lane to finish scanning no longer waits for the mouse to show its waveform.
- With pre-roll on, the live waveform meets the playhead.
- The range shading and grid line up with the clips and the ruler, at the ends of a long take and during a take past the session's end.
- Shift+range on a selected track keeps it selected. It used to turn it off, and the range then covered every track.
- A session reopens without rescanning every track after a Consolidate or an import.
- A clip that plays its own file no longer touches the drive for the first time during a take.
- Dragging a row's bottom edge from the lane no longer moves the playhead or places an edit cursor.
- Tab to rename and a swatch drag no longer scroll a zoomed timeline back to its start.
- A routing change made while a take finalizes is refused whole.
- The ruler and the Sel readout read a loaded session at its own rate, not the device's.

### Fixed — main window

- The alarm banner no longer hides the twin going down or a sample-rate mismatch. It lists danger first and takes turns when everything doesn't fit, with "1 of 3". It still takes no clicks and moves nothing.
- The banner warns as record time runs out, amber at 30 minutes and red at 10, and the last minute no longer reads as "no estimate".
- A remote or twin RECORD during a save is refused and can no longer come back as a local press. STOP during a punch's tail ends the punch and never leaves a press behind.
- DEVICE > Test sounds on the monitor pair only, at -20 dBFS through the master fader, obeys master MUTE, and is refused during a take.
- M, + Cue and the delete keys open nothing over a rolling take, and Memory Locations waits for STOP, because it is modal and STOP has to stay under the mouse. A cue made during a take lands where the take is, and cue edits wait for STOP's save instead of writing to the take's drive.
- The strip menu's Delete asks first.
- MIXER's routing combos follow a device change.
- A stereo pair sent to the last channel lands on the last two channels, under one rule in MIXER, EDIT and PATCH. PATCH shows where R really is. A link that runs off the device says what R hears.
- Questions left open no longer act on a session opened behind them. Batch Colour can't reach past the end of a smaller session.
- GRID keeps a fader and Mute at every window size. The window's minimum width goes up to 1210, and the punch and soundcheck pills stack.
- Session Info and a console connect stay off the take's drive. Pre-flight has a time limit on a dead backup or mirror.
- The BACKUP button shows the live state of the backup.
- A lost device no longer follows into the next session. PATCH's ST pill moves no pan when the link is refused, and a PATCH drag gives each pair its own channels.
- LOCK holds for the empty mixer's Add tracks, a Finder open and the Meterbridge's clip clear.
- The Dante pill and pre-flight's Dante row read the input's name on a device pair, where they used to read the output's.
- A click no longer leaves Return able to press a transport button. The next-cue countdown keeps names in any script. Space and PLAY start from the same place and report when nothing plays. The header names an open session before it has audio.
- A mixer undo keeps a strip on its default patch. It used to leave that strip unpatched, whatever the undo was for.
- Undo after linking a stereo pair now undoes the link.
- Two strips sharing one stereo file can no longer be moved apart. Silence and a failed mix export used to follow.

### Fixed — console, surfaces, twin and sync

- Recalling a cue during Virtual Soundcheck no longer moves strips off their input channels, and a cue taken during VSC stores the show patch. Recalling one changes what Restore brings back.
- Connecting a desk this app can't repatch (WING, DiGiCo, Yamaha, Allen & Heath, SSL, Generic) no longer lights DESK ON SOUNDCHECK.
- STAGE and Restore Gains are reported as done only when the desk reads them back. No answer leaves SOUNDCHECK standing and says so.
- A clean return to STAGE stays clean after the link closes. A desk on card returns stays on screen through a relaunch and a session change, and restoring from another session updates the session that went to SOUNDCHECK.
- A saved routing value outside the desk's range is refused, and the file is reported as damaged.
- Mackie PLAY, the jog wheel, desk macro marker jumps, Scene Follow and timecode chase can no longer start a punch or land in one.
- Timecode chase obeys LOCK and waits for a session job.
- Trim-Follow follows the strip that listens to a desk channel, not the strip at that position.
- In capture daemon mode, the leader's STOP now reaches the twin follower. A leader that reattached to a rolling daemon take can re-link the follower's take.
- Virtual Soundcheck says which strips this device has no output for. A stream pair past the device says so.
- Linking strips during VSC restores them as one pair. A surface master fader move survives a relaunch, and a surface gets its full state on connect. Console names no longer change a locked session. Remote PLAY says when nothing played. A failed OSC or surface start says so. Create Session from Console rechecks LOCK and the open session before it builds.
- Master output Off keeps the meters and LUFS in stereo.

### Fixed — tools

- `verify_take.sh` passes a healthy session that holds Consolidate renders.
- `soak_monitor.sh` sees a dead window with the daemon alive, finds a take in any session root and container, counts only new crash reports from this app, and says when it watched nothing.
- `verify_reaper_export.py` no longer prints ALL VERIFIED when the DAWproject was not validated.

---

The next nine sections came in on 2026-11-02 and are in `9a40f54` and every later build on the development Mac (now `eca170e`). They are not in the mini's `281c6c0`. None of it has been tried on real hardware.

### Changed — after the design critique

- **VSC moved out of the view tabs** to the header's actions. It now asks first, keeps the output patch it replaces with the session, reads **VSC ON** while it is in force, and pressing it again restores. Each direction is one named undo step.
- **DESK ON SOUNDCHECK** shows beside the small clock and in pre-flight while a console-linked desk is on card returns.
- **The alarm banner moved to the top of the window.** It no longer pushes the mixer down, so no fader moves under the mouse when a drive fails. It lies over the wordmark and status line, covers no button, and lists the most serious trouble first.
- **A refused press is amber.** Red now always means a take is in trouble.
- **Pre-flight problems have a button** that opens the control that deals with them.
- **Armed R buttons are a deep red** and lift while the take rolls, so they no longer share the alarm's exact colour. EDIT's buttons now run I R S M, as the MIXER's do.
- **Strip meters carry a dBFS scale**, or ticks where there is no room. The master's scale uses the same marks: 0, 6, 12, 18, 30, 60.
- **The clock's health rows and the loudness line are larger**, and the status panel keeps one width whether or not a take rolls. The device format moved to its own narrow column, and a hot true peak is marked `!` as well as red.
- **The Welcome screen shows where the show lands:** the path, a Change button and the free space on that drive.
- VIEW left the EDIT rows. It now lives on the row's right-click menu. Strip width and GRID show only in MIXER.
- The type scale is 10, 11, 13, 14, 18, 22, 28 and 48, with nothing below 10 pt, and a gate holds it there. The header's grain and bevel are gone. Messages have real dashes and plurals, and the app says ZynForge wherever it names itself, the title bar included. The bundle stays `Zynforge Recording`, so an install keeps its settings, and macOS's own app menu and Finder still show that spelling.

### Fixed — screens that disagreed

- EDIT said `(unrouted)` for a strip the MIXER showed going to the master.
- PATCH showed one dot for a stereo strip, so its second channel looked free.
- The same drive read 23.3 GB on the clock and 25.0 GB in pre-flight. Sizes and speeds are decimal everywhere now, as Finder counts them.
- Time left is one figure in one format.
- Stereo strips sat 8 px off mono strips, so 0 dB wasn't level across the page.
- The small clock sat still through a take. It follows the take now.
- At XS a stereo strip's pan knobs were dots. They stack now, at a usable size.

### Changed — look

A full design pass for a dark FOH position. Bright colour now means something, and what you read at a show is larger.

- Selected and primary controls use one muted ember fill. Green is PLAY, meters and good status only, and red is RECORD and danger.
- Header chips are neutral until engaged. Armed strips lose their orange outlines, which now only appear on a rolling take.
- Channel colour stays in the strip header and spine, so meters and faders read the same on every strip.
- EDIT clips are dark, with the waveform in the track's colour. At a laptop window EDIT shows 8 full tracks instead of 6.
- The clock row is shorter, and the setlist row is hidden while the setlist is empty.
- A rolling take turns the whole clock plate deep red with a large REC. An alarm banner stays louder than that plate.
- Pre-flight is a left-aligned checklist, with problems first. Audio Device is calmer and tighter.
- Everything meant to be read reaches 4.5:1 contrast. Unselected choices look available, not disabled. Scrollbars are neutral.
- Export's track list is quiet rows with a tick.

### Added — status panel

- Master loudness finally has a place: LUFS momentary and integrated plus true peak, on the status panel beside the clock, at every window size and in both views. True peak turns red within 1 dB of full scale.
- One thin bar on the status panel shows how hard the disk is being pushed. It replaces the three bars, which no longer fit the shorter row.

### Fixed — look

- MIXER channel names were invisible at the default M strip size. The name is now the most readable thing on a strip at every size.
- The fader value no longer reads `0....`.
- PATCH numbers its columns the same way as MIXER and EDIT.
- A stereo pair on an even input shows its routing in MIXER.
- A refused RECORD is said once, in the banner, not in three places.
- EDIT clips are titled with the channel name, not the file name.
- Pre-flight no longer warns about an empty setlist, which is optional, or prints `322.924 min`.
- Session Settings has the dialog header every other dialog has, and the Control Surfaces hint is current.
- XS strips have a fader again, and narrow strips show routing and pan.

### Removed

ZynForge Recording is now a recorder and virtual soundcheck. After a census of every feature, the owner cut what did not serve that.

- **Mix:** VCAs, buses and aux sends. STREAM sends and StereoMix stay. An old session's bus strip loads as an ordinary strip.
- **Mix automation:** Volume, Pan and Mute lanes, Write, Trim, Suspend, curves, Automation Safe and the toolbar. PUNCH recording is not affected.
- **Tempo and click:** the tempo map, Tempo lane, TempoBar, TAP, time signature, cue tempo curves, Cue Fade, the click, Generate Click, the CLICK button and MIDI clock out.
- **Editing:** comp lanes, comp from selection, take actions and the TAKE chip, Strip Silence, Normalize, Tab to transient and the Scrub tool. A session with several takes still opens on its active take and saves them all.
- **Network:** the companion server with its state page, read-only confidence page and `/stream.wav`, and `tools/auto_stop.sh`, so an overnight soak now needs someone to stop it by hand. NDI, Session Mirror and cloud upload went too.
- **Analysis and formats:** AAF export, the Noise Report, spectral auto-name, the strips' mini spectrum, the phase meter and MP3 export. The QC report still gives the noise floor, and Write soundcheck report stays.
- **Dialogs and controls:** the Artist, Venue, FOH Engineer, Date and Notes fields, the MIDI surface Device Type box, the timeline strip, and buttons and dialog controls that did nothing.

### Changed

- Backup and Mirror Drives are one dialog, from File or the BACKUP button. Backup is its first row and now has its own format box. Its default stays WAV 24.
- Export All Tracks, Export Individual Tracks, Bounce Edited Tracks and Bounce Stereo Mix are one dialog, File ▸ Export ▸ Export Audio: Raw takes, Edited tracks or Stereo mix. Raw takes use the format you pick; the other two are always 24-bit WAV.
- Session Info is a read-only summary of the open session.
- A cue recall moves the playhead and sets the mix, and changes nothing else.
- Reaper and DAWproject exports carry a default 120 BPM in 4/4.
- Tab does nothing outside a text field, so it can't walk focus onto a routing combo or a transport button.

### Added

- A session from an earlier build that used any of the removed features opens, plays and saves. Before anything can overwrite them, its original documents are copied once to `Session File Backups/Before Feature Removal/`, and the status line says so. If that copy fails, the session opens but can't be saved until it works. Audio is never touched, and a session that never used these features is left alone.

### Fixed

- Changing Input or Output in the EDIT row now sets both sides, as MIXER and PATCH do, so the three views stay linked. The Output combo refuses during a take.
- Ctrl+Cmd+C runs Crop. Cmd+C still copies.
- The crash notice at launch counts only the recorder and its capture helper. A crash in another ZynForge tool is no longer reported as the recorder's.
- Save As, Move and Show Handoff skip half-written temporary files, and a waveform cache that can't be read no longer fails a copy, since it costs only a rescan. Any other file that can't be copied still stops the copy. The comparison in Show Handoff skips the same files.

---

Everything from here down to *Added — console and virtual soundcheck* came in on 2026-11-01. It is installed on the development Mac only, and not yet tried on real hardware.

### Fixed — punch and RECORD safety

- Clicking Loop no longer makes the next RECORD replace the take. Loop with nothing selected now loops the whole take without making a selection, and whole-take selections left in saved sessions by earlier builds are dropped when the session opens.
- A range arms a punch only if you selected it in this run, and only once. A range restored from a saved session still loops and edits but no longer punches until you touch it.
- A stopped playhead left inside a take no longer punches. RECORD appends unless the transport is rolling, a cursor is placed, or a range is selected.
- With the transport stopped, RECORD at a placed EDIT cursor now asks first. Return records after the take and clears the cursor, Replace From Cursor punches, and Esc cancels.
- PUNCH mode now punches the tracks armed at punch-in, as the R buttons show. It turns off when you leave the session, a strip move can't redirect it, and it can no longer end a normal take.
- PUNCH mode ends exactly at the out point, and a punch-in missed because of a save is reported.
- A remote RECORD (desk macro, OSC, companion, control surface, twin) never punches. It is refused and says why.
- A punch past the end of a shorter track stays where it was played.
- A punch longer than the AIFF/FLAC roll point lands whole, on every copy, and rolls back whole.

### Added — main window

- A pill beside the transport time shows PUNCH MODE, and warns whenever the next RECORD would replace audio.
- Pre-roll is back: Session Settings.
- The Generic OSC access token is now shown in the OSC panel.

### Fixed — main window

- LOCK now holds on right-click menus, the patch matrix and EDIT rows, and is no longer lost when the strips rebuild (GRID, for example).
- Cmd+Q and the close box refuse under LOCK.
- A take in trouble now shows in a red banner under the transport rather than muted header text. Refused RECORD presses show there too.
- Noise, QC and song scans stop when a take starts, write nothing, and never open a report over a take. RECORD never waits for a scan, and a second scan refuses.
- Console SOUNDCHECK patch and Restore Gains refuse during a take.
- A failed take no longer stops a remote STOP from stopping playback, and no longer follows you into the next session.
- The setlist bar clears when a session closes, Welcome's new session no longer inherits old cues, and a running cue fade stops when you leave the session.
- Session ▸ Patch and Meterbridge reuse their one window, and LOCK reaches it.
- The meterbridge stays open on a second display, survives a same-size session swap and follows renames.
- Pre-flight no longer shows green for a disk RECORD would refuse.
- The backup folder chooser no longer claims success when the folder was refused.
- Creating a session from Welcome at the device's rate no longer blocks RECORD, and a first launch on a non-48 kHz device raises no false alarm.
- A strip named "Click" keeps its R and I buttons.
- A session with no audio reopens instead of showing Welcome, and is no longer reported as failed.
- The first-run tour no longer sits under Welcome.
- A cue fade stops when strips move, and a cue's click refresh really happens after the take.
- Tap STOP again shows at once, even with other messages waiting.
- Virtual Soundcheck, Print Setlist and the soundcheck report wait for the take.
- Session Info shows the format in use. Help text matches the keys and the two-tap STOP.
- Quitting on a heavily loaded machine no longer risks a crash from a slow background thread being killed, and closing EDIT waits for its scans. A thread stuck on a dead drive makes quit wait instead.

### Removed — session dialogs

- Interleaved, Create From Template, the Stereo Mix I/O choice and a Templates hint in the session dialogs, none of which changed anything.

### Fixed — capture copies, crash recovery and the capture daemon

- One stalled drive no longer costs audio on the others: every copy now has its own writer. A copy that falls behind loses audio only on itself and is named in the banner and the report.
- A backup or mirror that fails any check no longer refuses RECORD: full, read-only, or a folder holding another session's audio. The copy is left out of the take and named in the banner and report, and nothing is written to it.
- RECORD waits only for the primary. Each copy opens on its own thread after the take starts, its buffer holding the audio meanwhile, so a sleeping backup drive no longer costs the opening seconds. A copy that opens later than its buffer lasts pads silence, in step, and is reported. RECORD refuses within 10 s if the session's own drive does not answer.
- A drive that stops answering no longer freezes the window or holds up STOP. Volume readings come from a separate thread for each destination, and the window and the daemon only read what those threads published. A drive that stops answering reads as stale, never as a confident number.
- A punch commits only if its capture is complete. If the primary lost audio during a punch, every copy goes back to the original, the punch audio is kept in Session File Backups/Unspliced Punch, and the banner and report say so. A hole in one copy leaves that copy on its pre-punch take, reported failed.
- A copy can hold STOP for at most 60 s of draining, as well as the 30 s no-progress limit. The primary finishes first and is never abandoned, so its punch, report and hashes never wait on a failing copy.
- A hole in the primary now counts as missed samples in the status, the report and QC. "The other copies have it" appears only when a healthy copy really exists.
- Primary and copies on one volume count as one volume in the time-left figure.
- Markers dropped during a take are written behind it by their own thread, so a stuck drive never delays M.
- A take's origination time is one reading per pass, so a slow drive or a late copy no longer gives one take several times.
- The disk warning and ring reading stay live while a drive is stuck, and the status line shows missed samples.
- AIFF 16 and 24-bit takes stay readable after a crash, and files left by older builds are repaired when a session opens.
- FLAC sessions left by a crash open without decoding every file.
- A crash during a continued take no longer leaves the new audio off the timeline.
- Losing the audio device during a take no longer freezes the app, leaves the button reading STOP, or skips saving the session.
- Auto-save no longer writes to the take's drive during a take.
- Moving a session, Save As and Show Handoff wait for integrity hashing to finish.
- If the capture daemon dies or its link drops, RECORD, STOP, the daemon toggle and Quit all keep working, and the window reconnects by itself. New: Session ▸ Recording & Sync ▸ Reconnect Capture Daemon.
- Slow daemon stops and starts no longer leave the window out of step, and daemon STOP no longer freezes the window.
- A capture daemon that cannot be reached at launch now says so plainly, with the reason.
- Reattaching to a rolling daemon take no longer opens Welcome over it.
- Markers during a capture daemon take land in that take's session.
- A refused RECORD keeps the previous take's failure on screen, a daemon refusal shows its reason, a refused continue leaves no empty part files, and a full drive is no longer read as unknown free space.

### Fixed — sessions and backups

- Auto-save and STOP can no longer overwrite a session's mixer with an empty one after a crash, a failed reopen or a reattached capture-daemon take.
- Reattaching to a rolling capture-daemon take now restores that session's strips, cues and settings. STOP then saves them rather than an empty session.
- A session whose mixer was already saved with no strips now opens with one strip per recorded track.
- Session backups always keep the newest mix that still has channels.
- Unchanged auto-saves no longer push older states out of the backups.
- Save As, Show Handoff and moving a session between drives could crash the app, because the copy buffer was too large for its thread's stack. It now lives on the heap.
- Opening the session that is already open no longer reloads it and loses unsaved changes.
- A damaged `session_mix.json`, `session_settings.json`, `markers.json` or `.zfproj` is kept under a dated name, you are told, and the newest good backup is offered. A damaged project no longer blocks saving.
- Changing the strip width or another preference can no longer undo a patch, name or gain change after a device restart.
- Auto-save now says so when the session's drive disappears, and Save, Save As and Import wait for the drive. Repeated failures are spaced out rather than repeating every 15 seconds.
- Save As, Move and Show Handoff work on read-only sessions after asking, and Save As and Move keep unsaved changes in the new copy.
- Remove Last Capture now removes the session you last recorded, names it, and moves it to the Trash.
- Cloud upload runs your command through a shell, finds Homebrew tools, and reports whether the upload finished or failed.
- File ▸ Open shows the real reason when a session does not open.
- A new session keeps its capture format if reopened before the first save.
- A RECORD press during an auto-save is held and starts when the save ends.
- A nearly full disk can no longer pass a truncated save as successful.
- Generate Click can no longer replace a recorded take, and renders at the session's sample rate, not the device's.
- `tools/auto_stop.sh` reports a successful stop as a success.
- `tools/verify_take.sh` with no argument verifies the capture the app last recorded and refuses to guess.
- `tools/verify_reaper_export.py` now fails a render that stops short.

### Changed — sessions

- Removing every strip from a saved session is refused. Use File ▸ New Session to start over.

### Fixed — editing and export

- Undo and redo no longer remove audio recorded since the undo step was made.
- Crop to Loop Range and Ripple Delete move markers, automation, the tempo map, cues and other takes with the audio, and undo as one step. A ripple on some strips moves those strips' takes and automation only.
- Crop rechecks LOCK, takes and session jobs when its button is pressed. Its dialog no longer suggests re-cropping to undo, and multi-part takes can be cropped.
- Bounce Stereo Mix and Export Songs ignore master MUTE. A silent mix or a solo left on is reported instead of plain success.
- Pasting clips copied in another session is refused.
- Show Handoff refuses a session with a clip outside its folder, and ignores `.DS_Store` files that appear during the copy.
- Detect Songs places markers at timeline positions, ignores audio cut from the arrangement, and is no longer held open by a click track. A stereo pair counts once.
- Export Songs cuts only at song and ordinary markers, not at Split, Range or scene markers. Undoing a split removes its marker.
- Comp over a locked clip is refused instead of playing both takes.
- Strip Silence keeps long fades, and treats a stereo pair or edit group as one.
- QC reports an unreadable take as failed instead of silent. The noise report's floor is the quiet parts of a track, and hum levels read in dBFS.
- Clip-menu Consolidate is a session job.
- A disk that fills during the last bytes of an export, bounce, consolidate or import is now a failure.
- Export All no longer reads INCOMPLETE after a native stereo pair is unlinked, and an uncreatable export folder reports an error.
- Strip names with `:`, `?` or `*` export to exFAT.
- AIFF's 2 GB and 4 GB limits refuse up front with the reason.
- Heal Separation reaches only a split near the playhead.
- DAW exports note a VCA solo.
- A corrupt `activeTake` loads safely.

### Changed — sample-rate conversion

- Sample-rate conversion on export and import is a windowed-sinc converter, with aliases about 100 dB down. It takes longer than the old converter did: a 3-hour 56-channel file set takes roughly 18 minutes under load. Same-rate exports stay bit-exact.

### Fixed — EDIT view

- Shift+Delete, D and Shift+click acted on one half of a stereo clip and skipped edit-group peers. Every clip command now reaches the whole strip and its group, and a nudge moves them all by one amount.
- With overlapping clips, moving or deleting a clip on a stereo row could move or delete a different clip on the R half.
- Cmd+X after a Range drag removed the channel with no prompt and cleared undo. It now clears the range after the usual confirmation, and Cut Strip asks before removing a channel.
- Automation point drags and curve bends never reached undo.
- Clear with the Lane on Click or Tempo erased every track's Mute automation.
- Arrow keys, Delete and right-click no longer reach automation the row does not show.
- A clip selection now stays on its clip. After undo, heal, crop or a take switch it drops instead of moving to a neighbour.
- EDIT drew the wrong waveform for consolidated clips and clips pasted from another strip.
- Reopening a session after a strip move or delete could draw other channels' waveforms.
- Saving and loading EDIT's waveform cache no longer stalls the app on long sessions. A failed write no longer replaces a good cache.
- Normalize could land on the wrong strip after a strip move. It now says when it fails, and its undo step cannot be lost to another edit.
- Take changes and Tempo lane edits are undoable, a generated click follows Tempo lane edits, and Delete Take asks first.
- A clip menu, take menu or rename dialog left open can no longer change the arrangement once a take starts.
- EDIT's R, I, M and S buttons now reach the edit group, as they do on the MIXER.
- Up and Down on an automation point keep its curve and bend, and no longer disturb a close neighbour.
- A Range drag or range key takes over from an older clip selection.
- Pasting a stereo clip onto a mono strip, or a mono clip onto a stereo strip, is refused.
- Automation pastes only into the kind of lane it was copied from.
- Marker rename and delete act on the marker they were opened on, and the ruler shows a new name at once.
- A marker jump or desk locate no longer pauses FOLLOW.
- After STOP only the rows that recorded rescan.
- Long sessions zoomed out no longer rebuild overviews on every repaint.
- During a take, un-armed clips stay on the ruler. A take started past the live zoom limit relays out at once. An unlinked stereo pair's R row shows its audio. The red REC label shows only for a take.
- Solo, Arm and strip paste are one undo step each, and redo restores them.
- A group fade or crossfade drag keeps each peer's other fade.

### Fixed — network and console

- Network JSON handling is hardened. Every network parser now shares one guard, including the capture link and the session mirror.
- A safety Mac mirroring a primary keeps its strips, routing and arms when the primary's status is unavailable or the primary has no session open.
- A flood of OSC packets can no longer freeze the app or fill a take with markers. Remote markers are limited to a rate a person could ask for, and the status line says when some were ignored.
- The X32 show patch is saved with the session before the console moves to card returns. A crash, a quit or Restore Gains can no longer lose it, and a desk already on card returns is never saved as the show patch.
- Console gains and saved patches stay with their session. Opening another session no longer lets Restore write the last show's values to the desk.
- A mistyped console address is refused at connect instead of stalling the app on every send. A console link now ignores packets from any other address.
- `/stream.wav` survives a Wi-Fi stall: audio drops and the stream carries on.
- MCU bank changes clear the previous bank's MUTE, SOLO and REC lights and names.
- The Yamaha link no longer sends a scene-recall command as a subscription.
- A leader restarted during a daemon take can enter the pairing code and re-link.
- Twin comparison now compares one pass with one pass, so an earlier one-sided take no longer raises false warnings.
- The twin link and the capture daemon no longer race on `session.report.json`.

### Fixed — engine, outputs and sync

- A stereo strip's STREAM send and bus sends now carry both channels. They reached the left half only, so StereoMix.wav and the bus had no right channel; a pair saved that way is repaired on open, from what the strip shows. On a mono bus each half carries half, so a centred source lands at the send's level and old sessions do not jump.
- Trim-Follow can no longer put a channel's whole preamp value on the outputs. A channel captured with no desk reading stays at 0 dB offset and is named on the status line, and any follow offset is limited to +12 / -30 dB. It never touches live input.
- Solo during a take no longer strips everything else out of StereoMix.wav and the stream bus.
- With strips patched 1:1 on a multi-output interface, the master mix and click no longer land on the first two outputs on top of those channels.
- Every loop wrap, locate and PLAY from a far position brings all tracks in together, with no audio dropped from the start of the pass. Edits that jump far inside a file, and overlapping clips cut from one file, play in full.
- MTC joined mid-stream no longer reads a time mixed from two frames, which jumped the chased playhead by up to an hour.
- A muted strip that is soloed is heard on the master while rolling, as it is on direct outputs and when stopped.
- A device smaller than the saved monitor pair keeps both sides of the mix.
- MIDI clock slaves follow a locate or loop wrap while rolling, and turning the clock on mid-play sends the position instead of a burst of pulses.
- An aux send level from a damaged session file is limited to the fader range.

### Changed — playback

- A locate or PLAY from a far position starts after a short silence, once every track is ready, instead of at once with tracks entering one by one.

### Added — outputs and sync

- Transport Sync: session start timecode, typed or taken from the first take's stamp. Chase says why when timecode falls outside the session, and no longer pins the playhead at the end.
- Stream Bus Output sends the stream bus to an output pair, saved with the session.
- Master output Off, and Let the Mix Share Outputs With Patched Strips for rigs whose first outputs are monitors.

### Added — console and virtual soundcheck

- **Scene Follow** (Session ▸ Console, off by default): outside a take, a console scene or snapshot recall moves the playhead to the marker of that name without changing the transport state.
- **Desk macro control** (Session ▸ Console, off by default): a console's macro keys can run RECORD, STOP, PLAY, PAUSE and marker commands over OSC, from one configured desk address, through the normal pre-flight, two-tap STOP and LOCK.
- **Stereo pairs from the desk**: creating a session from a connected X32 / M32 links its stereo pairs.
- **Create Session from Connected Console** button in Control Surfaces.
- **Save Console Log** (Session ▸ Console): the OSC debug log now covers the console link and the OSC listener in both directions, with sender, types, values and timestamps, keeps 50,000 lines instead of 200, and removes access tokens.

### Changed — console and virtual soundcheck

- A console scene recall no longer drops a marker outside a take. Scene recalls on the OSC listener now also use the scene's name when the desk sends one.
- The OSC debug log records messages that arrive under LOCK, and bundles and datagrams it could not parse.

### Added — capture metadata and dead-channel alarm

- Added: WAV takes carry their real time of day as a BWF TimeReference, on primary, backup and mirrors and on every part. Taken from locked LTC/MTC when chase is live, otherwise the computer's clock. `session.report.json` records `timeReference` and `timeReferenceSource`.
- Added: strip names inside raw files, as `sTRK1=`/`sTRK2=` in the bext Description.
- Added: the device clock source in pre-flight and the report, with a warning on an internal clock.
- Added: dead-channel alarm (channel fault, input stream lost, no signal yet) in the status line, `/confidence`, `/state.json` and the report.
- Fixed: a punched WAV lost its whole bext chunk. It now keeps the original take's stamp and text.

### Added — DAW handoff and song export

- Export Reaper Project: a plain-text `.RPP` with tracks, items, fades, clip gain, markers, tempo and relative audio paths. An unedited export renders in REAPER to match the session mix (measured: see testing.md).
- Export DAWproject: a `.dawproject` with audio referenced externally, for Cubase, Studio One and Bitwig. Schema-validated; not yet opened in a DAW.
- Export Songs: per-song mix and/or stems from marker ranges, in any export format, to `Export Files/Songs/NN - Name/`, with `Stereo pair = one file`.
- Verified Show Handoff includes both project files, listed in the manifest as generated.

### Added — Twin Recorder link

- **Twin Recorder link** (off by default; Session ▸ Network & Surfaces ▸ Twin Recorder). Two Macs, each with its own interface, disks and session, start and stop together and watch each other's health. The leader always starts first and a dead follower never delays it. Losing the network never stops or starts a take on either Mac; the header shows TWIN LOST. The follower runs its own full pre-flight and its refusal text shows on the leader. Sample rate, armed count and session name mismatches warn on both Macs and never refuse. Markers relay to the follower's own capture position. `session.report.json` gains a `twin` block on both Macs (peer, role, clock offset, link-loss intervals, the peer's final counts) and the leader shows a comparison line after both finalize. Protects against a computer, drive or interface failure, not an app bug. Not yet tried on two real Macs; see FIELD-TEST.md.

### Changed — Twin Recorder link

- `session.report.json` keeps a `twin` block through hashing and through a continued take.
- Socket framing and the JSON nesting guard moved to `Source/Network/LineSocket.h`, shared by the capture link, the companion and the twin link. No behaviour change.

### Added — Mac distribution

- `LICENSE` (all rights reserved) and `THIRD-PARTY-NOTICES.md`, which the DMG now carries.
- `tools/notarize.sh`: signs on a copy, inside-out, with per-binary entitlements, verifies, notarizes, staples and builds a DMG. Not yet run with a real Developer ID.
- The app now says why it uses the local network (`NSLocalNetworkUsageDescription`).

### Installed — October 29, both Macs

- Both Macs and a new universal DMG run `281c6c0` with its protocol-4 helper: every October bug-hunt fix, deferred lead-ins and exact split fades. Hashes, rollback paths and the startup observation are in [INSTALL.md](INSTALL.md); no recording was made at installation.

### Fixed — October bug hunt: engine and playback

- **A session prepared on a smaller device keeps its saved input patch.** Strips wrap onto the available inputs only while that device is in use, so the show rig records the right inputs (the wrapped patch used to be saved).
- **LTC chase decodes real timecode before showing LOCK**, detects 24/25/29.97/30 fps from the frame period, never locks onto tones or program audio, and drops LOCK when timecode stops. The LTC source strip follows a strip move.
- A locate made during playback (ruler click, marker, go-to-start, chase re-seek) is no longer occasionally ignored; loop-play wraps when the loop region extends past the end of the session.
- Editing automation during playback no longer makes automated strips click or briefly un-mute.
- Pans recalled by a cue or turned on an MCU V-pot survive adding a strip or a device change; linking two strips as a stereo pair brings the right half onto the pair's mute, fader, VCA, arm and routing.
- Cue fades and fader moves no longer rewrite the preferences file on every step.
- MIDI clock followers stop when playback reaches the end and resume from the right bar when playback starts mid-session.
- A fader or VCA pulled to -60 dB silences the strip whatever the other is set to; NDI audio frames carry proper timecode.

### Fixed — October bug hunt: EDIT view

- Clicking a Waveform, Markers or Click lane no longer adds, deletes or drags automation you can't see, or writes the tempo map; each row draws, labels and edits the same automation lane.
- Dragging an automation point over its neighbour no longer deletes the neighbour.
- Clip right-click actions on a stereo row apply to both halves, and on an edit group each track's own clip under the clicked one is changed, never whichever clip shares its index. Takes and comps keep left and right on the same arrangement.
- Deep zoom no longer freezes the UI: the waveform reads only the part of the take that is on screen.
- The "REC EDIT LOCKED" lock no longer flickers after STOP and holds until finalization and saving finish; a drag in progress stops editing when recording starts. After STOP, EDIT waits for the take files to finalize before rescanning, so the end of the take shows without reopening the session.
- A clip dragged past the end of the session stays under the mouse; a clip moved past its neighbour no longer shows a fake crossfade; a clip too narrow to show its gain handle no longer steals clicks.
- The waveform under automation lanes lines up with the audio; moving, deleting or relinking strips, or changing session, clears the clip selection.
- The ruler readout rolls 1:23.97 to 1:24.0 (it showed 1:23.10); Zoom to Selection puts the whole selection on screen, clear of the track headers.

### Fixed — October bug hunt: network and remote control

- One crafted UDP packet of nested OSC bundles from any host on the network can no longer crash the recorder: the OSC listener and the console link parse packets with a depth-capped, bounds-checked parser (`OscPacketReceiver`).
- The companion's RECORD button only starts recording; two taps during a take no longer stop it.
- Console trim readings that are not finite are ignored and the rest are limited to a real preamp range, so trim-follow can no longer drive soundcheck playback to full scale or NaN.
- A dropped Yamaha or Allen & Heath console connection is now reported and shown as disconnected instead of "up" for the rest of the show.
- A deeply nested command body sent to the companion is rejected instead of crashing the app; closed audition streams release their connection even while audio is stopped; quitting or restarting the companion no longer freezes for 5 s when a command arrives at that moment.
- Head-amp gains captured from an X32/M32 are range-checked, so a bad reply can never be written back to the desk.

### Fixed — October bug hunt: clip editing, analysis and file exchange

- Clear Range, Ripple Delete, Comp and Consolidate cut every overlapping clip at the range edges, so no clip keeps playing inside the range and Consolidate no longer doubles audio.
- Undoing a paste onto a never-recorded strip removes the pasted clip from playback, bounce and EDIT.
- Clips on strips above the last recorded track keep playing after a take stop or reload, and audio recorded onto such a strip joins its arrangement.
- QC, the noise report, song detection and Tab transients ignore `Track_NN_consolidated_K` renders and punch sidecars: no duplicate rows or phantom song markers.
- Channel-name CSV import keeps every name on its channel number, including blank-name rows, numbering gaps and "Ch 1"-style labels.
- Trimming a clip below its fade lengths shrinks the fades; Strip Silence no longer deletes muted clips.
- **Splitting inside a fade-in or fade-out no longer changes the audio:** both halves keep the original ramp, so the split plays and bounces sample for sample like the unsplit clip, including at the range edges of Clear, Ripple, Comp and Consolidate. Crop and Comp pieces play exactly what the source clip played there, instead of re-applying its fade at the cut. Healing two halves of a split fade restores the original fade, and cut/paste and save/reopen keep a split fade's ramp. (Older builds open such a session with the halves as ordinary fades.)
- The handoff timeline CSV lists the files each strip actually reads (stereo channel and every continuation part) and uses the learned house frame rate.
- Tab-to-transient covers the whole take (it stopped after 30 minutes) and lands where the edited arrangement plays each transient.

### Fixed — October bug hunt: punch, capture and session safety

- **Loop or a playhead jump during a punch no longer overwrites audio after the punch-out.** A punch take now locks the playhead and loop until it stops (`SessionPlayer::setSeekLocked`, set by `AudioEngine::startRecording`, cleared by both stop paths). Cue recall, marker jumps, nudges, EDIT/ruler clicks and the MCU jog no longer move it mid-punch (the mixer part of a cue recall still applies), and the transport Loop button refuses to turn on during PUNCH mode or any take.
- **A refused punch or continue no longer leaves its arm set.** Punch and continue arms are exclusive, and every refused start, in the recorder or the engine, drops the arm. Previously the next RECORD could run punch and continue together and splice silence over the original take on every copy.
- **New Session can no longer run under a live take.** All four paths (dialog, Welcome, CSV, console) are refused at `createSessionFolderStructure`; `clearSessionState` and `resetAllStripState` also refuse during a take. Previously a remote RECORD during the dialog meant the take was re-patched to identity inputs mid-show and STOP saved the wiped state over the session.
- **RECORD no longer waits for lead-in silence.** On a continue or punch, a newly armed track (or a backup/mirror added mid-session) needed silence up to the current position, and it was written before capture could start: GBs on a long take, freezing the UI while every track missed audio. Capture now starts at once and the silence is written after STOP, as its own part before the new audio; a crash in between is repaired when the session is next opened.
- **A rolling manual punch (and a PUNCH-mode punch-in) is spliced where capture actually began**, not where it was armed. The start work (opening every writer) takes hundreds of ms while playback rolls; the audio callback now records the first captured sample's playhead and the splice, the take clock and new-track lead-ins use it.
- **A punch that cannot be spliced no longer deletes the new audio.** The primary copy decides: a backup or mirror that cannot splice keeps its original take and is reported failed, while the primary punch lands. If the primary cannot splice, every copy goes back to its original and the new audio is moved to `Session File Backups/Unspliced Punch <time>/` on each copy.
- A selection punch stopped during its pre-roll is no longer reported (and permanently recorded in `session.report.json`) as a failed splice.
- Every refused record start now says why, instead of the generic "could not open writer files".
- A companion/OSC arm change that races a record start is refused instead of landing on the rolling take after its arm list was frozen.
- Capture daemon: the daemon now runs its message loop instead of sleeping, so an unplugged interface or a sample-rate change mid-take is detected (JUCE reports both through timers).
- New Session clears the previous session's undo history; Cmd+Z can no longer apply session A's clip and mixer edits to session B. The Undo/Redo status line names the step it actually undid.
- Session ▸ Analysis (noise, QC, song detection) refuses during a take or session job; song markers go through the same edit gate as every other timeline edit.
- Crash recovery: a daemon take is reattached before the recovery scan and never offered for Delete; Recover clears the crash marker only after the session actually opened, and reports the real error otherwise.
- The project-file lookup skips hidden files. (The reported AppleDouble `._X.zfproj` case did not reproduce: macOS's directory listing already hides those files.)
- Mixer and patch: stereo link/unlink during a take no longer re-pans the pair; "Delete channel" during a take no longer freezes the strip's meter; a linked input/output patch change during a take is refused whole instead of half-applied; Move up/down at the list edge no longer swaps the selected strips with each other; VCA Unassign clears both halves of a stereo pair; LOCK also locks the VCA panel and the floating PATCH and DEVICE windows.
- Closing the DEVICE panel without Apply only reverts a change the panel itself made, and only if nothing else has changed the device since.
- A tempo change during a take re-renders the click track once the take ends.
- Export refuses channel indices that went stale while its dialogs were open; layout changes during a session job are saved when the job ends instead of showing a false "Save failed"; moving a session no longer changes the default sessions folder; Close Session returns to the Welcome screen after a Finder open; the Welcome "Recent" list now lists recent sessions.

### Changed — remote control moved out of the audio engine

- The companion server, the console OSC listener (with its debug log and channel-name capture) and the MIDI control surface moved out of `AudioEngine` into `RemoteControl` (`Source/Network/RemoteControl.{h,cpp}`); 26 methods and about 215 lines left the engine. The engine still owns it, by value, so the remotes' lifetime stays inside the engine's. Callers use `engine.getRemotes()`. The control surface is now torn down before the rest of the engine instead of after most of it. A gate rule keeps the member by value.

### Changed — recorder start and stop are named stages

- `MultitrackRecorder::startRecording` (786 lines) is now a 30-line sequence of named stages sharing one `TakeStart` struct; `finishFinalization` (603 lines) is a 20-line sequence over `TakeStop` and a by-value `SessionReport`. The code moved unchanged except for one helper, `opensOwnCaptureFile`, that replaces four copies of the "armed, and not the right half of an armed stereo pair" test. No behaviour change: the full suite passes unchanged.

### Changed — one set of mix rules for playback and bounce

- The solo / mute / VCA gate, the stereo-pair automation rule, lane resolution, the post-fader mute, send gain, the pan law and master gain now live in `Source/Audio/MixKernel.h`, called by both the audio callback and the offline stereo bounce. Each path used to carry its own copy.
- A new test plays a session live and bounces it offline (fader, VCA, stereo pair, Volume/Pan/Mute lanes, pre- and post-fader sends into a bus, master fader, solo) and compares the two outputs sample for sample. A gate rule refuses a re-derived copy of any rule in the engine files.
- The bounce reads every strip's automation for a step under one lock instead of taking it up to five times per strip per step.

### Fixed — live automation ran one block late

- Live playback evaluated automation at the END of each audio block (the position after the player advanced), so every drawn move landed one block late (about 5 ms at 256 samples) and the live mix disagreed with the bounce. Lanes are now read at the block's start.

### Installed and cleaned up — October 5, both Macs

- Both Macs and the current universal DMG now use the verified `443c769` GUI/helper pair. Complete bundle hashes, universal architectures and strict signatures match. Removed 12 superseded items plus five temporary staging artifacts on the development Mac and three on the mini after verification; no old app rollback bundle remains. Sessions, recordings and settings were preserved. Both apps were launched without a new crash report; mini startup is waiting in CoreAudio initialization. See [installation evidence](INSTALL.md).` as you ship changes.

### Changed — EDIT strip reorder

- Dragging a strip's colour swatch in EDIT now shows a drop line where the strip will land, autoscrolls the track list near its top and bottom edges, and moves the strip **once, on release**. A strip can now move past a strip of a different width (mono past a stereo pair); stereo pairs always move as one.

### Fixed — playback automation consistency

- During playback, each audio block now reads a strip's volume, pan and mute automation once and uses the same values for its routed outputs, aux sends, stream feed and monitor mix. Previously an automation edit (or a running bounce) landing mid-block could make one block play the drawn curve on one output and the static fader on another.

### Fixed — UI timer disk polling

- The free-space readout no longer queries the session drive ten times a second. On a busy or slow external drive each query could stall the screen; it now refreshes every two seconds, or at once when the session changes.

### Fixed — RECORD pre-flight

- A RECORD press that is then refused -- device clock does not match the session, StereoMix has no stream sends, or the drive lacks 30 minutes of space -- no longer quietly rewrites the input routing of armed channels first. The routing auto-fix now runs only once every check has passed.

### Fixed — strip lifetime and mixer undo

- Removing strips, closing or opening a session, or an audio-device change that alters the input count can no longer leave a meter, spectrum or channel strip reading freed memory for a moment before the screen rebuilds. Strips now keep their track data alive until they are rebuilt.
- Mixer undo no longer rebuilds a full copy of the mixer ten times a second -- and no longer does so throughout every recording. It checks a cheap fingerprint and copies the mixer only when a change is committed.
- Mixer undo snapshots read strip names safely while a console or remote surface renames them.

### Fixed — session jobs and bounce

- Quitting during a track export no longer leaves the session stuck "busy". The export's cancel path skipped releasing the session-I/O reservation, so every later quit, save, open and edit answered "wait for the session operation to finish" until the app was force-quit. All session-file jobs (export, bounce, import, Save As, relocate, handoff, click render) now run on one worker that always releases the reservation.
- Bouncing stems or a stereo mix no longer freezes the whole app for the length of the bounce. The bounce held a lock that the screen-refresh timer also needs; it now captures the mixer state up front and renders without it.
- Clip, range, marker, automation and undo edits are refused consistently while recording, while a session file operation runs, and while the session is LOCKed, whichever surface they come from. Most of these checks previously covered recording only.

### Changed — stereo-mix bounce

- A stereo-mix bounce renders the mixer exactly as it stood when the bounce started. Mute and send changes made during a bounce no longer leak into the file part-way through (fader and pan moves already did not).

### Fixed — strip reorder

- A swatch drag no longer runs a full on-disk reorder for every row it crosses. Each step used to stop playback, detach the audio callback, rename every take file and rewrite the session documents on the UI thread; a stereo strip's second swap also ignored the first one's failure and could leave the pair split.
- EDIT rows rebuild when a move changes where a stereo pair sits even though the track and row counts stay the same, so EDIT and MIXER no longer disagree about which strip is a pair.
- EDIT waveforms refresh after a strip move made in the MIXER; a lane could show its previous occupant's audio under the new name.
- A failed EDIT reorder is reported on the status line.

### Fixed — October 5 follow-up review (`443c769`)

- Preserve ordinary recorded channels named Click; regenerate only explicitly owned reference media.
- Keep FIFO dropout silence at its true position relative to retained mono/stereo audio, including unequal drops, bounded gap-metadata saturation and continuation reset. Allocate daemon tracks before enabling callbacks.
- Merge Session Info & Notes into the latest project without reverting newer edits. Refuse malformed existing project JSON before changing sibling metadata. Recheck recording at import/bounce chooser completion and merge modern/legacy export tracks per track.
- Remove redundant settings replay when registering mixer undo; batch 27-track session reset from 163 settings transactions to five. Keep Space STOP available during pending saves while preserving LOCK and capture confirmation.
- Implement actual 32-bit float AIFF-C (`fl32`) for capture, export and punch. JUCE previously rejected that selection; final-header/flush errors now propagate to capture flags/reports or preserve the prior export/punch originals.
- Analyze every stereo channel and report unreadable analysis as an error. Respect FFT snapshot publication before channel classification.
- Require all requested console gain replies and refuse incomplete restoration. Preserve MIDI realtime framing through fragmented/SysEx traffic, separate Generic OSC credentials from payload arguments, and validate mirror layouts before mutation.
- Require acknowledged auto-stop finalization, revalidate the pinned session through retries, and remove the unused shared temporary token file.
- Full Release, TSan and ASan/UBSan/float-cast-overflow each pass 563 groups, with no failures or sanitizer reports; six auto-stop fixtures and both gates pass. The verified universal GUI/helper pair is installed on the development Mac with rollback retained. Normal startup was observed and the app left open; interactive latency, normal quit and physical recording acceptance remain open. Mini/DMG unchanged. See [repair evidence](docs/history/REVIEW-REPAIRS-2026-10-05.md) and [installation](INSTALL.md).

### Documentation — October 5 reconciliation

- Reconcile current build, protocol, startup evidence, test commands, architecture/STOP diagrams, component contracts and open field checks across the repository. Add a [documentation index](docs/README.md); retain historical counts and outcomes as dated evidence.

### Earlier October 5 S6 audit repair — historical verification checkpoint

- Move interactive metadata saves and local STOP media finalization onto owned workers; keep navigation responsive and preserve completion/failure state through required persistence.
- Retain remote STOP's confirmation, return an explicit pending result while finalization continues, and acknowledge only its completed outcome. Local completion now preserves primary/device/backup/mirror/recovery failures as well as report/punch/stereo failures. Surface cue-save failures and preserve newer unsaved changes.
- Keep the newest metadata snapshots across collision/clock changes; refuse linked backup roots, preserve external links/journals, and reject invalid retention safely.
- Repair report publication/deletion ownership, callback/status/stream races, imported/exported audio read failures, invalid automation/playlist boundaries and mismatched stereo-source rates.
- Generate capabilities from OS entropy, redact OSC secrets and authenticate capture transport with protocol 4. Upgrade the GUI/helper together; recorded audio/project formats are unchanged.
- Batch shared preference reloads/writes when clearing strips and remove both current and legacy persisted send fields. A deterministic red measured 1,537 full-reset reloads, 61 for ten slots and 36 surviving send fields; S4 targeted Release passes four groups with reset/range/growth reloads 5/5/10 and no surviving tested send fields.
- Frozen S6 passed full optimized Release, TSan and ASan/UBSan/float-cast-overflow: 519 groups each, zero failures, no emitted sanitizer reports. Builds, signatures, static gates and final no-device TERM/INT probes pass. Final bounded disk-full tests pass (5/0). At that checkpoint the verified S6 protocol-4 GUI/helper pair was installed and left closed, with its prior bundle retained. Its normal startup smoke was consent-gated by macOS microphone permission; physical long-take acceptance remains pending. The Apple leak comparison retains nonzero framework cycles. See [the evidence register](docs/history/AUDIT-2026-10-05.md).

### Fixed — 2026-10-04, STOP and save disk contention (`55d62eb`)

- Bound post-stop integrity scans to one background reader with cooperative disk yields; abandon superseded scans between reads.
- Lower waveform scan priority so post-stop reads yield to saves, playback and capture.
- Universal Release build, 440 passing test groups, both audit gates, strict signatures and affected-session UI/save smoke. Add hash equivalence and mid-file cancellation regressions. Diagnosed from a live stack sample on the development Mac's external ExFAT session drive.

### Installed and cleaned up — 2026-10-04

- Installed source build `c563b00` with its matching universal capture helper on both Macs. The build passed 438 automated test groups, both static gates, signatures and isolated startup smoke. Both installed apps launched and their executable hashes match the tested build.
- Published the current verified historical `c563b00` universal DMG (removed in the October 5 cleanup) and historical checksum (removed); copied and verified both on the mini. See [INSTALL.md](INSTALL.md).
- Removed 18 old app bundles, 14 old DMGs and 9 checksum files across both Macs at the user's request. Recordings, settings and source were preserved. Older entries below describe historical package/backup state; those local files no longer remain.
- Reconciled operational guides, architecture, test instructions and component references with the installed build. Hardware acceptance remains open.

### Fixed — initial October 3 audit

- Protected backup/mirror ownership, rearmed continuation alignment, synchronized pre-roll and capture layout compatibility; made source-copy/render failures visible and preserved originals on failure.
- Corrected session/VCA reset and persistence, input None, offline mirror retention, stereo aux rendering and throughput, edited continuation and legacy playback.
- Preserved grouped clipboard geometry, drag bounds, healing rules and automation shapes; enforced remote LOCK and stereo MCU gain; isolated every preferences writer during tests.
- All 28 findings have regression coverage. That initial build passed 424 groups; the follow-up below raises the full suite to 438. See [the complete fix record](docs/history/AUDIT_FIXES_2026-10-03.md).

### Fixed — October 3 follow-up audit

- Reject overlapping stereo links; preserve the valid stereo channel when the other input is absent; exclude generated click beds from recording append length.
- Finalize interrupted captures and close stereo mix files after audio-device loss. Recheck recording before deleting a session and block new capture while deletion confirmation is open.
- Preserve saved console stage routing across reconnects and persist capture gain references, including valid zero-dB references.
- Keep legacy root tracks playable after adding Audio Files media; render adjacent pasted mono clips; bound trims to source media and grouped edits to a shared movement.
- Feed live input into aux buses, apply VCA mute to post-fader sends, and detect auto-arm from input audio only with stereo-pair arming.

### Fixed — long-take H+ zoom ceiling, 2026-10-02

- Finalized EDIT sessions can now zoom to 512× instead of stopping at 16×. A five-hour take can reach a seconds-wide view, allowing the native detailed thumbnail to replace the overview. Live recording stays capped at 16× because its growing timeline multiplies component width.
- Timeline and tempo grid drawing now starts and stops around the visible viewport, avoiding a full-take tick walk on every repaint at deep zoom. A regression test covers zoom past the old cap and bounded tick work. The local universal build passed 404 test groups. The verified `dist/Zynforge-Recording-5026519-macOS-universal.dmg` (historical package; removed locally) was copied to the Mac mini; installation was deferred at that time and completed with the later `c563b00` build on 2026-10-04.

### Fixed — long-take waveform overview and cache, 2026-10-02

- At multi-hour zoom, EDIT draws a smoother sustained-level body from short peak windows while keeping actual transient maxima as thin markers. The five-hour Mac mini screenshot showed solid blocks after STOP in the same open app; sampled WAV audio had no full-scale samples. The display change does not modify audio.
- A cache older than its `Track_*` media is discarded on load. Starting a new take marks the old cache dirty, and STOP refreshes thumbnails before a complete scan can be saved as the final cache. Source commit `98a645e` passed 403 test groups; its verified universal DMG was installed on the Mac mini with a rollback copy. Physical visual acceptance of this change remains open.

### Fixed — unattended stop token capture, 2026-10-02

- The unattended STOP helper now recognizes the companion's copied `localhost` URL and the read-only confidence URL as well as `127.0.0.1`, so it can authenticate before watching a pinned take.

### Validation — five-hour Mac mini take, 2026-10-02

- A separate 55-channel take on the installed `d2c5858` build stopped normally after 5:00:11 using the authenticated unattended STOP helper. All 55 primary WAVs open at the final report's exact frame count; the report records zero missed samples, no capture/write failure and completed hashes. The user reported no Mac mini restart, but a later screenshot confirmed that its post-STOP waveform was blocky. Independent file re-hashing, timed live FOLLOW/zoom observation, backup validation and the exact 56-input rehearsal remain open. See [field evidence](docs/history/FIELD-TEST-2026-10-01.md).

### Fixed — long-take live waveform detail, 2026-10-01

- The live EDIT waveform retains original 256-sample peaks for the most recent portion of a rolling take while retaining a bounded whole-take overview. Pixel queries use absolute recorder-bin ranges, so a long recording no longer forces the visible recording edge to draw from heavily reduced peaks.
- A prior 55-channel, 10:42:37 Mac mini take passed primary-file and report checks but showed a blocky live preview that regained detail after STOP. The new build passed 401 headless test groups and was installed on the Mac mini. Its first five-hour run was interrupted by a recurring Mac mini kernel panic after about 2:43; no Zynforge defect was identified. A separate five-hour take later finalized cleanly, while detailed live UI acceptance remains open. See the [field evidence](docs/history/FIELD-TEST-2026-10-01.md).
- Packaged the verified universal `dist/Zynforge-Recording-d2c5858-macOS-universal.dmg` (historical package; removed locally) with a matching checksum file and capture helper.

### Fixed — capture continuation and finalization, 2026-09-30

- Repeated daemon START while recording is refused before changing the continued take's base position or clearing capture warnings. Status socket sends no longer hold the command lock while a peer is slow, so STOP can finalize audio.
- A continued session's report lists and hashes all on-disk parts, accumulates earlier capture warnings and elapsed counters, and records a failed SHA-256 pass. The local app surfaces asynchronous report failure after STOP; verified show handoff flags failed punches and report hashing for review.
- `verify_take.sh` rejects missing middle parts, unlisted takes, incomplete/failed hashes, capture-failure flags and reported frame counts that exceed the files. Valid WAV, AIFF, FLAC and complete continued takes pass its disposable fixtures.
- Unattended `auto_stop.sh` pins the live session from authenticated status, uses the actual capture clock, completes the two-tap STOP guard and exits unsuccessfully if stop cannot be confirmed. The main window has a minimum size that keeps recording controls accessible.
- The universal Release build passed 399 headless test groups with zero failures, was installed with a rollback copy, and was packaged as the verified `dist/Zynforge-Recording-672456d-macOS-universal.dmg` (historical package; removed locally). Physical long-take and device acceptance remain open; see the [capture-integrity fix record](docs/history/AUDIT_FIXES_2026-09-30.md).

### Fixed — audit follow-up, 2026-09-29

- Header keeps METERS, BACKUP, live capture status and sample-rate alarms visible at the normal window size; optional MIDI/Dante labels fit the remaining space.
- A daemon audio-device stop finalises the take and latches a visible device-loss alarm. The interruption is saved in the take report and flagged by verification and show handoff. Daemon audio load is measured in the callback, and the recording clock retains the last daemon position during link loss.
- Linked stereo export checks the source channel count before choosing interleaved or legacy two-mono handling. A missing or malformed mono partner fails instead of producing a partial stereo export.
- The take verifier validates WAV, AIFF and FLAC and rejects unlisted or duplicate take files. EDIT labels its locked edit state during capture. Startup splash delay is shorter so daemon status appears sooner.
- Universal Release build and exact installed copy verified; the source suite passed 398 test groups with zero failures. The built app passed an idle smoke launch. Physical-rig acceptance remains open.
- Packaged source `8d79ab8` as a new universal two-Mac test DMG with matching helper and checksum. The read-only mount matched the installed app and passed deep/strict signature checks.

### Packaged — two-Mac test DMG, 2026-09-24

- Packaged source commit `3e6104c` as a universal macOS 12.0+ DMG containing the exact tested installed app, matching capture helper, Applications shortcut and installation notes. The image checksum, mounted contents and app signature verified. The package is ad-hoc signed and unnotarized; real-device long-take testing remains outstanding. See [INSTALL.md](INSTALL.md).

### Fixed — codebase audit, 2026-09-24

- Import appends to the active session; with no active session it creates a unique folder and discards stale clip edits. Cancelled or unreadable imports roll back without redirecting the session. A continued recording exposes its new audio after existing splits, comps and trims; named, locked and end-trimmed clips survive same-session reloads.
- EDIT keyboard and toolbar mutations refuse changes during recording while navigation stays available. Daemon capture drives the EDIT clock, ruler, marker position and a coarse live waveform from fresh daemon status. LOCK also blocks editor, toolbar, cue, transport, master and remote transport controls.
- Export All reports missing expected sources, and stem bounce reports failed stems. The disk-time display uses the limiting physical volume. Keyboard time zoom and preset recall pause FOLLOW; snap moves from bare 4 to Ctrl+4 so cue 4 remains reachable.
- Capture refuses orphan continuation parts before opening writers. `verify_take.sh` accepts valid parts, rejects pending or incomplete SHA-256 manifests, and reports missing bases.
- The rebuilt source and exact installed app each passed 397 headless test groups with zero failures. The signed universal installation preserves the previous app for rollback; the existing DMGs were not replaced. Physical long-take and daemon interaction checks remain open.

### Fixed — long-take EDIT navigation, 2026-09-24

- EDIT zoom and FOLLOW remain clickable during a take while row and ruler edits stay locked. The H+/V+ controls have room for their full labels.
- A fresh recording keeps a stable time scale after the initial five-minute viewport and grows the timeline horizontally, so FOLLOW can continue scrolling on long takes.
- The live waveform now aggregates new peak bins at its current downsampled resolution. Three-hour takes keep their true sample position without overflowing the old display counter, and long continuations no longer allocate millions of silent display points.
- The local macOS universal Release build and installed app each passed 391 headless test groups. The installed app was updated with its matching helper after preserving the old bundle; existing DMGs were not replaced. A disposable real-device long take remains to be checked.

### Packaged — local macOS DMG, 2026-09-24

- Packaged commit `b2c1991` as a verified, ad-hoc-signed universal DMG containing the GUI and matching protocol-v3 capture helper. The old `0.2.0` DMG was not replaced. This DMG predates the installed long-take fix. SHA-256 and installation limits are in [INSTALL.md](INSTALL.md); this is not a notarized public release or physical-rig acceptance.

### Fixed — punch/recovery/import audit, 2026-09-24

- An interrupted punch restores the original track on reopen and archives a partial replacement instead of deleting the `.punchbase` safeguard. Punch start now refuses occupied sidecars and backup/mirror copies that lack the original take.
- Punches and continuations no longer prepend pre-roll audio; newly armed tracks get a silent lead-in so their audio starts at the correct session position.
- Selected-range punches capture at sample boundaries even for ranges shorter than one UI timer tick, suspend loop playback through punch-out, preserve post-roll and monitor the new input in place of the old take.
- Importing a source with more than two channels retains every channel as a separate mono track and rolls back that source if a channel fails.
- The source Release build and headless tests pass; real-device punch and physical-output acceptance remain pending. The **older `0.2.0` transfer DMG** still contains the earlier build; the separate `b2c1991` DMG and newer local installation contain these fixes.

### Fixed — manual punch file/session persistence, 2026-09-24

- A rolling in-app RECORD now punches at the live playhead rather than a stale edit cursor; a manual punch ends on one RECORD or STOP press. Normal live recording still requires two presses to stop.
- Punching keeps the original take's container/bit depth even if capture settings changed, so it does not create a second `Track_NN` base file. The splice keeps originals until all copies commit and reports rollback instead of presenting it as a successful punch.
- Local punch-out and normal local STOP now save the session project and mix metadata alongside the recorded audio. End-of-take continuation still creates a separate part by design.
- At this stage the universal source build passed 378 test groups with no failures, including primary/backup/mirror format-change punches. The older `0.2.0` transfer DMG still contains the earlier build; the later `b2c1991` DMG and newer local installation include this fix. Real-device punch acceptance remains pending.

### Fixed — live EDIT navigation, 2026-09-24

- Manual left/right timeline scrolling and horizontal zoom during recording or playback now pause playhead auto-follow instead of snapping back immediately. A visible FOLLOW control returns to the live edge; vertical track scrolling and waveform-height zoom remain independent. Enlarged the H/V zoom controls, made H+/H- reciprocal so they return exactly to fit-to-take, and documented the gestures in the in-app guide.
- Added regressions for manual versus automatic scrolling, follow reset on a new transport pass, and reciprocal H zoom. At this stage the source build passed 373 test groups with zero failures. The `b2c1991` DMG and newer local installation include this fix; the older `0.2.0` DMG does not.

### Fixed — audit follow-up, 2026-09-23

- Stale or disconnected daemon status no longer looks like fresh healthy capture; the companion reflects host-side mute, solo, naming and colour during daemon takes.
- Remote RECORD follows the active-session preflight and remote STOP uses the two-tap safety guard. The companion displays refusal/confirmation reasons; refused mute, solo and arm commands return an error instead of success.
- Backup pruning preserves reorder recovery journals. Huge multipart/track indices are bounded, and multipart read failures reach callers.
- Skipped mirrors appear in the capture report and trigger handoff review; legacy root-level audio can be verified. MP3 export timeout scales with take duration, and repeated clip sources open only once per update.
- Universal Release build passed 371 test groups with zero failures; invariant and design audits are clean. Physical-rig acceptance is still pending.

### Added — confidence monitoring and show handoff, 2026-09-23

- Added a token-protected, read-only confidence page for recording status, track activity, missed samples, writer health, and stale/disconnected warnings, with opt-in audible alerts. Daemon takes display daemon metrics rather than local-recorder figures.
- Added a background, cancellable verified show-handoff export with channel-map and timeline CSVs, per-file source/copy SHA-256 manifest, and an incomplete marker for interrupted copies. Source capture-report gaps remain explicitly flagged; the export does not certify the original take or external backup disks.
- Local universal Release build passes 364 test groups with zero failures and both static audits; phone/tunnel and full-size handoff field tests remain open.

### Fixed — master output mute, 2026-09-23

- Master mute now silences the selected speaker pair even when a direct strip or stream route shares those hardware outputs; unrelated direct/FOH outputs remain live.

### Security — capture handshake, 2026-09-20

- Capture protocol v3 requires a compatible Hello before the daemon delivers any command. Pre-handshake commands and version mismatches are rejected and disconnected.
- CaptureLink publishes connection state with atomic shared-pointer operations, removing the race between the server thread and command/status callers.

### Fixed — recording reliability follow-up, 2026-09-20

- Fresh recording refuses existing `Track_NN` media in every supported container unless continue/punch was explicitly selected, including unreadable-session recovery paths.
- Primary, backup, mirror, recovery-marker, report-write and disk-health failures remain visible through daemon status and STOP. STOP no longer reports clean success when finalization failed or capture may still be active.
- Backup/mirror destinations must open before being reported active; start-time skips and runtime write failures are latched. The backup path persists across relaunch, and disk-time estimates aggregate writers by physical volume.
- StereoMix records live stream sends even without physical stream outputs. An empty local stream mix and unsupported daemon StereoMix configuration fail before the take starts.
- Playback and destructive editing are blocked during local or daemon recording, including remote, MCU and timecode entry points. Failed daemon reconfiguration restores its audio callback.
- Strip Silence now analyzes the edited arrangement with gain/fades/source channels, stereo, multipart, and cross-track media; all-silent material becomes an explicit empty arrangement and locked clips remain untouched.
- Transient detection, Strip Silence, Normalize and Consolidate run on background workers and discard results if the session or source arrangement changed. Consolidate uses unbounded collision numbering instead of overwriting `_999`.
- Output mute and stream-send state persist per session, reset between sessions, and participate in mixer undo.
- Auto-save only advances its clean baseline after all metadata and the backup snapshot succeed; failures warn and retry after 15 seconds.

### Validation — 2026-09-20

- The universal Release build succeeds and the in-app runner passes **358 test groups with 0 failures**. The invariant audit, design audit and `git diff --check` are clean.
- At that stage, the bundle and matching protocol-v3 helper were installed at `/Applications/Zynforge Recording.app`. Hardware/show acceptance and Developer ID notarization remained pending. Full evidence: [2026-09-20 reliability fixes](docs/history/AUDIT_FIXES_2026-09-20.md).
- Application code commit `fe5280d` and its documentation-only delivery follow-up were pushed to `origin/main` on 2026-09-21. [GitHub run 35538818050](https://github.com/jeanpierreboutros-lang/ZynforgeRecording/actions/runs/35538818050) passed every Debug/Release build, test, audit and bundled-helper gate.

### Security — bounded remote input, 2026-09-15

- Companion HTTP now validates bounded raw request framing before decoding UTF-8, rejects duplicate/malformed/oversized content lengths, and survives malformed unauthenticated bytes.
- Timeline CSV exports neutralize spreadsheet formula prefixes. Session-copy and track-transaction path checks resolve symlinks and refuse traversal outside the session.

### Fixed — whole-project audit, 2026-09-15

- Daemon mode is authoritative for every transport, including OSC, Companion, STOP and Stop & Quit. Shutdown and metadata-finalization errors are reported rather than leaving a take rolling or presenting false success.
- Session/project/cue/report/journal text saves, track export, bounces, click rendering and audio import now stage to unique siblings and publish atomically; failures preserve the previous file and remove partial output.
- Save As is symlink-safe and cancellable. Session identity is pinned on load. Canonical `.zfproj` creation/selection is deterministic.
- Audio import and click rendering run on owned cancellable workers. Tempo changes render at exact sample boundaries; imports convert to the session rate and refuse destination collisions.
- Optional live stereo-mix recording has a user control and surfaces open/FIFO failure without sacrificing multitracks.
- Companion shutdown cancels queued commands; live WAV sizes cannot overflow RIFF fields; binary-response tests no longer decode PCM as UTF-8.
- MP3 encoder discovery no longer spawns a potentially blocking `which` process. Oversized experimental AAF properties fail by exception in every build.
- JUCE 8.0.4's bundled FLAC null-pointer arithmetic is patched deterministically with the current upstream guard.
- The capture helper is embedded and the final local bundle is sealed after embedding, so deep/strict signature verification succeeds.
- Guarded test preconditions that previously allowed a failed non-fatal expectation to become a null dereference; removed analyzer-confirmed dead code and narrowed the X32 route-setter closure while adding direct callback coverage.
- Raised the deployment target to macOS 12.0 because Xcode 27 rejects macOS 11 projects, and moved all macOS toolchain settings before `project()` so clean builds really target their documented floor.
- Replaced C++20 parenthesized aggregate initialization of JUCE scope guards with brace initialization so the supported Xcode 15.4 GitHub runner builds the same sources as Xcode 27.
- Updated the CI action pins to the current Node 24 release lines while retaining immutable commit hashes, removing the hosted-runner Node 20 deprecation warning.

### Validation — 2026-09-15

- A fresh macOS-12 universal Release build passes **350 test groups, 0 failures on arm64 and x86_64**; ASan+UBSan Debug passes 350/0. Xcode static analysis has no app-owned diagnostics. The 27-rule invariant audit and design audit are clean; deep/strict bundle verification passes.
- Application code through `df5ad36` is pushed to `origin/main`, [GitHub run 34986170067](https://github.com/jeanpierreboutros-lang/ZynforgeRecording/actions/runs/34986170067) passed its clean Debug/Release matrix, and that exact signed bundle is installed at `/Applications/Zynforge Recording.app`; the previous app is preserved at `/Applications/Zynforge Recording.app.backup-20260915-before-df5ad36`. Hardware/show acceptance and Developer ID notarization remain pending. Full evidence: [2026-09-15 audit report](docs/history/AUDIT_REPORT_2026-09-15.md).

### Fixed — recording and session integrity, 2026-09-12

- Reject primary/backup path collisions, including filesystem aliases. Freeze capture arms and protect session/input changes during local or daemon recording.
- Journal track moves/deletions across audio and metadata, retain removed audio, preserve stereo topology, UUIDs, sends, clips, takes and automation, and recover interrupted transactions. Clear stale undo/clipboard state after reorder.
- Preserve edits on import and empty arrangements on reload/export. Correct extended/cross-track playback, source-channel persistence, missing-media silence, take deletion, clip locks and automation snapshot replacement.
- Restore session capture settings/sample rate and portable UUIDs; correct marker naming, analysis menu dispatch, multipart/format analysis and loop-boundary rendering. Keep captured console gains stable during live updates.
- Configure the capture daemon explicitly; preserve earlier takes, acknowledge STOP truthfully, display daemon time/state and gate shutdown escalation on accepted Quit. Recovery lists now count media in `Audio Files`.

### Changed — validation and installation, 2026-09-12

- Capture protocol is **2**; GUI and daemon must be upgraded together. Local packaging includes `ZynforgeCapture` in the app's `Contents/MacOS` directory.
- Commit `44a309e` was pushed and installed locally with a rollback backup. Universal Release passed **320 test groups, 0 failures**. No new numbered public release was created.
- Added installation/rollback and planned SD5/56-input show-readiness guides. Hardware acceptance and a three-hour rehearsal remain pending; automated success is not sole-recorder show certification.
- Complete item-by-item resolution: [September audit report](docs/history/AUDIT_FIXES_2026-09-12.md).

### Fixed (whole-codebase remediation — 2026-08-18)

- **Session switches can no longer silently discard the open show.** New, Open, CSV, Console, templates and `.zfproj` document opens now share Save & Continue / Continue Without Saving / Cancel. A failed save cancels the switch, Close, Stop & Quit, or Save & Quit. Finder/command-line documents open their containing session, including when the app is already running.
- **Session open starts clean and restores in the right order.** Previous cues, playlists, automation, loop/mix/tempo and strip topology are cleared first; valid `session_mix.json` grows or shrinks the mixer to its exact count; malformed/missing mix state falls back to loaded audio. Playlists restore after default clips are seeded, so reopening no longer erases comp/edit state.
- **Save As is now a transactional clone.** It refuses non-empty targets rather than merging two sessions, saves the source before copying, copies on a cancellable joined worker, and switches only after the complete clone reopens. Cancellation/failure leaves the source active and cleans a newly-created partial target. Relocation gets the same guarantees, including a truthful warning when the destination is complete but old-folder cleanup fails.
- **Session structure cannot change under a background job.** Save As, relocation and both bounce paths gate recording, playback, strip mutations and competing jobs; bounces hold structure ownership, cancel/join on quit, and re-enable the UI on every completion path.
- **New sessions are fail-safe and template-correct.** Folder/subfolder/`.zfproj` creation is checked before clearing current state; names are collision-safe; the configured default template applies from Welcome and File New; choosing New Session from Template creates a new session instead of applying a layout destructively over the open show.
- **Autosave no longer misses real changes.** It writes on every configured interval because recordings, routing, cue recall and imports do not necessarily add an undo unit. Manual/auto saves now propagate failures instead of presenting success.
- **Capture fails closed.** Recording starts only when every armed primary writer opens; zero primary attempts or any partial primary failure aborts. A failed punch start restores every stashed original and cancels punch state. Remote recording also requires at least one armed, non-bus track mapped to a live input.
- **Multipart takes are complete or rejected.** Continuations sort by numeric part number (including `part100`), every reader/export/bounce/analyzer follows the full `ConcatReader`, and a missing leading, middle or trailing part refuses instead of returning plausible truncated audio. Cross-track clips follow the same rule.
- **Playback and long renders are race/overflow safe.** Session-player track vectors are locked across load/unload/callback access and every reader is primed before playback, preventing freed-reader access and staggered track starts. Streaming stereo/stem bounces keep 64-bit lengths; buffer-returning helpers reject timelines beyond `AudioBuffer`'s integer capacity instead of silently truncating.
- **Remote commands are authenticated and truthful.** Generic OSC state changes require a per-start token shown when listening begins; console dialect input is read-only for arm/mute/transport. Companion transport commands execute on the message thread, wait for the actual engine result, and return conflict/timeout errors instead of unconditional success.
- **Network edge cases no longer desynchronise.** MIDI-over-TCP preserves running status across socket reads and ignores interleaved realtime bytes correctly; Companion timeouts, ConsoleLink deadlines and SessionMirror clocks are wrap-safe; SessionMirror mirrors exact zero/non-zero topology, stereo/name/colour state, and reports real server errors.
- **Offline tools report real failure.** MP3 export kills a timed-out encoder and removes the partial output; song detection owns its captured session data; QC/noise/transient/export/bounce paths reject incomplete takes rather than silently analyzing less audio.

### Changed

- UI text now uses the native macOS sans-serif. JetBrains Mono remains bundled for fixed-width readouts. The two files previously named as Inter fonts were HTML error pages rather than valid font binaries and have been removed.
- Import wording now states that files append to the current session. Active-session deletion clears all session state before returning to Welcome.

### Verification

- Release Universal binary built cleanly; **306 test groups / 0 failures**; design audit, invariants audit and `git diff --check` clean.

## [0.2.0] – 2026-08-14

First tagged build since 0.0.1. Everything below shipped between those two points; the headline changes are **multi-console support** (five desk families, with anything that could alter a desk gated behind a handshake), a **non-destructive clip editor with take comping**, and a long hardening series — six audit passes whose findings are all fixed, plus two CI gates that now fail the build on the bug *classes* those passes kept re-finding in new places.

The in-tree version had read `0.1.0` since the beginning without ever being tagged or released, so this cut skips it.

### Fixed (Network folder audit — 15 findings, 2026-08-14)

- **A console dropping its TCP link aborted the whole app.** The Yamaha and Allen & Heath transports' reader clears its own run flag when the peer closes, and `disconnect()` early-returned on that flag *before* the join — so a finished-but-unjoined `std::thread` reached its destructor, and destroying one calls `std::terminate()`. No crash dialog, no save. It fired on the next Connect, profile change, or quit after a desk power-cycled or a switch rebooted. `CaptureLink` had already been bitten by this exact thing and documented the lesson; the newer transports repeated it. **Now unconditional: the flag decides whether to do work, never whether to join** — and a new gate rule enforces that, which immediately found two more sites written the same way.
- **The companion server could read freed memory.** `/cmd` and `/state.json` run on worker threads that range-checked the track count and then indexed it — while the message thread can shrink that vector, freeing `TrackState`s, on any session open or strip delete. `condemnAllStrips()` closes this for the UI, but it detaches *components*; it does nothing for a network thread. The recorder now has a structure lock that every off-audio-thread reader takes.
- **Console scene markers stopped working ten seconds after connecting.** The X32's `/xremote` subscription expires after ~10 s and was sent exactly once, on connect. So the feature the docs lead with — every scene recall dropping a named marker — worked briefly and then silently died for the rest of the show. The link now runs a heartbeat that renews it (and folds in the reply-timeout watchdogs).
- **A stray routing reply could strand the desk on card returns.** Completing the patch stash counted *replies* rather than *distinct blocks*, and we subscribe to pushed updates — so one unsolicited routing message during the read window finished the count with an incomplete stash. The desk flipped to card anyway, and leaving soundcheck then refused to restore. Also range-checks the block index off the wire, as the head-amp path already did.
- **Mute / solo / arm from a phone, OSC, or a control surface only updated half a stereo pair.** Pair mirroring lived solely in `ChannelStrip`, so every non-UI entry point left one leg in the opposite state. There are now pair-aware engine setters and all three remote surfaces go through them.
- **Session Mirror has never worked.** It fetches the primary's `/state.json` with no access token, and the companion 401s every tokenless request — so it parsed a plain-text 401 as JSON, reported "bad JSON payload" forever, and the UI said "Mirroring…" regardless. It now asks for the token (accepting a pasted URL), refuses to start without one, and names the real failure when the primary rejects it.
- **One dozing GUI could wedge the capture daemon.** A blocking write to a peer that's alive but not reading held the write lock, and the status pump and accept loop queued behind it. The lock is now timed so other writers fail fast, and superseding a client closes its socket outside the lock — which is what interrupts the stuck write.
- Smaller: a transient accept error no longer silently stops a server accepting while it still reports itself running; an unknown `/cmd` action returns 400 instead of `{"ok":true}`; the remote-audition stream and the NDI feed now follow a device sample-rate change instead of playing the rest of the show at the wrong pitch; MIDI framing handles running status (NRPN sweeps were being dropped) and system-common message lengths; an SCP string argument with a quote in it can't corrupt the line; the OSC transport's connected flag is atomic; NDI no longer leaks its sender and dylib when a runtime resolves `send_create` but no audio entry point.

**Came back clean:** the HTTP request parser (header/body caps, deadline, incremental terminator scan, byte-level buffering), the companion token gate (per-start UUID-sourced token, constant-time compare, enforced on every endpoint including the audio stream), worker lifecycle (owned not detached, sockets closed before join, capped, reaped), the stream ring's lap-detection resync, and `ConsoleTransport`'s liveness token against late deliveries.

### Fixed (the seven files the dialogs pass had only swept — 14 findings, 2026-08-14)

The previous pass read the dialog classes but only grepped `ZynForgeLookAndFeel`, `Icons.h`, `ExportDialog`, `ClickSettingsDialog`, `MirrorDrivesDialog`, `TimecodeSyncDialog` and `SessionPropertiesDialog` for known hazards. Reading them properly found the worst bug of the whole audit series.

- **A mirror drive could overwrite the take it exists to protect.** A mirror writes to `root/<session>/Audio Files/Track_NN.<ext>` — the same shape the primary and backup use — so a root that happens to be the session's *parent* resolves onto the take's own files. The picker opens at `~/Music`, sessions live in `~/Music/Zynforge Sessions`, and a new mirror row defaults to WAV 24-bit like the capture format: "mirror into my sessions folder" put **two writers on every take file for the length of the show**. Nothing validated the root. Now `MultitrackRecorder::mirrorRootRejection` refuses a root that holds the session, sits inside it, duplicates another mirror, or is the backup destination — enforced both in the picker (with the reason on the offending row) and at record start, so a bad config restored from settings can't bite either.
- **A mirror that never opens is now reported during the take.** A skipped mirror creates no entry, so `anyMirrorFailed()` structurally could not see it — you could run a whole show believing you had a copy you didn't. The banner now warns.
- **Editing mirrors mid-take was silently discarded — and persisted anyway.** The recorder correctly refuses the change; the engine saved it to settings regardless, so the settings file claimed a redundancy the live recorder wasn't providing, and it "started working" after a restart. `setMirrors` now reports the refusal, persists nothing, and the dialog greys its controls and says why while a take rolls.
- **"Generate click track" mid-take killed the click and generated nothing.** It switched the live click engine off, saved that, and closed — all *before* calling the generate path, which refuses while recording. The drummer's click went silent mid-song for a file that was never written. Generation now happens first and nothing is committed unless it succeeded.
- **Every ON-state toggle chip painted its letter white**, ignoring `brand::onSignal`. That's right only for record red: solo `#FFD64D`, monitor `#4AD878` and mute `#FF7733` all want black. White on solo yellow is about 1.2:1 — an unreadable **S** on the chip you scan mid-show. The design gate could not catch it because it excludes `Theme/`, which is exactly where a wrong constant does the most damage; a new invariants rule now covers that gap.
- **Export defaulted to 48 kHz regardless of the session rate**, silently resampling every 44.1 / 88.2 / 96 kHz session — `TrackExporter` has a deliberate bit-exact path for matched rates and the default sent you off it. The dialog now preselects the session's own rate (adding it to the list when it isn't a standard one) and says plainly whether a conversion will happen.
- **Session Properties' "Session name" field was a dead control** — it wrote a value only that dialog ever read back, while the folder name is what the title bar, status line, recent list and `.zfproj` all use. It is now shown read-only alongside a pointer to Save As, rather than looking like a rename that does nothing.
- Smaller: Cancel in Session Properties reported result code 1 (Save); six text fields there had none of the documented focus/Return wiring; the mirror list is now scrollable and capped (past ~6 rows it used to collapse to zero-height rects — you could neither add nor remove); `drawAlertBox` had a comment describing the opposite of the code beneath it and ignored the layout rect JUCE gave it; `Icons.h` scaled non-uniformly (stretching any glyph in a non-square rect) and drew the meter bars on four different baselines; two dead members in `ClickSettingsDialog`.

**Came back clean:** none of the seven cache a `TrackState&`, capture raw `this` in an async callback, sort, or glob takes; `TimecodeSyncDialog`'s LTC strip index round-trips correctly and the chase service is properly recording-guarded; JUCE's `BailOutChecker` makes the mirror row's delete-from-its-own-callback legitimate.

### Fixed (dialogs + Theme audit — 6 findings, 2026-08-13)

The last unread surface. Smaller than the previous passes, but one item is a show-stopper.

- **The DEVICE panel could silently stop a live take.** `onDeviceChanged` / `onSampleRateChanged` / `onBufferSizeChanged` each called `setAudioDeviceSetup(..., true)` immediately on combo change with **no recording guard anywhere in the file** — and a device restart runs `audioDeviceStopped()` → `recorder.release()` → `stopRecording()`. The panel is a *non-modal floating window* that can already be open when RECORD is pressed, so nudging the buffer-size combo mid-show ended the take. Every mutating path is now guarded, the Cancel/destructor revert (which also restarts the device) is skipped while rolling, and the four device combos grey out with an explanation the moment a take starts.
- **Adding this as invariants rule 8 immediately found three more unguarded sites** that reading had missed: `applySessionSampleRate`, and both new-session device pushes in `MainComponentHelp`. All guarded.
- **The Local Storage button lied about which drive it pointed at.** `compactPath` prepended `~` unconditionally, so `/Volumes/RECORD/Sessions` displayed as `~/Volumes/RECORD/Sessions` — on the exact control that tells the engineer where the take lands. (`NewSessionDialog`'s copy of the "identical" helper had already diverged and was correct; only the Welcome dialog's was wrong.)
- **`MarkerListDialog` and `TimelineStrip` captured raw `this`** in async menu / modal callbacks, against the SafePointer convention every other dialog follows — closing the dialog while a rename was open dereferenced freed state.
- **A device below 44.15 kHz displayed as "44.1 kHz"** in the New Session / Welcome rate picker; it now picks the nearest offered rate.
- **`NoiseReportDialog`'s sort comparator now floors non-finite keys**, per the documented strict-weak-ordering rule. Not currently reachable (the analyzer clamps its inputs) — but the comparator shouldn't *depend* on that; an unfloored NaN is the hardened-`std::sort` SIGABRT that crashed the recovery dialog once already.

**Came back clean**, worth recording because these are the classes that bit elsewhere: all three sortable dialogs use the correct swapped-operand pattern; `SessionRecoveryDialog` / `ControlSurfacesDialog` bounds-check every row index; PatchPage rebuilds its logical-strip list fresh per call so it has no stale-index exposure despite being a floating window; AlertWindow ownership is balanced across all 27 sites.

### Fixed (integrity manifest could describe the WRONG take — 2026-08-13)

`session.report.json` — the SHA-256 manifest that proves what was delivered — could end up describing a **previous** take.

`stopRecording` writes the report synchronously, then hashes the audio on a background thread and rewrites the report with the SHAs. Two takes stopped close together put two hash threads on the same file and **the slower one won**. Worse, a punch splice REPLACES the take on disk while an earlier take's hash thread may still be reading it, so that thread hashes a file mid-replacement and writes a value matching nothing at all.

Each stop now claims a report generation **keyed by session and process-wide**, and a background write is dropped once a newer stop has claimed one. Process-wide matters: the racing stops are frequently different recorder instances writing one session, which a per-recorder counter doesn't serialise (that was the first, insufficient version of this fix).

Found because it made *Punch record / session report length + SHA describe the SPLICED file* flaky — roughly 1 run in 5. 15 consecutive clean suite runs since.

### Added (multi-console support: transport seam, read tier, handshake gate — 2026-08-13)

Console control was welded to `juce::DatagramSocket` + OSC, which capped support at "OSC desks only" — so DiGiCo / Yamaha / SSL / A&H could only ever be honest stubs. Rebuilt around a **transport seam**, with the value-dense read-only features generalised across families.

- **`ConsoleTransport` + three implementations.** `OscUdpTransport` (X32/M32, WING, DiGiCo), `TextLineTransport` (Yamaha SCP — ASCII lines over TCP), `MidiTcpTransport` (Allen & Heath — MIDI over TCP). A `ConsoleMessage` (address + typed args) is the neutral unit; transports own bytes and framing, `ConsoleDialect` owns the wire dialect, `ConsoleLink` is left as pure state machine.
- **READ TIER — the two things a recorder actually wants from a console, on every supported family:**
  - **Channel names** land on the matching strip, so takes arrive labelled instead of "1, 2, 3".
  - **Scene / snapshot recalls drop a named marker**, which is what makes a show navigable the next morning.
  Both are read-only and cannot change a desk, which is why they're safe to ship for consoles nobody here owns.
- **New console profiles:** Behringer WING, DiGiCo SD/Quantum, Yamaha CL/QL/RIVAGE/DM, Allen & Heath dLive/Avantis/SQ. Each declares its transport, capabilities and dialect honestly.
- **Connect-time handshake, and a hard write gate.** On connect the link sends the dialect's probe; a parseable reply confirms the address model. **A dialect we don't already trust cannot WRITE to a desk until that handshake succeeds** — repatch, head-amp capture and restore are all refused with an explanation, and the menu items grey out. The X32/M32 reference dialect is trusted (documented protocol, encode/parse pinned by tests) and behaves exactly as before.

**Read this before trusting any of it:** only the X32/M32 address model is trusted. WING, DiGiCo, Yamaha and A&H dialects were written from published protocol conventions with **no hardware to verify them against**. The plumbing (framing, tokenising, encode/parse, the gate) is tested; the dialects are not. That asymmetry is deliberate and enforced in code: a wrong guess degrades to "read-only, no console control", never to writing garbage into someone's show. `Source/Tests/ConsoleTransportTests.cpp` (7 groups) covers SCP tokenising, MIDI framing across split reads and SysEx, per-family parse, and the refusal itself. **293 test groups / 0 failures.**

**Also fixed:** `ConsoleLinkTests` indexed its captured-message vector without a size check, so a regression that changed the message count **segfaulted the test binary** — aborting the suite and hiding every test after it. A failing assertion has to stay a failing assertion.

### Added (invariants CI gate) + Fixed (bug-class sweep — 5 more open sites, 2026-08-13)

Four audit passes each found the *same bug classes* re-violated in new places. This change attacks the class instead of the instance.

- **New `tools/invariants_audit.sh` — a second CI gate, alongside the design audit.** Seven rules, each with at least one shipped defect behind it: every consumer of a cached `TrackState&` must expose a detach hook *and* be wired into `condemnAllStrips()`; no `getTrack()` bounded by a player-derived count; `TrackState::name` written only through the locked setter; no `.wav`-only `Track_*` globs; bare `Track_*` globs must exclude `.punchbase` sidecars; the sessions root resolved only via `AudioEngine::getSessionsRoot()`; no bare `reload()` on the shared settings file; offline renders using `automationValueAtOffline`. Runs in CI before the build and in a pre-commit hook (`tools/install_hooks.sh` — hooks aren't tracked by git, so each clone installs once). **Every rule was verified to go red against an injected regression** — two of them were initially blind (a commented-out call and an unrelated comment satisfied the check) and were fixed before landing.
- **The sweep that produced it found 5 more open sites in classes already "fixed" elsewhere:**
  - **The floating meterbridge was never condemned.** Third component caching a `TrackState&` on its own timer, rebinding only on its 12 Hz tick — a *wider* freed-memory window than the MIXER and EDIT ones already closed. `condemnAllStrips()` now condemns all three.
  - **A crash-orphaned punch sidecar was loaded as part of the take.** `Track_NN.punchbase.<ext>` puts the marker before the extension, so it slipped through `SessionPlayer`'s suffix filter, sorted *before* the real take, and was concatenated as part 1. Same blind spot made it a phantom row in the noise report (whose comment claimed it was excluded — the extension test never could).
  - **Crop's multi-part guard was `.wav`-only**, so on a FLAC/AIFF session it never saw the continuation parts and went ahead on exactly the take it exists to protect.
  - **A second unlocked `TrackState::name` write** (the strip menu's "reset name") still raced the companion server's locked read.
  - **The transport bar's fallback record path** still hardcoded `~/Music/Zynforge Sessions`, ignoring the Local Storage override.

### Changed (the EDIT row is now testable, 2026-08-13)

`EditPage::TrackRow` is a **public** nested declaration. It was private, with its ~4,000-line definition in a header only `EditPage.cpp` includes — so the three mouse handlers, every hit-test, the routing combos and the meter lifetime were structurally unreachable from the suite, and two consecutive audits found defects there that could only be smoke-tested. New `Source/Tests/EditTrackRowTests.cpp` (5 groups) covers the meter-condemn contract, the stale-index guard, and odd/even/unrouted stereo routing display. **286 test groups / 0 failures** (281 → 286).

Two things surfaced while writing those tests and were fixed:
- **Cross-test pollution.** Every test-mode `AudioEngine` shares one throwaway `.settings` file, so a `setTrackStereo` / routing write in one suite persisted into the next one that called `applyPersistedStripState()` — this genuinely broke *Player maps files by Track_NN index*. Test isolation from the *user's* settings was already asserted; isolation *between tests* was not.
- **An inconsistency in the odd-stereo-routing fix**: the on-demand combo entry didn't carry the `(off)` suffix the regularly-built entries do, so it was the one item in the list undecorated.

### Fixed (EDIT-view audit — 16 findings, 2026-08-12)

The follow-up pass the 2026-08-11 hunt deferred: `EditTrackRow.h` (4,087 lines), `EditPage`, the time ruler and the MIXER strip where the two views are supposed to stay linked. **16 defects** — 2 high, 7 medium, 7 low — all fixed. Build green, **281 test groups / 0 failures** (278 → 281, `Source/Tests/EditViewFixTests.cpp`), design audit CLEAN, smoke-tested.

**High**

- **The EDIT view never stopped its meters before a TrackState was freed.** Each `TrackRow` owns a `LedMeter` holding a `TrackState&` on its own timer, and the rows only rebuild on EditPage's next 24 Hz tick — so every recorder-vector shrink (session open with fewer tracks, Close Session, New Session, apply template, delete strips, New-from-CSV) left EDIT reading freed memory for up to a tick. `LedMeter::detach()` existed for exactly this and was only ever wired to the MIXER's `ChannelStrip::invalidate()`; `condemnAllStrips()` now condemns **both** views, and the row's 24 Hz poll carries the same stale-index guard `paint()` already had.
- **Dragging an automation point past a neighbour consumed the neighbour.** The point drag re-adds the point at its new position, but never re-resolved `draggingPointIdx` — and the lane is kept sorted, so the moment the dragged point crossed another the stale index referred to a *different* point, which the next drag event deleted and dragged to the cursor. Drag one point across three and you ate all three.

**Medium**

- **Reopening a session with the same strip count silently bypassed the waveform cache.** `timerCallback` assigned `lastSessionDir` *before* calling `refresh()`, which gates the `WaveCache.wfm` load on `sessionDir != lastSessionDir` — already false. Only a track-count change still loaded it, so a 32-track show opened next to another 32-track show re-scanned every WAV. The load now gates on its own marker and can't be defeated by caller ordering (it also stops the double-load when both branches fire on one tick).
- **Edit-group clip edits broadcast this row's clip INDEX to its peers.** Trim, move, fade, clip-gain (drag *and* Alt-click reset) and click-selection all reused the source index, which is only meaningful inside one track's list — a peer with a different arrangement got the wrong region edited. They now resolve the peer's own clip by timeline overlap (`clipIndexAtMidpoint`) and skip a peer that has nothing there.
- **The empty-session lane span disagreed with the ruler.** Ruler, edit cursor and markers lane used 300 s; the automation lane's paint *and* hit-test used 60 s; the tempo lane hardcoded `48000 * 60` (so 30 s of real time at 96 kHz). A point placed under the ruler's 2:30 mark was stored at 0:30. All four now share `notionalEmptyLaneSamples()` in the new `Source/UI/EditTimeline.h`.
- **A stereo pair at an odd physical index showed blank routing combos.** Stereo rows list only even start channels (ids 2, 4, 6 …) but the selection is `routing + 2`, so an odd routing selected an id that didn't exist and cleared the box. The real entry is now added on demand so the patch is always visible.
- **The EDIT swatch colour picker didn't mirror onto the stereo partner** (the MIXER's already did), so recolouring the same pair from the two views left their stored colours diverged — visible in PATCH and after an unlink.
- **Renaming a stereo pair never mirrored onto the R half, in either view.** The R track kept its old name in `session_mix.json` and showed it the moment the pair was unlinked.
- **Both rename handlers wrote `TrackState::name` unlocked**, racing the companion server's `getNameThreadSafe()` on its worker thread (torn / freed `juce::String`). Both now go through the locked setter.

**Low**

Crossfade drag now broadcasts to edit-group peers like every other clip edit (it was the one that stayed local) and refuses a degenerate ≤ 2-sample overlap that inverted `jlimit`'s bounds into a negative fade · a wave-pane click that arms no drag no longer opens an undo snapshot it never commits · `list` is guarded in the two places that dereferenced it unchecked · the reorder drag bounds-checks its walking index before `getTrack()` · `decimateInPlace` carries an odd tail element instead of dropping it · quit skips the wave-cache write when the timer already saved this session.

### Fixed (whole-codebase bug hunt — 36 findings, 2026-08-11)

A read-through of the audio core, recorder, player, clip/bounce engine, session IO, main UI control paths, the network layer and the capture daemon turned up **36 defects** — 4 blockers, 7 high, 13 medium, 12 low — all fixed in one pass. Build green, **278 test groups / 0 failures** (269 → 278: nine new regression tests in `Source/Tests/AuditFixTests.cpp`), design audit CLEAN, smoke-tested.

**Blockers**

- **Bounce Stereo Mix no longer reads past the end of the track vector.** `forEachStereoMixWindow` bounded its per-track loops on `max(recorder, player)` track count but dereferenced *recorder* TrackStates, so any session with more `Track_NN` files on disk than strips in the mixer — delete a strip after recording, then bounce — indexed off the end of the vector. The mixer is now authoritative for the mix (matching the stems bounce), and `getTrack()` carries a debug bounds assert so the next unchecked caller trips in testing rather than at a show.
- **A slow or unresponsive drive can't freeze the app mid-take.** The 30-second SMART poll called `readAllProcessOutput()` *before* `waitForProcessToFinish(2000)` — and that read blocks until the child's pipe closes, so the timeout was dead code and a wedged `diskutil` hung the message thread indefinitely. It now waits-then-reads with a real kill on timeout, **and** runs on a background thread (one probe in flight, results published to atomics) so it never touches the UI thread at all.
- **The pre-flight checklist no longer probes disk speed during a take.** `measureWriteSpeedMBps` writes 16 MB synchronously, on the message thread, into the volume the take is streaming to. Opening pre-flight mid-show stole write bandwidth from the capture and froze the UI. While recording it now reports the requirement only.
- **A second take no longer destroys the first take's stereo mix.** `startRecording` deleted and recreated `Export Files/StereoMix.wav` every time — including on a continue — silently wiping the earlier archive. Takes after the first are numbered (`StereoMix_02.wav`, …); the first keeps the historic name.

**High**

- **Export runs on a background thread.** Decode / resample / encode (plus a 120 s `lame` wait per file for MP3) ran inline on the message thread: a 32-track batch beachballed the app with no progress and no cancel. Sources are resolved on the message thread, the work happens on an owned + joined worker, and completion (or the INCOMPLETE / failed warning) is reported when it finishes.
- **Save As copies the session off the message thread**, and refuses a destination inside the source (which would have copied the growing destination into itself).
- **Generate Click Track survives applying a template.** `clickTrackIndex` is session-scoped and every other session boundary resets it; `applySessionTemplate` didn't, so the stale index failed the "is this really a Click strip?" guard *forever after* — the feature was dead for the rest of the session.
- **The capture daemon detaches its audio callback before resizing tracks.** `SetTrackCount` mutated the recorder's track + FIFO vectors from the socket reader thread while the CoreAudio callback was reading them. It now brackets the resize with `removeAudioCallback`/`addAudioCallback` (as the GUI side already did) and refuses mid-take with a real error reply.
- **Deleting a mid-list strip keeps stereo pairs and cue targets attached to the right channels.** Only the Strip\* keys (name / colour / gain / pan / routing) were shifted down; `strip_stereo_N` and `strip_uid_N` weren't, so the next device restart re-formed pairs on the wrong strips and re-stamped the stable IDs that cue snapshots reference precisely to survive reordering.
- **Remote audition plays at the right speed.** `/stream.wav` hardcoded 48 kHz in its WAV header while the audio thread fed it at the device rate — wrong pitch and speed on every 44.1 / 88.2 / 96 kHz rig.
- **Imported audio is converted to the session's sample rate.** Each file was written at its *own* rate; the player doesn't resample and takes the last-loaded file's rate as the session's, so importing a 44.1 k file into a 48 k session played something at the wrong speed with no warning. Same-rate sources still take a straight copy path (no resampler in the way); the status line reports how many were converted.

**Medium**

- A punch no longer rewrites your arm layout. `servicePunch` force-writes `armed = punchArmed` so only punch-armed tracks capture, but never restored it — narrowing the punch set (or arming more tracks after enabling PUNCH) left those channels **disarmed for the next take**. The pre-punch layout is snapshotted and restored on punch-out, punch-session end, and leaving punch mode.
- The disk-rate estimate counts **mirror destinations** (each is another full copy), so "minutes remaining" and the DISK STRUGGLING threshold are honest on a mirrored rig.
- The BigClock free-space readout watches the volume the take **actually lands on** (it hardcoded `~/Music/Zynforge Sessions`, ignoring the Local Storage override) and derives the write rate from the real format + armed count instead of assuming 24-bit × all tracks.
- Tab transient navigation works in **FLAC / AIFF** sessions (the scan was `Track_*.wav`-only, and parsed the track index from the last `_` instead of the `Track_NN` prefix).
- The timeline CSV names the file that's actually on disk instead of hardcoding `.wav`.
- **Continue-recording after changing the capture format** extends the existing take in its own container instead of forking a second file at the same track index.
- A **partial** console head-amp capture is no longer persisted as if complete (ConsoleLink's watchdog and the save timer are both 1500 ms and raced); `isGainCaptureComplete()` gates the write.
- `seedDefaultClips` grows the clip lists instead of resizing down, so a clip on a strip above the last recorded take survives a reload.
- Companion server: concurrent workers are **capped** (a thread was spawned per connection *before* the token check — an unauthenticated LAN peer could exhaust threads), the `/stream.wav` reader **resyncs** when the producer laps it instead of serving overwritten samples forever, and the token compare is **constant-time**.
- Offline renders read automation under a **blocking** lock (`automationValueAtOffline`); the real-time try-lock variant, correct for the audio thread, was baking static fader values into bounces wherever it lost the lock.
- OSC and companion **remote RECORD honour the Local Storage override** instead of always writing to `~/Music/Zynforge Sessions`.

**Low**

`takeIsMultiPart` and `swapTracks` no longer treat `.punchbase` sidecars as take files (and a swap sweeps `Track_swap_*` temps orphaned by a crash mid-swap) · a failed export deletes its partial output instead of leaving a truncated file that looks finished · 32-bit FLAC export clamps to 24 instead of dying with "Cannot create writer" · a same-rate export is a straight copy (no interpolator latency) · the duplicate audio-time header-flush timer in `drainShard` is gone (the wall-clock one is shard-scoped; the other iterated *every* shard's writers) · **master mute now mutes the click**, which was written into the outputs after the master fader · toast severity no longer mis-classifies "Recording blocked…" / "Export INCOMPLETE" / the `!` live warnings as neutral info · "Remove last capture" sees user-named sessions and picks the most recently *modified* one · head-amp capture is refused on an empty session · the R half of an armed stereo pair with no input routed keeps its FIFO fed with silence (a starved R side pinned the interleaved write at zero frames and returned the whole pair as silence padding).

### Fixed (third re-audit — regressions the last fix pass introduced, 2026-07-10)

A focused six-agent re-audit re-read the diff the previous re-audit landed, because this project's fix passes keep carrying regressions. It found three **High**s (two of them freshly introduced by the last pass, one pre-existing that the last pass made visible) plus a **Medium** and a few **Low**s. Build green, all test groups / 0 failures (two new regression tests: *swapTracks renames continuation parts*, *marker during a continue lands on the timeline*).

- **Markers dropped mid-take land in the right place on a continue/punch (High regression).** The last pass's marker fix read the new file's 0-based length instead of the take's timeline position, so every marker dropped during a continue or punch landed `recordBaseSamples` too early — piled onto the pre-continue audio. It now uses the timeline position (`getRecordTimelineSamples`).
- **Reordering a continued or FLAC/AIFF take no longer corrupts it (High, pre-existing).** `swapTracks` renamed only `Track_NN.wav` — a take's `_partXX` continuations (and any FLAC/AIFF file) were stranded at the old index and permanently stitched onto the wrong channel after a reorder. It now moves *every* file of each take across all containers, collision-safe via temp staging. (The last pass's waveform re-scan made the old corruption visible, which is how it surfaced.)
- **The "Generate Click Track" button works again on first press (High regression).** The last pass added a defence-in-depth guard requiring the click strip to be playback-only, but a freshly-created click strip isn't marked playback-only until *after* the guard — so Generate aborted on the very first press ("Click slot isn't a Click strip"). The new strip is now marked playback-only at creation.
- **Meters + strips never read freed memory on New Session / New-from-Template / New-from-CSV (High, incomplete-fix completion).** The earlier meter-lifetime fix (`condemnAllStrips`) covered strip delete + session open + console rebuild but missed these three "start a blank/new session" paths, which free every TrackState while the live strips' meter/spectrum timers are still sampling it (~100 ms window). All three now stop those timers first.
- **File ▸ New Session no longer shows "32-bit float" for a FLAC session (Medium).** The bit-depth list reconciled with the file type only on a later edit, so a dialog opened on a FLAC session still listed 32-float (which silently records Flac24). It now reconciles on open too.
- **Only one Audio Device panel can be open at a time (Medium).** The toolbar DEVICE button and the PatchPage "No audio device" placeholder each opened their own device dialog, and both could be live at once — each snapshots the device state, so cancelling both double-restored and fought over the channel counts. Opening the panel now surfaces the existing one instead of stacking a second.
- **Lows:** switching the timecode master mid-stream (MTC↔LTC) clears only the atomic freewheel state, not the decoder scratch the audio/MIDI threads own (was a benign data race); a bounce that's superseded by another (or by quit) no longer flashes a spurious "bounce failed"; the crash-recovery dialog's track count no longer double-counts a split take's `_partXX` parts.

### Fixed (re-audit after the fix pass — regressions + incomplete fixes, 2026-07-10)

An 11-agent re-audit re-read the whole codebase to catch anything the fix pass broke or half-fixed. Build green, 267 test groups / 0 failures (new regression test: *Continue-record grows the take*).

- **Continue-recording keeps its audio (Blocker regression).** A continue / length-changing punch used to leave the appended audio playing silent + hidden in EDIT (the "edited-clip" test wrongly treated a grown file as an edit and preserved the old short clip). It now refreshes the default clip to the full take length.
- **The PatchPage "Audio settings…" button no longer freezes the app (Blocker regression).** That self-owned device dialog is modal; it now closes via `exitModalState` instead of hiding an invisible modal that blocked all input.
- **Post-show QC covers continue-recorded takes** (it still had the multi-part bug fixed elsewhere — phantom rows + missed audio). **Session LOCK now also disables the File menu bar** (New/Open/Close/Import/Export), not just the buttons/keyboard. **The click track can't be deleted by tempo changes** even if a recorded channel is named "Click" (identified by name + playback-only routing now). **Timecode chase recovers after switching MTC→LTC** (the MTC freewheel timeout no longer poisons LTC). **Markers dropped during a take** land at the live position, not a sticky soundcheck EDIT cursor. **`generateOrRefreshClickTrack` is refused mid-record** (it reloaded the session under the recorder).
- **Meters + strips never read freed memory on New Session / Close / a smaller session open / a console rebuild** (the earlier fix only covered per-strip delete). **Reordering across a mono/stereo boundary** refuses the pair-splitting step instead of orphaning the R half. **EDIT re-collapses a PATCH stereo toggle** and **re-scans waveforms after a reorder** (were stale). **The companion server won't hang quit** (stop() closes the wedged worker's socket). **Offline bounces are cancellable** (quit / a second bounce aborts a long render). **Session mirror** stopped thrashing the settings file (change-detection). **Console gain restore** clamps in the real 0..1 domain. **Export errors instead of silently truncating** a take with a missing middle part. **The RECORD disk-space guard** uses the real bytes-per-sample. Plus a set of Lows (consolidate-sidecar mis-stitch, a no-curve cue inheriting the previous tempo map, an armed bus overflowing its FIFO, FLAC-32f in NewSession, FLAC/AIFF counts in recovery, MTC full-frame rate, a tutorial-closure leak, a ConsoleLink socket-teardown order).

### Fixed (10-area deep audit — batch 3: linked views, analysis, dialogs, 2026-07-10)

Third batch — the PatchPage/stereo linked-view **High** plus a broad set of analysis and dialog **Medium**s/**Low**s. Build green, 266 test groups / 0 failures.

- **Linking a stereo pair updates every view.** A stereo link/unlink from the PATCH page now bumps the track generation, so MIXER, EDIT, and the meterbridge all re-collapse the pair immediately (they used to keep showing two mono strips until an unrelated add/delete). Stereo link is also refused while recording (the on-disk writer layout is fixed at record start). A PATCH column rename now repaints the open PATCH window, and a stereo strip patched to the last hardware row leaves its R half unrouted instead of pointing at a nonexistent channel.
- **Post-show QC covers the whole take.** QC reads every channel (a native stereo pair is one 2-ch file — the right side was never analysed), and is now NaN/Inf-safe (a foreign 32-float file with NaNs used to crash the sort; +Inf now registers as the clip it is instead of reporting −120 dB). Noise analysis no longer drops continuation-recorded takes or emits phantom rows for `.punchbase` sidecars, and reads FLAC. Song detection no longer folds continuation parts onto the timeline start (which scattered song markers).
- **Pre-flight headroom is honest.** The "minutes remaining" estimate uses the real bytes-per-sample for the format (it hardcoded 24-bit, so a 32-float session read ~33% too optimistic).
- **Dialogs behave.** Cancelling the Audio Device panel now also reverts a live monitor-bus change. The Mirror Drives "+ Add" row is genuinely blank (it defaulted to ~/Music and armed a mirror there); an unmounted mirror drive is kept (arms when reconnected) instead of being silently dropped. Reopening Click Settings shows the live voice/level/subdivision instead of resetting them. The PatchPage "Audio settings…" button no longer leaks a device dialog. Export preserves the chosen bit depth across a format switch. The Welcome dialog focuses the Name field and no longer offers FLAC + 32-bit float (which silently recorded FLAC/24).
- **Misc:** companion web page escapes track names (XSS), the printable setlist escapes the session name, the Tab-to-transient readout uses the real sample rate, and the EDIT input-monitor button reflects MIXER changes.

### Fixed (10-area deep audit — batch 2: record-safety, transport, network, 2026-07-10)

Second batch of the deep audit — the remaining record-safety, transport, sync, and network **High**s plus related **Medium**s. Build green, 266 test groups / 0 failures.

- **Nothing perturbs a live take from a side door anymore.** Session LOCK now gates the keyboard too (a stray Spacebar / digit / Delete / Cmd+Z used to slip past it). File ▸ Open Session and the whole Export/Bounce submenu are disabled while recording (opening a session mid-take applied another session's routing to the strips being captured; export read half-written files and froze the UI). Timecode chase is inert while recording (it was re-seeking the player mid-take).
- **Timecode chase can be stopped again.** MTC sync-loss is now detected via a freewheel timeout — when the MTC master parks, the chase goes un-live so STOP works and "keep rolling if sync is lost" is honoured (before, `running` never cleared for MTC, so the transport re-seeked to a frozen target forever and was unstoppable).
- **Crash recovery no longer corrupts the recovered session.** The launch flow waits for the recovery dialog to close before auto-reopening / showing Welcome — it used to reopen the orphan *under* the dialog, so "Delete" nuked the just-loaded session. Recovery also routes through the canonical open funnel (mixer/cues restored).
- **Quitting during an offline bounce is safe.** Stem/mix bounces run on an owned, cancellable thread that the app joins on quit — a detached thread used to dereference a freed engine (crash) and truncate the file.
- **Companion server won't beachball the app.** The `/stream.wav` worker polls writability with a timeout, so an iPad that walks out of Wi-Fi (full TCP send buffer) no longer wedges "Stop companion"/quit for minutes. Multiple stream consumers are refcounted (a page reload no longer starves the surviving stream). The companion RECORD button now actually records (into a fresh session) instead of being a dead control.
- **Session mirror applies state again.** It parsed a schema (`channels`/int-colour/`bpm`) the primary never emits; it now reads the real `tracks`/`#RRGGBB` schema via the canonical `EngineStatus::fromJson`. (Cross-machine transport still needs the LAN-companion wiring, tracked separately.)
- **MIDI clock follows the tempo map** mid-song (it only updated the click before, so outboard gear drifted). Help ▸ Quick Start replays the tutorial instead of reloading the session and discarding unsaved changes. A re-sent record-start no longer re-baselines trim-follow mid-take. An OSC/console "drop marker + name" now names the marker it just dropped, not the timeline-last one.

### Fixed (10-area deep audit — data-loss + audio-correctness pass, 2026-07-10)

A ten-area parallel re-audit of the whole codebase found a fresh set of defects. This entry covers the first shipped batch: every **Blocker** plus the audio-correctness and export **High**s. Build green, 266 test groups / 0 failures (two new regression tests: swapTracks preserves clip edits, splitClipAt fade geometry).

- **Backup/mirror failover actually holds now (Blocker).** When a channel's *primary* writer failed mid-take (disk full), the drain loop treated the nulled primary the same as a deliberately-empty stereo-R slot and skipped the **whole channel** — freezing its backup + mirrors and its FIFO for the rest of the take, while the report still read "backup OK". The drain now keys on a per-channel `active` flag, so a failed primary keeps its backup and mirrors rolling. A next-part open failure at the auto-split ceiling now also flags the failure instead of silently dropping the channel.
- **Clip/comp edits survive a stop, a reorder, and a stray remote stop (Blocker).** `seedDefaultClips` wiped every track's splits/fades/comp takes on any same-session reload; it now **preserves** edited tracks and only reseeds plain defaults. Strip reorder (`swapTracks`) moves each track's clips/takes with its audio instead of reloading through the wiping path; the EDIT reorder no longer double-reloads and no longer oscillates on a multi-row drag. `AudioEngine::stopRecording` now **fails closed when not recording**, so an OSC/console transport-stop while idle or playing back can't reload-and-wipe the last session.
- **A stale click-track index can't delete another session's recording (Blocker).** `clickTrackIndex` is reset on session open/new/close and re-detected from the loaded session; click generation also refuses to overwrite a slot that isn't actually the "Click" strip.
- **Cue recall never stops a live take (Blocker).** Recall (snap + fade) no longer changes arm or input routing while recording, so a cue saved with a track disarmed can't silently kill capture. A snap recall also cancels an in-flight fade ramp, and a tempo-changing recall re-seeks to the cue instead of jumping to 0:00.
- **Cancelling the Audio Device panel no longer kills every input (Blocker).** The cancel-revert reinitialised the device manager with 0 input channels; it now restores the same 256-in/64-out counts the app boots with, so meters and recording keep working.
- **The floating meterbridge and deleted channel strips no longer read freed memory (Blocker).** The meterbridge rebuilds its meters when the track set changes; `ChannelStrip::invalidate()` now also stops the strip's meter + spectrum timers, and the bulk-delete path invalidates strips before freeing their state.
- **FLAC / AIFF sessions load again (High).** Session load matched only `Track_*.wav`, so takes captured as FLAC or AIFF loaded zero tracks (no playback, no virtual soundcheck). It now matches every supported container.
- **Exports include the whole take (High).** Export All / Individual Tracks matched only `Track_NN` and dropped every continuation part, so a stop-then-continue show exported only the first set. Export now stitches all parts (mono + native stereo) via `ConcatReader`. Track names with dots no longer collide/overwrite on export, and a partial export failure (e.g. disk full mid-batch) now reports **INCOMPLETE** instead of success.
- **Monitor matches the render, and drawn mute/pan lanes reach every feed (High).** Clip-authoritative playback no longer silences clips placed past a track's own file length (live monitor now matches the offline bounce). Mute automation now silences routed hardware outputs, post-fader aux sends, and the stream bus — not just the monitor mix — and pan automation now reaches the stream bus. A clip split leaves a hard cut at the seam (no phantom fade-to-silence) and clamps inherited fades to the new clip length.

### Changed (idle repaint cost — 2026-07-05)

- The BigClockPanel "breathe" pulse (armed-ready / recording) now runs at 15 Hz instead of 30 Hz and, when merely armed, repaints only its outer border band rather than the whole panel — the big timecode / forge-mark centre is static. The 1 Hz breathe and record-start ignite are unchanged.
- BigClockPanel and PerfDashboard are now `setOpaque(true)` (they fill their full bounds with the body `bgDeep` first), so a value-change / pulse repaint no longer forces the window background behind them to redraw. Visually identical.
- Scope note: these are real repaint cleanups but do **not** move steady-state idle CPU (~5% with the audio device running) — profiling showed that cost is diffuse (the CoreAudio device callback + the per-strip meter/UI-timer swarm), not these panels. Materially lowering idle would need a UI-refresh/meter-timer consolidation, deferred (see `tasks.md`).

### Fixed (whole-codebase bug-hunt + hardening pass — 2026-07-05)

A full audit found and fixed 72 defects. Build green, 264 test groups / 0 failures. Highlights by area:

- **Take-safety (recorder).** `startRecording` now **fails closed** — a writer-open or directory-create failure (full/unmounted/read-only volume) returns false and refuses to enter the recording state instead of silently reporting success while capturing nothing. Pre-roll is now written to **every** destination (backup + mirrors, not just primary) and counted, so copies stay sample-identical. FIFO overflow now length-pads with silence per channel so a disk stall can't drift tracks out of sync. Punch-splice is atomic across copies (all-or-nothing). `ConcatReader` refuses (rather than silently time-shifts) when a middle take-part is missing. Report/recovery-marker writes are crash-atomic (temp + rename).
- **Capture daemon.** Start/Stop now await the daemon's actual reply (request-id correlated) — the GUI can no longer light Record when the daemon failed to open writers. A fast Record-then-quit no longer force-kills a rolling take (stale-status kill removed). Byte-level UTF-8 framing (non-ASCII session names no longer corrupt). A superseded connection no longer raises a false "daemon died" mid-take. SIGTERM/SIGINT now respect the mid-take protection.
- **Audio-thread races (engine).** Locked the tempo-map lookup, `clearAutomationForTrack`, and the stereo-mix-writer teardown against the audio callback (try-lock in the reader, full lock in the writer — no blocking on the RT thread). Session load/unload now waits on a callback-generation handshake instead of a fixed 40 ms sleep, closing a use-after-free at large buffer sizes. `playerScratch`/`outputAccum` are pre-sized so a >32-track / >64-output session no longer allocates in the callback.
- **Network / MIDI.** Companion server joins its per-client worker threads on shutdown (no use-after-free on quit) and marshals transport commands to the message thread. NDI teardown can no longer race the audio thread into an unloaded dylib, and no longer allocates in `pushStereo`. Session-mirror fetch moved off the message thread with a bounded read. MIDI-clock start no longer bursts. Control-surface fader/pan/jog moves marshal to the message thread (no TOCTOU on a shrinking track list).
- **UI / EDIT.** "Upload to cloud" / "Configure cloud command" work again (menu-id 260/261 collision that silently cleared your default template — moved to 959/960). Deleting a strip via its own right-click no longer risks a use-after-free in its meter timer. Cue **Fade** recall now resolves strips by `stripId` (correct after a reorder), matching Snap. PLAY is ignored during a take (was allowed to start playback mid-record). Automation points are clickable on a not-yet-loaded session (paint/hit-test timeline mismatch). Adding an automation point on the Click lane no longer corrupts the Volume lane.
- **Analyzers / AAF.** Marker list stays position-sorted with collision-free default names. Guarded NaN/divide-by-zero edges in the transient detector, timecode decode (rejects hours >23), spectral classifier, QC/noise analyzers, and extended the loudness histogram so hot masters don't under-read. AAF/MS-CFB writer gained a real DIFAT chain (containers >~7 MB no longer corrupt) and fails loudly instead of silently truncating oversized values / non-UTF-16 names.

### Changed (behaviour-sensitive — flagged for review)

- Overlapping clips on a track now **sum** on realtime playback (was: last clip wins), matching the offline bounce so the monitored mix equals the rendered file. Non-overlapping playback is unchanged.
- The transport RECORD button's stop-while-recording now uses the same two-tap "protect the take" guard as STOP/space; menu **Delete Selected Strip(s)** now routes through the same confirmation as the Delete key. Go-to-start / go-to-end are inert during a take.

### Security

- Companion access token is now generated from `juce::Uuid` instead of a wall-clock-seeded PRNG.

### Fixed (EDIT time-ruler drifts from the wave when zoomed in — 2026-06-16)
- **The EDIT ruler now lines up with the audio again when you're zoomed in and scrolled.** The time ruler is a fixed strip above the wave lanes, but the lanes scroll horizontally underneath it — and the ruler wasn't following that scroll, so its tick labels, playhead and edit-cursor sat shifted to the right of the waveform they were marking (by exactly the scroll amount). Now the ruler subtracts the wave's scroll position from its mapping, so ticks / playhead / markers stay glued to the audio at any zoom or scroll. Marker double-click and the shift-drag punch range follow the same corrected mapping. Locked with a regression test (`EditRulerScrollTests`) that asserts the ruler playhead lands on the same pixel as the lane playhead under scroll.

### Changed (design-system audit follow-through — 2026-06-16)
- **Opacity is fully tokenised + enforced.** Added `alpha::soft/half/strong`, migrated every raw `withAlpha(0.NN)` literal in app code to a named `brand::alpha::` token, and removed the ad-hoc "catalogue" escape-hatch from `design_audit.sh` — a raw alpha float now FAILS the gate.
- **Spacing ratchet.** `design_audit.sh` now counts raw-integer `reduced()` calls and FAILS if the count grows past the baseline (169), so new layout uses `brand::space::` while the existing tail migrates incrementally.
- **Mono type scale.** Added `type::monoStamp` / `type::monoCounter` and migrated the repeated raw `type::mono(NN)` sizes to them. (Motion was already tokenised via `brand::motion::` — the audit under-counted it.)

### Fixed (About dialog: © artifact + forge icon — 2026-06-16)
- **The About box now shows a clean © and the forge icon.** `©` (and the user-guide `×`) were rendering as mojibake ("Â©", "Ã—") because the implicit `const char*`→`String` conversion decoded the multi-byte UTF-8 as Latin-1; the strings are now built with `String::fromUTF8`. The About dialog also switched from `NoIcon` to `InfoIcon`, so the ZynForge forge-mark badge is stamped on it like the other prompts. Separators are proper `·` middots now.

### Changed (FLAT design — every surface is solid, no gradients — 2026-06-16)
- **The whole UI is now flat: every fill is a solid colour, no top-to-bottom gradients or glossy sheens.** The shared `verticalGradient` helper now returns a solid fill, and every direct gradient (buttons, toggles, faders, the rotary knob, channel/master steel headers, the big clock plate, the window background, setlist / tool / patch bars, toasts, the splash, the clip-gain cap, the armed-channel wash, the input-level bar) was converted to a solid colour. The LED meter ladder was already solid segments; its tiny-meter fallback now picks a solid forge-heat colour by level instead of a gradient. Cleaner, calmer, modern.

### Fixed (Cmd+A selection shows immediately in EDIT — 2026-06-15)
- **Select All (Cmd+A) now highlights the channels right away in the EDIT view.** The selection state updated but the row headers weren't repainted, so the highlight only appeared once you moved the mouse near a channel. Select-all and clear-selection now repaint the EDIT rows immediately (the mixer strips already did).

### Fixed (crash on relaunch after an unclean shutdown — 2026-06-15)
- **The app no longer crashes when it reopens after a crash / force-quit.** On launch ZynForge offers to recover any sessions that didn't shut down cleanly, in a sortable list. The list's descending-sort comparator returned `! less-than`, which reports *equal* sessions as each being "less than" the other — an invalid ordering that the C++ standard library's hardened `std::sort` now aborts on (`SIGABRT`). With several recoverable sessions of equal size it aborted immediately — exactly when you most need recovery, right after a crash. The comparator now reverses correctly (it compares with the operands swapped), so the recovery list sorts cleanly by any column, either direction. Locked with a regression test that sorts an all-equal-keyed list. (The sibling QC and noise report tables already used the correct pattern; this one was missed.)

### Changed (Pro Tools-style EDIT waveform — coloured clip, dark wave — 2026-06-15)
- **Recorded clips now look like a Pro Tools clip: a LIGHT, channel-coloured background with the waveform drawn DARK on top.** This replaces the old bright-wave-on-near-black render that glowed like a harsh orange/grey "barcode" and made quiet recordings look noisy. The coloured clip background carries the channel's identity and makes the lane feel "alive"; the dark waveform reads cleanly on it (loud sections fill dark, quiet sections let the colour show through), with a mid-tone rim along the envelope for contour definition. The forge-heat orange now lives only on the **meters** / armed state, where bright orange means *something is happening* — not on a static waveform.
- **Clip gain has NO line — it just scales the waveform, like Pro Tools.** The horizontal "gain line" that used to run across every clip is gone; raising/lowering a clip's gain simply makes its waveform bigger/smaller. The corner gain handle + dB readout now appear only on hover (or when gain is actually applied), so an untouched clip is just its coloured waveform — no clutter.
- **The waveform shows honest levels, not amplified hiss.** The auto-gain that fit a take to the lane was capped at 4×, which amplified a quiet recording's low-level content into a fuzzy band that looked "noisy" when you zoomed in (even though the recording's actual noise floor was a clean −68 dBFS — it was just quiet + dynamic: −15 dB peaks over −57 dB median). It's now a gentle **1.5× cap** (close to honest, like Pro Tools), so the quiet material between transients reads as a thin flat line and loud takes fill the lane. Use **V+ / Shift-scroll** to magnify a quiet take on demand. The dark wave sits on the light coloured clip, so it stays readable even when small. The post-stop held envelope also dims to the channel colour so stopping no longer flashes an orange barcode before the clean waveform scans in.

### Fixed (lane VIEW lines no longer bleed over the channel header — 2026-06-15)
- **Switching a row's VIEW to volume / pan / markers / click / tempo no longer draws the lane line across the channel name and I/O combos.** Those lane modes drew their content and then returned early — skipping the pinned row header that's painted last — so when the timeline was scrolled the automation line/curve showed straight over the header (the name, the In/Out pickers). The header is now always repainted on top in every VIEW mode, so the line stays on the waveform where it belongs. **waveform** view shows just the waveform (no line); **volume / pan / markers / …** overlay their line on the (dimmed) waveform — and only there.

### Fixed (punch-in shows in the right place, waveform refreshes on stop — 2026-06-15)
- **A punch now visually builds AT the punch point**, not at the end of the take. The growing forge-orange capture envelope was being stretched across the whole lane to the right edge, so a drop-in looked like it was recording at the *end* even though it landed correctly at the cursor. The live envelope is now confined to its real slice of the timeline: the new audio grows from where you punched, with the whole existing take drawn dim underneath. (A continue still fills to the end as before — same code, the punch case just stops mis-scaling.)
- **The recorded waveform now appears the moment you stop** — no more having to wiggle the mouse to make it show up. After a take stops, the EDIT lane repaints each tick while the file re-scans in the background, so the final waveform draws itself in as it loads instead of waiting for the next mouse move.

### Added (punch in ANYWHERE — even on a continued / multi-part take — 2026-06-15)
- **You can now punch-in to record over any point of any take.** Click in the EDIT timeline (or scrub) to put the cursor where you want to drop in, then press RECORD: the new audio replaces from there and the rest of the take is kept. Previously this only worked on a single-file take — once you'd *continued* a recording (which splits the take into parts), punch-in silently fell back to "append at the end", so you couldn't drop in mid-take anymore. Now the splice reads the whole take (the main file **and** its continuation parts) as one and **flattens** it into a single spliced file, so a take built up by continue-recording can be punched anywhere. The original take is moved aside first and only swapped in on success, so a failure reverts to exactly what you had (every copy — primary, backup, mirrors — stays identical).
- **The live waveform now builds AT the punch point too.** A punch anchors the clock, playhead, and the growing forge-orange capture waveform at the punch position (with the existing take drawn dim underneath), instead of from 0 — so you watch the drop-in land where you put it. Same selection-based punch in/out (pre-roll → auto in → auto out → post-roll) also works on multi-part takes now.
- New `splicePunchParts` + a `PunchRecordTests` case proving a punch into a multi-part take flattens to one sample-accurate spliced file (base-before + punch + continuation-after) and reloads as a single take.

### Fixed (live waveform now builds while CONTINUING a take — 2026-06-15)
- **When you continue a recording, the new audio now builds live in the EDIT lane** — the growing forge-orange waveform — instead of only appearing after you stop. This took fixing **two** independent faults, which is why it didn't work until now:
  1. **Suppressed by clip blocks.** Every stop seeds a default clip over the take, so a continued take already had a *clip block* and the clip renderer owned the lane — the in-progress capture wasn't drawn until the post-stop re-scan. The live envelope now takes precedence over the static clip blocks while a take is rolling (the existing take draws dim underneath, the new audio grows hot on top), then the clips take back over on stop.
  2. **Starved of data by one-shot arming.** The live draw was switched on by a single "record just started" event; if that one moment was ever missed or clobbered by a view refresh, the armed lane stayed un-armed and every captured peak was silently discarded for the rest of the take — so even with fix #1 there was nothing to draw. The EDIT lane now **self-arms every frame** from the live "is this armed track recording right now" state (the way real live recorders derive it), so the waveform can't be starved. As a bonus this fixed a latent bug where arming one track and rolling could blank the *other* tracks' waveforms (the old blanket arm put every lane into an empty live state).
  - Locked by a new recorder-level test (`LiveWaveContinueTests`) proving a CONTINUE pass emits live-overview columns at the same rate as a fresh take — the data path that feeds the live waveform.

### Fixed (STOP leaves the playhead at the take's end — 2026-06-15)
- **Stopping a recording no longer rewinds to the beginning.** When you stopped, the player reloaded the session and snapped the playhead to 0 — so hitting RECORD again *looked* like it started over, even though the audio was appending correctly. ZynForge now parks the transport at the **end of what you just captured** (the live-recorder convention), so RECORD continues the take seamlessly from there, and PLAY reviews from that point. This is the opposite of a DAW like Reaper, whose Stop snaps the edit cursor back to where the pass began; live multitrack recorders keep rolling forward, and so does ZynForge. With the playhead at the take's end, RECORD takes the "append a new part" path (not a mid-take punch), which is exactly the seamless continue.

### Added (detailed live waveform while recording — 2026-06-15)
- **The waveform builds in detail AS you record, from the actual captured audio** — like Reaper / Pro Tools, not a coarse meter envelope that gets replaced on stop. The audio thread bins each armed track's captured input into min/max pairs (~5 ms each) and pushes them through a lock-free ring; the EDIT lane drains them and draws the waveform live, repainting every tick. So you can confirm a take is capturing in real time, and when you stop there's no coarse-then-detailed swap. (Capture-safe: the ring is pre-allocated and lock-free, so the audio thread never allocates or locks.)
- Fixed the EDIT lane not repainting as the live waveform grew (the playhead is pinned to the right edge on a grow-to-fit take, so the change-gated playhead update never triggered a redraw).

### Fixed (New Session is truly empty — 2026-06-14)
- **A new session no longer inherits the previous session's audio.** File ▸ New Session reset the strips but never unloaded the *player*, so the old session's tracks + clips lingered — a freshly-added channel drew the previous session's waveform (and RECORD thought there was a take to continue). New Session now unloads the player, and `SessionPlayer::unload()` clears the clip state too (it was only clearing cross-track readers). The Welcome-dialog new-session path got the same fix.

### Fixed (multi-part takes play seamlessly — 2026-06-14)
- **A take split across files now plays back as one continuous take.** When a recording spans `Track_NN.wav` + `Track_NN_partXX.wav` continuations (from auto-split past the 4 GB/2 GB container cap — and, soon, from continue-recording), the player **stitches the parts** into one seamless stream instead of playing only the first file. The take loads as one track with the full summed length. Foundation for the live-recorder "a take is a sequence of files" model (Phase 1; read-only, can't affect capture). New `ConcatReader` + `MultiPartPlaybackTests`.

### Added (continue / punch-in-out recording — 2026-06-14)
- **Punch in/out from a selection (Pro Tools-style).** Select a region on the EDIT timeline (the loop selection) and press RECORD: the transport rolls from a **pre-roll** lead-in (you hear the existing track), **auto punches in** at the selection start, **auto punches out** at its end, then plays a **post-roll** tail and stops. Only the selected region is re-recorded; audio before the punch-in and after the punch-out is preserved. Press RECORD/STOP again any time to end the punch early.
- **RECORD continues a loaded take by recording a NEW PART** (the live-recorder model) when there's no selection — appends at the end, or drops in at the edit cursor. Continuing **never touches the existing file**: it writes a fresh `Track_NN_partXX` that plays seamlessly after the take (so a failure can't corrupt what you already captured). A mid-take cursor on a single-file take still punch-splices; a fresh record with no session open starts a new session. The EDIT view draws the whole take across its parts.
- **A continue carries on from where the take stopped**, not from 0 — the clock, EDIT playhead, and ruler continue from the existing take's end. The recorder measures that offset **from the take's files on disk** (authoritative), so it's right even if the loaded length was stale.
- **The live waveform shows WHILE recording a continue**, not only after stop — the forge-orange capture envelope grows from the take's end (so you can confirm it's working), with the existing take drawn dimly underneath it. (Normal takes already showed the live envelope; this restores it for continues and positions it correctly.)
- **Record OVER a part from the playhead.** The continue/punch point is now the EDIT cursor *or* the playhead — play/scrub to the spot in the take and press RECORD to drop in and re-record from there (keeping the audio before it); at the start or end it appends instead. (A timeline *selection* still does a full punch in/out with pre-roll.)
- Capture-safe by construction — the recorder still writes a clean fresh file, the existing take is moved aside first, and the splice happens on stop via a temp file + atomic swap, so a failure reverts to the original take instead of corrupting it. **Every copy stays identical** — primary, backup, and all mirror drives are spliced together. The captured audio lands at the real playback position (sample-aligned to where recording actually began). (Auto-split/RF64-multipart takes are refused and fall back to a fresh take; **input monitoring across the punch** — hearing your input instead of the old track in the punch window — is a later pass.)

### Added (mixer density + views — 2026-06-14)
- **GRID view** — a new toolbar toggle (beside XS/S/M/L) lays the strips out **12 per row in 2 rows = 24 faders on one page**, scrolling vertically for more. A table-style overview for big channel counts; persisted across launches.
- **Compact, Pro-Tools-style strips** — the dB ruler and meter now **hug the fader** (no wide empty gutter), and the ruler+fader+meter cluster centres in the strip, so far more strips fit per page. The width presets were retuned: **M** caps compact (≈70–120px) so a normal window fits its full 12-per-page without scrolling; **XS/S** tighter; **L** (8/page) shows the **full channel name on its own row**.
- **Tighter strip gap** (8 → 4px).

### Changed (faders, chrome, menus, design — 2026-06-14)
- **Faders are click-drag only** — channel / master / VCA / bus faders no longer respond to the scroll wheel or trackpad (a stray swipe can't nudge a level mid-show); the wheel scrolls the mixer instead. They move only on a direct click+drag of the cap, which now snaps to the pointer.
- **Every prompt is first-party ZynForge chrome** — the app-wide default LookAndFeel is now the ZynForge one, so `showAsync` alerts (Delete channel, etc.) render in grey chrome with the **forge-mark badge** instead of JUCE's stock warning triangle.
- **New app icon + splash + fonts** — the refined forge-mark "RECORDING" icon is embedded; the launch splash uses the new mark; and the bundled **Inter + JetBrains Mono** now render everywhere (the default-LAF change also fixed custom-paint text falling back to system fonts).
- **Design: structural-vs-signal orange resolved** — permanent chrome (strip spine, fader-cap groove, header seams) is **ember-subdued at rest** and reserves bright/hot orange (and `meterHot`) for **state** — a record-armed strip glows, a hot meter is the brightest orange. Identity marks keep full brand orange.
- **Session menu grouped into submenus** (Recording & Sync · Network & Surfaces · Console · Cloud & Mirror · Analysis & Reports) — the ~25-item flat list is now short; all IDs/dispatch unchanged.
- **EDIT view:** double-click (not single-click) the empty area to add a track; the clip-gain control is now a proper machined fader cap (bigger, easier to grab).

### Changed (performance — 2026-06-14)
- **Waveforms appear instantly when a take stops** — recording builds a live envelope for free during the take; instead of throwing it away on stop (which left the lane blank/coarse while the file re-scanned), the EDIT lane now **holds that envelope as a provisional waveform until the real thumbnail finishes scanning**, then snaps to full resolution. It dims from hot-orange to ember during the hand-off to read as "finalising". No extra disk read; the perceived "waveform build" delay is gone.
- **Faster session LOAD on a cold cache** — opening a freshly-imported (un-cached) multitrack session used to scan every WAV serially on one thread. The waveform cache is now **sharded across 4 parallel scan threads**, so the files scan concurrently (≈ up to 4× faster first-paint on a multicore SSD). Reopen stays instant (the on-disk `WaveCache.wfm` now stores one section per shard; old caches are transparently re-scanned once and re-saved in the new layout).
- **BigClock timer is brighter / hotter** in record mode and crisper to read.

### Fixed (correctness + stability — 2026-06-14)
- **Playback routing maps by `Track_NN` name, not file load order** — importing a stereo track into a session whose earlier mono strips were never recorded made the stereo play out of those mono strips (real strip silent, muting the monos muted it). Files now land at the strip index encoded in their filename; gaps fill with silent tracks.
- **`TrackState::name` data race** — the companion server read the name from a detached thread while the message thread could rename it; now guarded by a SpinLock (`get/setNameThreadSafe`).
- **New / cleared session is truly EMPTY** — `clearAllStripOverrides` now also resets the persisted `stripCount`, so a fresh session no longer revives last gig's strip count on relaunch.
- **Console link no longer hangs on a lost reply** — `ConsoleLink` is a `juce::Timer`; a query that loses a UDP reply aborts after ~1.2–1.5s instead of sitting on "Reading console patch…".
- **Crash fix** — the compact meter width tripped a negative-rect assertion in `LedMeter::paint`; the dB labels now auto-drop on narrow meters (also removes the redundant right-hand meter scale).
- **Recording timer** reads incandescent red-orange with a glow (was near-white); fixed a doubled-digit artifact.

### Changed (internal — 2026-06-14)
- **`EditPage.cpp` god-class split** — the ~3,800-line `EditPage::TrackRow` moved to `EditTrackRow.h`; `EditPage.cpp` is now ~870 lines.
- **Design-system tightening (audit follow-through)** — no visual change; tokens only. (1) **Tints are tokenized:** every `juce::Colour::brighter()/darker()` outside `Theme/` (60+ call sites) now routes through `brand::lift()/sink()`, and the gate bans raw tints — they were an invisible source of visual variance. (2) **Alpha scale right-sized:** the most-repeated catalogued opacities promoted to named steps (`faint` 0.10, `chrome` 0.12, `edgeSoft` 0.16, `wash` 0.30) in `tokens.json`. (3) **New `type::micro` (9.5 pt) rung** replaces the off-scale `caption().withHeight(9.5/10/11)` overrides in the dense EDIT lanes. (4) **`NewSessionDialog` folded onto `DialogChrome`** stylers (dropped its private `styleCombo`/`styleTextField`/`styleFieldLabel`). (5) **Component contracts** added for `FineFader`, `LedMeter`, `DialogChrome`. design_audit.sh now has 6 rules, CLEAN (raised to 7 on 2026-06-16 — see the audit-follow-through entry above). Tokens regenerated (`tokens.json` sha `857c0847a54e`).

### Fixed (playback routing)
- **Imported / stereo tracks no longer play out of the wrong strips.** `SessionPlayer` assigned playback to strips by the *order* files loaded, not by each file's `Track_NN` name. So a session whose earlier strips were created but never recorded (no file on disk) shifted every later file onto the wrong strip — e.g. importing a stereo track into a session with two empty mono strips made the stereo play out of those mono strips, left the real stereo strip metering nothing, and muting the mono strips muted the (mis-routed) sound. The player now maps each file to the index encoded in its filename (`Track_04.wav` → strip 4) and fills gaps with silent tracks, so player index always equals strip index. Regression-tested (mono at 0, gap at 1, stereo at 2 → routes to strips 2+3).

### Changed (latest, native stereo capture)
- **A stereo pair now RECORDS as one interleaved stereo file**, not two mono files. When you arm a stereo track, capture writes a single 2-channel `Track_NN.wav` (named for the L slot) — drag it straight into your DAW as a stereo stem; there's no second mono file to reconcile. The pair still shows as one logical strip across MIXER / EDIT / PATCH.
  - **Recorder** opens one 2-channel writer for the pair and interleaves both inputs into it; backup + every N-way mirror copy the stereo file too; auto-split / RF64-past-4 GiB / pre-roll all account for both channels. The real-time meter + capture path are unchanged.
  - **Playback / virtual soundcheck** loads the one file as two routed channels (ch0 → L's output, ch1 → R's), so monitoring and console routing are identical to before.
  - **Bounce / export** of the pair reads both halves from the one file (`bounceStereoPairToWav`); **EDIT** shows true L-top / R-bottom lanes drawn from the file's two channels; **import** of an external stereo file likewise writes one interleaved `Track_NN.wav`.
  - **Old sessions still open**: a session recorded the previous way (two mono files) plays, edits, and exports exactly as before — the loader sniffs the file's channel count. See the 2026-06-13 ADR in `decisions.md`. Headless-tested (new "Stereo pair records ONE interleaved file + player routes both channels" case; 243 groups, 0 failures).
  - **Stereo clip editing stays in sync**: the per-clip right-click ops (lock / duplicate / delete / consolidate / **normalize**) now apply to **both** halves of a collapsed stereo pair, matching clip gain. Consolidating a stereo track keeps it stereo (each channel flattens to its own file) instead of dropping to the left channel. Normalize applies **one shared gain** to the pair (the most conservative across both channels, so the loudest lands at target and the stereo image stays balanced).
  - **Making a track stereo hard-pans it L/R**: turning a track stereo — via the mixer's link-stereo, the PATCH page, or creating a stereo track in Add Tracks — now pans the left half hard-left and the right half hard-right, so the pair reproduces its full stereo image immediately (matching import). Un-linking back to mono recentres both. Buses are left centred. The two pans stay independently adjustable afterward.

### Changed (stereo collapse — earlier)
- **An imported stereo file is treated as one stereo track everywhere.** A pair *behaves* as a single stereo track across every surface:
  - **Pan** — import spreads the pair **hard-left / hard-right** for the full stereo image (was centre/centre, which summed toward mono).
  - **Persistence** — the pairing is written to `session_mix.json` **immediately on import**, so it survives reopen instead of being RAM-only (the old behaviour re-split it into two mono strips via the recovery path).
  - **Meterbridge** — a pair collapses to **one stereo meter** (the L meter shows the R as its second bar; the "… R" column is gone).
  - **Export dialog** (*Export individual tracks*) — **one row per strip**, labelled "… (stereo)", mapped back to both physical channels.
  - **Export files** — a pair bounces/exports as **one interleaved stereo file**, not two mono stems: `TrackExporter::exportStereoPair` (per-track, with sample-rate conversion) and `AudioEngine::bounceStereoPairToWav` (edited-arrangement stem, streamed). Both export callers skip the R half when its L is handled.
  - The mixer already collapsed a pair into one strip with one stereo meter; this closes the pan, persistence, meterbridge, export-list, and export-file gaps. Headless-tested (`StereoExportTests` + a bounce-pair case in `AudioCallbackTests`).

### Fixed (latest, recorder)
- **De-flaked the `session.report.json` part-file enumeration** (~7% failure rate, 2/30 runs). `drainOnce()` (stopRecording's final flush and the test harness's `drainPendingForTests`) fans out to every shard, but each shard's own `TimeSliceThread` is *also* draining it — two readers on a single-reader `AbstractFifo` corrupted the part-file list, byte counts, and sample totals (the auto-split bookkeeping). Added a **per-shard drain lock** so concurrent drains of the same shard serialise; different shards still drain in parallel, and it never touches the audio thread. Also a latent production race in `stopRecording`'s flush, not just the test. 0/50 + 0/25 stress runs after.

### Added (latest, family icons + gig build)
- **FORGE family icon** — the forged-Z mark (steel plate, ember glow, accent-hot groove, ZYNFORGE stamp) is now the app icon, generated from the family tokens; all six sibling apps received theirs.
- **Gig-build procedure** — a tested build is frozen to `/Applications/Zynforge Recording.app` (separate from the dev tree) for live use; experimental capture daemon stays OFF until the 64-ch soak. Known wart: a truly clean first launch can require moving the global prefs aside because per-index strip overrides persist — fix tracked in tasks.md.

### Added (design-system enforcement)
- **The design-system rules are now enforced, not just documented.** `tools/design_audit.sh` (ported from ZynForge Live's pre-commit audit) greps the app code for raw colours / bare white-black / raw fonts / un-catalogued alphas / non-token radii, and **runs in CI before every build**. It caught one real violation on first run (VcaPanel's raw radius 4 → `brand::radius::md`). Shared EDIT layout constants are tokens now (`space::editHeaderW`, `space::editWaveInset`) — killing the duplicated-literal "keep in sync" class that already shipped the playhead-drift bug. design.md's Component Reference gains **TrackRow, TransportBar, and BigClockPanel** (states, tokens, behaviour).

### Changed (FORGE family design system)
- **Recording's design values now come from the family-wide FORGE token source of truth.** The whole ZynForge family (Recording, Live, Stage, Acoustic, Speakers, Defeedback) gets one design language: `Desktop/zynforge/ZynForgeBrand/` holds `tokens.json` (every colour/size/timing, extracted byte-for-byte from this app's proven theme), `FORGE.md` (the family spec: the forge thesis, invariants, signature elements, per-app accent table), and a generator emitting `ForgeTokens.h` for JUCE apps + `forge-tokens.css` for the web/Electron apps. Recording vendors the generated header and `BrandColors.h`/`BrandTokens.h` define every constant **from** `forge::` values (41 colours + 30 numeric tokens rewired mechanically; helpers stay hand-written). **Zero visual change** — verified by build, the full suite, and a visual smoke. Editing `tokens.json` + regenerating now retunes the entire family from one place.

### Added (capture-split Phases 1d + 2)
- **Out-of-process recording, behind a flag** (Session ▸ *Capture daemon (experimental)*, persisted; **default OFF until the 64-channel hardware soak passes**). When enabled, RECORD routes the take through the `zynforge-capture` daemon — the GUI keeps its own device open for monitoring/meters/playback, the daemon writes the files, so **a GUI crash can no longer stop a take**. New `CaptureSupervisor` (`Source/Capture/CaptureSupervisor.{h,cpp}`): discovers/launches the daemon binary, attach-first connect, drives the take over the wire, GUI-side watchdog.
- **Phase 2 semantics shipped with it:** quitting the GUI **leaves a rolling take recording** (`shutdown()` never stops a recording daemon; an idle daemon we launched is asked to exit via a new `Quit` protocol verb — which the daemon itself **refuses mid-take**). A restarted GUI **reattaches to the rolling daemon** on launch (attach-first; never spawns a twin) and adopts the take — STOP closes it normally. The watchdog reports a dead daemon once, **loudly when it died mid-take** (no silent auto-relaunch — the engineer must see it). All of this is headless-tested end-to-end against the **real binary**: launch → record → supervisor "dies" → reattach → take still rolling → stop → verified WAV on disk → wire-quit (`CaptureSupervisorTests`).

### Added (capture-split Phase 1c)
- **`zynforge-capture` — the headless capture daemon exists.** A second binary (`build/ZynforgeCapture_artefacts/Release/ZynforgeCapture`, console app, no UI) that owns the audio device + the `MultitrackRecorder` out-of-process and is driven entirely over the local-socket CaptureProtocol: Hello handshake, SetTrackCount / SetCaptureFormat / ArmTrack, StartRecording(sessionDir) / StopRecording, with a 10 Hz `EngineStatus` push to the attached client. **Capture-only by design** — playback commands are refused (`"daemon is capture-only; playback is GUI-side"`); the point is a GUI death never stops a take. Stops cleanly on SIGTERM/SIGINT (closes the take + manifest first); SIGPIPE ignored so a dropped GUI socket can't kill it. The daemon engine (`Source/Capture/CaptureDaemon.{h,cpp}`) links into the test suite with a no-device test mode: `CaptureDaemonTests` records a real WAV take driven entirely over the wire (configure → start → synthetic input blocks → stop → verify the file's audio) and asserts the playback refusal. **Not yet wired into the GUI** — that's Phase 1d (CaptureClient integration + flagged cutover + soak).

### Fixed (latest, stereo clip gain)
- **Clip gain on a stereo track rode only the LEFT channel.** The EDIT view's gain handle (and the clip context menu's gain presets + custom-dB prompt) applied `setClipGainDb` only to the row's own physical track. The collapsed stereo row's peer list (`editGroupPeers`) now always includes each stereo-L peer's R partner (dedup-safe with edit groups), so gain rides, fades and the other peer-routed clip ops hit both halves of the pair as one stereo clip.

### Fixed (latest, debug + audit pass)
- **EDIT view burned ~100% of a core at idle — now ~6%.** Two unconditional repaints: `TrackRow::setPlayheadX()` repainted **every waveform row on every timer tick even when the playhead hadn't moved** (transport idle), and the time ruler repainted unconditionally at its 4 Hz idle rate (re-shaping all its text labels forever). The playhead push is now change-gated, and the idle ruler repaints only when something it draws actually changed (seek, markers, loop, edit cursor, session length); while the transport rolls both repaint at full rate as before.
- **Idle CPU cut ~3× in MIXER view (14% → ~5%).** Profiling the idle app showed the message thread burning in repaints: the **VCA panel blanket-repainted all 8 mini-strips 20×/sec** (the engine-sync lived *inside* `paint()`, so the panel had to keep repainting to stay fresh) and **MasterStrip rebuilt its output ComboBox every 100 ms tick**. The VCA sync moved into a change-gated `syncFromEngine()` (repaints only when the shown dB/colour actually moves), and `refreshOutputs()` now skips its rebuild while the device count + stereo mode are unchanged. Remaining idle load is the live input meters, by design.
- **CaptureClient crashed on teardown after a server-side disconnect** (caught by the new supersede test — `std::terminate` in the destructor). When the *daemon* dropped the connection, the reader thread cleared `connected` itself; a later `disconnect()` then early-returned without joining the finished-but-joinable reader, and destroying a joinable `std::thread` terminates the process (it also reset the socket under the reader). `disconnect()` now always joins a joinable reader.
- **CaptureServer accept-loop wedge**: a second GUI connection used to block the accept loop until the first GUI disconnected on its own (join-before-close). A new connection now **supersedes** the old one (old socket closed first, then joined) — regression-tested. Self-join deadlock guards (debug asserts) added to `stop()`/`disconnect()` against calling them from the reader-thread callbacks.

### Added (latest, capture-split Phase 1 transport)
- **Local-socket transport for the capture protocol** (`Source/Network/CaptureLink.{h,cpp}`). `CaptureServer` (daemon side) listens on loopback, holds one GUI connection, reads `Command` lines and pushes `status`/`reply`; `CaptureClient` (GUI side) connects, sends commands, receives status. A persistent bidirectional newline-JSON connection with an auto-handled **Hello version handshake** (a mismatched GUI/daemon is acked not-ok, never silently mis-records). Write failures fail the call rather than the process (SIGPIPE already ignored). Still **transport only** — not wired to a recorder. Headless **loopback tests** (`CaptureLinkTests`): real `CaptureServer`+`CaptureClient` over 127.0.0.1 exercise the handshake, a GUI→daemon command, a daemon→GUI status push, and version rejection (0 failures across 15 stress runs).

### Added (capture-split Phase 1 foundation)
- **Capture daemon ↔ GUI wire protocol — the contract, built and tested ahead of the daemon.** `Source/Network/CaptureProtocol.h` defines newline-delimited JSON messages tagged `cmd` / `reply` / `status`: a `Command` control vocabulary (Hello, Start/Stop recording + playback, ArmTrack, SetCaptureFormat, SetSessionDir, Ping), `status` wrapping `EngineStatus`, and a **Hello version handshake** that fails *loud* on a GUI/daemon version mismatch rather than risk a silent mis-record. Header-only, engine-free, transport-free — tested in isolation (`CaptureProtocolTests`) the same way ConsoleLink's protocol was proven before any hardware. It's **deliberately not wired to the recorder yet**: a half-built capture split that owns recording would *reduce* reliability, defeating the purpose. The remaining Phase-1 chunks (socket transport → `zynforge-capture` binary → GUI client → flagged cutover) are scoped in `decisions.md` + `tasks.md`.

### Added (latest, status boundary — capture-split Phase 0)
- **Canonical, serialisable `EngineStatus` snapshot** (`Source/Audio/EngineStatus.h`) — transport, position/elapsed, disk MB/s + last-write + minutes remaining, missed samples, CPU load, ring-buffer fill, BS.1770 loudness, format, and per-track {name, peak, rms, arm/mute/solo/monitor, stereo, colour}. `AudioEngine::captureStatus()` fills it at one chokepoint; it round-trips through JSON. This is Phase 0 of the capture-process split (see `decisions.md`): consumers read one struct instead of reaching into recorder/engine internals, and the same boundary works across a future process split. Two consumers migrated onto it so far: the **companion server's `/state.json`** (de-duplicating its direct-internal reads; same shape the web client consumes) and the **header readouts** — the PerfDashboard (CPU/disk/buffer/missed) and the BigClock loudness/disk feed now read one per-tick snapshot instead of a dozen scattered engine getters. Headless-tested (`EngineStatusTests`).

### Changed (latest, console link)
- **Console virtual-soundcheck control is now profile-based, not X32-only.** The connect dialog has a **console picker** (Behringer X32 / Midas M32, DiGiCo SD/Quantum, Yamaha CL/QL/RIVAGE, SSL Live, Allen & Heath dLive/Avantis/SQ, Generic OSC). `ConsoleLink` is now a transport + state machine driven by a pluggable `ConsoleProfile` (`Source/Network/ConsoleProfile.h`); each profile declares its capabilities honestly. The **X32/M32 profile** keeps full OSC control (repatch + head-amp gain capture). The large-format desks ship as **native-VSC profiles** — ZynForge records and plays their record card and the console's own Virtual Soundcheck does the repatch (those desks use non-OSC control or have no OSC repatch), so the per-input repatch/gain menu items grey out and the status line points you at the console. Per-console over-the-wire control (e.g. Yamaha SCP/TCP) is a tracked follow-up that needs a second transport layer + hardware. See `decisions.md` *Console VSC control is profile-based*. Headless-tested (`ConsoleLinkTests` gains a profile-capability case).

### Fixed (latest, EDIT playhead)
- **The EDIT time-ruler playhead and the waveform-lane playhead now line up.** They drifted a few pixels apart (offset `4 − 8·position`, so right at the start, crossing in the middle, left at the end) because the wave lanes inset their clip content by `brand::space::xs` (4 px each side) and mapped the playhead across `waveW − 8`, while the ruler mapped time across the full pane with no inset. The ruler's ticks, markers, and playhead now route through shared `rulerPxPerSec` / `rulerTimeToX` / `rulerXToTime` helpers that bake in the same 4 px inset. The lane playhead also now maps across the rows' content width (`list->getWidth()`) instead of the EditPage's visible width, so the two stay aligned when zoomed in as well.

### Fixed (latest, gig-one field report)
- **Meters are gig-snappy** — 60 Hz while the transport rolls (idle throttle unchanged) + faster fall ballistics, so they track the program like a console bridge.
- **Fader scroll is precise everywhere** — new `FineFader` on channel, VCA, *and* master faders: a wheel notch = exactly 0.5 dB (Shift = 0.1 dB), with trackpad-delta accumulation. No more coarse jumps; the master's scroll is re-enabled because a deliberate 0.5 dB trim can't yank it like the old default could.
- **EDIT view follows the take** — during recording the playhead and page auto-scroll track the recorder's elapsed position on the live timeline, so you watch the waveform roll instead of a parked view.
- **Waveform builds faster** after record/load — the thumbnail scan thread now runs at high priority.
- **Stereo-as-one-file recording is ADR'd** (the gig's #1 ask) — phased plan in `decisions.md`; it's the next major project.

### Fixed (master strip)
- **The master fader's value box no longer collides with the etched "ZYNFORGE" maker's mark.** `MasterStrip::resized()` laid the meter + fader (whose value text box shows e.g. "0.0 dB") all the way to the plate bottom, but `paint()` stamps the etched wordmark into the bottom 15 px — so the two overlapped. `resized()` now reserves that mark band (shared `kMarkBandH` constant keeps paint + layout in sync).

### Fixed (latest, console link)
- **Console reconnect was silently broken.** Disconnecting from the desk and connecting again failed without explanation: `juce::DatagramSocket::shutdown()` permanently invalidates the socket handle (sets it to −1, never reopened), so re-binding the reused socket always returned false. `ConsoleLink` now creates a fresh `DatagramSocket` on every `connect()`. Regression-tested with a real connect → disconnect → reconnect cycle (the test fails on the old code).
- **Capturing head-amp gains while the desk is unreachable no longer wipes the saved capture.** `captureGains()` clears the in-memory gains before polling; if no replies come back, the delayed auto-save now skips writing rather than overwriting a good `console_state.json` with an empty one.

### Added (latest, console link)
- **One-tap soundcheck repatch + head-amp gain capture for X32 / M32** (Session ▸ *Console: …*). Connect to the desk over OSC (UDP 10023), then: **SOUNDCHECK patch** first *queries* the console's four input-routing blocks and stashes whatever the show patch is (analog, AES50 stage boxes — no assumptions), then flips them to the card returns; **back to STAGE** restores the stashed patch verbatim. **Capture head-amp gains** polls `/headamp/NNN/gain` for every strip and saves them (with dB values) into the session's `console_state.json`; **restore head-amp gains** writes them back to the desk — recall the preamps to exactly where they were on show night, so virtual soundcheck hits the console at show levels. Stashed patch + gains survive to VSC day with the session and reload on connect. Refuses to "restore" a stage patch it never captured. Every message format is unit-tested against the public X32 OSC protocol through a transport seam (`ConsoleLinkTests`) — no console needed for the suite.

### Added (latest, deliverables)
- **Detect songs → markers** (Session ▸ *Detect songs → markers…*). Scans the recorded tracks after the show and drops a named marker ("Song 1…n") at every song start, so next-day virtual soundcheck is "jump to song 4" instead of scrubbing a 2-hour timeline. Live-aware detection: naive silence detection fails on live recordings (ambient/vocal mics stay hot with crowd noise between songs), so each track gets its own 100 ms peak envelope and a moment counts as *music* only when **at least 2 tracks are active at once** — the band lights up many channels simultaneously, applause on a couple of mics doesn't. Short dips inside a song (< 4 s) don't split it; runs shorter than 60 s aren't songs. Rename the markers from the Marker List. Headless-tested (`SongDetectorTests`, incl. the hot-ambient-mic case).
- **Post-show QC report** (Session ▸ *Post-show QC report…*). Scans every recorded track in the background and pops a sortable table — **peak dBFS**, **BS.1770 integrated loudness**, **clipping events** (flat-top runs ≥ 3 samples at ≥ 0.999 FS, each with its timecode), and the **between-song noise floor** (10th percentile of 100 ms RMS windows). Click the *Clips* column header and the problem channels float to the top. A plain-text report (`Export Files/QC Report <stamp>.txt`) is written alongside, including the recorder's missed-samples count from `session.report.json` — "channel 23 clipped 4 times during song 6" is now a 10-second lookup the morning after. Streamed analysis (never loads a track into RAM); headless-tested (`QcAnalyzerTests`).

### Added (latest, show readiness)
- **Crash telemetry on launch.** If the app crashed since the previous run, the next launch surfaces it: a notice with the report's timestamp, exception type/signal and termination reason, plus **Copy details** (paste-ready for a GitHub issue) and **Reveal in Finder**. First run sets a baseline silently; nothing pops on a clean history. (`Source/Audio/CrashReportScan.h`, headless-tested.)
- **Pre-flight checklist now *measures* the rig instead of reading config.** New probes on top of the existing snapshot: **measured disk write speed** of the session volume (streams a 16 MB probe file and times it) vs. the throughput the armed channel count × format actually demands, with a 1.5× jitter margin; **every mirror drive verified mounted *and writable*** (a real create-write-delete probe, not `isDirectory()`); **live CPU callback load** (green < 50 %, amber < 80 %); **session-vs-device sample-rate mismatch** (catches the wrong-pitch virtual soundcheck before the band hears it); and **signal presence on armed inputs** (N of M armed channels showing > −60 dBFS at line check). Probes live in `Source/Audio/PreflightProbes.h`, headless-tested (`PreflightTests`, suite now 202 groups).

### Changed (latest, memory)
- **Bounce / consolidate / stereo-mix renders now stream to disk in 64k-sample windows** instead of materialising the whole arrangement in RAM. Bouncing stems or the stereo mix of a multi-hour show previously allocated one flat buffer per track (a 3-hour mono track ≈ 2 GB) plus a full-length stereo buffer for the mix — long sessions could push the app into multi-GB territory or hit the 2³¹-sample buffer cap. The render core (`forEachArrangementWindow` / `forEachStereoMixWindow`) now hands fixed windows straight to the 24-bit WAV writer, so bounces run in a few MB regardless of show length, and **Consolidate** writes only the selected range without rendering the whole track first. Output is sample-identical (the window size is a multiple of the 512-sample automation step). Same audio, flat memory.
- **Tab-to-transient analysis no longer loads 30 minutes of audio per track.** The transient-cache build read up to ~345 MB per track into one buffer; it now scans in overlapped ~60 s chunks (~12 MB), with identical onsets.
- **Cross-track clip readers are pruned when nothing references them.** Every Consolidate / cross-track paste opens a buffered reader for its file; superseded ones used to stay open (buffer + file handle) until the session closed. They're now released as soon as no clip on any track uses the file.

### Fixed (latest, tests)
- **De-flaked the volume-automation playback test.** "Volume automation attenuates the playback output by position" failed intermittently (~1 in 3 runs) under no code fault. The player reads through a `BufferingAudioReader` that buffers a window around the *current* position on a background thread; the test warmed the buffer at position 0, then seeked to sample 40000 to read the attenuated tail, then seeked **back** to 0 to measure the loud head — by which point the buffer window had moved to 40000, so the head read sometimes returned silence and the `high > 0.20` assertion flaked. Reordered so the loud head is measured **first**, while the buffer is still warm at 0, then the tail region is warmed with a short re-seek loop before the quiet sample is measured. 6 consecutive full-suite runs now pass clean (198 groups, 0 failures). No production-code change — test-only race.

### Fixed (latest, companion)
- **"Start companion server on :9000…" now actually works** — it was **dead code**. The menu item used id 270, which falls inside the `menuItemSelected` dispatch range `261..289` (template-as-default), so every click was routed to the *template* handler and the companion code never ran — the server never started, nothing was copied to the clipboard, and there was no error. Moved the companion item to id 950 (and the new Auto-Save & Backup item, which had the same latent issue at id 283, to 951) — both now outside every dispatch range. Added a regression guard to `MenuDispatchTests` that fails if a marquee static item's id lands in a dispatch range, plus a logged reason when a bind fails.

### Added (latest, safety)
- **Auto-save + full backup-session, with a configurable interval.** Session ▸ **Auto-Save & Backup…** opens a picker — **Off / 1 / 2 / 5 / 10 / 15 minutes** (default 5). When on, the app periodically writes the session (mix, cues, automation, layout) to disk **and** drops a complete **backup session** into the session's own `Session File Backups/` folder: a timestamped sub-folder `<Name>_<stamp>/` holding a copy of every file that defines the session (`.zfproj`, `session_mix.json`, `session_settings.json`, `markers.json`) — everything needed to restore it, **excluding** the immutable multi-GB audio (which lives once in `Audio Files/`; to restore, copy the snapshot's files back over the session root). Keeps the 10 newest and sits quietly in the footer (`Auto-saved HH:MM:SS`) rather than popping a toast. Every manual Save and cue edit drops the same full backup session now, too. Recordings remain saved live and independent of this — a take is never at risk either way. The original undo-count gate described by this release entry was removed on 2026-08-18 because valid session mutations bypass undo. (Backup logic is `Source/Audio/SessionBackup.h`, headless-tested.)

### Changed (latest, capture)
- **Post-stop integrity hashing is ~100× faster.** The `session.report.json` SHA-256 manifest used to hash recorded audio with a portable software SHA at background QoS — an overnight 2-track / 8.6 GB take took ~8 minutes to finish hashing. It now (a) uses the CPU's **hardware SHA extensions** via `CC_SHA256` (ARMv8 crypto / SHA-NI), (b) **hashes files in parallel**, and (c) runs at **utility QoS** (still yields to the UI/next take, but isn't throttled to a trickle). Measured on the real 4.31 GB take: ~2.8 s/file in hardware vs ~480 s for the pair before — and both files now run concurrently. Digests are byte-identical to `shasum -a 256`, so the manifest stays verifiable with standard tools (`tools/verify_take.sh` unchanged). Validated against the canonical FIPS-180 vectors + `juce::SHA256` across buffer boundaries.

### Fixed (latest, companion security)
- **Companion client now sends its access token on every request — including the audio stream.** Under the token regime the served page still hard-coded `/state.json`, `/cmd` and `<source src="/stream.wav">` with no token, so once you opened `/?t=<token>` every follow-up request 401'd — the strips, transport, and remote-audition stream were all locked out. The page now reads the token from its own URL and threads it onto each sub-request; since an `<audio>` element can't set an `Authorization` header, the stream carries `?t=<token>` in its URL. So **`/stream.wav` is now properly access-controlled** (no token → 401), not open and not broken. Transport confidentiality is still delivered by fronting loopback with a tunnel (no in-app TLS — see `decisions.md`). Locked by a headless integration test that drives the real server on loopback.

### Added (latest, design system)
- **Error toasts for hard failures** — the non-modal toast pill gained a fourth, **red** `Error` variant (alongside Info / Success / Warning). Genuine failures the engineer must act on — disk full / out of space, audio device lost, a write that couldn't complete — now flash red instead of amber-or-grey, so they read as danger even at the edge of vision. `showStatus()` routes by message severity automatically.
- **Documented the component system** — `design.md` now carries a *Component Reference* with the state × variant matrix for every interactive component (Button, Toast, Channel strip, Fader, LED/Meter, Dialog), so the system is documented as a system, not just enforced in code.

### Changed (latest, design system)
- **Closed the last token-bypass gaps** (full `/design-system` audit): the strip-silence dialog was the one place bypassing *both* the colour and font tokens (raw `Colour::fromRGB` + raw `juce::Font`) — now `brand::textPrimary` + `brand::type::uiBody()`. A stray inline `0.18f` → `alpha::subtle`, a raw `3.0f` corner → `radius::md`, an un-catalogued `0.80f` → `alpha::prominent`. The two unused type-scale rungs (`subhead`/`display`) are annotated as reserved continuous-scale steps. Result: **zero** raw colours/fonts/uncatalogued alphas outside the theme layer.

### Added (latest, control surfaces)
- **MCU surface: master fader, jog-wheel scrub, and 7-segment time display** — the Mackie/FaderPort surface now drives more than the 8 channel strips. The **9th (master) motor fader** rides the master / monitor level (and the app echoes its position back); the big **jog wheel scrubs the transport** (relative encoder, ~1 frame per tick); and the surface's **LED time display shows the playhead** as `HH:MM:SS:FF` (30 fps), updated live. Master gain is stored atomically off the MIDI thread (no per-tick file I/O); jog uses the player's atomic, clamped position store. Pure protocol helpers (`mcu::masterFader` / `decodeJogDelta` / `timeString` / `timeDisplayMessages`) are headless-tested — 175 → 179 groups.

### Changed (latest, hardening)
- **Removed the dead, buggy `SessionSettingsDialog` duplicate** — Session ▸ "Session Format & Recording…" was served by an inline panel, while a separate `SessionSettingsDialog.{h,cpp}` (216 lines) shipped *unused* and still carried the old bugs (read + wrote the device sample rate, not the session's). Deleted it so there's no buggy twin to confuse the next change; the live panel keeps the session-rate-aware behaviour and the relocate path. Renamed its `StubContent` struct to `SessionFormatContent` (no "stub" in shipping code).

### Fixed (latest, UI polish)
- **Mojibaked glyphs in rendered text** — the bundled font renders non-ASCII char literals as garbage (`â` / `Ã`), so all rendered arrows/symbols are now ASCII: `→`/`↔` in menus + status messages, and the `×` (remove), `•` (OSC), `✓` (BACKUP) button glyphs (`x` / `*` / `OK`). Comments keep their nice arrows.
- **"Colour selected…" and "Batch Colour Channels…" now use the app's gradient picker** — both were the OS colourspace selector; they now open the same hue×shade `StripColourPicker` as per-strip + EDIT recolour.
- **Solo Selection (A) is a toggle** — press A to solo the selected strips, press A again to clear it.
- **Save menu + shortcut** — "Save Session State" → **Save** with a working **Cmd+S**; "Save Session As…" → **Save As…**.
- **"Analyse for noise / hum / bumps…" tells you when there's nothing to analyse** — instead of silently scanning an empty session, it now says "No recorded audio to analyse — record a take first."

### Added (latest, interchange)
- **Export Timeline (markers/cues/tracks) as CSV** — File ▸ Export ▸ *Export Timeline…* writes a portable sidecar listing every track→`Track_NN.wav`, plus all markers and cues as **timecode (HH:MM:SS:FF) + sample positions**, so a session can be reconstructed in another DAW (Pro Tools / Nuendo / Reaper). RFC-4180 CSV (names with commas/quotes are escaped). This is the tractable interchange step — not full AAF, which is scoped as a separate effort. Pure builder is headless-tested (timecode mapping, CSV escaping, section emission) — 151 → 155 groups.

### Added (latest, control surfaces)
- **MIDI control surface (Mackie Control / FaderPort) is now live, bidirectional** — ticking Mackie Control or PreSonus FaderPort in Control Surfaces (after setting its MIDI In/Out in the panel) opens a real surface: motor **faders move channel gain** and the app echoes positions back; **transport** (play/stop), **mute / solo / arm** buttons drive the channels and light their LEDs; **scribble strips** show channel names. v1 covers the first 8 channels. Channel state is applied straight off the MIDI thread (atomic); transport is marshalled to the message thread. (`McuProtocol` + `MidiControlSurface`, headless-tested.)

### Added (latest, sync)
- **Chase external timecode (LTC / MTC)** — Session ▸ *Chase external timecode*. The transport now follows an external timecode master: **LTC** decoded off any audio input strip (biphase-mark decoder, already present) or **MTC** over a selectable MIDI input (newly wired). When the master rolls, playback starts and the playhead locks to the incoming timecode (resync on >80 ms drift, free-run otherwise); when the master parks, the transport stops. Frame rate (24/25/29.97/30) is read from the stream. Pick the source from the submenu (LTC ▸ input strip, or MTC ▸ MIDI device). Decoder headless-tested (MTC quarter-frame assembly incl. two-digit fields + frame rate, full-frame, partial-run rejection, LTC presence) — 143 → 149 groups.

### Added (latest, soundcheck)
- **Trim-Follow (console gain compensation for virtual soundcheck)** — Session ▸ *Trim-Follow* (toggle). When on, the console's per-channel **input gain / trim** (pushed over OSC) is tracked against the gain each take was recorded at, and the difference is applied to playback. So riding a desk preamp during soundcheck moves the recorded track exactly as it would the live mic — the missing piece that lets you tune the system off recorded multitrack. Applies to the recorded playback only (live input is untouched), reaches the monitor sum and routed outputs, snapshots the capture reference at record-start, and is off by default. OSC keys `gain`/`trim`/`preamp` on every dialect (DiGiCo/A&H/SSL/Yamaha/generic); `fader` is deliberately not mapped. Headless-tested (143 groups).

### Fixed (latest, EDIT)
- **Clip-gain readout no longer clips "dB" to "d"** — the GAIN pill was too narrow for the unit at that font, and `drawText` truncated rather than fit; widened the pill + trimmed the font so it always reads e.g. `GAIN +0.0 dB`.


### Added (latest)
- **Sample-rate mismatch warning** — the app continuously compares the audio device's *live* rate (e.g. the incoming Dante / wordclock) against the session's rate (the loaded take's file rate, or the rate the session was created at) and warns on **any** divergence — 44.1 / 48 / 88.2 / 96 / 176.4 / 192 kHz. A persistent record-red banner sits in the header the whole time they disagree (so it can't scroll away), plus a one-shot dialog while stopped. Clears automatically once the clock matches again.

### Fixed (latest, EDIT)
- **Recording lanes show the red live envelope again, not blocky garbage** — regression: on record-start the EDIT view re-pointed each lane's thumbnail at the just-created, still-being-written `Track_NN.wav`, so it scanned a partial file and the mono paint path (an `else if`) drew that blocky partial *instead of* the red live-capture envelope. Now (1) the live red envelope takes priority in paint over any file thumbnail while a take is rolling (mono + stereo), and (2) `refresh()` keeps the lanes clear during recording instead of scanning the growing WAVs (also removes a 55-channel mid-capture disk read that contended with the recorder's writes). The real full-resolution waveform still swaps in cleanly the moment the take stops.

### Fixed (latest, session)
- **Session Settings now shows + changes the *session* sample rate, not the device's** — it read and wrote the live audio-device rate, so a Dante clock-slave at 48 kHz made a 44.1 kHz session display "48 kHz", and Apply only nudged the device (which a slaved clock ignores) so nothing stuck. It now shows the session's real rate and Apply sets the session rate authoritatively (updates the record-guard + asks the hardware to follow; if the device clock won't move, the mismatch banner correctly stays lit). Rate list expanded to 44.1 / 48 / 88.2 / 96 / 176.4 / 192 kHz.

### Changed (latest, session)
- **Session menu: fixed `&&` in two item names** — "Session Format **&&** Recording…" / "Session Info **&&** Notes…" had a stray double ampersand (it rendered literally); now a single `&`.
- **Session Settings can relocate the session after creation** — Session ▸ "Session Format & Recording…" (which already changes sample rate / audio format / bit depth post-creation) now also shows the **Recording Path** and a **Change…** button. Change… moves the whole active session folder — recorded audio included — to a new drive/location and re-pins everything there. Stopped-only; the copy runs on a background thread so a cross-volume move doesn't freeze the UI, and on failure the session is left in place.

### Changed (latest, protection)
- **Recording is hard-blocked on a sample-rate mismatch** — `AudioEngine::startRecording` now refuses to arm if the device clock disagrees with the session rate, so *no* path (record button, transport bar, punch auto-record, companion) can start a silent wrong-speed/pitch take. The record button shows why and re-pops the warning. Top-level data-integrity guard.
- **Fixed mojibake in the mismatch banner** — the warning-triangle glyph rendered as `â` in the bundled Inter font; the banner is now plain ASCII (`! SAMPLE-RATE MISMATCH device 48 kHz vs session 44.1 kHz - recording blocked`), red carries the alarm.

### Changed (latest, dialogs)
- **Audio Device: Apply (and Cancel) now close the panel** — the buttons previously just showed "Applied." and left the window open (they called `exitModalState`, a no-op for this non-modal panel). They now hide the panel, which the header-tab reaper finishes. Cancel still restores the pre-edit device state.
- **Meterbridge closes on click-away** — clicking anywhere outside the floating METERS window now dismisses it (popup-style), in addition to the close box / METERS tab toggle. (Shared `DismissOnOutsideClick`.)

### Added (latest, EDIT)
- **EDIT: resize all track rows at once** — track-height changes were per-row only. Now you can size every lane together two ways: **Option-drag** any row's bottom edge and all rows follow to that height live, or right-click a row and pick **Set all tracks to ▸** (micro … extreme / fit to window) to snap every lane to a preset. Single-row resize (plain drag / the normal size list) is unchanged.
- **Tab walks the input list when renaming inline in MIXER + EDIT too** — renaming a channel directly on its strip (MIXER) or row header (EDIT) by double-clicking the name now responds to **Tab** / **Shift+Tab**: it commits the current name and opens the next / previous channel's name editor (wrapping at the ends), scrolling that channel into view first. Same keyboard-only flow as the Rename Channels dialog — type, Tab, type, Tab — now from any of the three places you can rename. (Shared `RenameLabel`.)
- **Rename Channels: Tab walks down the input list** — in the Rename Channels dialog (Track ▸ Batch Rename Channels…), after typing a name you can press **Tab** to jump straight to the next channel's field (and **Shift+Tab** for the previous one), wrapping at the ends. The list scrolls to keep the focused field in view, and the dialog now opens with the first field focused — so you can rename a whole input list keyboard-only: type, Tab, type, Tab.
- **Welcome ▸ New Session picks the record-from input + monitor output device** — the New-session pane of the boot Welcome dialog now has two extra dropdowns, **Input Device (record from)** and **Output Device (monitor)**, populated from the current audio device type and pre-selected to whatever the engine is using. Pick them when you create the session and the choice is applied to the hardware immediately (alongside the sample rate), so the very first take captures from the device you intended and monitoring goes to the right output — no detour through Audio Settings. Leaving them at the current device is a no-op.

### Changed (security)
- **Companion server: secure remote access via tunnels, documented (no in-app TLS)** — the companion stays **loopback-only + token** (secure on the machine), and rather than shipping a self-signed-cert HTTPS stack (browser warnings, extra attack surface), secure phone/off-machine access is now done by fronting `127.0.0.1:9000` with a **tunnel** — Tailscale `serve`, Cloudflare Tunnel, or `ssh -L` — which provides real CA-backed TLS for free. README gained a "Companion server — Security & secure remote access" section with copy-paste recipes; the in-app start message points to it, and the host warns if the server is ever exposed on the LAN in plaintext. See `decisions.md`.

### Removed (latest)
- **Redundant EDIT horizontal scrollbar** — when zoomed into the timeline, the EDIT view showed *two* near-identical blue bars at the bottom: a horizontal scrollbar and the overview-navigator (`TimelineMinimap`). The scrollbar is gone; the overview navigator stays — it does everything the scrollbar did and more (shows the whole take + your position, click/drag to jump). Horizontal scrolling still works via trackpad/wheel.
- **Global clip-tally bar** — the thin red bar that flashed across the top of the track area when any channel clipped (the "PeakTally") has been removed at the engineer's request. Clip indication still lives on each strip's meter (the clip pip / CLIP×n label); click a meter to clear its latch.

### Changed (latest)
- **Export ▸ Export Individual Tracks is now a multi-select flow** — instead of a submenu where you pick one track at a time, **Export ▸ Export Individual Tracks…** opens a dialog listing every track in the session with a tick per track (Select all / Clear, scrollable for big sessions). Tick the ones you want, hit **Export**, then choose the format (WAV / AIFF / FLAC / MP3 + rate / bit-depth or bitrate), then the destination folder. New `TrackSelectDialog`; the format step reuses the existing `ExportDialog`.
- **EDIT tools get Pro Tools-style single-key shortcuts** — `S` Smart · `T` Trim · `R` Range/Selector · `G` Grabber/Move · `F` Fade · `B` Scrub, active in the EDIT view (skipped while renaming). "Separate clip" moved off the bare `S`/`B` keys onto **Cmd+E** (separates at the selected range if one is set, else splits at the playhead) — matching Pro Tools — and the Edit-menu item now reads "Separate Clip … ⌘E".
- **EDIT header meter slimmed + cleaned** — the per-row level meter dropped its cramped dB-label gutter for a clean narrow bar (80 px → 22 px). Reads clearer at a glance while editing; full labelled metering still lives on the MIXER strip.
- **EDIT header column now stays pinned when scrolling horizontally** — at zoom > 1 the row header (colour swatch, name, R/I/S/M, VIEW, meter, routing) used to scroll off-screen to the left with the waveform. It now floats pinned to the left edge while the timeline scrolls underneath, so the controls + meter are always reachable.
- **Channels default to neutral grey; gradient colour picker** — a newly-added channel is grey until you colour it. The swatch popup is a 2-D gradient (hue across the columns × light→dark down the rows) with the strip's current colour pinned as the first swatch and an explicit **OK** button (clicking a swatch live-previews; OK confirms + closes); **Default** reverts to grey. The free-form "Custom…" selector was removed.
- **Menu split: "Edit" vs new "Track" menu** — the Edit menu now holds only timeline/audio editing (Separate, Crop, Range, Snap, Punch, Remove Last Capture, Undo/Redo). Channel/mixer-strip management (Cut/Copy/Paste/Delete strips, Solo Selection, Batch Rename/Colour, the Selection submenu) moved to a dedicated **Track** menu — the way a real DAW separates clip editing from track management. All shortcuts unchanged.
- **EDIT timeline grid** — faint vertical grid lines now sit behind the clips, aligned to the ruler's 1-2-5 second steps (minor + major), so the time scale reads across every lane and snap has visible context.
- **EDIT snap extended to trim** — trim-left/right drags now snap their dragged edge to the grid/nearest marker too (previously only Move snapped).
- **EDIT clips now render as DAW-style region blocks** — each clip/take is framed as a discrete block with a name-header bar and a coloured border (instead of one continuous waveform). The yellow clip-start "cut-flag" is gone — a clip's border now shows where it begins. Lane area not covered by a clip is masked to the lane background, so trimmed/split clips read as separate blocks. (`EditPage.cpp`.)

### Added (latest)
- **Long WAV takes are one continuous RF64 file (no more multi-part splits) + crash-safe headers** — a WAV recording that crosses the 4 GiB RIFF limit is now written as a single **RF64** file (one `Track_01.wav`) instead of being split into `Track_01_part02.wav`, `_part03`, … that you had to re-import and consolidate. JUCE writes a normal RIFF file under 4 GiB and promotes the header to RF64 above it; every modern DAW (Pro Tools, Logic, Reaper, Nuendo) reads RF64. To keep one big file safe, the recorder now **rewrites each open file's header every ~5 seconds** while recording, so if the app or machine dies mid-take the file is still readable up to the last flush (header valid, not zero-length) — a crash-safety improvement for AIFF/FLAC too. AIFF and FLAC still auto-split (no RF64 there). See `decisions.md` *RF64 for WAV via JUCE + periodic header flush*.
- **Delete a channel from the EDIT view** — channel removal used to live only under Track ▸ Delete Selected Strips (after clicking the row's narrow name area), and the EDIT Delete key only ever removed clips/ranges, so there was no obvious way to drop a channel while editing. Now: **right-click a track header ▸ Delete Channel**, or select a channel header and press **Delete/Backspace** when no clip or range is targeted. Both confirm first ("Delete channel?"); the recorded files stay on disk — only the channel is removed from the session.
- **EDIT view — Pro Tools-parity edit pass:**
  - **Strip Silence** (Edit menu) — separates each target track's take into clips around the silent gaps and drops the dead air. Opens a **settings box with draggable sliders** (Strip threshold dB, Min strip/silence ms, Min clip length ms, Clip start/end pad ms) before applying. Non-destructive, undoable.
  - **Heal Separation** (Cmd+H) — rejoins a clean split at the playhead, or every healable boundary in the selection (only merges clips genuinely contiguous in the same file).
  - **Consolidate** (Edit menu, and per-clip in the right-click menu) — flattens a range / clip into one new flat file (bakes in gains + fades + clip order).
  - **Clip gain — Pro Tools-style corner fader** — every clip has a gain handle in its bottom-left corner (fader track + triangular thumb + a dB readout on a dark pill). Drag it to ride the level (relative, −60..+12 dB); **Alt/Option-click resets to 0 dB**. The drawn **waveform scales with the gain** (boost = taller, cut = shorter, live while dragging), and playback follows.
  - **Zoom to Selection** (E) — fit the selected range to the EDIT viewport.
  - **Numeric selection readout** — the ruler shows `Sel <start> ▸ <end> (<length>)` in M:SS.mmm when a range is selected.
  - **Clip right-click menu** gained **Rename clip…** and **Consolidate clip** (on top of the existing mute/lock/duplicate/delete/gain/fades).
- **Cmd+Z now undoes mixer moves too** — Undo previously only covered clip + automation edits, so the everyday operations (fader, pan, mute, solo, **rename, recolour**, routing) couldn't be undone and the Undo menu stayed greyed. A coalesced poll now snapshots the mixer and records a single undo step once a change settles (~300 ms — a fader drag is one step, not one per pixel). **Recording is deliberately not undoable** — a captured take can't be undone away.
- **Delete asks before removing a recording** — pressing Delete on a clip/range in EDIT now pops a confirmation ("Delete recording?"). The recorded file stays on disk; Delete only pulls the clip from the arrangement, and Cmd+Z restores it. Shift+Delete (ripple) confirms too.

### Fixed (latest)
- **Deleting a clip now clears its waveform** — after deleting the last clip on a track, the EDIT lane kept showing the waveform because the recorded `Track_NN.wav` is still on disk and the view fell back to drawing the whole-file thumbnail (the same fallback used for a fresh/live take). The view now distinguishes "fresh take, never edited" from "arrangement emptied by the engineer" and draws an empty lane in the latter case (both the waveform lane and the faint substrate behind automation lanes). The live-capture envelope still draws while recording.

### Added (latest)
- **Playhead follows playback in EDIT** — on a long take zoomed in, the timeline now **auto-scrolls to keep the playhead on screen** while playing (page-scrolls when it nears the right edge, showing the audio coming up). Stays put while stopped so you can scroll freely.
- **Normalize clip** — right-click a clip ▸ **Normalize clip**: scans the clip's audio for its peak and sets the clip gain so the peak hits ~−0.3 dBFS. Non-destructive (the file is untouched; Alt-click the gain resets it), capped by the +12 dB clip-gain ceiling. Great for bringing a quiet DI/take up in virtual soundcheck.
- **Zero-crossing snap (click-free cuts)** — Separate/split now nudges the cut to the nearest audio zero crossing (±5 ms) so hard cuts don't click. Multitrack splits use one reference track so every track is cut at the same sample (coherent edit). Toggle in **Edit ▸ Snap edits to zero-crossing**.
- **Timeline zoom shortcuts** — **Cmd+]** zooms in, **Cmd+[** zooms out on the EDIT timeline.
- **Clearer clip-gain readout** — the clip-gain handle's green arrow is replaced by a small fader grip plus an always-visible **"GAIN ±X.X dB"** label, so it reads as a labelled gain control instead of a mystery icon. (Drag it to ride the level; Alt-click still resets to 0 dB.)
- **Loop-play transport button (wired)** — the transport ⟲ button is now a real loop-PLAY toggle: turn it on and playback **repeats the selected range forever** (or the whole take if nothing's selected). It lights up while active, and toggling it off stops the wrap without clearing your selection. Crucially it's now **independent of the loop region**, so selecting a range to edit no longer forces playback to loop.
- **Range Selector: select all tracks** — hold **Option/Alt** while dragging the Selector to make the range span **every track** (instead of just the one you drag on). Cmd+A also extends a range to all tracks.
- **Close Session save prompt** — File ▸ Close Session now offers **Save & Close / Close Without Saving / Cancel** (the same choice as quitting), then returns to the Welcome screen — only the session closes, the app stays open.
- **Cmd++ toggles MIXER ⇄ EDIT** — press Cmd and `+` (the `=`/`+` key, or numpad `+`) to jump into the EDIT view, press again to go back to the MIXER. Ignored while renaming a strip.
- **Header tab panels toggle + light up** — DEVICE / PATCH / METERS are now **non-modal** floating panels: pressing the tab opens the panel and **pressing it again closes it**, and the button **glows (engaged amber) while its panel is open** (clearing when you close it via the tab or the panel's own close box). Previously these opened *modally* — they blocked the mixer and couldn't be clicked again to close. You can now keep working in the mixer/EDIT with the meterbridge (or patch/device) open on a second display.

### Fixed (ui)
- **Range Selector now selects one track, not all** — dragging a range with the Selector tool used to shade the time range across *every* track (it set the global loop region, which each row drew), so it looked like all tracks were selected. The Selector now **selects the track you drag on** (Shift-drag to add more), the range shading **only highlights the selected track(s)**, and range edits (Delete / Crop) apply to them. A global loop set via `,` / `.` with nothing selected still spans all tracks (for loop playback).
- **EDIT horizontal trackpad/wheel scroll restored** — removing the redundant horizontal scrollbar accidentally disabled horizontal scrolling; the viewport now scrolls left/right via trackpad/wheel again (the scrollbar stays hidden, the overview navigator remains).

### Added (session)
- **File ▸ Close Session** — close the current session back to the Welcome screen **without quitting the app**, so you can start or open another session between sets instead of force-quitting and relaunching. Confirms first (recorded audio is always on disk; only unsaved mixer/edit/cue/automation changes are lost), then resets every session-scoped bit of state (audio, clips, markers, automation, cues, mixer strips, undo) to the clean slate and shows the New / Open welcome.

### Fixed (persistence)
- **Per-strip layout no longer leaks across sessions; `session_mix.json` is versioned** — `isBus`, **VCA group**, and **edit group** were still stored in *global* `appProps` keyed by index, so opening a different session inherited the previous one's bus/grouping layout (the same bug class the aux sends had — and the VCA/edit-group copies also went *stale* after a strip reorder, since `swapTracks` never swapped them). All three are now authoritative in `session_mix.json` only; the engine no longer reads or writes them to `appProps`. `session_mix.json` gained a `formatVersion` field (v1) for forward-compatible schema evolution, and the loader is hardened against corrupt/truncated files (unparseable → ignored, absurd `trackCount` → clamped, out-of-range strip index → skipped — all covered by a new test). The session-state round-trip test now covers `isBus` + aux sends + VCA/edit groups, and a new regression test guards the device-restart path (prepare→release→prepare must preserve the track set — the device-change crash class). Also fixed a flaky report test (SHA-256 hashing is now async, so the test waits for it) and a timing-flaky auto-split test.
- **`session.report.json` is now written instantly on stop, every time** — the integrity manifest used to be written *only* on a background thread after hashing every recorded file (GBs), so a large take could finish with no report at all. Now a complete metadata report (track counts, sample totals, missed samples, file lists) is written **synchronously the moment recording stops** with `"sha256Pending": true`; a **background-QoS** thread then hashes the audio and rewrites the report with the sha256 sums (flipping `sha256Pending` to false). The hash pass no longer pegs multiple cores at foreground priority after a big take, and if the app is killed mid-hash the metadata report still stands.
- **Idle CPU drops dramatically at rest** — every channel strip ran a 1024-pt FFT + repaint at 24 Hz forever (even on silence) for its mini-spectrum, which kept the app at tens of % CPU at rest. The spectrum now skips the FFT and goes fully idle once a strip's signal falls below ~−70 dBFS, fading the bars out first; it resumes instantly when signal returns. In addition, when the transport is **stopped** (not recording/playing) and a strip isn't armed/monitored, its LED meter + spectrum **throttle from 30/24 Hz to ~8 Hz** — the meters still move so you can see signal, at a fraction of the cost across 32 strips; they snap back to full rate on record/play/arm. Per-strip dB/clip labels also stop re-laying-out 10×/s unless the value changed. Net: silent idle ~45% → ~0.3%; 32 live inputs at rest ~50% → ~30%.

### Added (latest)
- **Live recording readout — audio load · buffer · disk, prominent while recording** — the header performance dashboard now shows the device **sample rate + actual buffer size in samples** (the real glitch-headroom number), labels the load row **AUDIO** to make clear it's the true CoreAudio callback load (the dropout predictor, not whole-app CPU), and grows larger with a record-red border while a take is rolling so CPU/buffer/disk/DROP are readable at a glance on a dark stage.

### Fixed (more)
- **Changing the audio device no longer crashes the app** — switching input/output device, sample rate, or buffer size called `MultitrackRecorder::release()` on the audio-stop, which `tracks.clear()`'d every `TrackState`. But each ChannelStrip / LedMeter / MiniSpectrum / EditPage row caches a `TrackState&` and the CoreAudio I/O callback reads `getTrack(i)` every block, so the in-flight callback dereferenced freed memory → `EXC_BAD_ACCESS` (use-after-free). `release()` now keeps the per-strip state and only tears down the device/thread-bound writer shards; `prepare()` rebuilds the rate-dependent buffers on the next start — so the channel set survives a device change unchanged (which is what "preserve count across device restarts" always intended). Also hardened the master / click / companion output writes against a device that reports **zero output channels** (`jlimit(0, -1, …)` returned `-1`, a second latent `getWritePointer(-1)` segfault).
- **Keyboard shortcuts now fire reliably** — Cmd+Z (undo), Cmd+Shift+Z / Cmd+R (redo), Cmd+X/C/V (cut/copy/paste) and Cmd+E (separate) were matched on the *text character* under Cmd, which is unreliable on macOS — Cmd+Z silently did nothing while the Edit-menu Undo worked. They're now matched on the physical **key code**, undo/redo handled early so a focused combo can't shadow them, skipped while a text editor has focus. (JUCE doesn't wire native accelerators for non-command menu items, so the menu's "⌘Z" hint is display-only — the keyboard handler is the real path.)
- **Delete-confirmation "Delete" button now actually deletes** — JUCE gives the first of two AlertWindow buttons command-id 1 (not 0), so the confirm callback was reading the wrong button and dropping the action. (Same latent inversion fixed in *Remove Last Capture*.)
- **Export tracks no longer fails with "Export failed"** — both *Export All Tracks* and *Export Individual Track* searched the session **root** for `Track_*.wav`, but recordings live in the `Audio Files/` subfolder — so they found nothing and reported failure. Export now reads from `Audio Files/` (with a legacy root fallback).
- **Menus no longer freeze greyed-out ("nothing works since day 1")** — the macOS menu bar caches each item's enabled/greyed state until the app asks for a refresh, and we never did. So Undo/Redo, the whole Edit menu, Track (cut/copy/paste/solo), and Export stayed frozen in the **empty launch state** (no session, no undo history, no selection) even after you loaded a session, made edits, or selected strips. The app now re-checks the menu-affecting state ~10×/s and refreshes the menu when it changes, so items light up the moment they're usable.
- **Empty app on launch** — see "Fixed: empty-app-on-launch" — the app now reopens the last session and sizes the mixer from the recorded audio, so the menus that need tracks/a loaded player are actually reachable.
- **Aux send routing no longer leaks between sessions** — sends were stored in *global* app properties keyed by strip index, so opening a different session inherited the previous session's send routing (and they never round-tripped through the authoritative `session_mix.json`). Sends are now saved/loaded per-session in `session_mix.json`; `setTrackSend` no longer writes global appProps and the loader no longer reads them. (Old sessions just start with no sends until re-saved.)
- **EDIT audit pass — three "looks done but wasn't" bugs:**
  - **Markers lane now shows real markers** — it used to paint 6 fake evenly-spaced ticks + the literal word "markers", ignoring the session marker list. Now maps each real marker to its true timeline position with its name.
  - **Clip waveforms follow the clip** — the lane drew one continuous full-width thumbnail, so after a clip Move or slip-trim the block moved but the waveform under it stayed (wrong audio). Each clip block now draws its own waveform, mapped to the clip's file region.
  - **Snap now affects dragging** — the "Toggle Snap" toggle only snapped split-at-playhead; dragging a clip ignored it. A Move drag now snaps the clip start to the grid/nearest marker.
- **EDIT playhead + edit cursor no longer show as two confusing bars** — Pro Tools-style: while the transport is stopped the green playhead and white insertion point are the same line (a click moves both); the separate white edit cursor only appears while playing, where it marks the edit point as the playhead rolls away.
- **Delete now reliably clears a selected range in EDIT** — switching views (and entering EDIT) pulls keyboard focus back to the app, so Delete / the tool keys are no longer swallowed when focus was left on a now-hidden MIX control. Selecting a range with the Range tool and pressing Delete clears the audio inside it across the target tracks (Shift+Delete ripple-deletes).

### Added (latest)
- **Edits now render to the deliverable (P0 -- bounce + mixdown)** — the EDIT view was audition-only: export copied the raw `Track_NN.wav` and ignored every clip edit. Now **File ▸ Export ▸ Bounce Edited Tracks (Stems)** renders each track's clip arrangement (positions, fades incl. equal-power, clip gain, mutes, active take) to flat 24-bit WAVs, and **Bounce Stereo Mix** sums the whole edited arrangement through gain/pan/mute/solo + volume/pan/mute automation + VCA + master to a 24-bit stereo WAV. Offline on a worker thread (no real-time risk). Engine `renderTrackArrangement` + `renderStereoMix`, both unit-tested.
- **Cross-track clip paste (P2-7)** — copy a clip and paste it onto a *different* track; it plays the copied audio there. `SessionPlayer` gained a file-keyed reader cache, strictly additive (clips with no `audioFile` are byte-identical to before); the paste references the source track's file, round-trips in the `.zfproj`, and the bounce honours it.
- **Take comping (P1-5)** — build one keeper from the best section of each take: select a range, then the take menu's **Comp selection from ▸ Take N** splices that take's audio for the range into the active comp. Engine `compRangeFromTake`, clip-undoable.
- **Edit groups propagate clip edits (P1-3)** — Separate/Clear/Ripple/Split and drag move/trim/fade stay phase-coherent across an EDIT group; clicking a grouped clip selects its peers.
- **Master loudness: BS.1770 LUFS + true-peak (P2-6)** — momentary/short-term/integrated (gated) LUFS + 4x-oversampled true-peak on the post-fader master, shown on the BigClock panel.
- **Equal-power crossfades + timeline minimap (P2-8)** — per-clip fade curve (linear/equal-power) and a draggable overview navigator strip when zoomed.
- **EDIT view round 2: multi-clip selection, ripple delete, audio clip clipboard, configurable nudge** — building the region editor toward a full DAW:
  - **Multi-clip selection** — Shift+click adds clips to the selection (across tracks); Delete / Nudge act on the whole set at once. Each selected clip shows the teal highlight.
  - **Ripple delete (Shift+Delete)** — deletes the selected clip or range **and closes the gap** (later audio slides earlier), vs plain Delete which leaves a gap. New engine `rippleDeleteRange`.
  - **Audio clip clipboard (Cmd+X / Cmd+C / Cmd+V)** — cut/copy the selected clip and paste a copy **at the playhead** on its track; new engine `pasteClip`. (Same-track for now — clips index into their track's file; cross-track paste needs per-clip readers, a later refactor.) When no clip is selected, Cmd+X/C/V keep their old strip-settings behaviour.
  - **Configurable nudge** — **N** cycles the nudge step (10 / 25 / 50 / 100 / 250 / 500 / 1000 ms, persisted); **Alt+Left/Right** or **numpad +/-** nudge the selected clip(s) by it. With nothing selected, numpad +/- nudges the playhead.
  - All clip-aware-undoable. Regression test (`rippleDeleteRange` closes the gap, `pasteClip` inserts a clip), 134 test groups.
- **Clip selection + Delete / Duplicate / Nudge in the EDIT view** — click a clip (with the Smart or Move tool) to select it; it highlights with a teal wash + border so you see exactly what an edit will hit. Then **Delete** removes it, **D** duplicates it after itself, and **Alt+Left/Right** nudge it 100 ms earlier/later. All clip-aware-undoable. Clicking empty lane space clears the selection; structural edits (split / separate / clear) clear it too so the highlight never goes stale.
- **EDIT tools are now a real DAW edit workflow (Separate / Clear), not just a tool picker** — the six edit tools (Smart / Range / Trim / Move / Fade / Scrub) looked like Pro Tools but the Range selection led nowhere. Now:
  - Each tool shows a **readable caption under its icon** and a plain-language tooltip explaining exactly what it does on a click/drag (no more guessing from a cryptic glyph).
  - **Split (`S`) acts on every track by default** instead of doing nothing unless you'd first selected strips.
  - **Separate (`B`)** isolates the selected range as its own clip across every track (or just the selected strips) — the core Pro Tools "B" gesture, built on a new `splitTrackAtSample`.
  - **Clear (`Delete`)** removes the audio inside the selected range across tracks, leaving a gap — non-destructive (the WAV files are untouched) and Cmd+Z restores it. Built on a new `clearTrackRange`.
  - All of these are clip-aware-undoable and round-trip through the `.zfproj` playlists. New regression test (`splitTrackAtSample + clearTrackRange`, 133 test groups).
- **Live capture waveform while recording** — the EDIT lanes used to stay blank during a take (the file thumbnails are only re-scanned from disk after STOP, to protect capture integrity), so there was no on-screen confirmation a track was actually recording until you stopped. Each armed lane now draws a **red capture envelope that grows left→right in real time**, built from the live input meter (`TrackState::peak`) — no disk reads, so capture integrity is untouched. The EDIT time ruler turns its playhead red and shows the elapsed-record time, growing to fit the take. On STOP the real full-resolution file waveform replaces the live envelope as before. Confirmation at a glance that signal is hitting each channel during the take.

### Fixed (latest)
- **Recording a second take no longer wipes earlier takes' tracks (data loss)** — recording one channel, then arming a *different* channel and recording again into the same session, silently deleted the first channel's audio. `startRecording` opened a fresh writer for **every** non-bus track regardless of arm state, and opening a writer truncates the target file — so the still-unarmed earlier track's `Track_NN.wav` was wiped to an empty file. Writers are now opened **only for armed tracks**; unarmed tracks keep their existing files untouched, so takes accumulate in the session instead of overwriting each other. Regression test added (132 test groups).
- **Removed the amber transient-onset ticks on the EDIT lane** — the small orange tick marks (Tab-to-Transient hints) on the active row read as visual clutter. Tab / Shift+Tab still jump between transients; the markers just aren't painted anymore.

### Changed (latest)
- **EDIT track rows now have a gap between them** — the lanes used to butt flush against each other, so adjacent tracks ran together visually. Each row is now separated by a small dark (bgDeep) gap, matching the existing "rows = light, empty area = dark" language, so every track reads as its own block.
- **EDIT time ruler rebuilt to read like a pro DAW timeline** — the old ruler was a flat row of faint ticks with a single label every 30 s. It now draws a graduated major/mid/minor tick hierarchy on a 1-2-5 progression (0.1 s → 2 h) that adapts to zoom, with labels that never collide and switch to tenths when zoomed in and to `H:MM:SS` past an hour. The transport **playhead now draws a bright line plus a time-readout bubble** on the ruler, the edit cursor draws its own line, and the loop region shades as a band — all sharing the wave-pane's colours and `sample→x` mapping so the ruler lines up exactly with the lanes below. The ruler steps its repaint rate up while the transport is rolling so the playhead glides instead of stepping. Still Min:Secs only — no Bars|Beats (see `design.md`). — the per-track punch-arm vector grew lazily by *replacing* itself with a fresh (all-false) vector whenever a not-yet-seen index was armed, silently wiping every punch-arm already set on a lower track. Punch-arming track 1 after track 0 dropped track 0 out of the punch set, so it wouldn't drop into record at the punch-in. The grow now carries existing flags across. Surfaced by a new headless punch-record test.
- **Switching cues now visibly updates the EDIT automation lanes** — recalling a cue loaded the engine's automation correctly, but `jumpToCue` only called the EDIT view's `refresh()` (which re-attaches waveforms, *not* a lane repaint), so the on-screen curves never redrew. Switching between cues that differ only in automation therefore looked like "the cue does nothing / didn't save." Recall now forces the lanes to repaint, and the status bar reports what was applied (e.g. "Cue 2 'verse' recalled -- 14 strips, 6 automation pts (plays during transport)"). The playback path that automation rides is now covered by a headless test (a -60 dB volume point silences the routed output, clearing it restores level).

### Added (latest)
- **Audio-thread test harness — round 7 (stream bus, loop wrap, punch record)** -- three new `AudioCallbackTests` groups covering the last round-4 gaps. Stream bus: a `streamSend`-flagged strip's playback sums into the configured stream outputs (centre-panned to both legs) and drops out when the flag clears. Loop region: with a `[10000, 20000)` loop set, playback run well past one loop length stays inside the window, wraps backward, and keeps sounding instead of running off the end. Punch record: applying the punch-arm map record-arms exactly the punch-armed tracks so only those reach disk. The punch test caught the punch-arm-wipe bug fixed above.
- **Audio-thread test harness — round 6 (playback feed: VCA gain, automation, aux sends)** -- five new `AudioCallbackTests` groups close the round-4 gaps that needed a real `playerScratch` feed. New test helpers `recordTestSession()` (records constant-DC `Track_NN.wav` files via the real capture path) and `fillPlaybackBuffer()` (rewinds + spins the callback until the `BufferingAudioReader` has filled, so playback is deterministic) let the suite drive actual playback. Covers: a loaded session reaches the monitor sum; VCA gain attenuates playback end-to-end on the monitor sum **and** on a routed hardware output (the `effectiveGainDb` path); volume automation attenuates the rendered output by playhead position (full at the head, a −40 dB point silences the tail); and an aux send routes playback through a bus track to the bus's hardware output, going silent when the send is removed.
- **Explicit "Recall" button in the setlist bar** — re-applies the selected cue's full state (mix, automation, tempo) on demand, so the recall action is obvious during a show rather than relying only on the dropdown / ◀ ▶ arrows (which still recall). Distinct teal styling next to the green "+ Cue" and grey "Update"; shows a status hint when no cue is selected.
- **Clip-aware undo (Cmd+Z covers every clip edit)** — every non-destructive clip edit now joins the undo stack. Split-at-playhead and Crop-to-loop-range snapshot the playlist state and push a single Cmd+Z step; in the EDIT view, dragging a clip edge (trim), moving a clip, dragging a fade handle, or sliding a crossfade midpoint each commit one undo step on mouse-up; and the clip right-click menu actions — mute / unmute, lock / unlock, duplicate, delete, clip-gain presets + custom value, and fade-in/out presets — now each push an undo step too (previously they mutated the clip directly and Cmd+Z did nothing). A before/after JSON comparison guard means actions that don't actually change anything never litter the undo history. Implemented via a `ClipSnapshotAction` over `engine.playlistsToJson()` / `loadPlaylistsFromJson()`, wired through `EditPage::beginClipEdit`/`commitClipEdit`.
- **Option+R bulk record-arm over the selection** — select any set of channels (click, Shift/Cmd-click, or Cmd+A for all), then press **Option+R** to record-arm the whole selection in one shot. If every selected strip is already armed, the same shortcut disarms them all. Mirrors across stereo pairs, is undoable, and the MIXER / EDIT / PATCH views all reflect it immediately (they read the same `TrackState.armed`). Command+R stays Redo.
- **Channel selection now works in the EDIT view too** — clicking a track row's header (the empty space between the colour swatch and the waveform pane) selects that channel; Shift/Cmd-click extends the selection. EDIT and MIXER share **one** selection set, so a pick in either view highlights both and feeds the same Option+R bulk arm. Selected EDIT rows get a brand-orange left stripe + faint wash.
- **SMART drive-health status via `diskutil`** -- new `MultitrackRecorder::querySmartStatus(File mountPoint)` shells out to `/usr/sbin/diskutil info <path>` and parses the `SMART Status` line (`Verified` / `Failing` / `Not Supported`). macOS-only (the function returns `Unknown` on other platforms; full IOKit/Obj-C++ glue would be hours and produce roughly the same answer). UI timer polls primary + backup volumes every ~30 s; if either returns `Failing`, the status bar reads `⚠ SMART FAILING -- replace this drive`. Slow (50-200 ms blocking subprocess) but runs once per 720 ticks so it's invisible.
- **Auto-arm on input detect** -- new `engine.setAutoArmOnInputDetect(bool)` (persisted in `appProps`) + `serviceAutoArm(periodTicks, ampThreshold)` polled by the UI timer at 24 Hz. Walk the stage hitting each mic; tracks whose peak stays above -40 dBFS for ~0.5 s arm themselves. Useful for first-time channel-discovery on an unfamiliar console. Session menu toggle. No-op while recording (mid-take arming is the audio thread's domain). Per-strip streak resets on silence so transient noise doesn't latch a permanent arm.
- **Mirror Drives dialog** -- File ▸ Mirror Drives... opens a modal where the engineer adds / removes mirror destinations and picks each one's format independently. Persisted via `engine.setMirrors` → `appProps[mirror_count, mirror_root_<n>, mirror_format_<n>]`. The engine restores them on launch (skipping any whose root has gone missing). The N-way mirror engine API shipped earlier today is now actually usable from the UI.
- **Mocked-failure tests** -- exercise the primary-failure crash resistance (deleting the Audio Files subtree mid-take), the disk-struggling threshold logic (force-feed a 1 GiB/s expected rate, three consecutive samples trip the flag), and the failed-mirror isolation (a mirror pointing at a regular file instead of a directory is silently absent; primary + good mirrors keep going).
- **Primary-writer failure detection (hot-swap surfacing)** -- the drain loop now checks `writeFromFloatArrays` return value on the primary writer, closes the handle and flips `primaryFailed` if the write fails (disk full, path disappeared, permissions). Audio continues to land on backup + mirrors without interruption; UI status bar reads `⚠ PRIMARY WRITE FAILED -- recording on backup/mirror` so the engineer can swap drives or accept the reduced redundancy. `session.report.json` now carries `primaryFailed: bool` at the top level.
- **Disk-keep-up health monitor (SMART proxy)** -- `MultitrackRecorder::updateDiskHealth(expectedBytesPerSec)` compares actual `getDiskBytesPerSec()` to expected via a 0.7/0.3 EMA. Three consecutive samples under 85 % keep-up flips `isDiskStruggling()`; the UI timer polls + updates every ~0.5 s and surfaces `⚠ DISK STRUGGLING -- missed samples imminent` in the status bar **before** missed samples actually start landing. Resets automatically when disk catches up. Real cross-platform SMART/IOKit is out of scope; this proxy catches the same failures (sustained writer-thread fall-behind) engineers actually care about.
- **N-way mirror destinations (3+ simultaneous copies)** -- on top of primary + backup, the engineer can register any number of additional mirror destinations via `engine.getRecorder().setMirrors({ { root, format }, ... })`. Each mirror writes a full parallel copy of every armed track in its own configurable format, with independent auto-split state, byte counter, and failure flag. Useful for broadcast / archival workflows that want primary (fast SSD) + backup (different drive) + off-board mirror (NAS / second machine) all running concurrently. Each mirror's file list + sample count + SHA-256 lands in `session.report.json` under a per-track `mirrors: [...]` array. Failed mirror (disk full, path disappeared) marks `failed: true` and skips subsequent writes; primary + backup + other mirrors keep going. UI for picking mirror roots is a follow-up; engine API is in.
- **SHA-256 per part file in `session.report.json`** -- on `stopRecording` every `Track_NN_partXX.<ext>` is streamed through a SHA-256 digest (offline, after the writer threads finish — no audio-thread cost), and the hex digests land in the report as parallel `sha256` / `backupSha256` arrays. Mix engineers reading the report months later can verify any imported file is bit-identical to what landed at the gig. New `juce_cryptography` module added to CMake to make `juce::SHA256` available.
- **Free-space pre-flight + live "minutes remaining" estimate** -- `MultitrackRecorder::estimateBytesPerSecondForArmedTracks()` projects worst-case throughput from the current arm + format config (assumes FLAC = uncompressed for pessimism); `estimateMinutesRemaining(primary, backup)` divides each volume's free bytes by that rate and returns whichever drive runs out first. Engine caches the value in `diskMinutesRemaining`; UI's record-button status reports "Recording 24/24 tracks → SessionName -- ~127 min remaining" (or "⚠ DISK ~12 min remaining" when under 30 min). Timer refreshes the estimate every ~2 s during the take.
- **`session.report.json` enumerates part files per track** -- each track entry now carries a `files` array listing every `Track_NN.wav` + `Track_NN_partXX.wav` the recorder produced (in order), plus a `totalSamplesPrimary` that sums across all parts. When a backup is active, mirrors as `backupFiles` + `totalSamplesBackup`. Mix engineers reading the report after the show see at a glance which files belong to which track and can confirm a long take rolled correctly. Test that opens the report after a forced auto-split and verifies both `Track_01.wav` + `Track_01_part02.wav` are listed in order. Test count 79 → 80.
- **Auto-split on WAV / AIFF / FLAC chunk-size ceilings** -- a recording that crosses ~3.9 GiB (WAV / FLAC) or ~1.9 GiB (AIFF) per file now rolls cleanly to `Track_NN_part02.<ext>`, `Track_NN_part03.<ext>` ... instead of silently producing a malformed-header tail. New `WriterChannel` tracks bytes written + part number + base path + format spec; the drain loop projects the next write's size and rotates the writer before the limit is crossed (so the closing header rewrite stays valid). Backup writers roll independently with the same naming under the backup root. Practical impact: a 24-hour installation or all-day festival capture at any format no longer hits a file-format wall.
- **Recorder write-path test extended with the auto-split case** -- new `MultitrackRecorder::setAutoSplitThresholdBytesForTests(int64)` lets unit tests force the roll path at a 256 KB threshold instead of waiting for 3.9 GiB of actual writes. Test drives ~3 s of audio, asserts `Track_01.wav` + `Track_01_part02.wav` both exist and are valid WAVs with audible content. Plus a smaller smoke test that the production thresholds (> 3 GiB for WAV, > 1 GiB for AIFF, AIFF < WAV) restore after the override clears. Total tests 77 → 79.
- **Marker drop during record + master clip latch + output mute tests** -- 6 more: marker drop with no session returns -1; marker drop during recording captures the live `samplesSinceStart` position; sequential marker drops auto-increment and stay in time order; master clip latch sets when output peak ≥ 0.999 (DC input of 4.0 trips it via the monitor sum); clip latch stays sticky across silent blocks until explicitly cleared; per-strip `outputMuted` round-trips independently of stereo partner. Total tests 71 → 77.
- **Pre-roll + BWF metadata tests** -- 3 more end-to-end tests: pre-roll dumps pre-record history (the constant 0.30 segment fills the first 0.4 s of the WAV, then the live 0.70 segment lands at the tail); `setPreRollSeconds (0)` produces a live-only file; recorded WAVs carry BWF `bext` chunk metadata (originator = "Zynforge Recording", origination date / time / description all populated). Total tests 68 → 71.
- **Recorder write-path tests, end-to-end** -- 6 new tests in `AudioCallbackTests.cpp` drive the IO callback while recording is rolling into a temp dir, then read the resulting `Track_NN.wav` back from disk and assert length + content. Covers: armed strip produces `Track_01.wav` of the expected length with non-silent content, two armed strips produce two separate files, unarmed strip produces silent / absent file, `session.report.json` is written on stop, `isRecording()` flips correctly through start/stop, `stopRecording()` without `startRecording()` is a no-op. Total tests 62 → 68.
- **Audio-thread test harness expanded to 17 tests** -- 9 more groups covering solo isolation (with and without per-track mute), VCA mute + VCA solo (`channelAudible` gating), VCA group state round-trip, click-engine output routing (regression test for the monitor-bus routing fix), and stereo-pair summing (hard-left pan + hard-right pan = L+R spread). Test fixture now also wipes every per-strip and per-VCA atomic at construction so leftover `appProps` (vcaGroup, vcaSoloed, etc.) doesn't bleed between tests -- the source of two flakes hit during this batch. Surfaced a real engine design note: VCA *gain* applies only on the per-strip output-routing path, not on the monitor sum. Total tests now 53 → 62.
- **Real-time audio-thread test harness** -- `Source/Tests/AudioCallbackTests.cpp` exercises `AudioEngine::audioDeviceIOCallbackWithContext` directly with synthetic input buffers, no CoreAudio device required. 8 new tests cover the monitor-bus path: silent-input-silent-output, armed+monitored input passes through, master mute kills the sum, per-track mute removes contribution, `setMasterOutputs` routes to the chosen output pair (regression test for the bug we just shipped a fix for), master gain attenuation, stopped-player-no-armed-input silence, and audio-load percentage update. Test count 45 → 53. New `AudioEngine::prepareForTests(sr, blockSize)` mirrors `audioDeviceAboutToStart` without needing a real `juce::AudioIODevice`. Test fixture also forces a clean baseline on every relevant atomic so tests don't inherit the user's real `appProps` file (per-strip gain / pan / routing, master gain / mute / stereo) -- a real flake source we hit while writing this.

### Fixed (latest)
- **Metronome now counts in the session's time signature (downbeat was hard-wired to 4)** — the click engine accented beat 1 every 4 beats regardless of meter, so the count was wrong in 3/4, 6/8, 5/4, etc. The accent (CLICK 1) now lands every N beats where N is the time-signature numerator, kept in sync whenever the meter changes (and restored per session / on launch). Fixed in all three places that counted beats: the real-time metronome, the offline click-track render, and the EDIT click-lane beat grid.
- **VCA fader now attenuates the monitor / master output (it only affected routed per-strip outputs before)** — the audio callback has two summing paths: the per-strip routed outputs (which went through `effectiveGainDb`, including VCA gain) and the stereo monitor / master sum (which used each strip's own `gainDb` directly and ignored the VCA group gain entirely). So pulling a VCA master down silenced the routed outputs but left the monitored audio at full level — exactly "the music keeps coming from the tracks." The monitor sum now folds in the VCA group gain per channel, matching the routed path. Regression test added (it fails on the old code).

### Added (latest)
- **Session tempo now saves + restores per session** — the session BPM, time signature, and the multi-point tempo map are written into the session's `session_mix.json` on Save and reapplied on Open, instead of living in global app settings that leaked between sessions. (Markers already persisted per session via `markers.json`; this completes per-session tempo + markers.) Older sessions without the keys keep the current tempo rather than snapping to 0 BPM / 4-4. Round-trip test extended to cover tempo, time signature, and tempo map.
- **Cues now capture + recall automation, so each setlist song carries its own moves** — a cue already snapshotted per-strip gain / pan / mute / solo / monitor / arm / routing and the tempo (incl. tempo curve); it now also snapshots the volume / pan / mute **automation lanes**. `+ Cue` and `Update` capture the current automation; switching to a cue (dropdown, ◀ ▶, or shortcut) reinstalls that cue's automation — and redraws the EDIT lanes — alongside the mix and tempo, so changing the song in the setlist applies everywhere. Per-cue automation round-trips through the `.zfproj`. Older cues without a saved snapshot leave the current lanes untouched; a cue captured with no automation clears them on recall.
- **Save / Save As now persist the COMPLETE session** — one Save writes everything you did into the session folder and restores it on Open: the full per-strip mixer state (name, colour, gain, pan, mute, solo, monitor, record-arm, input/output routing, stereo pairing, VCA + edit-group assignments) to `session_mix.json`, plus cues, comp playlists/Takes, and automation lanes to the `.zfproj`. Previously the mixer state lived only in global app settings (so it leaked between sessions), and cues/playlists/automation were only auto-saved when a cue was edited — so drawing automation and hitting Save without touching a cue could lose it. `saveSessionStateTo` now bundles all of it, Save As pins the new folder first so everything lands there, and Open restores the full mixer state per session (authoritative — no cross-session leak). Headless round-trip test added.
- **VCA + edit-group assignments now save and restore per session** — they previously lived only in global app settings keyed by strip position, so they leaked between different sessions and didn't travel with a show. They're now written to `session_groups.json` in the session folder on Save and restored on Open: the recorder is sized to the saved count, every strip is first cleared to ungrouped (so a strip the file omits can't keep a stale assignment from a previously-opened session), then the saved groups are applied — making each session authoritative for its own VCA / edit-group layout. Older sessions without the file are left untouched. Headless round-trip test added.

### Fixed (latest)
- **Channel name no longer runs underneath the VCA / edit-group badge** — the name label spanned the full strip-header width while the badge painted over its right side, so a long name overlapped the "VCA n" pill. The name now reserves room on the right whenever a VCA / edit-group / bus badge is shown (and reclaims it when none is), re-laying-out the instant an assignment changes.

### Changed (latest)
- **Prompts: Enter confirms, and the text field is focused + selected on open** — every text/number prompt now (a) opens with its field already focused and its text selected, so you can type/rename immediately without clicking, and (b) treats **Enter** in the field as hitting the primary button (OK / Apply / Save / Create / Rename). Previously a single-line field swallowed Enter so the prompt's return-key button never fired. Applied to all AlertWindow prompts (rename track / marker / cue / take, clip gain, channel-range colour, save-template, save-as, etc.) via the shared `primeNameEditor` helper, plus the New Tracks (+CH) and New Session dialogs.
- **New app icon (the Dock / Finder shortcut)** — a cleaner macOS-style squircle: dark vertical-gradient background with a top sheen, a bold forge-orange "Z" with its own gradient + soft drop shadow, and a subtle red recording waveform running behind it. Regenerated `Icon.icns` from the 1024px `Source/Theme/AppIcon.png`.
- **Monitor bus is now one stereo-pair picker instead of separate L / R combos** — the DEVICE dialog's MONITOR BUS section showed two dropdowns ("Monitor L" → Out 1, "Monitor R" → Out 2); since the monitor is always stereo, it's now a single full-width picker that lists output pairs ("Out 1-2", "Out 3-4", …). Picking a pair routes left to that channel and right to the next. Existing routings snap to their pair on open.
- **Session folder cleanup + `.zfproj` now has a Finder icon** — the recorder no longer creates an empty `Video Files/` folder (it was an unused placeholder); the `Bounced Files/` folder is renamed to `Export Files/` (where the stereo-mix bounce + track exports land); and `.zfproj` session documents are registered as the app's document type, so Finder shows the ZynForge icon instead of a blank page (and double-clicking one opens the app). Existing sessions keep their old `Bounced Files/` folder; new sessions and recordings use `Export Files/`. A recording-integrity test now asserts `Export Files/` is created and `Video Files/` / `Bounced Files/` are not.
- **Waveform cache is now written to disk as soon as the scan finishes, not only on app quit** — combined with the background scan starting on import, this means a session's `WaveCache.wfm` is persisted within seconds of importing (even if you never open EDIT and even if the app later quits uncleanly). Reopening the session — or relaunching — then paints waveforms instantly from the cache instead of re-scanning every WAV. The EDIT timer flushes the cache once per session the moment every track's thumbnail reports fully loaded.
- **Waveforms now build as soon as audio is imported / recorded, not when you first open EDIT** — the EDIT view's timer used to bail out entirely while the page was hidden (MIXER view), so thumbnails only attached + scanned the moment you switched to EDIT, causing a visible "building waveforms" delay on a large session. Session-change detection and the thumbnail attach now run regardless of EDIT visibility, so the `AudioThumbnail` background scan (and the on-quit `WaveCache.wfm` save) start immediately on import/record; the per-tick visual work (playhead, repaint) is still skipped while hidden. Switching to EDIT now shows ready waveforms.
- **Right-click opens the channel-strip menu from anywhere on the strip** — previously the menu only appeared when you right-clicked the bare strip background; a right-click that landed on the name, a combo, a knob, the meter, or a button was swallowed by the child-origin guard and did nothing. Since the controls cover almost the whole strip, the menu felt broken. Right-click is now handled before that guard, so it works over any part of the strip (the controls don't use the right button themselves). Left-click selection still ignores clicks that start on a control so dragging a fader doesn't also select the strip. This also makes VCA / edit-group assignment reliable (it's done from that menu).
- **VCA assignment is far more visible on the strip** — the small dim "V2" chip became a bright-teal bold "VCA n" pill with a teal accent line along the strip's top edge, so a channel that belongs to a VCA reads at a glance. The edit-group ("EG n") badge stacks below it.

### Fixed (latest)
- **Newly-added strips no longer inherit a previous session's edit-group / VCA links (the surprise "EG" badge)** — edit-group and VCA assignments are stored in global appProps keyed by array position, not in the `.zfproj`. Because the app starts empty on open, re-adding strips ran them through `applyPersistedStripState`, which reapplied last session's `strip_editgroup_N` / `strip_vca_N` by index — so brand-new tracks came up already linked into an edit group (showing an unexpected "EG" badge) and moving together. `setStripCount` now wipes the per-index overrides (name, colour, gain, pan, routing, stereo, edit group, VCA, sends, bus) for any *newly grown* slots before restoring, so added strips start clean; importing or opening a real session still sets names/routing explicitly afterwards. Regression test added.

### Changed (latest)
- **Automation now holds the fader level before the first point (the move starts where you place it)** — previously a lane held the first point's value backward across the whole intro, so a single point at -12 dB made the entire track -12 dB. Now the value stays at the channel's set fader level until the first point, then follows the curve, and holds the last point's value after the end. So automation "starts changing" at the point you create rather than before it. (After the last point it sticks, as before.)

### Added (latest)
- **MIXER fader + pan now follow automation in real time (EDIT and MIXER stay linked)** — while playback rolls, each MIXER strip's fader and pan knob track the automation curve at the playhead instead of sitting on the static fader value, and snap back to the manual value when stopped. Implemented as read-only display hooks (`displayGainDb` / `displayPanL` / `displayPanR`) the strip's slow poll consults, wired by MainComponent to `engine.automationValueAt`. Volume automation lives on the left track of a stereo pair, so the stereo fader reads the L lane; each pan knob reads its own channel. Combined with the EDIT lane readout following automation, the two views now move together as a curve plays.

### Fixed (latest)
- **Volume automation now actually affects the audio outputs (it only touched the stereo monitor mix before)** — the real reason "nothing changed": playback has two summing paths — the per-track **routed hardware outputs** (Out 1-2 etc., plus aux sends and the stream bus), and a separate **stereo monitor mix**. Automation was only read into the monitor mix; the routed-output path used `effectiveGainDb` (static fader + VCA only), so any session monitored through its assigned outputs played at the fixed fader level and a drawn volume curve did nothing audible. `effectiveGainDb` now folds in the volume-automation value at the playhead during playback, so the per-channel outputs, aux sends, and stream bus all follow the curve (stereo pairs read the left track's lane). Combined with the readout fix below, a volume move is now both visible and audible on the actual outputs.
- **Volume/pan/mute automation now reads back on the EDIT lane readout, and applies to both halves of a stereo pair** — drawing a volume curve worked at the engine level (the audio callback already read the lanes during playback), but it *looked* dead: the lane's value readout (e.g. "vol 0.0 dB", pinned top-right) and the value indicator line were hard-wired to the **static fader value**, so they never moved as the curve played — making automation feel like decoration. They now follow the automation value at the playhead during playback (and show the live fader value when stopped). Separately, a stereo pair stores its automation only on the LEFT track, but the audio callback applied gain per physical channel — so the RIGHT half ignored the curve and a volume move barely dented the (still full-level) stereo sum. The right partner now reads the left track's volume + mute lanes (pan stays per-channel so the stereo image isn't collapsed), so a move you draw is fully audible.
- **EDIT waveforms were frozen at the first ~0.1 s of each take (root cause of the "blocky" waveform)** — the real bug behind the chunky, low-detail waveforms: while recording, the EDIT view pushed a fresh `FileInputSource` into every track's `AudioThumbnail` on each 24 Hz timer tick to "grow" the waveform. But `AudioThumbnail::setSource` first consults the `AudioThumbnailCache` by file hash and, finding an entry that reports itself fully loaded, returns it *without re-reading the file*. The very first tick read each WAV when only a fraction of a second (~5120 samples) had been written, cached that tiny partial as "complete", and every later tick — and the final post-stop render — reused it. So a 3-minute take drew as ~40 stretched min/max blocks, and the partial was even persisted into `WaveCache.wfm`, poisoning reopen. Fixes: (1) the reload path now drops the stale cached thumb (`removeThumb`) before re-reading, so the finished file is scanned at full length; (2) waveforms are no longer re-scanned from disk *during* recording at all — 48 channels re-reading at 24 Hz contended with the recorder's own capture writes (a dropout risk on a live recorder) — instead a single clean full re-scan runs the moment recording stops, when the files are final; (3) the `WaveCache.wfm` version revision was bumped so existing poisoned caches are discarded and re-scanned from the now-complete WAVs.
- **EDIT waveforms are sharper, regenerate when stale, and no longer blow idle channels into bars of noise** — three causes: (1) the `AudioThumbnail` resolution was `1024` samples-per-point (~21 ms @ 48 kHz), so zooming in just stretched coarse min/max blocks into flat-topped rectangles — dropped to **128** for 8× finer detail; (2) the on-disk `WaveCache.wfm` bakes thumbnails at the resolution they were built, and `loadCacheFromSession` restored that coarse data by file hash, so the finer resolution never took effect on a previously-recorded session — the cache file now carries a versioned header (magic + resolution) and a mismatch (including pre-header caches) deletes the stale file and forces a fresh re-scan at the current resolution; (3) the amplitude auto-fit (`0.85/peak`) was capped at **64×**, which on a big session amplified every quiet/unused input's noise floor to full lane height and made the V+/V- buttons feel inconsistent (a quiet channel was already pinned at max, so it didn't respond). The auto-gain now caps at **4×**, treats anything below ~-48 dBFS as silent (clean flat line, no boost), and vertical zoom always multiplies on top so V+/V- have a visible, predictable effect.
- **Every dialog now uses the grey ZynForge chrome (10 were still JUCE-default navy)** — only 6 of the 17 `AlertWindow` prompts set the per-window LookAndFeel; the rest (New marker, Clip gain, Rename take, Rename marker, Cue name, Mirror host, Cloud upload command, Quick-start tour, User guide, Save template, Pre-flight checklist) rendered in JUCE's default navy, violating the standing "all prompts grey + light grey" rule. All 17 now set the grey chrome at construction (via the owning component's LookAndFeel), so prompts are visually consistent app-wide.
- **Clip lock is now enforced in the engine for delete + duplicate, not just hidden in the menu** — a locked clip already refused trim / move / fade at the engine level, but `deleteClip` / `duplicateClip` only checked the lock by *disabling* those right-click menu items. Any other call path (e.g. a future keyboard shortcut) could have deleted or duplicated a locked clip. Both engine ops now refuse a locked clip outright, matching trim/move/fade. No internal caller is affected (crop/split rebuild clips directly rather than going through these). Test extended to assert delete + duplicate are refused while locked and succeed after unlock.
- **Deleting the last clip on a track now silences it (was reverting to whole-file playback)** — the player treated an empty clip list as the lazy "play the whole `Track_NN.wav`" default, which is correct for a track that's never been edited but wrong once you've deleted everything off it: the track would suddenly play its full original file again instead of going quiet. `SessionPlayer` now tracks, per track, whether the engine has *explicitly* set a clip list; an explicit-but-empty list renders silence, while a track the engine never set clips for still falls back to whole-file (so untouched tracks keep playing). Verified by a file-backed player-render test that deletes the last clip and asserts the output is silent.
- **Split did nothing after opening an audio folder (wrong subsystem guard)** — `splitTrackAtPlayhead` bailed out when `track >= recorder.getNumTracks()`, but opening an existing session/audio folder loads the *player* (which holds the tracks + files) without sizing the *recorder* (the capture side), so its count stayed 0 and every split was silently refused even though the audio was right there. The guard now bounds against whichever subsystem knows about tracks (recorder OR player); the existing on-disk `Track_NN.wav` existence check remains the real gate. Verified by a new file-backed end-to-end test (`Clip split + crop`) that records a real take, loads it, and asserts split produces two timeline-adjacent, file-contiguous clips that round-trip through undo. (Recording-then-editing in the same session already worked, since arming sets the recorder count.)
- **Clip edits were silently lost on save/reload and ignored by undo (active-take desync)** — every live clip edit (split / trim / move / fade / gain / mute / lock / delete / duplicate) mutated the live `trackClips` list the player renders, but never mirrored the result into the active Take. Since `.zfproj` persistence and the new clip-aware undo both serialise the *Take* (`playlistsToJson`), the edits never reached disk and undo's before/after snapshots came out identical — so reopening a session dropped all comping work and Cmd+Z was a silent no-op for everything except Crop (the only path that happened to mirror). Root cause: the documented "active take == trackClips" invariant was only upheld by `cropToRange`. Fix: a single `AudioEngine::syncActiveTake(track)` helper now mirrors the live clips into the active take (creating Take 1 if none) and is called at the end of every mutator. New headless regression tests (`Clip edit persistence/undo`) assert that an edit actually changes `playlistsToJson` and round-trips through undo/redo.
- **Recordings no longer corrupt under multi-channel load (writer-thread race)** — the recorder drained its per-channel FIFOs to disk across a *pool* of writer threads. Under real parallelism this corrupted captures: whole channels came back as white-noise garbage, non-deterministically, worse with more channels (this is the "weird form" / glitchy takes). Disk writing is now serialised on a single thread — more than enough for the I/O load (~6.6 MB/s for 48ch/24-bit/48k) — which a new headless integrity test (`RecordingIntegrityTests`, run via `--run-tests`) proves clean across 8/16/48-channel captures (and which reproduced the bug at 2+ threads). See `decisions.md` "Single writer thread for capture".
- **Recordings were truncated / glitched (stop-time data race)** — `stopRecording()` did its final FIFO flush and closed the writers on the message thread *while the shard writer threads were still draining*. That meant two consumers on each single-consumer FIFO and `writers.clear()` freeing an `AudioFormatWriter` mid-`writeFromFloatArrays`, which corrupted samples and truncated files at random per-channel lengths — yet each WAV header kept the full intended sample count (header said 24 s, the data was 8 s), so players read past the real audio into garbage and the takes sounded glitchy / unclear. Fix: detach the shard clients from their writer threads (which blocks until any in-flight drain finishes) **before** the final single-threaded flush + close, then re-attach for the next take. All armed tracks now finalize at the same correct length.
- **Patch page is now scrollable (both axes)** — the INPUT / OUTPUT PATCH grid painted rows/columns at a fixed offset with no way to reach hardware channels past the window bottom or strips past the right edge, so on a high-count interface (e.g. a 64/128-channel Dante card, or many strips) you couldn't see or patch them. Added vertical **and** horizontal scrollbars + mouse-wheel / trackpad scrolling, with frozen panes: the strip-header band stays put while scrolling vertically, and the HW-channel label column stays put while scrolling horizontally, so identity is always visible. Click + drag-patch hit-testing accounts for both scroll offsets; each scrollbar hides when its axis already fits.
- **Crash on quit (static font teardown)** — quitting the app could `terminate()` during `__cxa_finalize`: the BrandTokens font cache (a function-local `static std::unordered_map<size_t, juce::Font>` plus ~14 `static const juce::Font` role accessors) and the LookAndFeel's `static juce::Typeface::Ptr` faces were destroyed *after* JUCE tore down CoreText, so their CoreText typeface destructors fired into a dead framework. Fix: the font cache is now cleared from `JUCEApplication::shutdown()` (while CoreText is alive), the role accessors route through that clearable cache instead of holding their own statics, and the LookAndFeel's bundled typefaces are now members (released when the LookAndFeel dies during shutdown). No behaviour or perf change in normal use — the cache still resolves each (size, weight) once.

### Changed (latest)
- **Crop to Loop Range now actually trims the audio** — it used to just drop "Crop In/Out" markers. It now permanently crops every track in the active session to the loop region, after a grey confirmation. Originals are first backed up to `Session File Backups/Pre-Crop <timestamp>/` so it's recoverable; multi-part takes are refused; the session reloads so the EDIT view + player reflect the trim.
- **Batch Colour Channels dialog** now uses the grey ZynForge chrome instead of JUCE's default navy.
- **EDIT view: true-level waveforms + DAW-style edge zoom** — waveforms render at true level (real dynamics, like a DAW) instead of being auto-normalised. Zoom is now on the **edges of the view, DAW-style**: a vertical (amplitude) `+`/`−` pair stacked at the bottom-right, and a horizontal (timeline) `−`/`+` pair beneath it. Mouse/trackpad still works too: **Cmd/Ctrl + scroll = horizontal**, **Cmd/Ctrl + Shift + scroll = vertical**; plain scroll pans. 1× horizontal = whole take (REAPER-style envelope). Display-only — recorded samples untouched.
- **Transport buttons show running state + stop confirmation** — while playback is rolling the PLAY button now lights up solid green (body + ring + dark glyph), so you can tell at a glance that transport is running even when it was started from the space bar. Pressing stop (space bar, button, or stop-all) flashes the STOP button amber for ~0.4 s as visual confirmation the action registered. LOOP lights the same way when a loop region is active.
- **Audio Device dialog: active-channel lists no longer clip** — a Dante (or any high-count) interface exposed 64+ channels, and the comma-joined list ("1, 2, 3, … 25, 2…") overran the single-line field and truncated mid-number. The active inputs / outputs now collapse into compact ranges with a total count ("1-64  (64 ch)", or "1-8, 17-24  (16 ch)" for gaps) shown in a recessed boxed field (tabular mono, bgDeep body + edge outline) matching the device combos above it.
- **Record button now signals arm vs. rolling state** — when one or more tracks are armed but the transport is idle, the RECORD button blinks brand-red at ~1 Hz (a clear "primed, ready to roll" call-to-action, matching the BigClock's armed-ready pulse). Once recording is actually rolling, it switches to a **stable solid-red** body (no blink) so "armed" and "ON AIR" are never confused at a glance under stage glare. Idle (no armed tracks) keeps the existing dark body + red ring. Driven off the transport bar's existing 10 Hz refresh timer; no new timer.
- **Design-system consistency pass** — closed the last token-bypass gaps surfaced by a `/design-system` audit. New `brand::alpha::scrim` (0.45) token for zebra-row / surface-dimming washes; new `brand::gloss(a)` helper centralising the one sanctioned use of pure white (specular highlights + chip edges) so a re-skin has a single seam. Off-scale corner radii (3.0 / 6.0 / 2.0) snapped to the `brand::radius::{sm,md,lg}` scale; two near-miss hardcoded colours (`0x0a0a0d` window ground, `0x5a5a60` companion-stream track fallback) replaced with `brand::brandDeep` / `brand::swatchGraphite`; stray `withAlpha(0.35f)` literals replaced with `brand::alpha::dimmed`. No visual change of note (radius deltas ≤1 px, colour deltas imperceptible) — purely hygiene so the codebase honours its own "tokens are the truth" rule. The undocumented `0.78` automation-label backing alpha is now catalogued in `BrandColors.h`.
  - Real-time click mix in `AudioEngine::audioDeviceIOCallbackWithContext` now routes through `masterOutL` / `masterOutR` (was pinned to outs 0+1).
  - NDI Audio transmit and Companion HTTP stream both follow the same monitor pair (were also pinned to 0+1).
  - **Audio Device dialog gains a "Monitor Bus" card** with L + R hardware-output pickers. Drives `engine.setMasterOutputs`, persisted in `appProps` under `masterOutL`/`masterOutR`, mirrored in the existing MasterStrip combo. Dialog grows from 640 × 460 → 640 × 560 to accommodate.
  - Fixed stale tooltip on the per-strip `MON` button: was hardcoded to "(outputs 1 + 2)", now reads "output pair set in Audio Device dialog".

### Removed (latest)
- **Bars|Beats ruler strip + everything bar/beat-visual** in the EDIT view. Live recorders navigate by wall-clock + markers, not by bars -- the 100+ amber bar numbers across the top of the ruler were visual clutter for zero operational gain. Cut:
  - The middle Bars|Beats strip in `EditTimeRuler` (the entire `kBarsBeatsH` band + the tempo-map walker that lit it). Ruler is now Markers (top, 20 px) + Min:Secs (bottom, 26 px), 46 px total.
  - The per-row click-beat overlay in `EditPage::TrackRow::paint` (faint vertical ticks at every beat under every non-click row when a Click track was present).
  - `SnapMode::Bars` from both `MainComponent::SnapMode` and `AudioEngine::SnapMode`, plus the tempo-map-walking `snapSampleToGrid` math for bars. Snap cycle is now Off ↔ Markers.
  - The three `snapSampleToGrid -- Bars ...` tests in `EngineStateTests` (45/48 tests remain, 0 failures).
- **Tempo math survives:** Click track render, cue tempo ramps, BPM in the header tempo bar, BPM in cue snapshots all still work. Just no visual bars in the ruler / rows.

### Added (latest)
- **Default session template.** File ▸ Templates ▸ Set default template lets the engineer "star" a `.zftemplate`. The default is auto-applied right after File ▸ New Session creates the session folder, so every show starts pre-patched with the engineer's preferred strip count / names / colours / routings. The starred template is marked `[default]` in the New Session from Template list; persisted in `appProps` so the choice survives relaunch.
- **Per-session workspace layouts auto-save.** View, strip width, VCA-panel visibility, and EDIT zoom now write into the session's `.zfproj` on every change (previously only on explicit Save). Reopening a show restores its workspace exactly as the engineer left it. Global `appProps["stripWidthPreset"]` stays as the fallback for new / unsaved sessions. New `MainComponent::saveUILayoutToActiveSession()`; new `EditPage::onZoomChanged` callback so the host knows when to write.

### Fixed (latest)
- **Stereo strips lost their VCA / Edit Group assignment on relaunch.** `ChannelStrip` had been mirroring `state.vcaGroup` to `pairState` in memory, but `AudioEngine::setTrackVcaGroup` (and `setTrackEditGroup`) only persisted the L track's assignment to `appProps`. The host callbacks now propagate the call to `i+1` when `step == 2`, so both halves come back assigned on the next launch. Menu labels say "Assign to VCA (L+R)" / "Assign to Edit Group (L+R)" on stereo strips so the engineer knows it covers the pair.

### Changed (latest)
- **MainComponent split, parts 5 + 6.** Two more clusters extracted in one pass:
  - `MainComponentTools.cpp` (467 lines) -- `generateOrRefreshClickTrack`, `togglePunchMode`, `servicePunch`, `runNoiseAnalysis`, `writeSoundcheckReport`, `showSessionProperties`.
  - `MainComponentStrips.cpp` (306 lines) -- multi-selection cluster: `clearStripSelection`, `selectAllStrips`, `deleteSelectedStrips`, `colourSelectedStrips`, `physicalFromLogicalIdx`, `moveSelectedStrips`, `showBatchRenameDialog`, `showBatchColourDialog`.
  - **MainComponent.cpp: 2335 → 1590 lines.** Cumulative since the start of the split work: 5522 → 1590 (-71 %). Remaining big lumps are the ctor (~590 lines, hard to move without breaking init ordering) and `rebuildStrips` (~295 lines, tightly coupled to MainComponent's strip vector).
- **MainComponent split, part 4.** Help / onboarding cluster extracted to `Source/UI/MainComponentHelp.cpp` (343 lines). Covers `showFirstRunTutorial`, `showKeyboardShortcuts`, `showUserGuide`, `showAboutDialog`, `showStartupWelcome`, `launchNewSessionDialog`, `offerSessionRecovery`. MainComponent.cpp: 2654 → 2335 lines. Cumulative since start of the split day: 5522 → 2335. While extracting, the Keyboard shortcuts dialog gained two new sections — `MARKERS` (`Cmd+1..9`) and `AUTOMATION` (Left/Right/Up/Down/Delete on focused point) — both already implemented, just not previously documented in the user-facing list.

### Added (latest)
- **EDIT view -- keyboard automation-point navigation.** When a row is active (any prior click sets it) and the toolbar param is Volume / Pan / Mute, `Left` / `Right` walks the focused point through the active lane and seeks the playhead to it; `Up` / `Down` nudges the focused point's value (Volume 0.5 dB, Pan 0.05, Mute toggles between 0 and 1); `Delete` / `Backspace` removes it. Goes through the same `runAutomationEdit` wrapper as mouse edits so Cmd+Z reverts. The focused point paints a 12 px accent-Play ring so the engineer sees where Up/Down/Delete will act. Closes the keyboard-nav row from the design-system audit (was the last unchecked priority).
- **Tooltip pass on EditPage TrackRow header.** Name label, R/I/M/S buttons each have a one-line description so a first-time engineer can understand the row without reading docs.
- **Four more component docs:** `SessionRecoveryDialog`, `WelcomeDialog`, `EditToolsBar`, `MasterStrip`. Component-docs index now shows 12 / 8 covered (was 8 / 8 in the original audit deliverable; the remaining ~55 helpers + setting dialogs are documented on demand).
- **Alpha catalog in `BrandColors.h`.** The previously-unmapped values (0.06, 0.10, 0.14, 0.22, 0.25, 0.32, 0.45, 0.75) are now listed with their purpose so future contributors don't reach for an arbitrary literal when an existing tier already covers the case.

### Changed (latest)
- **Change-detection on AudioDeviceDialog InputMeter + PatchPage routing matrix timers.** Both previously called `repaint()` unconditionally every 60 ms; now compute a hash / quantised peak and only repaint when state actually changed. Idle CPU savings small but the pattern matches the rest of the app.
- **Spacing sweep -- `removeFromTop(24/22/20/26)` literals replaced with `brand::space::btnH / ctrlH / ioH / rowH` tokens** across `Source/UI/*.{cpp,h}`. Visible behaviour unchanged; closes the last open token-coverage row from the audit.

### Changed (later)
- **AudioEngine split (god class part 1):** Extracted the automation lane subsystem into `Source/Audio/AudioEngineAutomation.cpp` (551 lines). Covers `findLane`, `getAutomation`, `addAutomationPoint`, `removeAutomationPointNear`, `setAutomationCurveAt`, `setAutomationTensionAt`, `automationValueAt`, `clearAutomation`, `clearAutomationForTrack`, `copyAutomationRange`, `clearAutomationRange`, `pasteAutomationRange`, `setTrackAutomationSafe`, `isTrackAutomationSafe`, `writeAutomationPointThinned`, `setAutomationTrim`, `getAutomationTrim`, `clearAllAutomationTrims`, `automationToJson`, `loadAutomationFromJson`, plus the file-local `addPointLocked` helper. Real-time read path (`automationValueAt`) stays disciplined -- `ScopedTryLock` + atomic fallback unchanged. AudioEngine.cpp drops 2660 → 2128 lines.
- **MainComponent split (part 3):** Session IO cluster extracted to `Source/UI/MainComponentSessionIO.cpp` (747 lines). Covers save / load / export / import / template ops. New `Source/UI/SessionProjPath.h` consolidates the previously-duplicated `findSessionProj` helper across three call sites. MainComponent.cpp 3872 → 3138 lines; cumulative 5522 → 3138 since start of day.

### Added (later)
- **More tests** -- `Source/Tests/MarkerTests.cpp` (6 tests) and `Source/Tests/EngineStateTests.cpp` (7 tests). Total test count 9 → 22. Marker tests round-trip through a real temp directory; engine state tests cover strip count / naming / colour / clamp behaviour / stereo / `swapTracks` / `clearAllStripOverrides` (the same path that caused the "first two tracks pre-panned from stale stripGains" bug earlier this week) / VCA assignment.

### Deferred
- **EditPage split.** Attempted, reverted in this session. The two big nested classes (`TrackRow` 2600 lines, `TrackList`) have inline method bodies inside `EditPage.cpp`; extracting them requires either promoting them to file-scope or moving the class definitions to a header. Real refactor deferred to its own dedicated session -- the safer half-measure (extracting just the EditPage shell methods) doesn't compile because the shell depends on `TrackList` internals.

### Changed
- **MainComponent god-class split, part 2.** Two more clusters extracted:
  - `MainComponentCues.cpp` (628 lines) -- `loadSetlistFromActiveSession`, `saveSetlistToActiveSession`, `jumpToCue`, `promptCueName`, `addCueAtTransport`, `renameCurrentCue`, `updateCueAtTransport`, `startCueRampTo`, `updateCueRamp`, `printSetlist`. Carries its own file-local `snapshotStrip` (TrackState) helper.
  - `MainComponentEdit.cpp` (457 lines) -- the full undo / redo / cut / copy / paste / solo / crop / split / range-marker / marker-drop / automation-transaction surface. Carries the anonymous-namespace block with `snapshotStrip(eng,idx)`, `restoreStrip`, `physicalFromLogical`, `currentPlayheadSamples`, `AutomationSnapshotAction`, and `MixerSnapshotAction` -- all of which were only used by these methods.
  - `findSessionProj` is duplicated as a `static` helper in both `MainComponent.cpp` and `MainComponentCues.cpp` while the session-IO cluster still lives in `MainComponent.cpp`; should consolidate into a shared header when that cluster gets extracted next.
  - **Main file: 4896 → 3872 lines (-1024 cumulative).** Going from 5522 at the start of today to under 4000 lines in two passes. Menu construction (`getMenuForIndex` + `menuItemSelected`) and session I/O remain the two big lumps.

### Security
- **CompanionServer is no longer wide-open.** Used to bind `0.0.0.0` with zero auth, so anyone on the same Wi-Fi could arm tracks. Now binds `127.0.0.1` by default, requires a per-start 32-hex-char access token via `?t=<token>` or `Authorization: Bearer <token>`, and copies the full URL (with token) to the clipboard on startup so the engineer can paste it on a phone. LAN exposure is opt-in via the new `startCompanionServerOnLan(port)` API. See `decisions.md`.

### Added
- **Test harness** (`Source/Tests/AutomationTests.cpp`). 9 automation lane tests cover insert/sort, kSnap collapse, Mute discretisation, tension interpolation, Safe-lock blocking, write thinning, punch gating, JSON round-trip, and legacy curve migration. Run with `ZYNFORGE_RUN_TESTS=1` or `--run-tests`; results go to stderr + `~/Library/Logs/Zynforge/test-report.log`. Exit code is the failure count. `AudioEngine::setTestModeSkipAudioInit(true)` lets tests construct an engine without opening a 256-channel audio device.

### Fixed

- **Write paths silently no-op'd on uninitialised lane storage.** `addAutomationPoint`, `removeAutomationPointNear`, `clearAutomationRange`, `pasteAutomationRange`, and `writeAutomationPointThinned` all early-returned when `track >= automationData.size()` -- which was usually true on a fresh strip since `setStripCount` doesn't pre-populate per-strip lane storage. Caught by the new test harness on its first run. Now auto-resizes (consistent with `findLane` / `setAutomationTrim` / `setTrackAutomationSafe` / `loadAutomationFromJson`).
- **`writeAutomationPointThinned` duplicated `addAutomationPoint`'s body** (kSnap, Mute snap, sort). Both now share an `addPointLocked` helper. The misleading "we drop ours first / CriticalSection is recursive" comment is gone.
- **Curve-picker "Reset bend -- none" label hack** -- the "-- none" suffix was a workaround for the fact that the item was already disabled by the boolean param. Label is now just "Reset bend (handle)"; enabled state continues to encode the rest.
- **Tension drag-handle paint-vs-hit-test inconsistency in the lane-paint path** -- `paint()` had its own inline `toolbar->getParam()` switch that fell through to Volume for Click/Tempo, while `hitTestTensionHandle` already used `currentLaneParam()`. Both now use the helper.
- **PUNCH range band painted at full alpha when PUNCH wasn't armed** (already shipped earlier today, noted here for completeness).
- **Bare `1`..`9` cue-vs-marker ambiguity.** Pressing a digit used to jump to a cue OR a marker depending on which existed -- silent fall-through made the same key do different things in different sessions. Bare digits now do cues only; markers are always `Cmd+N`. See `decisions.md`.
- **Modal stacking on first launch.** Recovery + tutorial + welcome each used their own `callAfterDelay` with no coordination; on a first-run launch with crashed sessions, three modals could stack. Now serialised through a single nested callback chain: recovery → tutorial → welcome.

### Added (earlier today)
- **Session recovery dialog** (`Source/UI/SessionRecoveryDialog.h`) replaces the easy-to-miss popup menu. Sortable table shows session name, track count, on-disk size, and last-modified date for every orphan; Recover loads the session and clears the `recording.session` marker, Delete removes the directory after a confirm, Skip leaves orphans for next launch. Dialog is DialogChrome-styled and fires at launch before the WelcomeDialog.
- **Curve picker > Reset bend** menu entry on every automation point -- wipes per-segment tension back to 0 without changing the shape preset. Disabled when the segment isn't bent.
- **Shift-snap on tension drag** -- holding Shift while dragging a curve handle snaps tension to a 0.25 grid so matched ramps across multiple segments are easy to dial in.

### Changed
- **Cmd+1..9 jumps to marker N** (Pro Tools "Memory Location" shortcut). Distinct from the bare 1..9 cue-jump so the two don't compete for the same key; surfaces a status hint when the slot is empty.
- **MainComponent.cpp split (god-class refactor, part 1):** extracted `timerCallback` + `updateTransportLabels` into `MainComponentTimer.cpp`, `keyPressed` into `MainComponentKeys.cpp`, and `paint` + `resized` into `MainComponentLayout.cpp`. Main file drops 5522 → 4896 lines; the high-traffic refresh tick, shortcut table, and layout math are each editable in isolation. Menu construction (`getMenuForIndex`, `menuItemSelected`) is the next clean cut but is intertwined with too many helpers for a safe one-shot extraction -- left for a follow-up pass.

### Changed
- **Design audit pass:** swept hardcoded colour literals out of chrome paint paths. Two new tokens:
  - `brand::inputBg` = deep black for text-editor and combo bodies (was inline `Colour(0xff000000)` across `SetlistBar`, `AutomationToolbar`, `AddTracksDialog`, `SessionPropertiesDialog`).
  - `brand::accentEdit` = Pro Tools-blue-adjacent for EDIT loop/selection bands (was inline `Colour::fromRGB(0x3a, 0x90, 0xe0)` in EditPage).
- Replaced `juce::Colours::white` on saturated-accent backgrounds (VCA / BUS chips, EDIT take chip, PatchPage strip headers and active dots, EditToolsBar active tool icon) with `brand::onSignal(bg)` so foreground legibility follows the bg's perceived brightness instead of being pinned white. Yellow / amber / green / teal chips now self-correct.
- Dropped a needless `juce::Font(...)` wrapper around an already-`Font` in PatchPage.

### Fixed
- **Crash-recovery scan now finds user-named sessions.** `AudioEngine::findIncompleteSessions` used to filter to `Session_*` dirs only, silently skipping orphans from any session the engineer named themselves. Filter dropped -- every subdir of the Sessions root is now scanned for the `recording.session` marker.
- **Tension drag-handles hit-test the wrong lane** when the toolbar's parameter and the row's lane-mode disagreed (e.g. toolbar on Pan, row defaulted to Volume). Lane painting used the toolbar override but hit-test fell back to raw lane-mode, so the visible handle and the clickable target were on different lanes. New `TrackRow::currentLaneParam()` is the single source of truth for both paint and hit-test.
- **PUNCH range painted at full alpha when PUNCH wasn't armed**, making it look live even though writes weren't gated. Band now dims to 8% fill + 45% edge alpha when PUNCH is off, brightens when armed.

### Added (earlier)
- **Automation phase 6 -- continuous-curve drag handles**:
  - New `AutomationPoint::tension` float (-1..+1) bends Linear segments into ease-in (< 0) or ease-out (> 0) via a `t^(2^(-tension*4))` shaping function. 0 = straight.
  - **Tension drag handle** painted at the midpoint of every non-Hold segment in the EDIT lane. Drag vertically to bend the curve; what you see is the actual shape that `automationValueAt` produces at playback time (the lane renderer now mirrors the engine's interpolator exactly instead of step-painting).
  - The EDIT lane renderer used to draw stepped polylines regardless of curve type; it now produces curve-aware paths (Hold steps, Linear with tension, SCurve smoothstep, legacy ExpUp / ExpDown power curves).
  - `setAutomationTensionAt(...)` engine API promotes Hold / SCurve segments to Linear when bent (handle is a Linear affordance; preset shapes remain reachable via the right-click curve-picker menu).
  - Picking a preset in the curve-picker menu now resets per-segment tension to 0 (so "Linear" always means straight, not "still bent from a previous drag").
  - Legacy `ExpUp` / `ExpDown` enum values are auto-mapped to Linear with `tension = ±0.5` on load so old `.zfproj` files keep their visual shape and become drag-bendable.
  - `.zfproj` round-trips the new `t` key per point (omitted when |tension| < 1e-4 to keep small lanes compact).
  - Undo: tension drags open / close the same automation transaction as point drags, collapsing the whole gesture into one undo step.

### Added (earlier)
- **Automation phase 5 -- advanced write controls**:
  - **Touch / Latch / Write dropdown** on the automation toolbar replaces the single WRITE toggle. `AudioEngine::AutomationWriteMode` already had the three states; the toolbar now surfaces them so the engineer's mental model matches Pro Tools even though the engine currently treats Touch/Latch/Write identically at the write-path level. Picking any non-Off value still forces TRIM off.
  - **SUSPEND toggle** -- engine ignores every lane at read time (`AudioEngine::automationReadSuspended` atomic, short-circuits `automationValueAt`). Lets the engineer audition raw fader / pan / mute moves without disturbing the stored pass.
  - **PUNCH toggle + range** -- shift-drag on the EDIT time ruler defines a `[in, out)` range painted as a translucent `accentStatus` band; the toolbar PUNCH button gates WRITE-mode drops to that range. Outside the range, write calls are no-ops (`AudioEngine::isInsideAutomationPunchRange`). Shift-click without drag clears the range.
  - **WRITE point thinning** -- new `AudioEngine::writeAutomationPointThinned (..., minSamplesBetween)` skips drops less than ~50 ms apart so a 60 Hz fader callback stream stops fanning out into automation cruft. `writeAutoIfPlaying` now calls the thinned path.
  - **Per-track Automation Safe lock** -- new `TrackAutomation::safe` atomic + `setTrackAutomationSafe(int, bool)` blocks every write (Add, Remove, Paste, Range-clear, WRITE-mode drops, TRIM offsets) on a single track. Exposed as 'Automation Safe' in the ChannelStrip context menu; persists through `.zfproj` via `automationToJson` (`safe`, `vTrim`, `pTrim` keys).
  - **Strip R/W LED** -- 6 px dot under the colour swatch on each ChannelStrip header. Red = WRITE-mode armed AND playback rolling; amber = Safe-locked (Safe wins). MainComponent's 10 Hz polling pushes state via `ChannelStrip::setAutomationLed`.

### Added (earlier)
- **Phase 1 live-show safety pass** (from the 2026-05-23 UX audit):
  - **Record button is shape-distinct from Play**: permanent brand-red 2 px border at idle + concentric-ring "target" glyph (outer ring + inner disc) instead of a solid circle. Readable as RECORD vs PLAY by silhouette under stage glare without relying on colour alone.
  - **Global PEAK tally** (`Source/UI/PeakTally.h`) — a 4 px brand-red bar pinned across the top of the mixer that pulses at 2 Hz whenever any strip clips and holds for ~1 s after the last clip. Click anywhere on the bar to clear every strip's clip latch in one gesture.
  - **STOP-while-recording two-tap guard** — pressing STOP (or spacebar) while `engine.isRecording()` now arms first and surfaces a `Toast.Kind::Warning` ("Tap STOP again to end the recording"). A second tap within 2 s actually stops; any later tap re-arms. Prevents fat-fingered ends-of-takes.
  - **Touch-target compliance at XS strip width** — the REC/MON/MUTE/SOLO 2×2 grid auto-stacks vertically to a 1×4 column when strip width is < 78 px so each toggle gets full strip width (~70 px). Restores the 44 pt minimum tap target.
  - **`brandOrange` consolidation** — orange is now reserved for `signalMute()` + brand assertion only. New `signalArmedReady()` (= `engagedAmber`) for the BigClock armed-but-idle border; new `toolActive()` (= `featureEngaged`) replaces a hardcoded blue literal in `EditToolsBar`; the click-track button moves from `brandOrange` to `accentVS`.
- Unified dialog chrome via `Source/Theme/DialogChrome.h`. Every modal — first-party `DialogWindow`s *and* `juce::AlertWindow::showAsync(...)` — now wears the AudioDevice dialog's look: orange title stripe, gradient `bgPanel` background, footer divider, `accentStatus` Apply / `bgElevated` Cancel buttons.
- `Toast` non-modal feedback component (`Source/UI/Toast.h`). Bottom-right pill, fade-in / hold / fade-out, queued. Surfaces every `showStatus(...)` call as a calm non-blocking acknowledgement.
- Hover affordance on `ChannelStrip`, `EditPage::TrackRow`, and `VcaStripView` — ~6% brightness lift + brighter edge.
- BigClock pulse animation — REC background breathes at 1 Hz; brand-orange armed-but-idle border pulses to draw the eye.
- Vector cue-navigation arrows in `SetlistBar` (path-drawn triangles replacing the unicode `◂` / `▸` glyphs).
- Design system tokens: `brand::shadow::elev1/elev2/elev3`, `brand::onSignal(bg)`, `h_subhead = 22 pt`, `h_hero = 44 pt`.
- Documentation set: `architecture.md`, `tasks.md`, `decisions.md`, `coding-standards.md`, `testing.md`, this `CHANGELOG.md`.

### Changed
- Personality palette pass 2: moss / olive / violet / teal swatches bumped ~12–15% on saturation and luminance so XS-width strips read against `bgDeep`.
- `brand::uiFamily` renamed to `"Inter"` and `monoFamily` to `"JetBrains Mono"` (matches bundled BinaryData faces). `ZynForgeLookAndFeel` still resolves legacy `"SF Pro"` / `"SF Mono"` for any caller that hasn't migrated.
- Every previously-flat painted surface now uses `brand::verticalGradient(...)` — `MainComponent`, `BigClockPanel`, `VcaPanel`, `TimelineStrip`, `MiniSpectrum`, `StripColourPicker`, `Meterbridge`, marker / noise / export / session-settings dialogs.

### Fixed
- **Data loss: Takes (comp playlists) were RAM-only.** `engine.playlistsToJson()` / `loadPlaylistsFromJson()` now serialise full take state into `.zfproj`. Engineers no longer lose alternate takes on app close.
- **Silent corruption: cue snapshots referenced strips by array index.** New `TrackState::stripId` (UUID) is captured in each `StripSnapshot` and resolved on recall. Pre-v2 cues (no `uid`) fall back to index lookup.
- `.zfproj` now carries `formatVersion: 2` — schema migrations are now explicit.
- Strip reorder during playback now shows a modal `AlertWindow` warning instead of silently dropping the drag.

---

## [0.0.1] – 2026-05-17

First public commit. Baseline JUCE 8 / C++20 / CMake skeleton.

### Added
- Multitrack recorder with per-channel `AbstractFifo` + background WAV writer, periodic header flush, parallel backup writer.
- Virtual-soundcheck player with clip-aware playback via `BufferingAudioReader`.
- OSC remote with feature parity across five console dialects (Generic, DiGiCo, A&H SQ, SSL Live, Yamaha / RIVAGE).
- Embedded HTTP companion server (`/`, `/state.json`, `/cmd`, `/stream.wav`).
- Marker + cue + setlist persistence to `markers.json` and `.zfproj`.
- Brand-aligned visual identity (palette, fader/meter style, LED-segment meters).
