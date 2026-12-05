// The 2026-12-05 EDIT fixes: a crossfade dot that faded a grouped strip's whole
// clip, lanes that kept drawing the old arrangement after undo or a group edit,
// group members whose clips don't line up being moved, trimmed or deleted
// whole, header controls that went dead during a take, a Consolidate refused by
// a lock that blamed the disk, a pasted clip's waveform left stale by a take,
// and the session end hidden under the vertical scrollbar. Driven through the
// real rows, page and main window, headlessly.

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include "../Audio/AudioEngine.h"
#include "../Audio/ClipModel.h"
#include "../UI/EditPage.h"
#include "../UI/EditTimeline.h"
#include "../UI/EditTrackRow.h"
#include "../UI/LedMeter.h"
#include "../UI/MainComponent.h"
#include "../UI/PatchPage.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>
#include <vector>
#include <CoreFoundation/CoreFoundation.h>

namespace zynforge
{
    class Fix20261205EditTests final : public juce::UnitTest
    {
    public:
        Fix20261205EditTests() : juce::UnitTest ("Fixes 2026-12-05 edit", "zynforge") {}

        static constexpr int kRate = 48000;
        using Row = EditPage::TrackRow;

        static bool pumpUntil (const std::function<bool()>& predicate, int timeoutMs = 3000)
        {
            const auto end = juce::Time::getMillisecondCounterHiRes() + timeoutMs;
            while (! predicate() && juce::Time::getMillisecondCounterHiRes() < end)
                CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.005, true);
            return predicate();
        }

        static juce::File tempDir (const juce::String& tag)
        {
            return juce::File::getSpecialLocation (juce::File::tempDirectory)
                .getChildFile ("zf-fix1205-" + tag + "-" + juce::Uuid().toString());
        }

        static bool writeWav (const juce::File& file, int samples)
        {
            file.getParentDirectory().createDirectory();
            file.deleteFile();
            juce::WavAudioFormat format;
            std::unique_ptr<juce::OutputStream> os (file.createOutputStream().release());
            if (os == nullptr) return false;
            auto writer = format.createWriterFor (os, juce::AudioFormatWriterOptions{}
                                                          .withSampleRate ((double) kRate)
                                                          .withNumChannels (1)
                                                          .withBitsPerSample (24));
            if (writer == nullptr) return false;
            juce::AudioBuffer<float> audio (1, samples);
            for (int i = 0; i < samples; ++i)
                audio.setSample (0, i, 0.8f * std::sin ((float) i * 0.05f));
            return writer->writeFromAudioSampleBuffer (audio, 0, samples);
        }

        static juce::File takeIn (const juce::File& dir, int n)
        {
            return dir.getChildFile ("Audio Files/Track_" + juce::String::formatted ("%02d.wav", n));
        }

        static void writeTakes (const juce::File& dir, const std::vector<int>& lengths)
        {
            dir.getChildFile ("Audio Files").createDirectory();
            for (size_t i = 0; i < lengths.size(); ++i)
                if (lengths[i] > 0) writeWav (takeIn (dir, (int) i + 1), lengths[i]);
        }

        // A session in a test-mode engine, shown on a bare EDIT page whose
        // status line the test reads.
        struct Session
        {
            juce::File               dir = tempDir ("page");
            AudioEngine              engine;
            int                      strips;
            std::unique_ptr<EditPage> page;
            juce::String             said;

            Session (int n, std::vector<int> lengths, int pageH = 500) : strips (n)
            {
                engine.clearAllStripOverrides();
                engine.prepareForTests ((double) kRate, 512);
                engine.setStripCount (strips);
                writeTakes (dir, lengths);
                engine.setActiveSessionDir (dir);
                engine.claimMixerFor (dir);
                engine.loadSession (dir);
                engine.setStripCount (strips);
                page = std::make_unique<EditPage> (engine);
                page->onStatus = [this] (const juce::String& text) { said = text; };
                page->setBounds (0, 0, 1400, pageH);
                page->refresh();
            }
            ~Session()
            {
                page = nullptr;
                engine.clearAllStripOverrides();
                dir.deleteRecursively();
            }
            std::vector<Clip>& clips (int track) { return engine.clipsFor (track); }
            void group (std::initializer_list<int> tracks)
            {
                for (int t : tracks) engine.setTrackEditGroup (t, 0);
            }
        };

