// Main window, pre-flight, keys, help, toasts, exports, QC and markers: the
// fixes from the 2026-12-05 round (team mainui).
//
// - MAIN-03: a SMART reading belongs to a drive by its volume id, so a take
//   that starts in a new folder on the internal disk keeps it.
// - MAIN-04 / MAIN-05: pre-flight says an open session's folder is missing,
//   reads a sessions folder not made yet from its parent, and never leaves the
//   speed row out without saying why.
// - MAIN-06 / MAIN-08: Option+Shift+1-4 stores a zoom preset as macOS delivers
//   it, and the tour names Option+R.
// - DLG-04: "Tap STOP again" puts an error toast back in line.
// - EXP-01: a marker save that fails is kept, told and written again, and one
//   stuck on a drive holds up no other session's markers.
// - EXP-02 .. EXP-06: the song export line, Detect Songs and muted clips, the
//   QC noise floor, 16-bit dither, and QC / Detect Songs Cancel and progress.
//
// SMART answers come from MainComponent::smartQueryForTests, so diskutil is
// never launched.

#include "../UI/MainComponent.h"
#include "../UI/PreflightDialog.h"
#include "../UI/Toast.h"
#include "../Audio/Markers.h"
#include "../Audio/QcAnalyzer.h"
#include "../Audio/SettingsFile.h"
#include "../Audio/SongDetector.h"
#include "../Audio/SongExport.h"
#include "../Audio/TrackExporter.h"
#include "SilentAudioDevice.h"

#include <CoreFoundation/CoreFoundation.h>

#include <cmath>
#include <functional>
#include <map>
#include <mutex>

namespace zynforge
{
namespace fix1205main
{
    constexpr double kRate  = 48000.0;
    constexpr int    kBlock = 256;
    constexpr int    kVerified = (int) MultitrackRecorder::SmartStatus::Verified;
    constexpr int    kFailing  = (int) MultitrackRecorder::SmartStatus::Failing;

    inline juce::File tempDir (const juce::String& tag)
    {
        return juce::File::getSpecialLocation (juce::File::tempDirectory)
            .getChildFile ("zf-main1205-" + tag + "-" + juce::Uuid().toString());
    }

    inline bool pumpUntil (const std::function<bool()>& done, int timeoutMs = 6000)
    {
        const auto end = juce::Time::getMillisecondCounterHiRes() + timeoutMs;
        while (! done() && juce::Time::getMillisecondCounterHiRes() < end)
            CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.005, true);
        return done();
    }

    inline void pumpFor (int ms)
    {
        const auto end = juce::Time::getMillisecondCounterHiRes() + ms;
        while (juce::Time::getMillisecondCounterHiRes() < end)
            CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.005, true);
    }

    inline int modalCount() { return juce::ModalComponentManager::getInstance()->getNumModalComponents(); }

    inline void dismissModals()
    {
        while (auto* modal = juce::Component::getCurrentlyModalComponent())
            modal->exitModalState (0);
        pumpUntil ([] { return modalCount() == 0; }, 2000);
    }

    inline void walk (juce::Component& c, const std::function<void (juce::Component&)>& fn)
    {
        for (auto* child : c.getChildren())
        {
            fn (*child);
            walk (*child, fn);
        }
    }

    // A WAV of `samples` frames, each channel from `value (frame)`, at `bits`
    // (32 = float). Integer files are written from int32s, so a 24-bit value
    // lands exactly.
    inline bool writeWav (const juce::File& file, int bits, double rate, juce::int64 samples,
                          const std::function<double (juce::int64)>& value, int channels = 1)
    {
        file.getParentDirectory().createDirectory();
        file.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> writer (wav.createWriterFor (
            file.createOutputStream().release(), rate, (unsigned int) channels, bits, {}, 0));
        if (writer == nullptr) return false;
        constexpr int chunk = 8192;
        juce::AudioBuffer<float> floats (channels, chunk);
        std::vector<std::vector<int>> ints ((size_t) channels, std::vector<int> ((size_t) chunk));
        std::vector<const int*> intPtrs ((size_t) channels + 1, nullptr);
        for (int c = 0; c < channels; ++c) intPtrs[(size_t) c] = ints[(size_t) c].data();
        for (juce::int64 at = 0; at < samples; at += chunk)
        {
            const int n = (int) juce::jmin ((juce::int64) chunk, samples - at);
            for (int c = 0; c < channels; ++c)
                for (int i = 0; i < n; ++i)
                {
                    const double v = value (at + i);
                    floats.setSample (c, i, (float) v);
                    // Full scale 2^31, as JUCE's readers give an int sample.
                    ints[(size_t) c][(size_t) i] = (int) juce::jlimit (-2147483648.0, 2147483647.0,
                                                                        std::round (v * 2147483648.0));
                }
            const bool ok = bits == 32 ? writer->writeFromAudioSampleBuffer (floats, 0, n)
                                       : writer->write (intPtrs.data(), n);
            if (! ok) return false;
        }
        return true;
    }

    // Every sample of channel 0 as a 16-bit step count (the file's own value
    // for a 16-bit file).
    inline std::vector<int> readSixteenBitSteps (const juce::File& file)
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));
        std::vector<int> out;
        if (reader == nullptr) return out;
        const auto length = (int) reader->lengthInSamples;
        std::vector<int> left ((size_t) length), right ((size_t) length);
        int* dest[] { left.data(), right.data() };
        if (! reader->read (dest, juce::jmin (2, (int) reader->numChannels), 0, length, false)) return out;
        for (const int v : left) out.push_back (v >> 16);
        return out;
    }

    inline std::vector<int> readRawInts (const juce::File& file)
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (file));
        std::vector<int> out;
        if (reader == nullptr) return out;
        out.resize ((size_t) reader->lengthInSamples);
        int* dest[] { out.data() };
        if (! reader->read (dest, 1, 0, (int) reader->lengthInSamples, false)) out.clear();
        return out;
    }

    inline double meanOf (const std::vector<int>& v, size_t from = 0, size_t to = 0)
    {
        if (to == 0 || to > v.size()) to = v.size();
        if (from >= to) return 0.0;
        double sum = 0.0;
        for (size_t i = from; i < to; ++i) sum += v[i];
        return sum / (double) (to - from);
    }

    inline bool fileSays (const juce::File& file, const juce::String& text)
    {
        return file.loadFileAsString().contains (text);
    }
}

