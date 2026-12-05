// Fixes from the 2026-12-04 audit in the recording path (CAP):
// - CAP-01: a StereoMix.wav queue that overflows (its drive paused) leaves a
//   counted hole of silence where the lost blocks were, so the mix never runs
//   ahead of the tracks.
// - CAP-02: a punch whose primary file failed with nothing in it is not
//   "nothing captured": no backup or mirror deletes the punch it holds.
// - CAP-03: Session Format & Recording applied while the last take is saved
//   says so and changes nothing; the recorder's setters report a refusal.
// - CAP-04: a strip move a crash cut short is put back after the session's
//   folder moved, from a new journal or an old absolute one.
// - CAP-05: a copy whose punch file never opened, or whose punch write failed,
//   says so, not that its capture has a gap.
#include <CoreFoundation/CoreFoundation.h>

#include "../Audio/AudioEngine.h"
#include "../Audio/CaptureCopy.h"
#include "../Audio/MultiPartReader.h"
#include "../Audio/StereoMixWriter.h"
#include "../Audio/TrackFileTransaction.h"
#include "../UI/SessionSettingsDialog.h"

#include <cmath>
#include <functional>
#include <limits>
#include <type_traits>
#include <vector>

namespace zynforge
{
namespace fix20261205cap
{
    constexpr double kRate  = 48000.0;
    constexpr int    kBlock = 256;

    inline std::uint64_t nsFor (juce::int64 frames)
    {
        return (std::uint64_t) std::llround ((double) frames * 1.0e9 / kRate);
    }

    inline juce::File tempDir (const juce::String& tag)
    {
        return juce::File::getSpecialLocation (juce::File::tempDirectory)
            .getChildFile ("zf-fix20261205-cap-" + tag + "-" + juce::Uuid().toString());
    }

    struct Folder
    {
        juce::File dir = tempDir ("session");
        Folder()  { dir.createDirectory(); }
        ~Folder() { MultitrackRecorder::deleteSessionAfterCancellingReports (dir); }
        juce::File track (int n = 1) const
        { return dir.getChildFile ("Audio Files/Track_" + juce::String::formatted ("%02d.wav", n)); }
        juce::File mix() const { return dir.getChildFile ("Export Files/StereoMix.wav"); }
    };

    inline bool pumpUntil (const std::function<bool()>& done, int timeoutMs = 10000)
    {
        const auto end = juce::Time::getMillisecondCounterHiRes() + timeoutMs;
        while (! done() && juce::Time::getMillisecondCounterHiRes() < end)
            CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.005, true);
        return done();
    }

