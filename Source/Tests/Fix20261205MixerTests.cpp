// Fixes from the 2026-12-04 audit in the mixer's area: a cue recalled while the
// capture helper closes a STOPped take, a cue stored while a recalled cue's
// inputs are held, a cue recalled on a smaller device, Link and Unlink on
// strips that already have audio, the clip pip across views, and the strip
// and setlist bar that took every click on their own area twice.

#include <juce_audio_formats/juce_audio_formats.h>

#include "../UI/MainComponent.h"
#include "../UI/ChannelStrip.h"
#include "../UI/LedMeter.h"
#include "../UI/PatchPage.h"
#include "../UI/SetlistBar.h"
#include "SilentAudioDevice.h"

#include <functional>
#include <CoreFoundation/CoreFoundation.h>

namespace zynforge
{
    namespace
    {
        constexpr double kRate = 48000.0;
        constexpr int kBlock = 256;

        juce::File tempDir (const juce::String& tag)
        {
            return juce::File::getSpecialLocation (juce::File::tempDirectory)
                .getChildFile ("zf-mix1205-" + tag + "-" + juce::Uuid().toString());
        }

        // stereoFirst: tracks 1-2 are one stereo take (one two-channel file).
        void recordBaseTake (const juce::File& dir, int tracks, int blocks, bool stereoFirst = false)
        {
            MultitrackRecorder rec;
            rec.prepare (kRate, kBlock, tracks);
            if (stereoFirst) rec.getTrack (0).isStereo.store (true);
            std::vector<std::vector<float>> audio;
            std::vector<const float*> inputs;
            for (int t = 0; t < tracks; ++t)
            {
                rec.getTrack (t).armed.store (true);
                audio.emplace_back ((size_t) kBlock, 0.1f * (float) (t + 1));
                inputs.push_back (audio.back().data());
            }
            rec.startRecording (dir);
            for (int b = 0; b < blocks; ++b) rec.processBlock (inputs.data(), tracks, kBlock);
            rec.stopRecording();
        }

        bool pumpUntil (const std::function<bool()>& done, int timeoutMs = 6000)
        {
            const auto end = juce::Time::getMillisecondCounterHiRes() + timeoutMs;
            while (! done() && juce::Time::getMillisecondCounterHiRes() < end)
                CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.01, true);
            return done();
        }

        void pumpFor (int ms) { pumpUntil ([] { return false; }, ms); }

        int modalCount() { return juce::ModalComponentManager::getInstance()->getNumModalComponents(); }

        void dismissMenusAndModals()
        {
            for (int tries = 0; tries < 100 && juce::PopupMenu::dismissAllActiveMenus(); ++tries)
                pumpFor (10);
            while (auto* modal = juce::Component::getCurrentlyModalComponent())
                modal->exitModalState (0);
            pumpUntil ([] { return modalCount() == 0; }, 2000);
        }

        int desktopWindows() { return juce::Desktop::getInstance().getNumComponents(); }

