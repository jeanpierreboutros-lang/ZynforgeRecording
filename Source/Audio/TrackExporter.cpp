#include "TrackExporter.h"
#include "BwfStamp.h"
#include "CheckedFileStream.h"
#include "FloatAiffWriter.h"
#include "CheckedReaderSource.h"
#include "MultiPartReader.h"
#include "PunchSplice.h"
#include "SincResampler.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <vector>

namespace zynforge
{
    namespace
    {
        juce::File temporarySibling (const juce::File& finalFile,
                                     const juce::String& extension)
        {
            return finalFile.getSiblingFile ("." + finalFile.getFileNameWithoutExtension()
                                             + "-" + juce::Uuid().toString()
                                             + ".partial" + extension);
        }

        bool installCompletedExport (const juce::File& temporary,
                                     const juce::File& destination,
                                     juce::String& error)
        {
            if (temporary.replaceFileIn (destination)) return true;
            temporary.deleteFile();
            error = "Could not install completed export; previous file was preserved";
            return false;
        }

        constexpr const char* kFinalWriteFailed = "Final write failed (destination full?)";
        constexpr const char* kCancelled = "Cancelled";

        bool stopped (const std::atomic<bool>* cancel) noexcept
        {
            return cancel != nullptr && cancel->load (std::memory_order_relaxed);
        }

        bool overFullScale (const juce::AudioFormatWriter& writer, const juce::AudioBuffer<float>& block, int samples)
        {
            return ! writer.isFloatingPoint() && block.getMagnitude (0, samples) > 1.0f;
        }

        struct ChannelSource { juce::AudioFormatReader* reader; int channel; };

        // 16-bit delivery. JUCE's 16-bit writers keep the top 16 bits of each
        // int32 they are handed, a plain shift, so every sample was floored: a
        // half-step DC bias and a distortion that follows the signal down
        // fades and reverb tails. Audio with more than 16 bits is rounded with
        // TPDF dither (two uniform draws, +/-1 step) into int32s that sit on a
        // 16-bit step, which the writers keep exactly. A 16-bit source has
        // nothing below the step and goes across unchanged; 24-bit and float
        // files never come here.
        class SixteenBitDither
        {
        public:
            static bool wanted (const juce::AudioFormatWriter& writer)
            {
                return ! writer.isFloatingPoint() && writer.getBitsPerSample() == 16;
            }

            static bool deeperThanSixteen (const juce::AudioFormatReader& reader)
            {
                return reader.usesFloatingPointData || reader.bitsPerSample > 16;
            }

            // int32 audio as readers give it (full scale 2^31), in place.
            void fromInts (int* samples, int count)
            {
                for (int i = 0; i < count; ++i) samples[i] = step ((double) samples[i] / 65536.0, true);
            }

            // Floats at full scale 1.0, as JUCE reads a 16-bit file. A channel
            // that was 16-bit to begin with is put back on its own steps.
            bool write (juce::AudioFormatWriter& writer, const float* const* channels, int numChannels, int count,
                        const std::vector<bool>* deeper = nullptr)
            {
                scratch.resize ((size_t) numChannels);
                pointers.assign ((size_t) numChannels + 1, nullptr);   // writers read to a null
                for (int c = 0; c < numChannels; ++c)
                {
                    auto& out = scratch[(size_t) c];
                    out.resize ((size_t) count);
                    const bool dither = deeper == nullptr || (size_t) c >= deeper->size() || (*deeper)[(size_t) c];
                    for (int i = 0; i < count; ++i) out[(size_t) i] = step ((double) channels[c][i] * 32768.0, dither);
                    pointers[(size_t) c] = out.data();
                }
                return writer.write (pointers.data(), count);
            }

        private:
            int step (double steps, bool dither)
            {
                if (! std::isfinite (steps)) steps = steps > 0.0 ? 32767.0 : steps < 0.0 ? -32768.0 : 0.0;
                if (dither) steps += random.nextDouble() - random.nextDouble();
                return (int) juce::jlimit (-32768.0, 32767.0, std::floor (steps + 0.5)) * 65536;
            }

