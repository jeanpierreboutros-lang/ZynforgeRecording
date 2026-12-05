#pragma once

// Shared EDIT-timeline helpers. These live in their own header (rather than
// inside EditPage / TrackRow) so the ruler, the lanes and the unit tests all
// read the SAME definition -- the 2026-08-12 audit found the ruler drawing a
// 300 s empty session while a lane hit-tested against 60 s.

#include <juce_core/juce_core.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <utility>
#include <vector>

#include "../Audio/ClipModel.h"

namespace zynforge
{
    // ── Shared EDIT-timeline helpers ───────────────────────────────────────
    // Both live here (rather than inside TrackRow) so the ruler, the lanes and
    // the tests all read the SAME definition -- the 2026-08-12 audit found the
    // ruler drawing a 300 s empty session while a lane hit-tested against 60 s.

    // Timeline span an EDIT lane (and the ruler) covers when the session has no
    // audio yet -- 5 notional minutes, so the engineer can place the edit
    // cursor and markers before the first take.
    inline constexpr double kNotionalEmptyLaneSec = 300.0;
    inline constexpr float kMaxTimelineZoom = 512.0f;
    // A live take is mapped against its initial span and grows wider for
    // FOLLOW. Keep that growing component bounded during capture; finalized
    // sessions can use the full zoom range without the growth multiplier.
    inline constexpr float kMaxRecordingTimelineZoom = 16.0f;

    // Whether to repaint the lanes this tick: while a waveform scan runs, and
    // once after. A scan that ends between two ticks has drawn nothing of its
    // last chunk, and a row's held live envelope lets go only in paint.
    struct ScanRepaint
    {
        bool tick (bool scanning) noexcept
        {
            const bool repaint = scanning || wasScanning;
            wasScanning = scanning;
            return repaint;
        }
        bool wasScanning { false };
    };

    inline juce::int64 notionalEmptyLaneSamples (double sampleRate) noexcept
    {
        return (juce::int64) (juce::jmax (8000.0, sampleRate) * kNotionalEmptyLaneSec);
    }

    inline juce::int64 recordingTimelineSpanSamples (juce::int64 recordHead,
                                                     juce::int64 loadedTake,
                                                     double sampleRate) noexcept
    {
        return juce::jmax (notionalEmptyLaneSamples (sampleRate),
                           juce::jmax (recordHead, loadedTake));
    }

    // Keep a fixed time scale as a fresh take grows. At 1x, one viewport
    // initially spans five minutes; after that, content widens instead of
    // squeezing the entire take into the same pixels and pinning the head at
    // the right edge. The viewport can then genuinely follow a long take.
    inline int recordingContentWidth (int viewportWidth, float zoom,
                                      juce::int64 timelineSpan,
                                      juce::int64 initialSpan) noexcept
    {
        const double ratio = (double) juce::jmax (timelineSpan, initialSpan)
                           / (double) juce::jmax ((juce::int64) 1, initialSpan);
        return (int) juce::jlimit ((double) juce::jmax (1, viewportWidth),
                                  (double) (std::numeric_limits<int>::max() / 4),
                                  (double) viewportWidth * (double) zoom * ratio);
    }

    inline float steppedTimelineZoom (float current, bool zoomIn) noexcept
    {
        constexpr float step = 1.41f;
        return juce::jlimit (1.0f, kMaxTimelineZoom,
                             zoomIn ? current * step : current / step);
    }

    struct TimelineTickRange
    {
        juce::int64 first { 1 }, last { 0 }; // empty by default
    };

    // A deep zoom can put millions of grid ticks outside the viewport. Bound
    // drawing work to the visible time range while retaining one edge tick.
    inline TimelineTickRange visibleTimelineTicks (double step, double totalSec,
                                                    double visibleStartSec,
                                                    double visibleEndSec) noexcept
    {
        if (step <= 0.0 || totalSec <= 0.0 || visibleEndSec < visibleStartSec)
            return {};
        const auto first = (juce::int64) juce::jmax (1.0,
            std::floor (juce::jmax (0.0, visibleStartSec) / step) - 1.0);
        const auto last = (juce::int64) juce::jmin (
            std::ceil (totalSec / step) - 1.0,
            std::ceil (juce::jmax (0.0, visibleEndSec) / step) + 1.0);
        return { first, last };
    }

    // Auto-follow must yield to an engineer browsing a rolling take. Keep this
    // small state machine independent of the viewport so the distinction
    // between a manual pan and our own page-scroll can be regression-tested.
    class TimelineFollowState
    {
    public:
        void transportChanged (bool active) noexcept
        {
            if (active && ! transportActive)
                following = true;  // each new play/record pass starts at the live edge
            transportActive = active;
        }

        void horizontalScroll (int beforeX, int afterX, bool programmatic) noexcept
        {
            if (transportActive && ! programmatic && beforeX != afterX)
                following = false;
        }

        void userZoom() noexcept
        {
            if (transportActive) following = false;
        }

        void setFollowing (bool shouldFollow) noexcept { following = shouldFollow; }
        bool isFollowing() const noexcept { return following; }
        bool isTransportActive() const noexcept { return transportActive; }

    private:
        bool following { true };
        bool transportActive { false };
    };