    inline juce::AudioBuffer<float> readAll (const juce::File& file)
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (ConcatReader::create (fm, findTakeParts (file)));
        if (reader == nullptr) reader.reset (fm.createReaderFor (file));
        if (reader == nullptr) return {};
        juce::AudioBuffer<float> data ((int) reader->numChannels, (int) reader->lengthInSamples);
        reader->read (&data, 0, (int) reader->lengthInSamples, 0, true, true);
        return data;
    }

    inline juce::int64 lengthOf (const juce::File& file)
    {
        juce::AudioFormatManager fm; fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));
        return reader != nullptr ? reader->lengthInSamples : -1;
    }

    // `length` frames at `level`: 0 is digital silence, NaN any audio but silence.
    struct Stretch { juce::int64 length; float level; };

    inline void expectStretches (juce::UnitTest& test, const juce::File& file,
                                 const std::vector<Stretch>& stretches, const juce::String& what)
    {
        const auto data = readAll (file);
        juce::int64 total = 0;
        for (const auto& s : stretches) total += s.length;
        test.expectEquals ((juce::int64) data.getNumSamples(), total, what + ": the file is not as long as expected");
        if (data.getNumSamples() != total || data.getNumChannels() == 0) return;
        for (int c = 0; c < data.getNumChannels(); ++c)
        {
            juce::int64 at = 0;
            for (size_t i = 0; i < stretches.size(); ++i)
            {
                const auto& s = stretches[i];
                const auto* x = data.getReadPointer (c, (int) at);
                int wrong = 0;
                for (juce::int64 n = 0; n < s.length; ++n)
                {
                    const float v = x[n];
                    const bool ok = std::isnan (s.level) ? std::abs (v) > 0.01f
                                  : s.level == 0.0f      ? std::abs (v) < 0.00001f
                                                         : std::abs (v - s.level) < 0.01f;
                    if (! ok) ++wrong;
                }
                test.expectEquals (wrong, 0, what + ": channel " + juce::String (c + 1) + ", stretch "
                                                 + juce::String ((int) i + 1) + " from frame " + juce::String (at)
                                                 + " is not what it should be");
                at += s.length;
            }
        }
    }

    // The callback as CoreAudio drives it, every block stamped with its host time.
    struct Clock
    {
        AudioEngine& engine;
        int inputs { 2 };
        juce::int64 frames { 0 };
        juce::AudioBuffer<float> in { 8, kBlock }, out { 2, kBlock };
        static constexpr std::uint64_t kBaseNs = 7'000'000'000ull;

        void blocks (int count, float value)
        {
            for (int c = 0; c < in.getNumChannels(); ++c)
                juce::FloatVectorOperations::fill (in.getWritePointer (c), value, kBlock);
            for (int b = 0; b < count; ++b)
            {
                out.clear();
                const std::uint64_t stamp = kBaseNs + nsFor (frames);
                const juce::AudioIODeviceCallbackContext context { &stamp };
                engine.audioDeviceIOCallbackWithContext (in.getArrayOfReadPointers(), inputs,
                                                         out.getArrayOfWritePointers(), 2, kBlock, context);
                frames += kBlock;
                // Real time, near enough: the recorder's FIFO is a few seconds.
                if ((b + 1) % 100 == 0) engine.getRecorder().drainPendingForTests();
            }
        }
    };

    inline void readyStrips (AudioEngine& engine, int count, bool toTheMix = false)
    {
        engine.prepareForTests (kRate, kBlock);
        engine.clearAllStripOverrides();
        engine.setStripCount (count);
        auto& recorder = engine.getRecorder();
        recorder.setPreRollSeconds (0);
        recorder.setCaptureFormat (CaptureFormat::Wav24);
        for (int i = 0; i < count; ++i)
        {
            engine.setTrackInputRouting (i, i);
            auto& t = recorder.getTrack (i);
            t.armed.store (true);
            t.muted.store (false);
            t.soloed.store (false);
            t.gainDb.store (0.0f);
            t.pan.store (0.0f);
            t.isStereo.store (false);
            t.streamSend.store (toTheMix);
        }
    }

    inline void stop (AudioEngine& engine)
    {
        engine.stopRecording();
        pumpUntil ([&] { return ! engine.isCaptureFinalizing(); });
    }

    // The mix file's writer, as a drive that can stop answering: a write does
    // not come back while `stalled`. Counts the frames that reached the file.
    struct MixGate
    {
        std::atomic<bool> stalled { false };
        std::atomic<juce::int64> frames { 0 };
    };

    class GatedWriter final : public juce::AudioFormatWriter
    {
    public:
        GatedWriter (juce::AudioFormatWriter* innerIn, std::shared_ptr<MixGate> gateIn)
            : juce::AudioFormatWriter (nullptr, innerIn->getFormatName(), innerIn->getSampleRate(),
                                       (unsigned int) innerIn->getNumChannels(),
                                       (unsigned int) innerIn->getBitsPerSample()),
              inner (innerIn), gate (std::move (gateIn))
        {
            usesFloatingPointData = inner->isFloatingPoint();
        }

        bool write (const int** samples, int numSamples) override
        {
            for (int waited = 0; gate->stalled.load() && waited < 60000; ++waited) juce::Thread::sleep (1);
            gate->frames.fetch_add (numSamples);
            return inner->write (samples, numSamples);
        }
        bool flush() override { return inner->flush(); }

    private:
        std::unique_ptr<juce::AudioFormatWriter> inner;
        std::shared_ptr<MixGate> gate;
    };

    // A file writer whose every write fails: a drive that is full or gone.
    class FailingWriter final : public juce::AudioFormatWriter
    {
    public:
        FailingWriter() : juce::AudioFormatWriter (nullptr, "Failing", kRate, 1, 24) {}
        bool write (const int**, int) override { return false; }
    };

    // The engine counts the frames StereoMix.wav lost; -1 when it does not.
    template <typename E>
    auto mixHoleOf (const E& engine, int) -> decltype (engine.getStereoMixHoleSamples())
    { return engine.getStereoMixHoleSamples(); }
    template <typename E>
    juce::int64 mixHoleOf (const E&, long) { return -1; }

    // Each setter of the take's format and pre-roll says whether it took the
    // value. False when one cannot say so at all.
    template <typename R>
    bool settersRefuseOutLoud (R& recorder)
    {
        if constexpr (std::is_same_v<decltype (recorder.setCaptureFormat (CaptureFormat::Flac24)), bool>
                      && std::is_same_v<decltype (recorder.setBackupCaptureFormat (CaptureFormat::Flac24)), bool>
                      && std::is_same_v<decltype (recorder.setPreRollSeconds (10)), bool>)
            return ! recorder.setCaptureFormat (CaptureFormat::Flac24)
                && ! recorder.setBackupCaptureFormat (CaptureFormat::Flac24)
                && ! recorder.setPreRollSeconds (10);
        else
            return false;
    }

    template <typename R>
    bool settersAcceptOutLoud (R& recorder)
    {
        if constexpr (std::is_same_v<decltype (recorder.setCaptureFormat (CaptureFormat::Wav24)), bool>
                      && std::is_same_v<decltype (recorder.setPreRollSeconds (0)), bool>)
            return recorder.setCaptureFormat (CaptureFormat::Wav24) && recorder.setPreRollSeconds (0)
                && recorder.setPreRollSeconds (0);
        else
            return false;
    }

    inline void walk (juce::Component& c, const std::function<void (juce::Component&)>& fn)
    {
        fn (c);
        for (auto* child : c.getChildren()) walk (*child, fn);
    }

    inline int modalCount() { return juce::ModalComponentManager::getInstance()->getNumModalComponents(); }

    inline void dismissModals()
    {
        while (auto* modal = juce::Component::getCurrentlyModalComponent())
            modal->exitModalState (0);
        pumpUntil ([] { return modalCount() == 0; }, 2000);
    }

    struct SettingsControls
    {
        juce::ComboBox* format = nullptr;
        juce::ComboBox* preRoll = nullptr;
        juce::Button*   apply = nullptr;
        juce::StringArray labels;
    };

    inline SettingsControls findSettings()
    {
        SettingsControls found;
        auto* dialog = juce::Component::getCurrentlyModalComponent();
        if (dialog == nullptr) return found;
        walk (*dialog, [&found] (juce::Component& c)
        {
            if (auto* box = dynamic_cast<juce::ComboBox*> (&c))
            {
                if (box->getTitle() == "Pre-roll") found.preRoll = box;
                for (int i = 0; i < box->getNumItems(); ++i)
                    if (box->getItemText (i) == "FLAC") found.format = box;
            }
            if (auto* b = dynamic_cast<juce::Button*> (&c))
                if (b->getButtonText() == "Apply") found.apply = b;
            if (auto* l = dynamic_cast<juce::Label*> (&c))
                if (l->getText().isNotEmpty()) found.labels.add (l->getText());
        });
        return found;
    }

    // ── A punch on a primary and a backup ──────────────────────────────
    inline float sampleAt (juce::int64 frame) noexcept
    {
        return 0.4f * (float) std::sin ((double) frame * 0.01);
    }

    struct PunchDirs
    {
        juce::File root = tempDir ("punch");
        juce::File session = root.getChildFile ("primary").getChildFile ("take");
        juce::File backup = root.getChildFile ("backup");
        PunchDirs() { session.createDirectory(); backup.createDirectory(); }
        ~PunchDirs()
        {
            MultitrackRecorder::deleteSessionAfterCancellingReports (session);
            root.deleteRecursively();
        }
        juce::File primaryTake() const { return session.getChildFile ("Audio Files/Track_01.wav"); }
        juce::File backupTake() const  { return backup.getChildFile ("take/Audio Files/Track_01.wav"); }

        // Frames of Track_01 a copy archived under its Session File Backups.
        static juce::int64 archivedFrames (const juce::File& copyRoot)
        {
            juce::int64 frames = 0;
            for (const auto& file : copyRoot.getChildFile ("Session File Backups")
                                            .findChildFiles (juce::File::findFiles, true, "Track_01*.wav"))
                if (file.getFullPathName().contains ("Unspliced Punch"))
                    frames += juce::jmax ((juce::int64) 0, lengthOf (file));
            return frames;
        }
        static juce::MemoryBlock bytesOf (const juce::File& file)
        {
            juce::MemoryBlock block;
            file.loadFileAsData (block);
            return block;
        }
    };
}