class Fix20261205MainTests final : public juce::UnitTest
{
public:
    Fix20261205MainTests() : juce::UnitTest ("Fixes 2026-12-05 main", "zynforge") {}

    void runTest() override
    {
        AudioEngine::setTestModeSkipAudioInit (true);
        MainComponent::s_testConstruct = true;
        const juce::ScopeGuard restoreTestMode { []
        {
            MainComponent::s_testConstruct = false;
            AudioEngine::setTestModeSkipAudioInit (false);
        } };

        stopPromptKeepsTheErrorToast();     // DLG-04
        markerWriteStuckOnOneDrive();       // EXP-01
        failedMarkerSaveIsRetried();        // EXP-01
        failedIdleMarkerSaveIsKept();       // EXP-01
        owedMarkersAreTriedAtQuit();        // EXP-01
        songExportSaysEveryWarning();       // EXP-02
        songScanSkipsMutedClips();          // EXP-03
        qcNoiseFloorSkipsDigitalSilence();  // EXP-04
        sixteenBitExportsAreDithered();     // EXP-05
        {
            MainComponent main;
            testaudio::useSilentDevice (main.engine);
            main.setSize (1320, 820);
            smartStaysOnTheInternalDisk (main);       // MAIN-03
            preflightNamesTheMissingFolder (main);    // MAIN-04
            preflightReadsANewSessionsFolder (main);  // MAIN-05
            zoomPresetStoresOnShiftedDigits (main);   // MAIN-06
            tourNamesOptionR (main);                  // MAIN-08
            markerTroubleReachesTheWindow (main);     // EXP-01
            qcCanBeCancelled (main);                  // EXP-06
            qcShowsProgress (main);                   // EXP-06
            songDetectionShowsProgress (main);        // EXP-06
        }
    }

private:
    using Steps = std::shared_ptr<const std::function<void()>>;

    // ── Window helpers ─────────────────────────────────────────────────────
    struct FakeSmart
    {
        MainComponent& main;
        std::mutex lock;
        juce::Array<juce::File> asked;
        std::atomic<int> answer { fix1205main::kVerified };

        explicit FakeSmart (MainComponent& m) : main (m)
        {
            std::atomic_store (&MainComponent::smartQueryForTests,
                std::make_shared<const std::function<int (const juce::File&)>> ([this] (const juce::File& folder)
                {
                    {
                        const std::lock_guard<std::mutex> hold (lock);
                        asked.add (folder);
                    }
                    return answer.load();
                }));
        }

        ~FakeSmart()
        {
            settle();
            std::atomic_store (&MainComponent::smartQueryForTests,
                               std::shared_ptr<const std::function<int (const juce::File&)>>());
        }

        bool settle (int timeoutMs = 6000)
        {
            const bool done = fix1205main::pumpUntil ([this] { return ! main.smartQueryInFlight.load(); }, timeoutMs);
            fix1205main::pumpFor (20);
            return done;
        }

        bool wasAsked (const juce::File& folder)
        {
            const std::lock_guard<std::mutex> hold (lock);
            return asked.contains (folder);
        }
    };

    // A session made but not recorded yet, with `tracks` armed.
    struct Session
    {
        MainComponent& main;
        juce::File dir;

        Session (MainComponent& m, const juce::String& tag, int tracks = 2)
            : main (m), dir (fix1205main::tempDir (tag))
        {
            for (auto* name : { "Audio Files", "Export Files", "Session File Backups" })
                dir.getChildFile (name).createDirectory();
            auto& engine = main.engine;
            engine.clearSessionState();
            main.forgetSessionUiState();
            main.condemnAllStrips();
            engine.setActiveSessionDir (dir);
            engine.claimMixerFor (dir);
            engine.setStripCount (tracks);
            for (int t = 0; t < tracks; ++t) engine.setTrackArmed (t, true);
            main.pendingSampleRate = fix1205main::kRate;
            engine.setSessionSampleRate (fix1205main::kRate);
            main.lastTrackCount = -1;
            engine.prepareForTests (fix1205main::kRate, fix1205main::kBlock);
        }

        ~Session()
        {
            auto& engine = main.engine;
            if (engine.isRecording()) engine.stopRecording();
            fix1205main::pumpUntil ([&engine] { return ! engine.isCaptureFinalizing(); });
            engine.stopPlayback();
            engine.clearSessionState();
            main.forgetSessionUiState();
            main.condemnAllStrips();
            engine.setStripCount (0);
            engine.clearAllStripOverrides();
            main.sampleRateWarning.clear();
            main.srMismatchWarned = 0.0;
            main.updateCaptureWarnings (EngineStatus());
            main.lastTrackCount = -1;
            MultitrackRecorder::deleteSessionAfterCancellingReports (dir);
            dir.deleteRecursively();
        }
    };

    // A session whose strips hold a short take each, loaded for QC and songs.
    struct ShowWithTakes
    {
        MainComponent& main;
        juce::File dir { fix1205main::tempDir ("show") };

        ShowWithTakes (MainComponent& m, int tracks) : main (m)
        {
            dir.getChildFile ("Export Files").createDirectory();
            for (int t = 1; t <= tracks; ++t)
                fix1205main::writeWav (dir.getChildFile ("Audio Files").getChildFile (juce::String::formatted ("Track_%02d.wav", t)),
                                       24, fix1205main::kRate, (juce::int64) fix1205main::kRate * 2,
                                       [] (juce::int64 i) { return (i / 4800) % 2 == 0 ? 0.25 : 0.0; });
            auto& engine = main.engine;
            engine.clearSessionState();
            main.forgetSessionUiState();
            main.condemnAllStrips();
            engine.clearAllStripOverrides();
            engine.prepareForTests (fix1205main::kRate, 512);
            engine.setStripCount (tracks);
            engine.setActiveSessionDir (dir);
            engine.claimMixerFor (dir);
            engine.loadSession (dir);
            engine.setStripCount (tracks);
        }

