#include "SessionPlayer.h"
#include "MultiPartReader.h"

#include <set>

namespace zynforge
{
    static constexpr int  kReaderBufferSeconds = 2;
    // Ceiling on the callback-drain handshake (see waitForCallbackDrain). A
    // large block (4096 @ 48k ≈ 85 ms) exceeds any short fixed sleep, so we
    // instead wait on a per-block generation counter and only fall back to
    // this ceiling if the device never advances it (e.g. stopped device).
    static constexpr int  kDrainCeilingMs      = 250;
    // A jump plays once this much of the target is in RAM on every track, so
    // no track runs out before its reader has caught up.
    static constexpr juce::int64 kJumpReadySamples = 16384;
    // A source that cannot deliver must not hold the transport for ever: past
    // this the jump plays and that track reads silence.
    static constexpr double kJumpCeilingSeconds = 2.0;
    // How far ahead a loop wrap or the next clip is cued. Long enough for one
    // block per track on a slow drive; a cue costs nothing if it comes early.
    static constexpr double kCueAheadSeconds = 1.5;
    static constexpr juce::uint32 kCuePassEveryBlocks = 8;
    // A load waits primeTimeoutMs for each take's first read. A read that only
    // ran late gets this much more, shared by all of them, before the load is
    // published: a slow drive is not a failed take.
    static constexpr int kSlowPrimeGraceMs = 5000;

    SessionPlayer::SessionPlayer()
    {
        formatManager.registerBasicFormats();
        liveClipSet = std::make_unique<ClipSet>();
        publishedClips.store (liveClipSet.get(), std::memory_order_release);
        readerThread.startThread();
    }

    SessionPlayer::~SessionPlayer()
    {
        unload();
        readerThread.stopThread (-1);   // any other timeout kills it mid-read
    }

    void SessionPlayer::prepare (double sr, int block)
    {
        deviceSampleRate = sr;
        blockSize        = block;
        // 2 channels: a stereo file is read in full (L+R) and the wanted
        // channel selected, so the scratch needs room for both.
        scratch.setSize (2, juce::jmax (block, 4096), false, true, true);
    }

    void SessionPlayer::release()
    {
        stop();
    }

    struct SessionPlayer::PreparedLoad
    {
        std::vector<Track> tracks;
        std::map<juce::String, std::unique_ptr<PlaybackReader>> explicitReaders;
        juce::File directory;
        juce::String name;
        double sampleRate = 48000.0;
        juce::int64 length = 0;
        bool complete = true;
        std::vector<int> unopened;   // strips whose take is on disk and would not open
        juce::StringArray clashes;   // "Track 5 has two take files, ...": see loadProblems
    };

    int SessionPlayer::loadSession (const juce::File& directory)
    {
        playing.store (false, std::memory_order_release);
        waitForCallbackDrain();
        auto prepared = prepareSessionLoad (directory, deviceSampleRate, blockSize);
        auto retired = installPreparedSession (std::move (prepared), false);
        return readerCount.load (std::memory_order_acquire);
    }

    std::vector<Clip> SessionPlayer::snapshotExplicitReaderRequests() const
    {
        std::vector<Clip> result;
        const juce::ScopedLock sl (clipsLock);
        for (const auto& list : liveClipSet->tracks)
            if (list != nullptr)
                for (const auto& clip : list->clips)
                    if (clip.audioFile != juce::File()) result.push_back (clip);
        return result;
    }

