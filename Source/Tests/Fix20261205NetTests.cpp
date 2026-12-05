// Console links, OSC, desk macros, MIDI surfaces and remote RECORD: the fixes
// from the 2026-12-05 round of the 2026-12-04 audit (team net). Each test names
// the finding it guards and fails on the code from before the fix.
//
//   NET-01  Console link deadlines, probes and the desk's answer age run on the
//           monotonic clock, so a step of the Mac's clock moves none of them.
//   NET-02  Desk names, Generic mute / arm / colour and trim-follow go to the
//           strip whose SAVED patch is that desk channel, not to every strip
//           that wraps onto it on a smaller device; desk channel 0 (-1) is no
//           strip's.
//   NET-03  Allen & Heath Bank Select is kept, so scene 129 and up are right.
//   NET-04  Generic RECORD / PLAY / SCENE sent with no value say so.
//   NET-05  A refused remote PLAY / RECORD / arm leaves a status or log line.
//   NET-06  A Mackie surface that comes back gets everything again.
//   NET-07  The Mackie time display shows the take clock during a take.
//   NET-08  The OSC panel shows the port the listener is on, and Apply moves it.
//   MAIN-01 In helper mode a remote RECORD while the last take is still
//           stopping is refused, never ACKed as started.

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_osc/juce_osc.h>

#include "../UI/ControlSurfacesDialog.h"
#include "../UI/MainComponent.h"
#include "../Audio/MidiControlSurface.h"
#include "../Audio/OscRemote.h"
#include "../Network/ConsoleDialect.h"
#include "../Network/ConsoleLink.h"
#include "../Network/ConsoleTransports.h"

#include <CoreFoundation/CoreFoundation.h>

#include <cmath>
#include <cstring>
#include <functional>
#include <optional>
#include <vector>

namespace zynforge
{
    namespace
    {
        bool pumpUntil (const std::function<bool()>& done, int timeoutMs = 4000)
        {
            const auto end = juce::Time::getMillisecondCounterHiRes() + timeoutMs;
            while (! done() && juce::Time::getMillisecondCounterHiRes() < end)
                CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.01, true);
            return done();
        }

        juce::int64 monotonicMs() { return (juce::int64) juce::Time::getMillisecondCounterHiRes(); }

        int countContaining (const juce::StringArray& lines, const juce::String& text)
        {
            int n = 0;
            for (const auto& line : lines) n += line.containsIgnoreCase (text) ? 1 : 0;
            return n;
        }

        int freeUdpPort (int from)
        {
            for (int p = from; p < from + 60; ++p)
            {
                juce::DatagramSocket probe (false);
                if (probe.bindToPort (p, "127.0.0.1")) return p;
            }
            return 0;
        }

        void walk (juce::Component& c, const std::function<void (juce::Component&)>& fn)
        {
            for (int i = 0; i < c.getNumChildComponents(); ++i)
            {
                auto* child = c.getChildComponent (i);
                fn (*child);
                walk (*child, fn);
            }
        }

        // What the OSC panel's Connection row says.
        juce::String connectionText (juce::Component& panel)
        {
            juce::String found;
            walk (panel, [&] (juce::Component& c)
            {
                if (auto* l = dynamic_cast<juce::Label*> (&c))
                    if (l->getText().startsWith ("osc.udp://") || l->getText().containsIgnoreCase ("not listening")
                        || l->getText().startsWith ("Could not listen"))
                        found = l->getText();
            });
            return found;
        }

        juce::Button* findButton (juce::Component& parent, const juce::String& text)
        {
            juce::Button* found = nullptr;
            walk (parent, [&] (juce::Component& c)
            {
                if (auto* b = dynamic_cast<juce::Button*> (&c); b != nullptr && b->getButtonText() == text)
                    found = b;
            });
            return found;
        }

        juce::TextEditor* firstEditor (juce::Component& parent)
        {
            juce::TextEditor* found = nullptr;
            walk (parent, [&] (juce::Component& c)
            {
                if (auto* e = dynamic_cast<juce::TextEditor*> (&c); e != nullptr && found == nullptr) found = e;
            });
            return found;
        }

        // Every remote transport a remote asks the host for, answered as told.
        struct TransportSpy
        {
            std::vector<AudioEngine::RemoteTransportAction> actions;
            bool answer { true };
            juce::String refusal;
            void attach (AudioEngine& engine)
            {
                engine.setRemoteTransportHandler ([this] (auto action, juce::String& error) -> std::optional<bool>
                {
                    actions.push_back (action);
                    if (! answer) error = refusal;
                    return answer;
                });
            }
            int count (AudioEngine::RemoteTransportAction which) const
            {
                int n = 0;
                for (auto a : actions) n += a == which ? 1 : 0;
                return n;
            }
        };

