// Session fixes from the 2026-12-04 audit. The backup and mirror drives belong
// to the session they were picked in (the rework of fcb4129, owner 2026-12-05):
// drives picked with no session open are the next session's, and every way a
// new session folder is made clears the others. Backup & Mirror Drives opens
// once and never writes back drives that changed behind it. BACKUP ! belongs
// to the take, session and drive it failed on. Open and New Session wait for a
// running save; a Save As question no longer holds the session slot against a
// take or a Quit; a FLAC take a crash left with no length is counted and opens
// without being decoded whole; File > New Session stays up when refused; a
// read-only mirror is refused when picked; "backup off" names the mirrors.

#include "../UI/MainComponent.h"
#include "../UI/NewSessionDialog.h"
#include "../UI/BackupMirrorDialog.h"
#include "../Audio/CheckedAudioReader.h"
#include "../Audio/DisplayText.h"
#include "../Audio/SettingsFile.h"
#include "SilentAudioDevice.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <CoreFoundation/CoreFoundation.h>

namespace zynforge
{
class Fix20261205SessionTests final : public juce::UnitTest
{
public:
    Fix20261205SessionTests() : UnitTest ("Fixes 2026-12-05 session", "zynforge") {}

    // The settings key that says whose drives these are, and its value for
    // drives picked with no session open. Spelled out: the tests ran red first.
    static constexpr const char* kOwnerKey = "copyDrivesOwner";
    static constexpr const char* kForNext  = "next session";
    static constexpr const char* kClearedNote = "backup and mirror drives cleared -- pick this show's drives";

    struct Folder
    {
        juce::File dir;
        explicit Folder (const juce::String& name = "Show", bool audioFolder = true,
                         const juce::File& root = juce::File::getSpecialLocation (juce::File::tempDirectory))
            : dir (root.getChildFile ("zf-fix1205-session-" + juce::Uuid().toString()).getChildFile (name))
        {
            dir.createDirectory();
            if (audioFolder) dir.getChildFile ("Audio Files").createDirectory();
        }
        ~Folder()
        {
            dir.setReadOnly (false, true);
            dir.getParentDirectory().deleteRecursively();
        }
        juce::File project() const { return dir.getChildFile (dir.getFileName() + ".zfproj"); }
        juce::File audio (const juce::String& name) const { return dir.getChildFile ("Audio Files").getChildFile (name); }
        juce::File track (int index = 1, const juce::String& ext = "wav") const
        { return audio (juce::String::formatted ("Track_%02d.", index) + ext); }
    };

    static void writeSavedShow (const Folder& f, int strips = 1)
    {
        juce::Array<juce::var> list;
        for (int i = 0; i < strips; ++i)
        {
            auto* o = new juce::DynamicObject();
            o->setProperty ("index", i);
            o->setProperty ("uid", "strip-" + juce::String (i));
            o->setProperty ("name", "Saved " + juce::String (i + 1));
            list.add (juce::var (o));
        }
        auto* root = new juce::DynamicObject();
        root->setProperty ("formatVersion", 2);
        root->setProperty ("trackCount", strips);
        root->setProperty ("strips", list);
        f.dir.getChildFile ("session_mix.json").replaceWithText (juce::JSON::toString (juce::var (root), true));
        f.project().replaceWithText (R"({"zynforgeSession":true,"setlist":[],"playlists":[]})");
        f.dir.getChildFile ("session_settings.json").replaceWithText (R"({"captureFormat":1,"preRollSeconds":0,"sampleRate":48000.0})");
    }

    static bool writeAudio (const juce::File& file, int frames = 4800)
    {
        file.getParentDirectory().createDirectory();
        juce::WavAudioFormat format;
        std::unique_ptr<juce::AudioFormatWriter> writer (format.createWriterFor (
            file.createOutputStream().release(), 48000.0, 1, 24, {}, 0));
        if (! writer) return false;
        juce::AudioBuffer<float> audio (1, frames);
        juce::FloatVectorOperations::fill (audio.getWritePointer (0), 0.25f, frames);
        return writer->writeFromAudioSampleBuffer (audio, 0, frames);
    }