    SessionPlayer::Prepared SessionPlayer::prepareSessionLoad (const juce::File& sessionDir,
                                                              double playbackRate, int playbackBlock,
                                                              const std::vector<Clip>& explicitReaders)
    {
        auto prepared = std::make_shared<PreparedLoad>();
        prepared->directory = sessionDir;
        prepared->name = sessionDir.getFileName();
        prepared->sampleRate = playbackRate;
        if (! sessionDir.isDirectory()) { prepared->complete = false; return prepared; }
        // Only private value-owned readers are built here. No live player/UI
        // state changes until installPreparedSession on the message thread.
        juce::AudioFormatManager formatManager;
        formatManager.registerBasicFormats();
        // Pro Tools-style: tracks live under <session>/Audio Files/. Older
        // sessions written before the named-folder refactor kept them at
        // the root, so fall back to the root scan when the subfolder is
        // empty / absent.
        // Match every SUPPORTED audio container, not just .wav -- takes can be
        // captured as FLAC or AIFF (user-selectable), and a .wav-only glob left
        // those sessions loading zero tracks (no playback, no VSC, no waveforms).
        // Only the take's OWN files: <stem>.<ext> or <stem>_partXX.<ext>, the
        // stem "Track_NN" or "NN Label" (TakeNames.h). Consolidate renders
        // (<stem>_consolidated_K) live in Audio Files/ but are referenced only
        // by a clip's audioFile -- byIndex would otherwise stitch them onto the
        // take as a phantom continuation, inflating its length / mis-ordering
        // it. A punch sidecar (<stem>.punchbase.<ext>) sorts BEFORE the real
        // <stem>.<ext> and was once concatenated as part 1 of the take; sidecars
        // only survive a crash between the punch stash and the splice, which is
        // exactly the recovery path.
        // The session folder itself is read only for "Track_NN" names: takes
        // lived there before Audio Files existed, and a song kept there
        // ("01 Intro.wav") is not strip 1's take.
        const auto audioFiles = sessionDir.getChildFile ("Audio Files");
        const takenames::StemIndex modern (audioFiles);
        const takenames::StemIndex legacy (sessionDir, takenames::StemIndex::Names::legacyOnly);
        // Prefer Audio Files per track, not per session. Imported/generated
        // media may coexist with older root-level takes and their parts.
        std::map<int, const takenames::StemIndex*> holder;
        for (const int track : legacy.tracksWithTakeAudio()) holder[track] = &legacy;
        for (const int track : modern.tracksWithTakeAudio()) holder[track] = &modern;

        juce::int64 maxLen = 0;
        double      sr     = playbackRate;

        // CRITICAL: place each file at the track index encoded in its
        // FILENAME (Track_NN -> index N-1), NOT at its position in the sorted
        // file list. Strips can be created but never recorded (no file on
        // disk), so load-order indexing would shift every later file onto the
        // wrong strip -- e.g. importing a stereo track into a session whose
        // earlier mono strips were never recorded made the stereo play out of
        // those mono strips and left the real stereo strip silent. Gaps are
        // filled with empty (silent) tracks so player index == strip index.
        struct Pending
        {
            int  index;   // 0-based strip index (L slot for a stereo file)
            std::shared_ptr<PlaybackReader> reader;
            juce::int64 length;
            bool stereo;
        };
        std::vector<Pending> pending;
        int maxIndex = -1;

        // Prime every reader before the session is playable (see below). A
        // first read that timed out is only slow, and STOP's reload used to
        // report a good take "could not be finalized or reopened" for it: those
        // get a second, shared wait at the end. Only a block the disk failed to
        // read makes the load incomplete.
        struct SlowPrime { PlaybackReader* reader; juce::int64 at; int samples; };
        std::vector<SlowPrime> slowPrimes;
        const auto primeFirstRead = [&] (PlaybackReader& reader, juce::int64 at, int samples)
        {
            switch (reader.prime (at, samples, primeTimeoutMs))
            {
                case PlaybackReader::Prime::ready:   break;
                case PlaybackReader::Prime::failed:  prepared->complete = false; break;
                case PlaybackReader::Prime::pending: slowPrimes.push_back ({ &reader, at, samples }); break;
            }
        };

        // Group every file by its track index. Playback order is resolved by
        // findTakeParts' numeric part parsing, never lexicographic filename
        // order (which places part100 before part11).
        for (const auto& [idx, folder] : holder)
        {
            // "Track_04.wav", "04 KiCK.wav", "04 KiCK_part02.wav" -> 4.
            // A hostile or corrupt filename must not size the track vector to
            // millions of entries. The mixer/session schema accepts 256 slots.
            if (idx < 0 || idx > 255) continue;
            // Two takes claim the strip (a Finder copy, a main renamed away from
            // its parts, a Track_NN an older build wrote beside a named take):
            // neither plays, and the load says which files.
            if (folder->clashes (idx))
            {
                prepared->complete = false;
                prepared->unopened.push_back (idx);
                prepared->clashes.add ("Track " + juce::String (idx + 1) + " has " + folder->clash (idx));
                // Still a strip, as one whose take will not open is (below), and
                // a stereo take's right half one more: crash recovery sizes the
                // mixer from the count, and a top strip left out did not come back.
                bool stereo = false;
                for (const auto& f : folder->takeAudio (idx))
                    if (! stereo && idx < 255 && takenames::isMain (takenames::parse (f.getFileName())))
                        if (auto probe = ConcatReader::createUnchecked (formatManager, { f }))
                            stereo = probe->numChannels >= 2;
                maxIndex = juce::jmax (maxIndex, idx + (stereo ? 1 : 0));
                continue;
            }
            juce::File mainFile;
            for (const auto& f : folder->takeAudio (idx))
                if (takenames::isMain (takenames::parse (f.getFileName())))
                { mainFile = f; break; }
            // Parts with no main file (the silence a lead-in owes goes there) or
            // a take that will not open: the strip is silent, and the load is
            // not complete. It used to be skipped without a word. It still
            // counts as a strip: crash recovery sizes the mixer from the count,
            // and a top strip left out did not come back.
            if (! mainFile.existsAsFile())
            {
                prepared->complete = false;
                prepared->unopened.push_back (idx);
                maxIndex = juce::jmax (maxIndex, idx);
                continue;
            }
            auto reader = ConcatReader::createUnchecked (formatManager, findTakeParts (mainFile));
            if (reader == nullptr)
            {
                prepared->complete = false;
                prepared->unopened.push_back (idx);
                maxIndex = juce::jmax (maxIndex, idx);
                continue;
            }
            const double fileSR = reader->sampleRate;
            const bool stereo = reader->numChannels >= 2;
            if (stereo && idx >= 255) continue;
            const auto takeLen = reader->lengthInSamples;

            const auto bufferSamples = (int) (fileSR * kReaderBufferSeconds);
            auto buf = std::make_shared<PlaybackReader> (reader.release(), readerThread, bufferSamples);
            // Prime every track before making the session playable. Without
            // this handshake, the background thread could fill track 1 first
            // and a later track several callbacks afterwards, producing a
            // user-audible staggered start even though all files begin at the
            // same sample. Playback itself remains non-blocking below.
            primeFirstRead (*buf, 0, juce::jmax (1, juce::jmin (playbackBlock, 512)));
            buf->setReadTimeout (0); // non-blocking -- fill silence if not buffered yet

            pending.push_back ({ idx, std::move (buf), takeLen, stereo });
            maxIndex = juce::jmax (maxIndex, idx + (stereo ? 1 : 0));
            maxLen   = juce::jmax (maxLen, takeLen);
            sr       = fileSR;
        }

        prepared->tracks.assign ((std::size_t) (maxIndex + 1), Track{});
        for (auto& p : pending)
        {
            if (p.stereo)
            {
                if (p.index + 1 >= (int) prepared->tracks.size()) continue;
                prepared->tracks[(std::size_t) p.index] = Track { p.reader, p.length, false };
                prepared->tracks[(std::size_t) p.index + 1] = Track { p.reader, p.length, true };
            }
            else prepared->tracks[(std::size_t) p.index] = Track { p.reader, p.length, true };
        }
        prepared->sampleRate = sr;
        prepared->length = maxLen;
        // Explicit cross-track clips must reopen even an unchanged pathname:
        // punch replaces its inode and continuation can add new parts. Build
        // every replacement on this worker, keeping all clip edits as values.
        for (const auto& clip : explicitReaders)
        {
            const auto key = clip.audioFile.getFullPathName();
            if (prepared->explicitReaders.count (key) != 0) continue;
            auto raw = ConcatReader::createUnchecked (formatManager, findTakeParts (clip.audioFile));
            if (! raw)
            {
                prepared->complete = false;
                // Prevent UI clip publication retrying this failed disk open.
                // The null marker is discarded after publication, so later
                // explicit edits/reloads can retry recovered media normally.
                prepared->explicitReaders.emplace (key, nullptr);
                continue;
            }
            const auto bufferSamples = (int) (raw->sampleRate * kReaderBufferSeconds);
            auto buffered = std::make_unique<PlaybackReader> (
                raw.release(), readerThread, bufferSamples);
            primeFirstRead (*buffered, juce::jmax ((juce::int64) 0, clip.fileStartSamples), 512);
            buffered->setReadTimeout (0);
            prepared->explicitReaders.emplace (key, std::move (buffered));
        }

        // The late ones: one shared wait, then only a failed block counts.
        const auto graceEnds = juce::Time::getMillisecondCounter() + (juce::uint32) kSlowPrimeGraceMs;
        for (const auto& slow : slowPrimes)
        {
            const auto now = juce::Time::getMillisecondCounter();
            const int left = now < graceEnds ? (int) (graceEnds - now) : 0;
            if (slow.reader->prime (slow.at, slow.samples, left) == PlaybackReader::Prime::failed)
                prepared->complete = false;
        }
        return prepared;
    }

