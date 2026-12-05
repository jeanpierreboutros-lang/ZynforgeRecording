#pragma once

#include <atomic>
#include <juce_audio_formats/juce_audio_formats.h>

#include "LoudnessMeter.h"
#include "MultiPartReader.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <set>
#include <vector>

namespace zynforge::qc
{
    // Post-show QC scan: for every recorded track -- peak, BS.1770
    // integrated loudness, clipping events with their timecode, and the
    // between-song noise floor. Streams the file in blocks (never loads
    // a track into RAM), engine-free, headless-testable.

    struct ClipEvent
    {
        juce::int64 startSample { 0 };
        int         lengthSamples { 0 };
    };

    // Where a stretch of a take file plays on the session timeline: a clip.
    struct TimelineSpan
    {
        juce::int64 fileStart { 0 }, length { 0 }, timelineStart { 0 };
    };

    struct TrackQc
    {
        juce::String name;                  // engineer-facing strip name
        juce::File   file;
        int          trackIndex { 0 };      // 0-based
        double       sampleRate { 0.0 };
        juce::int64  lengthSamples { 0 };
        float        peakDb         { -120.0f };
        float        integratedLufs { -120.0f };
        float        noiseFloorDb   { -120.0f };  // 10th percentile of 100 ms RMS windows above digital silence
        int          clipEventCount { 0 };
        std::vector<ClipEvent> clipEvents;  // first kMaxStoredClipEvents only, in take-file samples
        juce::String error;                 // nonempty: these figures do not cover the take
        // Where the take plays. Not arranged: whole, from 0, so file time is
        // timeline time. Arranged: only where a clip plays it (after a Crop,
        // a Ripple Delete or a moved clip the two differ).
        bool arranged { false };
        std::vector<TimelineSpan> timeline;
    };

    // Timeline sample a take-file sample plays at, or -1 where no clip plays it.
    // A stretch two clips play is given where it plays first.
    inline juce::int64 timelinePosition (const TrackQc& q, juce::int64 fileSample)
    {
        if (! q.arranged) return fileSample;
        juce::int64 at = -1;
        for (const auto& span : q.timeline)
            if (fileSample >= span.fileStart && fileSample < span.fileStart + span.length)
            {
                const auto here = span.timelineStart + (fileSample - span.fileStart);
                if (at < 0 || here < at) at = here;
            }
        return at;
    }

    // Where the take's audio ends on the timeline.
    inline juce::int64 timelineEnd (const TrackQc& q)
    {
        if (! q.arranged) return q.lengthSamples;
        juce::int64 end = 0;
        for (const auto& span : q.timeline) end = juce::jmax (end, span.timelineStart + span.length);
        return end;
    }

    // A clip = a run of >= kClipRunSamples consecutive samples at (or
    // beyond) kClipThreshold of full scale -- the classic flat-top test.
    // One run = one event regardless of length.
    constexpr float kClipThreshold        = 0.999f;
    constexpr int   kClipRunSamples       = 3;
    constexpr int   kMaxStoredClipEvents  = 200;
    // A 100 ms window this quiet holds no signal: below any converter's noise.
    constexpr float kDigitalSilenceDb     = -110.0f;

    // One strip QC must account for: its take's main file, or why it has none
    // to read (`problem`), which QC reports as COULD NOT BE READ.
    struct SessionTake
    {
        int          trackIndex { 0 };   // 0-based
        juce::File   file;
        juce::String problem;
    };

    // Every strip with take audio in the session, by number, one entry each. A
    // session from before Audio Files existed keeps its takes in the root
    // ("Track_NN" names only), and anything imported later goes in the folder:
    // reading only the folder left the show out of the report and called the
    // rest clean. A strip whose take has parts and no main file, or that two
    // takes claim, is in the list with its problem: left out, the report
    // called the rest clean.
    inline std::vector<SessionTake> sessionTakeEntries (const juce::File& sessionDir)
    {
        const TrackMediaIndex media (sessionDir.getChildFile ("Audio Files"));
        std::set<int> tracks;
        for (const auto* folder : { &media.audioFiles(), &media.sessionRoot() })
            for (const int track : folder->tracksWithTakeAudio()) tracks.insert (track);

        std::vector<SessionTake> takes;
        for (const int track : tracks)
        {
            SessionTake take;
            take.trackIndex = track;
            take.file = media.find (track);
            if (const auto clash = media.clash (track); clash.isNotEmpty())
                take.problem = "it has " + clash;
            else if (! take.file.existsAsFile())
                take.problem = "take does not open (its silent lead-in is still owed)";
            takes.push_back (take);
        }
        return takes;
    }

    // The main files of sessionTakeEntries that have one.
    inline juce::Array<juce::File> sessionTakes (const juce::File& sessionDir)
    {
        juce::Array<juce::File> takes;
        for (const auto& take : sessionTakeEntries (sessionDir))
            if (take.problem.isEmpty()) takes.add (take.file);
        return takes;
    }