    // A FLAC take as a crash leaves it: whole frames, and STREAMINFO's length 0.
    // Returns the samples its frames hold.
    static juce::int64 writeCrashedFlac (const juce::File& file, int frames = 48000 * 3)
    {
        file.getParentDirectory().createDirectory();
        {
            auto stream = file.createOutputStream();
            std::unique_ptr<juce::AudioFormatWriter> writer (
                juce::FlacAudioFormat().createWriterFor (stream.get(), 48000.0, 1, 24, {}, 5));
            if (writer == nullptr) return -1;
            stream.release();
            juce::AudioBuffer<float> audio (1, frames);
            for (int i = 0; i < frames; ++i) audio.setSample (0, i, 0.5f * std::sin ((float) i * 0.01f));
            if (! writer->writeFromAudioSampleBuffer (audio, 0, frames)) return -1;
        }
        juce::MemoryBlock bytes;
        if (! file.loadFileAsData (bytes) || bytes.getSize() < 42) return -1;
        auto* data = static_cast<juce::uint8*> (bytes.getData());
        data[21] = (juce::uint8) (data[21] & 0xf0);
        for (int b : { 22, 23, 24, 25 }) data[b] = 0;
        return file.replaceWithData (bytes.getData(), bytes.getSize()) ? (juce::int64) frames : -1;
    }

    static juce::int64 storedFlacLength (const juce::uint8* head)
    {
        return ((juce::int64) (head[21] & 0x0f) << 32) | ((juce::int64) head[22] << 24)
             | ((juce::int64) head[23] << 16) | ((juce::int64) head[24] << 8) | (juce::int64) head[25];
    }

    static bool pumpUntil (const std::function<bool()>& ready, int timeoutMs = 20000)
    {
        const auto deadline = juce::Time::getMillisecondCounterHiRes() + timeoutMs;
        while (! ready() && juce::Time::getMillisecondCounterHiRes() < deadline)
            CFRunLoopRunInMode (kCFRunLoopDefaultMode, 0.01, true);
        return ready();
    }

    static int modalCount() { return juce::ModalComponentManager::getInstance()->getNumModalComponents(); }

    static void dismissModals()
    {
        while (auto* modal = juce::Component::getCurrentlyModalComponent())
            modal->exitModalState (0);
        pumpUntil ([] { return modalCount() == 0; }, 3000);
    }

    static void walk (juce::Component& c, const std::function<void (juce::Component&)>& fn)
    {
        for (int i = 0; i < c.getNumChildComponents(); ++i)
        {
            auto* child = c.getChildComponent (i);
            fn (*child);
            walk (*child, fn);
        }
    }

    template <typename Type>
    static Type* findIn (juce::Component& root, const std::function<bool (Type&)>& match = {})
    {
        Type* found = nullptr;
        walk (root, [&] (juce::Component& c)
        {
            if (found != nullptr) return;
            if (auto* t = dynamic_cast<Type*> (&c); t != nullptr && (! match || match (*t))) found = t;
        });
        return found;
    }

    static backupdlg::Content* openBackupDialog()
    {
        auto* window = dynamic_cast<juce::DialogWindow*> (juce::Component::getCurrentlyModalComponent());
        return window != nullptr ? dynamic_cast<backupdlg::Content*> (window->getContentComponent()) : nullptr;
    }

    // One setting for the length of a test, then as it was.
    struct Setting
    {
        juce::PropertiesFile* props;
        juce::String key, previous;
        Setting (MainComponent& main, const juce::String& k, const juce::String& value)
            : props (main.engine.getAppProps()), key (k),
              previous (props != nullptr ? props->getValue (k) : juce::String())
        { set (value); }
        ~Setting() { set (previous); }
        void set (const juce::String& value)
        {
            updateSettings (props, [this, &value] (juce::PropertiesFile& p)
            { if (value.isEmpty()) p.removeValue (key); else p.setValue (key, value); });
        }
        juce::String now() const { return props != nullptr ? props->getValue (key) : juce::String(); }
    };

    struct Host
    {
        MainComponent main;
        Folder root { "Sessions", false };
        Folder backup { "Backup", false }, mirror { "Mirror", false };
        Setting sessionsRoot { main, "sessionsRoot", root.dir.getFullPathName() };
        Setting owner { main, kOwnerKey, {} };