    bool SessionPlayer::preparedLoadComplete (const Prepared& prepared)
    { return prepared != nullptr && prepared->complete; }

    void SessionPlayer::finishPreparedClipPublication()
    {
        // Only empty entries go: every list resolved them to no reader already.
        const juce::ScopedLock sl (clipsLock);
        for (auto it = extraReaders.begin(); it != extraReaders.end();)
            if (! it->second) it = extraReaders.erase (it); else ++it;
    }

    SessionPlayer::Prepared SessionPlayer::installPreparedSession (Prepared prepared, bool preserveClipState)
    {
        jassert (prepared != nullptr);
        if (! prepared) return {};
        playing.store (false, std::memory_order_release);
        auto retired = std::make_shared<PreparedLoad>();
        std::vector<juce::int64> lengths;   // built before the render's lock is taken
        lengths.reserve (prepared->tracks.size());
        for (const auto& t : prepared->tracks) lengths.push_back (t.length);
        FreedSets freed;   // destroyed after the locks are released
        {
            const juce::ScopedLock cl (clipsLock);
            // The lists kept (or none), resolved against the new readers, all
            // built before the render's lock is taken.
            auto next = std::make_unique<ClipSet>();
            if (preserveClipState && sessionDir == prepared->directory)
                for (const auto& list : liveClipSet->tracks)
                    next->tracks.push_back (list != nullptr ? resolveClips (list->clips, prepared->explicitReaders)
                                                            : nullptr);
            for (int i = 0; i < kMaxAuthoritativeTracks; ++i)
                authoritativeFlags[(size_t) i].store (next->listFor (i) != nullptr ? 1 : 0, std::memory_order_release);
            {
                const juce::ScopedLock sl (tracksLock);
                retired->tracks.swap (tracks);
                tracks.swap (prepared->tracks);
                readerCount.store ((int) tracks.size(), std::memory_order_release);
                // No render runs while this lock is held, and the next one
                // enters the new set: every older set, and the old readers
                // they point at, is out of use from here.
                publishedClips.store (next.get(), std::memory_order_seq_cst);
                const juce::ScopedLock info (infoLock);
                unopenedTracks.swap (prepared->unopened);
                clashText.swapWith (prepared->clashes);
                trackLengths.swap (lengths);
            }
            freed.push_back (std::move (liveClipSet));
            for (auto& set : retiredClipSets) freed.push_back (std::move (set));
            retiredClipSets.clear();
            liveClipSet = std::move (next);
            retired->explicitReaders.swap (extraReaders);
            extraReaders.swap (prepared->explicitReaders);
        }
        sessionDir = prepared->directory;
        sessionName = prepared->name;
        fileSampleRate = prepared->sampleRate;
        totalLength.store (prepared->length, std::memory_order_release);
        position.store (0, std::memory_order_release);
        // Loaded means there is audio to play: a strip whose take would not
        // open counts as a strip, not as audio.
        bool anyReader = false;
        {
            const juce::ScopedLock sl (tracksLock);
            for (const auto& t : tracks) anyReader = anyReader || t.reader != nullptr;
        }
        loaded.store (anyReader, std::memory_order_release);
        // Caller owns retirement: asynchronous STOP destroys these on its
        // worker, before the readerThread/engine can be destroyed.
        return retired;
    }

    void SessionPlayer::unload()
    {
        playing.store (false, std::memory_order_release);
        waitForCallbackDrain();

        // Destroyed after the locks are released: a reader's teardown waits
        // for its read thread.
        FreedSets freed;
        ReaderMap oldReaders;
        std::vector<Track> oldTracks;
        {
            const juce::ScopedLock cl (clipsLock);
            // Clear ALL clip state, not just the cross-track readers -- otherwise
            // a new/empty session inherits the previous session's clips and draws
            // its audio on a freshly-added channel.
            auto empty = std::make_unique<ClipSet>();
            for (auto& f : authoritativeFlags) f.store (0, std::memory_order_release);
            {
                const juce::ScopedLock sl (tracksLock);
                oldTracks.swap (tracks);
                readerCount.store (0, std::memory_order_release);
                publishedClips.store (empty.get(), std::memory_order_seq_cst);   // no render runs meanwhile
                const juce::ScopedLock info (infoLock);
                unopenedTracks.clear();
                clashText.clear();
                trackLengths.clear();
            }
            freed.push_back (std::move (liveClipSet));
            for (auto& set : retiredClipSets) freed.push_back (std::move (set));
            retiredClipSets.clear();
            liveClipSet = std::move (empty);
            oldReaders.swap (extraReaders);
        }
        loaded     .store (false, std::memory_order_release);
        sessionName.clear();
        sessionDir = juce::File();
        totalLength.store (0, std::memory_order_release);
        position   .store (0, std::memory_order_release);
    }

