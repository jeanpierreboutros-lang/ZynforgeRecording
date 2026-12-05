#pragma once

#include <array>
#include <atomic>
#include <memory>
#include <juce_core/juce_core.h>

namespace zynforge
{
    // Set by the app's UI timer: true while recording OR playing. Per-strip
    // LED meters run at full refresh when this is true (or the
    // strip itself is armed/monitored); when the transport is stopped and a
    // strip isn't being watched, they throttle to ~8 Hz to save idle CPU --
    // the meters still move (signal-present check), just less often.
    inline std::atomic<bool> gTransportActive { false };

    // Owned by MultitrackRecorder through shared_ptr. UI surfaces that cache a
    // TrackState& take a keep-alive with weak_from_this().lock(), so a track
    // the recorder drops (shrink, or a device restart reshaping the set) stays
    // valid until the surface holding it is rebuilt. The audio thread only
    // dereferences the recorder's pointers and never copies one.
    struct TrackState : std::enable_shared_from_this<TrackState>
    {
        static constexpr int kFftSize = 1024;

        // Copy identity/settings and the clip evidence the engineer clears by
        // hand (CLIP xN goes with its strip when strips move), never live
        // meter/FIFO scratch. Call with the device callback detached; existing
        // UI references remain valid.
        void copySettingsFrom (const TrackState& other)
        {
            setNameThreadSafe (other.getNameThreadSafe()); stripId = other.stripId;
            #define ZF_COPY_FIELD(field) field.store (other.field.load());
            ZF_COPY_FIELD(armed) ZF_COPY_FIELD(monitor) ZF_COPY_FIELD(muted) ZF_COPY_FIELD(soloed)
            ZF_COPY_FIELD(gainDb) ZF_COPY_FIELD(pan) ZF_COPY_FIELD(liveInputGainDb) ZF_COPY_FIELD(captureInputGainDb)
            ZF_COPY_FIELD(liveInputGainKnown) ZF_COPY_FIELD(captureInputGainKnown)
            ZF_COPY_FIELD(outputMuted) ZF_COPY_FIELD(editGroup)
            ZF_COPY_FIELD(inputRouting) ZF_COPY_FIELD(outputRouting) ZF_COPY_FIELD(outputBeforeVsc) ZF_COPY_FIELD(streamSend)
            ZF_COPY_FIELD(isStereo) ZF_COPY_FIELD(colourARGB)
            ZF_COPY_FIELD(referenceMedia)
            ZF_COPY_FIELD(clipped) ZF_COPY_FIELD(clipCount) ZF_COPY_FIELD(lastClipSample)
            #undef ZF_COPY_FIELD
            rampTargetGainDb.store (gainDb.load()); rampTargetPan.store (pan.load());
            rampSamplesRemaining.store (0); rampPanSamplesRemaining.store (0);
        }

        std::atomic<float> peak    { 0.0f };
        std::atomic<float> inputPeak { 0.0f }; // input detector; never receives playback meters
        // Dead-channel detector: the take frame just after the last captured
        // block whose peak was not exact zero, -1 before any this take.
        std::atomic<juce::int64> lastInputSignal { -1 };
        std::atomic<bool> referenceMedia { false }; // generated backing bed, not the capture endpoint
        std::atomic<float> rms     { 0.0f };
        std::atomic<bool>  clipped { false };
        std::atomic<bool>  armed   { false };
        std::atomic<bool>  monitor { false };
        std::atomic<bool>  muted   { false };
        std::atomic<bool>  soloed  { false };

        // Playback / monitor only. Recording is always pre-fader.
        std::atomic<float> gainDb  { 0.0f };           // -60 .. +12
        std::atomic<float> pan     { 0.0f };           // -1 = L, 0 = C, +1 = R

        // Trim-follow (virtual-soundcheck gain compensation). The console's
        // live preamp/trim gain for this channel, pushed in via OSC, and the
        // value snapshotted at record-start. When trim-follow is on, playback
        // adds (live - capture) dB so adjusting the desk's input gain during
        // soundcheck moves the recorded track exactly as it would the live mic.
        // The Known flags say a value really came from the desk: 0 dB is a
        // valid preamp setting, so a value alone cannot say "never reported".
        // With no reference the offset is 0 dB (mix::trimFollowDb), or the
        // desk's whole preamp value would land on the PA as a "change".
        std::atomic<float> liveInputGainDb    { 0.0f };
        std::atomic<float> captureInputGainDb { 0.0f };
        std::atomic<bool>  liveInputGainKnown    { false };
        std::atomic<bool>  captureInputGainKnown { false };