        ~ShowWithTakes()
        {
            fix1205main::pumpUntil ([this] { return ! main.analysisBusy.load(); }, 10000);
            fix1205main::dismissModals();
            auto& engine = main.engine;
            engine.clearSessionState();
            main.forgetSessionUiState();
            main.condemnAllStrips();
            engine.setStripCount (0);
            engine.clearAllStripOverrides();
            main.lastTrackCount = -1;
            dir.deleteRecursively();
        }
    };

    static void idleTicks (MainComponent& main, int count)
    {
        for (int i = 0; i < count; ++i)
            main.updateClockAndDiskCadence (fix1205main::kRate);
    }

    static std::vector<PreflightRow> preflightRows (MainComponent& main)
    {
        fix1205main::dismissModals();
        main.showPreflightChecklist();
        std::vector<PreflightRow> rows;
        if (auto* window = dynamic_cast<juce::DialogWindow*> (juce::Component::getCurrentlyModalComponent()))
            if (auto* list = dynamic_cast<PreflightDialog*> (window->getContentComponent()))
                rows = list->getRows();
        fix1205main::dismissModals();
        return rows;
    }

    static const PreflightRow* rowStarting (const std::vector<PreflightRow>& rows, const juce::String& item)
    {
        for (const auto& row : rows)
            if (row.item.startsWith (item)) return &row;
        return nullptr;
    }

    // The id of the first item whose text starts with `prefix`, anywhere in the menu.
    static int menuItemId (const juce::PopupMenu& menu, const juce::String& prefix, juce::String* text = nullptr)
    {
        for (juce::PopupMenu::MenuItemIterator it (menu, true); it.next();)
        {
            const auto& item = it.getItem();
            if (item.itemID != 0 && item.text.startsWith (prefix))
            {
                if (text != nullptr) *text = item.text;
                return item.itemID;
            }
        }
        return 0;
    }

    // Holds the analysis worker at its `holdAt`th step until released.
    struct HeldSteps
    {
        std::shared_ptr<juce::WaitableEvent> entered { std::make_shared<juce::WaitableEvent> (true) };
        std::shared_ptr<juce::WaitableEvent> release { std::make_shared<juce::WaitableEvent> (true) };
        std::shared_ptr<std::atomic<int>> steps { std::make_shared<std::atomic<int>> (0) };

        explicit HeldSteps (int holdAt)
        {
            std::atomic_store (&MainComponent::analysisStepForTests,
                std::make_shared<const std::function<void()>> ([holdAt, e = entered, r = release, s = steps]
                {
                    if (s->fetch_add (1) + 1 == holdAt)
                    {
                        e->signal();
                        r->wait (10000);
                    }
                }));
        }

        ~HeldSteps()
        {
            release->signal();
            std::atomic_store (&MainComponent::analysisStepForTests, Steps());
        }

        bool reached (int timeoutMs = 6000)
        {
            return fix1205main::pumpUntil ([this] { return entered->wait (0); }, timeoutMs);
        }
    };

    // ── DLG-04 ─────────────────────────────────────────────────────────────
    void stopPromptKeepsTheErrorToast()
    {
        beginTest ("DLG-04: Tap STOP again puts the error toast it covers back in line");
        Toast toast;
        toast.setBounds (0, 0, 320, 60);
        const juce::String error ("! Markers could not be saved to Show -- reconnect its drive");
        const juce::String prompt ("Tap STOP again to end the recording");
        toast.show (error, Toast::Kind::Error);
        expectEquals (toast.getCurrentMessage(), error);
        toast.showNow (prompt, Toast::Kind::Warning);
        expectEquals (toast.getCurrentMessage(), prompt, "the prompt did not go first");
        expect (toast.isWaiting (error), "the error toast on screen was thrown away for good");

        toast.showNow (prompt, Toast::Kind::Warning);
        expect (! toast.isWaiting (prompt), "the prompt put itself in line behind itself");
        expect (toast.isWaiting (error), "a second tap lost the error");

        Toast quiet;
        quiet.setBounds (0, 0, 320, 60);
        quiet.show ("3 strips selected");
        quiet.showNow (prompt, Toast::Kind::Warning);
        expect (! quiet.isWaiting ("3 strips selected"), "neutral news was kept as if it mattered");
    }

    // ── EXP-01 ─────────────────────────────────────────────────────────────
    void markerWriteStuckOnOneDrive()
    {
        beginTest ("EXP-01: a marker write stuck on one session's drive holds up no other session's markers");
        const auto first = fix1205main::tempDir ("markers-stuck");
        const auto second = fix1205main::tempDir ("markers-other");
        expect (first.createDirectory().wasOk() && second.createDirectory().wasOk());
        auto entered = std::make_shared<juce::WaitableEvent> (true);
        auto release = std::make_shared<juce::WaitableEvent> (true);
        auto writes = std::make_shared<std::atomic<int>> (0);
        {
            MarkersManager markers;
            markers.deferDiskWhile = [] { return true; };
            markers.setBeforeDeferredWriteForTests ([entered, release, writes]
            {
                if (writes->fetch_add (1) == 0)
                {
                    entered->signal();
                    release->wait (20000);
                }
            });
            markers.setContext (first, fix1205main::kRate);
            markers.drop (100, "Opener");
            expect (entered->wait (5000), "setup: the first write never started");
            markers.drop (200, "Second");            // waits behind the stuck write
            markers.setContext (second, fix1205main::kRate);
            markers.drop (300, "Encore");
            const auto secondFile = second.getChildFile ("markers.json");
            expect (fix1205main::pumpUntil ([&] { return fix1205main::fileSays (secondFile, "Encore"); }, 5000),
                    "a write stuck on one drive held up another session's markers");
            release->signal();
            const auto firstFile = first.getChildFile ("markers.json");
            expect (fix1205main::pumpUntil ([&] { return fix1205main::fileSays (firstFile, "Second"); }, 5000),
                    "the stuck session's newest markers were dropped for the other session's");
            expect (fix1205main::fileSays (firstFile, "Opener"));
            markers.setBeforeDeferredWriteForTests ({});
        }
        release->signal();
        first.deleteRecursively();
        second.deleteRecursively();
    }

