#pragma once

#include <juce_core/juce_core.h>

#include <cmath>

// A take outlives a stop of its device (ADR 2026-11-11). The rules the two
// recorders share: the window's AudioEngine and the capture helper's
// CaptureDaemon both hold a take open while its device restarts, take back
// only the same device as it was, write the time it was away as silence, and
// say so in the same words. Plain data in, answer out.
namespace zynforge::ridethrough
{
    // How long a take is held open for its device. Not back in time, and the
    // take ends as a device loss.
    inline constexpr juce::uint32 kGraceMs = 5000;
    // The most silence a return may write: past the grace a take is not held.
    inline constexpr double kMaxGapSeconds = kGraceMs / 1000.0 + 10.0;

    // Whether a device that started during the wait carries on the take: its
    // rate, the number of inputs it had, and a buffer no bigger than the one
    // the take's buffers were sized for. (The device's name is the caller's:
    // the window compares a setup, the helper a name.)
    inline bool takesBack (double takeRate, int takeInputs, int takeMaxBlock,
                           double rate, int block, int inputs) noexcept
    {
        return std::abs (rate - takeRate) <= 1.0 && block <= takeMaxBlock && inputs == takeInputs;
    }

    // The stretch the device was away, for the first block after it came
    // back: from the start of the last block captured to the start of this
    // one, less that block. Never negative, never past kMaxGapSeconds.
    inline juce::int64 gapFrames (juce::int64 lastBlockTicks, int lastBlock, juce::int64 nowTicks, double rate) noexcept
    {
        if (lastBlockTicks <= 0 || rate <= 0.0) return 0;
        const double away = juce::Time::highResolutionTicksToSeconds (nowTicks - lastBlockTicks);
        return juce::jlimit ((juce::int64) 0, (juce::int64) (rate * kMaxGapSeconds),
                             (juce::int64) std::llround (away * rate) - lastBlock);
    }

    enum class Outcome : int { none = 0, waiting, resumed, resumedWithoutOutput };

    // The alarm banner's words for it, ending in two spaces.
    inline juce::String notice (Outcome outcome, const juce::String& input, double gapSeconds)
    {
        const auto silence = juce::String (gapSeconds, 1);
        switch (outcome)
        {
            case Outcome::waiting:
                return "!! AUDIO DEVICE STOPPED -- the take is held open while " + input + " comes back  ";
            case Outcome::resumed:
                return "! AUDIO DEVICE RESTARTED -- the take continues; " + silence + " s of silence in it  ";
            case Outcome::resumedWithoutOutput:
                return "! MONITOR OUTPUT LOST -- the take continues on " + input + " with " + silence
                     + " s of silence in it; no monitor output until STOP  ";
            case Outcome::none: break;
        }
        return {};
    }
}