            juce::Random random;
            std::vector<std::vector<int>> scratch;
            std::vector<const int*> pointers;
        };

        // A take's Description: "sTRK<n>=<name>" lines, then the take's text.
        struct ChannelNames { std::map<int, juce::String> names; juce::String rest; };

        ChannelNames splitChannelNames (const juce::String& description)
        {
            ChannelNames out;
            auto rest = description;
            while (rest.startsWith ("sTRK"))
            {
                const auto end = rest.indexOf ("\r\n"), equals = rest.indexOfChar ('=');
                if (end < 0 || equals < 0 || equals > end) break;
                const int channel = rest.substring (4, equals).getIntValue();
                if (channel < 1) break;
                out.names[channel] = rest.substring (equals + 1, end);
                rest = rest.substring (end + 2);
            }
            out.rest = rest;
            return out;
        }

        // The broadcast stamp of the take a file is made from: its text and its
        // place in the day, at the file's own rate. A file of one channel of a
        // pair names only that channel; a pair made of two mono takes names both.
        // Empty for a source with no bext, and for containers that have none.
        juce::StringPairArray broadcastStampFor (ExportFormat format, const juce::AudioFormatReader& source,
                                                 double destRate, int onlyChannel,
                                                 const juce::AudioFormatReader* right = nullptr)
        {
            if (format != ExportFormat::Wav24) return {};
            auto stamp = bextFieldsOf (source);
            if (stamp.size() == 0) return {};
            const auto timeKey = juce::WavAudioFormat::bwavTimeReference;
            if (stamp.containsKey (timeKey) && source.sampleRate > 0.0
                && ! juce::approximatelyEqual (source.sampleRate, destRate))
                stamp.set (timeKey, juce::String ((juce::int64) std::llround (
                    (double) stamp[timeKey].getLargeIntValue() * destRate / source.sampleRate)));
            const auto descriptionKey = juce::WavAudioFormat::bwavDescription;
            const auto own = splitChannelNames (stamp[descriptionKey]);
            if (right != nullptr)
            {
                const auto other = splitChannelNames (right->metadataValues[descriptionKey]);
                const auto first = [] (const ChannelNames& n) { return n.names.empty() ? juce::String() : n.names.begin()->second; };
                stamp.set (descriptionKey, bwf::channelDescription (own.rest, first (own), first (other)));
            }
            else if (onlyChannel >= 0 && source.numChannels > 1)
            {
                const auto name = own.names.find (onlyChannel + 1);
                stamp.set (descriptionKey, bwf::channelDescription (
                    own.rest, name != own.names.end() ? name->second : juce::String()));
            }
            return stamp;
        }