        // The same over a real main window, for the commands it owns.
        struct Show
        {
            juce::File    dir = tempDir ("main");
            MainComponent main;
            AudioEngine&  engine { main.engine };

            Show (int strips, std::vector<int> lengths)
            {
                engine.clearAllStripOverrides();
                engine.prepareForTests ((double) kRate, 512);
                engine.setStripCount (strips);
                writeTakes (dir, lengths);
                engine.setActiveSessionDir (dir);
                engine.claimMixerFor (dir);
                engine.loadSession (dir);
                engine.setStripCount (strips);
                main.currentView = MainComponent::View::Edit;
                main.confirmForTests = [] (std::function<void()> confirm) { confirm(); };
                page().setVisible (true);
                page().setBounds (0, 0, 1400, 500);
                page().refresh();
            }
            ~Show()
            {
                if (engine.isRecording()) engine.stopRecording();
                main.confirmForTests = nullptr;
                engine.clearAllStripOverrides();
                dir.deleteRecursively();
            }
            EditPage& page() { return *main.editPage; }
            std::vector<Clip>& clips (int track) { return engine.clipsFor (track); }
            juce::String status() const { return main.statusLabel.getText(); }
        };

        static juce::MouseEvent mouseAt (juce::Component& c, juce::Point<int> p, juce::Point<int> down, bool dragged)
        {
            const auto now = juce::Time::getCurrentTime();
            return { juce::Desktop::getInstance().getMainMouseSource(), p.toFloat(),
                     juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier),
                     juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                     juce::MouseInputSource::defaultRotation, juce::MouseInputSource::defaultTiltX,
                     juce::MouseInputSource::defaultTiltY, &c, &c, now, down.toFloat(), now, 1, dragged };
        }

        // Press at `from`, move one pixel at a time to `to`, release there.
        // `afterPress` runs between the press and the first move.
        static void dragByPixels (juce::Component& c, juce::Point<int> from, juce::Point<int> to,
                                  const std::function<void()>& afterPress = {})
        {
            c.mouseDown (mouseAt (c, from, from, false));
            if (afterPress) afterPress();
            const int steps = juce::jmax (std::abs (to.x - from.x), std::abs (to.y - from.y));
            for (int s = 1; s <= steps; ++s)
                c.mouseDrag (mouseAt (c, from + (to - from) * s / steps, from, true));
            c.mouseUp (mouseAt (c, to, from, steps > 0));
        }

        static std::vector<Row*> rowsOf (EditPage& page)
        {
            std::vector<Row*> rows;
            std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
            {
                for (auto* child : c.getChildren())
                {
                    if (auto* row = dynamic_cast<Row*> (child)) rows.push_back (row);
                    walk (*child);
                }
            };
            walk (page);
            std::sort (rows.begin(), rows.end(), [] (auto* a, auto* b) { return a->getY() < b->getY(); });
            return rows;
        }

        // Where `sample` lies on a row's lane, as the lane maps it.
        static int laneXOf (Row& row, juce::int64 sample, juce::int64 total)
        {
            const int laneW = row.getWidth() - row.getHeaderWidth() - 2 * brand::space::xs;
            return row.getHeaderWidth() + brand::space::xs + (int) ((double) sample / (double) total * laneW);
        }

        // Counts every repaint that reaches the component it is attached to.
        struct RepaintRecorder final : public juce::CachedComponentImage
        {
            explicit RepaintRecorder (std::atomic<int>& count) : repaints (count) {}
            void paint (juce::Graphics&) override {}
            bool invalidateAll() override { ++repaints; return true; }
            bool invalidate (const juce::Rectangle<int>& area) override
            {
                if (! area.isEmpty()) ++repaints;
                return true;
            }
            void releaseResources() override {}
            std::atomic<int>& repaints;
        };

        void runTest() override
        {
            AudioEngine::setTestModeSkipAudioInit (true);
            MainComponent::s_testConstruct = true;
            const juce::ScopeGuard restore { []
            {
                AudioEngine::setTestModeSkipAudioInit (false);
                MainComponent::s_testConstruct = false;
            } };

            crossfadeSkipsPeersWithNoCrossfade();   // EDIT-01
            everyLaneRedrawsAfterAnEdit();          // EDIT-02
            groupPeersFollowOnlyLinedUpClips();     // EDIT-03
            headerControlsStayLiveInATake();        // EDIT-04
            consolidateSaysTheClipIsLocked();       // EDIT-05
            pastedClipRedrawsAfterATake();          // EDIT-06
            fitZoomFitsBesideTheScrollbar();        // EDIT-07
        }

        // ── EDIT-01 ──────────────────────────────────────────────────────────
        // Track 0 split at 0.5 s with its second half slid 0.1 s left: the two
        // overlap on [19200, 24000), and the X's dot sits in the middle of it.
        static void makeCrossfadeOn (AudioEngine& engine, int track)
        {
            engine.splitTrackAtSample (track, 24000);
            engine.editClip (track, 1, AudioEngine::ClipEdit::Move, -4800);
        }

        static juce::Point<int> crossfadeDot (Row& row, AudioEngine& engine)
        {
            const auto total = engine.getPlayer().getTotalLengthSamples();
            return { (laneXOf (row, 19200, total) + laneXOf (row, 24000, total)) / 2, row.getHeight() / 2 };
        }

        void crossfadeSkipsPeersWithNoCrossfade()
        {
            beginTest ("EDIT-01: the crossfade dot leaves a grouped strip with one long clip alone, and says so");
            {
                Session s (2, { kRate, kRate });
                s.group ({ 0, 1 });
                makeCrossfadeOn (s.engine, 0);
                expectEquals ((int) s.clips (1).size(), 1, "setup: the snare has one long clip");
                auto rows = rowsOf (*s.page);
                expectEquals ((int) rows.size(), 2, "setup: two rows");
                if (rows.size() != 2) return;
                const auto dot = crossfadeDot (*rows[0], s.engine);
                dragByPixels (*rows[0], dot, dot + juce::Point<int> (25, 0));
                expectEquals (s.clips (0)[0].fadeOutSamples, (juce::int64) 4800, "the dragged strip got no crossfade");
                expectEquals (s.clips (0)[1].fadeInSamples, (juce::int64) 4800, "the dragged strip got no crossfade");
                expectEquals (s.clips (1)[0].fadeOutSamples, (juce::int64) 0,
                              "the grouped strip's whole clip got a fade-out to silence");
                expectEquals (s.clips (1)[0].fadeInSamples, (juce::int64) 0, "the grouped strip's clip got a fade-in");
                expect (s.said.contains ("1 grouped strip skipped"), "the status line did not say a strip was skipped: " + s.said);
            }

            beginTest ("EDIT-01: the crossfade dot leaves a drifted stereo half alone");
            {
                Session s (2, { kRate, kRate });
                s.engine.setTrackStereo (0, true);
                s.page->refresh();               // the pair is one row
                makeCrossfadeOn (s.engine, 0);   // L only: R keeps one clip
                expectEquals ((int) s.clips (1).size(), 1, "setup: R has drifted");
                auto rows = rowsOf (*s.page);
                expectEquals ((int) rows.size(), 1, "setup: one stereo row");
                if (rows.size() != 1) return;
                const auto dot = crossfadeDot (*rows[0], s.engine);
                dragByPixels (*rows[0], dot, dot + juce::Point<int> (25, 0));
                expectEquals (s.clips (0)[0].fadeOutSamples, (juce::int64) 4800, "L got no crossfade");
                expectEquals (s.clips (1)[0].fadeOutSamples, (juce::int64) 0, "R's whole clip got a fade-out to silence");
            }

            beginTest ("EDIT-01: a grouped strip with the same crossfade still takes it");
            {
                Session s (2, { kRate, kRate });
                s.group ({ 0, 1 });
                makeCrossfadeOn (s.engine, 0);
                makeCrossfadeOn (s.engine, 1);
                auto rows = rowsOf (*s.page);
                if (rows.size() != 2) { expect (false, "setup: two rows"); return; }
                const auto dot = crossfadeDot (*rows[0], s.engine);
                dragByPixels (*rows[0], dot, dot + juce::Point<int> (25, 0));
                for (int t : { 0, 1 })
                {
                    expectEquals (s.clips (t)[0].fadeOutSamples, (juce::int64) 4800, "strip " + juce::String (t));
                    expectEquals (s.clips (t)[1].fadeInSamples, (juce::int64) 4800, "strip " + juce::String (t));
                }
                expect (! s.said.contains ("skipped"), "a lined-up group said a strip was skipped: " + s.said);
            }
        }

        // ── EDIT-02 ──────────────────────────────────────────────────────────
        void everyLaneRedrawsAfterAnEdit()
        {
            beginTest ("EDIT-02: a drag on a grouped strip redraws its peers' rows, and undo and redo redraw every lane");
            Show s (2, { kRate, kRate });
            s.engine.setTrackEditGroup (0, 0);
            s.engine.setTrackEditGroup (1, 0);
            auto rows = rowsOf (s.page());
            expectEquals ((int) rows.size(), 2, "setup: two rows");
            if (rows.size() != 2) return;
            std::atomic<int> r0 { 0 }, r1 { 0 };
            rows[0]->setCachedComponentImage (new RepaintRecorder (r0));
            rows[1]->setCachedComponentImage (new RepaintRecorder (r1));
            const auto reset = [&] { r0 = 0; r1 = 0; };

            auto& row = *rows[0];
            const auto total = s.engine.getPlayer().getTotalLengthSamples();
            const juce::Point<int> body (laneXOf (row, total / 2, total), row.getHeight() / 2 - 8);
            dragByPixels (row, body, body + juce::Point<int> (40, 0), reset);
            expect (s.clips (1)[0].timelineStartSamples > 0, "setup: the grouped strip's clip moved");
            expect (r1.load() > 0, "the peer's row never redrew while its clip moved");

            s.page().clearSelectedClip();
            reset();
            s.main.editUndo();
            expectEquals (s.clips (1)[0].timelineStartSamples, (juce::int64) 0, "setup: undo put the clip back");
            expect (r0.load() > 0 && r1.load() > 0, "a lane kept drawing the edit undo took back");

            reset();
            s.main.editRedo();
            expect (s.clips (1)[0].timelineStartSamples > 0, "setup: redo moved the clip again");
            expect (r0.load() > 0 && r1.load() > 0, "a lane kept drawing the arrangement before redo");

            reset();
            row.applyClipMenuChoice (0, 400);   // Mute clip
            expect (s.clips (1)[0].muted, "setup: the group's clips muted");
            expect (r1.load() > 0, "the peer's row never redrew its muted clip");

            rows[0]->setCachedComponentImage (nullptr);
            rows[1]->setCachedComponentImage (nullptr);
        }

        // ── EDIT-03 ──────────────────────────────────────────────────────────
        // Kick (0) and tom (2) split at 0.5 s; snare (1) one long clip; one group.
        void groupPeersFollowOnlyLinedUpClips()
        {
            const auto setUp = [] (AudioEngine& engine)
            {
                for (int t : { 0, 1, 2 }) engine.setTrackEditGroup (t, 0);
                engine.splitTrackAtSample (0, 24000);
                engine.splitTrackAtSample (2, 24000);
            };
            const auto snareUntouched = [this] (const std::vector<Clip>& snare, const juce::String& what)
            {
                expectEquals ((int) snare.size(), 1, what + ": the snare's clip was split or deleted");
                if (snare.size() != 1) return;
                expectEquals (snare[0].timelineStartSamples, (juce::int64) 0, what + ": the snare's whole clip moved");
                expectEquals (snare[0].fileStartSamples, (juce::int64) 0, what + ": the snare's clip was trimmed");
                expectEquals (snare[0].fileLengthSamples, (juce::int64) kRate, what + ": the snare's clip was trimmed");
            };

            beginTest ("EDIT-03: a move reaches the grouped strips that line up and leaves the rest alone");
            {
                Session s (3, { kRate, kRate, kRate });
                setUp (s.engine);
                auto rows = rowsOf (*s.page);
                if (rows.size() != 3) { expect (false, "setup: three rows"); return; }
                auto& row = *rows[0];
                const juce::Point<int> body (laneXOf (row, 36000, kRate), row.getHeight() / 2 - 8);
                dragByPixels (row, body, body + juce::Point<int> (40, 0));
                const auto moved = s.clips (0)[1].timelineStartSamples;
                expect (moved > 24000, "setup: the kick's clip moved");
                expectEquals (s.clips (2)[1].timelineStartSamples, moved, "the lined-up tom did not follow");
                snareUntouched (s.clips (1), "move");
                expect (s.said.contains ("1 grouped strip skipped"), "the status line did not say a strip was skipped: " + s.said);
            }

            beginTest ("EDIT-03: a trim leaves a grouped strip that does not line up alone");
            {
                Session s (3, { kRate, kRate, kRate });
                setUp (s.engine);
                auto rows = rowsOf (*s.page);
                if (rows.size() != 3) { expect (false, "setup: three rows"); return; }
                auto& row = *rows[0];
                const juce::Point<int> edge (laneXOf (row, kRate, kRate) - 2, row.getHeight() / 2 - 8);
                dragByPixels (row, edge, edge + juce::Point<int> (-50, 0));
                const auto length = s.clips (0)[1].fileLengthSamples;
                expect (length < 24000, "setup: the kick's clip was trimmed");
                expectEquals (s.clips (2)[1].fileLengthSamples, length, "the lined-up tom was not trimmed with it");
                snareUntouched (s.clips (1), "trim");
            }

            beginTest ("EDIT-03: a clip-menu delete leaves a grouped strip that does not line up alone");
            {
                Session s (3, { kRate, kRate, kRate });
                setUp (s.engine);
                auto rows = rowsOf (*s.page);
                if (rows.size() != 3) { expect (false, "setup: three rows"); return; }
                rows[0]->applyClipMenuChoice (1, 411);   // Delete clip
                expectEquals ((int) s.clips (0).size(), 1, "setup: the kick's clip went");
                expectEquals ((int) s.clips (2).size(), 1, "the lined-up tom kept its clip");
                snareUntouched (s.clips (1), "menu delete");
                expect (s.said.contains ("1 grouped strip skipped"), "the status line did not say a strip was skipped: " + s.said);
            }

            beginTest ("EDIT-03: the Delete key leaves a grouped strip that does not line up alone, and says so");
            {
                Show s (3, { kRate, kRate, kRate });
                setUp (s.engine);
                s.page().setSelectedClip (0, 1);
                s.main.editDeleteSelectedClip();
                expectEquals ((int) s.clips (0).size(), 1, "setup: the kick's clip went");
                expectEquals ((int) s.clips (2).size(), 1, "the lined-up tom kept its clip");
                snareUntouched (s.clips (1), "Delete key");
                expect (s.status().contains ("1 grouped strip skipped"),
                        "the status line did not say a strip was skipped: " + s.status());
            }
        }

        // ── EDIT-04 ──────────────────────────────────────────────────────────
        static juce::Component* childWithTooltip (Row& row, const juce::String& prefix)
        {
            for (auto* child : row.getChildren())
                if (auto* tip = dynamic_cast<juce::SettableTooltipClient*> (child))
                    if (tip->getTooltip().startsWith (prefix)) return child;
            return nullptr;
        }

        void headerControlsStayLiveInATake()
        {
            beginTest ("EDIT-04: during a take the row's R, I, M, S, routing and meter take clicks, and R says why it can't change");
            Show s (2, { 0, kRate });
            s.engine.setTrackArmed (0, true);
            expect (s.engine.startRecording (s.dir), "setup: the take rolls: " + s.engine.getRecorder().getStartError());
            expect (pumpUntil ([&] { return s.page().isTimelineReadOnly(); }, 5000), "setup: the page saw the take");
            auto rows = rowsOf (s.page());
            expectEquals ((int) rows.size(), 2, "setup: two rows");
            if (rows.size() == 2)
            {
                auto& row = *rows[1];
                // The press lands on the control, or on a part of it that hands
                // the press on (a combo box's label).
                const auto hits = [&] (juce::Component* c)
                {
                    if (c == nullptr) return false;
                    const auto at = s.page().getLocalPoint (c, c->getLocalBounds().getCentre());
                    auto* under = s.page().getComponentAt (at);
                    return under == c || (under != nullptr && c->isParentOf (under));
                };
                auto* mute = childWithTooltip (row, "M --");
                auto* solo = childWithTooltip (row, "S --");
                auto* mon  = childWithTooltip (row, "I --");
                auto* arm  = childWithTooltip (row, "R --");
                LedMeter* meter = nullptr;
                juce::ComboBox* input = nullptr;
                for (auto* child : row.getChildren())
                {
                    if (auto* m = dynamic_cast<LedMeter*> (child)) meter = m;
                    if (auto* c = dynamic_cast<juce::ComboBox*> (child); c != nullptr && input == nullptr) input = c;
                }
                expect (mute != nullptr && solo != nullptr && mon != nullptr && arm != nullptr
                        && meter != nullptr && input != nullptr, "setup: the header controls");
                expect (hits (mute), "M takes no click during a take");
                expect (hits (solo), "S takes no click during a take");
                expect (hits (mon),  "I takes no click during a take");
                expect (hits (arm),  "R takes no click during a take");
                expect (hits (meter), "the meter's clip clear takes no click during a take");
                expect (hits (input), "the input box takes no click during a take");

                // The lane still passes clicks through: no clip edit starts.
                const juce::Point<int> lane (laneXOf (row, 24000, kRate), row.getHeight() / 2);
                const auto laneAt = s.page().getLocalPoint (&row, lane);
                auto* underLane = s.page().getComponentAt (laneAt);
                expect (underLane != &row && (underLane == nullptr || ! row.isParentOf (underLane)),
                        "the lane takes clicks during a take");

                if (auto* r = dynamic_cast<juce::Button*> (arm))
                {
                    r->setToggleState (true, juce::sendNotificationSync);
                    expect (! s.engine.getRecorder().getTrack (1).armed.load(), "an arm changed during a take");
                    expect (! r->getToggleState(), "R shows armed though the arm was refused");
                    expectEquals (s.status(), juce::String ("Stop recording before changing record arms"),
                                  "R refused silently");
                }
                if (input != nullptr)
                {
                    const int before = s.engine.getRecorder().getTrack (1).inputRouting.load();
                    input->setSelectedId (input->getSelectedId() == 3 ? 4 : 3, juce::sendNotificationSync);
                    expectEquals (s.engine.getRecorder().getTrack (1).inputRouting.load(), before,
                                  "the patch changed during a take");
                    expectEquals (s.status(), PatchPage::lockedForTake(), "the input box refused silently");
                }
                if (auto* m = dynamic_cast<juce::Button*> (mute))
                {
                    m->setToggleState (true, juce::sendNotificationSync);
                    expect (s.engine.getRecorder().getTrack (1).muted.load(), "M did not mute during a take");
                }
            }
            s.engine.stopRecording();
        }

        // ── EDIT-05 ──────────────────────────────────────────────────────────
        void consolidateSaysTheClipIsLocked()
        {
            beginTest ("EDIT-05: a Consolidate refused by a locked clip says the clip is locked");
            Show s (1, { kRate });
            s.engine.splitTrackAtSample (0, 24000);
            expect (s.engine.setClipLocked (0, 1, true), "setup: the clip locked");
            s.main.consolidateTracks ({ 0 }, 0, 30000);
            expect (s.status().containsIgnoreCase ("locked"), "the refusal did not name the lock: " + s.status());
            expect (! s.status().contains ("failed"), "a lock was reported as a failure: " + s.status());
            expectEquals ((int) s.clips (0).size(), 2, "the arrangement changed");
        }

        // ── EDIT-06 ──────────────────────────────────────────────────────────
        void pastedClipRedrawsAfterATake()
        {
            beginTest ("EDIT-06: a clip that plays another strip's file reloads its waveform after a take writes that file");
            Show s (2, { 0, kRate });
            const auto shared = takeIn (s.dir, 1);
            expect (s.engine.pasteClip (1, kRate, 0, 2400, 0, 0, 0.0f, "paste", shared) >= 0, "setup: the paste");
            auto rows = rowsOf (s.page());
            expectEquals ((int) rows.size(), 2, "setup: two rows");
            if (rows.size() != 2) return;
            // Let the page settle on the session first: until its saved-peaks
            // load is done the rows hold no files, and their files arriving
            // starts every own thumbnail afresh.
            expect (pumpUntil ([&] { return s.page().waveCacheIdleForTests() && rows[1]->getWaveformSecondsForTests() > 0.0; }, 5000),
                    "setup: the rows show the session");
            {
                juce::Image image (juce::Image::ARGB, rows[1]->getWidth(), rows[1]->getHeight(), true);
                juce::Graphics g (image);
                rows[1]->paint (g);
            }
            expect (rows[1]->getOwnThumbnailSecondsForTests (shared) == 0.0,
                    "setup: the pasted clip's own thumbnail, of a file not written yet: "
                    + juce::String (rows[1]->getOwnThumbnailSecondsForTests (shared)));

            s.engine.setTrackArmed (0, true);
            expect (s.engine.startRecording (s.dir), "setup: the take rolls: " + s.engine.getRecorder().getStartError());
            expect (pumpUntil ([&] { return s.page().isTimelineReadOnly(); }, 5000), "setup: the page saw the take");
            auto& recorder = s.engine.getRecorder();
            std::vector<float> audio (256, 0.5f);
            const float* input[] { audio.data(), audio.data() };
            for (int b = 0; b < 20; ++b) recorder.processBlock (input, 2, 256);
            s.engine.stopRecording();
            expect (shared.existsAsFile(), "setup: the take wrote the file the pasted clip plays");
            rows = rowsOf (s.page());
            if (rows.size() != 2) { expect (false, "setup: two rows after the take"); return; }
            expect (pumpUntil ([&] { return rows[0]->getWaveformReloadsForTests() > 0; }, 5000),
                    "setup: the captured row rescanned");
            expect (pumpUntil ([&] { return rows[1]->getOwnThumbnailSecondsForTests (shared) > 0.0; }, 5000),
                    "the pasted clip still draws the file as it was before the take: "
                    + juce::String (rows[1]->getOwnThumbnailSecondsForTests (shared))
                    + " s, own thumbnails " + juce::String (rows[1]->getOwnThumbnailCountForTests()));
        }

        // ── EDIT-07 ──────────────────────────────────────────────────────────
        void fitZoomFitsBesideTheScrollbar()
        {
            beginTest ("EDIT-07: at fit zoom the lanes end inside the view, beside the vertical scrollbar");
            Session s (12, std::vector<int> (12, kRate), 300);
            juce::Viewport* viewport = nullptr;
            for (auto* child : s.page->getChildren())
                if (auto* v = dynamic_cast<juce::Viewport*> (child)) viewport = v;
            expect (viewport != nullptr && viewport->getViewedComponent() != nullptr, "setup: the row viewport");
            if (viewport == nullptr || viewport->getViewedComponent() == nullptr) return;
            expect (viewport->getVerticalScrollBar().isVisible(), "setup: enough rows for the vertical scrollbar");
            expectEquals (viewport->getViewedComponent()->getWidth(), viewport->getMaximumVisibleWidth(),
                          "the lanes run on under the vertical scrollbar");
        }
    };

    static Fix20261205EditTests fix20261205EditTests;
}