    struct Told { juce::File dir; bool saved; };

    void failedMarkerSaveIsRetried()
    {
        beginTest ("EXP-01: a marker save the drive did not take is told, kept and written again when it is back");
        const auto dir = fix1205main::tempDir ("markers-retry");
        expect (dir.createDirectory().wasOk());
        {
            MarkersManager markers;
            markers.setRetryDelayForTests (20);
            std::vector<Told> told;
            markers.onSaveTrouble = [&told] (const juce::File& d, bool saved) { told.push_back ({ d, saved }); };
            markers.deferDiskWhile = [] { return true; };   // a take is on disk
            markers.setContext (dir, fix1205main::kRate);
            expect (dir.deleteRecursively());                // the drive dropped out
            markers.drop (100, "Kept");
            expect (fix1205main::pumpUntil ([&told] { return ! told.empty(); }, 5000), "a failed marker save was never told");
            if (! told.empty())
            {
                expect (told.front().dir == dir && ! told.front().saved);
            }
            expect (markers.owedFolders().contains (dir), "the failed list is not owed to its folder");
            expect (markers.getCount() == 1, "the marker left memory");

            // Told once, not on every retry.
            for (int i = 0; i < 5; ++i) { markers.retryOwedWrites(); fix1205main::pumpFor (40); }
            expectEquals ((int) told.size(), 1, "the same failure was told on every retry");

            expect (dir.createDirectory().wasOk());          // the drive is back
            const auto file = dir.getChildFile ("markers.json");
            expect (fix1205main::pumpUntil ([&] { markers.retryOwedWrites(); return fix1205main::fileSays (file, "Kept"); }, 5000),
                    "the list was never written again once the drive was back");
            expect (fix1205main::pumpUntil ([&told] { return told.size() >= 2; }, 5000), "the landing was not told");
            if (told.size() >= 2) expect (told.back().saved && told.back().dir == dir);
            expect (markers.owedFolders().isEmpty(), "a landed list is still owed");
        }
        dir.deleteRecursively();
    }

    void failedIdleMarkerSaveIsKept()
    {
        beginTest ("EXP-01: a marker save that fails between takes is told and written again too");
        const auto dir = fix1205main::tempDir ("markers-idle");
        expect (dir.createDirectory().wasOk());
        {
            MarkersManager markers;
            markers.setRetryDelayForTests (20);
            std::vector<Told> told;
            markers.onSaveTrouble = [&told] (const juce::File& d, bool saved) { told.push_back ({ d, saved }); };
            markers.setContext (dir, fix1205main::kRate);
            expect (dir.deleteRecursively());
            markers.drop (100, "Between songs");
            expect (fix1205main::pumpUntil ([&told] { return ! told.empty(); }, 2000), "a failed save between takes was not told");
            expect (markers.owedFolders().contains (dir), "a failed save between takes is not owed");
            // Reopened in this run, the folder shows the list it is owed.
            markers.setContext (fix1205main::tempDir ("elsewhere"), fix1205main::kRate);
            markers.setContext (dir, fix1205main::kRate);
            expectEquals (markers.getCount(), 1, "the owed list did not read back");

            expect (dir.createDirectory().wasOk());
            const auto file = dir.getChildFile ("markers.json");
            expect (fix1205main::pumpUntil ([&] { markers.retryOwedWrites(); return fix1205main::fileSays (file, "Between songs"); }, 5000),
                    "a failed save between takes was never written again");
        }
        dir.deleteRecursively();
    }

    void owedMarkersAreTriedAtQuit()
    {
        beginTest ("EXP-01: at quit an owed list is tried once more, and a dead drive costs a bounded wait");
        const auto dir = fix1205main::tempDir ("markers-quit");
        expect (dir.createDirectory().wasOk());
        {
            MarkersManager markers;
            markers.setRetryDelayForTests (60000);           // no retry from the clock
            markers.setContext (dir, fix1205main::kRate);
            expect (dir.deleteRecursively());
            markers.drop (100, "Last song");
            expect (markers.owedFolders().contains (dir));
            expect (dir.createDirectory().wasOk());
            expect (markers.flushOwedWrites (3000), "the quit flush did not land a list the drive now takes");
            expect (fix1205main::fileSays (dir.getChildFile ("markers.json"), "Last song"));
        }
        {
            auto release = std::make_shared<juce::WaitableEvent> (true);
            MarkersManager markers;
            markers.setRetryDelayForTests (60000);
            markers.setContext (dir, fix1205main::kRate);
            markers.deferDiskWhile = [] { return true; };
            markers.setBeforeDeferredWriteForTests ([release] { release->wait (20000); });
            markers.drop (200, "Hung");
            const auto started = juce::Time::getMillisecondCounterHiRes();
            expect (! markers.flushOwedWrites (300), "a hung write read as landed");
            expect (juce::Time::getMillisecondCounterHiRes() - started < 2000.0, "the quit flush waited on a hung drive");
            release->signal();
            markers.setBeforeDeferredWriteForTests ({});
        }
        dir.deleteRecursively();
    }

    // ── EXP-02 ─────────────────────────────────────────────────────────────
    void songExportSaysEveryWarning()
    {
        beginTest ("EXP-02: the song export line says a silent mix and a solo even when a file CLIPPED");
        songexport::Outcome outcome;
        outcome.attempted = outcome.written = 6;
        outcome.clippedFiles = 2;
        outcome.silentMixes = 1;
        outcome.soloActive = true;
        auto line = songexport::statusLine (outcome, "Songs");
        expect (line.contains ("CLIPPED"), line);
        expect (line.contains ("SILENT"), "a silent mix was hidden behind CLIPPED: " + line);
        expect (line.containsIgnoreCase ("solo was on"), "the solo was hidden behind CLIPPED: " + line);

        outcome.silentMixes = 0;
        line = songexport::statusLine (outcome, "Songs");
        expect (line.contains ("CLIPPED") && line.containsIgnoreCase ("solo was on"), line);
        expect (! line.contains ("SILENT"), line);

        outcome.clippedFiles = 0;
        outcome.soloActive = false;
        expect (! songexport::statusLine (outcome, "Songs").contains ("WARNING"));
    }