        // At the session rate the samples go across as the file holds them.
        // Through floats a 24-bit value can come back one step low, because
        // the two conversions do not scale alike, and a resampler at ratio 1
        // is still a low-pass. Only a change of type goes through floats.
        juce::String copySameRate (const std::vector<ChannelSource>& outputs, juce::AudioFormatWriter& writer,
                                   juce::int64 length, const std::atomic<bool>* cancel, bool& clipped)
        {
            constexpr int block = 4096;
            const int channels = (int) outputs.size();
            const bool sameType = std::all_of (outputs.begin(), outputs.end(), [&writer] (const ChannelSource& o)
                                               { return o.reader->usesFloatingPointData == writer.isFloatingPoint(); });

            juce::AudioBuffer<float> audio (channels, block);
            std::vector<const int*> asInts ((size_t) channels + 1, nullptr);   // writers read to a null
            for (int c = 0; c < channels; ++c)
                asInts[(size_t) c] = reinterpret_cast<const int*> (audio.getReadPointer (c));

            std::vector<std::vector<float*>> planes;
            for (int c = 0; c < channels; ++c)
            {
                planes.emplace_back ((size_t) outputs[(size_t) c].reader->numChannels, nullptr);
                planes.back()[(size_t) outputs[(size_t) c].channel] = audio.getWritePointer (c);
            }

            // A 16-bit file from a deeper source is dithered, channel by channel.
            const bool toSixteen = SixteenBitDither::wanted (writer);
            std::vector<bool> deeper;
            for (const auto& o : outputs) deeper.push_back (SixteenBitDither::deeperThanSixteen (*o.reader));
            SixteenBitDither dither;

            for (juce::int64 position = 0; position < length; position += block)
            {
                if (stopped (cancel)) return kCancelled;
                const int count = (int) juce::jmin ((juce::int64) block, length - position);
                for (int c = 0; c < channels; ++c)
                {
                    auto* reader = outputs[(size_t) c].reader;
                    auto& plane = planes[(size_t) c];
                    const bool read = sameType
                        ? reader->read (reinterpret_cast<int* const*> (plane.data()), (int) plane.size(),
                                        position, count, false)
                        : reader->read (plane.data(), (int) plane.size(), position, count);
                    if (! read) return "Read failed";
                }
                if (! sameType) clipped = clipped || overFullScale (writer, audio, count);
                if (sameType && toSixteen)
                    for (int c = 0; c < channels; ++c)
                        if (deeper[(size_t) c]) dither.fromInts (reinterpret_cast<int*> (audio.getWritePointer (c)), count);
                const bool written = sameType  ? writer.write (asInts.data(), count)
                                   : toSixteen ? dither.write (writer, audio.getArrayOfReadPointers(), channels, count, &deeper)
                                               : writer.writeFromFloatArrays (audio.getArrayOfReadPointers(), channels, count);
                if (! written) return "Write failed (destination full?)";
            }
            return {};
        }
    }

    // Bit depth the chosen container can actually write. FLAC tops out at
    // 24-bit, so a blanket jlimit(16, 32) handed it 32 and createWriterFor
    // returned nullptr -- the export died with an opaque "Cannot create
    // writer" instead of just using the best depth FLAC supports.
    static int bitsForFormat (ExportFormat fmt, int requested)
    {
        if (fmt == ExportFormat::Flac24) return juce::jlimit (16, 24, requested);
        return juce::jlimit (16, 32, requested);
    }

    juce::String TrackExporter::sizeRefusal (const ExportOptions& opts, int numChannels,
                                             juce::int64 frames)
    {
        if (opts.format != ExportFormat::Aiff24) return {};
        const bool floating = bitsForFormat (opts.format, opts.bitsPerSample) == 32;
        const auto limit = floating ? FloatAiffWriter::kMaxDataBytes : (juce::uint64) 0xfff00000u;
        const auto bytes = (juce::uint64) juce::jmax<juce::int64> (0, frames) * (juce::uint64) numChannels
                         * (juce::uint64) (bitsForFormat (opts.format, opts.bitsPerSample) / 8);
        if (bytes <= limit) return {};
        return "An AIFF file of this format stops at " + juce::String ((double) limit / 1.0e9, 1)
             + " GB and this one needs " + juce::String ((double) bytes / 1.0e9, 1)
             + " GB. Export WAV or FLAC instead.";
    }

    TrackExporter::TrackExporter()
    {
        // JUCE's basic set already includes FLAC when JUCE_USE_FLAC is
        // enabled (as it is for this target). Registering it again trips a
        // Debug assertion and leaves a duplicate handler in Release builds.
        formatManager.registerBasicFormats();
    }

    juce::String TrackExporter::extensionFor (ExportFormat f)
    {
        switch (f)
        {
            case ExportFormat::Wav24:  return ".wav";
            case ExportFormat::Aiff24: return ".aif";
            case ExportFormat::Flac24: return ".flac";
        }
        return ".wav";
    }

