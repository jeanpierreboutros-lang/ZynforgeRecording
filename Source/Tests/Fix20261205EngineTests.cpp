// Fixes from the 2026-12-05 round in the engine's area (audit of 2026-12-04):
// the audio device, the capture helper and the twin link. Each test names
// what it guards and fails on the code from before the fix.
//
//   ENG-01  A monitor output that can't run at the interface's rate never
//           re-clocks the interface, at launch or on the 1 Hz reopen: the
//           interface opens alone, the output counts as dropped, the status
//           line says why, and the watch puts the output back once it can.
//   ENG-02  A take that rode through and then ended as a device loss on an
//           input-only stand-in still gets its monitor output back.
//   DLG-03  DEVICE Apply is refused during a take, and Apply never saves an
//           empty monitor output or cancels its restore.
//   HELP-01 The capture helper rides through a restart in place of its device
//           with the window's 5 s grace; a real loss still ends the take.
//   HELP-02 A capture link that drops wakes a request waiting on it at once.
//   HELP-03 A leader take started while the twin link was down is re-linked
//           when the link comes back, so its STOP reaches the follower.
//   HELP-04 A helper-mode follower with LOCK answers the leader's STOP with the
//           true outcome of the STOP already closing its take.

#include <juce_audio_formats/juce_audio_formats.h>

#include "../Audio/AudioEngine.h"
#include "../Audio/SettingsFile.h"
#include "../Capture/CaptureDaemon.h"
#include "../Network/CaptureLink.h"
#include "../Network/TwinLink.h"
#include "../UI/AudioDeviceDialog.h"
#include "../UI/MainComponent.h"

#include <CoreFoundation/CoreFoundation.h>

#include <atomic>
#include <chrono>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

namespace zynforge
{
    namespace
    {
        constexpr double kRate     = 48000.0;
        constexpr double kHighRate = 96000.0;
        constexpr int    kBlock    = 256;

        bool pumpUntil (const std::function<bool()>& done, int timeoutMs = 10000)
        {
            const auto end = juce::Time::getMillisecondCounterHiRes() + timeoutMs;
            while (! done() && juce::Time::getMillisecondCounterHiRes() < end)
                CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.005, true);
            return done();
        }