        // Soft-takeover targets used during cue recall -- the audio thread
        // ramps gainDb / pan from their current value to these targets so a
        // cue change doesn't produce an audible step / click. When a ramp is
        // inactive, its target mirrors gainDb / pan. Each has its own
        // countdown: a fader move ends only the gain ramp and a pan set by
        // hand only the pan ramp, and a gain ramp never moves the pan.
        std::atomic<float>       rampTargetGainDb     { 0.0f };
        std::atomic<float>       rampTargetPan        { 0.0f };
        std::atomic<juce::int64> rampSamplesRemaining { 0 };      // the gain ramp's
        std::atomic<juce::int64> rampPanSamplesRemaining { 0 };   // the pan ramp's
        // Output muting -- independent of `muted` (which gates BOTH the
        // monitor bus AND the per-channel output). outputMuted gates the
        // physical output only; muted continues to gate the monitor sum.
        std::atomic<bool> outputMuted { false };

        // Edit Group -- Pro Tools-style "linked editing" affordance.
        // Strips sharing the same editGroup id receive broadcast
        // edits: when one strip's gain / pan / mute / solo / arm
        // changes via a user gesture, every other strip in the same
        // group gets the same change applied. -1 = unlinked.
        std::atomic<int> editGroup { -1 };

        // Routing. -1 = unrouted (no input captured / no output played).
        // Default of -2 means "use identity routing" (resolved at init).
        // inputRouting is the REQUESTED patch -- what every save path writes.
        // What a strip hears on the current device is effectiveInputRouting().
        std::atomic<int> inputRouting  { -2 };
        std::atomic<int> outputRouting { -2 };

        // The output this strip had before Virtual Soundcheck moved it, kept
        // until the engineer restores it. See VirtualSoundcheck.h.
        static constexpr int kNoSavedOutput = -100;
        std::atomic<int> outputBeforeVsc { kNoSavedOutput };

        // Stream bus send (post-fader, post-mute). Solo never reaches it:
        // see mix::streamAudible.
        std::atomic<bool> streamSend  { false };

        // ── Live recording waveform overview (RT-safe, lock-free SPSC) ──────
        // While armed + recording, the audio thread bins the captured input
        // into min/max pairs (one per kLiveBinSamples) and pushes them through
        // liveFifo; the UI drains them to draw the waveform AS it records --
        // detailed, identical to the final one, the way Reaper / Pro Tools do
        // (no coarse envelope, no post-stop re-scan). AbstractFifo + fixed
        // arrays => no allocation, no lock on the audio thread.
        static constexpr int kLiveBinSamples = 256;      // ~5.3 ms @ 48k per pair
        static constexpr int kLiveWaveCap    = 1 << 10;  // 1024 pairs of backlog
        std::array<float, kLiveWaveCap> liveMin {};
        std::array<float, kLiveWaveCap> liveMax {};
        juce::AbstractFifo liveFifo { kLiveWaveCap };
        float liveBinMin   { 1.0e9f };   // audio-thread-only bin accumulator
        float liveBinMax   { -1.0e9f };
        int   liveBinCount { 0 };

        // Audio thread: feed captured samples; emits a min/max pair per bin.
        void liveWavePush (const float* data, int numSamples) noexcept
        {
            for (int i = 0; i < numSamples; ++i)
            {
                const float s = data[i];
                if (s < liveBinMin) liveBinMin = s;
                if (s > liveBinMax) liveBinMax = s;
                if (++liveBinCount >= kLiveBinSamples)
                {
                    int s1, n1, s2, n2;
                    liveFifo.prepareToWrite (1, s1, n1, s2, n2);
                    if (n1 > 0) { liveMin[(size_t) s1] = liveBinMin; liveMax[(size_t) s1] = liveBinMax; liveFifo.finishedWrite (1); }
                    liveBinMin = 1.0e9f; liveBinMax = -1.0e9f; liveBinCount = 0;
                }
            }
        }
        void liveWaveReset() noexcept
        {
            liveFifo.reset();
            liveBinMin = 1.0e9f; liveBinMax = -1.0e9f; liveBinCount = 0;
        }
        // UI thread: drain every ready pair (min, max) into `fn`.
        template <typename Fn>
        void liveWaveDrain (Fn&& fn)
        {
            int s1, n1, s2, n2;
            liveFifo.prepareToRead (liveFifo.getNumReady(), s1, n1, s2, n2);
            for (int i = 0; i < n1; ++i) fn (liveMin[(size_t) (s1 + i)], liveMax[(size_t) (s1 + i)]);
            for (int i = 0; i < n2; ++i) fn (liveMin[(size_t) (s2 + i)], liveMax[(size_t) (s2 + i)]);
            liveFifo.finishedRead (n1 + n2);
        }