        Host()
        {
            main.stopTimer();
            main.engine.prepareForTests (48000, 256);
        }
        explicit Host (const Folder& f) : Host()
        {
            main.openSessionFolder (f.dir);
        }
        ~Host()
        {
            dismissModals();
            main.continueFromDiskPromptForTests = nullptr;
            if (main.engine.isRecording()) main.stopActiveCaptureAsync (false);
            pumpUntil ([this] { return ! main.engine.isRecording() && ! main.captureMetadataPending
                                       && ! main.engine.isCaptureFinalizing() && ! main.sessionIoBusy.load(); }, 20000);
            main.engine.setBackupDirectory ({});
            (void) main.engine.setMirrors ({});
            main.engine.clearSessionState();
            main.engine.setStripCount (0);
            main.engine.clearAllStripOverrides();
        }
        void setDrives()
        {
            main.engine.setBackupDirectory (backup.dir);
            (void) main.engine.setMirrors ({ { mirror.dir, CaptureFormat::Wav24 } });
        }
        bool drivesKept() const
        {
            return main.engine.getBackupDirectory() == backup.dir && main.engine.getMirrors().size() == 1;
        }
        bool drivesCleared() const
        {
            return main.engine.getBackupDirectory() == juce::File() && main.engine.getMirrors().empty();
        }
        juce::String status() { return main.statusLabel.getText(); }
        NewSessionDialog::Result next (const juce::String& name = "Next Show") const
        {
            NewSessionDialog::Result r;
            r.name = name; r.location = root.dir; r.sampleRate = 48000.0;
            return r;
        }
        // Backup & Mirror Drives opened from the header, then Apply.
        bool applyDialog()
        {
            main.onBackupClicked();
            auto* content = openBackupDialog();
            if (content == nullptr) return false;
            content->applyBtn.onClick();
            return pumpUntil ([] { return modalCount() == 0; }, 3000);
        }
        bool settled() { return pumpUntil ([this] { return ! main.sessionIoBusy.load(); }, 20000); }
    };

    // ── fcb4129 rework: SES-01 ─────────────────────────────────────────
    void drivesPickedWithNoSessionOpen()
    {
        beginTest ("Drives applied with no session open are kept by the next New Session, which then owns them");
        {
            Host host;
            host.setDrives();
            expect (host.applyDialog(), "setup: Backup & Mirror Drives did not apply and close");
            expectEquals (host.owner.now(), juce::String (kForNext), "drives applied with no session open were not marked for the next one");
            const auto made = host.main.createSessionFolderStructure (host.next());
            expect (made.isDirectory(), host.main.sessionCreateFailureMessage());
            expect (host.drivesKept(), "New Session wiped the drives the engineer had just picked for it");
            expectEquals (host.owner.now(), made.getFullPathName(), "the new session does not own the drives it kept");
        }

        beginTest ("Drives applied while a session is open are cleared by New Session, and the status line says so");
        {
            Folder show; writeSavedShow (show); expect (writeAudio (show.track (1)));
            Host host (show);
            host.setDrives();
            expect (host.applyDialog(), "setup: Backup & Mirror Drives did not apply and close");
            expectEquals (host.owner.now(), show.dir.getFullPathName(), "the open session was not made the drives' owner");

            NewSessionDialog::ResultCallback answer;
            NewSessionDialog::launchForTests = [&answer] (NewSessionDialog::ResultCallback cb) { answer = std::move (cb); };
            host.main.launchNewSessionDialog();
            NewSessionDialog::launchForTests = nullptr;
            expect (answer != nullptr, "setup: New Session did not open");
            if (answer != nullptr) answer (host.next());
            expect (host.main.engine.getActiveSessionDir() != show.dir, "setup: no new session: " + host.status());
            expect (host.drivesCleared(), "the last session's drives went on into the new one");
            expect (host.status().contains (kClearedNote), "the status line does not say the drives were cleared: " + host.status());
        }

        beginTest ("Drives an older build saved, with no owner, count as the last session's and are cleared");
        {
            Host host;
            host.setDrives();
            host.owner.set ({});
            expect (host.main.createSessionFolderStructure (host.next()).isDirectory(), host.main.sessionCreateFailureMessage());
            expect (host.drivesCleared(), "drives with no owner were carried into a new session");
        }
    }

