# Show readiness — planned SD5 recording

## Before the next show (as of 2026-12-05)

The development Mac has `329fa25` (2026-12-05: `fcb4129` plus the fixes for all 63 findings of the 2026-12-04 review). Pick the backup and mirror drives either before making the show's session (with no session open; they carry into it) or right after it (a new session clears drives picked inside the last one, and the status line says so). In both real shows the recorder lost nothing once audio reached it. The 2026-11-23 drops came from the app's mid-take SMART poll, which is fixed: the 86-track reproduction logged 0 overloads. A skipped CoreAudio cycle from any cause is now counted, filled and flagged. No build since `a3ffc1b` has recorded a show, and none has run on the RME rig since the drops fix.

1. **Rehearsal take on the show rig.** RME HDSPe, every channel armed, backup on, 15-30 minutes. Then `tools/verify_take.sh` must show "no CoreAudio overload", `missedSamples` 0 and `inputCyclesSkipped` 0. Answer Allow to the first launch's microphone question.
2. **One audio device.** Set the output to the HDSPe too, not the MacBook speakers. Two devices make macOS join two clocks.
3. **Buffer 1024** when nothing is monitored through the Mac: more headroom for the audio thread, and a recorder doesn't care about latency.
4. **The Mac:**
   - Quit every other app (no builds, test runs or AI coding sessions).
   - Turn on Do Not Disturb.
   - Turn off automatic updates and Time Machine.
   - Never sleep; stay on mains power.
5. **The drives:**
   - Primary on the fast SSD.
   - Backup on a drive that keeps up, plugged straight into the Mac (the USB SSD froze 7-9 s on 2026-11-23).
   - Spotlight off on both (`sudo mdutil -i off "/Volumes/<drive>"`).
6. **Dante:**
   - Clear every NO SIGNAL alarm before doors.
   - Leave macOS Network settings alone during a take.
7. **During the show:**
   - Glance at MISSED and the alarm banner, and note the time of anything that shows.
   - Run nothing heavy on that Mac.
8. **After the show:** run `verify_take.sh`. It reads macOS's audio log too.
9. **For a show that can't be repeated, record twice** (a second recorder on Dante, or the desk). The Mac mini's `281c6c0` has the 72-second bug: don't record on it until it is updated.

## Second real show, 2026-11-23

`a3ffc1b` on the development Mac recorded the show:
- 86 strips (82 mono and two stereo, 84 files) through an RME HDSPe AoX (Dante);
- 48 kHz / 24-bit, buffer 512;
- primary on a PCIe SSD (APFS), backup on a portable USB SSD (APFS);
- 1 h 35 min.

The report shows no missed samples, no stall, no lost device and no crash. The hashes were pending when the app quit. On 2026-11-24 the same build opened the session and finished them: about 50 minutes for the primary and an hour for the backup, both at about 25 MB/s. `tools/verify_take.sh` then passed every file: headers, lengths and frame counts, and all 84 re-hashed against the report. That check could not see the worst problem, below.

- **Digital drops on every channel, about every 72 s (found 2026-11-24 after the owner heard them in the stereo mix track).** In 118 moments a 10.7 ms buffer is missing on every channel at once, sometimes in bursts. The tracks stay in sync with each other, but each moment is an audible jump. macOS logged 101 CoreAudio overloads ("skipping cycle due to overload") in the recorder, only during the take, every 73.4 s. The cause was the app's own drive-health (SMART) poll: every 72 s of a take it launched `diskutil` with a fork(), once per drive, which froze the app past its audio deadline. It was reproduced on the development Mac and caught in a process sample; the 2026-11-14 show had no backup and logged no overload. `main` never forks, polls SMART only when idle, counts and fills any skipped cycle, and `verify_take.sh` now fails a take with overloads in macOS's log (it reports the 101 here). The lost audio can't be recovered; an editor can crossfade the worst moments.

- **The backup lost 16 s; the primary lost nothing.** There were three holes in the backup, about 1, 5 and 7 s long, written as silence so the backup stays aligned. At each one the kernel logged the backup volume taking 7.2, 9.0 and 7.5 s to flush its writes (`apfs tx_flush ... took N us`). No USB reset was logged, the drive was 29 % full, and Spotlight was indexing it. The ring then held about 5.5 s; `main` now holds 20 s (2026-11-24, see the top ADR of [decisions.md](decisions.md)). That covers pauses like these, but a drive that pauses for seconds is still a weak backup.
- **One stereo feed dropped to exact digital zero.** That feed was silent for the first 11.6 min, then for 3 s and 11 s, then for the last 2 min. No other channel on the same card dropped at those moments, so the fault was upstream of the recorder: the feed's source or its own Dante subscription.