    // Which clip on `dst` corresponds to the clip [start, start+len) on another
    // track. Clip INDICES are per-track, so an edit-group broadcast that reuses
    // the source index edits whichever clip happens to sit at that position on
    // the peer. Match by timeline overlap instead: of the peer clips containing
    // the source clip's midpoint, the one sharing the most of its span (lists
    // are not in timeline order, and clips can overlap). -1 = the peer has
    // nothing there (skip it).
    inline int clipIndexAtMidpoint (const std::vector<Clip>& dst,
                                    juce::int64 srcStart, juce::int64 srcLen) noexcept
    {
        if (srcLen <= 0) return -1;
        const juce::int64 mid = srcStart + srcLen / 2;
        int best = -1;
        juce::int64 bestShared = -1;
        for (int i = 0; i < (int) dst.size(); ++i)
        {
            const auto& c = dst[(size_t) i];
            const auto end = c.timelineStartSamples + c.fileLengthSamples;
            if (mid < c.timelineStartSamples || mid >= end) continue;
            const auto shared = juce::jmin (end, srcStart + srcLen)
                              - juce::jmax (c.timelineStartSamples, srcStart);
            if (shared > bestShared) { best = i; bestShared = shared; }
        }
        return best;
    }

    // The clip on `dst` that is the same edit as clip srcIdx of `src`, or -1
    // when none lines up with it. The exact span decides first, counting
    // identical stacked spans in order, so a short clip pasted inside a long
    // one or a clip dragged over its neighbour still finds its own twin: a
    // midpoint alone lands on whichever overlapping clip it falls in. A stereo
    // partner that has drifted out of step (a session edited by an older
    // build) keeps its parallel index while the two lists are the same length.
    // Nothing else lines up. Every clip EDIT goes by this: taking the clip
    // under the midpoint moved, trimmed, faded or deleted an edit-group
    // member's whole long clip for a 2 s clip on another member.
    inline int linedUpClipIndex (const std::vector<Clip>& src, int srcIdx,
                                 const std::vector<Clip>& dst, bool stereoPartner) noexcept
    {
        if (srcIdx < 0 || srcIdx >= (int) src.size()) return -1;
        const auto& source = src[(size_t) srcIdx];
        const auto sameSpan = [&source] (const Clip& c)
        {
            return c.timelineStartSamples == source.timelineStartSamples
                && c.fileLengthSamples == source.fileLengthSamples;
        };

        int rank = 0;
        for (int i = 0; i < srcIdx; ++i)
            if (sameSpan (src[(size_t) i])) ++rank;
        int firstSameSpan = -1;
        for (int i = 0; i < (int) dst.size(); ++i)
            if (sameSpan (dst[(size_t) i]))
            {
                if (firstSameSpan < 0) firstSameSpan = i;
                if (rank-- == 0) return i;
            }
        if (firstSameSpan >= 0) return firstSameSpan;

        if (stereoPartner && dst.size() == src.size()) return srcIdx;
        return -1;
    }

    // linedUpClipIndex, else the clip under the source's midpoint sharing the
    // most of its span. Only for DRAWING a drifted R lane under L's clip
    // (rightLaneWaveFor): no edit lands on a clip by overlap.
    inline int matchingClipIndex (const std::vector<Clip>& src, int srcIdx,
                                  const std::vector<Clip>& dst, bool stereoPartner) noexcept
    {
        if (const int i = linedUpClipIndex (src, srcIdx, dst, stereoPartner); i >= 0) return i;
        if (srcIdx < 0 || srcIdx >= (int) src.size()) return -1;
        const auto& source = src[(size_t) srcIdx];
        return clipIndexAtMidpoint (dst, source.timelineStartSamples, source.fileLengthSamples);
    }

    // Overlapping neighbours IN TIMELINE ORDER, as (outgoing, incoming) list
    // indices -- the crossfades the EDIT lane draws and lets you drag. A Move
    // never re-sorts a clip list, so list neighbours are not timeline
    // neighbours: pairing them drew a crossfade across a clip dragged past
    // its neighbour (and the gap between them), and its handle wrote fades
    // as long as both clips. Overlaps under minOverlap samples are too small
    // to read and are skipped.
    // A pair is a crossfade only where the two really meet at a boundary: the
    // incoming clip starts inside the outgoing one (after its start) and ends
    // after it. A short clip pasted inside a long one is not a crossfade:
    // pairing it drew an X over the short clip whose handle faded out the END
    // of the long one, far from the edit. Enclosed clips are stepped over, so
    // the long clip still crossfades into the clip that carries on past its end.
    inline std::vector<std::pair<int, int>> timelineCrossfades (const std::vector<Clip>& clips,
                                                                juce::int64 minOverlap = 64)
    {
        std::vector<int> order (clips.size());
        std::iota (order.begin(), order.end(), 0);
        std::stable_sort (order.begin(), order.end(), [&clips] (int a, int b)
        {
            return clips[(size_t) a].timelineStartSamples < clips[(size_t) b].timelineStartSamples;
        });
        std::vector<std::pair<int, int>> pairs;
        for (size_t k = 0; k + 1 < order.size(); ++k)
        {
            const auto& a = clips[(size_t) order[k]];
            const auto aEnd = a.timelineStartSamples + a.fileLengthSamples;
            for (size_t j = k + 1; j < order.size(); ++j)
            {
                const auto& b = clips[(size_t) order[j]];
                if (aEnd - b.timelineStartSamples < minOverlap) break;   // starts too late, as do the rest
                if (b.timelineStartSamples + b.fileLengthSamples <= aEnd) continue;   // inside a
                if (b.timelineStartSamples > a.timelineStartSamples)
                    pairs.emplace_back (order[k], order[j]);
                break;   // b carries on past a's end: a's one crossfade, or (same start) none
            }
        }
        return pairs;
    }
}