    static std::unique_ptr<juce::AudioFormatWriter> makePcmWriter (
        ExportFormat fmt,
        juce::OutputStream* out,
        double sampleRate,
        unsigned int numChannels,
        int bitsPerSample,
        const juce::StringPairArray& stamp = {})
    {
        switch (fmt)
        {
            case ExportFormat::Wav24:
            {
                juce::WavAudioFormat f;
                return std::unique_ptr<juce::AudioFormatWriter> (
                    f.createWriterFor (out, sampleRate, numChannels, bitsPerSample, stamp, 0));
            }
            case ExportFormat::Aiff24:
            {
                if (bitsPerSample == 32)
                    return std::unique_ptr<juce::AudioFormatWriter> (
                        FloatAiffWriter::create (out, sampleRate, numChannels));
                juce::AiffAudioFormat f;
                return std::unique_ptr<juce::AudioFormatWriter> (
                    f.createWriterFor (out, sampleRate, numChannels, bitsPerSample, {}, 0));
            }
            case ExportFormat::Flac24:
            {
                juce::FlacAudioFormat f;
                return std::unique_ptr<juce::AudioFormatWriter> (
                    f.createWriterFor (out, sampleRate, numChannels, bitsPerSample, {}, 5));
            }
        }
        return {};
    }