27 more inputs held only a noise floor all show (about −100 dBFS). The owner confirmed they were spare backup playback channels, with no audio expected. The dead-channel alarm stays quiet on them by design, because it fires only on exact digital zero.

Before the next show:
- on the build going to the show, record 10 minutes with every channel armed and the backup on, STOP, and run `tools/verify_take.sh` on it: it must show no CoreAudio overload and `inputCyclesSkipped` 0;
- turn Spotlight off on every take drive (`sudo mdutil -i off "/Volumes/<drive>"`);
- put the backup on a drive that keeps up, plugged straight into the Mac with no hub;
- after the show, read `channelAlarms` and `copyProblems` in session.report.json. For a copy problem, look for slow flushes on that drive: `/usr/bin/log show --start "<take start>" --end "<stop>" --predicate 'sender == "apfs" AND eventMessage CONTAINS "to flush"'`. On the RME card, Dante problems show in Dante Controller, not in the Dante Virtual Soundcard logs.

## Decision as of 2026-11-22

**The owner will record the 2026-11-23 show with `a3ffc1b` on the development Mac.** It is `d1a9f86` plus right-click Convert to Stereo and the fixes for all 34 findings of the 2026-11-22 whole-codebase review. It passes 2103 test groups in Release and both static gates, but it has not recorded on real hardware, and the day's changes touched the recorder, the capture helper and the console links. ASan/UBSan and TSan were not re-run.

Before the show:
- record a throwaway take on the show rig (all channels armed, backup on if used), STOP, play it back, and run `tools/verify_take.sh` on it;
- if desk macros are used, set the STOP key to send 1 on press: a STOP sent as the address alone is now refused (it could end a take on one held press);
- do any Convert to Stereo during setup, not mid-show (it clears undo and saves the session);
- keep the Trash: it holds `d1a9f86`, which opens the same sessions, as an instant fallback (drag it back to Applications).

The show-day notes under *Decision as of 2026-11-17* still apply (clear NO SIGNAL alarms before doors, leave Network settings alone during a take). The Mac mini still has `281c6c0`.

## Decision as of 2026-11-17

**First real show, 2026-11-14.** `08fccd7` on the development Mac recorded a show:
- 66 strips (64 mono and one stereo mix pair) through Dante Virtual Soundcard;
- 48 kHz / 24-bit, buffer 512, to an APFS SSD;
- 1 h 44 min.

The report shows no missed samples, no stall and no lost device, and there is no crash report. The integrity hashes were still pending when the app quit. On 2026-11-17 `d1a9f86` opened the session and finished them in 60 minutes, and `tools/verify_take.sh` then passed every check: 65 files (64 mono and one stereo file for the mix pair), each re-hashed against the report, with frame counts that match it. Its one note is the dead-channel alarms described below.

Two things happened on the network side, and the dead-channel alarm recorded both:
- **All inputs silent for 20 s.** 33 minutes in, every Dante input went to exact digital zero for 19.8 s. Dante Virtual Soundcard's logs show its network port, a plug-in Ethernet adapter, losing its address at that moment ("ADDRNOTAVAIL"). macOS's Network settings had been opened seconds before. The owner confirmed on 2026-11-17 that it was their own doing at the Mac, not a cable or adapter fault. The files stay time-aligned, because DVS kept clocking and the recorder wrote the zeros.
- **Stereo mix late.** The stereo mix pair's feed was silent from the start, and the app flagged it as no signal. The owner changed the network at 33 minutes to bring it in. That change caused the 20 s drop above, and the mix pair played from the moment the link came back.

On show day:
- before doors, clear every NO SIGNAL alarm, the stereo mix pair included, so no feed needs fixing once the take rolls;
- leave Network settings alone during a take: a change there takes Dante Virtual Soundcard's port away, and every input with it;
- make sure the Dante adapter and its cable are secure;
- after the show, read `channelAlarms` in session.report.json, then the DVS logs (`/Library/Logs/Audinate/DanteVirtualSoundcard/`) at the alarm times.

**What changed since.** `main` now has:
- all 72 fixes of the 2026-11-16 review;
- take files named for their strips;
- the 2026-11-17 design pass (see [CHANGELOG.md](CHANGELOG.md)).

The development Mac has it as `d1a9f86`; the mini still has `281c6c0`. The new build has not recorded on real hardware.