    // ── EXP-03 ─────────────────────────────────────────────────────────────
    void songScanSkipsMutedClips()
    {
        beginTest ("EXP-03: Detect Songs skips a muted or empty clip whose file will not open, as playback does");
        const auto dir = fix1205main::tempDir ("songs-muted");
        const auto take = dir.getChildFile ("Track_01.wav");
        const auto length = (juce::int64) fix1205main::kRate * 4;
        expect (fix1205main::writeWav (take, 24, fix1205main::kRate, length, [] (juce::int64) { return 0.5; }));

        songs::Voice voice;
        voice.ownFile = take;
        voice.channel = 0;
        voice.strip = "strip 1 (Kick)";
        Clip playing;
        playing.fileLengthSamples = length;
        voice.clips.push_back (playing);
        Clip muted;
        muted.audioFile = dir.getChildFile ("Gone.wav");
        muted.sourceChannel = 0;
        muted.muted = true;
        muted.timelineStartSamples = length;
        muted.fileLengthSamples = length;
        voice.clips.push_back (muted);
        Clip empty;
        empty.audioFile = dir.getChildFile ("Also gone.wav");
        empty.sourceChannel = 0;
        empty.timelineStartSamples = length * 2;
        voice.clips.push_back (empty);

        double rate = fix1205main::kRate;
        bool failed = false;
        juce::String unreadable;
        const auto flags = songs::scanVoices ({ voice }, songs::Params(), rate, nullptr, &failed, &unreadable);
        expect (! failed, "a clip that makes no sound failed the scan: " + unreadable);
        expectEquals ((int) flags.size(), 1, "the strip lost its vote");

        // A clip that plays a file that will not open still fails it.
        voice.clips[1].muted = false;
        failed = false;
        unreadable.clear();
        songs::scanVoices ({ voice }, songs::Params(), rate, nullptr, &failed, &unreadable);
        expect (failed, "an audible clip whose file will not open passed");
        dir.deleteRecursively();
    }

    // ── EXP-04 ─────────────────────────────────────────────────────────────
    void qcNoiseFloorSkipsDigitalSilence()
    {
        beginTest ("EXP-04: the QC noise floor is read from the audio, not from a digital-silence lead-in");
        const auto dir = fix1205main::tempDir ("qc-floor");
        const auto file = dir.getChildFile ("Audio Files").getChildFile ("Track_01.wav");
        const auto length = (juce::int64) fix1205main::kRate * 10;
        // 30 % digital zero, then hum and hiss at about -45 dBFS RMS.
        const double amplitude = std::pow (10.0, -45.0 / 20.0) * std::sqrt (3.0);
        auto random = std::make_shared<juce::Random> (1205);
        expect (fix1205main::writeWav (file, 24, fix1205main::kRate, length, [length, amplitude, random] (juce::int64 i)
        {
            if (i < length * 3 / 10) return 0.0;
            return amplitude * (2.0 * random->nextDouble() - 1.0);
        }));
        const auto qc = qc::analyzeFile (file);
        expect (qc.error.isEmpty(), qc.error);
        expect (qc.noiseFloorDb > -49.0f && qc.noiseFloorDb < -41.0f,
                "a channel at -45 dBFS read as " + juce::String (qc.noiseFloorDb, 1) + " dBFS");

        const auto silent = dir.getChildFile ("Audio Files").getChildFile ("Track_02.wav");
        expect (fix1205main::writeWav (silent, 24, fix1205main::kRate, length, [] (juce::int64) { return 0.0; }));
        expectEquals (qc::analyzeFile (silent).noiseFloorDb, -120.0f, "a take of digital silence is silent");
        dir.deleteRecursively();
    }