    bool TrackExporter::exportTrack (const juce::File& source,
                                     const juce::File& destWithoutExt,
                                     const ExportOptions& opts,
                                     juce::String& outError,
                                     const std::atomic<bool>* cancel)
    {
        outError.clear();

        if (! source.existsAsFile()) { outError = "Source not found"; return false; }

        // A take can be split across continuation parts (Track_NN_partXX from
        // continue-recording or auto-split). Stitch them so the export contains
        // the WHOLE take, not just part 1 -- the raw export used to silently
        // drop everything after the first stop.
        const auto parts = findTakeParts (source);
        std::unique_ptr<juce::AudioFormatReader> reader (
            ConcatReader::create (formatManager, parts));
        if (reader == nullptr && parts.size() > 1)
        {
            // create() refused a multi-part take because a MIDDLE part is
            // missing/unreadable -- do NOT silently fall back to exporting part
            // 1 (which drops the later parts and reports success on a "never
            // lose audio" tool). Fail loudly so the engineer knows.
            outError = "Take has a missing/unreadable part -- export would be truncated";
            return false;
        }
        if (reader == nullptr) { outError = "Cannot read source"; return false; }

        const auto sourceChannels = (int) reader->numChannels;
        const int  onlyChannel = opts.onlyChannel < sourceChannels ? opts.onlyChannel : -1;
        const auto channels  = onlyChannel >= 0 ? 1 : sourceChannels;
        const auto srcSR     = reader->sampleRate;
        const auto destSR    = opts.sampleRate;
        const auto srcLen    = reader->lengthInSamples;
        const auto destLen   = (juce::int64) ((double) srcLen * destSR / srcSR);
        outError = sizeRefusal (opts, channels, destLen);
        if (outError.isNotEmpty()) return false;

        const auto finalPcmFile = destWithoutExt.withFileExtension (extensionFor (opts.format));
        const auto destPcmFile = temporarySibling (finalPcmFile, ".wav");
        const auto closeFailed = CheckedFileStream::makeFailedFlag();
        auto outStream = CheckedFileStream::open (destPcmFile, closeFailed);
        if (outStream == nullptr) { outError = "Cannot write to destination"; return false; }

        auto writer = makePcmWriter (opts.format, outStream.get(), destSR, (unsigned int) channels,
                                     bitsForFormat (opts.format, opts.bitsPerSample),
                                     broadcastStampFor (opts.format, *reader, destSR, onlyChannel));
        if (writer == nullptr)
        {
            outStream.reset();
            destPcmFile.deleteFile();
            outError = "Cannot create writer";
            return false;
        }
        outStream.release(); // writer owns the stream now

        bool clipped = false;
        const juce::ScopeGuard countClipped { [this, &clipped] { if (clipped) ++clippedFiles; } };

        // Same-rate export: copy straight through, so the stems line up with
        // the originals when they go back into another DAW.
        if (juce::approximatelyEqual (srcSR, destSR))
        {
            std::vector<ChannelSource> outputs;
            for (int c = 0; c < channels; ++c) outputs.push_back ({ reader.get(), onlyChannel >= 0 ? onlyChannel : c });
            outError = copySameRate (outputs, *writer, srcLen, cancel, clipped);
            if (outError.isNotEmpty())
            {
                writer = nullptr; destPcmFile.deleteFile();
                return false;
            }
            if (! flushFloatAiffBeforeClose (writer.get()))
            {
                outError = "Final audio header flush failed";
                writer = nullptr; destPcmFile.deleteFile();
                return false;
            }
            writer = nullptr;   // flush + close
            if (closeFailed->load())
            {
                outError = kFinalWriteFailed;
                destPcmFile.deleteFile();
                return false;
            }
            return installCompletedExport (destPcmFile, finalPcmFile, outError);
        }

        // Keep the reader alive and propagate decoder/I/O failures through resampling.
        CheckedReaderSource readerSrc (*reader);
        SincResampler resampler (&readerSrc, sourceChannels);
        resampler.setResamplingRatio (srcSR / destSR);
        const int block = 4096;
        resampler.prepareToPlay (block, destSR);

        juce::AudioBuffer<float> buf (sourceChannels, block);
        juce::int64 written = 0;
        const bool toSixteen = SixteenBitDither::wanted (*writer);
        SixteenBitDither dither;
        while (written < destLen)
        {
            if (stopped (cancel))
            {
                outError = kCancelled;
                writer = nullptr;
                resampler.releaseResources();
                destPcmFile.deleteFile();
                return false;
            }
            const int thisBlock = (int) juce::jmin ((juce::int64) block, destLen - written);
            buf.clear();
            juce::AudioSourceChannelInfo info (&buf, 0, thisBlock);
            resampler.getNextAudioBlock (info);
            if (readerSrc.hasFailed())
            {
                outError = "Read failed";
                writer = nullptr;
                resampler.releaseResources();
                destPcmFile.deleteFile();
                return false;
            }

            clipped = clipped || overFullScale (*writer, buf, thisBlock);
            const auto* arr = buf.getArrayOfReadPointers() + juce::jmax (0, onlyChannel);
            if (! (toSixteen ? dither.write (*writer, arr, channels, thisBlock)
                             : writer->writeFromFloatArrays (arr, channels, thisBlock)))
            {
                // Close + DELETE the partial file. Returning with it in place
                // left a truncated export on disk that looks like a finished
                // one -- the worst outcome for a "never lose audio" tool.
                outError = "Write failed (destination full?)";
                writer = nullptr;
                resampler.releaseResources();
                destPcmFile.deleteFile();
                return false;
            }
            written += thisBlock;
        }
        if (! flushFloatAiffBeforeClose (writer.get()))
        {
            outError = "Final audio header flush failed";
            writer = nullptr; resampler.releaseResources(); destPcmFile.deleteFile();
            return false;
        }
        writer = nullptr;     // flush + close
        resampler.releaseResources();
        if (closeFailed->load())
        {
            outError = kFinalWriteFailed;
            destPcmFile.deleteFile();
            return false;
        }

        return installCompletedExport (destPcmFile, finalPcmFile, outError);
    }