    void SessionPlayer::waitForCallbackDrain() noexcept
    {
        // Called on the message/background thread AFTER playing has been
        // cleared, BEFORE loaded is cleared and the readers are freed. If
        // nothing was loaded there are no readers for an in-flight callback to
        // touch, so there's nothing to drain -- return at once (this also keeps
        // no-device teardown instant).
        if (! loaded.load (std::memory_order_acquire)) return;

        // processBlock bumps callbackGeneration once per block at its very top
        // (before it reads `tracks`), so once the counter has advanced by >=2
        // any block that was in-flight when we cleared `playing` has certainly
        // completed and it's safe to free the readers. Short 1 ms naps keep it
        // responsive; the ceiling guards a stopped device that never advances
        // the counter (fall through after kDrainCeilingMs).
        const juce::uint32 start = callbackGeneration.load (std::memory_order_acquire);
        const auto waitStarted = juce::Time::getMillisecondCounter();
        for (;;)
        {
            if ((juce::uint32) (callbackGeneration.load (std::memory_order_acquire) - start) >= 2)
                return;
            if ((juce::uint32) (juce::Time::getMillisecondCounter() - waitStarted)
                    >= (juce::uint32) kDrainCeilingMs)
                return;
            juce::Thread::sleep (1);
        }
    }

    void SessionPlayer::start()
    {
        if (loaded.load (std::memory_order_acquire))
            playing.store (true, std::memory_order_release);
    }

    void SessionPlayer::stop()
    {
        playing.store (false, std::memory_order_release);
    }

    void SessionPlayer::rewind()
    {
        setPositionSamples (0);
    }

    void SessionPlayer::setPositionSamples (juce::int64 s)
    {
        if (isSeekLocked()) return;
        const auto total = totalLength.load (std::memory_order_relaxed);
        position.store (juce::jlimit<juce::int64> (0, total, s), std::memory_order_release);
    }

    bool SessionPlayer::hasAudioAhead() const noexcept
    {
        if (! loaded.load (std::memory_order_acquire)) return false;
        const auto total = totalLength.load (std::memory_order_relaxed);
        if (position.load (std::memory_order_relaxed) < total) return true;
        return activeLoopSpan (total).active();
    }

    SessionPlayer::LoopSpan SessionPlayer::activeLoopSpan (juce::int64 total) const noexcept
    {
        if (! loopEnabled.load (std::memory_order_relaxed)
            || seekLocked.load (std::memory_order_relaxed))
            return {};
        const auto s = loopStart.load (std::memory_order_relaxed);
        const auto e = loopEnd.load (std::memory_order_relaxed);
        if (s < 0 || e <= s) return { 0, total };
        // A region may run past the session end (e.g. the default 2 s loop
        // dropped near the take end): wrap at whichever comes first instead of
        // reaching the end and stopping.
        return { s, juce::jmin (e, total) };
    }

    void SessionPlayer::setLoopRegion (juce::int64 s, juce::int64 e) noexcept
    {
        if (e <= s) { clearLoopRegion(); return; }
        rangeArmed.store (false, std::memory_order_release);
        loopStart.store (s, std::memory_order_release);
        loopEnd  .store (e, std::memory_order_release);
    }

    void SessionPlayer::selectRange (juce::int64 s, juce::int64 e) noexcept
    {
        setLoopRegion (s, e);
        rangeArmed.store (hasLoopRegion(), std::memory_order_release);
    }

    void SessionPlayer::clearLoopRegion() noexcept
    {
        rangeArmed.store (false, std::memory_order_release);
        loopStart.store (-1, std::memory_order_release);
        loopEnd  .store (-1, std::memory_order_release);
    }

    bool SessionPlayer::hasLoopRegion() const noexcept
    {
        const auto s = loopStart.load (std::memory_order_relaxed);
        const auto e = loopEnd  .load (std::memory_order_relaxed);
        return s >= 0 && e > s;
    }

    bool SessionPlayer::isRangeArmed() const noexcept
    {
        return rangeArmed.load (std::memory_order_acquire) && hasLoopRegion();
    }

    std::shared_ptr<const SessionPlayer::TrackClips> SessionPlayer::resolveClips (std::vector<Clip> clips,
                                                                                  const ReaderMap& readers)
    {
        auto list = std::make_shared<TrackClips>();
        list->sources.reserve (clips.size());
        for (const auto& c : clips)
        {
            ClipSource source;
            if (c.audioFile != juce::File())
            {
                source.ownTake = false;
                const auto it = readers.find (c.audioFile.getFullPathName());
                source.reader = it != readers.end() ? it->second.get() : nullptr;
            }
            list->sources.push_back (source);
        }
        list->clips = std::move (clips);
        return list;
    }

    bool SessionPlayer::resolvedAgainst (const TrackClips& list, const ReaderMap& readers)
    {
        for (size_t k = 0; k < list.clips.size(); ++k)
        {
            if (list.sources[k].ownTake) continue;
            const auto it = readers.find (list.clips[k].audioFile.getFullPathName());
            if ((it != readers.end() ? it->second.get() : nullptr) != list.sources[k].reader) return false;
        }
        return true;
    }

    PlaybackReader* SessionPlayer::readerFor (const TrackClips& list, size_t clip, const Track& t) noexcept
    {
        const auto& source = list.sources[clip];
        return source.ownTake ? t.reader.get() : source.reader;
    }