    // ── fcb4129 rework: SES-04 (the other ways a new session is made) ──
    void otherNewSessionRoutes()
    {
        const auto recordInto = [] (Host& host, const juce::File& dir)
        {
            host.main.engine.setStripCount (1);
            host.main.engine.prepareForTests (48000, 256);
            host.main.engine.setTrackArmed (0, true);
            MainComponent::RecordStartPlan plan;
            plan.dir = dir;
            plan.numTracks = 1;
            plan.armed = 1;
            host.main.runRecordPlan (plan);
            return host.main.engine.isRecording();
        };

        beginTest ("A RECORD with no session open clears the last session's drives before its take opens");
        {
            Host host;
            host.setDrives();
            host.owner.set ("/Volumes/Last Night/Show");
            const auto dir = host.root.dir.getChildFile ("Session_2026-12-05_20-00-00");
            expect (recordInto (host, dir), "setup: the take did not start: " + host.status());
            expect (host.drivesCleared(), "a new session's take is copying to the last show's drives");
            expect (host.status().contains (kClearedNote), "the status line does not say the drives were cleared: " + host.status());
        }

        beginTest ("A RECORD with no session open keeps drives picked for the next session, and they become its own");
        {
            Host host;
            host.setDrives();
            host.owner.set (kForNext);
            const auto dir = host.root.dir.getChildFile ("Session_2026-12-05_20-01-00");
            expect (recordInto (host, dir), "setup: the take did not start: " + host.status());
            expect (host.drivesKept(), "the drives picked for this take were dropped");
            expectEquals (host.owner.now(), dir.getFullPathName(), "the take's session does not own the drives it kept");
        }

        const auto importInto = [] (Host& host, const Folder& source)
        {
            host.main.completeAudioImport ({ source.track (1) });
            return host.settled() && host.main.engine.getActiveSessionDir().isDirectory();
        };

        beginTest ("Import with no session open clears the last session's drives");
        {
            Folder source ("Source"); expect (writeAudio (source.track (1)));
            Host host;
            host.setDrives();
            host.owner.set ("/Volumes/Last Night/Show");
            expect (importInto (host, source), "setup: the import made no session: " + host.status());
            expect (host.drivesCleared(), "an imported session kept the last show's drives");
            expect (host.status().contains (kClearedNote), "the status line does not say the drives were cleared: " + host.status());
        }

        beginTest ("Import with no session open keeps drives picked for the next session");
        {
            Folder source ("Source"); expect (writeAudio (source.track (1)));
            Host host;
            host.setDrives();
            host.owner.set (kForNext);
            expect (importInto (host, source), "setup: the import made no session: " + host.status());
            expect (host.drivesKept(), "the drives picked for this session were dropped");
            expectEquals (host.owner.now(), host.main.engine.getActiveSessionDir().getFullPathName());
        }

        beginTest ("Save As with no session open clears the last session's drives, or keeps the ones picked for it");
        {
            for (const bool forNext : { false, true })
            {
                Host host;
                host.main.engine.setStripCount (1);
                host.setDrives();
                host.owner.set (forNext ? juce::String (kForNext) : juce::String ("/Volumes/Last Night/Show"));
                const auto dest = host.root.dir.getChildFile (forNext ? "Kept" : "Cleared");
                expect (host.main.sessionJobs.reserve());
                host.main.completeSaveAs ({}, dest);
                expect (host.settled());
                expect (host.main.engine.getActiveSessionDir() == dest, "setup: Save As made no session: " + host.status());
                if (forNext)
                {
                    expect (host.drivesKept(), "Save As dropped the drives picked for this session");
                    expectEquals (host.owner.now(), dest.getFullPathName());
                }
                else
                {
                    expect (host.drivesCleared(), "a session saved from nothing kept the last show's drives");
                    expect (host.status().contains (kClearedNote), host.status());
                }
            }
        }

        beginTest ("Opening a saved session keeps the drives, and leaves whose they are alone");
        {
            Folder show; writeSavedShow (show); expect (writeAudio (show.track (1)));
            Host host;
            host.setDrives();
            host.owner.set (kForNext);
            expect (host.main.openSessionFolder (show.dir) > 0, host.status());
            expect (host.drivesKept(), "opening a session cleared the drives");
            expectEquals (host.owner.now(), juce::String (kForNext));
        }
    }