    // ── EXP-05 ─────────────────────────────────────────────────────────────
    void sixteenBitExportsAreDithered()
    {
        const auto dir = fix1205main::tempDir ("dither");
        constexpr double lsb = 1.0 / 32768.0;
        const auto length = (juce::int64) fix1205main::kRate * 2;
        const auto constant = [] (double v) { return [v] (juce::int64) { return v; }; };
        // Within 0.05 of a step: TPDF dither averages to the input, a floor or
        // a plain round does not.
        const auto averagesTo = [this] (const std::vector<int>& steps, double want, const juce::String& what,
                                        size_t from = 0, size_t to = 0)
        {
            expect (! steps.empty(), what + ": nothing read back");
            const auto mean = fix1205main::meanOf (steps, from, to);
            expect (std::abs (mean - want) < 0.05, what + ": averages " + juce::String (mean, 3)
                                                    + " steps, wanted " + juce::String (want, 2));
        };
        ExportOptions sixteen;
        sixteen.format = ExportFormat::Wav24;
        sixteen.bitsPerSample = 16;
        sixteen.sampleRate = fix1205main::kRate;

        beginTest ("EXP-05: a 24-bit take exported at 16-bit is rounded with TPDF dither");
        {
            const auto up = dir.getChildFile ("up.wav"), down = dir.getChildFile ("down.wav");
            expect (fix1205main::writeWav (up, 24, fix1205main::kRate, length, constant (0.75 * lsb)));
            expect (fix1205main::writeWav (down, 24, fix1205main::kRate, length, constant (-0.25 * lsb)));
            TrackExporter exporter;
            juce::String error;
            expect (exporter.exportTrack (up, dir.getChildFile ("up16"), sixteen, error), error);
            expect (exporter.exportTrack (down, dir.getChildFile ("down16"), sixteen, error), error);
            averagesTo (fix1205main::readSixteenBitSteps (dir.getChildFile ("up16.wav")), 0.75, "+0.75 step");
            averagesTo (fix1205main::readSixteenBitSteps (dir.getChildFile ("down16.wav")), -0.25, "-0.25 step");
        }

        beginTest ("EXP-05: a float take, a rate change, FLAC and a song render are dithered at 16-bit too");
        {
            const auto floating = dir.getChildFile ("float.wav");
            expect (fix1205main::writeWav (floating, 32, fix1205main::kRate, length, constant (0.75 * lsb)));
            TrackExporter exporter;
            juce::String error;
            expect (exporter.exportTrack (floating, dir.getChildFile ("float16"), sixteen, error), error);
            averagesTo (fix1205main::readSixteenBitSteps (dir.getChildFile ("float16.wav")), 0.75, "float source");

            const auto take = dir.getChildFile ("take24.wav");
            expect (fix1205main::writeWav (take, 24, fix1205main::kRate, length, constant (0.75 * lsb)));
            auto converted = sixteen;
            converted.sampleRate = 44100.0;
            expect (exporter.exportTrack (take, dir.getChildFile ("conv16"), converted, error), error);
            const auto conv = fix1205main::readSixteenBitSteps (dir.getChildFile ("conv16.wav"));
            averagesTo (conv, 0.75, "44.1 kHz conversion", conv.size() / 4, conv.size() * 3 / 4);

            auto flac = sixteen;
            flac.format = ExportFormat::Flac24;
            expect (exporter.exportTrack (take, dir.getChildFile ("flac16"), flac, error), error);
            averagesTo (fix1205main::readSixteenBitSteps (dir.getChildFile ("flac16.flac")), 0.75, "FLAC");

            {
                ExportFileStream out (exporter, dir.getChildFile ("song16"), sixteen, fix1205main::kRate, 1);
                expect (out.isOpen());
                juce::AudioBuffer<float> block (1, 4096);
                for (int i = 0; i < 4096; ++i) block.setSample (0, i, (float) (0.75 * lsb));
                for (int b = 0; b < 24; ++b) expect (out.write (block, 4096));
                expect (out.commit (error), error);
            }
            averagesTo (fix1205main::readSixteenBitSteps (dir.getChildFile ("song16.wav")), 0.75, "song render");
        }

        beginTest ("EXP-05: 16-bit takes, 24-bit and float exports stay bit-exact");
        {
            auto random = std::make_shared<juce::Random> (51205);
            const auto noise = [random] (juce::int64) { return 0.3 * (2.0 * random->nextDouble() - 1.0); };
            TrackExporter exporter;
            juce::String error;

            const auto take16 = dir.getChildFile ("take16.wav");
            expect (fix1205main::writeWav (take16, 16, fix1205main::kRate, length, noise));
            expect (exporter.exportTrack (take16, dir.getChildFile ("same16"), sixteen, error), error);
            expect (fix1205main::readRawInts (take16) == fix1205main::readRawInts (dir.getChildFile ("same16.wav")),
                    "a 16-bit take came back changed from a 16-bit export");

            const auto take24 = dir.getChildFile ("noise24.wav");
            expect (fix1205main::writeWav (take24, 24, fix1205main::kRate, length, noise));
            auto twentyFour = sixteen;
            twentyFour.bitsPerSample = 24;
            expect (exporter.exportTrack (take24, dir.getChildFile ("same24"), twentyFour, error), error);
            expect (fix1205main::readRawInts (take24) == fix1205main::readRawInts (dir.getChildFile ("same24.wav")),
                    "a 24-bit export is not bit-exact");

            const auto takeFloat = dir.getChildFile ("noise32.wav");
            expect (fix1205main::writeWav (takeFloat, 32, fix1205main::kRate, length, noise));
            auto floating = sixteen;
            floating.bitsPerSample = 32;
            expect (exporter.exportTrack (takeFloat, dir.getChildFile ("same32"), floating, error), error);
            expect (fix1205main::readRawInts (takeFloat) == fix1205main::readRawInts (dir.getChildFile ("same32.wav")),
                    "a float export is not bit-exact");
        }
        dir.deleteRecursively();
    }

    // ── MAIN-03 ────────────────────────────────────────────────────────────
    void smartStaysOnTheInternalDisk (MainComponent& main)
    {
        beginTest ("MAIN-03: a take that starts in a new folder on the internal disk keeps that disk's SMART reading");
        auto takeDir = fix1205main::tempDir ("smart-take");
        {
            FakeSmart smart (main);
            Session session (main, "smart-boot");
            smart.answer = fix1205main::kFailing;
            main.pollSmartStatusAsync();
            expect (smart.settle(), "the SMART probe never finished");
            expect (smart.wasAsked (session.dir), "setup: the session's drive was not read");

            // RECORD with no session makes a folder of its own on the same disk,
            // which statfs names /System/Volumes/Data.
            expect (takeDir.getChildFile ("Audio Files").createDirectory().wasOk());
            main.engine.setActiveSessionDir (takeDir);
            main.engine.claimMixerFor (takeDir);
            expect (main.engine.startRecording (takeDir), main.engine.getRecorder().getStartError());
            idleTicks (main, 5);
            EngineStatus rolling;
            rolling.recording = true;
            main.updateCaptureWarnings (rolling);
            expect (main.activeCaptureWarning.contains ("SMART FAILING"),
                    "the internal disk's failing reading was dropped when the take started: " + main.activeCaptureWarning);
            main.engine.stopRecording();
            fix1205main::pumpUntil ([&main] { return ! main.engine.isCaptureFinalizing(); });
            smart.answer = fix1205main::kVerified;
            main.pollSmartStatusAsync();
            smart.settle();
            main.updateCaptureWarnings (EngineStatus());
        }
        MultitrackRecorder::deleteSessionAfterCancellingReports (takeDir);
        takeDir.deleteRecursively();
    }