    bool TrackExporter::exportStereoPair (const juce::File& sourceL,
                                          const juce::File& sourceR,
                                          const juce::File& destWithoutExt,
                                          const ExportOptions& opts,
                                          juce::String& outError,
                                          const std::atomic<bool>* cancel)
    {
        outError.clear();
        if (! sourceL.existsAsFile() || ! sourceR.existsAsFile())
        { outError = "Source not found"; return false; }

        // Stitch each side's continuation parts. A missing/corrupt middle part
        // is a hard error: falling back to part 1 silently truncated exports.
        std::unique_ptr<juce::AudioFormatReader> readerL (
            ConcatReader::create (formatManager, findTakeParts (sourceL)));
        std::unique_ptr<juce::AudioFormatReader> readerR (
            ConcatReader::create (formatManager, findTakeParts (sourceR)));
        if (readerL == nullptr || readerR == nullptr) { outError = "Cannot read source"; return false; }
        if (readerL->sampleRate != readerR->sampleRate)
        {
            outError = "Stereo source sample rates must match";
            return false;
        }

        const auto srcSR   = readerL->sampleRate;
        const auto destSR  = opts.sampleRate;
        const auto srcLen  = juce::jmax (readerL->lengthInSamples, readerR->lengthInSamples);
        const auto destLen = (juce::int64) ((double) srcLen * destSR / srcSR);
        outError = sizeRefusal (opts, 2, destLen);
        if (outError.isNotEmpty()) return false;

        const auto finalPcmFile = destWithoutExt.withFileExtension (extensionFor (opts.format));
        const auto destPcmFile = temporarySibling (finalPcmFile, ".wav");
        const auto closeFailed = CheckedFileStream::makeFailedFlag();
        auto outStream = CheckedFileStream::open (destPcmFile, closeFailed);
        if (outStream == nullptr) { outError = "Cannot write to destination"; return false; }

        auto writer = makePcmWriter (opts.format, outStream.get(), destSR, 2,   // 2 channels
                                     bitsForFormat (opts.format, opts.bitsPerSample),
                                     broadcastStampFor (opts.format, *readerL, destSR, -1, readerR.get()));
        if (writer == nullptr)
        {
            outStream.reset();
            destPcmFile.deleteFile();
            outError = "Cannot create writer";
            return false;
        }
        outStream.release();

        bool clipped = false;
        const juce::ScopeGuard countClipped { [this, &clipped] { if (clipped) ++clippedFiles; } };

        if (juce::approximatelyEqual (srcSR, destSR))
        {
            outError = copySameRate ({ { readerL.get(), 0 }, { readerR.get(), 0 } }, *writer, srcLen, cancel, clipped);
            const bool copied = outError.isEmpty();
            const bool finalized = copied && flushFloatAiffBeforeClose (writer.get());
            writer = nullptr;
            if (copied && (! finalized || closeFailed->load()))
                outError = finalized ? kFinalWriteFailed : "Final audio header flush failed";
            if (outError.isNotEmpty())
            {
                destPcmFile.deleteFile();
                return false;
            }
            return installCompletedExport (destPcmFile, finalPcmFile, outError);
        }

        // Each mono source resamples independently; we interleave the two
        // resampled mono blocks into one stereo block per write.
        CheckedReaderSource readerSrcL (*readerL);
        CheckedReaderSource readerSrcR (*readerR);
        SincResampler resL (&readerSrcL, 1);
        SincResampler resR (&readerSrcR, 1);
        resL.setResamplingRatio (srcSR / destSR);
        resR.setResamplingRatio (srcSR / destSR);
        const int block = 4096;
        resL.prepareToPlay (block, destSR);
        resR.prepareToPlay (block, destSR);

        juce::AudioBuffer<float> stereo (2, block), monoL (1, block), monoR (1, block);
        juce::int64 written = 0;
        const bool toSixteen = SixteenBitDither::wanted (*writer);
        SixteenBitDither dither;
        while (written < destLen)
        {
            if (stopped (cancel))
            {
                outError = kCancelled;
                writer = nullptr;
                resL.releaseResources();
                resR.releaseResources();
                destPcmFile.deleteFile();
                return false;
            }
            const int thisBlock = (int) juce::jmin ((juce::int64) block, destLen - written);
            monoL.clear(); monoR.clear();
            { juce::AudioSourceChannelInfo i (&monoL, 0, thisBlock); resL.getNextAudioBlock (i); }
            { juce::AudioSourceChannelInfo i (&monoR, 0, thisBlock); resR.getNextAudioBlock (i); }
            if (readerSrcL.hasFailed() || readerSrcR.hasFailed())
            {
                outError = "Read failed";
                writer = nullptr;
                resL.releaseResources();
                resR.releaseResources();
                destPcmFile.deleteFile();
                return false;
            }
            stereo.copyFrom (0, 0, monoL, 0, 0, thisBlock);
            stereo.copyFrom (1, 0, monoR, 0, 0, thisBlock);
            clipped = clipped || overFullScale (*writer, stereo, thisBlock);
            const auto** arr = (const float**) stereo.getArrayOfReadPointers();
            if (! (toSixteen ? dither.write (*writer, arr, 2, thisBlock)
                             : writer->writeFromFloatArrays (arr, 2, thisBlock)))
            {
                outError = "Write failed (destination full?)";
                writer = nullptr;
                resL.releaseResources();
                resR.releaseResources();
                destPcmFile.deleteFile();   // don't leave a truncated export
                return false;
            }
            written += thisBlock;
        }
        const bool finalized = flushFloatAiffBeforeClose (writer.get());
        writer = nullptr;
        resL.releaseResources();
        resR.releaseResources();

        if (! finalized || closeFailed->load())
        {
            outError = finalized ? kFinalWriteFailed : "Final audio header flush failed";
            destPcmFile.deleteFile();
            return false;
        }

        return installCompletedExport (destPcmFile, finalPcmFile, outError);
    }