    // ── fcb4129 rework: DLG-02 ─────────────────────────────────────────
    void backupDialogNeverWritesStaleDrives()
    {
        beginTest ("Backup & Mirror Drives opens once: a second open brings the first forward");
        {
            Host host;
            host.main.onBackupClicked();
            host.main.onBackupClicked();
            expectEquals (modalCount(), 1, "two copies of Backup & Mirror Drives were open, each with its own drives");
            dismissModals();
        }

        // ASan found the panel's 4 Hz timer reading the engine of a window
        // already gone (stack-use-after-scope in Content::timerCallback).
        beginTest ("Backup & Mirror Drives closes with the window whose engine it reads");
        {
            juce::Component::SafePointer<juce::DialogWindow> panel;
            {
                auto main = std::make_unique<MainComponent>();
                main->stopTimer();
                main->engine.prepareForTests (48000, 256);
                main->onBackupClicked();
                panel = backupdlg::openPanel;
                expect (panel != nullptr, "setup: the panel did not open");
                main.reset();
            }
            expect (panel == nullptr, "Backup & Mirror Drives outlived the window whose engine its timer reads");
            delete panel.getComponent();
            dismissModals();
        }

        beginTest ("Apply after a New Session made behind Backup & Mirror Drives refuses, reloads and writes nothing back");
        {
            Folder show; writeSavedShow (show); expect (writeAudio (show.track (1)));
            Host host (show);
            host.setDrives();
            host.owner.set (show.dir.getFullPathName());
            host.main.onBackupClicked();
            auto* content = openBackupDialog();
            expect (content != nullptr, "setup: the dialog did not open");
            if (content == nullptr) return;
            expect (host.main.createSessionFolderStructure (host.next()).isDirectory(), host.main.sessionCreateFailureMessage());
            expect (host.drivesCleared(), "setup: New Session kept the drives");

            juce::Component::SafePointer<backupdlg::Content> safe (content);
            content->applyBtn.onClick();
            expect (host.drivesCleared(), "Apply put the last show's drives back on the new session");
            expectEquals (modalCount(), 1, "the dialog closed as if its stale drives had been applied");
            if (safe == nullptr || modalCount() == 0) return;
            expect (content->status.getText().containsIgnoreCase ("changed"), "the refusal does not say why: " + content->status.getText());
            expect (host.status().containsIgnoreCase ("changed"), "the main window does not say why: " + host.status());
            expect (content->backup.root == juce::File() && content->working.empty(), "the dialog still lists the drives it read");

            // Now it shows what is set, and Apply goes through.
            content->applyBtn.onClick();
            expect (pumpUntil ([] { return modalCount() == 0; }, 3000), "Apply after the reload still refused: " + content->status.getText());
            expect (host.drivesCleared());
        }
    }

    // ── MAIN-02 (and DLG-06) ───────────────────────────────────────────
    void backupFailureBelongsToItsSession()
    {
        beginTest ("BACKUP ! from the last take clears when a new backup folder is chosen, a session is made or opened");
        {
            Folder show; writeSavedShow (show); expect (writeAudio (show.track (1)));
            Host host;
            auto& recorder = host.main.engine.getRecorder();
            const auto fail = [&recorder]
            {
                recorder.backupFailed.store (true);
                recorder.mirrorFailed.store (true);
                recorder.primaryFailed.store (true);
            };
            const auto failedNow = [&host]
            {
                const auto s = host.main.engine.captureStatus();
                return s.backupFailed || s.mirrorFailed || s.primaryFailed;
            };

            fail();
            host.main.applyBackupFolder (host.backup.dir);
            expect (! host.main.engine.captureStatus().backupFailed, "a new backup folder still reads BACKUP ! from the old one");

            fail();
            expect (host.main.createSessionFolderStructure (host.next()).isDirectory(), host.main.sessionCreateFailureMessage());
            expect (! failedNow(), "a new session still reads the last session's write failures");

            fail();
            expect (host.main.openSessionFolder (show.dir) > 0, host.status());
            expect (! failedNow(), "an opened session still reads the last session's write failures");
        }
    }