    // ── MAIN-04 ────────────────────────────────────────────────────────────
    void preflightNamesTheMissingFolder (MainComponent& main)
    {
        beginTest ("MAIN-04: pre-flight says an open session's folder is missing and to reconnect its drive");
        Session session (main, "preflight-missing", 1);
        expect (session.dir.deleteRecursively());      // the drive dropped out
        expect (main.sessionFolderIsMissing(), "setup: the session does not read as missing");
        const auto rows = preflightRows (main);
        const auto* active = rowStarting (rows, "Active session");
        expect (active != nullptr, "no Active session row");
        if (active != nullptr)
        {
            expect (active->status == PreflightRow::Status::failed);
            expect (active->value.containsIgnoreCase ("missing") && active->value.containsIgnoreCase ("reconnect"),
                    "the row says " + active->value);
            expect (active->value.contains (session.dir.getFileName()), "the row does not name the folder: " + active->value);
            expect (active->fixLabel != "New", "pre-flight offers a new session for a drive that only needs plugging back in");
        }
        const auto* speed = rowStarting (rows, "Disk write speed");
        expect (speed != nullptr, "the speed row was left out without a word");
    }

    // ── MAIN-05 ────────────────────────────────────────────────────────────
    void preflightReadsANewSessionsFolder (MainComponent& main)
    {
        beginTest ("MAIN-05: pre-flight reads a sessions folder not made yet from its parent, and says why speed is not measured");
        auto& engine = main.engine;
        engine.clearSessionState();
        main.forgetSessionUiState();
        engine.setStripCount (0);
        const auto parent = fix1205main::tempDir ("preflight-root");
        expect (parent.createDirectory().wasOk());
        const auto root = parent.getChildFile ("Shows");   // made by the first RECORD
        auto* props = engine.getAppProps();
        expect (props != nullptr);
        const auto previous = props != nullptr ? props->getValue ("sessionsRoot") : juce::String();
        updateSettings (props, [&root] (juce::PropertiesFile& p) { p.setValue ("sessionsRoot", root.getFullPathName()); });
        const juce::ScopeGuard putBack { [props, previous]
        {
            updateSettings (props, [&previous] (juce::PropertiesFile& p)
            {
                if (previous.isEmpty()) p.removeValue ("sessionsRoot"); else p.setValue ("sessionsRoot", previous);
            });
        } };

        const auto rows = preflightRows (main);
        const auto* disk = rowStarting (rows, "Disk free");
        expect (disk != nullptr, "no Disk free row");
        if (disk != nullptr)
        {
            expect (! disk->value.startsWith ("0.0 GB"), "a folder not made yet reads as a full drive: " + disk->value);
            expect (disk->status != PreflightRow::Status::failed, "a drive with room failed: " + disk->value);
        }
        const auto* speed = rowStarting (rows, "Disk write speed");
        expect (speed != nullptr, "the speed row was left out without a word");
        if (speed != nullptr)
            expect (speed->value.contains (root.getFileName()) || speed->value.contains ("MB/s"),
                    "the speed row does not say what it read: " + speed->value);
        parent.deleteRecursively();
    }

    // ── MAIN-06 ────────────────────────────────────────────────────────────
    void zoomPresetStoresOnShiftedDigits (MainComponent& main)
    {
        beginTest ("MAIN-06: Option+Shift+1-4 stores a zoom preset as macOS delivers it on US and UK keyboards");
        main.switchView (MainComponent::View::Edit);
        expect (main.editPage != nullptr, "setup: no EDIT page");
        auto* props = main.engine.getAppProps();
        if (main.editPage == nullptr || props == nullptr) return;
        constexpr int altShift = juce::ModifierKeys::altModifier | juce::ModifierKeys::shiftModifier;
        // US: ! @ # $   UK: ! " £ $   (Option types a character of its own)
        const std::pair<juce::juce_wchar, int> presses[] { { '!', 1 }, { '@', 2 }, { '#', 3 }, { '$', 4 },
                                                            { '"', 2 }, { (juce::juce_wchar) 0xa3, 3 } };
        for (const auto& [code, slot] : presses)
        {
            const auto key = "editZoomPreset_" + juce::String (slot);
            updateSettings (props, [&key] (juce::PropertiesFile& p) { p.removeValue (key); });
            const bool answered = main.keyPressed (juce::KeyPress ((int) code, juce::ModifierKeys (altShift),
                                                                   (juce::juce_wchar) 0x2044), nullptr);
            expect (answered, "Option+Shift+" + juce::String (slot) + " (" + juce::String::charToString (code)
                                  + ") was not answered");
            expect (props->containsKey (key), "Option+Shift+" + juce::String (slot) + " stored nothing");
        }
        // The digit itself still stores (a layout whose shifted row is digits).
        updateSettings (props, [] (juce::PropertiesFile& p) { p.removeValue ("editZoomPreset_1"); });
        expect (main.keyPressed (juce::KeyPress ('1', juce::ModifierKeys (altShift), 0), nullptr));
        expect (props->containsKey ("editZoomPreset_1"));

        // The hint names the keys as the help does.
        updateSettings (props, [] (juce::PropertiesFile& p) { p.removeValue ("editZoomPreset_4"); });
        main.keyPressed (juce::KeyPress ('4', juce::ModifierKeys (juce::ModifierKeys::altModifier), 0), nullptr);
        expect (main.statusLabel.getText().contains ("Option+Shift+4"), main.statusLabel.getText());
        for (int slot = 1; slot <= 4; ++slot)
            updateSettings (props, [slot] (juce::PropertiesFile& p) { p.removeValue ("editZoomPreset_" + juce::String (slot)); });
        main.switchView (MainComponent::View::Mix);
        fix1205main::pumpUntil ([&main] { return ! main.sessionIoBusy.load(); }, 4000);
    }

