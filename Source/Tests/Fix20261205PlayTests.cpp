// Playback and clip-engine fixes from the 2026-12-04 audit. Each test holds a
// promise the engineer hears or sees: a FLAC session whose drive dies goes
// silent and the app still answers, a paste replaces what lay under it instead
// of playing on top of it, a clip just after a jump plays from its first
// sample at any buffer size, a top strip two takes claim still comes back, and
// a FLAC take over 2 GiB draws where it is.

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include "../Audio/AudioEngine.h"
#include "../Audio/CheckedAudioReader.h"
#include "../Audio/ScanInput.h"
#include "../Audio/SessionPlayer.h"
#include "../Audio/UncachedFileInput.h"
#include "../UI/EditPage.h"
#include "../UI/MainComponent.h"

#include <CoreFoundation/CoreFoundation.h>
#include <atomic>
#include <cmath>
#include <fcntl.h>
#include <functional>
#include <memory>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

namespace zynforge
{
    class Fix20261205PlayTests final : public juce::UnitTest
    {
    public:
        Fix20261205PlayTests() : juce::UnitTest ("Fixes 2026-12-05 play", "zynforge") {}

        static constexpr int kRate = 48000;

        struct Folder
        {
            juce::File dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                 .getChildFile ("zf-play1205-" + juce::Uuid().toString());
            Folder() { dir.getChildFile ("Audio Files").createDirectory(); }
            ~Folder() { dir.deleteRecursively(); }
            juce::File audio (const juce::String& name) const
            { return dir.getChildFile ("Audio Files").getChildFile (name); }
        };

        static bool writeWav (const juce::File& file, juce::int64 samples, int channels, float value)
        {
            file.getParentDirectory().createDirectory();
            file.deleteFile();
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (
                file.createOutputStream().release(), (double) kRate, (unsigned) channels, 24, {}, 0));
            if (writer == nullptr) return false;
            constexpr int chunk = 32768;
            juce::AudioBuffer<float> data (channels, chunk);
            for (int c = 0; c < channels; ++c)
                for (int i = 0; i < chunk; ++i) data.setSample (c, i, value);
            for (juce::int64 at = 0; at < samples; at += chunk)
                if (! writer->writeFromAudioSampleBuffer (data, 0, (int) juce::jmin ((juce::int64) chunk, samples - at)))
                    return false;
            return true;
        }

        // Mono 24-bit FLAC of noise: it does not compress, so a read far into
        // it has to go back to the file.
        static bool writeNoiseFlac (const juce::File& file, juce::int64 samples)
        {
            file.getParentDirectory().createDirectory();
            file.deleteFile();
            juce::FlacAudioFormat flac;
            std::unique_ptr<juce::AudioFormatWriter> writer (flac.createWriterFor (
                file.createOutputStream().release(), (double) kRate, 1, 24, {}, 0));
            if (writer == nullptr) return false;
            juce::Random random (1205);
            constexpr int chunk = 32768;
            juce::AudioBuffer<float> data (1, chunk);
            for (juce::int64 at = 0; at < samples; at += chunk)
            {
                for (int i = 0; i < chunk; ++i) data.setSample (0, i, 0.5f * (random.nextFloat() * 2.0f - 1.0f));
                if (! writer->writeFromAudioSampleBuffer (data, 0, (int) juce::jmin ((juce::int64) chunk, samples - at)))
                    return false;
            }
            return true;
        }

        // A drive that died under an open file: every descriptor this process
        // holds on `file` now fails read(2) (EBADF), while fstat still answers
        // with the size it had. Returns how many descriptors were broken.
        static int breakReadsOf (const juce::File& file)
        {
            struct stat target {};
            if (::stat (file.getFullPathName().toRawUTF8(), &target) != 0) return 0;
            int broken = 0;
            const int limit = ::getdtablesize();
            for (int fd = 0; fd < limit; ++fd)
            {
                struct stat info {};
                if (::fstat (fd, &info) != 0 || info.st_dev != target.st_dev || info.st_ino != target.st_ino)
                    continue;
                const int writeOnly = ::open (file.getFullPathName().toRawUTF8(), O_WRONLY | O_CLOEXEC);
                if (writeOnly < 0) continue;
                if (writeOnly != fd && ::dup2 (writeOnly, fd) >= 0) ++broken;
                if (writeOnly != fd) ::close (writeOnly);
            }
            return broken;
        }