Before a show:
- on the build that goes to the show, run these sections of [FIELD-TEST.md](FIELD-TEST.md): *2026-11-17 design pass*, *2026-11-16 fix round* and *Take file names (2026-11-16)*;
- install the same build on both Macs before a session moves between them, because older builds don't see named take files.

## Decision as of 2026-11-11

A second whole-codebase review made 82 findings; all are fixed on `main`, two in part (see *Bug audit, 2026-11-11* in [tasks.md](tasks.md)). None of it has run on real hardware, and [INSTALL.md](INSTALL.md) says which Mac has it. Do not take it to a show until it has been installed on purpose and has passed *2026-11-11 fix round* in [FIELD-TEST.md](FIELD-TEST.md), as well as the earlier rounds named below.

Three changes matter on show day:

- A take on a device pair (inputs from one device, monitoring on another) no longer ends when the monitor output goes away. It carries on from the input alone, with no monitoring, until STOP; the stretch the device was away is silence counted as missed samples, so `tools/verify_take.sh` fails that take, as it should. A lost interface still ends the take. *Device pair, monitor output unplugged* is the step no test can stand in for.
- A Generic OSC STOP needs a value (`/zynforge/stop 1 <token>` on press, 0 on release). Reprogram any tablet that sends the address alone: its STOP is refused now.
- PLAY, remote PLAY and chase refuse when the device runs at another rate than the session, so the desk never gets the show at the wrong speed.

## Decision as of 2026-11-03

`main` now also carries a further round of fixes: which device a take records from, punch only where the timeline is the take file, failed reads treated as failures, backups and mirrors following strip moves, an alarm banner that shows every alarm, and the desk reading STAGE and Restore Gains back. **Only one take has run on real hardware (below).** The development Mac has it, now as `d1a9f86`. The mini and the current DMG have `281c6c0` / protocol 4, so everything below about that build stands.

Since then `main` has moved from JUCE 8.0.4 to 8.0.17-security. The development Mac has that build, now as `d1a9f86`; the mini does not. The framework sits under every device, file, text and network path, so a result from `9a40f54` does not carry over to it: run *JUCE 8.0.17-security* in [FIELD-TEST.md](FIELD-TEST.md) on the build that goes to the show. It has not been tried on macOS 27; keep the show Mac on the macOS it is tested on.

On 2026-11-03 `5c7a3e4` recorded 55 tracks for 4 h 10 min through Dante Virtual Soundcard with no missed samples. That is not the acceptance rehearsal below: not the SD5 / HDSPe path, no backup drive, and `tools/verify_take.sh` has not run yet. It found two faults after STOP. EDIT drew only the start of the take: fixed in `577592c`. The post-STOP rescan and hashing crawled on that exFAT drive. The rescan's cause was macOS reading ahead for all 55 files at once and throwing most of it away, not the drive; `main` reads takes past the page cache and redraws that take in about three minutes, but no installed build has that yet. The report's hash pass stays paced at about 15 MiB/s, about 2 h for that take. Still try a long take on an APFS drive before choosing the show drive (see *First long take* in [FIELD-TEST.md](FIELD-TEST.md)).

Do not take `main` to a show until it has been installed on purpose and has passed *2026-11-03 fix round* and *2026-11-04 fix round* in [FIELD-TEST.md](FIELD-TEST.md), as well as the sections the decision below names. The 2026-11-04 round's fixes are on `main` only, not on either Mac. *Device identity*, *A device that stops*, *Copies after a strip move* and *Desk read-back* are the ones no automated test can stand in for. On an X32 / M32, the desk's real answers to the read-back are unproven: a wrong assumption there would show as SOUNDCHECK refusing, or STAGE reporting a false failure, so test both before a show depends on them.

Upgrade both the window and the helper together, as always. Protocol stays 4, but an older helper reports no device name, so RECORD refuses in daemon mode until the helper is updated or daemon mode is turned off. The first RECORD after updating asks about the device, because an earlier build saved no choice.

## Decision as of 2026-11-02

`main` is now the recorder and virtual soundcheck alone (see *Removed* in [CHANGELOG.md](CHANGELOG.md)). It carries the market-moves work (Scene Follow, desk macros, timestamped BWF, the dead-channel alarm, clock source in pre-flight, DAW and song export, the Twin Recorder link, Mac packaging) and a full round of punch, capture, session, editing, EDIT, network and playback fixes. **That work is installed on the development Mac only (`d4a9a57`), and none of it has run on real hardware.** The mini and the current DMG are still `281c6c0` / protocol 4, and the decision below stands for that build, which has none of this.