        struct SentMidi
        {
            std::vector<juce::MidiMessage> sent;
            bool has (const juce::MidiMessage& wanted) const
            {
                for (const auto& m : sent)
                    if (m.getRawDataSize() == wanted.getRawDataSize()
                        && std::memcmp (m.getRawData(), wanted.getRawData(), (size_t) m.getRawDataSize()) == 0)
                        return true;
                return false;
            }
        };

        // The Mackie "host connection query" a surface sends when it starts up.
        juce::MidiMessage surfaceStartedUp()
        {
            const juce::uint8 bytes[] { 0xF0, 0x00, 0x00, 0x66, 0x14, 0x01,
                                        0x58, 0x59, 0x5A, 0x31, 0x32, 0x33, 0x34,   // serial
                                        0x01, 0x02, 0x03, 0x04,                     // challenge
                                        0xF7 };
            return juce::MidiMessage (bytes, (int) sizeof (bytes));
        }
    }

    class Fix20261205NetTests final : public juce::UnitTest
    {
    public:
        Fix20261205NetTests() : juce::UnitTest ("Fixes 2026-12-05 net", "zynforge") {}

        void runTest() override
        {
            AudioEngine::setTestModeSkipAudioInit (true);
            MainComponent::s_testConstruct = true;
            const juce::ScopeGuard restoreTestMode { []
            {
                MainComponent::s_testConstruct = false;
                AudioEngine::setTestModeSkipAudioInit (false);
            } };

            consoleLinkTimesAreMonotonic();                 // NET-01
            deskChannelsGoByTheSavedPatch();                // NET-02
            allenHeathBankSelectIsKept();                   // NET-03
            valuelessGenericCommandsSaySo();                // NET-04
            refusedRemoteCommandsSaySo();                   // NET-05
            aSurfaceThatComesBackIsRefreshed();             // NET-06
            theSurfaceClockFollowsTheTake();                // NET-07
            theOscPanelShowsTheLivePort();                  // NET-08
            {
                MainComponent main;
                main.setSize (1320, 820);
                remoteRecordWhileTheHelperStops (main);     // MAIN-01
                remoteRecordDuringAPunchSaysSo (main);      // NET-05 (b)
            }
        }

        // ── NET-01 ─────────────────────────────────────────────────────────

        void consoleLinkTimesAreMonotonic()
        {
            beginTest ("NET-01: console link deadlines, probes and the desk's answer age use the monotonic clock");

            // Within two seconds of the monotonic clock plus the step given.
            const auto onMonotonicClock = [] (juce::int64 stamp, juce::int64 ahead)
            { return std::abs (stamp - (monotonicMs() + ahead)) < 2000; };

            juce::DatagramSocket desk (false);
            expect (desk.bindToPort (0, "127.0.0.1"), "fixture: no UDP port for the desk");
            ConsoleLink link;
            expect (link.connect ("127.0.0.1", desk.getBoundPort()), "fixture: the X32 link did not open");
            expect (onMonotonicClock (link.connectedAtMs, 0),
                    "the link was stamped on the wall clock: " + juce::String (link.connectedAtMs));
            expect (onMonotonicClock (link.nextProbeMs, ConsoleLink::kProbeMs),
                    "the next probe was scheduled on the wall clock: " + juce::String (link.nextProbeMs));
            expect (onMonotonicClock (link.nextSubscribeMs, ConsoleLink::kResubscribeMs),
                    "the /xremote renewal was scheduled on the wall clock: " + juce::String (link.nextSubscribeMs));

            std::vector<ConsoleMessage> wire;
            link.setMessageHook ([&] (const ConsoleMessage& m) { wire.push_back (m); });
            const auto sent = [&] (const juce::String& address)
            {
                int n = 0;
                for (const auto& m : wire) n += m.address == address ? 1 : 0;
                return n;
            };

            link.injectReply (ConsoleMessage ("/info", { juce::String ("V2.07"), juce::String ("X32") }));
            expect (onMonotonicClock (link.lastAnswerMs, 0),
                    "the desk's answer was stamped on the wall clock: " + juce::String (link.lastAnswerMs));
            expect (link.getHealth() == ConsoleLink::Health::Answering, link.healthText());

            // The answer's age, on the same clock.
            link.lastAnswerMs = monotonicMs() - 1000;
            expect (link.getHealth() == ConsoleLink::Health::Answering,
                    "a desk heard a second ago read as " + link.healthText());
            link.lastAnswerMs = monotonicMs() - (ConsoleLink::kDeskSilentMs + 2000);
            expect (link.getHealth() == ConsoleLink::Health::Silent,
                    "a desk unheard for 15 s read as " + link.healthText());

            // The heartbeat: what is due goes out, and the next ones are
            // scheduled from now on the same clock.
            link.lastAnswerMs = monotonicMs();
            link.nextSubscribeMs = monotonicMs() - 1;
            link.nextProbeMs = monotonicMs() - 1;
            wire.clear();
            link.timerCallback();
            expectEquals (sent ("/xremote"), 1, "a renewal that was due was not sent");
            expectEquals (sent ("/info"), 1, "a probe that was due was not sent");
            expect (onMonotonicClock (link.nextSubscribeMs, ConsoleLink::kResubscribeMs),
                    "the next renewal is not 5 s on: " + juce::String (link.nextSubscribeMs - monotonicMs()));
            expect (onMonotonicClock (link.nextProbeMs, ConsoleLink::kProbeMs),
                    "the next probe is not 4 s on: " + juce::String (link.nextProbeMs - monotonicMs()));

            // A renewal three seconds off is not sent early.
            link.nextSubscribeMs = monotonicMs() + 3000;
            link.nextProbeMs = monotonicMs() + 3000;
            wire.clear();
            link.timerCallback();
            expectEquals (sent ("/xremote"), 0, "a renewal not yet due was sent");
            expectEquals (sent ("/info"), 0, "a probe not yet due was sent");

            // Reply deadlines.
            link.checkDeskPatch();
            expect (onMonotonicClock (link.patchDeadlineMs, ConsoleLink::kPatchTimeoutMs),
                    "the patch read's deadline is on the wall clock: " + juce::String (link.patchDeadlineMs));
            link.captureGains (2);
            expect (onMonotonicClock (link.gainDeadlineMs, ConsoleLink::kGainTimeoutMs),
                    "the gain capture's deadline is on the wall clock: " + juce::String (link.gainDeadlineMs));

            link.setMessageHook (nullptr);
            link.disconnect();
        }

        // ── NET-02 ─────────────────────────────────────────────────────────

        void deskChannelsGoByTheSavedPatch()
        {
            beginTest ("NET-02: on a smaller device, desk names, mute, arm, colour and trim go to the strip patched to that channel");
            {
                AudioEngine engine;
                engine.clearAllStripOverrides();
                engine.setStripCount (6);
                // The show's patch: desk channels 1-6, with strips 1 and 5
                // swapped by a drag.
                const int patch[] { 4, 1, 2, 3, 0, 5 };
                for (int i = 0; i < 6; ++i)
                {
                    engine.setTrackInputRouting (i, patch[i]);
                    engine.setTrackName (i, "Typed " + juce::String (i + 1));
                }
                // Prepping on the Mac's own two inputs: every strip patched past
                // input 2 hears input (strip % 2), but only live.
                engine.setDeviceInputCountForTests (2);
                const juce::ScopeGuard restore { [&]
                {
                    engine.setDeviceInputCountForTests (0);
                    engine.clearAllStripOverrides();
                } };
                auto& rec = engine.getRecorder();
                OscRemote osc (engine);
                osc.setDialect (OscRemote::Dialect::Generic);

                osc.dispatchForTest (juce::OSCMessage ("/zynforge/channel/1/name", juce::String ("KICK")));
                expectEquals (rec.getTrack (4).getNameThreadSafe(), juce::String ("KICK"),
                              "desk channel 1's name missed the strip patched to it");
                for (int i : { 0, 1, 2, 3, 5 })
                    expectEquals (rec.getTrack (i).getNameThreadSafe(), "Typed " + juce::String (i + 1),
                                  "desk channel 1's name landed on strip " + juce::String (i + 1));

                osc.dispatchForTest (juce::OSCMessage ("/zynforge/channel/6/name", juce::String ("VOX")));
                expectEquals (rec.getTrack (5).getNameThreadSafe(), juce::String ("VOX"),
                              "desk channel 6's name missed strip 6, patched to it");

                osc.dispatchForTest (juce::OSCMessage ("/zynforge/channel/2/mute", (juce::int32) 1));
                expect (rec.getTrack (1).muted.load(), "mute of desk channel 2 missed strip 2");
                expect (! rec.getTrack (3).muted.load() && ! rec.getTrack (5).muted.load(),
                        "mute of desk channel 2 muted strips that only wrap onto input 2");

                osc.dispatchForTest (juce::OSCMessage ("/zynforge/channel/3/arm", (juce::int32) 1));
                expect (rec.getTrack (2).armed.load(), "arm of desk channel 3 missed strip 3");
                expect (! rec.getTrack (0).armed.load() && ! rec.getTrack (4).armed.load(),
                        "arm of desk channel 3 armed other strips");

                osc.dispatchForTest (juce::OSCMessage ("/zynforge/channel/5/colour", (juce::int32) 0x00ff00));
                expect (rec.getTrack (0).colourARGB.load() == 0xff00ff00u, "desk channel 5's colour missed strip 1");

                // Trim-follow by the same rule.
                osc.dispatchForTest (juce::OSCMessage ("/zynforge/channel/1/gain", 6.0f));
                expect (rec.getTrack (4).liveInputGainKnown.load(), "desk channel 1's trim missed the strip patched to it");
                expectWithinAbsoluteError (rec.getTrack (4).liveInputGainDb.load(), 6.0f, 1.0e-4f);
                expect (! rec.getTrack (0).liveInputGainKnown.load() && ! rec.getTrack (2).liveInputGainKnown.load(),
                        "desk channel 1's trim landed on strips that only wrap onto input 1");
            }

            beginTest ("NET-02: a desk's channel 0 is no strip's, not every unpatched one's");
            {
                AudioEngine engine;
                engine.clearAllStripOverrides();
                engine.setStripCount (3);
                engine.setTrackInputRouting (0, 0);
                engine.setTrackInputRouting (1, -1);   // no input
                engine.setTrackInputRouting (2, 2);
                const juce::ScopeGuard restore { [&] { engine.clearAllStripOverrides(); } };
                auto& rec = engine.getRecorder();
                OscRemote osc (engine);
                osc.setDialect (OscRemote::Dialect::DiGiCo);
                osc.dispatchForTest (juce::OSCMessage ("/Console/Channels/0/gain", 9.0f));
                expect (! rec.getTrack (1).liveInputGainKnown.load(),
                        "a trim for desk channel 0 landed on the strip with no input");
                expect (! rec.getTrack (0).liveInputGainKnown.load() && ! rec.getTrack (2).liveInputGainKnown.load());
                // A real channel still works.
                osc.dispatchForTest (juce::OSCMessage ("/Console/Channels/3/gain", 3.0f));
                expect (rec.getTrack (2).liveInputGainKnown.load(), "desk channel 3's trim missed strip 3");
            }
        }

        // ── NET-03 ─────────────────────────────────────────────────────────

        void allenHeathBankSelectIsKept()
        {
            const auto midi = [] (std::vector<juce::var> bytes) { return ConsoleMessage ("midi", std::move (bytes)); };

            beginTest ("NET-03: Allen & Heath scene recall adds the Bank Select, per MIDI channel");
            {
                auto d = allenHeathMidiDialect();
                expect (d.parse (midi ({ 0xB0, 0x00, 0x01 })).type == ConsoleEvent::Type::None,
                        "a Bank Select is no scene by itself");
                auto e = d.parse (midi ({ 0xC0, 0x00 }));
                expect (e.type == ConsoleEvent::Type::SceneRecalled);
                expectEquals (e.index, 129, "bank 1, program 0 is scene 129");

                d.parse (midi ({ 0xB0, 0x00, 0x03 }));
                expectEquals (d.parse (midi ({ 0xC0, 115 })).index, 500, "bank 3, program 115 is scene 500");

                // Another MIDI channel keeps its own bank.
                d.parse (midi ({ 0xB1, 0x00, 0x02 }));
                expectEquals (d.parse (midi ({ 0xC1, 0x05 })).index, 262, "bank 2 on channel 2");
                expectEquals (d.parse (midi ({ 0xC0, 0x05 })).index, 390, "channel 1 lost its own bank 3");

                // Back to the first bank.
                d.parse (midi ({ 0xB0, 0x00, 0x00 }));
                expectEquals (d.parse (midi ({ 0xC0, 0x04 })).index, 5);

                // Another CC is not a bank.
                d.parse (midi ({ 0xB0, 0x20, 0x05 }));
                expectEquals (d.parse (midi ({ 0xC0, 0x04 })).index, 5, "CC 32 was taken as the bank");
            }

            beginTest ("NET-03: a recall of scene 133 off the wire, through the framing and the link");
            {
                juce::MemoryBlock wire;
                const juce::uint8 bytes[] { 0xB0, 0x00, 0x01, 0xC0, 0x04 };
                wire.append (bytes, sizeof (bytes));
                std::vector<ConsoleMessage> messages;
                MidiTcpTransport::frame (wire, messages);
                expectEquals ((int) messages.size(), 2, "fixture: the framing");

                ConsoleLink link;
                link.setProfile (ConsoleProfile::Kind::AllenHeath);
                std::vector<int> recalled;
                link.onSceneRecalled = [&] (int scene, const juce::String&) { recalled.push_back (scene); };
                for (const auto& m : messages) link.injectReply (m);
                expectEquals ((int) recalled.size(), 1);
                if (! recalled.empty())
                    expectEquals (recalled[0], 133, "scene 133 was marked as another scene");
            }
        }

        // ── NET-04 ─────────────────────────────────────────────────────────

        void valuelessGenericCommandsSaySo()
        {
            using A = AudioEngine::RemoteTransportAction;
            beginTest ("NET-04: Generic RECORD, PLAY or SCENE with no value is refused, and the status line says so");
            {
                AudioEngine engine;
                TransportSpy spy;
                spy.attach (engine);
                juce::StringArray shown;
                engine.getRemotes().setHost ({ [&shown] (const juce::String& m) { shown.add (m); }, {}, {} });
                engine.getRemotes().clearOscLog();
                engine.getRemotes().setOscDebug (true);
                const juce::ScopeGuard restore { [&]
                {
                    engine.getRemotes().setOscDebug (false);
                    engine.getRemotes().clearOscLog();
                    engine.getRemotes().setHost ({});
                    engine.setRemoteTransportHandler ({});
                } };
                OscRemote osc (engine);
                osc.setDialect (OscRemote::Dialect::Generic);

                osc.dispatchForTest (juce::OSCMessage ("/zynforge/record"), 10000.0);
                expect (spy.actions.empty(), "a RECORD with no value was acted on");
                expectEquals (countContaining (shown, "needs a value"), 1,
                              "a RECORD with no value vanished with nothing said: " + shown.joinIntoString (" | "));
                expect (shown.joinIntoString (" ").contains ("RECORD"), shown.joinIntoString (" | "));
                expect (countContaining (engine.getRemotes().getOscLog(), "needs a value") >= 1, "not in the OSC log");

                // Its release, inside the second: said once.
                osc.dispatchForTest (juce::OSCMessage ("/zynforge/record"), 10300.0);
                expectEquals (countContaining (shown, "needs a value"), 1, "the notice is not thinned");

                // PLAY, at once, is its own notice.
                osc.dispatchForTest (juce::OSCMessage ("/zynforge/play"), 10400.0);
                expectEquals (countContaining (shown, "needs a value"), 2, shown.joinIntoString (" | "));
                expect (shown[shown.size() - 1].contains ("PLAY"), shown[shown.size() - 1]);

                osc.dispatchForTest (juce::OSCMessage ("/zynforge/scene"), 12000.0);
                expectEquals (countContaining (shown, "needs a value"), 3, shown.joinIntoString (" | "));
                expect (shown[shown.size() - 1].contains ("SCENE"), shown[shown.size() - 1]);

                // STOP, as before.
                osc.dispatchForTest (juce::OSCMessage ("/zynforge/stop"), 14000.0);
                expectEquals (countContaining (shown, "needs a value"), 4, shown.joinIntoString (" | "));
                expect (shown[shown.size() - 1].contains ("STOP"), shown[shown.size() - 1]);
                expect (spy.actions.empty(), "a command with no value reached the host");

                // With a value they work, and say nothing about values.
                osc.dispatchForTest (juce::OSCMessage ("/zynforge/record", (juce::int32) 1), 20000.0);
                expectEquals (spy.count (A::StartRecord), 1);
                expectEquals (countContaining (shown, "needs a value"), 4);
            }
        }

        // ── NET-05 ─────────────────────────────────────────────────────────

        void refusedRemoteCommandsSaySo()
        {
            using A = AudioEngine::RemoteTransportAction;
            beginTest ("NET-05: a refused Generic PLAY or STOP says why on the status line; a refused RECORD is logged");
            {
                AudioEngine engine;
                TransportSpy spy;
                spy.answer = false;
                spy.refusal = "nothing to play from here";
                spy.attach (engine);
                juce::StringArray shown;
                engine.getRemotes().setHost ({ [&shown] (const juce::String& m) { shown.add (m); }, {}, {} });
                engine.getRemotes().clearOscLog();
                engine.getRemotes().setOscDebug (true);
                const juce::ScopeGuard restore { [&]
                {
                    engine.getRemotes().setOscDebug (false);
                    engine.getRemotes().clearOscLog();
                    engine.getRemotes().setHost ({});
                    engine.setRemoteTransportHandler ({});
                } };
                OscRemote osc (engine);
                osc.setDialect (OscRemote::Dialect::Generic);

                osc.dispatchForTest (juce::OSCMessage ("/zynforge/play", (juce::int32) 1), 10000.0);
                expectEquals (spy.count (A::StartPlay), 1, "fixture: PLAY did not reach the host");
                expectEquals (countContaining (shown, "nothing to play from here"), 1,
                              "a refused PLAY said nothing: " + shown.joinIntoString (" | "));
                expect (shown.joinIntoString (" ").contains ("OSC PLAY"), shown.joinIntoString (" | "));

                // A bounce of the same press inside the second is not said twice.
                osc.dispatchForTest (juce::OSCMessage ("/zynforge/play", (juce::int32) 1), 10200.0);
                expectEquals (countContaining (shown, "nothing to play from here"), 1, "the refusal is not thinned");

                spy.refusal = "STOP armed; send STOP again within 2 seconds";
                osc.dispatchForTest (juce::OSCMessage ("/zynforge/stop", (juce::int32) 1), 12000.0);
                expect (countContaining (shown, "STOP armed") >= 1, "a STOP the host held said nothing: "
                                                                     + shown.joinIntoString (" | "));
                expect (shown[shown.size() - 1].contains ("OSC STOP"), shown[shown.size() - 1]);

                // RECORD: the host shows its own reason (pre-flight's), so the
                // port's answer goes to the log and leaves the status line be.
                spy.refusal = "recording could not start; check the host pre-flight message";
                const int before = shown.size();
                osc.dispatchForTest (juce::OSCMessage ("/zynforge/record", (juce::int32) 1), 14000.0);
                expectEquals (spy.count (A::StartRecord), 1);
                expect (countContaining (engine.getRemotes().getOscLog(), "RECORD -- recording could not start") >= 1,
                        "a refused RECORD was not logged: " + engine.getRemotes().getOscLog().joinIntoString (" | "));
                expectEquals (shown.size(), before, "the port's RECORD answer covered pre-flight's own reason");
            }

            beginTest ("NET-05: a tablet arm during a take is refused on the status line, as a surface ARM is");
            {
                AudioEngine engine;
                engine.clearAllStripOverrides();
                engine.setStripCount (2);
                engine.setTrackInputRouting (0, 0);
                engine.setTrackInputRouting (1, 1);
                juce::StringArray shown;
                engine.getRemotes().setHost ({ [&shown] (const juce::String& m) { shown.add (m); }, {}, {} });
                engine.setExternalRecording (true);   // a take is rolling
                const juce::ScopeGuard restore { [&]
                {
                    engine.setExternalRecording (false);
                    engine.getRemotes().setHost ({});
                    engine.clearAllStripOverrides();
                } };
                OscRemote osc (engine);
                osc.setDialect (OscRemote::Dialect::Generic);
                osc.dispatchForTest (juce::OSCMessage ("/zynforge/channel/1/arm", (juce::int32) 1));
                expect (! engine.getRecorder().getTrack (0).armed.load(), "fixture: an arm landed during a take");
                expectEquals (countContaining (shown, "take"), 1, "a tablet arm during a take said nothing: "
                                                                  + shown.joinIntoString (" | "));
                expect (shown.joinIntoString (" ").containsIgnoreCase ("arm"), shown.joinIntoString (" | "));

                shown.clear();
                MidiControlSurface surface (engine);
                surface.handleIncomingMidiMessage (nullptr, juce::MidiMessage::noteOn (1, mcu::buttonNote (mcu::Action::Arm, 1),
                                                                                       (juce::uint8) 127));
                expect (! engine.getRecorder().getTrack (1).armed.load(), "fixture: a surface arm landed during a take");
                expectEquals (countContaining (shown, "take"), 1, "a surface ARM during a take said nothing: "
                                                                  + shown.joinIntoString (" | "));
            }
        }

        // NET-05 (b): RECORD in a selection punch's pre- or post-roll.
        void remoteRecordDuringAPunchSaysSo (MainComponent& main)
        {
            beginTest ("NET-05: a remote RECORD during a punch's pre-roll or post-roll is refused on screen");
            auto& engine = main.engine;
            main.punchSessionActive = true;   // the punch has not begun recording, or has ended
            main.recordRefusal.clear();
            const juce::ScopeGuard reset { [&] { main.punchSessionActive = false; main.recordRefusal.clear(); } };
            juce::String error;
            expect (! engine.performRemoteTransport (AudioEngine::RemoteTransportAction::StartRecord, error),
                    "a remote RECORD went through during a punch");
            expect (error.containsIgnoreCase ("punch"), error);
            expect (main.recordRefusal.containsIgnoreCase ("punch")
                        || main.statusLabel.getText().containsIgnoreCase ("punch"),
                    "the refusal reached the desk only, nothing on screen: banner '" + main.recordRefusal
                        + "', status '" + main.statusLabel.getText() + "'");
        }

        // ── NET-06 ─────────────────────────────────────────────────────────

        void aSurfaceThatComesBackIsRefreshed()
        {
            beginTest ("NET-06: a Mackie surface that starts up again gets its LEDs, names and faders again");
            {
                AudioEngine engine;
                engine.clearAllStripOverrides();
                engine.setStripCount (2);
                const juce::ScopeGuard restore { [&] { engine.clearAllStripOverrides(); } };
                engine.setTrackName (0, "Kick");
                engine.setTrackMuted (0, true);
                engine.setTrackGainDb (0, -6.0f);
                MidiControlSurface surface (engine);
                SentMidi out;
                surface.sendHookForTests = [&] (const juce::MidiMessage& m) { out.sent.push_back (m); };
                surface.forceRefresh.store (true);
                surface.timerCallback();
                expect (out.has (mcu::led (mcu::Action::Mute, 0, true)), "fixture: the first push");

                // A hand was on fader 1 when the surface lost power.
                surface.handleIncomingMidiMessage (nullptr, juce::MidiMessage::noteOn (1, mcu::kTouchBase, (juce::uint8) 127));
                out.sent.clear();
                surface.timerCallback();
                expect (out.sent.empty() || ! out.has (mcu::led (mcu::Action::Mute, 0, true)),
                        "fixture: nothing changed, so nothing should go out");

                // It boots and asks for its host.
                surface.handleIncomingMidiMessage (nullptr, surfaceStartedUp());
                out.sent.clear();
                surface.timerCallback();
                expect (out.has (mcu::led (mcu::Action::Mute, 0, true)), "the MUTE LED was not lit again");
                expect (out.has (mcu::led (mcu::Action::Mute, 1, false)), "the LEDs that are off were not sent");
                expect (out.has (mcu::scribble (0, "Kick")), "the scribble strip was left blank");
                expect (out.has (mcu::fader (0, -6.0f)), "fader 1 was left where the surface parked it");
                expect (out.has (mcu::fader (1, engine.getRecorder().getTrack (1).gainDb.load())),
                        "fader 2 was left where the surface parked it");
            }

            beginTest ("NET-06: a MIDI device plugged in or out refreshes the surface that is on");
            {
                AudioEngine engine;
                engine.clearAllStripOverrides();
                engine.setStripCount (1);
                const juce::ScopeGuard restore { [&] { engine.clearAllStripOverrides(); } };
                engine.setTrackMuted (0, true);
                MidiControlSurface surface (engine);
                SentMidi out;
                surface.sendHookForTests = [&] (const juce::MidiMessage& m) { out.sent.push_back (m); };
                surface.start ("ZF Fix1205 no such surface", "ZF Fix1205 no such surface");
                expect (pumpUntil ([&] { return out.has (mcu::led (mcu::Action::Mute, 0, true)); }, 2000),
                        "fixture: the surface's first push");
                pumpUntil ([] { return false; }, 300);
                out.sent.clear();
                pumpUntil ([] { return false; }, 300);
                expect (! out.has (mcu::led (mcu::Action::Mute, 0, true)), "fixture: unchanged state was sent again");

                // The surface's USB lead goes back in.
                auto replugged = juce::MidiOutput::createNewDevice ("ZF Fix1205 Replugged Surface");
                expect (replugged != nullptr, "fixture: no virtual MIDI source");
                expect (pumpUntil ([&] { return out.has (mcu::led (mcu::Action::Mute, 0, true)); }, 3000),
                        "a MIDI device change did not refresh the surface");
                surface.stop();
                replugged.reset();
                pumpUntil ([] { return false; }, 100);
            }
        }

        // ── NET-07 ─────────────────────────────────────────────────────────

        void theSurfaceClockFollowsTheTake()
        {
            beginTest ("NET-07: during a take the Mackie time display shows the take clock, not the parked playhead");
            AudioEngine engine;
            engine.getPlayer().setPositionSamples (0);
            MidiControlSurface surface (engine);
            SentMidi out;
            surface.sendHookForTests = [&] (const juce::MidiMessage& m) { out.sent.push_back (m); };
            surface.timerCallback();

            // A helper take, 1 min 5 s in at 48 kHz.
            EngineStatus status;
            status.recording = true;
            status.sampleRate = 48000.0;
            status.positionSamples = (juce::int64) 65 * 48000;
            engine.setExternalRecording (true);
            engine.setExternalCaptureStatus (status);
            const juce::ScopeGuard restore { [&] { engine.setExternalRecording (false); } };
            expect (engine.isRecording(), "fixture: no take");

            out.sent.clear();
            surface.timerCallback();
            std::vector<juce::MidiMessage> wanted;
            mcu::timeDisplayMessages (65.0, 30, wanted);
            int missing = 0;
            for (const auto& m : wanted) missing += out.has (m) ? 0 : 1;
            expectEquals (missing, 0, "the time display did not read 00:01:05:00 during the take");

            // It runs on.
            status.positionSamples = (juce::int64) 66 * 48000;
            engine.setExternalCaptureStatus (status);
            out.sent.clear();
            surface.timerCallback();
            expect (out.has (mcu::timeDigit (3, '6', true)), "the time display froze during the take");
        }

        // ── NET-08 ─────────────────────────────────────────────────────────

        void theOscPanelShowsTheLivePort()
        {
            beginTest ("NET-08: an OSC panel shows the port the listener is on, and says when nothing listens");
            {
                AudioEngine engine;
                auto& remotes = engine.getRemotes();
                const int port = freeUdpPort (48510);
                expect (port != 0, "fixture: no free UDP port");
                expect (remotes.startOsc (port, 0), "fixture: the listener did not start");
                // The setting says something else (another panel wrote it).
                updateSettings (engine.getAppProps(), [&] (juce::PropertiesFile& p) { p.setValue ("oscListenPort", port + 7); });
                {
                    cs_detail::OscSettings panel (engine, cs_detail::protocols()[0], {});
                    const auto shown = connectionText (panel);
                    expect (shown.contains (":" + juce::String (port) + "/"),
                            "the panel shows the saved port, not the live one: " + shown);
                }
                remotes.stopOsc();
                {
                    cs_detail::OscSettings panel (engine, cs_detail::protocols()[0], {});
                    expect (connectionText (panel).containsIgnoreCase ("not listening"),
                            "a panel with nothing listening showed an address: " + connectionText (panel));
                }
            }

            beginTest ("NET-08: Apply on another OSC console's panel moves the one listener, so every panel agrees");
            {
                AudioEngine engine;
                auto& remotes = engine.getRemotes();
                const int port = freeUdpPort (48530);
                const int other = freeUdpPort (port + 1);
                expect (port != 0 && other != 0, "fixture: no free UDP ports");
                updateSettings (engine.getAppProps(), [&] (juce::PropertiesFile& p) { p.setValue ("oscListenPort", port); });
                expect (remotes.startOsc (port, 0), "fixture: the listener did not start");
                {
                    cs_detail::OscSettings digico (engine, cs_detail::protocols()[1], {});
                    if (auto* editor = firstEditor (digico)) editor->setText (juce::String (other));
                    auto* apply = findButton (digico, "Apply");
                    expect (apply != nullptr, "fixture: no Apply");
                    if (apply != nullptr) apply->onClick();
                    expect (connectionText (digico).contains (":" + juce::String (other) + "/"), connectionText (digico));
                }
                expect (remotes.isOscListening(), "the listener went off");
                expectEquals (remotes.getOscPort(), other, "Apply saved a port nothing listens on");
                expectEquals (remotes.getOscDialect(), 0, "Apply on the DiGiCo panel switched the console listened to");
                {
                    cs_detail::OscSettings generic (engine, cs_detail::protocols()[0], {});
                    expect (connectionText (generic).contains (":" + juce::String (other) + "/"), connectionText (generic));
                }
                remotes.stopOsc();
            }
        }

        // ── MAIN-01 ────────────────────────────────────────────────────────

        void remoteRecordWhileTheHelperStops (MainComponent& main)
        {
            using A = AudioEngine::RemoteTransportAction;
            beginTest ("MAIN-01: in helper mode a remote RECORD while the last take is still stopping is refused, not ACKed");
            auto& engine = main.engine;
            main.useCaptureDaemon = true;
            // The helper's take: the window reads it as recording until the
            // helper answers STOP, and stopDaemonCapture waits for that answer.
            engine.setExternalRecording (true);
            main.captureMetadataPending = true;
            main.recordRefusal.clear();
            const juce::ScopeGuard reset { [&]
            {
                main.captureMetadataPending = false;
                engine.setExternalRecording (false);
                main.useCaptureDaemon = false;
                main.recordRefusal.clear();
            } };

            juce::String error;
            expect (! engine.performRemoteTransport (A::StartRecord, error),
                    "a desk RECORD was ACKed as started while the helper was still stopping the last take");
            expect (error.containsIgnoreCase ("still stopping"), "the refusal does not say why: " + error);
            expect (main.recordRefusal.containsIgnoreCase ("still stopping")
                        || main.statusLabel.getText().containsIgnoreCase ("still stopping"),
                    "nothing on screen says the RECORD was refused: banner '" + main.recordRefusal + "'");

            // A take that is rolling, not stopping, still answers RECORD as rolling.
            main.captureMetadataPending = false;
            error.clear();
            expect (engine.performRemoteTransport (A::StartRecord, error), "a RECORD during a rolling take: " + error);
        }
    };

    static Fix20261205NetTests fix20261205NetTests;
}