    struct ExportFileStream::Dither { SixteenBitDither sixteen; };

    ExportFileStream::ExportFileStream (TrackExporter& e, const juce::File& dest,
                                        const ExportOptions& opts, double renderRate, int numChannels)
        : exporter (e), destWithoutExt (dest), options (opts), dither (std::make_unique<Dither>())
    {
        convertOnCommit = ! juce::approximatelyEqual (renderRate, opts.sampleRate);
        const auto finalFile = dest.withFileExtension (TrackExporter::extensionFor (opts.format));
        temporary = temporarySibling (finalFile, ".wav");

        closeFailed = CheckedFileStream::makeFailedFlag();
        auto stream = CheckedFileStream::open (temporary, closeFailed);
        if (stream == nullptr) return;
        writer = convertOnCommit
            ? makePcmWriter (ExportFormat::Wav24, stream.get(), renderRate, (unsigned int) numChannels, 32)
            : makePcmWriter (opts.format, stream.get(), renderRate, (unsigned int) numChannels,
                             bitsForFormat (opts.format, opts.bitsPerSample));
        if (writer != nullptr) stream.release();
    }

    ExportFileStream::~ExportFileStream()
    {
        writer = nullptr;
        temporary.deleteFile();
    }

    bool ExportFileStream::write (const juce::AudioBuffer<float>& block, int numSamples)
    {
        if (bitsForFormat (options.format, options.bitsPerSample) < 32 && block.getMagnitude (0, numSamples) > 1.0f)
            clipped = true;
        if (writer == nullptr) return false;
        if (SixteenBitDither::wanted (*writer))
            return dither->sixteen.write (*writer, block.getArrayOfReadPointers(), block.getNumChannels(), numSamples);
        return writer->writeFromAudioSampleBuffer (block, 0, numSamples);
    }

    bool ExportFileStream::commit (juce::String& error, const std::atomic<bool>* cancel)
    {
        if (writer == nullptr) { error = "Cannot write to destination"; return false; }
        const bool finalized = flushFloatAiffBeforeClose (writer.get());
        writer = nullptr;
        if (! finalized) { error = "Final audio header flush failed"; return false; }
        if (closeFailed->load()) { error = kFinalWriteFailed; return false; }

        if (convertOnCommit)
        {
            // The float sibling cannot clip; the converted file can. write()
            // measured before the conversion, and a rate change moves the
            // peaks, so the exporter's pass over the converted audio counts too.
            const int clippedBefore = exporter.getClippedFiles();
            const bool converted = exporter.exportTrack (temporary, destWithoutExt, options, error, cancel);
            clipped = clipped || exporter.getClippedFiles() > clippedBefore;
            return converted;
        }
        const auto finalFile = destWithoutExt.withFileExtension (TrackExporter::extensionFor (options.format));
        return installCompletedExport (temporary, finalFile, error);
    }
}
