#pragma once

#include <juce_core/juce_core.h>

#include <vector>

#include "ChannelAlarm.h"

namespace zynforge
{
    // A narrow, serialisable snapshot of everything a status consumer (the
    // UI readouts, and the headless capture daemon over IPC) needs to display
    // during a take. The point of Phase 0 (see decisions.md): consumers read
    // ONE struct rather than reaching into recorder / engine internals, and
    // the struct round-trips through JSON so the same boundary works across a
    // process split.
    //
    // Pure data: no engine dependency, so it's portable. `AudioEngine::
    // captureStatus()` fills it from the engine's atomics at one chokepoint.

    struct TrackStatus
    {
        juce::String  name;
        float         peak       { 0.0f };
        float         rms        { 0.0f };
        bool          armed      { false };
        bool          muted      { false };
        bool          soloed     { false };
        bool          monitor    { false };
        bool          stereoLeft { false };   // L of a collapsed stereo pair
        juce::uint32  colourARGB { 0 };        // already resolved (no 0 = "use default")

        juce::var toJson() const
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("name",   name);
            o->setProperty ("peak",   peak);
            o->setProperty ("rms",    rms);
            o->setProperty ("armed",  armed);
            o->setProperty ("muted",  muted);
            o->setProperty ("soloed", soloed);
            o->setProperty ("monitor", monitor);
            o->setProperty ("stereo", stereoLeft);
            // "#RRGGBB" for the web client (low 24 bits of ARGB). Core-only --
            // no juce::Colour dependency so this header stays portable.
            o->setProperty ("colour", "#" + juce::String::toHexString (
                                          (int) (colourARGB & 0x00ffffffu)).paddedLeft ('0', 6));
            return juce::var (o);
        }