    // ── SES-02 ─────────────────────────────────────────────────────────
    void openAndNewWaitForSaves()
    {
        beginTest ("Open and New Session answered while a session save is writing are refused, and say why");
        {
            Folder a ("A"); writeSavedShow (a); expect (writeAudio (a.track (1)));
            Folder b ("B"); writeSavedShow (b); expect (writeAudio (b.track (1)));
            Host host (a);
            expect (host.main.engine.getActiveSessionDir() == a.dir, "setup: " + host.status());
            host.main.sessionIoBusy.store (true);   // an autosave on a slow drive
            const juce::ScopeGuard release { [&host] { host.main.sessionIoBusy.store (false); } };

            host.main.completeOpenFolder (b.dir);
            expect (host.main.engine.getActiveSessionDir() == a.dir, "Open replaced the session under a running save");
            expect (host.status().containsIgnoreCase ("wait"), "the refusal does not say why: " + host.status());

            const auto made = host.main.createSessionFolderStructure (host.next());
            expect (! made.isDirectory(), "New Session replaced the session under a running save");
            expect (host.main.engine.getActiveSessionDir() == a.dir);
            expect (host.main.sessionCreateFailureMessage().containsIgnoreCase ("wait"), host.main.sessionCreateFailureMessage());
        }

        beginTest ("Open and New Session right after a plain save wait it out and go ahead");
        {
            Folder a ("A"); writeSavedShow (a); expect (writeAudio (a.track (1)));
            Folder b ("B"); writeSavedShow (b); expect (writeAudio (b.track (1)));
            Host host (a);
            expect (host.main.engine.getActiveSessionDir() == a.dir, "setup: " + host.status());

            host.main.enqueueMetadataSave (a.dir, {});   // Cmd+S, an autosave, a layout save
            expect (host.main.sessionIoBusy.load(), "setup: the save is not in flight");
            host.main.completeOpenFolder (b.dir);
            expect (host.main.engine.getActiveSessionDir() == b.dir,
                    "Open right after a save was refused: " + host.status());

            host.main.enqueueMetadataSave (b.dir, {});
            expect (host.main.sessionIoBusy.load(), "setup: the second save is not in flight");
            const auto made = host.main.createSessionFolderStructure (host.next());
            expect (made.isDirectory(), "New Session right after a save was refused: "
                                        + host.main.sessionCreateFailureMessage());
        }
    }

    // ── SES-05 ─────────────────────────────────────────────────────────
    void saveAsQuestionDoesNotHoldTheSlot()
    {
        const auto askSaveAs = [] (Host& host, const Folder& show, const juce::File& dest)
        {
            host.main.continueFromDiskPromptForTests = nullptr;
            show.dir.setReadOnly (true);   // the state can't be saved first: a question
            if (! host.main.sessionJobs.reserve()) return false;
            host.main.completeSaveAs (show.dir, dest);
            return host.main.sessionIoBusy.load() && modalCount() == 1;
        };

        beginTest ("A remote RECORD answers an open Save As question Cancel, and its take starts");
        {
            Folder show ("Show", true, juce::File ("/tmp")); writeSavedShow (show); expect (writeAudio (show.track (1)));
            const auto dest = show.dir.getSiblingFile ("Copy");
            Host host;
            testaudio::useSilentDevice (host.main.engine);
            expect (host.main.openSessionFolder (show.dir) > 0, host.status());
            host.main.engine.prepareForTests (48000, 256);
            host.main.engine.setTrackArmed (0, true);
            expect (askSaveAs (host, show, dest), "setup: no Save As question is up");
            show.dir.setReadOnly (false);   // only the question's save had to fail

            juce::String error;
            const bool started = host.main.engine.performRemoteTransport (AudioEngine::RemoteTransportAction::StartRecord, error);
            expect (! error.contains ("file operation"), "RECORD was refused for the question's held slot: " + error);
            expect (started && host.main.engine.isRecording(), "the remote RECORD did not start a take: " + error + " / " + host.status());
            expect (pumpUntil ([] { return modalCount() == 0; }, 3000), "the question stayed up over the take");
            expect (! dest.exists(), "the cancelled Save As left its folder");
        }

        beginTest ("Quit answers an open Save As question Cancel and goes on to ask about quitting");
        {
            Folder show ("Show", true, juce::File ("/tmp")); writeSavedShow (show); expect (writeAudio (show.track (1)));
            const auto dest = show.dir.getSiblingFile ("Copy");
            Host host (show);
            expect (askSaveAs (host, show, dest), "setup: no Save As question is up");
            show.dir.setReadOnly (false);
            host.main.confirmAndQuit();
            expect (! host.main.sessionIoBusy.load(), "Quit left the session slot held by the question");
            expect (! host.status().contains ("quit again"), "Quit asked to be pressed again, for ever: " + host.status());
            const auto quitAsked = []
            {
                auto* now = dynamic_cast<juce::AlertWindow*> (juce::Component::getCurrentlyModalComponent());
                return now != nullptr && now->getName().contains ("before closing");
            };
            expect (pumpUntil (quitAsked, 3000), "Quit did not go on to its own question");
            expect (! dest.exists(), "the cancelled Save As left its folder");
            dismissModals();   // 0 is Cancel: the app stays
        }
    }