    void SessionPlayer::publishClips (std::vector<std::shared_ptr<const TrackClips>> lists,
                                      std::vector<std::unique_ptr<PlaybackReader>> dropped, FreedSets& freed)
    {
        // A list resolved before a reader for its file opened (another track's
        // edit, a reload) is resolved again: the render looks nothing up by name.
        for (auto& list : lists)
            if (list != nullptr && ! resolvedAgainst (*list, extraReaders))
                list = resolveClips (list->clips, extraReaders);
        auto next = std::make_unique<ClipSet>();
        next->tracks = std::move (lists);
        publishedClips.store (next.get(), std::memory_order_seq_cst);
        for (int i = 0; i < kMaxAuthoritativeTracks; ++i)
            authoritativeFlags[(size_t) i].store (next->listFor (i) != nullptr ? 1 : 0, std::memory_order_release);
        jassert (liveClipSet != nullptr);
        if (liveClipSet == nullptr) liveClipSet = std::make_unique<ClipSet>();   // nothing pointed at `dropped`
        liveClipSet->droppedReaders = std::move (dropped);
        retiredClipSets.push_back (std::move (liveClipSet));
        liveClipSet = std::move (next);
        reclaimClipSets (freed);
    }

    void SessionPlayer::reclaimClipSets (FreedSets& freed)
    {
        // Oldest first, and never the set the render is on or any after it: a
        // reader a set dropped is pointed at by every set before it too. A set
        // once replaced is never entered again (enterClipSet re-checks the
        // published one after marking), so a set seen unmarked here is free.
        size_t done = 0;
        while (done < retiredClipSets.size()
               && clipsInUse.load (std::memory_order_seq_cst) != retiredClipSets[done].get())
            ++done;
        for (size_t i = 0; i < done; ++i) freed.push_back (std::move (retiredClipSets[i]));
        retiredClipSets.erase (retiredClipSets.begin(), retiredClipSets.begin() + (std::ptrdiff_t) done);
    }

    const SessionPlayer::ClipSet* SessionPlayer::enterClipSet() noexcept
    {
        // Mark the set, then check it is still the published one: an edit that
        // replaced it meanwhile either sees the mark and keeps it, or is seen
        // here and the published one is taken instead. An edit publishes at
        // most every few microseconds, so this settles at once.
        for (int tries = 0; tries < 16; ++tries)
        {
            const auto* set = publishedClips.load (std::memory_order_seq_cst);
            clipsInUse.store (set, std::memory_order_seq_cst);
            if (publishedClips.load (std::memory_order_seq_cst) == set) return set;
        }
        clipsInUse.store (nullptr, std::memory_order_release);
        return nullptr;
    }

    void SessionPlayer::setTrackClips (int trackIdx, std::vector<Clip> clips)
    {
        if (trackIdx < 0 || trackIdx >= kMaxAuthoritativeTracks) return;

        // Build readers for any clip that references a file other than its
        // track's own -- OUTSIDE the lock, since opening a file is slow.
        ReaderMap built;
        std::set<juce::String> queued;
        for (const auto& c : clips)
        {
            if (c.audioFile == juce::File()) continue;
            const auto key = c.audioFile.getFullPathName();
            if (! queued.insert (key).second) continue;
            {
                const juce::ScopedLock sl (clipsLock);
                if (extraReaders.find (key) != extraReaders.end()) continue;
            }
            if (auto raw = ConcatReader::createUnchecked (formatManager, findTakeParts (c.audioFile)))
            {
                const auto bufSamples = (int) (raw->sampleRate * kReaderBufferSeconds);
                auto br = std::make_unique<PlaybackReader> (raw.release(), readerThread, bufSamples);
                // Publish a usable reader, not one whose first callback must
                // emit silence while the background thread starts filling it.
                juce::AudioBuffer<float> prime (2, 512);
                br->setReadTimeout (1000);
                br->read (&prime, 0, 512, juce::jmax ((juce::int64) 0, c.fileStartSamples), true, true);
                br->setReadTimeout (0);
                built.emplace (key, std::move (br));
            }
        }

        // Everything this edit lets go of is destroyed after the locks are
        // released, on this thread: sets the render has left (and the readers
        // they dropped), a reader another edit opened first, a replaced track
        // table. Tearing down a PlaybackReader unregisters it from the read
        // thread, which is too slow to hold any lock for.
        FreedSets freed;
        std::vector<Track> replacedTracks;
        {
            const juce::ScopedLock cl (clipsLock);
            if (trackIdx >= (int) tracks.size())
            {
                // A clip on a strip past the last take (a cross-track paste onto
                // a strip never recorded). The bigger table is built here; only
                // the swap happens under the render's lock.
                std::vector<Track> grown (tracks);
                grown.resize ((size_t) trackIdx + 1);
                {
                    const juce::ScopedLock info (infoLock);
                    trackLengths.resize (grown.size(), 0);
                }
                {
                    const juce::ScopedLock tl (tracksLock);
                    tracks.swap (grown);
                    readerCount.store ((int) tracks.size(), std::memory_order_release);
                }
                replacedTracks = std::move (grown);
            }
            extraReaders.merge (built);   // one another edit opened meanwhile stays in `built`

            auto lists = liveClipSet->tracks;   // the other tracks' lists are shared, not copied
            if (trackIdx >= (int) lists.size()) lists.resize ((size_t) trackIdx + 1);
            lists[(size_t) trackIdx] = resolveClips (std::move (clips), extraReaders);   // explicit list, even if empty

            // Prune cross-track readers nothing references across ANY
            // track -- otherwise every consolidate / cross-track paste
            // leaks a buffered reader + file handle until session close.
            std::set<juce::String> wanted;
            for (const auto& list : lists)
                if (list != nullptr)
                    for (size_t k = 0; k < list->clips.size(); ++k)
                        if (! list->sources[k].ownTake) wanted.insert (list->clips[k].audioFile.getFullPathName());
            std::vector<std::unique_ptr<PlaybackReader>> dropped;
            for (auto it = extraReaders.begin(); it != extraReaders.end();)
            {
                if (wanted.count (it->first) != 0) { ++it; continue; }
                dropped.push_back (std::move (it->second));
                it = extraReaders.erase (it);
            }

            // A track with a clip list is as long as its clips say, however
            // much file sits behind them: a cropped show must not keep the
            // whole take's length.
            juce::int64 extent = 0, media = 0;
            for (size_t i = 0; i < tracks.size(); ++i)
            {
                media = juce::jmax (media, tracks[i].length);
                if (i >= lists.size() || lists[i] == nullptr)
                    extent = juce::jmax (extent, tracks[i].length);
            }
            for (const auto& list : lists)
                if (list != nullptr)
                    for (const auto& c : list->clips)
                        extent = juce::jmax (extent, c.timelineStartSamples + c.fileLengthSamples);
            if (extent <= 0) extent = media;   // nothing arranged: still a session

            publishClips (std::move (lists), std::move (dropped), freed);
            totalLength.store (extent, std::memory_order_release);
            loaded.store (extent > 0, std::memory_order_release);
            if (position.load (std::memory_order_acquire) > extent)
                position.store (extent, std::memory_order_release);
        }
    }

