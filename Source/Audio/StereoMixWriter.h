#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include "CheckedFileStream.h"

#include <array>
#include <atomic>
#include <memory>

namespace zynforge
{
    // StereoMix.wav's writer. The audio callback hands it each block and never
    // waits: no lock and no signal to the writer thread, which polls instead.
    // (JUCE's ThreadedWriter wakes its thread on every block, and that takes a
    // mutex in the callback.) The writer thread does everything else: the
    // file writes, a stretch of silence where the device was away, and the
    // flag that says a write failed (JUCE's drops a writer's result).
    class StereoMixWriter final : private juce::TimeSliceClient
    {
    public:
        // `failed` outlives this writer (it is the engine's), and is raised on
        // any write the file did not take, a full queue included. `fileFailed`
        // is the stream's own: a short close shows only once the writer is gone.
        // `holeFramesIn` (the engine's too, or null) counts the frames a full
        // queue lost; the file holds silence in their place.
        StereoMixWriter (std::unique_ptr<juce::AudioFormatWriter> innerIn, juce::TimeSliceThread& threadIn,
                         int bufferFrames, std::atomic<bool>& failedIn, CheckedFileStream::Failed fileFailedIn,
                         int flushIntervalFrames, std::atomic<juce::int64>* holeFramesIn = nullptr)
            : writer (std::move (innerIn)), thread (threadIn), failed (failedIn),
              fileFailed (std::move (fileFailedIn)), holeFrames (holeFramesIn), fifo (bufferFrames),
              buffer ((int) writer->getNumChannels(), bufferFrames),
              silence ((int) writer->getNumChannels(), kSilenceFrames),
              flushInterval (flushIntervalFrames)
        {
            // Only `silence` is cleared: the queue's buffer is read only where
            // the callback wrote, and clearing it would leave its flag to race.
            silence.clear();
            thread.addTimeSliceClient (this);
        }

        // Writes what is queued, a hole still owed at the end, then a lead-in
        // still owed, and closes the file. The audio thread is done with this
        // writer by now (the engine drops it under stereoMixLock).
        ~StereoMixWriter() override
        {
            thread.removeTimeSliceClient (this);   // waits out a slice in progress
            while (writePending()) {}
            // Lost at the very end: the tracks hold those frames, so the mix
            // ends where they do. The gap queue is empty now.
            if (placeHole())
                while (writePending()) {}
            writer.reset();
            if (fileFailed != nullptr && fileFailed->load()) failed.store (true, std::memory_order_relaxed);
        }

        // Audio thread. False when the queue is full: those frames are lost,
        // but never their time. They are a hole of silence at this point in
        // the file, queued ahead of the next block the queue takes (or written
        // as the writer closes), so the mix never runs ahead of the tracks
        // (CAP-01, 2026-12-05: a session drive that paused for more than the
        // queue held shifted the rest of the take's mix early).
        bool write (const float* const* channels, int numSamples) noexcept
        {
            if (numSamples <= 0) return true;
            int start1, size1, start2, size2;
            fifo.prepareToWrite (numSamples, start1, size1, start2, size2);
            // A hole still owed goes in first; while it cannot, this block joins it.
            if (size1 + size2 < numSamples || ! placeHole())
            {
                holePending += numSamples;
                if (holeFrames != nullptr) holeFrames->fetch_add (numSamples, std::memory_order_relaxed);
                failed.store (true, std::memory_order_relaxed);
                return false;
            }
            for (int c = 0; c < buffer.getNumChannels(); ++c)
            {
                buffer.copyFrom (c, start1, channels[c], size1);
                if (size2 > 0) buffer.copyFrom (c, start2, channels[c] + size1, size2);
            }
            fifo.finishedWrite (size1 + size2);
            queued += numSamples;
            return true;
        }

        // Audio thread, before the block that follows a stretch the device
        // did not deliver (a ride-through's return, a cycle CoreAudio skipped):
        // that many frames of silence go in at this point, as in every track.
        // Gaps queue, so two that come closer together than the writer thread
        // runs (two skipped cycles a block apart) both land. Only a gap the
        // queue has no room for marks the mix failed; its silence then waits
        // with the hole, so the time is still kept.
        void addGap (juce::int64 frames) noexcept
        {
            if (frames <= 0) return;
            if (placeHole() && queueGap (frames)) return;
            holePending += frames;
            failed.store (true, std::memory_order_relaxed);
        }