    // ── SES-06 ─────────────────────────────────────────────────────────
    void crashedFlacTakes()
    {
        beginTest ("A FLAC take a crash left with no length is repaired at open, and counted");
        {
            Folder show; writeSavedShow (show);
            const auto file = show.track (1, "flac");
            const auto frames = writeCrashedFlac (file);
            expectGreaterThan (frames, (juce::int64) 0, "setup: no FLAC fixture");
            Host host (show);
            const juce::String said ("Repaired 1 take file a crash left unfinished");
            expect (host.main.toast.getCurrentMessage() == said || host.main.toast.isWaiting (said),
                    "the FLAC repair was not counted: " + host.main.toast.getCurrentMessage());
            juce::MemoryBlock bytes;
            expect (file.loadFileAsData (bytes) && bytes.getSize() > 42);
            expectEquals (storedFlacLength (static_cast<const juce::uint8*> (bytes.getData())), frames);
        }

        beginTest ("A FLAC take a crash left with no length, on a drive that can't be written, opens at its length without being decoded whole");
        {
            Folder show; writeSavedShow (show);
            const auto file = show.track (1, "flac");
            const auto frames = writeCrashedFlac (file);
            expectGreaterThan (frames, (juce::int64) 0, "setup: no FLAC fixture");
            expect (file.setReadOnly (true));
            const juce::ScopeGuard writable { [file] { file.setReadOnly (false); } };

            // The header every reader sees: JUCE decodes the whole file only when it reads 0.
            auto stream = CheckedInputStream::open (file);
            expect (stream != nullptr);
            if (stream == nullptr) return;
            juce::uint8 head[42] {};
            expectEquals (stream->read (head, 42), 42);
            expectEquals (storedFlacLength (head), frames, "a reader still finds no length, so JUCE decodes the whole take to learn it");
            expect (stream->setPosition (0));
            std::unique_ptr<juce::AudioFormatReader> reader (juce::FlacAudioFormat().createReaderFor (stream.release(), true));
            expect (reader != nullptr && reader->lengthInSamples == frames);

            Host host (show);
            const auto said = counted (1, "FLAC take file") + " from a crash could not be repaired on this drive;"
                              " it plays in full, and is repaired once the drive can be written";
            expect (host.main.toast.getCurrentMessage() == said || host.main.toast.isWaiting (said),
                    "nothing said the FLAC take could not be repaired: " + host.main.toast.getCurrentMessage());
            expectEquals (host.main.engine.getPlayer().getTotalLengthSamples(), frames);
        }
    }

    // ── DLG-05 ─────────────────────────────────────────────────────────
    void newSessionStaysUpWhenRefused()
    {
        beginTest ("File > New Session refused stays open with what was typed, and says why");
        {
            Host host;
            NewSessionDialog::launchForTests = nullptr;
            host.main.launchNewSessionDialog();
            auto* window = dynamic_cast<juce::DialogWindow*> (juce::Component::getCurrentlyModalComponent());
            expect (window != nullptr, "setup: New Session did not open");
            if (window == nullptr) return;
            auto* name = findIn<juce::TextEditor> (*window);
            auto* create = findIn<juce::TextButton> (*window, [] (juce::TextButton& b) { return b.getButtonText() == "Create"; });
            expect (name != nullptr && create != nullptr, "setup: no name field or Create button");
            if (name == nullptr || create == nullptr) return;

            juce::String tooLong;
            for (int i = 0; i < 150; ++i) tooLong << juce::String::charToString ((juce::juce_wchar) 0xe9);
            name->setText (tooLong, juce::dontSendNotification);
            juce::Component::SafePointer<juce::Component> stillUp (window);
            create->onClick();
            expect (stillUp != nullptr && modalCount() == 1, "New Session closed on a refusal and lost what was typed");
            expect (host.status().containsIgnoreCase ("too long"), "the refusal does not say why: " + host.status());
            if (stillUp == nullptr || modalCount() == 0) return;
            expectEquals (name->getText(), tooLong, "the typed name was lost");

            name->setText ("Tonight", juce::dontSendNotification);
            create->onClick();
            expect (pumpUntil ([] { return modalCount() == 0; }, 3000), "Create did not close it once the session was made");
            expectEquals (host.main.engine.getActiveSessionDir().getFileName(), juce::String ("Tonight"));
        }
    }