    void SessionPlayer::clearAllClips()
    {
        FreedSets freed;   // destroyed after the lock is released
        const juce::ScopedLock sl (clipsLock);
        publishClips ({}, {}, freed);
    }

    void SessionPlayer::processBlock (float* const* outputs, int numOutputs, int numSamples) noexcept
    {
        for (int ch = 0; ch < numOutputs; ++ch)
            if (outputs[ch] != nullptr) juce::FloatVectorOperations::clear (outputs[ch], numSamples);
        int done = 0;
        while (done < numSamples)
        {
            int count = numSamples - done;
            const auto loop = activeLoopSpan (totalLength.load());   // same wrap point as renderBlock
            if (loop.active())
            {
                const auto pos = position.load();
                const auto remaining = loop.end - (pos >= loop.end ? loop.begin : pos);
                count = (int) juce::jmin ((juce::int64) count, juce::jmax ((juce::int64) 1, remaining));
            }
            float* shifted[kMaxAuthoritativeTracks] {};
            const int channels = juce::jmin (numOutputs, kMaxAuthoritativeTracks);
            for (int ch = 0; ch < channels; ++ch)
                shifted[ch] = outputs[ch] != nullptr ? outputs[ch] + done : nullptr;
            renderBlock (shifted, channels, count);
            done += count;
        }
    }