class Fix20261205CapTests final : public juce::UnitTest
{
public:
    Fix20261205CapTests() : UnitTest ("Fixes 2026-12-05 cap", "zynforge") {}

    void runTest() override
    {
        AudioEngine::setTestModeSkipAudioInit (true);
        mixWriterFillsWhatItDropped();     // CAP-01
        mixHoleInALiveTake();              // CAP-01
        failedPrimaryKeepsCopiesPunch();   // CAP-02
        emptyPrimaryKeepsCopiesPunch();    // CAP-02
        emptyPunchStaysClean();            // CAP-02 (guard)
        formatDuringTheSave();             // CAP-03
        journalFollowsTheSession();        // CAP-04
        copyPunchNeverOpened();            // CAP-05
        copyPunchWriteFailed();            // CAP-05
    }

private:
    using Stretch = fix20261205cap::Stretch;
    using Copy = MultitrackRecorder::CaptureCopy;
    static constexpr int kBlock = fix20261205cap::kBlock;
    static constexpr float kAny = std::numeric_limits<float>::quiet_NaN();

    // ── CAP-01 ─────────────────────────────────────────────────────────
    static std::unique_ptr<juce::AudioFormatWriter> wavWriter (const juce::File& file)
    {
        juce::WavAudioFormat wav;
        return std::unique_ptr<juce::AudioFormatWriter> (
            wav.createWriterFor (file.createOutputStream().release(), fix20261205cap::kRate, 2, 24, {}, 0));
    }