    // ── MAIN-08 ────────────────────────────────────────────────────────────
    void tourNamesOptionR (MainComponent& main)
    {
        beginTest ("MAIN-08: the Quick Start tour names Option+R for arming the selected strips");
        fix1205main::dismissModals();
        main.showFirstRunTutorial();
        juce::String arming;
        for (int step = 0; step < 8; ++step)
        {
            auto* modal = dynamic_cast<juce::AlertWindow*> (juce::Component::getCurrentlyModalComponent());
            if (modal == nullptr) break;
            const auto title = modal->getName();
            if (title.contains ("Arm"))
                fix1205main::walk (*modal, [&arming] (juce::Component& c)
                {
                    if (auto* label = dynamic_cast<juce::Label*> (&c)) arming << label->getText() << "\n";
                });
            modal->exitModalState (1);   // Next: the step after it opens once this one has closed
            fix1205main::pumpUntil ([&title]
            {
                auto* now = juce::Component::getCurrentlyModalComponent();
                return now != nullptr && now->getName() != title;
            }, 2000);
        }
        fix1205main::dismissModals();
        expect (arming.isNotEmpty(), "setup: the arming step was not found");
        expect (arming.contains ("Option+R"), "the tour does not name Option+R: " + arming);
        expect (! arming.contains ("bulk-arm / delete / colour them via Track > Selection"),
                "the tour still sends the engineer to a menu with no arm item");
    }

    // ── EXP-01, in the window ──────────────────────────────────────────────
    void markerTroubleReachesTheWindow (MainComponent& main)
    {
        beginTest ("EXP-01: the window says a marker save failed, and its clock writes the list again");
        Session session (main, "markers-window", 1);
        auto& markers = main.engine.getMarkers();
        markers.setRetryDelayForTests (20);
        markers.setContext (session.dir, fix1205main::kRate);
        const auto file = session.dir.getChildFile ("markers.json");
        // The folder goes, its drive still there: the save fails between takes.
        const auto aside = session.dir.getSiblingFile (session.dir.getFileName() + "-aside");
        expect (session.dir.moveFileTo (aside));
        markers.drop (100, "Walk-in");
        fix1205main::pumpFor (50);
        expect (main.statusLabel.getText().containsIgnoreCase ("markers")
                    && main.statusLabel.getText().containsIgnoreCase ("not saved"),
                "the failed save was not said: " + main.statusLabel.getText());
        expect (aside.moveFileTo (session.dir));
        expect (fix1205main::pumpUntil ([&] { idleTicks (main, 1); return fix1205main::fileSays (file, "Walk-in"); }, 5000),
                "the window's clock never wrote the list again");
        markers.setRetryDelayForTests (5000);
        aside.deleteRecursively();
    }

    // ── EXP-06 ─────────────────────────────────────────────────────────────
    void qcCanBeCancelled (MainComponent& main)
    {
        beginTest ("EXP-06: post-show QC is named, can be cancelled from the File menu, and says so");
        HeldSteps held (1);
        ShowWithTakes show (main, 3);
        main.runQcAnalysis();
        expect (main.analysisBusy.load(), "setup: QC did not start");
        const auto job = main.analysisJobs.runningJob();
        expect (job.isNotEmpty(), "the QC job has no name to cancel it by");
        juce::String text;
        const int cancelId = menuItemId (main.getMenuForIndex (0, {}), "Cancel", &text);
        expect (cancelId != 0 && text.containsIgnoreCase ("QC"), "the File menu offers no way to stop QC: " + text);
        if (cancelId != 0) main.menuItemSelected (cancelId, 0);
        held.release->signal();
        expect (fix1205main::pumpUntil ([&main] { return ! main.analysisBusy.load(); }, 10000), "QC never ended");
        const auto said = main.statusLabel.getText();
        expect (said.containsIgnoreCase ("cancelled") && ! said.containsIgnoreCase ("take started"),
                "the cancel was not said as one: " + said);
        expectEquals (fix1205main::modalCount(), 0, "a cancelled QC opened its report");
        expect (show.dir.getChildFile ("Export Files").findChildFiles (juce::File::findFiles, false, "QC Report*").isEmpty(),
                "a cancelled QC wrote its report");
        expect (menuItemId (main.getMenuForIndex (0, {}), "Cancel") == 0, "the Cancel item outlived the job");
    }

    void qcShowsProgress (MainComponent& main)
    {
        beginTest ("EXP-06: post-show QC says which track it is on");
        HeldSteps held (2);
        ShowWithTakes show (main, 3);
        main.runQcAnalysis();
        expect (held.reached(), "QC never reached its second track");
        fix1205main::pumpFor (60);
        const auto said = main.statusLabel.getText();
        expect (said.contains ("2 of 3"), "QC shows no progress: " + said);
        held.release->signal();
        expect (fix1205main::pumpUntil ([&main] { return ! main.analysisBusy.load(); }, 10000), "QC never ended");
        fix1205main::pumpFor (50);
        fix1205main::dismissModals();
    }

    void songDetectionShowsProgress (MainComponent& main)
    {
        beginTest ("EXP-06: Detect Songs is named, says which strip it is on, and can be cancelled");
        HeldSteps held (2);
        ShowWithTakes show (main, 3);
        main.detectSongsToMarkers();
        expect (main.analysisBusy.load(), "setup: the scan did not start: " + main.statusLabel.getText());
        expect (main.analysisJobs.runningJob().isNotEmpty(), "the song scan has no name to cancel it by");
        expect (held.reached(), "the scan never reached its second strip");
        fix1205main::pumpFor (60);
        const auto said = main.statusLabel.getText();
        expect (said.contains ("2 of 3"), "Detect Songs shows no progress: " + said);
        juce::String text;
        const int cancelId = menuItemId (main.getMenuForIndex (0, {}), "Cancel", &text);
        expect (cancelId != 0 && text.containsIgnoreCase ("song"), "the File menu offers no way to stop the scan: " + text);
        if (cancelId != 0) main.menuItemSelected (cancelId, 0);
        held.release->signal();
        expect (fix1205main::pumpUntil ([&main] { return ! main.analysisBusy.load(); }, 10000), "the scan never ended");
        expect (main.statusLabel.getText().containsIgnoreCase ("cancelled"), main.statusLabel.getText());
    }
};

static Fix20261205MainTests fix20261205MainTests;
}