        // True if this track is the LEFT half of a logical stereo strip.
        // The RIGHT half is at trackIndex + 1. The UI uses this flag to
        // render a single ChannelStrip controlling both underlying tracks
        // (linked mute / solo / gain / pan / colour / name).
        std::atomic<bool> isStereo    { false };

        std::atomic<int>          clipCount        { 0 };
        std::atomic<juce::int64>  lastClipSample   { -1 };
        // The same, for this take alone, for its report: counted only while
        // this strip is captured, reset at go-live. The meter's count above is
        // clip evidence the engineer clears by hand, soundcheck included.
        std::atomic<int>          takeClipCount    { 0 };
        std::atomic<juce::int64>  takeLastClipFrame { -1 };   // live frame of the block, from go-live

        // 0 means "use default personality colour for this index".
        std::atomic<juce::uint32> colourARGB       { 0 };

        // FFT FIFO -- audio thread fills `fftFifo`, snapshots into
        // `fftSnapshot` when full and sets `fftBlockReady`. The soundcheck
        // report reads the snapshot; ChannelStrip's timer clears the flag.
        std::array<float, kFftSize> fftFifo     {};
        std::array<float, kFftSize> fftSnapshot {};
        std::atomic<int>            fftIndex      { 0 };
        std::atomic<bool>           fftBlockReady { false };

        juce::String       name;
        // `name` is written on the message thread but ALSO copied by
        // captureStatus() from a thread off the message thread -- reading
        // a juce::String mid-reassignment is a data race (torn / freed buffer).
        // This SpinLock guards the cross-thread read + every write; pure
        // message-thread reads (the UI) can keep touching `name` directly since
        // they can't race the (also-message-thread) writers.
        mutable juce::SpinLock nameLock;
        juce::String getNameThreadSafe() const
        {
            const juce::SpinLock::ScopedLockType l (nameLock);
            return name;
        }
        void setNameThreadSafe (const juce::String& n)
        {
            const juce::SpinLock::ScopedLockType l (nameLock);
            name = n;
        }
        // Stable identity that survives a strip reorder. Generated
        // once on strip creation, persisted in appProps under
        // strip_uid_<n>, and referenced by cue snapshots so a cue
        // recalls the engineer's intent even after they shuffle the
        // mixer layout. Empty string means 'no ID yet' (legacy strip);
        // the engine generates one lazily and writes it back.
        juce::String       stripId;

        void reset() noexcept
        {
            peak.store    (0.0f, std::memory_order_relaxed);
            inputPeak.store (0.0f, std::memory_order_relaxed);
            rms.store     (0.0f, std::memory_order_relaxed);
            clipped.store (false, std::memory_order_relaxed);
        }
    };

    // The device input strip `strip` captures from on a device with
    // `numInputs` active inputs. On a smaller device (laptop prep, a fallback
    // to the built-in interface) a request past the last input wraps to
    // strip % numInputs, so the strip still hears something -- but only live:
    // the request itself stays in TrackState::inputRouting and is what gets
    // saved, so the show rig records what was patched. -1 = no input.
    inline int effectiveInputRouting (int strip, int requested, int numInputs) noexcept
    {
        if (numInputs > 0 && (requested < -1 || requested >= numInputs))
            return strip % numInputs;
        return requested;
    }

    // A stereo pair takes two channels, so the last one can't start it: a pair
    // sent there lands on the last two.
    inline int pairStartChannel (int requested, int numChannels) noexcept
    {
        return numChannels >= 2 && requested == numChannels - 1 ? requested - 1 : requested;
    }

    // The device input a strip actually listens to. A default patch is the
    // strip's own channel, with a device open or not. -1 = none.
    inline int listenedInput (int strip, int requested, int numInputs) noexcept
    {
        const int input = effectiveInputRouting (strip, requested, numInputs);
        return input < -1 ? strip : input;
    }

    // The desk channel a strip is patched to: its saved request, whatever the
    // open device. Never the input it wraps onto on a smaller device, which is
    // a Mac input and no desk channel. A default patch is the strip's own
    // channel. -1 = none.
    inline int patchedInput (int strip, int requested) noexcept
    {
        return requested < -1 ? strip : requested;
    }
}