    void mixWriterFillsWhatItDropped()
    {
        beginTest ("CAP-01: blocks a full mix queue could not take become silence in their place, "
                   "so the audio after them stays on the take's clock");
        const auto file = fix20261205cap::tempDir ("mix").withFileExtension ("wav");
        std::atomic<bool> failed { false };
        int fitted = 0;
        {
            // Not started: nothing drains until the drive "answers" again.
            juce::TimeSliceThread thread ("mix writer test");
            auto inner = wavWriter (file);
            expect (inner != nullptr);
            if (inner == nullptr) return;
            auto gate = std::make_shared<fix20261205cap::MixGate>();
            StereoMixWriter writer (std::unique_ptr<juce::AudioFormatWriter> (
                                        new fix20261205cap::GatedWriter (inner.release(), gate)),
                                    thread, 4096, failed, {}, 0);
            juce::AudioBuffer<float> block (2, kBlock);
            const auto put = [&] (float value)
            {
                for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::fill (block.getWritePointer (c), value, kBlock);
                const float* chans[2] = { block.getReadPointer (0), block.getReadPointer (1) };
                return writer.write (chans, kBlock);
            };
            while (fitted < 1000 && put (0.25f)) ++fitted;     // the first that does not fit is lost
            expect (! put (0.25f) && ! put (0.25f));            // and two more
            expect (failed.load(), "a full queue lost audio without a word");
            thread.startThread();
            expect (fix20261205cap::pumpUntil ([&] { return gate->frames.load() >= (juce::int64) fitted * kBlock; }),
                    "setup: the queue never drained");
            // The file has it all; the writer frees the queue as its write returns.
            juce::Thread::sleep (200);
            for (int b = 0; b < 5; ++b) expect (put (0.5f), "the queue had room again and refused a block");
        }
        fix20261205cap::expectStretches (*this, file,
            { { (juce::int64) fitted * kBlock, 0.25f }, { 3 * kBlock, 0.0f }, { 5 * kBlock, 0.5f } },
            "a queue that overflowed and drained");
        file.deleteFile();

        beginTest ("CAP-01: blocks lost at the end of a take are silence at the end of the mix");
        {
            std::atomic<bool> lost { false };
            {
                juce::TimeSliceThread thread ("mix writer test");
                auto inner = wavWriter (file);
                if (inner == nullptr) return;
                StereoMixWriter writer (std::move (inner), thread, 4096, lost, {}, 0);
                juce::AudioBuffer<float> block (2, kBlock);
                for (int c = 0; c < 2; ++c) juce::FloatVectorOperations::fill (block.getWritePointer (c), 0.25f, kBlock);
                const float* chans[2] = { block.getReadPointer (0), block.getReadPointer (1) };
                int dropped = 0;
                for (int b = 0; b < fitted + 4; ++b)
                    if (! writer.write (chans, kBlock)) ++dropped;
                expectEquals (dropped, 4);
                writer.addGap (100);   // a skipped cycle while the queue is full still lands
            }
            fix20261205cap::expectStretches (*this, file,
                { { (juce::int64) fitted * kBlock, 0.25f }, { 4 * kBlock + 100, 0.0f } }, "a full queue at STOP");
            file.deleteFile();
        }
    }

    void mixHoleInALiveTake()
    {
        beginTest ("CAP-01: a session drive that stalls StereoMix.wav past its queue leaves a counted hole of "
                   "silence, and the mix stays in time with the tracks");
        fix20261205cap::Folder session;
        AudioEngine engine;
        fix20261205cap::readyStrips (engine, 2, true);
        engine.setRecordStereoMix (true);
        auto gate = std::make_shared<fix20261205cap::MixGate>();
        gate->stalled.store (true);
        engine.wrapStereoMixWriterForTests = [gate] (juce::AudioFormatWriter* inner) -> juce::AudioFormatWriter*
        { return new fix20261205cap::GatedWriter (inner, gate); };
        expect (engine.startRecording (session.dir), engine.getRecorder().getStartError());
        fix20261205cap::Clock clock { engine };
        // 30 s: longer than any queue the mix has.
        const int stalledBlocks = (int) (30.0 * fix20261205cap::kRate / kBlock);
        clock.blocks (stalledBlocks, 0.25f);
        gate->stalled.store (false);
        // The writer empties what the queue held before the audio below.
        juce::int64 last = -1;
        int steady = 0;
        const auto end = juce::Time::getMillisecondCounterHiRes() + 20000;
        while (steady < 30 && juce::Time::getMillisecondCounterHiRes() < end)
        {
            const auto now = gate->frames.load();
            steady = now == last && now > 0 ? steady + 1 : 0;
            last = now;
            juce::Thread::sleep (10);
        }
        clock.blocks (20, 0.5f);
        fix20261205cap::stop (engine);
        const auto hole = fix20261205cap::mixHoleOf (engine, 0);
        const bool failed = engine.hasStereoMixWriteFailed();
        engine.wrapStereoMixWriterForTests = nullptr;
        engine.setRecordStereoMix (false);

        expectEquals (engine.getRecorder().getMissedSamples(), (juce::int64) 0, "setup: the tracks lost audio");
        const auto total = (juce::int64) (stalledBlocks + 20) * kBlock;
        fix20261205cap::expectStretches (*this, session.track (1),
            { { (juce::int64) stalledBlocks * kBlock, 0.25f }, { 20 * kBlock, 0.5f } }, "Track 1");
        expectEquals (fix20261205cap::lengthOf (session.mix()), total,
                      "StereoMix.wav is not as long as the tracks: the mix runs ahead of them");
        expect (failed, "the mix lost audio and nothing said so");
        expect (hole > 0, "the engine did not count the hole in the mix");
        if (hole > 0)
            fix20261205cap::expectStretches (*this, session.mix(),
                { { (juce::int64) stalledBlocks * kBlock - hole, kAny }, { hole, 0.0f }, { 20 * kBlock, kAny } },
                "StereoMix.wav");
    }