    void SessionPlayer::renderBlock (float* const* outputs, int numOutputs, int numSamples) noexcept
    {
        // Bump the generation FIRST (even on the early-out below) so the
        // load/unload drain handshake advances every block the device runs.
        callbackGeneration.fetch_add (1, std::memory_order_acq_rel);

        const juce::ScopedTryLock trackGuard (tracksLock);
        if (! trackGuard.isLocked() || ! playing.load (std::memory_order_acquire))
        {
            nextRenderPosition = -1;
            return;
        }

        const auto numTracks = readerCount.load (std::memory_order_acquire);
        if (numTracks == 0) return;

        juce::int64       startPos = position.load (std::memory_order_acquire);
        const juce::int64 total    = totalLength.load (std::memory_order_relaxed);

        // Loop playback only when the ⟲ loop-play toggle is on, so selecting
        // a range for editing doesn't force play to loop.
        const auto        loop    = activeLoopSpan (total);
        const juce::int64 lStart  = loop.begin;
        const juce::int64 lEnd    = loop.end;
        const bool        looping = loop.active();

        if (looping && startPos >= lEnd)
        {
            // Compare-and-swap: a locate that landed after the load above
            // wins; this block stays silent and the next one plays from it.
            if (! position.compare_exchange_strong (startPos, lStart, std::memory_order_acq_rel))
                return;
            startPos = lStart;
        }

        if (startPos >= total)
        {
            playing.store (false, std::memory_order_release);
            return;
        }

        juce::int64 cap = total - startPos;
        if (looping) cap = juce::jmin (cap, lEnd - startPos);
        const int playableThisBlock = (int) juce::jmin ((juce::int64) numSamples, cap);
        const int n                 = juce::jmin (numOutputs, numTracks);

        if (scratch.getNumSamples() < playableThisBlock)
            scratch.setSize (2, playableThisBlock, false, false, true);

        // The clip lists: the published set, marked in use until this block
        // returns. No lock: an edit publishing a new set meanwhile never makes
        // this block wait or fail, and frees this set only after it.
        const auto* clipSet = enterClipSet();
        const juce::ScopeGuard leaveClipSet { [this] { clipsInUse.store (nullptr, std::memory_order_release); } };

        // Anything but a straight continuation is a jump. Hold it until every
        // track has the target, so they all enter on the same sample. The
        // position stands still meanwhile and the block stays silent. A punch
        // never waits: its capture clock runs from the first block, and a
        // playhead that paused would put the take late against the old audio.
        if (startPos != nextRenderPosition && startPos != heldJump)
        {
            heldJump = startPos;
            heldJumpSamples = 0;
        }
        if (heldJump >= 0 && ! isSeekLocked())
        {
            // The whole first block, where the buffer is larger than the window.
            const auto window = juce::jmax (kJumpReadySamples, (juce::int64) playableThisBlock);
            const bool ready = clipSet != nullptr && prepareJump (*clipSet, startPos, window, n);
            if (! ready && heldJumpSamples < (juce::int64) (deviceSampleRate * kJumpCeilingSeconds))
            {
                heldJumpSamples += numSamples;
                return;
            }
        }
        const bool firstBlockAfterJump = heldJump >= 0;
        heldJump = -1;

        // Every 8 blocks, and on the first block played from a jump's target:
        // on the 8-block phase alone that pass came up to 7 blocks late, and
        // with a buffer over 2048 a clip starting past the window held above
        // had started by then, so its first block played silent. The phase
        // itself is left alone: a loop shorter than 8 blocks still gets its
        // wrap cued after the loop start's own reads, which release it.
        if (clipSet != nullptr && (++cuePassCounter % kCuePassEveryBlocks == 0 || firstBlockAfterJump))
        {
            const auto blockEnd = startPos + playableThisBlock;
            const auto ahead = (juce::int64) (deviceSampleRate * kCueAheadSeconds);
            // Nothing from the loop end on plays before the wrap; everything
            // before it does, the wrap included.
            const auto horizon = looping ? juce::jmin (blockEnd + ahead, lEnd - 1) : blockEnd + ahead;
            cueUpcoming (*clipSet, blockEnd, horizon,
                         looping && lEnd - blockEnd <= ahead ? lStart : (juce::int64) -1, n);
        }

        for (int i = 0; i < n; ++i)
        {
            float* out = outputs[i];
            if (out == nullptr) continue;

            auto& t = tracks[(std::size_t) i];

            // Resolve the authoritative clip list FIRST. A clip-authoritative
            // track can legitimately place audio PAST its own file length (a
            // clip dragged there, or a cross-track clip on a never-recorded
            // strip that reads a different file), so the whole-file
            // reader/length short-circuit below must NOT pre-silence it --
            // doing so made the live monitor go silent exactly where the
            // offline bounce still rendered the clip (monitor != render).
            // Authoritative list -- honour it even when empty (every clip
            // deleted => the track is silent, not whole-file).
            const TrackClips* clips = clipSet != nullptr ? clipSet->listFor (i) : nullptr;

            // Legacy whole-file path with nothing to play here -> silence.
            // Applies ONLY when there is no authoritative clip list; the clip
            // path renders its own spans and zero-fills past-EOF reads.
            if (clips == nullptr && (t.reader == nullptr || startPos >= t.length))
            {
                juce::FloatVectorOperations::clear (out, numSamples);
                continue;
            }

            if (clips != nullptr)
            {
                juce::FloatVectorOperations::clear (out, numSamples);
                for (size_t k = 0; k < clips->clips.size(); ++k)
                {
                    const auto& c = clips->clips[k];
                    if (c.muted) continue;   // muted clips render silence
                    const auto clipEndTL = c.timelineStartSamples + c.fileLengthSamples;
                    // Overlap of [startPos, startPos+playableThisBlock)
                    // with [c.timelineStartSamples, clipEndTL).
                    const juce::int64 ovStartTL = juce::jmax (startPos, c.timelineStartSamples);
                    const juce::int64 ovEndTL   = juce::jmin (startPos + playableThisBlock, clipEndTL);
                    if (ovEndTL <= ovStartTL) continue;
                    const int outOffset  = (int) (ovStartTL - startPos);
                    const int spanLen    = (int) (ovEndTL  - ovStartTL);
                    const juce::int64 fileReadStart =
                        c.fileStartSamples + (ovStartTL - c.timelineStartSamples);

                    if (scratch.getNumSamples() < spanLen)
                        scratch.setSize (2, spanLen, false, false, true);
                    scratch.clear (0, spanLen);   // both channels
                    // Cross-track clips read from their own file's reader
                    // (resolved when the list was published); clips with no
                    // audioFile use the track's default reader. Missing
                    // explicit media reads nothing: it must never substitute
                    // the own take. A stereo file is read in full; readChan
                    // picks the L (0) or R (1) half for THIS logical track.
                    juce::AudioFormatReader* rd = readerFor (*clips, k, t);
                    const int readChan = clips->sources[k].ownTake ? (t.useRight ? 1 : 0)
                                                                   : juce::jlimit (0, 1, c.sourceChannel);
                    if (rd != nullptr)
                        rd->read (&scratch, 0, spanLen, fileReadStart, true, true);

                    // Apply linear fade envelopes (if any). The clip-relative
                    // offset of this span's first sample is (ovStartTL -
                    // c.timelineStartSamples); we walk from there.
                    auto* src = scratch.getReadPointer (readChan);
                    auto* dst = out + outOffset;
                    const juce::int64 spanOffsetInClip = ovStartTL - c.timelineStartSamples;
                    const juce::int64 fIn  = c.fadeInSamples;
                    const juce::int64 fOut = c.fadeOutSamples;
                    const float clipGain = juce::Decibels::decibelsToGain (c.gainDb, -60.0f);
                    // ACCUMULATE into dst (out was cleared once before the clip
                    // loop). For non-overlapping clips the destination span is
                    // silent so += is identical to =, leaving normal playback
                    // unchanged; where clips OVERLAP this sums them, matching
                    // the offline bounce (AudioEngineClips.cpp: d[i] += s[i]*g)
                    // so monitor == render.
                    if (fIn == 0 && fOut == 0)
                    {
                        if (std::abs (clipGain - 1.0f) < 0.001f)
                        {
                            juce::FloatVectorOperations::add (dst, src, spanLen);
                        }
                        else
                        {
                            juce::FloatVectorOperations::addWithMultiply (dst, src, clipGain, spanLen);
                        }
                    }
                    else
                    {
                        // clipFadeGain is shared with the offline renders
                        // (ClipModel.h), so monitor == render here too.
                        for (int i = 0; i < spanLen; ++i)
                            dst[i] += src[i] * (clipGain * clipFadeGain (c, spanOffsetInClip + i));
                    }
                }
                if (playableThisBlock < numSamples)
                    juce::FloatVectorOperations::clear (out + playableThisBlock,
                                                        numSamples - playableThisBlock);
                continue;
            }

            // No clip list resolved above. If this block got no clip set at
            // all (enterClipSet gave up) and the track is clip-authoritative,
            // render SILENCE for this block instead of the legacy whole-file
            // path, or a track the engineer has arranged into clips (or
            // emptied) would leak its full underlying take. Genuinely non-clip
            // tracks (flag 0) still fall through.
            if (clipSet == nullptr && i < kMaxAuthoritativeTracks
                && authoritativeFlags[(size_t) i].load (std::memory_order_acquire))
            {
                juce::FloatVectorOperations::clear (out, numSamples);
                continue;
            }

            // Legacy whole-file path. For a stereo file both channels are
            // read; useRight selects which half routes to this track's out.
            const int avail = (int) juce::jmin ((juce::int64) playableThisBlock, t.length - startPos);

            scratch.clear (0, avail);   // both channels
            t.reader->read (&scratch, 0, avail, startPos, true, true);

            juce::FloatVectorOperations::copy (out, scratch.getReadPointer (t.useRight ? 1 : 0), avail);
            if (avail < numSamples)
                juce::FloatVectorOperations::clear (out + avail, numSamples - avail);
        }

        // Silence outputs beyond loaded tracks
        for (int i = n; i < numOutputs; ++i)
            if (outputs[i] != nullptr)
                juce::FloatVectorOperations::clear (outputs[i], numSamples);

        // Advance only from where this block started. A locate (ruler click,
        // marker, go-to-start, chase re-seek, StopAll's rewind) that the
        // message thread stored while this block rendered must survive; a
        // plain store here overwrote it with the old position + n.
        juce::int64 expected = startPos;
        nextRenderPosition = startPos + playableThisBlock;
        position.compare_exchange_strong (expected, nextRenderPosition, std::memory_order_acq_rel);
    }