Do not take the new source to a show until it has been installed on purpose and has passed the hardware steps in *2026-11-02 cut*, *2026-11-01 fix-pass acceptance* and *Market-moves acceptance* in [FIELD-TEST.md](FIELD-TEST.md). The per-copy writers, the dead-channel alarm and the BWF patch all touch the capture path, and none of them has seen a real interface. The automated results in [testing.md](testing.md) say nothing about a real desk, a real stream loss or two real Macs.

## Decision as of 2026-10-29

The mini and the current DMG have verified `281c6c0` / protocol 4 (see
[INSTALL.md](INSTALL.md)). It fixes the October bug hunt's critical items:
- a Loop or playhead jump during a punch could overwrite audio past the punch-out;
- a refused punch could leave an arm that spliced silence over the take;
- New Session under a live take re-patched it;
- one crafted OSC packet crashed the listener.

It also fixes two show-relevant highs:
- a session prepared on a smaller device saved a wrapped input patch, so the
  SD5 rig would record the wrong inputs;
- a remote RECORD acted as STOP during a take.

RECORD no longer waits on lead-in silence. 689 test groups pass in Release,
ASan/UBSan, TSan and CI.

None of this is a physical acceptance. The October bug-hunt checks in
[FIELD-TEST.md](FIELD-TEST.md), microphone/device checks on both Macs, the
physical record/STOP check and the planned 56-input rehearsal remain open. The
mini restarted about 15 minutes before installation; its PCIe restart history is
unresolved.

## Previous decision as of 2026-10-05

Both Macs and the current DMG have verified `443c769` / protocol 4. The mini
launch is waiting in CoreAudio initialization; its startup acceptance is open. The current source passed
563 groups in each full Release, TSan and ASan/UBSan suite; no sanitizer reports
were emitted. Installed hashes/signatures match
the tested Release app/helper, and startup with normal preferences produced no
new crash report. [INSTALL.md](INSTALL.md) owns package and rollback details.

These checks do not establish recording or UI latency on the target rig. A
physical 27-track record/STOP check on the development interface/external drive,
detailed zoom and live FOLLOW interaction, device/desk failures, independent
backup validation, and the planned 56-input rehearsal remain open. The initial
installed startup used roughly 59–81% of one CPU core; it was not a steady-state
performance benchmark or a timed interaction check.

Historical evidence includes a 55-channel, 10:42:37 primary take and a separate `d2c5858` take that completed 5:00:11 with matching primary-file frame counts and a clean capture report. The latter was not independently re-hashed and did not exercise a backup. Another run was interrupted by a Mac mini PCIe `lan-1gb` kernel panic; the cause remains unconfirmed, and the user is handling that host issue separately. AppKit geometry faults from older runs remain an unclosed native-UI follow-up. See [field evidence](docs/history/FIELD-TEST-2026-10-01.md) and the [field checklist](FIELD-TEST.md). Do not treat these historical results as acceptance of the newly installed build or rely on the mini as the sole recorder while the restart fault is unresolved.

## Confirmed plan and open choices

| Item | Status |
| --- | --- |
| Console | DiGiCo SD5 |
| Inputs | 56 |
| Recording sample rate | 48 kHz |
| Expected show | Approximately 2 hours |
| Interface | RME HDSPe AoX-D |
| SD5-to-interface connection | Undecided: MADI or Dante path must be confirmed |
| Mac / PCIe or Thunderbolt chassis | Undecided |
| Primary, backup and independent recorder | Undecided |
| File format / bit depth | Proposed: 24-bit WAV; not yet selected by the user |
| Buffer and capture-daemon mode | Select and validate at rehearsal |

The AoX-D's specified capacity is 512 record/playback channels at 48 kHz; MADI needs optional expansion hardware. This establishes interface capacity, not end-to-end compatibility. [RME specifications](https://www.rme-usa.com/hdspe-aox-d.html). DiGiCo describes 56–64 channels per MADI stream at 48 kHz; verify the actual output format, channel mapping and clock source of the chosen path. [DiGiCo recording guide](https://digico.biz/wp-content/uploads/2020/02/TN296-Recording-with-Digico-Systems.pdf).

## Capacity planning

Calculated uncompressed audio payload for 56 mono inputs at 48,000 samples/s:

| Format | Write rate per copy | 2 hours | 3-hour rehearsal |
| --- | --- | --- | --- |
| 24-bit PCM | 8.064 MB/s | 58.06 GB | 87.09 GB |
| 32-bit float | 10.752 MB/s | 77.41 GB | 116.12 GB |