    // ── CAP-02 / CAP-05 ────────────────────────────────────────────────
    // A base take of 60 blocks on the primary and the backup, then a punch of
    // 20 blocks at block 10. `hook` runs on each copy's thread before a write.
    struct PunchRun
    {
        fix20261205cap::PunchDirs dirs;
        juce::MemoryBlock primaryBase, backupBase;
        static constexpr int kPunchBlocks = 20;
    };

    static void configure (MultitrackRecorder& rec, const fix20261205cap::PunchDirs& dirs)
    {
        rec.prepare (fix20261205cap::kRate, kBlock, 1);
        rec.getTrack (0).armed.store (true);
        rec.setBackupDirectory (dirs.backup);
    }

    // Feeds `count` blocks; the copies named stay caught up.
    static void feed (MultitrackRecorder& rec, juce::int64& frame, int count, const std::vector<int>& keepUp)
    {
        std::vector<float> audio ((size_t) kBlock);
        for (int b = 0; b < count; ++b)
        {
            for (int i = 0; i < kBlock; ++i) audio[(size_t) i] = fix20261205cap::sampleAt (frame + i);
            const float* inputs[] { audio.data() };
            rec.processBlock (inputs, 1, kBlock);
            frame += kBlock;
            rec.drainOnce();
            for (const int index : keepUp)
                for (auto& copy : rec.copies)
                    if (copy->copyIndex == index) copy->waitUntilWritten (5000);
        }
    }

    bool recordBase (PunchRun& run)
    {
        MultitrackRecorder rec;
        configure (rec, run.dirs);
        if (! rec.startRecording (run.dirs.session)) return false;
        juce::int64 frame = 0;
        feed (rec, frame, 60, { 0, 1 });
        rec.stopRecording();
        run.primaryBase = fix20261205cap::PunchDirs::bytesOf (run.dirs.primaryTake());
        run.backupBase  = fix20261205cap::PunchDirs::bytesOf (run.dirs.backupTake());
        expect (run.primaryBase.getSize() > 0 && run.backupBase.getSize() > 0, "setup: the base take");
        return run.primaryBase.getSize() > 0 && run.backupBase.getSize() > 0;
    }

    // The punch, with `hook` before each copy write and `sabotage` as STOP
    // begins to finalize. Returns the copy problems.
    juce::String punch (PunchRun& run, MultitrackRecorder& rec, std::function<void (Copy&)> hook,
                        const std::vector<int>& keepUp, std::function<void()> sabotage = {}, bool feedAudio = true)
    {
        configure (rec, run.dirs);
        rec.beforeCopyWriteForTests = std::move (hook);
        rec.armPunchIn (10 * kBlock);
        expect (rec.startRecording (run.dirs.session), rec.getStartError());
        rec.waitForCopiesOpenForTests();
        juce::int64 frame = 1000000;
        if (feedAudio) feed (rec, frame, PunchRun::kPunchBlocks, keepUp);
        if (sabotage) rec.beforeFinalizationForTests = sabotage;
        rec.stopRecording();
        return rec.getCopyProblems().joinIntoString (" | ");
    }

    // The primary's first write of the punch fails: its file is a valid WAV of
    // 0 frames, as a full session drive leaves it.
    static std::function<void (Copy&)> failFirstWriteOf (int copyIndex)
    {
        auto done = std::make_shared<std::atomic<bool>> (false);
        return [copyIndex, done] (Copy& copy)
        {
            if (copy.copyIndex != copyIndex || done->exchange (true)) return;
            copy.tracks[0].writer.reset (new fix20261205cap::FailingWriter());
        };
    }

    void failedPrimaryKeepsCopiesPunch()
    {
        beginTest ("CAP-02: a punch whose primary file failed before it held audio never costs the backup "
                   "the punch it recorded");
        PunchRun run;
        if (! recordBase (run)) return;
        MultitrackRecorder rec;
        const auto problems = punch (run, rec, failFirstWriteOf (0), { 1 });
        expect (rec.hasPrimaryFailed(), "setup: the primary's write did not fail");
        expect (fix20261205cap::PunchDirs::bytesOf (run.dirs.primaryTake()) == run.primaryBase,
                "the primary lost its original take");
        expect (fix20261205cap::PunchDirs::bytesOf (run.dirs.backupTake()) == run.backupBase,
                "the backup's take does not agree with the primary's");
        expectEquals (fix20261205cap::PunchDirs::archivedFrames (run.dirs.backup.getChildFile ("take")),
                      (juce::int64) PunchRun::kPunchBlocks * kBlock,
                      "the backup deleted the punch it held instead of archiving it");
        expect (! problems.contains ("gap"), "a drive failure was called a gap: " + problems);
        expect (! run.dirs.backup.getChildFile ("take/Audio Files/Track_01.punchbase.wav").existsAsFile(),
                "a sidecar stayed behind on the backup");
    }