    // A set `cancel` stops the scan at the next block; its result means nothing.
    inline TrackQc analyzeFile (const juce::File& f, const std::atomic<bool>* cancel = nullptr)
    {
        TrackQc qc;
        qc.file = f;
        if (! f.existsAsFile()) { qc.error = "File is missing"; return qc; }

        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        auto reader = ConcatReader::create (fm, findTakeParts (f));
        if (reader == nullptr || reader->lengthInSamples <= 0 || reader->sampleRate <= 0.0
            || reader->numChannels < 1)   // 0-channel/malformed file: getReadPointer(0) would be OOB
        {
            qc.error = "Take cannot be read (corrupt, or a part is missing or does not match)";
            return qc;
        }

        qc.sampleRate    = reader->sampleRate;
        qc.lengthSamples = reader->lengthInSamples;

        zynforge::LoudnessMeter loudness;
        loudness.prepare (reader->sampleRate);

        const int block = 1 << 16;
        juce::AudioBuffer<float> buf ((int) reader->numChannels, block);
        std::vector<double> dL ((size_t) block), dR ((size_t) block, 0.0);  // R stays 0: single-channel BS.1770

        // Noise floor: RMS per 100 ms window, then the 10th percentile.
        const int winLen = juce::jmax (1, (int) (reader->sampleRate * 0.100));
        std::vector<float> windowsDb;
        windowsDb.reserve ((size_t) (qc.lengthSamples / winLen + 1));
        double winAcc = 0.0; int winFill = 0;

        float peak = 0.0f;
        int   clipRun = 0; juce::int64 clipRunStart = 0;

        auto endClipRun = [&qc, &clipRun, &clipRunStart]()
        {
            if (clipRun >= kClipRunSamples)
            {
                ++qc.clipEventCount;
                if ((int) qc.clipEvents.size() < kMaxStoredClipEvents)
                    qc.clipEvents.push_back ({ clipRunStart, clipRun });
            }
            clipRun = 0;
        };

        for (juce::int64 pos = 0; pos < qc.lengthSamples; pos += block)
        {
            if (cancel != nullptr && cancel->load (std::memory_order_relaxed)) return qc;
            const int n = (int) juce::jmin ((juce::int64) block, qc.lengthSamples - pos);
            // ALL channels (native stereo = one 2-ch file)
            if (! reader->read (&buf, 0, n, pos, true, true))
            {
                qc.error = "Read failed at " + juce::String ((double) pos / reader->sampleRate, 1)
                         + " s -- only the audio before it was scanned";
                break;
            }
            const int nch = juce::jmin (buf.getNumChannels(), 8);

            for (int i = 0; i < n; ++i)
            {
                // Peak / clip / noise-RMS across EVERY channel -- a native
                // stereo pair is one 2-channel file, so ch-0-only silently
                // skipped a clipped RIGHT side. Sanitise per sample: NaN -> 0
                // (a foreign/glitched 32f file otherwise poisons winAcc and the
                // std::sort of windowsDb -> UB/crash); +/-Inf -> full-scale so
                // it registers as the clip it is instead of flooring peak to -120.
                float  av    = 0.0f;
                double sumSq = 0.0;
                float  ch0 = 0.0f, ch1 = 0.0f;
                for (int c = 0; c < nch; ++c)
                {
                    float v = buf.getReadPointer (c)[i];
                    if (std::isnan (v))      v = 0.0f;
                    else if (std::isinf (v)) v = (v > 0.0f ? 1.0f : -1.0f);
                    if (c == 0) ch0 = v; else if (c == 1) ch1 = v;
                    av = juce::jmax (av, std::abs (v));
                    sumSq += (double) v * (double) v;
                }
                peak = juce::jmax (peak, av);

                if (av >= kClipThreshold)
                {
                    if (clipRun == 0) clipRunStart = pos + i;
                    ++clipRun;
                }
                else
                    endClipRun();

                winAcc += sumSq / (double) juce::jmax (1, nch);   // mean-square across channels
                if (++winFill == winLen)
                {
                    windowsDb.push_back (juce::Decibels::gainToDecibels (
                        (float) std::sqrt (winAcc / (double) winLen), -120.0f));
                    winAcc = 0.0; winFill = 0;
                }

                dL[(size_t) i] = (double) ch0;
                dR[(size_t) i] = (nch > 1) ? (double) ch1 : 0.0;
            }
            loudness.processMasterDouble (dL.data(), dR.data(), 1.0, n);
        }
        endClipRun();

        auto safe = [] (float v) { return std::isfinite (v) ? v : -120.0f; };
        qc.peakDb         = safe (juce::Decibels::gainToDecibels (peak, -120.0f));
        qc.integratedLufs = safe (loudness.getIntegratedLufs());
        // Digital silence is not a noise floor: a continue's silent lead-in or
        // a gated direct out would read -120 dBFS for a channel that hums.
        // No converter is that quiet, so windows at or below kDigitalSilenceDb
        // are left out; a take of nothing else is silent.
        std::vector<float> heard;
        for (const auto db : windowsDb)
            if (db > kDigitalSilenceDb) heard.push_back (db);
        if (! heard.empty())
        {
            std::sort (heard.begin(), heard.end());
            qc.noiseFloorDb = safe (heard[(size_t) ((double) (heard.size() - 1) * 0.10)]);
        }
        return qc;
    }