        juce::File scratchDir (const juce::String& name)
        {
            auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory)
                           .getChildFile ("zf-fix1205-" + name + "-" + juce::Uuid().toString());
            dir.createDirectory();
            return dir;
        }

        // The gap a recorder should write between the last block before a stop
        // and the first one after it: the time between their starts, less one block.
        juce::int64 expectedGap (juce::int64 lastTicks, juce::int64 firstTicks)
        {
            const double seconds = juce::Time::highResolutionTicksToSeconds (firstTicks - lastTicks);
            return juce::jmax ((juce::int64) 0, (juce::int64) std::llround (seconds * kRate) - kBlock);
        }

        std::unique_ptr<juce::AudioFormatReader> firstTrack (const juce::File& session)
        {
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            auto files = session.getChildFile ("Audio Files").findChildFiles (juce::File::findFiles, false);
            files.sort();
            for (const auto& file : files)
                if (! file.getFileName().startsWith ("._"))
                    if (std::unique_ptr<juce::AudioFormatReader> reader { formats.createReaderFor (file) }) return reader;
            return nullptr;
        }

        // `pre` frames at 0.25, then `gap` of silence, then 0.5 to the end.
        void expectGapInTake (juce::UnitTest& test, juce::AudioFormatReader& reader, juce::int64 pre, juce::int64 gap)
        {
            juce::AudioBuffer<float> data ((int) reader.numChannels, (int) reader.lengthInSamples);
            reader.read (&data, 0, (int) reader.lengthInSamples, 0, true, false);
            test.expectWithinAbsoluteError (data.getSample (0, (int) pre - 1), 0.25f, 0.001f, "the audio before the gap moved");
            if (gap > 0)
                test.expectWithinAbsoluteError (data.getMagnitude (0, (int) pre, (int) gap), 0.0f, 0.00001f,
                                                "the gap is not silence");
            test.expectWithinAbsoluteError (data.getSample (0, (int) (pre + gap)), 0.5f, 0.001f,
                                            "the audio after the gap is not on the clock");
        }

        // ── A rig of separate devices with real rates (ENG-01, ENG-02, DLG-03) ──

        // Separate input and output devices, each with the rates it can run at
        // and the one it runs at now. A pair runs at one rate: opened at a rate
        // its input is not running, the input is moved to it, as JUCE's
        // combiner moves the interface. `reclocks` counts every such move.
        struct SplitRig
        {
            struct Side
            {
                int channels { 2 };
                juce::Array<double> rates;
                double current { 0.0 };
            };
            std::map<juce::String, Side> inputs {
                { "Interface", { 8, { 48000.0, 96000.0 }, kHighRate } },
                { "Mac Mic",   { 1, { 44100.0, 48000.0 }, kRate } } };
            std::map<juce::String, Side> outputs {
                { "HDMI",         { 2, { 48000.0 }, kRate } },
                { "Headphones",   { 2, { 44100.0, 48000.0, 96000.0 }, kRate } },
                { "Mac Speakers", { 2, { 44100.0, 48000.0 }, kRate } } };
            juce::String defaultInput { "Mac Mic" }, defaultOutput { "Mac Speakers" };
            int reclocks { 0 };

            static juce::StringArray namesOf (const std::map<juce::String, Side>& sides)
            {
                juce::StringArray names;
                for (const auto& side : sides) names.add (side.first);
                return names;
            }
            Side* input (const juce::String& name)
            {
                const auto it = inputs.find (name);
                return name.isNotEmpty() && it != inputs.end() ? &it->second : nullptr;
            }
            Side* output (const juce::String& name)
            {
                const auto it = outputs.find (name);
                return name.isNotEmpty() && it != outputs.end() ? &it->second : nullptr;
            }
            static Side headphones() { return { 2, { 44100.0, 48000.0, 96000.0 }, kRate }; }
            static Side hdmi()       { return { 2, { 48000.0 }, kRate }; }
        };

        class SplitDevice final : public juce::AudioIODevice
        {
        public:
            SplitDevice (const juce::String& out, const juce::String& in, SplitRig& rigIn)
                : juce::AudioIODevice (out.isNotEmpty() ? out : in, "Split"),
                  inputName (in), outputName (out), rig (rigIn)
            {
                if (auto* side = rig.input (in))   numIns  = side->channels;
                if (auto* side = rig.output (out)) numOuts = side->channels;
            }
            ~SplitDevice() override { close(); }

            juce::StringArray getOutputChannelNames() override { return names (numOuts); }
            juce::StringArray getInputChannelNames() override  { return names (numIns); }
            // The rates both halves have, as the combiner offers them.
            juce::Array<double> getAvailableSampleRates() override
            {
                auto* in  = rig.input (inputName);
                auto* out = rig.output (outputName);
                if (in == nullptr) return out != nullptr ? out->rates : juce::Array<double>();
                auto common = in->rates;
                if (out != nullptr) common.removeValuesNotIn (out->rates);
                return common;
            }
            juce::Array<int> getAvailableBufferSizes() override { return { 128, 256, 512 }; }
            int getDefaultBufferSize() override { return kBlock; }
            juce::String open (const juce::BigInteger& ins, const juce::BigInteger& outs, double rate, int buffer) override
            {
                if (rate <= 0.0) rate = getCurrentSampleRate();
                if (! getAvailableSampleRates().contains (rate)) return "the pair has no " + juce::String (rate) + " Hz";
                if (auto* in = rig.input (inputName); in != nullptr && std::abs (in->current - rate) > 0.5)
                {
                    in->current = rate;   // the interface is re-clocked
                    ++rig.reclocks;
                }
                if (auto* out = rig.output (outputName)) out->current = rate;
                activeIns.clear();
                activeOuts.clear();
                for (int i = 0; i < numIns; ++i)  if (ins[i])  activeIns.setBit (i);
                for (int i = 0; i < numOuts; ++i) if (outs[i]) activeOuts.setBit (i);
                currentBuffer = buffer > 0 ? buffer : kBlock;
                opened = true;
                return {};
            }
            void close() override { stop(); opened = false; }
            bool isOpen() override { return opened; }
            void start (juce::AudioIODeviceCallback* cb) override
            {
                callback = cb;
                if (callback != nullptr) callback->audioDeviceAboutToStart (this);
            }
            void stop() override
            {
                if (auto* cb = std::exchange (callback, nullptr)) cb->audioDeviceStopped();
            }
            bool isPlaying() override { return callback != nullptr; }
            juce::String getLastError() override { return {}; }
            int getCurrentBufferSizeSamples() override { return currentBuffer; }
            // What the interface runs at now: the combiner reads its input's.
            double getCurrentSampleRate() override
            {
                if (auto* in = rig.input (inputName))   return in->current;
                if (auto* out = rig.output (outputName)) return out->current;
                return 0.0;
            }
            int getCurrentBitDepth() override { return 24; }
            int getOutputLatencyInSamples() override { return 0; }
            int getInputLatencyInSamples() override { return 0; }
            juce::BigInteger getActiveOutputChannels() const override { return activeOuts; }
            juce::BigInteger getActiveInputChannels() const override  { return activeIns; }

            const juce::String inputName, outputName;

        private:
            static juce::StringArray names (int count)
            {
                juce::StringArray result;
                for (int i = 0; i < count; ++i) result.add (juce::String (i + 1));
                return result;
            }

            SplitRig& rig;
            int numIns { 0 }, numOuts { 0 };
            juce::BigInteger activeIns, activeOuts;
            int currentBuffer { kBlock };
            bool opened { false };
            juce::AudioIODeviceCallback* callback { nullptr };
        };

        class SplitType final : public juce::AudioIODeviceType
        {
        public:
            explicit SplitType (SplitRig& rigIn) : juce::AudioIODeviceType ("Split"), rig (rigIn) {}

            void scanForDevices() override {}
            juce::StringArray getDeviceNames (bool wantInputs) const override
            { return SplitRig::namesOf (wantInputs ? rig.inputs : rig.outputs); }
            int getDefaultDeviceIndex (bool forInput) const override
            { return juce::jmax (0, getDeviceNames (forInput).indexOf (forInput ? rig.defaultInput : rig.defaultOutput)); }
            int getIndexOfDevice (juce::AudioIODevice* device, bool asInput) const override
            {
                auto* split = dynamic_cast<SplitDevice*> (device);
                return split == nullptr ? -1 : getDeviceNames (asInput).indexOf (asInput ? split->inputName : split->outputName);
            }
            bool hasSeparateInputsAndOutputs() const override { return true; }
            juce::AudioIODevice* createDevice (const juce::String& output, const juce::String& input) override
            {
                if (output.isEmpty() && input.isEmpty()) return nullptr;
                return new SplitDevice (output, input, rig);
            }
            void listChanged() { callDeviceChangeListeners(); }

        private:
            SplitRig& rig;
        };

        void forgetChosenDevice (AudioEngine& engine)
        {
            updateSettings (engine.getAppProps(), [] (juce::PropertiesFile& props)
            {
                for (const auto* key : { "chosenInputDevice", "chosenOutputDevice", "chosenInputUid",
                                         "chosenOutputUid", "chosenInputCount", "chosenBufferSize" })
                    props.removeValue (key);
            });
        }

        // An engine launched on the rig with this choice saved, the way its
        // constructor opens the device outside a test.
        struct OnSplitRig
        {
            AudioEngine& engine;
            SplitType* type { nullptr };

            OnSplitRig (AudioEngine& engineIn, SplitRig& rig, const juce::String& input, const juce::String& output)
                : engine (engineIn)
            {
                auto owned = std::make_unique<SplitType> (rig);
                type = owned.get();
                manager().addAudioDeviceType (std::move (owned));
                manager().setCurrentAudioDeviceType ("Split", true);
                manager().closeAudioDevice();
                rig.reclocks = 0;
                devicechoice::Chosen chosen;
                chosen.saved = true;
                chosen.input = input;
                chosen.output = output;
                engine.setChosenDeviceForTests (chosen);
                engine.openChosenDevice();
                manager().addAudioCallback (&engine);
            }
            ~OnSplitRig()
            {
                manager().removeAudioCallback (&engine);
                manager().closeAudioDevice();
                forgetChosenDevice (engine);
            }
            juce::AudioDeviceManager& manager() { return engine.getDeviceManager(); }
            juce::AudioDeviceManager::AudioDeviceSetup setup() { return manager().getAudioDeviceSetup(); }
        };

        // Feeds the callback as the device would, one block of `value` on every input.
        struct Feeder
        {
            AudioEngine& engine;
            int inputs;
            juce::AudioBuffer<float> in { 8, kBlock }, out { 2, kBlock };

            void blocks (int count, float value, int outputs = 2)
            {
                for (int c = 0; c < inputs; ++c)
                    juce::FloatVectorOperations::fill (in.getWritePointer (c), value, kBlock);
                for (int b = 0; b < count; ++b)
                {
                    out.clear();
                    engine.audioDeviceIOCallbackWithContext (in.getArrayOfReadPointers(), inputs,
                                                             outputs > 0 ? out.getArrayOfWritePointers() : nullptr,
                                                             outputs, kBlock, {});
                }
            }
        };

        // Two armed strips on inputs 1 and 2, no pre-roll, ready to record.
        void readyTwoStrips (AudioEngine& engine)
        {
            engine.clearAllStripOverrides();
            engine.setStripCount (2);
            auto& recorder = engine.getRecorder();
            recorder.setPreRollSeconds (0);
            for (int i = 0; i < 2; ++i)
            {
                engine.setTrackInputRouting (i, i);
                recorder.getTrack (i).armed.store (true);
            }
            recorder.setCaptureFormat (CaptureFormat::Wav24);
        }

        juce::TextButton* findButton (juce::Component& root, const juce::String& text)
        {
            for (auto* child : root.getChildren())
            {
                if (auto* button = dynamic_cast<juce::TextButton*> (child))
                    if (button->getButtonText() == text) return button;
                if (auto* found = findButton (*child, text)) return found;
            }
            return nullptr;
        }

        juce::Label* findLabelContaining (juce::Component& root, const juce::String& text)
        {
            for (auto* child : root.getChildren())
            {
                if (auto* label = dynamic_cast<juce::Label*> (child))
                    if (label->getText().containsIgnoreCase (text)) return label;
                if (auto* found = findLabelContaining (*child, text)) return found;
            }
            return nullptr;
        }

        // ── The capture helper's interface (HELP-01) ───────────────────────

        class HelperRigType;

        // An input-only interface the helper opens. It can be restarted in
        // place the way CoreAudio does it: stopped on CoreAudio's own thread,
        // then started again on the same callback a moment later.
        class HelperRigDevice final : public juce::AudioIODevice
        {
        public:
            explicit HelperRigDevice (HelperRigType& owner) : juce::AudioIODevice ("Interface", "HelperRig"), type (owner) {}
            ~HelperRigDevice() override { close(); }

            juce::StringArray getOutputChannelNames() override { return {}; }
            juce::StringArray getInputChannelNames() override  { return { "1", "2" }; }
            juce::Array<double> getAvailableSampleRates() override { return { kRate, kHighRate }; }
            juce::Array<int> getAvailableBufferSizes() override    { return { kBlock }; }
            int getDefaultBufferSize() override                    { return kBlock; }
            juce::String open (const juce::BigInteger& ins, const juce::BigInteger&, double sampleRate, int) override
            {
                activeInputs = ins;
                if (sampleRate > 0.0) rate = sampleRate;
                opened = true;
                return {};
            }
            void close() override;
            bool isOpen() override { return opened; }
            void start (juce::AudioIODeviceCallback*) override;
            void stop() override;
            bool isPlaying() override { return callback != nullptr; }
            juce::String getLastError() override { return {}; }
            int getCurrentBufferSizeSamples() override { return kBlock; }
            double getCurrentSampleRate() override { return rate; }
            int getCurrentBitDepth() override { return 24; }
            int getOutputLatencyInSamples() override { return 0; }
            int getInputLatencyInSamples() override { return 0; }
            juce::BigInteger getActiveOutputChannels() const override { return {}; }
            juce::BigInteger getActiveInputChannels() const override  { return activeInputs; }

            // A restart CoreAudio asked for (a driver reconfigured, a clock
            // re-lock): the stop comes on CoreAudio's thread, not this one.
            juce::AudioIODeviceCallback* stopForRestart()
            {
                auto* cb = callback;
                std::thread coreAudio ([this] { stop(); });
                coreAudio.join();
                return cb;
            }
            // JUCE's restart, 100 ms later, at whatever rate the device runs.
            void startAgain (juce::AudioIODeviceCallback* cb, double newRate)
            {
                rate = newRate;
                start (cb);
            }

            HelperRigType& type;
            double rate { kRate };
            bool opened { false };
            juce::BigInteger activeInputs;
            juce::AudioIODeviceCallback* callback { nullptr };
        };

        class HelperRigType final : public juce::AudioIODeviceType
        {
        public:
            HelperRigType() : juce::AudioIODeviceType ("HelperRig") {}

            void scanForDevices() override {}
            juce::StringArray getDeviceNames (bool wantInputs) const override
            { return wantInputs && listed.load() ? juce::StringArray { "Interface" } : juce::StringArray(); }
            int getDefaultDeviceIndex (bool) const override { return 0; }
            int getIndexOfDevice (juce::AudioIODevice* device, bool asInput) const override
            { return device == nullptr ? -1 : getDeviceNames (asInput).indexOf (device->getName()); }
            bool hasSeparateInputsAndOutputs() const override { return true; }
            juce::AudioIODevice* createDevice (const juce::String& output, const juce::String& input) override
            {
                if (output.isEmpty() && input.isEmpty()) return nullptr;
                return new HelperRigDevice (*this);
            }

            // Blocks from the running device, as its own thread would deliver them.
            void feed (int blocks, float value)
            {
                std::vector<float> samples ((size_t) kBlock, value);
                const float* inputs[] { samples.data(), samples.data() };
                for (int i = 0; i < blocks && live != nullptr && live->callback != nullptr; ++i)
                {
                    lastBlockTicks = juce::Time::getHighResolutionTicks();
                    live->callback->audioDeviceIOCallbackWithContext (inputs, 2, nullptr, 0, kBlock, {});
                }
            }

            HelperRigDevice* live { nullptr };
            std::atomic<bool> listed { true };
            juce::int64 lastBlockTicks { 0 };
        };

        void HelperRigDevice::close()
        {
            stop();
            opened = false;
            if (type.live == this) type.live = nullptr;
        }

        void HelperRigDevice::start (juce::AudioIODeviceCallback* cb)
        {
            if (cb == nullptr || callback != nullptr) return;
            type.live = this;
            cb->audioDeviceAboutToStart (this);
            callback = cb;
        }

        void HelperRigDevice::stop()
        {
            if (auto* cb = std::exchange (callback, nullptr))
                cb->audioDeviceStopped();
        }

        bool startOnSomePort (capture::CaptureDaemon& daemon, int inputs = 1)
        {
            juce::Random random;
            for (int attempt = 0; attempt < 20; ++attempt)
                if (daemon.start (50000 + random.nextInt (9000), inputs)) return true;
            return false;
        }

        capture::Command rigConfigure()
        {
            juce::XmlElement state ("DEVICESETUP");
            state.setAttribute ("deviceType", "HelperRig");
            state.setAttribute ("audioInputDeviceName", "Interface");
            state.setAttribute ("audioDeviceRate", kRate);
            state.setAttribute ("audioDeviceBufferSize", kBlock);

            auto* track = new juce::DynamicObject();
            track->setProperty ("name", "Vox");
            track->setProperty ("uid", "strip-1");
            track->setProperty ("input", 0);
            track->setProperty ("armed", true);
            track->setProperty ("stereo", false);
            juce::Array<juce::var> tracks;
            tracks.add (juce::var (track));

            auto* config = new juce::DynamicObject();
            config->setProperty ("deviceState", state.toString());
            config->setProperty ("sampleRate", kRate);
            config->setProperty ("captureDevice", "Interface");
            config->setProperty ("preRoll", 0);
            config->setProperty ("backup", "");
            config->setProperty ("backupFormat", 1);
            config->setProperty ("tracks", tracks);
            config->setProperty ("mirrors", juce::Array<juce::var>());

            capture::Command c;
            c.action = capture::Action::ConfigureCapture;
            c.configuration = juce::var (config);
            return c;
        }

        double takeRate (const juce::File& session)
        {
            auto reader = firstTrack (session);
            return reader != nullptr ? reader->sampleRate : 0.0;
        }

        // ── Two twin links over a cable that can be pulled (HELP-03) ───────

        using namespace twin;

        const juce::String kCode = "7K3M-Q2XD-9HVB-T4WN";

        class FakeTwinHost final : public TwinHost
        {
        public:
            MacStatus status;
            int startCalls { 0 }, stopCalls { 0 };
            juce::StringArray notices;
            juce::String linkedTake;
            juce::File linkedDir;

            MacStatus twinStatus() override { return status; }
            void twinRememberLinkedTake (const juce::String& takeId, const juce::File& dir) override
            {
                linkedTake = takeId;
                linkedDir = takeId.isEmpty() ? juce::File() : dir;
            }
            juce::String twinLinkedTakeIn (const juce::File& dir) override
            {
                return dir != juce::File() && dir == linkedDir ? linkedTake : juce::String();
            }
            bool twinStartRecord (juce::String&) override
            {
                ++startCalls;
                status.recording = true;
                return true;
            }
            void twinStopRecord (std::function<void (bool, juce::String)> done) override
            {
                ++stopCalls;
                status.recording = false;
                done (true, {});
            }
            void twinDropMarker (const juce::String&) override {}
            void twinNotify (const juce::String& text) override { notices.add (text); }
            bool noticed (const juce::String& text) const
            {
                for (const auto& notice : notices)
                    if (notice.containsIgnoreCase (text)) return true;
                return false;
            }
        };

        Config fastConfig (Role role, int port)
        {
            Config c;
            c.role = role;
            c.port = port;
            c.pairingCode = kCode;
            c.linkTimeoutMs = 1200;
            c.handshakeTimeoutMs = 600;
            c.reconnectMs = 50;
            c.statusPeriodMs = 40;
            if (role == Role::Follower) { c.bindAddress = "127.0.0.1"; c.localName = "mini"; }
            else                        { c.peerAddress = "127.0.0.1"; c.localName = "macbook"; }
            return c;
        }

        bool settle (const std::vector<TwinLink*>& links, const std::function<bool()>& done, int timeoutMs = 8000)
        {
            const auto end = juce::Time::getMillisecondCounterHiRes() + timeoutMs;
            for (;;)
            {
                for (auto* link : links) link->tick();
                if (done()) return true;
                if (juce::Time::getMillisecondCounterHiRes() > end) return false;
                juce::Thread::sleep (4);
            }
        }

        void run (const std::vector<TwinLink*>& links, int ms)
        {
            settle (links, [] { return false; }, ms);
        }

        // Sits between the endpoints. Stopping the forwarding is what a pulled
        // cable looks like: no FIN, no error, just silence on both sides.
        class Relay
        {
        public:
            int start (int targetPort)
            {
                target = targetPort;
                if (! listener.createListener (0, "127.0.0.1")) return -1;
                thread = std::thread ([this] { run(); });
                return listener.getBoundPort();
            }

            void pullCable() { pulled.store (true); }
            void plugIn()    { dropPair.store (true); pulled.store (false); }

            ~Relay()
            {
                quit.store (true);
                listener.close();
                if (thread.joinable()) thread.join();
            }

        private:
            static bool forward (juce::StreamingSocket& from, juce::StreamingSocket& to)
            {
                const int ready = from.waitUntilReady (true, 2);
                if (ready < 0) return false;
                if (ready == 0) return true;
                char bytes[4096];
                const int count = from.read (bytes, sizeof (bytes), false);
                return count > 0 && to.write (bytes, count) == count;
            }

            void run()
            {
                std::unique_ptr<juce::StreamingSocket> near, far;
                while (! quit.load())
                {
                    if (near == nullptr)
                    {
                        if (pulled.load()) { juce::Thread::sleep (5); continue; }
                        if (listener.waitUntilReady (true, 5) <= 0) continue;
                        near.reset (listener.waitForNextConnection());
                        far = std::make_unique<juce::StreamingSocket>();
                        if (near == nullptr || ! far->connect ("127.0.0.1", target, 500))
                        { near.reset(); far.reset(); }
                        continue;
                    }
                    if (dropPair.exchange (false)) { near.reset(); far.reset(); continue; }
                    if (pulled.load()) { juce::Thread::sleep (5); continue; }
                    if (! forward (*near, *far) || ! forward (*far, *near))
                    { near.reset(); far.reset(); }
                }
            }

            juce::StreamingSocket listener;
            std::thread thread;
            int target { 0 };
            std::atomic<bool> quit { false }, pulled { false }, dropPair { false };
        };

        struct TwinPair
        {
            FakeTwinHost leaderHost, followerHost;
            std::unique_ptr<TwinLink> leader { std::make_unique<TwinLink> (leaderHost) };
            std::unique_ptr<TwinLink> follower { std::make_unique<TwinLink> (followerHost) };
            std::vector<TwinLink*> both { leader.get(), follower.get() };

            TwinPair()
            {
                leaderHost.status.sessionName = followerHost.status.sessionName = "Show";
                leaderHost.status.sampleRate = followerHost.status.sampleRate = kRate;
                leaderHost.status.armedTracks = followerHost.status.armedTracks = 2;
            }

            bool linked() const
            {
                return leader->snapshot().state == LinkState::Linked
                    && follower->snapshot().state == LinkState::Linked
                    && leader->snapshot().peer.has_value()
                    && follower->snapshot().peer.has_value();
            }
        };
    }

    class Fix20261205EngineTests final : public juce::UnitTest
    {
    public:
        Fix20261205EngineTests() : juce::UnitTest ("Fixes 2026-12-05 engine", "zynforge") {}

        void runTest() override
        {
            AudioEngine::setTestModeSkipAudioInit (true);
            eng01LaunchNeverReclocks();                // ENG-01
            eng01ReopenNeverReclocks();                // ENG-01
            eng02MonitorBackAfterALoss();              // ENG-02
            dlg03ApplyDuringATake();                   // DLG-03
            help01RestartInPlaceRidesThrough();        // HELP-01
            help01NoReturnEndsTheTake();               // HELP-01
            help01AnotherRateIsNotTakenBack();         // HELP-01
            help01StopDuringTheWait();                 // HELP-01
            help01InputGoneEndsAtOnce();               // HELP-01 (guard)
            help02DroppedLinkWakesTheWaiter();         // HELP-02
            help03LeaderTakeStartedUnlinked();         // HELP-03
            help04LockedHelperFollower();              // HELP-04
        }

    private:
        // ── ENG-01 ─────────────────────────────────────────────────────────
        void eng01LaunchNeverReclocks()
        {
            beginTest ("ENG-01: launch never re-clocks the interface for a monitor output that can't run at its rate");
            AudioEngine engine;
            SplitRig rig;   // the interface runs at 96 kHz; the display's HDMI output has 48 kHz only
            OnSplitRig on (engine, rig, "Interface", "HDMI");
            expectEquals (rig.inputs["Interface"].current, kHighRate, "launch moved the interface to another rate");
            expectEquals (rig.reclocks, 0, "launch re-clocked the interface");
            const auto setup = on.setup();
            expectEquals (setup.inputDeviceName, juce::String ("Interface"));
            expect (setup.outputDeviceName.isEmpty(), "the interface was opened with " + setup.outputDeviceName);
            auto* device = on.manager().getCurrentAudioDevice();
            expect (device != nullptr && std::abs (device->getCurrentSampleRate() - kHighRate) < 1.0,
                    "the interface does not run at its own rate");
            const auto why = engine.takeMonitorOutputNotice();
            expect (why.contains ("HDMI") && why.contains ("96"), "nothing says why there is no monitor output: " + why);
            expectEquals (engine.getChosenDevice().output, juce::String ("HDMI"), "the choice of monitor output was lost");
            expect (! devicechoice::shouldReopen (engine.getDeviceState(), true),
                    "the watch would try the pair, and re-clock the rig, every second");

            beginTest ("ENG-01: once the interface runs at a rate the output has, the watch puts the monitor output back");
            rig.inputs["Interface"].current = kRate;   // the engineer set the rig to 48 kHz
            const auto state = engine.getDeviceState();
            expect (devicechoice::shouldReopen (state, true), "nothing will put the monitor output back");
            juce::String error;
            expect (engine.reopenChosenDevice (error), error);
            expectEquals (on.setup().outputDeviceName, juce::String ("HDMI"));
            expectEquals (rig.reclocks, 0, "putting the output back re-clocked the interface");
            expect (! devicechoice::shouldReopen (engine.getDeviceState(), true));
        }

        void eng01ReopenNeverReclocks()
        {
            beginTest ("ENG-01: the Mac's own output standing in at launch, and the 1 Hz reopen, never re-clock the interface");
            AudioEngine engine;
            SplitRig rig;
            rig.outputs.erase ("HDMI");   // the display is asleep at launch: the Mac Speakers stand in, 48 kHz at most
            OnSplitRig on (engine, rig, "Interface", "HDMI");
            expectEquals (rig.reclocks, 0, "the stand-in output re-clocked the interface");
            expectEquals (rig.inputs["Interface"].current, kHighRate);
            expectEquals (on.setup().inputDeviceName, juce::String ("Interface"));
            expect (on.setup().outputDeviceName.isEmpty(), "opened with " + on.setup().outputDeviceName);
            expect (engine.takeMonitorOutputNotice().contains ("Mac Speakers"), "nothing says why the stand-in was left off");

            // The display wakes; the 1 Hz watch tries the pair.
            rig.outputs["HDMI"] = SplitRig::hdmi();
            on.type->listChanged();
            const auto state = engine.getDeviceState();
            juce::String error;
            if (devicechoice::shouldReopen (state, true)) engine.reopenChosenDevice (error);
            expectEquals (rig.reclocks, 0, "the 1 Hz reopen re-clocked the interface");
            expectEquals (rig.inputs["Interface"].current, kHighRate);
            expectEquals (on.setup().inputDeviceName, juce::String ("Interface"));
            expect (on.setup().outputDeviceName.isEmpty(), "reopened with " + on.setup().outputDeviceName);
            expect (engine.takeMonitorOutputNotice().contains ("HDMI"), "nothing says why HDMI stays off");
            expect (! devicechoice::shouldReopen (engine.getDeviceState(), true),
                    "the watch would try the pair again every second");

            beginTest ("ENG-01: an output unplugged and plugged back is tried again");
            rig.outputs.erase ("HDMI");
            on.type->listChanged();
            engine.getDeviceState();   // the 1 Hz watch sees it gone
            rig.outputs["HDMI"] = SplitRig::hdmi();
            rig.outputs["HDMI"].rates.add (kHighRate);   // another display, one that has 96 kHz
            on.type->listChanged();
            expect (devicechoice::shouldReopen (engine.getDeviceState(), true), "a replugged output is never tried");
            expect (engine.reopenChosenDevice (error), error);
            expectEquals (on.setup().outputDeviceName, juce::String ("HDMI"));
            expectEquals (rig.reclocks, 0);
        }

        // ── ENG-02 ─────────────────────────────────────────────────────────
        void eng02MonitorBackAfterALoss()
        {
            beginTest ("ENG-02: a take that rode through and ended as a device loss gets its monitor output back");
            const auto session = scratchDir ("eng02");
            const juce::ScopeGuard removeSession { [&] { MultitrackRecorder::deleteSessionAfterCancellingReports (session); } };
            AudioEngine engine;
            SplitRig rig;
            rig.inputs["Interface"].current = kRate;
            OnSplitRig on (engine, rig, "Interface", "Headphones");
            expectEquals (on.setup().outputDeviceName, juce::String ("Headphones"), "fixture: the pair did not open");
            readyTwoStrips (engine);
            bool interrupted = false;
            engine.onTakeInterrupted = [&interrupted] (bool) { interrupted = true; };
            expect (engine.startRecording (session), engine.getRecorder().getStartError());
            Feeder feed { engine, 8 };
            feed.blocks (20, 0.25f);

            // The headphones go, and the interface comes back with fewer inputs
            // (DVS restarted with another channel count): every input-only
            // reopen is refused, and the grace ends the take as a device loss.
            rig.inputs["Interface"].channels = 6;
            rig.outputs.erase ("Headphones");
            on.type->listChanged();
            expect (engine.isRidingThroughDeviceStop(), "fixture: the take is not held open");
            const auto start = juce::Time::getMillisecondCounter();
            engine.serviceDeviceWatch (start);
            engine.serviceDeviceWatch (start + 600);
            expect (engine.isRecording() && engine.isRidingThroughDeviceStop(), "fixture: a device with other inputs was taken back");
            engine.serviceDeviceWatch (start + AudioEngine::kRideThroughGraceMs + 100);
            expect (pumpUntil ([&] { return interrupted && ! engine.isCaptureFinalizing(); }), "the take never finished closing");
            expectEquals (on.setup().inputDeviceName, juce::String ("Interface"), "fixture: the stand-in is not the interface");
            expect (on.setup().outputDeviceName.isEmpty(), "fixture: the stand-in has an output: " + on.setup().outputDeviceName);

            rig.outputs["Headphones"] = SplitRig::headphones();
            on.type->listChanged();
            expect (devicechoice::shouldReopen (engine.getDeviceState(), true),
                    "the headphones are back and nothing will put the monitor output back");
            juce::String error;
            expect (engine.reopenChosenDevice (error), error);
            expectEquals (on.setup().outputDeviceName, juce::String ("Headphones"));
        }

        // ── DLG-03 ─────────────────────────────────────────────────────────
        void dlg03ApplyDuringATake()
        {
            beginTest ("DLG-03: DEVICE Apply is disabled during a take, and a press that gets through is refused, visibly");
            const auto session = scratchDir ("dlg03");
            const juce::ScopeGuard removeSession { [&] { MultitrackRecorder::deleteSessionAfterCancellingReports (session); } };
            AudioEngine engine;
            SplitRig rig;
            rig.inputs["Interface"].current = kRate;
            OnSplitRig on (engine, rig, "Interface", "Headphones");
            readyTwoStrips (engine);
            expect (engine.startRecording (session), engine.getRecorder().getStartError());
            Feeder feed { engine, 8 };
            feed.blocks (20, 0.25f);

            // The headphones go; the take rides through on the interface alone.
            rig.outputs.erase ("Headphones");
            on.type->listChanged();
            engine.serviceDeviceWatch (juce::Time::getMillisecondCounter());
            expect (! engine.isRidingThroughDeviceStop(), "fixture: the take did not come back on its input");
            expect (on.setup().outputDeviceName.isEmpty(), "fixture: the take came back on " + on.setup().outputDeviceName);
            feed.blocks (20, 0.5f, 0);
            {
                std::unique_ptr<juce::DialogWindow> window (AudioDeviceDialog::launch (engine));
                expect (window != nullptr, "fixture: DEVICE did not open");
                if (window != nullptr)
                {
                    auto* apply = findButton (*window, "Apply");
                    expect (apply != nullptr, "fixture: no Apply button");
                    if (apply != nullptr)
                    {
                        expect (! apply->isEnabled(), "Apply is live during a take");
                        if (apply->onClick) apply->onClick();   // a press that gets through anyway
                    }
                    expect (findLabelContaining (*window, "stop the take") != nullptr, "the refusal is not shown");
                }
            }
            expectEquals (engine.getChosenDevice().output, juce::String ("Headphones"),
                          "Apply during a take saved the monitor output as none");

            beginTest ("DLG-03: Apply never saves an empty monitor output, or cancels its restore");
            expect (! engine.noteChosenDevice(), "a device choice was taken during a take");
            expectEquals (engine.getChosenDevice().output, juce::String ("Headphones"));
            engine.stopRecording();
            // Apply after STOP with the panel untouched: the interface is open alone.
            expect (on.setup().outputDeviceName.isEmpty(), "fixture: the output is back already");
            engine.noteChosenDevice();
            expectEquals (engine.getChosenDevice().output, juce::String ("Headphones"), "Apply saved the monitor output as none");
            expectEquals (engine.getAppProps()->getValue ("chosenOutputDevice"), juce::String ("Headphones"),
                          "the settings say the monitor output is none");
            rig.outputs["Headphones"] = SplitRig::headphones();
            on.type->listChanged();
            expect (devicechoice::shouldReopen (engine.getDeviceState(), true), "Apply cancelled the monitor output's restore");
            juce::String error;
            expect (engine.reopenChosenDevice (error), error);
            expectEquals (on.setup().outputDeviceName, juce::String ("Headphones"));
        }

        // ── HELP-01 ────────────────────────────────────────────────────────
        // The helper on the rig, configured, with a take rolling into `session`.
        struct HelperOnRig
        {
            capture::CaptureDaemon daemon;
            HelperRigType* type { nullptr };
            HelperRigDevice* device { nullptr };

            bool bringUp (juce::UnitTest& test)
            {
                auto owned = std::make_unique<HelperRigType>();
                type = owned.get();
                daemon.useDeviceTypeForTests (std::move (owned));
                test.expect (startOnSomePort (daemon), "fixture: the helper did not listen");
                daemon.handleCommand (rigConfigure());
                device = dynamic_cast<HelperRigDevice*> (daemon.deviceManager.getCurrentAudioDevice());
                test.expect (device != nullptr, "fixture: the configured device did not open");
                return device != nullptr;
            }

            bool startTake (juce::UnitTest& test, const juce::File& session)
            {
                capture::Command start;
                start.action = capture::Action::StartRecording;
                start.sessionDir = session.getFullPathName();
                daemon.handleCommand (start);
                test.expect (daemon.isRecording(), "fixture: the take did not roll");
                return daemon.isRecording();
            }

            void stopTake()
            {
                capture::Command stop;
                stop.action = capture::Action::StopRecording;
                daemon.handleCommand (stop);
            }

            EngineStatus status()
            {
                const std::lock_guard<std::mutex> g (daemon.commandLock);
                return daemon.buildStatus();
            }

            ~HelperOnRig() { daemon.stop(); }
        };

        void help01RestartInPlaceRidesThrough()
        {
            beginTest ("HELP-01: a restart in place of the helper's device keeps its take rolling, the gap written as silence");
            const auto session = scratchDir ("help01-restart");
            const juce::ScopeGuard removeSession { [&] { MultitrackRecorder::deleteSessionAfterCancellingReports (session); } };
            HelperOnRig rig;
            if (! rig.bringUp (*this) || ! rig.startTake (*this, session)) return;
            rig.type->feed (40, 0.25f);
            const auto lastBefore = rig.type->lastBlockTicks;

            auto* callback = rig.device->stopForRestart();
            expect (rig.daemon.isRecording(), "a device restart in place ended the helper's take");
            expect (! rig.daemon.captureDeviceLost.load(), "a restart in place was called a device loss");
            const auto waiting = rig.status();
            expect (waiting.deviceNotice.contains ("held open"), "nothing says the take is held open: " + waiting.deviceNotice);
            juce::Thread::sleep (150);   // JUCE starts the device again from a 100 ms timer
            rig.device->startAgain (callback, kRate);
            rig.type->feed (1, 0.5f);
            const auto gap = expectedGap (lastBefore, rig.type->lastBlockTicks);
            rig.type->feed (39, 0.5f);
            expect (rig.daemon.isRecording(), "the take did not carry on");

            const auto status = rig.status();
            expect (status.deviceNotice.contains ("continues"), "nothing says the take continued: " + status.deviceNotice);
            expect (! status.captureDeviceLost);
            expect (! status.deviceStalled, "the wait was reported as a stall");
            expect (status.missedSamples > 0, "the gap was not counted as missed");
            expectEquals (EngineStatus::fromJson (status.toJson()).deviceNotice, status.deviceNotice,
                          "the window never hears the helper's notice");

            rig.stopTake();
            expect (! rig.daemon.isRecording());
            expect (! rig.daemon.captureDeviceLost.load(), "the STOP after a ride-through was called a device loss");
            auto reader = firstTrack (session);
            expect (reader != nullptr, "no take file");
            if (reader != nullptr)
            {
                const auto measured = reader->lengthInSamples - 80 * kBlock;
                expectWithinAbsoluteError ((double) measured, (double) gap, 64.0,
                                           "the silence written is not the time the device was away");
                expectGapInTake (*this, *reader, 40 * kBlock, measured);
            }
        }

        void help01NoReturnEndsTheTake()
        {
            beginTest ("HELP-01: a device that is not back within the grace ends the take as a device loss");
            const auto session = scratchDir ("help01-grace");
            const auto next = scratchDir ("help01-grace-next");
            const juce::ScopeGuard removeSessions { [&] { MultitrackRecorder::deleteSessionAfterCancellingReports (session);
                                                          MultitrackRecorder::deleteSessionAfterCancellingReports (next); } };
            HelperOnRig rig;
            if (! rig.bringUp (*this) || ! rig.startTake (*this, session)) return;
            rig.type->feed (20, 0.25f);
            auto* callback = rig.device->stopForRestart();
            const auto now = juce::Time::getMillisecondCounter();
            rig.daemon.serviceRideThrough (now + 1000);
            expect (rig.daemon.isRecording(), "the take ended inside the grace");
            rig.daemon.serviceRideThrough (now + AudioEngine::kRideThroughGraceMs + 100);
            expect (! rig.daemon.isRecording(), "the take is still held open past the grace");
            expect (rig.daemon.captureDeviceLost.load(), "the device loss was not latched");
            const auto report = juce::JSON::parse (session.getChildFile ("session.report.json"));
            expect ((bool) report.getProperty ("captureDeviceLost", false), "the take's report does not say the device was lost");
            auto reader = firstTrack (session);
            expect (reader != nullptr && reader->lengthInSamples == 20 * kBlock, "the take's audio is not what it captured");

            // The device back later is prepared for, and the next take rolls.
            rig.device->startAgain (callback, kRate);
            if (! rig.startTake (*this, next)) return;
            rig.type->feed (10, 0.25f);
            rig.stopTake();
            expect (! rig.daemon.captureDeviceLost.load(), "the next take carried the last one's device loss");
        }

        void help01AnotherRateIsNotTakenBack()
        {
            beginTest ("HELP-01: a device back at another rate is not taken into the take; the next take runs at the new rate");
            const auto session = scratchDir ("help01-rate");
            const auto next = scratchDir ("help01-rate-next");
            const juce::ScopeGuard removeSessions { [&] { MultitrackRecorder::deleteSessionAfterCancellingReports (session);
                                                          MultitrackRecorder::deleteSessionAfterCancellingReports (next); } };
            HelperOnRig rig;
            if (! rig.bringUp (*this) || ! rig.startTake (*this, session)) return;
            rig.type->feed (20, 0.25f);
            const auto captured = rig.daemon.getRecorder().getSamplesSinceStart();
            auto* callback = rig.device->stopForRestart();
            rig.device->startAgain (callback, kHighRate);
            expect (rig.daemon.isRecording(), "the take ended before the grace was out");
            rig.type->feed (20, 0.5f);
            expectEquals (rig.daemon.getRecorder().getSamplesSinceStart(), captured,
                          "blocks at 96 kHz went into a 48 kHz take");
            rig.daemon.serviceRideThrough (juce::Time::getMillisecondCounter() + AudioEngine::kRideThroughGraceMs + 100);
            expect (! rig.daemon.isRecording(), "the take is still held open past the grace");
            expect (rig.daemon.captureDeviceLost.load());

            if (! rig.startTake (*this, next)) return;
            rig.type->feed (20, 0.25f);
            rig.stopTake();
            expectEquals (takeRate (next), kHighRate, "the next take was not prepared for the device as it runs now");
        }

        void help01StopDuringTheWait()
        {
            beginTest ("HELP-01: STOP while the take is held open closes it as a STOP, and the device back later is prepared for");
            const auto session = scratchDir ("help01-stop");
            const auto next = scratchDir ("help01-stop-next");
            const juce::ScopeGuard removeSessions { [&] { MultitrackRecorder::deleteSessionAfterCancellingReports (session);
                                                          MultitrackRecorder::deleteSessionAfterCancellingReports (next); } };
            HelperOnRig rig;
            if (! rig.bringUp (*this) || ! rig.startTake (*this, session)) return;
            rig.type->feed (20, 0.25f);
            auto* callback = rig.device->stopForRestart();
            expect (rig.daemon.isRecording(), "a device restart in place ended the helper's take");
            rig.stopTake();
            expect (! rig.daemon.isRecording());
            expect (! rig.daemon.captureDeviceLost.load(), "a STOP during the wait was called a device loss");
            rig.device->startAgain (callback, kRate);
            if (! rig.startTake (*this, next)) return;
            rig.type->feed (20, 0.25f);
            expect (rig.daemon.getRecorder().getSamplesSinceStart() == 20 * kBlock, "the next take captured nothing");
            rig.stopTake();
        }

        void help01InputGoneEndsAtOnce()
        {
            beginTest ("HELP-01: an input that has left the device list still ends the take at once");
            const auto session = scratchDir ("help01-gone");
            const juce::ScopeGuard removeSession { [&] { MultitrackRecorder::deleteSessionAfterCancellingReports (session); } };
            HelperOnRig rig;
            if (! rig.bringUp (*this) || ! rig.startTake (*this, session)) return;
            rig.type->feed (20, 0.25f);
            rig.type->listed = false;
            rig.daemon.deviceManager.closeAudioDevice();   // JUCE closes a device that left the list, on this thread
            expect (! rig.daemon.isRecording(), "a device that is gone held the take open");
            expect (rig.daemon.captureDeviceLost.load(), "the device loss was not latched");
        }

        // ── HELP-02 ────────────────────────────────────────────────────────
        void help02DroppedLinkWakesTheWaiter()
        {
            beginTest ("HELP-02: a capture link that drops wakes a request waiting on it at once");
            juce::StreamingSocket listener;
            expect (listener.createListener (0, "127.0.0.1"), "fixture: no listener");
            std::unique_ptr<juce::StreamingSocket> helper;
            std::thread acceptor ([&] { helper.reset (listener.waitForNextConnection()); });
            capture::CaptureClient client;
            const bool connected = client.connect ("127.0.0.1", listener.getBoundPort());
            acceptor.join();
            expect (connected && helper != nullptr, "fixture: the link did not come up");
            if (! connected || helper == nullptr) return;

            // A request has looked at the link (up, no reply) and is about to
            // sleep on it. That look and the sleep are one step under the
            // reply lock; the helper dies in between.
            std::unique_lock<std::mutex> lock (client.replyLock);
            bool looked = false;
            const auto started = juce::Time::getMillisecondCounterHiRes();
            client.replyCv.wait_for (lock, std::chrono::seconds (4), [&]
            {
                const bool answer = client.replyGot || ! client.connected.load();
                if (! std::exchange (looked, true))
                {
                    helper->close();
                    juce::Thread::sleep (400);   // the link's reader sees it go meanwhile
                }
                return answer;
            });
            const auto waited = juce::Time::getMillisecondCounterHiRes() - started;
            expect (! client.connected.load(), "fixture: the link never dropped");
            expectLessThan (waited, 2000.0, "a dropped link was missed by the waiting request: it slept to its deadline");
            lock.unlock();
            client.disconnect();
        }

        // ── HELP-03 ────────────────────────────────────────────────────────
        void help03LeaderTakeStartedUnlinked()
        {
            beginTest ("HELP-03: a leader take started while the link was down is re-linked, and its STOP reaches the follower");
            TwinPair pair;
            Relay relay;
            juce::String error;
            expect (pair.follower->start (fastConfig (Role::Follower, 0), error), error);
            expect (settle (pair.both, [&] { return pair.follower->getBoundPort() > 0; }), "fixture: the follower never bound");
            const int port = relay.start (pair.follower->getBoundPort());
            expect (port > 0);
            expect (pair.leader->start (fastConfig (Role::Leader, port), error), error);
            expect (settle (pair.both, [&] { return pair.linked(); }), "fixture: the pair never linked");

            // Take A, linked.
            pair.leaderHost.status.recording = true;
            pair.leader->noteLocalTakeStarted();
            expect (settle (pair.both, [&] { return pair.followerHost.status.recording; }), "fixture: the follower never rolled");

            // The switch reboots between songs: A stops and B starts on the leader alone.
            relay.pullCable();
            expect (settle (pair.both, [&] { return pair.leader->snapshot().state == LinkState::Lost
                                                 && pair.follower->snapshot().state == LinkState::Lost; }),
                    "fixture: the pulled cable was never noticed");
            pair.leaderHost.status.recording = false;
            pair.leader->noteLocalStopAccepted();
            run (pair.both, 100);
            pair.leaderHost.status.recording = true;
            pair.leader->noteLocalTakeStarted();
            expect (pair.leaderHost.noticed ("FOLLOWER NOT STARTED"), "fixture: the leader was not told");
            run (pair.both, 100);

            relay.plugIn();
            expect (settle (pair.both, [&] { return pair.linked(); }), "fixture: the link did not come back");
            expect (settle (pair.both, [&] { return pair.leaderHost.noticed ("now linked"); }, 3000),
                    "the leader's take was never re-linked to the follower's");
            expectEquals (pair.followerHost.startCalls, 1, "the link coming back started a take");

            pair.leaderHost.status.recording = false;
            pair.leader->noteLocalStopAccepted();
            expect (settle (pair.both, [&] { return pair.followerHost.stopCalls == 1; }, 3000),
                    "the leader's STOP did not reach the follower");
            run (pair.both, 200);
            expect (! pair.leader->snapshot().lastEvent.containsIgnoreCase ("started on the follower"),
                    "the follower gave a false reason: " + pair.leader->snapshot().lastEvent);
            expect (! pair.followerHost.status.recording, "the follower is still recording");
        }

        // ── HELP-04 ────────────────────────────────────────────────────────
        void help04LockedHelperFollower()
        {
            beginTest ("HELP-04: a helper-mode follower with LOCK answers the leader's STOP with how its own STOP ends");
            MainComponent::s_testConstruct = true;
            const juce::ScopeGuard restoreTestMode { [] { MainComponent::s_testConstruct = false; } };
            MainComponent main;
            // STOP pressed on this Mac: the helper is closing its files, and the
            // take reads as recording until its reply has been handled.
            main.engine.setExternalRecording (true);
            main.captureMetadataPending = true;
            main.sessionLocked.store (true);
            bool finished = false, clean = true;
            juce::String why;
            main.twinStopRecord ([&] (bool ok, juce::String text) { finished = true; clean = ok; why = text; });
            expect (! finished, "LOCK answered for a take already stopping: " + why);

            // The helper's reply: the take stopped, its backup copy failed.
            main.lastCaptureFinalizationError = "Recording stopped, but finalisation failed: backup audio write failed";
            main.engine.setExternalRecording (false);
            main.captureMetadataPending = false;
            expect (pumpUntil ([&] { return finished; }, 3000), "the leader never heard how the STOP went");
            expect (! clean, "a failed save reached the leader as a clean stop");
            expect (why.contains ("backup"), "the leader was not told the real outcome: " + why);
            main.sessionLocked.store (false);
        }
    };

    static Fix20261205EngineTests fix20261205EngineTests;
}