Decimal GB/MB, excluding headers and other session data. A simultaneous same-format backup doubles aggregate writes and needs the same capacity on its own drive. Plan at least 150 GB free per drive for a single 24-bit rehearsal or show; retaining both on the same drive needs more than their combined 145.15 GB payload plus comfortable headroom. Include soundcheck, pre-roll and overruns.

RF64 limits apply **per file**, not to the session total. At 24-bit/48 kHz one mono file reaches roughly 4 GiB after 8.3 hours (stereo about 4.1 hours). Fifty-six separate two-hour mono files do not each cross that threshold.

## Acceptance rehearsal — not yet performed

1. Record the exact Mac, macOS, RME driver/firmware, chassis, cabling, storage, app commit, capture mode and buffer setting. Avoid untested last-minute changes.
2. Confirm the intended clock source and stable synchronization throughout the chosen MADI/Dante path. Confirm the received audio really is 48 kHz. Do not assume the SD5's internal operating rate is the recording feed's rate.
3. Identify all 56 inputs individually with known signal. Check names, physical input assignments, stereo pairs if used, and saved session settings. Keep virtual-soundcheck returns from changing the live desk patch.
4. Run the app's pre-flight checks before recording. Verify primary and backup destinations are separate and writable. Disable computer sleep and protect power/cables. A 512-sample buffer is only a starting point for rehearsal when monitoring through the console; choose the setting that passes on this rig.
5. Record **three continuous hours** of signal on all 56 inputs with the actual backup/mirror configuration and capture mode. Monitor missed samples, write errors, device sync, free space, per-volume time remaining and application responsiveness. If StereoMix is required, confirm its stream sends and file before the soak. Nothing stops a soak unattended: someone has to be there to press STOP twice at the end.
6. Stop normally; wait for the final report and hashing, then run `tools/verify_take.sh` on the session. Require exit 0, zero missed samples and no primary/backup/mirror/punch/recovery/report failures. On `main` a backup or mirror hash that failed or is owed is only a yellow note beside exit 0: read the notes and check that copy on its own drive. Inspect every file's expected duration and channel mapping, audition beginning/middle/end, and open the recording in another DAW. Check the backup independently; a successful primary does not prove its backup. Unplug/fail a redundant destination only in a separate disposable run and verify the warning remains visible through stop and later continuation.
7. After installing the exact build to be used, separately test repeated takes, unreadable-session collision protection, selection/manual punch with before/new/after inspection, interrupted-punch recovery, multichannel import, session reopen, playback and export on disposable sessions. Verify every primary/backup/mirror punch copy and physical monitor/direct output. If using the daemon, test protocol 4, authenticated attach and acknowledgement, failed reconfiguration, truthful STOP/finalization status, routing and GUI reattachment. Run [FIELD-TEST.md](FIELD-TEST.md) and the applicable [hardware delta](FIELD-TEST-AUDIT.md).
8. Test device-loss and crash recovery only on disposable recordings, away from show time, with a hardware recovery plan. Stop testing if the interface becomes unstable.

Record actual results and reviewer acceptance; leave unperformed checks open. Any dropped samples, missing/wrong channels, unstable clock, short/corrupt files or failed redundancy is a no-go until diagnosed and the rehearsal passes again.

## Show-day redundancy

Use an independent recorder for an important show, especially before this validation is complete. A backup drive written by the same app protects against some storage failures, not failure of the app, computer, interface or shared power. The optional capture daemon improves process isolation but is not an independent recorder.

## Verification-helper limitations

`tools/verify_take.sh` checks WAV, AIFF and FLAC headers, RF64 promotion, complete continuation numbering, primary-file frame counts against the report, capture-failure flags, finished SHA-256 hashes and unlisted take files. It exits nonzero for pending hashes, report warnings, missing parts or mismatches. On `main` a take that was on a stalled device fails it too, and a healthy session holding Consolidate renders passes. A backup or mirror hash that failed or is owed is a yellow note on `main`, not a failure: the script judges the primary from its own hashes. It still cannot prove that the **reported** duration equals the planned performance, that channels were routed correctly, or that external backup/mirror copies are complete. A crash survivor may lack a clean-stop report and fail the helper despite recoverable audio. Install its prerequisites (`ffprobe`, `jq`, `xxd`, `shasum`, `python3`); they are not all supplied by macOS. Keep its output and `session.report.json` with the manual rehearsal evidence.

The new verified show-handoff export compares the session's copied files to their originals and flags incomplete capture-report evidence. It does **not** close the acceptance gaps above or verify the separate backup/mirror drives; still inspect those independently before signing off a show.