        // Gaps waiting for the writer thread. It takes each within
        // milliseconds, and at most one gap comes per block.
        static constexpr int kMaxPendingGaps = 64;

    private:
        static constexpr int kSilenceFrames = 4096;

        // Audio thread: the silence owed for frames that never reached the
        // queue goes in as a gap here. True once nothing is owed.
        bool placeHole() noexcept
        {
            if (holePending <= 0) return true;
            if (! queueGap (holePending)) return false;
            holePending = 0;
            return true;
        }

        bool queueGap (juce::int64 frames) noexcept
        {
            const auto next = gapsAdded.load (std::memory_order_relaxed);   // this thread's own
            if (next - gapsTaken.load (std::memory_order_acquire) >= kMaxPendingGaps) return false;
            auto& gap = gaps[(size_t) (next % kMaxPendingGaps)];
            gap.at = queued;
            gap.frames = frames;
            gapsAdded.store (next + 1, std::memory_order_release);
            return true;
        }

        int useTimeSlice() override { return writePending() ? 0 : 5; }

        // Writer thread. True while it wrote something.
        bool writePending()
        {
            // Ready first, then the gaps: a block queued after a gap is only
            // seen once the gap that comes before it is.
            const int ready = fifo.getNumReady();
            const auto taken = gapsTaken.load (std::memory_order_relaxed);   // this thread's own
            juce::int64 at = -1, length = 0;
            if (taken < gapsAdded.load (std::memory_order_acquire))
            {
                // The audio thread leaves this slot alone until it is taken.
                const auto& gap = gaps[(size_t) (taken % kMaxPendingGaps)];
                at = gap.at;
                length = gap.frames;
            }
            if (at >= 0 && at == consumed)
            {
                for (auto left = length; left > 0;)
                {
                    const int count = (int) juce::jmin (left, (juce::int64) kSilenceFrames);
                    writeFrom (silence, 0, count);
                    left -= count;
                }
                gapsTaken.store (taken + 1, std::memory_order_release);
                return true;
            }
            int wanted = ready;
            if (at >= 0) wanted = (int) juce::jmin ((juce::int64) ready, at - consumed);
            if (wanted <= 0) return false;
            int start1, size1, start2, size2;
            fifo.prepareToRead (wanted, start1, size1, start2, size2);
            writeFrom (buffer, start1, size1);
            writeFrom (buffer, start2, size2);
            fifo.finishedRead (size1 + size2);
            consumed += size1 + size2;
            return size1 + size2 > 0;
        }

        void writeFrom (const juce::AudioBuffer<float>& source, int start, int count)
        {
            if (count <= 0) return;
            if (! writer->writeFromAudioSampleBuffer (source, start, count))
                failed.store (true, std::memory_order_relaxed);
            untilFlush -= count;
            if (flushInterval > 0 && untilFlush <= 0)
            {
                untilFlush = flushInterval;
                writer->flush();
            }
        }

        std::unique_ptr<juce::AudioFormatWriter> writer;
        juce::TimeSliceThread& thread;
        std::atomic<bool>& failed;
        CheckedFileStream::Failed fileFailed;
        std::atomic<juce::int64>* holeFrames;
        juce::AbstractFifo fifo;
        juce::AudioBuffer<float> buffer, silence;
        juce::int64 queued { 0 };      // audio thread: frames queued so far
        juce::int64 holePending { 0 }; // audio thread: silence owed where the queue had no room
        juce::int64 consumed { 0 };    // writer thread: of those, frames written
        // A ring of gaps, one writer each side: the audio thread fills a slot
        // and then counts it added; the writer thread writes it and then
        // counts it taken. `at` is where in `queued` the silence goes.
        struct Gap { juce::int64 at { 0 }, frames { 0 }; };
        std::array<Gap, (size_t) kMaxPendingGaps> gaps {};
        std::atomic<juce::int64> gapsAdded { 0 }, gapsTaken { 0 };
        const int flushInterval;
        int untilFlush { 0 };   // the first write puts a length in the header at once

        JUCE_DECLARE_NON_COPYABLE (StereoMixWriter)
    };
}