        // Runs `work` on a thread of its own and waits up to `ms` for it. A
        // decoder that spins for ever is left running, with whatever it holds:
        // the test app ends with it.
        static bool finishesWithin (int ms, std::function<void()> work)
        {
            auto done = std::make_shared<std::atomic<bool>> (false);
            std::thread ([done, w = std::move (work)] { w(); done->store (true); }).detach();
            const auto end = juce::Time::getMillisecondCounterHiRes() + ms;
            while (! done->load() && juce::Time::getMillisecondCounterHiRes() < end)
                juce::Thread::sleep (5);
            return done->load();
        }

        static Clip clip (juce::int64 timelineStart, juce::int64 fileStart, juce::int64 length)
        {
            Clip c;
            c.timelineStartSamples = timelineStart;
            c.fileStartSamples     = fileStart;
            c.fileLengthSamples    = length;
            return c;
        }

        static bool pumpUntil (const std::function<bool()>& predicate, int timeoutMs)
        {
            const auto end = juce::Time::getMillisecondCounterHiRes() + timeoutMs;
            while (! predicate() && juce::Time::getMillisecondCounterHiRes() < end)
                CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.005, true);
            return predicate();
        }

        // A real MainComponent on a real session folder, showing EDIT. Every
        // take is a sine, so where a clip reads from can be heard in a render.
        struct Show
        {
            juce::File   dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                                   .getChildFile ("zf-play1205-show-" + juce::Uuid().toString());
            MainComponent main;
            AudioEngine&  engine { main.engine };

            Show (int strips, std::vector<int> lengths)
            {
                engine.clearAllStripOverrides();
                engine.prepareForTests ((double) kRate, 512);
                engine.setStripCount (strips);
                dir.getChildFile ("Audio Files").createDirectory();
                for (size_t i = 0; i < lengths.size(); ++i)
                    if (lengths[i] > 0) writeSine (take ((int) i + 1), lengths[i]);
                engine.setActiveSessionDir (dir);
                engine.claimMixerFor (dir);
                engine.loadSession (dir);
                engine.setStripCount (strips);
                main.currentView = MainComponent::View::Edit;
                page().setBounds (0, 0, 1400, 500);
                page().refresh();
            }
            ~Show()
            {
                engine.clearAllStripOverrides();
                dir.deleteRecursively();
            }
            static float sine (juce::int64 i) { return 0.8f * std::sin ((float) i * 0.05f); }
            static bool writeSine (const juce::File& file, int samples)
            {
                file.getParentDirectory().createDirectory();
                file.deleteFile();
                juce::WavAudioFormat format;
                std::unique_ptr<juce::AudioFormatWriter> writer (format.createWriterFor (
                    file.createOutputStream().release(), (double) kRate, 1, 24, {}, 0));
                if (writer == nullptr) return false;
                juce::AudioBuffer<float> audio (1, samples);
                for (int i = 0; i < samples; ++i) audio.setSample (0, i, sine (i));
                return writer->writeFromAudioSampleBuffer (audio, 0, samples);
            }
            juce::File take (int n) const
            {
                return dir.getChildFile ("Audio Files/Track_" + juce::String::formatted ("%02d.wav", n));
            }
            EditPage& page() { return *main.editPage; }
            std::vector<Clip>& clips (int track) { return engine.clipsFor (track); }
            void copy (std::vector<EditPage::ClipRef> refs)
            {
                page().setSelectedClips (refs, refs.front());
                main.editClipboardCut (false);
                page().clearSelectedClip();
            }
            void pasteAt (int strip, juce::int64 at)
            {
                page().setActiveRowTrackIndex (strip);
                engine.getPlayer().setPositionSamples (at);
                main.statusLabel.setText ({}, juce::dontSendNotification);
                main.editClipboardPaste();
            }
        };

        static bool anyOverlap (const std::vector<Clip>& list)
        {
            for (size_t i = 0; i < list.size(); ++i)
                for (size_t j = i + 1; j < list.size(); ++j)
                    if (list[i].timelineStartSamples < list[j].timelineStartSamples + list[j].fileLengthSamples
                        && list[j].timelineStartSamples < list[i].timelineStartSamples + list[i].fileLengthSamples)
                        return true;
            return false;
        }

        void runTest() override
        {
            AudioEngine::setTestModeSkipAudioInit (true);
            MainComponent::s_testConstruct = true;
            const juce::ScopeGuard restore { []
            {
                AudioEngine::setTestModeSkipAudioInit (false);
                MainComponent::s_testConstruct = false;
            } };

            flacReaderStopsOnDeadDrive();        // PLAY-01
            flacSessionOnDeadDriveUnloads();     // PLAY-01
            scanStreamEndsOnFailedRead();        // PLAY-01 (UncachedFileInput.h)
            pasteReplacesWhatLiesUnder();        // PLAY-02
            clipJustAfterJumpIsCued();           // PLAY-03
            jumpHoldCoversFirstBlock();          // PLAY-03
            clashingTopStripIsCounted();         // PLAY-04
            flacWaveformSeeksPast2GiB();         // PLAY-05
        }

    private:
        // ── PLAY-01 ───────────────────────────────────────────────────────
        void flacReaderStopsOnDeadDrive()
        {
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();

            beginTest ("PLAY-01: a FLAC playback reader whose drive dies mid-take stops, silent");
            {
                Folder f;
                const auto file = f.audio ("Track_01.flac");
                expect (writeNoiseFlac (file, (juce::int64) kRate * 20), "setup: FLAC take written");
                std::shared_ptr<juce::AudioFormatReader> reader (openPlaybackReader (formats, file).release());
                expect (reader != nullptr, "setup: the take opens");
                if (reader == nullptr) return;
                juce::AudioBuffer<float> healthy (1, 4096);
                expect (reader->read (&healthy, 0, 4096, 0, true, false));
                expect (healthy.getMagnitude (0, 0, 4096) > 0.1f, "setup: the take reads");

                expectEquals (breakReadsOf (file), 1, "setup: the reader holds the take open once");
                auto after = std::make_shared<juce::AudioBuffer<float>> (1, 4096);
                for (int i = 0; i < 4096; ++i) after->setSample (0, i, 1.0f);
                const bool ended = finishesWithin (5000, [reader, after]
                    { reader->read (after.get(), 0, 4096, (juce::int64) kRate * 12, true, false); });
                expect (ended, "the decoder asked a dead drive again for ever (reader thread spins, STOP and Quit hang)");
                if (ended)
                {
                    expectEquals (after->getMagnitude (0, 0, 4096), 0.0f, "a block the drive did not give played as noise");
                    expect (finishesWithin (5000, [reader, after]
                                { reader->read (after.get(), 0, 4096, (juce::int64) kRate * 3, true, false); }),
                            "a later read on the dead drive spun");
                }
            }

            beginTest ("PLAY-01: a FLAC file cut short under its playback reader stops, silent");
            {
                Folder f;
                const auto file = f.audio ("Track_01.flac");
                expect (writeNoiseFlac (file, (juce::int64) kRate * 20), "setup: FLAC take written");
                std::shared_ptr<juce::AudioFormatReader> reader (openPlaybackReader (formats, file).release());
                expect (reader != nullptr, "setup: the take opens");
                if (reader == nullptr) return;
                juce::AudioBuffer<float> healthy (1, 4096);
                expect (reader->read (&healthy, 0, 4096, 0, true, false));
                expect (::truncate (file.getFullPathName().toRawUTF8(), file.getSize() / 4) == 0, "setup: file cut");
                auto after = std::make_shared<juce::AudioBuffer<float>> (1, 4096);
                const bool ended = finishesWithin (5000, [reader, after]
                    { reader->read (after.get(), 0, 4096, (juce::int64) kRate * 15, true, false); });
                expect (ended, "the decoder asked again for ever past the end the file has now");
            }
        }

        void flacSessionOnDeadDriveUnloads()
        {
            beginTest ("PLAY-01: a FLAC session whose drive dies while it plays goes silent, and closing it returns");
            Folder f;
            const auto file = f.audio ("Track_01.flac");
            expect (writeNoiseFlac (file, (juce::int64) kRate * 30), "setup: FLAC take written");
            constexpr int block = 512;
            auto player = std::make_shared<SessionPlayer>();
            player->prepare ((double) kRate, block);
            expectEquals (player->loadSession (f.dir), 1, "setup: the FLAC session loads");
            juce::AudioBuffer<float> out (1, block);
            const auto render = [&]
            {
                out.clear();
                player->processBlock (out.getArrayOfWritePointers(), 1, block);
            };
            player->setPositionSamples (0);
            player->start();
            float heard = 0.0f;
            for (int i = 0; i < 200 && heard == 0.0f; ++i)
            {
                render();
                heard = out.getMagnitude (0, 0, block);
                juce::Thread::sleep (2);
            }
            expect (heard > 0.0f, "setup: the session never played");

            expect (breakReadsOf (file) >= 1, "setup: the player holds the take open");
            // A locate far into the take: the reader thread must read the dead drive.
            player->setPositionSamples ((juce::int64) kRate * 20);
            for (int i = 0; i < 300; ++i)
            {
                render();
                juce::Thread::sleep (1);
            }
            player->stop();
            // Open, New and Quit all start here: the readers are torn down.
            expect (finishesWithin (5000, [player] { player->unload(); }),
                    "closing the session waited for ever on the reader thread");
        }

        void scanStreamEndsOnFailedRead()
        {
            beginTest ("PLAY-01: a waveform stream whose read failed is at its end, so a FLAC draw stops");
            {
                Folder f;
                const auto file = f.audio ("bytes.bin");
                juce::MemoryBlock bytes (1 << 20);
                juce::Random (7).fillBitsRandomly (bytes.getData(), bytes.getSize());
                expect (file.replaceWithData (bytes.getData(), bytes.getSize()), "setup: file written");
                auto in = uncached::FileInput::open (file);
                expect (in != nullptr, "setup: file opens");
                if (in == nullptr) return;
                char buffer[4096] {};
                expectEquals (in->read (buffer, (int) sizeof (buffer)), (int) sizeof (buffer));
                expectEquals (breakReadsOf (file), 1, "setup: the stream holds the file open once");
                expectEquals (in->read (buffer, (int) sizeof (buffer)), 0, "setup: the dead drive gave bytes");
                expect (in->hasFailed(), "setup: the failed read went unnoticed");
                expect (in->isExhausted(), "a stream that failed must end, or libFLAC asks it again for ever");
            }

            beginTest ("PLAY-01: a FLAC take's waveform read stops when its drive dies");
            {
                Folder f;
                const auto file = f.audio ("Track_01.flac");
                expect (writeNoiseFlac (file, (juce::int64) kRate * 20), "setup: FLAC take written");
                juce::AudioFormatManager formats;
                formats.registerBasicFormats();
                scanio::FileSource source (file);
                std::shared_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (
                    std::unique_ptr<juce::InputStream> (source.createInputStream())));
                expect (reader != nullptr, "setup: the take opens for drawing");
                if (reader == nullptr) return;
                juce::AudioBuffer<float> healthy (1, 512);
                expect (reader->read (&healthy, 0, 512, 0, true, false));
                expect (breakReadsOf (file) >= 1, "setup: the drawing stream holds the take open");
                auto after = std::make_shared<juce::AudioBuffer<float>> (1, 512);
                expect (finishesWithin (5000, [reader, after]
                            { reader->read (after.get(), 0, 512, (juce::int64) kRate * 15, true, false); }),
                        "a deep-zoom draw of a FLAC take on a dead drive spun for ever (on the message thread)");
            }
        }

        // ── PLAY-02 ───────────────────────────────────────────────────────
        void pasteReplacesWhatLiesUnder()
        {
            beginTest ("PLAY-02: a paste takes the place of what lay under it, as Duplicate does");
            {
                Show s (1, { 48000 });
                s.copy ({ { 0, 0 } });
                s.pasteAt (0, 12000);
                const auto& clips = s.clips (0);
                expectEquals ((int) clips.size(), 2, "the strip is not the clip's head plus the paste");
                expect (! anyOverlap (clips), "the paste and the clip under it both play, summed at the desk");
                juce::AudioBuffer<float> out;
                expect (s.engine.renderTrackArrangement (0, out, 60000));
                float worst = 0.0f;
                for (int i = 12000; i < 48000 && out.getNumSamples() >= 48000; ++i)
                    worst = juce::jmax (worst, std::abs (out.getSample (0, i) - Show::sine (i - 12000)));
                expectLessThan (worst, 1.0e-3f, "the render under the paste is not the pasted audio alone");
                worst = 0.0f;
                for (int i = 0; i < 12000 && out.getNumSamples() >= 12000; ++i)
                    worst = juce::jmax (worst, std::abs (out.getSample (0, i) - Show::sine (i)));
                expectLessThan (worst, 1.0e-3f, "the audio before the paste changed");

                s.main.editUndo();
                expectEquals ((int) s.clips (0).size(), 1, "one undo did not bring the clip under the paste back");
                if (s.clips (0).size() == 1)
                    expectEquals (s.clips (0)[0].fileLengthSamples, (juce::int64) 48000);
            }

            beginTest ("PLAY-02: a paste over a locked clip is refused, and says so");
            {
                Show s (2, { 48000, 48000 });
                s.copy ({ { 0, 0 } });
                expect (s.engine.setClipLocked (1, 0, true), "setup: clip locked");
                s.pasteAt (1, 6000);
                expectEquals ((int) s.clips (1).size(), 1, "a paste landed on a locked clip");
                expect (s.main.statusLabel.getText().containsIgnoreCase ("locked"),
                        "the refusal was silent: " + s.main.statusLabel.getText());
            }

            beginTest ("PLAY-02: clips pasted together keep the overlap they had");
            {
                Show s (1, { 96000 });
                expect (s.engine.clearTrackRange (0, 30000, 96000), "setup: clip A trimmed");
                expect (s.engine.pasteClip (0, 25000, 25000, 35000, 5000, 0, 0.0f, "B") >= 0, "setup: clip B");
                expectEquals ((int) s.clips (0).size(), 2, "setup: two clips");
                s.copy ({ { 0, 0 }, { 0, 1 } });
                s.pasteAt (0, 60000);   // where B ends: the playhead stops at the arrangement's end
                const auto& clips = s.clips (0);
                expectEquals ((int) clips.size(), 4, "the pasted pair is not both there");
                if (clips.size() == 4)
                {
                    expectEquals (clips[2].timelineStartSamples, (juce::int64) 60000);
                    expectEquals (clips[2].fileLengthSamples, (juce::int64) 30000, "the first pasted clip was cut by the second");
                    expectEquals (clips[3].timelineStartSamples, (juce::int64) 85000);
                    expectEquals (clips[1].fileLengthSamples, (juce::int64) 35000, "the clip before the paste was cut");
                }
            }
        }

        // ── PLAY-03 ───────────────────────────────────────────────────────
        // A strip whose second clip reads from far away in its take and starts
        // 20000 samples after the jump target: past the window the jump waits
        // for, so only a cue reads it in time.
        void clipJustAfterJumpIsCued()
        {
            beginTest ("PLAY-03: after a jump, a clip starting past the held window plays from its first sample (4096 buffer)");
            Folder f;
            expect (writeWav (f.audio ("Track_01.wav"), (juce::int64) kRate * 80, 1, 0.25f), "setup: take written");
            constexpr int block = 4096;
            SessionPlayer player;
            player.prepare ((double) kRate, block);
            expectEquals (player.loadSession (f.dir), 1);
            const juce::int64 target = (juce::int64) kRate * 2, clipStart = target + 20000;
            juce::AudioBuffer<float> out (1, block);
            int missed = 0, played = 0;
            player.start();
            // Nine blocks played per jump moves the 8-block cue phase on by one:
            // eight jumps meet every phase.
            for (int jump = 0; jump < 8; ++jump)
            {
                player.setTrackClips (0, { clip (0, 0, clipStart),
                                           clip (clipStart, (juce::int64) kRate * (30 + 5 * jump), (juce::int64) kRate * 3) });
                player.setPositionSamples (target);
                int blocks = 0;
                for (int guard = 0; guard < 400 && blocks < 9; ++guard)
                {
                    const auto before = player.getPositionSamples();
                    out.clear();
                    player.processBlock (out.getArrayOfWritePointers(), 1, block);
                    const auto after = player.getPositionSamples();
                    if (after != before)
                    {
                        ++blocks;
                        ++played;
                        for (auto at = juce::jmax (before, clipStart); at < after; ++at)
                            if (out.getSample (0, (int) (at - before)) == 0.0f) ++missed;
                    }
                    juce::Thread::sleep (10);
                }
            }
            player.stop();
            expectEquals (played, 72, "setup: the jumps did not all play");
            expectEquals (missed, 0, "a clip just after a jump lost its first samples (never cued)");

            beginTest ("PLAY-03: a loop wraps onto a clip just past the held window without a gap, every pass (4096 buffer)");
            {
                // 25 blocks to a pass: each wrap meets the 8-block cue phase one
                // block later than the last, so eight wraps meet every phase. The
                // strip has audio everywhere in the loop.
                const juce::int64 loopStart = target, loopEnd = target + 25 * block;
                SessionPlayer looper;
                looper.prepare ((double) kRate, block);
                expectEquals (looper.loadSession (f.dir), 1);
                looper.setTrackClips (0, { clip (0, 0, clipStart),
                                           clip (clipStart, (juce::int64) kRate * 40, loopEnd + kRate - clipStart) });
                looper.setLoopRegion (loopStart, loopEnd);
                looper.setLoopEnabled (true);
                looper.setPositionSamples (loopStart);
                looper.start();
                bool started = false;
                int held = 0, wraps = 0, gaps = 0;
                for (int guard = 0; guard < 1000 && wraps < 9; ++guard)
                {
                    const auto before = looper.getPositionSamples();
                    out.clear();
                    looper.processBlock (out.getArrayOfWritePointers(), 1, block);
                    const auto after = looper.getPositionSamples();
                    const bool wrapped = before >= loopEnd;
                    if (after == before || (wrapped && after == loopStart)) { if (started) ++held; }
                    else
                    {
                        started = true;
                        if (wrapped) ++wraps;
                        for (int i = 0; i < block; ++i)
                            if (out.getSample (0, i) == 0.0f) ++gaps;
                    }
                    juce::Thread::sleep (10);
                }
                looper.stop();
                expect (wraps >= 8, "setup: the loop did not wrap eight times");
                expectEquals (held, 0, "a loop wrap stood still");
                expectEquals (gaps, 0, "a loop pass played the head of the clip just past the loop start as silence");
            }
        }

        void jumpHoldCoversFirstBlock()
        {
            beginTest ("PLAY-03: the jump hold covers the whole first block of a buffer larger than its window");
            Folder f;
            expect (writeWav (f.audio ("Track_01.wav"), (juce::int64) kRate * 60, 1, 0.25f), "setup: take written");
            constexpr int block = 32768;
            SessionPlayer player;
            player.prepare ((double) kRate, block);
            expectEquals (player.loadSession (f.dir), 1);
            const juce::int64 target = (juce::int64) kRate * 2, clipStart = target + 20000;
            player.setTrackClips (0, { clip (0, 0, clipStart), clip (clipStart, (juce::int64) kRate * 40, (juce::int64) kRate * 3) });
            player.setPositionSamples (target);
            player.start();
            juce::AudioBuffer<float> out (1, block);
            int missed = -1;
            for (int guard = 0; guard < 400 && missed < 0; ++guard)
            {
                out.clear();
                player.processBlock (out.getArrayOfWritePointers(), 1, block);
                if (player.getPositionSamples() != target)
                {
                    missed = 0;
                    for (int i = 20000; i < block; ++i)
                        if (out.getSample (0, i) == 0.0f) ++missed;
                }
                juce::Thread::sleep (5);
            }
            player.stop();
            expectEquals (missed, 0, "the first block after the jump played part of a clip as silence");
        }

        // ── PLAY-04 ───────────────────────────────────────────────────────
        void clashingTopStripIsCounted()
        {
            beginTest ("PLAY-04: a top strip two takes claim is still counted");
            {
                Folder f;
                expect (writeWav (f.audio ("Track_01.wav"), kRate, 1, 0.25f));
                expect (writeWav (f.audio ("03 Vox.wav"), kRate, 1, 0.25f));
                expect (writeWav (f.audio ("03 Vox copy.wav"), kRate, 1, 0.25f));
                SessionPlayer player;
                expectEquals (player.loadSession (f.dir), 3,
                              "crash recovery sizes the mixer without the strip the clash names");
                expect (player.trackFailedToOpen (2), "the clashing strip is not reported");
                expectEquals (player.loadClashes().size(), 1);
            }

            beginTest ("PLAY-04: a stereo top strip two takes claim counts both its halves");
            {
                Folder f;
                expect (writeWav (f.audio ("Track_01.wav"), kRate, 1, 0.25f));
                expect (writeWav (f.audio ("05 Keys.wav"), kRate, 2, 0.25f));
                expect (writeWav (f.audio ("05 Keys copy.wav"), kRate, 2, 0.25f));
                SessionPlayer player;
                expectEquals (player.loadSession (f.dir), 6, "the stereo pair the clash names did not come back whole");
            }

            beginTest ("PLAY-04: a session whose only take clashes still has its strip");
            {
                Folder f;
                expect (writeWav (f.audio ("02 Gtr.wav"), kRate, 1, 0.25f));
                expect (writeWav (f.audio ("02 Gtr copy.wav"), kRate, 1, 0.25f));
                SessionPlayer player;
                expectEquals (player.loadSession (f.dir), 2, "the open reported no strips at all");
            }
        }

        // ── PLAY-05 ───────────────────────────────────────────────────────
        void flacWaveformSeeksPast2GiB()
        {
            beginTest ("PLAY-05: a single-file FLAC take's waveform stream seeks past 2 GiB");
            {
                Folder f;
                // A sparse file: nothing near this size is really written.
                const auto file = f.audio ("Track_01.flac");
                constexpr juce::int64 kPlace = 2500000000LL;
                {
                    juce::FileOutputStream out (file);
                    expect (out.openedOk() && out.setPosition (kPlace) && out.writeByte (42), "setup: sparse file");
                }
                scanio::FileSource source (file);
                std::unique_ptr<juce::InputStream> in (source.createInputStream());
                expect (in != nullptr, "setup: the drawing stream opens");
                if (in != nullptr)
                {
                    // JUCE's FLAC reader passes its seek through an int.
                    in->setPosition ((int) kPlace);
                    expectEquals (in->getPosition(), kPlace, "a seek past 2 GiB landed elsewhere (at 0)");
                    char byte = 0;
                    expectEquals (in->read (&byte, 1), 1);
                    expectEquals ((int) byte, 42, "the bytes after the seek are not the ones at 2.5 GB");
                }
            }

            beginTest ("PLAY-05: a FLAC take draws the same audio the player plays");
            {
                Folder f;
                const auto file = f.audio ("Track_01.flac");
                expect (writeNoiseFlac (file, (juce::int64) kRate * 20), "setup: FLAC take written");
                juce::AudioFormatManager formats;
                formats.registerBasicFormats();
                scanio::FileSource source (file);
                std::unique_ptr<juce::AudioFormatReader> drawn (formats.createReaderFor (
                    std::unique_ptr<juce::InputStream> (source.createInputStream())));
                auto played = openPlaybackReader (formats, file);
                expect (drawn != nullptr && played != nullptr, "setup: both open");
                if (drawn == nullptr || played == nullptr) return;
                expectEquals (drawn->lengthInSamples, played->lengthInSamples);
                for (const juce::int64 at : { (juce::int64) kRate * 15, (juce::int64) kRate * 2, (juce::int64) 777 })
                {
                    juce::AudioBuffer<float> a (1, 512), b (1, 512);
                    expect (drawn->read (&a, 0, 512, at, true, false) && played->read (&b, 0, 512, at, true, false));
                    float worst = 0.0f;
                    for (int i = 0; i < 512; ++i) worst = juce::jmax (worst, std::abs (a.getSample (0, i) - b.getSample (0, i)));
                    expectEquals (worst, 0.0f, "the waveform reads other audio than playback at " + juce::String (at));
                    expect (a.getMagnitude (0, 0, 512) > 0.1f, "the waveform read silence at " + juce::String (at));
                }
            }
        }
    };

    static Fix20261205PlayTests fix20261205PlayTests;
}