    bool SessionPlayer::prepareJump (const ClipSet& set, juce::int64 pos, juce::int64 span, int numTracks) noexcept
    {
        bool ready = true;
        const auto ask = [&ready] (PlaybackReader* reader, juce::int64 filePos, juce::int64 length)
        {
            if (reader == nullptr) return;
            reader->prepareAt (filePos);
            ready = reader->isBuffered (filePos, length) && ready;
        };
        for (int i = 0; i < numTracks; ++i)
        {
            const auto& t = tracks[(size_t) i];
            if (const auto* list = set.listFor (i))
            {
                for (size_t k = 0; k < list->clips.size(); ++k)
                {
                    const auto& c = list->clips[k];
                    if (c.muted) continue;
                    const auto from = juce::jmax (pos, c.timelineStartSamples);
                    const auto to   = juce::jmin (pos + span, c.timelineStartSamples + c.fileLengthSamples);
                    if (to > from)
                        ask (readerFor (*list, k, t), c.fileStartSamples + (from - c.timelineStartSamples), to - from);
                }
            }
            else if (pos < t.length)
            {
                ask (t.reader.get(), pos, juce::jmin (span, t.length - pos));
            }
        }
        return ready;
    }

    void SessionPlayer::cueUpcoming (const ClipSet& set, juce::int64 blockEnd, juce::int64 horizon,
                                     juce::int64 wrapTarget, int numTracks) noexcept
    {
        for (int i = 0; i < numTracks; ++i)
        {
            const auto& t = tracks[(size_t) i];
            const auto* list = set.listFor (i);
            if (list == nullptr)
            {
                if (wrapTarget >= 0 && t.reader != nullptr) t.reader->cue (wrapTarget, PlaybackReader::kLoopWrapCue);
                continue;
            }

            // The wrap: every clip the jump to the loop start waits for (the
            // window prepareJump checks) is cued, not only the one the loop
            // start sits in. A clip starting a few thousand samples into the
            // loop held every pass silent until its first block came off the
            // disk. A reader keeps two wrap places: the clip the loop starts in
            // and one more of the same file just after it (a moved or trimmed
            // clip). A place another cue already holds takes no slot.
            if (wrapTarget >= 0)
            {
                struct Cued { PlaybackReader* reader; juce::int64 at; };
                std::array<Cued, 8> cued {};
                int numCued = 0;
                // The window the jump holds for: the whole first block, where
                // the buffer is larger.
                const auto windowEnd = wrapTarget + juce::jmax (kJumpReadySamples, (juce::int64) blockSize);
                for (size_t k = 0; k < list->clips.size() && numCued < (int) cued.size(); ++k)
                {
                    const auto& c = list->clips[k];
                    if (c.muted) continue;
                    const auto from = juce::jmax (wrapTarget, c.timelineStartSamples);
                    const auto to   = juce::jmin (windowEnd, c.timelineStartSamples + c.fileLengthSamples);
                    auto* reader = to > from ? readerFor (*list, k, t) : nullptr;
                    if (reader == nullptr) continue;
                    const auto at = c.fileStartSamples + (from - c.timelineStartSamples);
                    int sameReader = 0;
                    bool held = false;
                    for (int j = 0; j < numCued && ! held; ++j)
                        if (cued[(size_t) j].reader == reader)
                        {
                            ++sameReader;
                            held = PlaybackReader::cueHolds (cued[(size_t) j].at, at, to - from);
                        }
                    if (held || sameReader >= 2) continue;
                    reader->cue (at, sameReader == 0 ? PlaybackReader::kLoopWrapCue
                                                     : PlaybackReader::kLoopWrapSecondCue);
                    cued[(size_t) numCued++] = { reader, at };
                }
            }

            // The next clip before the horizon (the caller stops it at the loop
            // end) has a slot of its own: a clip starting just before the loop
            // end plays before the wrap, and on one slot the wrap's cue
            // replaced it every pass.
            const Clip* next = nullptr;
            size_t nextIndex = 0;
            for (size_t k = 0; k < list->clips.size(); ++k)
            {
                const auto& c = list->clips[k];
                if (c.muted) continue;
                if (c.timelineStartSamples > blockEnd && c.timelineStartSamples <= horizon
                    && (next == nullptr || c.timelineStartSamples < next->timelineStartSamples))
                {
                    next = &c;
                    nextIndex = k;
                }
            }
            if (next != nullptr)
                if (auto* reader = readerFor (*list, nextIndex, t))
                    reader->cue (next->fileStartSamples, PlaybackReader::kNextClipCue);
        }
    }
}