    inline juce::String timecode (juce::int64 sample, double sr)
    {
        if (sr <= 0.0) return "--";
        const auto totalMs = (juce::int64) (1000.0 * (double) sample / sr);
        const int h  = (int) (totalMs / 3600000);
        const int m  = (int) ((totalMs / 60000) % 60);
        const int s  = (int) ((totalMs / 1000) % 60);
        const int ms = (int) (totalMs % 1000);
        return juce::String::formatted ("%02d:%02d:%02d.%03d", h, m, s, ms);
    }

    // A clip event as the engineer finds it: timeline time, or the take-file
    // time, said as such, for audio no clip plays any more.
    inline juce::String eventTimecode (const TrackQc& q, juce::int64 fileSample)
    {
        const auto at = timelinePosition (q, fileSample);
        return at >= 0 ? timecode (at, q.sampleRate)
                       : "file " + timecode (fileSample, q.sampleRate) + " (not on the timeline)";
    }

    // Plain-text report -- what gets written to Export Files/ so the
    // engineer can read it the morning after (or hand it to the band).
    inline juce::String reportText (const juce::String& sessionName,
                                    const std::vector<TrackQc>& tracks,
                                    juce::int64 missedSamples = -1)
    {
        juce::String t;
        t << "ZynForge Recording -- Post-Show QC Report\n"
          << "Session: " << sessionName << "\n"
          << "Generated: " << juce::Time::getCurrentTime().toString (true, true) << "\n";
        if (missedSamples >= 0)
            t << "Recorder missed samples: " << juce::String (missedSamples)
              << (missedSamples == 0 ? "  [OK]" : "  [!!] DROPOUTS") << "\n";
        t << "\n";

        for (const auto& q : tracks)
        {
            t << juce::String::formatted ("Track %02d  ", q.trackIndex + 1) << q.name << "\n";
            if (q.error.isNotEmpty())
                t << "  QC INCOMPLETE: " << q.error << "\n";
            if (q.lengthSamples <= 0)
            {
                t << "\n";
                continue;
            }
            t << "  Peak: "        << juce::String (q.peakDb, 1)         << " dBFS"
              << "   LUFS-I: "     << juce::String (q.integratedLufs, 1)
              << "   Noise floor: "<< juce::String (q.noiseFloorDb, 1)   << " dBFS"
              << "   Length: "     << timecode (timelineEnd (q), q.sampleRate)
              << (timelineEnd (q) != q.lengthSamples
                      ? "  (take file " + timecode (q.lengthSamples, q.sampleRate) + ")" : juce::String())
              << "\n";
            if (q.clipEventCount > 0)
            {
                t << "  CLIPPING: " << q.clipEventCount << " event"
                  << (q.clipEventCount == 1 ? "" : "s");
                const int show = juce::jmin (10, (int) q.clipEvents.size());
                for (int i = 0; i < show; ++i)
                    t << (i == 0 ? " at " : ", ") << eventTimecode (q, q.clipEvents[(size_t) i].startSample);
                if (q.clipEventCount > show) t << ", ...";
                t << "\n";
            }
            t << "\n";
        }
        if (tracks.empty()) t << "(no recorded tracks found)\n";
        return t;
    }

    // The status line. A track that was not fully read is never counted as clean.
    inline juce::String statusSummary (const std::vector<TrackQc>& tracks, juce::int64 missedSamples)
    {
        int clipped = 0, totalEvents = 0, failed = 0;
        for (const auto& q : tracks)
        {
            if (q.error.isNotEmpty()) ++failed;
            if (q.clipEventCount > 0) { ++clipped; totalEvents += q.clipEventCount; }
        }
        const int scanned = (int) tracks.size() - failed;
        juce::String line;
        line << scanned << " track" << (scanned == 1 ? "" : "s") << " QC'd -- "
             << (clipped == 0 ? juce::String ("no clipping")
                              : juce::String (clipped) + " with clipping ("
                                + juce::String (totalEvents) + " events)");
        if (failed > 0)
            line << ", " << failed << " COULD NOT BE READ";
        if (missedSamples > 0)
            line << ", DROPOUTS: " << missedSamples << " samples";
        return line;
    }
}