        // A press and release delivered the way the Mac delivers one: through
        // the window's peer, so JUCE's own dispatch (the target, then its mouse
        // listeners, then its parents' deep listeners) decides who hears it.
        void click (juce::Component& window, juce::Point<int> at, juce::ModifierKeys buttons,
                    juce::ModifierKeys keys = {})
        {
            static juce::int64 clock = juce::Time::currentTimeMillis();
            clock += 2000;   // never read as a double-click of the press before
            auto* peer = window.getPeer();
            if (peer == nullptr) return;
            const auto previous = juce::ModifierKeys::currentModifiers;
            const auto pos = at.toFloat();   // a desktop window's own space is its peer's
            juce::ModifierKeys::currentModifiers = keys.withFlags (buttons.getRawFlags());
            peer->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, pos,
                                    juce::ModifierKeys::currentModifiers,
                                    juce::MouseInputSource::defaultPressure,
                                    juce::MouseInputSource::defaultOrientation, clock);
            juce::ModifierKeys::currentModifiers = keys;
            peer->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, pos, keys,
                                    juce::MouseInputSource::defaultPressure,
                                    juce::MouseInputSource::defaultOrientation, clock + 60);
            juce::ModifierKeys::currentModifiers = previous;
        }

        // A point on the component's own area, not on any of its children.
        juce::Point<int> ownArea (juce::Component& c)
        {
            for (int y = c.getHeight() - 2; y > 0; y -= 2)
                for (int x = c.getWidth() - 2; x > 0; x -= 2)
                    if (c.getComponentAt (juce::Point<int> (x, y)) == &c) return { x, y };
            return { -1, -1 };
        }

        template <typename T>
        T* firstChild (juce::Component& root, const std::function<bool (T&)>& wanted = {})
        {
            for (auto* child : root.getChildren())
                if (auto* t = dynamic_cast<T*> (child); t != nullptr && (! wanted || wanted (*t))) return t;
            return nullptr;
        }

        struct OnScreen
        {
            juce::Component& c;
            explicit OnScreen (juce::Component& comp) : c (comp)
            {
                // Above every other window, so the Mac finds it under the point
                // (a peer takes only presses its window really has).
                c.setAlwaysOnTop (true);
                c.setVisible (true);
                c.addToDesktop (juce::ComponentPeer::windowIsTemporary);
                c.toFront (false);
                pumpUntil ([this] { return c.contains (juce::Point<float> (4.0f, 4.0f)); }, 2000);
            }
            ~OnScreen() { dismissMenusAndModals(); c.removeFromDesktop(); }
        };

        juce::ModifierKeys leftButton()  { return juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier); }
        juce::ModifierKeys rightButton() { return juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier); }
        juce::ModifierKeys shiftKey()    { return juce::ModifierKeys (juce::ModifierKeys::shiftModifier); }
        juce::ModifierKeys commandKey()  { return juce::ModifierKeys (juce::ModifierKeys::commandModifier); }

        juce::MouseEvent leftClickOn (juce::Component& target)
        {
            const auto now = juce::Time::getCurrentTime();
            const auto p = target.getLocalBounds().getCentre().toFloat();
            return { juce::Desktop::getInstance().getMainMouseSource(), p, leftButton(),
                     juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                     juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX,
                     juce::MouseInputSource::defaultTiltY, &target, &target, now, p, now, 1, false };
        }
    }

    class Fix20261205MixerTests final : public juce::UnitTest
    {
    public:
        Fix20261205MixerTests() : juce::UnitTest ("Fixes 2026-12-05 mixer", "zynforge") {}

        void runTest() override
        {
            AudioEngine::setTestModeSkipAudioInit (true);
            const auto previousConstruct = MainComponent::s_testConstruct;
            MainComponent::s_testConstruct = true;
            const juce::ScopeGuard restore { [previousConstruct]
            {
                MainComponent::s_testConstruct = previousConstruct;
                AudioEngine::setTestModeSkipAudioInit (false);
            } };

            clipPipAgreesInEveryView();          // MIX-04
            stripHearsEachClickOnce();           // MIX-06
            setlistBarOpensOneMenu();            // DLG-01

            MainComponent main;
            testaudio::useSilentDevice (main.engine);
            main.setSize (1320, 820);
            Window::shared = &main;
            helperStopHoldsArmsAndInputs();      // MIX-01
            cueStoredDuringTheHoldKeepsIt();     // MIX-03
            cueOnASmallerDeviceKeepsItsPatch();  // MIX-05
            linkRefusedOnStripsWithAudio();      // MIX-02
            Window::shared = nullptr;
        }

    private:
        // ── A MainComponent on a silent device, with a session open ────────

        struct Window
        {
            static inline MainComponent* shared = nullptr;

            MainComponent& main;
            juce::File session;

            explicit Window (int tracks = 2, int blocks = 200, bool stereoFirst = false) : main (*shared)
            {
                session = tempDir ("session");
                recordBaseTake (session, tracks, blocks, stereoFirst);
                main.openSessionFolder (session, true);
                main.engine.prepareForTests (kRate, kBlock);
                rebuild();
            }

            ~Window()
            {
                dismissMenusAndModals();
                engine().getRecorder().beforeFinalizationForTests = {};
                if (engine().isExternalRecording())
                {
                    main.captureMetadataPending = false;
                    engine().setExternalRecording (false);
                }
                if (engine().isRecording()) main.stopActiveCaptureAsync (false);
                stopped();
                main.stopArmedAtMs = 0;
                main.cues.clear();
                main.heldCueInputs.clear();
                engine().stopPlayback();
                engine().clearSessionState();
                main.forgetSessionUiState();
                main.condemnAllStrips();
                engine().setStripCount (0);
                engine().clearAllStripOverrides();
                main.lastTrackCount = -1;
                main.selectedLogical.clear();
                session.deleteRecursively();
            }

            AudioEngine& engine() { return main.engine; }
            MultitrackRecorder& recorder() { return main.engine.getRecorder(); }
            TrackState& track (int i) { return recorder().getTrack (i); }
            juce::String status() const { return main.statusLabel.getText(); }

            void rebuild()
            {
                main.lastTrackCount = -1;
                main.rebuildStripsIfLayoutChanged();
            }

            void arm (std::initializer_list<int> tracks)
            {
                for (int t = 0; t < recorder().getNumTracks(); ++t) engine().setTrackArmed (t, false);
                for (int t : tracks) engine().setTrackArmed (t, true);
            }

            bool stopped()
            {
                return pumpUntil ([this]
                {
                    return ! engine().isRecording() && ! engine().isCaptureFinalizing()
                        && ! main.captureMetadataPending && main.pendingMetadataSaves == 0;
                });
            }

            bool roll()
            {
                main.onRecordClicked();
                return engine().isRecording();
            }

            // STOP, with the take's save held open until `gate` is signalled.
            bool stopIntoFinalization (const std::shared_ptr<juce::WaitableEvent>& gate)
            {
                recorder().beforeFinalizationForTests = [gate] { gate->wait (8000); };
                main.onStopClicked();
                main.onStopClicked();
                return pumpUntil ([this] { return engine().isCaptureFinalizing(); }, 3000);
            }

            // [helper] STOP accepted: the helper is closing its files, and the
            // engine still counts its take as rolling until it answers
            // (stopDaemonCapture leaves both of these set while it waits).
            void helperClosingItsTake()
            {
                engine().setExternalRecording (true);
                main.captureMetadataPending = true;
            }

            // ...and its answer, as stopDaemonCapture's callback takes it.
            bool helperAnswersStop()
            {
                main.captureMetadataPending = false;
                main.endDaemonTake ({}, false, {});
                return stopped();
            }

            SetlistBar::StripSnapshot snapshot (int t)
            {
                auto& s = track (t);
                SetlistBar::StripSnapshot snap;
                snap.stripId = s.stripId;
                snap.gainDb = s.gainDb.load();
                snap.pan = s.pan.load();
                snap.inputRouting = s.inputRouting.load();
                snap.outputRouting = s.outputRouting.load();
                snap.muted = s.muted.load();
                snap.soloed = s.soloed.load();
                snap.monitor = s.monitor.load();
                snap.armed = s.armed.load();
                return snap;
            }

            // The next song: both strips armed, on inputs 5 and 6.
            SetlistBar::Cue nextSong (int strips = 2)
            {
                SetlistBar::Cue cue;
                cue.name = "Song 2";
                for (int t = 0; t < strips; ++t)
                {
                    auto s = snapshot (t);
                    s.inputRouting = 4 + t;
                    s.armed = true;
                    cue.strips.push_back (s);
                }
                return cue;
            }
        };

        // ── MIX-01 ──────────────────────────────────────────────────────

        void helperStopHoldsArmsAndInputs()
        {
            beginTest ("[helper] A cue recalled while the helper closes a STOPped take holds its arms and inputs, and says so");
            {
                Window w (2);
                w.engine().setTrackInputRouting (0, 0);
                w.engine().setTrackInputRouting (1, 1);
                w.arm ({ 0 });
                w.main.cues = { w.nextSong() };

                w.helperClosingItsTake();
                w.main.jumpToCue (0);
                const auto said = w.status();
                expect (said.contains ("held until the take is saved"),
                        "the recall did not say its arms and inputs wait for the take: " + said);
                expect (! said.contains ("recording"), "the take was STOPped and the status says recording: " + said);
                expect (! w.main.heldCueInputs.empty(), "nothing was held for the next take");
                expectEquals (w.track (0).inputRouting.load(), 0, "an input moved while the helper still had the take");
                expect (! w.track (1).armed.load(), "an arm moved while the helper still had the take");

                expect (w.helperAnswersStop(), "setup: the helper's take never ended");
                expectEquals (w.track (0).inputRouting.load(), 4, "the next take records strip 1 from the previous song's input");
                expectEquals (w.track (1).inputRouting.load(), 5, "the next take records strip 2 from the previous song's input");
                expect (w.track (0).armed.load() && w.track (1).armed.load(),
                        "the next take records the previous song's arm set");
                expect (w.main.heldCueInputs.empty(), "held arms and inputs outlived the take they waited for");
            }

            beginTest ("[helper] A stereo pair recalled while the helper closes its take lands on its two inputs");
            {
                Window w (3);
                expect (w.engine().linkStereoPair (1, true));
                w.rebuild();
                SetlistBar::Cue cue;
                cue.name = "Song 3";
                auto mono = w.snapshot (0);
                mono.inputRouting = 3;
                auto pair = w.snapshot (1);
                pair.inputRouting = 4;
                pair.armed = true;
                cue.strips = { mono, pair, w.snapshot (2) };
                w.main.cues = { cue };

                w.helperClosingItsTake();
                w.main.jumpToCue (0);
                expect (w.helperAnswersStop());
                expectEquals (w.track (1).inputRouting.load(), 4);
                expectEquals (w.track (2).inputRouting.load(), 5, "the pair's R is not on L + 1");
                expect (w.track (1).armed.load() && w.track (2).armed.load(), "the pair's arm did not land on both halves");
            }

            beginTest ("A cue recalled during a rolling take still keeps the take's arms and inputs, and holds nothing");
            {
                Window w (2);
                w.engine().setTrackInputRouting (0, 0);
                w.arm ({ 0 });
                w.main.cues = { w.nextSong() };
                expect (w.roll(), "setup: the take did not start");
                w.main.jumpToCue (0);
                expect (w.status().contains ("(arm + input held -- recording)"), w.status());
                expect (w.main.heldCueInputs.empty(), "a rolling take's recall held the cue for later");
                expectEquals (w.track (0).inputRouting.load(), 0);
                expect (! w.track (1).armed.load());
                w.main.onStopClicked();
                w.main.onStopClicked();
                expect (w.stopped());
                expectEquals (w.track (0).inputRouting.load(), 0, "a recall made mid-take landed at STOP");
            }
        }

        // ── MIX-03 ──────────────────────────────────────────────────────

        void cueStoredDuringTheHoldKeepsIt()
        {
            beginTest ("Update while a recalled cue's inputs are held stores the held inputs, not the last song's");
            {
                Window w (2);
                w.engine().setTrackInputRouting (0, 0);
                w.engine().setTrackInputRouting (1, 1);
                w.main.cues = { w.nextSong() };
                w.arm ({ 0 });
                expect (w.roll(), "setup: the take did not start");
                auto gate = std::make_shared<juce::WaitableEvent> (true);
                const juce::ScopeGuard release { [gate] { gate->signal(); } };
                expect (w.stopIntoFinalization (gate), "setup: the STOP never reached finalization");

                w.main.jumpToCue (0);
                expect (! w.main.heldCueInputs.empty(), "setup: nothing was held");
                w.main.updateCueAtTransport();
                const auto& stored = w.main.cues[0].strips;
                expectEquals ((int) stored.size(), 2);
                if (stored.size() == 2)
                {
                    expectEquals (stored[0].inputRouting, 4, "Update stored the previous song's input for strip 1");
                    expectEquals (stored[1].inputRouting, 5, "Update stored the previous song's input for strip 2");
                }
                gate->signal();
                expect (w.stopped());
            }

            beginTest ("+ Cue while a recalled cue's inputs are held stores the held inputs");
            {
                Window w (2);
                w.engine().setTrackInputRouting (0, 0);
                w.engine().setTrackInputRouting (1, 1);
                w.main.cues = { w.nextSong() };
                w.arm ({ 0 });
                expect (w.roll(), "setup: the take did not start");
                auto gate = std::make_shared<juce::WaitableEvent> (true);
                const juce::ScopeGuard release { [gate] { gate->signal(); } };
                expect (w.stopIntoFinalization (gate), "setup: the STOP never reached finalization");

                w.main.jumpToCue (0);
                w.main.addCueAtTransport();
                // The name prompt: OK with the suggested name.
                expect (pumpUntil ([] { return juce::Component::getCurrentlyModalComponent() != nullptr; }, 2000),
                        "setup: + Cue asked for no name");
                if (auto* prompt = juce::Component::getCurrentlyModalComponent()) prompt->exitModalState (1);
                expect (pumpUntil ([&w] { return w.main.cues.size() == 2; }, 2000), "setup: the cue was not added");
                if (w.main.cues.size() == 2)
                {
                    const auto& stored = w.main.cues[1].strips;
                    expect (stored.size() == 2 && stored[0].inputRouting == 4 && stored[1].inputRouting == 5,
                            "+ Cue stored the previous song's inputs");
                }
                gate->signal();
                expect (w.stopped());
            }

            beginTest ("[helper] Update while the helper closes its take stores the held arms and inputs");
            {
                Window w (2);
                w.engine().setTrackInputRouting (0, 0);
                w.engine().setTrackInputRouting (1, 1);
                w.arm ({ 0 });
                w.main.cues = { w.nextSong() };
                w.helperClosingItsTake();
                w.main.jumpToCue (0);
                w.main.updateCueAtTransport();
                const auto& stored = w.main.cues[0].strips;
                expect (stored.size() == 2 && stored[0].inputRouting == 4 && stored[1].inputRouting == 5,
                        "Update stored the previous song's inputs");
                expect (stored.size() == 2 && stored[1].armed, "Update stored the previous song's arm set");
                expect (w.helperAnswersStop());
            }
        }

        // ── MIX-05 ──────────────────────────────────────────────────────

        void cueOnASmallerDeviceKeepsItsPatch()
        {
            beginTest ("A cue recalled on a smaller device keeps the pair's saved patch, and says what R hears here");
            {
                Window w (3);
                expect (w.engine().linkStereoPair (1, true));
                w.rebuild();
                expectEquals (w.engine().getCurrentDeviceInputCount(), 8, "setup: the silent device has 8 inputs");
                expectEquals (w.engine().getCurrentDeviceOutputCount(), 2, "setup: the silent device has 2 outputs");

                // Taken on the show rig: the pair on In 8-9 and Out 2-3.
                SetlistBar::Cue cue;
                cue.name = "Song 4";
                auto pair = w.snapshot (1);
                pair.inputRouting = 7;
                pair.outputRouting = 1;
                cue.strips = { w.snapshot (0), pair, w.snapshot (2) };
                w.main.cues = { cue };

                w.main.jumpToCue (0);
                expectEquals (w.track (1).inputRouting.load(), 7, "the pair's saved input moved one channel down");
                expectEquals (w.track (2).inputRouting.load(), 8, "R is not on L + 1");
                expectEquals (w.track (1).outputRouting.load(), 1, "the pair's saved output moved one channel down");
                expectEquals (w.track (2).outputRouting.load(), 2);
                expect (w.status().contains ("no input after In 8"), "R hears another input here and nothing said so: " + w.status());
            }
        }

        // ── MIX-02 ──────────────────────────────────────────────────────

        void linkRefusedOnStripsWithAudio()
        {
            beginTest ("Link to next channel and the PATCH stereo pill are refused on strips with audio, and say why");
            {
                Window w (3);   // every strip has a take
                expect (! w.main.setStereoLink (0, true), "a strip with a mono take was linked");
                expect (! w.track (0).isStereo.load());
                expect (w.status().contains ("already has audio"), "refused without saying why: " + w.status());

                const auto why = PatchPage::linkRefusal (w.engine(), 0, false);
                expect (why.contains ("already has audio"), "the PATCH pill would link it: " + why);

                // Through the pill itself.
                std::unique_ptr<juce::DialogWindow> window (PatchPage::launch (w.engine()));
                auto* tabs = window != nullptr ? tabsOf (*window) : nullptr;
                expect (tabs != nullptr, "setup: the patch tabs");
                if (tabs != nullptr)
                {
                    auto* inputs = tabs->getTabContentComponent (0);
                    inputs->setBounds (0, 0, 1000, 700);
                    w.main.statusLabel.setText ({}, juce::dontSendNotification);
                    // The pill band runs from 60 to 92 px, over each column.
                    const juce::Point<int> pill (90 + 0 * ((1000 - 90 - 12) / 3) + 10, 75);
                    const auto now = juce::Time::getCurrentTime();
                    inputs->mouseDown ({ juce::Desktop::getInstance().getMainMouseSource(), pill.toFloat(), leftButton(),
                                         juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                                         juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX,
                                         juce::MouseInputSource::defaultTiltY, inputs, inputs, now, pill.toFloat(), now, 1, false });
                    expect (! w.track (0).isStereo.load(), "the pill linked a strip with audio");
                    expect (w.status().contains ("already has audio"), "the pill said nothing: " + w.status());
                }
                window.reset();
            }

            beginTest ("Unlink is refused on a pair recorded as stereo, from the MIXER and from PATCH");
            {
                Window w (3, 200, true);   // strips 1-2 are one stereo take; no mixer file was saved
                expect (! w.track (0).isStereo.load(), "setup: the stereo take did not open as two mono strips");
                expect (w.main.setStereoLink (0, true), "setup: the stereo take's halves could not be linked: " + w.status());
                w.rebuild();
                expect (! w.main.setStereoLink (0, false), "a pair recorded as stereo was unlinked");
                expect (w.track (0).isStereo.load());
                expect (w.status().contains ("This pair already has audio"), w.status());
                expect (PatchPage::linkRefusal (w.engine(), 0, true).contains ("already has audio"),
                        "the PATCH pill would unlink it");
            }

            beginTest ("A link or unlink that puts strips back on their takes' layout is kept: RECORD's refusal asks for it");
            {
                {
                    Window w (3, 200, true);   // a stereo take on two unlinked strips: RECORD refuses to continue it
                    expect (PatchPage::linkRefusal (w.engine(), 0, false).isEmpty(), PatchPage::linkRefusal (w.engine(), 0, false));
                    expect (w.main.setStereoLink (0, true), "a stereo take's halves could not be linked again: " + w.status());
                    expect (w.track (0).isStereo.load());
                }
                {
                    Window w (3);   // mono takes under a linked pair, as an older build left them
                    expect (w.engine().linkStereoPair (1, true), "setup: a pair over two mono takes");
                    w.rebuild();
                    expect (PatchPage::linkRefusal (w.engine(), 1, true).isEmpty(), PatchPage::linkRefusal (w.engine(), 1, true));
                    expect (w.main.setStereoLink (1, false), "a pair over two mono takes could not be unlinked: " + w.status());
                    expect (! w.track (1).isStereo.load());
                }
            }

            beginTest ("Strips added after the takes, with no audio, still link and unlink");
            {
                Window w (2);
                w.main.condemnAllStrips();
                w.engine().setStripCount (4);
                w.rebuild();
                expect (PatchPage::linkRefusal (w.engine(), 2, false).isEmpty(), PatchPage::linkRefusal (w.engine(), 2, false));
                expect (w.main.setStereoLink (2, true), "a strip with no audio could not be linked: " + w.status());
                expect (w.track (2).isStereo.load());
                w.rebuild();
                expect (w.main.setStereoLink (2, false), "a pair with no audio could not be unlinked: " + w.status());
                expect (! w.track (2).isStereo.load());
            }

            beginTest ("Undo never unlinks a pair recorded as stereo, and says it kept the link");
            {
                Window w (3, 200, true);   // a stereo take on two unlinked strips
                w.main.undoManager.clearUndoHistory();
                const auto before = w.main.beginMixerUndo();
                expect (w.main.setStereoLink (0, true), "setup: the stereo take's halves could not be linked: " + w.status());
                w.main.commitMixerUndo ("Link stereo pair", before);
                w.rebuild();
                w.main.statusLabel.setText ({}, juce::dontSendNotification);

                expect (w.main.undoManager.undo(), "setup: nothing to undo");
                expect (w.track (0).isStereo.load(),
                        "undo unlinked a pair recorded as stereo: RECORD would refuse the next continue");
                expect (w.status().contains ("kept"), "undo kept the link without saying so: " + w.status());
            }

            beginTest ("The MIXER's R pressed during a take says why it did not change, as EDIT's does");
            {
                Window w (2);
                w.arm ({ 0, 1 });
                expect (w.roll(), "setup: the take did not start");
                expect (! w.main.strips.empty(), "setup: no MIXER strips");
                if (! w.main.strips.empty())
                {
                    auto& strip = *w.main.strips[0];
                    w.main.statusLabel.setText ({}, juce::dontSendNotification);
                    strip.armButton.setToggleState (false, juce::dontSendNotification);   // the press
                    strip.armButton.onClick();
                    expect (w.track (0).armed.load(), "an arm changed during the take");
                    expect (strip.armButton.getToggleState(), "the R did not snap back");
                    expect (w.status().contains ("Stop recording before changing record arms"),
                            "the R snapped back without saying why: " + w.status());
                }
                w.main.onStopClicked();
                w.main.onStopClicked();
                expect (w.stopped());
            }
        }

        static juce::TabbedComponent* tabsOf (juce::Component& root)
        {
            if (auto* t = dynamic_cast<juce::TabbedComponent*> (&root)) return t;
            for (auto* child : root.getChildren())
                if (auto* found = tabsOf (*child)) return found;
            return nullptr;
        }

        // ── MIX-04 ──────────────────────────────────────────────────────

        void clipPipAgreesInEveryView()
        {
            beginTest ("A clip cleared on one meter clears the pip on every meter of the strip");
            {
                TrackState ts;
                LedMeter mixer (ts), bridge (ts), edit (ts);
                for (auto* m : { &mixer, &bridge, &edit }) m->setBounds (0, 0, 30, 200);
                ts.clipped.store (true);
                ts.clipCount.store (2);
                for (auto* m : { &mixer, &bridge, &edit }) m->timerCallback();
                expect (mixer.showClip && bridge.showClip && edit.showClip, "setup: the clip did not light every meter");

                bridge.mouseDown (leftClickOn (bridge));   // cleared on the meterbridge
                for (auto* m : { &mixer, &bridge, &edit }) m->timerCallback();
                expect (! mixer.showClip, "the MIXER still shows a clip the meterbridge cleared");
                expect (! edit.showClip, "EDIT still shows a clip the meterbridge cleared");

                ts.clipped.store (true);   // a new clip lights them all again
                for (auto* m : { &mixer, &bridge, &edit }) m->timerCallback();
                expect (mixer.showClip && bridge.showClip && edit.showClip, "a new clip did not light every meter");
                for (auto* m : { &mixer, &bridge, &edit }) m->detach();
            }

            beginTest ("A stereo strip's clip, cleared in one view, clears in the others");
            {
                TrackState left, right;
                LedMeter mixer (left), bridge (left);
                for (auto* m : { &mixer, &bridge }) { m->setStereoPartner (&right); m->setBounds (0, 0, 30, 200); }
                right.clipped.store (true);
                for (auto* m : { &mixer, &bridge }) m->timerCallback();
                expect (mixer.showClip && bridge.showClip, "setup: R's clip did not light the pair's meters");
                mixer.mouseDown (leftClickOn (mixer));
                bridge.timerCallback();
                expect (! bridge.showClip, "the meterbridge still shows the pair's cleared clip");
                for (auto* m : { &mixer, &bridge }) m->detach();
            }
        }

        // ── MIX-06 ──────────────────────────────────────────────────────

        void stripHearsEachClickOnce()
        {
            beginTest ("A Shift- or Cmd-click on a strip's own area toggles its selection once");
            {
                dismissMenusAndModals();
                TrackState ts;
                ChannelStrip strip (0, ts);
                strip.setBounds (100, 100, 120, 600);
                OnScreen shown (strip);
                expect (strip.getPeer() != nullptr, "setup: the strip has no window");
                const auto at = ownArea (strip);
                expect (at.x >= 0, "setup: no bare area on the strip");
                expect (strip.contains (at.toFloat()), "setup: the strip's window is not under the point");

                std::vector<bool> toggles;
                strip.onToggleSelection = [&toggles] (bool additive) { toggles.push_back (additive); };
                for (const auto key : { shiftKey(), commandKey() })
                {
                    toggles.clear();
                    click (strip, at, leftButton(), key);
                    expectEquals ((int) toggles.size(), 1, "one click toggled the selection this many times");
                }
                toggles.clear();
                click (strip, at, leftButton());
                expectEquals ((int) toggles.size(), 1, "a plain click selected the strip this many times");
            }

            beginTest ("A right-click on a strip opens one menu, on its own area or on a control");
            {
                dismissMenusAndModals();
                TrackState ts;
                ChannelStrip strip (0, ts);
                strip.setBounds (100, 100, 120, 600);
                OnScreen shown (strip);
                const auto at = ownArea (strip);

                const int before = desktopWindows();
                click (strip, at, rightButton());
                expectEquals (desktopWindows() - before, 1, "a right-click on the strip opened this many menus");
                dismissMenusAndModals();

                // On a control: the fader still hands the press to the strip's menu.
                auto* fader = firstChild<juce::Slider> (strip, [] (juce::Slider& sl)
                { return sl.getSliderStyle() == juce::Slider::LinearVertical; });
                expect (fader != nullptr, "setup: no fader on the strip");
                if (fader == nullptr) return;
                const auto onFader = strip.getLocalPoint (fader, fader->getLocalBounds().getCentre());
                expect (strip.getComponentAt (onFader) != &strip, "setup: the fader is not under the point");
                const int beforeFader = desktopWindows();
                click (strip, onFader, rightButton());
                expectEquals (desktopWindows() - beforeFader, 1, "a right-click on the fader opened this many menus");
                dismissMenusAndModals();
            }
        }

        // ── DLG-01 ──────────────────────────────────────────────────────

        void setlistBarOpensOneMenu()
        {
            beginTest ("A right-click on the setlist bar opens one menu, and one pick acts once");
            {
                dismissMenusAndModals();
                SetlistBar bar;
                // Inside the display, whatever its size: CI's virtual display is
                // narrower than 1500 px, and a point past its edge is no window's.
                const auto display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
                const auto area = display != nullptr ? display->userArea : juce::Rectangle<int> (0, 0, 1024, 768);
                bar.setBounds (area.getX() + 20, area.getY() + 60, juce::jmin (1400, area.getWidth() - 40), 40);
                SetlistBar::Cue a, b, c;
                a.name = "Song 1"; b.name = "Song 2"; c.name = "Song 3";
                bar.setCues ({ a, b, c }, 0);
                int renames = 0, deletes = 0, moves = 0;
                bar.onRenameCue = [&renames] { ++renames; };
                bar.onDeleteCue = [&deletes] { ++deletes; };
                bar.onMoveCue = [&moves] (int) { ++moves; };
                OnScreen shown (bar);
                expect (bar.getPeer() != nullptr, "setup: the bar has no window");
                const auto at = ownArea (bar);
                expect (at.x >= 0, "setup: no bare area on the bar");
                expect (bar.contains (at.toFloat()), "setup: the bar's window is not under the point "
                                                     + at.toString() + " (bar " + bar.getScreenBounds().toString()
                                                     + ", display " + area.toString() + ")");

                const int before = desktopWindows();
                click (bar, at, rightButton());
                const int opened = desktopWindows() - before;
                expectEquals (opened, 1, "a right-click on the setlist bar opened this many menus");

                // Pick Delete cue (the second item) from the menu on top.
                if (opened > 0)
                    if (auto* menu = juce::Desktop::getInstance().getComponent (desktopWindows() - 1))
                    {
                        menu->keyPressed (juce::KeyPress (juce::KeyPress::downKey));
                        menu->keyPressed (juce::KeyPress (juce::KeyPress::downKey));
                        menu->keyPressed (juce::KeyPress (juce::KeyPress::returnKey));
                    }
                pumpUntil ([&deletes] { return deletes > 0; }, 2000);
                expectEquals (deletes, 1, "the pick did not delete exactly one cue");
                expect (! juce::PopupMenu::dismissAllActiveMenus(), "a second copy of the menu is still open for the same pick");
                pumpFor (50);
                expectEquals (deletes, 1);
                expectEquals (renames + moves, 0);

                // A right-click on a control still opens the bar's menu, once.
                auto* update = firstChild<juce::TextButton> (bar, [] (juce::TextButton& b) { return b.getButtonText() == "Update"; });
                expect (update != nullptr, "setup: no Update button on the bar");
                if (update == nullptr) return;
                const auto onUpdate = bar.getLocalPoint (update, update->getLocalBounds().getCentre());
                const int beforeButton = desktopWindows();
                click (bar, onUpdate, rightButton());
                expectEquals (desktopWindows() - beforeButton, 1, "a right-click on Update opened this many menus");
                dismissMenusAndModals();
            }
        }
    };

    static Fix20261205MixerTests fix20261205MixerTests;
}