    void emptyPrimaryKeepsCopiesPunch()
    {
        beginTest ("CAP-02: a copy never deletes a punch file that holds frames, even when the primary's holds none");
        PunchRun run;
        if (! recordBase (run)) return;
        MultitrackRecorder rec;
        const auto primary = run.dirs.primaryTake();
        const auto problems = punch (run, rec, {}, { 0, 1 }, [primary]
        {
            // The primary's punch file, read back as a valid WAV of 0 frames.
            primary.deleteFile();
            juce::WavAudioFormat wav;
            std::unique_ptr<juce::AudioFormatWriter> (wav.createWriterFor (
                primary.createOutputStream().release(), fix20261205cap::kRate, 1, 24, {}, 0));
        });
        expect (fix20261205cap::PunchDirs::bytesOf (run.dirs.backupTake()) == run.backupBase,
                "the backup's take does not agree with the primary's");
        expectEquals (fix20261205cap::PunchDirs::archivedFrames (run.dirs.backup.getChildFile ("take")),
                      (juce::int64) PunchRun::kPunchBlocks * kBlock,
                      "the backup deleted the punch it held instead of archiving it");
        expect (problems.contains ("Backup"), "the banner did not say the backup kept its punch apart: " + problems);
    }

    void emptyPunchStaysClean()
    {
        beginTest ("CAP-02: a punch stopped before any audio leaves every copy as it was, with nothing archived");
        PunchRun run;
        if (! recordBase (run)) return;
        MultitrackRecorder rec;
        const auto problems = punch (run, rec, {}, {}, {}, false);
        expect (! rec.hasPunchSpliceFailed(), "an empty punch was reported as a failed splice");
        expect (fix20261205cap::PunchDirs::bytesOf (run.dirs.primaryTake()) == run.primaryBase);
        expect (fix20261205cap::PunchDirs::bytesOf (run.dirs.backupTake()) == run.backupBase);
        expect (! run.dirs.backup.getChildFile ("take/Session File Backups").findChildFiles (
                     juce::File::findFiles, true, "Track_01*.wav").size(), "an empty punch was archived");
        expect (problems.isEmpty(), "an empty punch left a problem: " + problems);
    }

    // ── CAP-03 ─────────────────────────────────────────────────────────
    void formatDuringTheSave()
    {
        beginTest ("CAP-03: Session Format & Recording applied while the last take is saved says so and changes "
                   "nothing; applied again afterwards, it takes");
        fix20261205cap::dismissModals();
        fix20261205cap::Folder session;
        AudioEngine engine;
        fix20261205cap::readyStrips (engine, 1);
        auto& recorder = engine.getRecorder();
        expect (fix20261205cap::settersAcceptOutLoud (recorder), "an idle recorder's setters do not say they took it");
        expect (engine.startRecording (session.dir), recorder.getStartError());
        fix20261205cap::Clock clock { engine, 1 };
        clock.blocks (20, 0.25f);
        auto gate = std::make_shared<juce::WaitableEvent>();
        recorder.beforeFinalizationForTests = [gate] { gate->wait (15000); };
        expect (engine.stopRecordingAsync ({}), "setup: STOP");
        expect (engine.isCaptureFinalizing() && recorder.isFinalizing(), "setup: the take is not being saved");

        expect (fix20261205cap::settersRefuseOutLoud (recorder),
                "the recorder refused the format or pre-roll during the save without saying so");
        expect (recorder.getCaptureFormat() == CaptureFormat::Wav24 && recorder.getPreRollSeconds() == 0);

        SessionSettingsDialog::launch (engine, {}, {});
        auto c = fix20261205cap::findSettings();
        expect (c.format != nullptr && c.preRoll != nullptr && c.apply != nullptr, "setup: the dialog's controls");
        if (c.format != nullptr && c.preRoll != nullptr && c.apply != nullptr)
        {
            c.format->setSelectedId (3, juce::sendNotificationSync);     // FLAC
            c.preRoll->setSelectedId (11, juce::dontSendNotification);   // 10 s
            c.apply->onClick();
            const bool stillOpen = fix20261205cap::modalCount() > 0;
            const auto said = fix20261205cap::findSettings().labels.joinIntoString (" | ");
            expect (stillOpen, "Apply during the save closed the dialog as if it had worked");
            expect (said.contains ("saved"), "the dialog did not say why nothing changed: " + said);
            expect (recorder.getCaptureFormat() == CaptureFormat::Wav24 && recorder.getPreRollSeconds() == 0,
                    "part of the dialog applied during the save");
        }

        gate->signal();
        expect (fix20261205cap::pumpUntil ([&engine] { return ! engine.isCaptureFinalizing(); }), "setup: the save");
        c = fix20261205cap::findSettings();
        if (c.apply != nullptr)
        {
            c.apply->onClick();
            expect (fix20261205cap::pumpUntil ([] { return fix20261205cap::modalCount() == 0; }, 2000),
                    "Apply after the save did not close the dialog");
            expect (recorder.getCaptureFormat() == CaptureFormat::Flac24, "the format did not take after the save");
            expectEquals (recorder.getPreRollSeconds(), 10, "the pre-roll did not take after the save");
        }
        fix20261205cap::dismissModals();
        recorder.beforeFinalizationForTests = {};
        recorder.setCaptureFormat (CaptureFormat::Wav24);
        recorder.setPreRollSeconds (0);
    }