        static TrackStatus fromJson (const juce::var& v)
        {
            TrackStatus t;
            t.name    = v.getProperty ("name", "").toString();
            t.peak    = (float) (double) v.getProperty ("peak", 0.0);
            t.rms     = (float) (double) v.getProperty ("rms", 0.0);
            t.armed   = (bool) v.getProperty ("armed", false);
            t.muted   = (bool) v.getProperty ("muted", false);
            t.soloed  = (bool) v.getProperty ("soloed", false);
            t.monitor = (bool) v.getProperty ("monitor", false);
            t.stereoLeft = (bool) v.getProperty ("stereo", false);
            const auto c = v.getProperty ("colour", "").toString();
            if (c.startsWith ("#") && c.length() >= 7)
                t.colourARGB = (juce::uint32) (0xff000000u
                    | (juce::uint32) c.substring (1).getHexValue32());
            return t;
        }
    };

    struct EngineStatus
    {
        juce::String source { "local" };  // local, daemon, or daemon-unavailable
        juce::int64  statusAgeMs { 0 };    // daemon snapshot age; -1 means unavailable
        juce::String sessionPath;
        bool          recording   { false };
        bool          playing     { false };
        juce::int64   positionSamples { 0 };
        juce::int64   elapsedSamples  { 0 };   // samples since record start
        double        sampleRate  { 0.0 };
        int           blockSize   { 0 };
        float         audioLoadPct { 0.0f };
        float         ringFillPct  { 0.0f };   // worst writer-FIFO occupancy
        double        diskMBPerSec { 0.0 };
        double        lastWriteMs  { 0.0 };    // most recent disk-flush duration
        int           minutesRemaining { 0 };   // 0 = not known
        juce::int64   primaryFreeBytes { -1 };  // during a take; -1 = not known
        bool          primaryDiskStale { false };
        bool          copyDiskStale { false };
        juce::int64   missedSamples { 0 };
        float         integratedLufs { -120.0f };
        float         momentaryLufs  { -120.0f };
        float         truePeakDb     { -120.0f };
        int           numTracks   { 0 };
        int           armedTracks { 0 };
        bool          backupActive { false };
        bool          primaryFailed { false };
        bool          backupFailed { false };
        bool          mirrorFailed { false };
        int           mirrorsSkipped { 0 };
        bool          recoveryMarkerFailed { false };
        bool          reportWriteFailed { false };
        bool          stereoMixFailed { false };
        bool          diskStruggling { false };
        bool          captureDeviceLost { false }; // latched if a rolling daemon loses its audio callback
        bool          deviceStalled { false };     // no audio callback for ~2 s of a rolling take
        juce::int64   deviceStallMs { 0 };         // this take's time with no audio so far
        juce::String  captureDevice;               // the input device a daemon holds now; empty = none
        int           captureFormat { 0 };     // CaptureFormat as int
        // Live dead-channel alarms. Additive on the daemon wire: a peer that
        // does not know the field ignores it.
        std::vector<channelalarm::Alarm> channelAlarms;
        juce::StringArray copyProblems;   // a line per copy that lost audio, naming it
        // The take rode through a device stop: held open, or back with a
        // stretch of silence in it. Banner text, ending in two spaces. The
        // capture helper rides through too (HELP-01), so it is on the wire.
        juce::String deviceNotice;
        juce::String  preRollNotice;      // a quiet line: this take wrote less pre-roll than asked
        std::vector<TrackStatus> tracks;

        juce::var toJson() const
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("source", source);
            o->setProperty ("statusAgeMs", statusAgeMs);
            o->setProperty ("recording", recording);
            o->setProperty ("sessionPath", sessionPath);
            o->setProperty ("playing",   playing);
            o->setProperty ("positionSamples", positionSamples);
            o->setProperty ("elapsedSamples",  elapsedSamples);
            o->setProperty ("sampleRate", sampleRate);
            o->setProperty ("blockSize",  blockSize);
            o->setProperty ("audioLoadPct", audioLoadPct);
            o->setProperty ("ringFillPct",  ringFillPct);
            o->setProperty ("diskMBPerSec", diskMBPerSec);
            o->setProperty ("lastWriteMs",  lastWriteMs);
            o->setProperty ("minutesRemaining", minutesRemaining);
            o->setProperty ("primaryFreeBytes", primaryFreeBytes);
            o->setProperty ("primaryDiskStale", primaryDiskStale);
            o->setProperty ("copyDiskStale", copyDiskStale);
            o->setProperty ("missedSamples", missedSamples);
            o->setProperty ("integratedLufs", integratedLufs);
            o->setProperty ("momentaryLufs",  momentaryLufs);
            o->setProperty ("truePeakDb",     truePeakDb);
            o->setProperty ("numTracks",   numTracks);
            o->setProperty ("armedTracks", armedTracks);
            o->setProperty ("backupActive", backupActive);
            o->setProperty ("primaryFailed", primaryFailed);
            o->setProperty ("backupFailed", backupFailed);
            o->setProperty ("mirrorFailed", mirrorFailed);
            o->setProperty ("mirrorsSkipped", mirrorsSkipped);
            o->setProperty ("recoveryMarkerFailed", recoveryMarkerFailed);
            o->setProperty ("reportWriteFailed", reportWriteFailed);
            o->setProperty ("stereoMixFailed", stereoMixFailed);
            o->setProperty ("diskStruggling", diskStruggling);
            o->setProperty ("captureDeviceLost", captureDeviceLost);
            o->setProperty ("deviceStalled", deviceStalled);
            o->setProperty ("deviceStallMs", deviceStallMs);
            o->setProperty ("captureDevice", captureDevice);
            o->setProperty ("captureFormat", captureFormat);
            juce::Array<juce::var> alarms;
            for (const auto& a : channelAlarms) alarms.add (a.toJson());
            o->setProperty ("channelAlarms", alarms);
            o->setProperty ("copyProblems", juce::var (copyProblems));
            o->setProperty ("preRollNotice", preRollNotice);
            o->setProperty ("deviceNotice", deviceNotice);
            juce::Array<juce::var> arr;
            for (const auto& t : tracks) arr.add (t.toJson());
            o->setProperty ("tracks", arr);
            return juce::var (o);
        }

        static EngineStatus fromJson (const juce::var& v)
        {
            EngineStatus s;
            s.source = v.getProperty ("source", "local").toString();
            s.statusAgeMs = (juce::int64) v.getProperty ("statusAgeMs", 0);
            s.sessionPath = v.getProperty ("sessionPath", "").toString();
            s.recording   = (bool) v.getProperty ("recording", false);
            s.playing     = (bool) v.getProperty ("playing", false);
            s.positionSamples = (juce::int64) v.getProperty ("positionSamples", 0);
            s.elapsedSamples  = (juce::int64) v.getProperty ("elapsedSamples", 0);
            s.sampleRate  = (double) v.getProperty ("sampleRate", 0.0);
            s.blockSize   = (int) v.getProperty ("blockSize", 0);
            s.audioLoadPct = (float) (double) v.getProperty ("audioLoadPct", 0.0);
            s.ringFillPct  = (float) (double) v.getProperty ("ringFillPct", 0.0);
            s.diskMBPerSec = (double) v.getProperty ("diskMBPerSec", 0.0);
            s.lastWriteMs  = (double) v.getProperty ("lastWriteMs", 0.0);
            s.minutesRemaining = (int) v.getProperty ("minutesRemaining", 0);
            s.primaryFreeBytes = (juce::int64) v.getProperty ("primaryFreeBytes", -1);
            s.primaryDiskStale = (bool) v.getProperty ("primaryDiskStale", false);
            s.copyDiskStale = (bool) v.getProperty ("copyDiskStale", false);
            s.missedSamples = (juce::int64) v.getProperty ("missedSamples", 0);
            s.integratedLufs = (float) (double) v.getProperty ("integratedLufs", -120.0);
            s.momentaryLufs  = (float) (double) v.getProperty ("momentaryLufs", -120.0);
            s.truePeakDb     = (float) (double) v.getProperty ("truePeakDb", -120.0);
            s.numTracks   = (int) v.getProperty ("numTracks", 0);
            s.armedTracks = (int) v.getProperty ("armedTracks", 0);
            s.backupActive = (bool) v.getProperty ("backupActive", false);
            s.primaryFailed = (bool) v.getProperty ("primaryFailed", false);
            s.backupFailed = (bool) v.getProperty ("backupFailed", false);
            s.mirrorFailed = (bool) v.getProperty ("mirrorFailed", false);
            s.mirrorsSkipped = (int) v.getProperty ("mirrorsSkipped", 0);
            s.recoveryMarkerFailed = (bool) v.getProperty ("recoveryMarkerFailed", false);
            s.reportWriteFailed = (bool) v.getProperty ("reportWriteFailed", false);
            s.stereoMixFailed = (bool) v.getProperty ("stereoMixFailed", false);
            s.diskStruggling = (bool) v.getProperty ("diskStruggling", false);
            s.captureDeviceLost = (bool) v.getProperty ("captureDeviceLost", false);
            s.deviceStalled = (bool) v.getProperty ("deviceStalled", false);
            s.deviceStallMs = (juce::int64) v.getProperty ("deviceStallMs", 0);
            s.captureDevice = v.getProperty ("captureDevice", "").toString();
            s.captureFormat = (int) v.getProperty ("captureFormat", 0);
            s.preRollNotice = v.getProperty ("preRollNotice", "").toString();
            s.deviceNotice = v.getProperty ("deviceNotice", "").toString();
            if (auto* problems = v.getProperty ("copyProblems", {}).getArray())
                for (const auto& problem : *problems) s.copyProblems.add (problem.toString());
            if (auto* alarms = v.getProperty ("channelAlarms", {}).getArray())
                for (const auto& alarm : *alarms)
                    s.channelAlarms.push_back (channelalarm::Alarm::fromJson (alarm));
            if (auto* a = v.getProperty ("tracks", {}).getArray())
                for (const auto& tv : *a)
                    s.tracks.push_back (TrackStatus::fromJson (tv));
            return s;
        }
    };
}