    // ── DLG-07 ─────────────────────────────────────────────────────────
    void readOnlyMirrorRefusedWhenPicked()
    {
        beginTest ("A mirror folder on a drive that can't be written is refused when it is picked");
        {
            AudioEngine engine;
            Folder readOnly ("Locked", false), fine ("Mirror", false);
            expect (readOnly.dir.setReadOnly (true));
            const juce::ScopeGuard writable { [&readOnly] { readOnly.dir.setReadOnly (false); } };
            juce::String refusedWith;
            BackupMirrorDialog::Host hooks;
            hooks.backupRefused = [&refusedWith] (const juce::String& why) { refusedWith = why; };
            backupdlg::Content dialog (engine, hooks);
            dialog.addBlankRow();
            expect (! dialog.rows.empty(), "setup: no mirror row");
            if (dialog.rows.empty()) return;
            auto& accept = dialog.rows.front()->acceptCb;
            expect (accept != nullptr, "a mirror row takes any folder it is given");
            if (accept == nullptr) return;
            expect (! accept (readOnly.dir.getChildFile ("Copies")), "a mirror on a read-only drive was taken");
            expect (refusedWith.containsIgnoreCase ("not writable"), "refused without saying why: " + refusedWith);
            expect (dialog.status.getText() == refusedWith, dialog.status.getText());
            expect (accept (fine.dir), "a writable mirror folder was refused: " + dialog.status.getText());
        }
    }

    // ── MAIN-07 ────────────────────────────────────────────────────────
    void backupOffNamesTheMirrors()
    {
        beginTest ("Turning the backup off says the mirror still copies the takes, or that only the session's drive has them");
        {
            for (const bool withMirror : { true, false })
            {
                Folder show; writeSavedShow (show); expect (writeAudio (show.track (1)));
                Host host (show);
                host.setDrives();
                if (! withMirror) (void) host.main.engine.setMirrors ({});
                host.main.onBackupClicked();
                auto* content = openBackupDialog();
                expect (content != nullptr, "setup: the dialog did not open");
                if (content == nullptr) return;
                content->backupRow->removeBtn.onClick();
                content->applyBtn.onClick();
                expect (pumpUntil ([] { return modalCount() == 0; }, 3000), "setup: Apply did not close: " + content->status.getText());
                expect (host.main.engine.getBackupDirectory() == juce::File(), "setup: the backup is still set");
                if (withMirror)
                {
                    expect (! host.status().contains ("drive only"), "the status line says nothing is copied while a mirror is: " + host.status());
                    expect (host.status().contains ("mirror"), host.status());
                }
                else
                    expect (host.status().contains ("session's drive only"), host.status());
            }
        }
    }

    void runTest() override
    {
        AudioEngine::setTestModeSkipAudioInit (true);
        const auto previousTestConstruct = MainComponent::s_testConstruct;
        MainComponent::s_testConstruct = true;
        const juce::ScopeGuard restoreConstruct { [previousTestConstruct]
        {
            MainComponent::s_testConstruct = previousTestConstruct;
            AudioEngine::setTestModeSkipAudioInit (false);
        } };
        drivesPickedWithNoSessionOpen();
        otherNewSessionRoutes();
        backupDialogNeverWritesStaleDrives();
        backupFailureBelongsToItsSession();
        openAndNewWaitForSaves();
        saveAsQuestionDoesNotHoldTheSlot();
        crashedFlacTakes();
        newSessionStaysUpWhenRefused();
        readOnlyMirrorRefusedWhenPicked();
        backupOffNamesTheMirrors();
    }
};

static Fix20261205SessionTests fix20261205SessionTests;
}