    // ── CAP-04 ─────────────────────────────────────────────────────────
    static bool writeLevel (const juce::File& file, float level)
    {
        file.getParentDirectory().createDirectory();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (file.createOutputStream().release(),
                                                                         fix20261205cap::kRate, 1, 24, {}, 0));
        if (w == nullptr) return false;
        juce::AudioBuffer<float> b (1, 64);
        juce::FloatVectorOperations::fill (b.getWritePointer (0), level, 64);
        return w->writeFromAudioSampleBuffer (b, 0, 64);
    }

    static float levelOf (const juce::File& file)
    {
        const auto data = fix20261205cap::readAll (file);
        return data.getNumSamples() > 0 ? data.getSample (0, 0) : -1.0f;
    }

    static juce::File journalOf (const juce::File& session)
    {
        const auto dirs = session.getChildFile ("Session File Backups")
                              .findChildFiles (juce::File::findDirectories, false, "reorder_*");
        return dirs.isEmpty() ? juce::File() : dirs.getFirst().getChildFile ("journal.json");
    }

    // The state a crash mid strip-move leaves: the two tracks swapped and not committed.
    bool interruptedSwap (const juce::File& session)
    {
        const auto audio = session.getChildFile ("Audio Files");
        if (! (writeLevel (audio.getChildFile ("Track_01.wav"), 0.1f) && writeLevel (audio.getChildFile ("Track_02.wav"), 0.2f)
               && session.getChildFile ("Show.zfproj").replaceWithText ("{\"before\": true}")))
            return false;
        TrackFileTransaction tx;
        const bool begun = tx.begin (session, { { audio.getChildFile ("Track_01.wav"), audio.getChildFile ("Track_02.wav") },
                                                { audio.getChildFile ("Track_02.wav"), audio.getChildFile ("Track_01.wav") } });
        session.getChildFile ("Show.zfproj").replaceWithText ("{\"before\": false}");
        return begun && std::abs (levelOf (audio.getChildFile ("Track_01.wav")) - 0.2f) < 0.001f;
    }

    void expectPutBack (const juce::File& session, const juce::String& what)
    {
        const auto audio = session.getChildFile ("Audio Files");
        expect (TrackFileTransaction::recover (session), what + ": the interrupted move was not put back");
        expectWithinAbsoluteError (levelOf (audio.getChildFile ("Track_01.wav")), 0.1f, 0.001f, what + ": Track 1");
        expectWithinAbsoluteError (levelOf (audio.getChildFile ("Track_02.wav")), 0.2f, 0.001f, what + ": Track 2");
        expect (session.getChildFile ("Show.zfproj").loadFileAsString().contains ("true"),
                what + ": the session document was not put back");
        expectEquals (juce::JSON::parse (journalOf (session)).getProperty ("phase", {}).toString(),
                      juce::String ("recovered"), what);
    }

    void journalFollowsTheSession()
    {
        beginTest ("CAP-04: a strip move's journal names its files by where they sit in the session");
        {
            const auto root = fix20261205cap::tempDir ("journal");
            const auto session = root.getChildFile ("Show");
            expect (interruptedSwap (session), "setup: the interrupted move");
            const auto journal = juce::JSON::parse (journalOf (session));
            int absolute = 0;
            for (const auto* list : { journal.getProperty ("moves", {}).getArray(),
                                      journal.getProperty ("metadata", {}).getArray() })
                if (list != nullptr)
                    for (const auto& entry : *list)
                        if (auto* o = entry.getDynamicObject())
                            for (const auto& property : o->getProperties())
                                if (juce::File::isAbsolutePath (property.value.toString())) ++absolute;
            expectEquals (absolute, 0, "the journal holds absolute paths, which break when the folder moves");
            root.deleteRecursively();
        }

        beginTest ("CAP-04: a strip move a crash cut short is put back after the session folder was renamed");
        {
            const auto root = fix20261205cap::tempDir ("journal");
            const auto session = root.getChildFile ("Show");
            expect (interruptedSwap (session), "setup: the interrupted move");
            const auto moved = root.getChildFile ("Show renamed");
            expect (session.moveFileTo (moved), "setup: renaming the session folder");
            expectPutBack (moved, "renamed");
            root.deleteRecursively();
        }

        beginTest ("CAP-04: a journal written with absolute paths (before this fix) is put back after the folder moved");
        {
            const auto root = fix20261205cap::tempDir ("journal");
            const auto session = root.getChildFile ("Show");
            expect (interruptedSwap (session), "setup: the interrupted move");
            // Rewrite it as the earlier builds wrote it: every path absolute.
            const auto journalFile = journalOf (session);
            const auto journalDir = journalFile.getParentDirectory();
            auto journal = juce::JSON::parse (journalFile);
            const auto absolute = [] (const juce::var& path, const juce::File& base)
            {
                const auto text = path.toString();
                return juce::File::isAbsolutePath (text) ? text : base.getChildFile (text).getFullPathName();
            };
            if (auto* moves = journal.getProperty ("moves", {}).getArray())
                for (auto& m : *moves)
                    if (auto* o = m.getDynamicObject())
                    {
                        o->setProperty ("source", absolute (m["source"], session));
                        o->setProperty ("dest",   absolute (m["dest"], session));
                        o->setProperty ("temp",   absolute (m["temp"], journalDir));
                    }
            if (auto* metadata = journal.getProperty ("metadata", {}).getArray())
                for (auto& m : *metadata)
                    if (auto* o = m.getDynamicObject())
                    {
                        o->setProperty ("source", absolute (m["source"], session));
                        o->setProperty ("backup", absolute (m["backup"], journalDir));
                    }
            expect (journalFile.replaceWithText (juce::JSON::toString (journal)));
            const auto moved = root.getChildFile ("Elsewhere").getChildFile ("Show 1");
            moved.getParentDirectory().createDirectory();
            expect (session.moveFileTo (moved), "setup: moving the session folder");
            expectPutBack (moved, "an old journal, moved");
            root.deleteRecursively();
        }

        beginTest ("CAP-04: a journal path that leads out of the session is still refused");
        {
            const auto root = fix20261205cap::tempDir ("journal");
            const auto session = root.getChildFile ("Show");
            expect (interruptedSwap (session), "setup: the interrupted move");
            const auto outside = root.getChildFile ("outside.wav");
            expect (writeLevel (outside, 0.7f));
            const auto journalFile = journalOf (session);
            auto journal = juce::JSON::parse (journalFile);
            if (auto* moves = journal.getProperty ("moves", {}).getArray())
                if (auto* o = moves->getReference (0).getDynamicObject())
                    o->setProperty ("source", "../outside.wav");
            expect (journalFile.replaceWithText (juce::JSON::toString (journal)));
            expect (! TrackFileTransaction::recover (session), "a journal that leads out of the session was followed");
            expectWithinAbsoluteError (levelOf (outside), 0.7f, 0.001f, "a file outside the session was touched");
            root.deleteRecursively();
        }
    }

    // ── CAP-05 ─────────────────────────────────────────────────────────
    void copyPunchNeverOpened()
    {
        beginTest ("CAP-05: a backup whose punch file never opened keeps its take and says its drive refused "
                   "the file, not that its capture has a gap");
        PunchRun run;
        if (! recordBase (run)) return;
        MultitrackRecorder rec;
        auto done = std::make_shared<std::atomic<bool>> (false);
        // What a punch file the backup's drive refused leaves: no file, no
        // part, the track failed at its open.
        const auto problems = punch (run, rec, [done] (Copy& copy)
        {
            if (copy.copyIndex != 1 || done->exchange (true)) return;
            auto& t = copy.tracks[0];
            const auto fresh = t.partFiles.isEmpty() ? juce::File() : t.baseFile.getSiblingFile (t.partFiles[0]);
            t.writer.reset();
            fresh.deleteFile();
            t.partFiles.clear();
            std::erase_if (copy.stampedParts, [&fresh] (const auto& part) { return part.file == fresh; });
            copy.failTrackAtOpen (t);
        }, { 0 });
        expect (! rec.hasPunchSpliceFailed(), "the backup's failure cost the primary its punch");
        expect (fix20261205cap::PunchDirs::bytesOf (run.dirs.primaryTake()) != run.primaryBase,
                "setup: the primary did not take the punch");
        expect (fix20261205cap::PunchDirs::bytesOf (run.dirs.backupTake()) == run.backupBase,
                "the backup did not keep its pre-punch take");
        expect (rec.hasBackupFailed(), "the backup was not reported failed");
        expect (problems.contains ("Backup kept its pre-punch take"), "the banner did not name the backup: " + problems);
        expect (! problems.contains ("gap"), "a file the drive refused was called a gap: " + problems);
        expect (problems.contains ("could not be created"), "the banner did not say the file never opened: " + problems);
    }

    void copyPunchWriteFailed()
    {
        beginTest ("CAP-05: a backup whose punch write failed says so, not that its capture has a gap");
        PunchRun run;
        if (! recordBase (run)) return;
        MultitrackRecorder rec;
        const auto problems = punch (run, rec, failFirstWriteOf (1), { 0 });
        expect (! rec.hasPunchSpliceFailed(), "the backup's failure cost the primary its punch");
        expect (fix20261205cap::PunchDirs::bytesOf (run.dirs.backupTake()) == run.backupBase,
                "the backup did not keep its pre-punch take");
        expect (problems.contains ("Backup kept its pre-punch take"), "the banner did not name the backup: " + problems);
        expect (! problems.contains ("gap"), "a failed write was called a gap: " + problems);
        expect (problems.contains ("writing"), "the banner did not say the write failed: " + problems);
    }
};

static Fix20261205CapTests fix20261205CapTests;
}
