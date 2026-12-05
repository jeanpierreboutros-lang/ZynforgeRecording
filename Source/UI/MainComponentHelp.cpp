// Onboarding + help-dialog methods on MainComponent. Extracted from
// MainComponent.cpp as part of the 2026-05-24 god-class split.
//
// Includes: showFirstRunTutorial (5-step Pro Tools-style walkthrough),
// showKeyboardShortcuts (text dump of every shortcut), showUserGuide
// (long-form feature guide), showAboutDialog, showStartupWelcome
// (two-pane New / Open dialog), launchNewSessionDialog (the older
// File > New flow that still backs File menu), offerSessionRecovery
// (orphan-session table on launch).

#include "MainComponent.h"
#include "FloatingLaunch.h"
#include "NewSessionDialog.h"
#include "RecordPosition.h"
#include "SessionRecoveryDialog.h"
#include "ShortcutSheet.h"
#include "../Theme/BrandColors.h"
#include "../Theme/BrandTokens.h"
#include "../Theme/DialogChrome.h"

using namespace zynforge;

namespace
{
    // Two-column reference table for the Keyboard Shortcuts dialog.
    // Painted directly (not a TableListBox) since the content is
    // small, static, and we want section headers between groups.
    // Colours follow the brand grey palette so this dialog matches
    // every other DialogChrome modal: bgPanel body, textPrimary
    // headings, textSecondary descriptions, bgDeep zebra rows.
    class ShortcutsTable final : public juce::Component
    {
    public:
        ShortcutsTable()
        {
            addAndMakeVisible (viewport);
            viewport.setViewedComponent (&content, false);
            viewport.setScrollBarsShown (true, false);
            content.setSize (640, shortcuts::table::contentHeight (640));
        }

        void resized() override
        {
            viewport.setBounds (getLocalBounds());
            // Rows wrap to the width, so the height follows it.
            const int w = juce::jmax (640, viewport.getWidth() - viewport.getScrollBarThickness());
            content.setSize (w, shortcuts::table::contentHeight (w));
        }

    private:
        // The rows live in ShortcutSheet.h, held to the key handler by a test;
        // so do the column widths and the wrap that sizes each row.
        class Content final : public juce::Component
        {
        public:
            // Lays every row out once per width, not on each scroll repaint.
            void resized() override
            {
                using namespace shortcuts::table;
                rows.clear();
                for (const auto& s : shortcuts::sheet())
                    for (const auto& r : s.rows)
                        rows.push_back ({ layOut (r.keys, keysFont(), brand::textPrimary, keysWidth()),
                                          layOut (r.description, descriptionFont(), brand::textSecondary,
                                                  descriptionWidth (getWidth())) });
            }

            void paint (juce::Graphics& g) override
            {
                using namespace shortcuts::table;
                int y = kTopPad;
                bool zebra = false;
                size_t next = 0;
                for (const auto& s : shortcuts::sheet())
                {
                    // Section header -- light grey on slightly lifted
                    // panel, muted ember stripe so groups read distinctly
                    // without colour collisions.
                    juce::Rectangle<int> hdr (0, y, getWidth(), kHeaderH);
                    g.setColour (brand::bgElevated);
                    g.fillRect (hdr);
                    g.setColour (brand::selectFill);
                    g.fillRect (hdr.removeFromLeft (3));
                    g.setColour (brand::textPrimary);
                    g.setFont (brand::type::uiLabel());
                    g.drawText (s.title.toUpperCase(),
                                hdr.withTrimmedLeft (kHPad),
                                juce::Justification::centredLeft, false);
                    y += kHeaderH;

                    for (size_t i = 0; i < s.rows.size() && next < rows.size(); ++i)
                    {
                        // Left column -- shortcut, mono, light grey. Right
                        // column -- description, sans, mid grey. Each wraps;
                        // the row is as tall as its longer column.
                        const auto& keys = rows[next].keys;
                        const auto& desc = rows[next].description;
                        ++next;
                        const int rowH = rowHeight (keys, desc);
                        juce::Rectangle<int> row (0, y, getWidth(), rowH);
                        // Zebra: even rows get a slight tint over bgPanel
                        // so the eye can track across the row.
                        if (zebra)
                        {
                            g.setColour (brand::bgDeep.withAlpha (zynforge::brand::alpha::scrim));
                            g.fillRect (row);
                        }
                        zebra = ! zebra;

                        // Both columns start on one baseline; a one-line row
                        // sits centred in its 24 px.
                        const float textH = juce::jmax (keys.getHeight(), desc.getHeight());
                        const float top = (float) y + ((float) rowH - textH) * 0.5f;
                        const float keysDrop = keys.getNumLines() > 0 && desc.getNumLines() > 0
                                                   ? desc.getLine (0).ascent - keys.getLine (0).ascent : 0.0f;
                        keys.draw (g, { (float) kHPad, top + keysDrop, keysWidth(), keys.getHeight() });
                        desc.draw (g, { (float) kColSplit, top, descriptionWidth (getWidth()), desc.getHeight() });
                        y += rowH;
                    }
                    y += kSectionGap;
                    zebra = false;   // reset zebra at each section
                }
            }

        private:
            struct Laid { juce::TextLayout keys, description; };
            std::vector<Laid> rows;
        };

        juce::Viewport viewport;
        Content        content;
    };

    class KeyboardShortcutsDialog final : public juce::Component
    {
    public:
        KeyboardShortcutsDialog()
        {
            addAndMakeVisible (table);
            okButton.setButtonText ("OK");
            dialog::stylePrimary (okButton);
            okButton.onClick = [this]
            {
                if (auto* dw = findParentComponentOfClass<juce::DialogWindow>())
                    dw->exitModalState (0);
            };
            addAndMakeVisible (okButton);
            setSize (700, 560);
        }

        void paint (juce::Graphics& g) override
        {
            dialog::paintChrome (g, *this, "KEYBOARD SHORTCUTS");
        }

        void resized() override
        {
            table.setBounds (dialog::bodyBounds (*this).reduced (brand::space::md,
                                                                  brand::space::sm));
            auto footer = dialog::footerBounds (*this);
            okButton.setBounds (footer.removeFromRight (dialog::btnPrimary)
                                       .reduced (0, brand::space::xs));
        }

    private:
        ShortcutsTable    table;
        juce::TextButton  okButton;
    };
}

void MainComponent::showFirstRunTutorial (std::function<void()> onFinished)
{
    // Sequential walkthrough -- each AlertWindow chains the next via
    // its modal callback. Plain dialogs (not arrow callouts) so the
    // tutorial keeps working even if the layout shifts later.
    struct Step { juce::String title; juce::String body; };
    static const std::vector<Step> steps = {
        { "Welcome to ZynForge Recording",
          "Live multitrack recording + virtual soundcheck.\n\n"
          "This 5-step tour shows you how to capture your first session. "
          "You can replay this any time from Help > Quick Start." },
        { "Step 1 of 5 -- Add channels",
          "Click + CH at the right of the header's top row to add channels. "
          "Pick a count (e.g. 8 for a basic drum kit) and choose Stereo for pairs. "
          "Channels appear in the mixer left-to-right." },
        { "Step 2 of 5 -- Arm tracks",
          "On each channel strip, click R to ARM it for recording. "
          "Click I to also monitor (hear) it through your outputs.\n\n"
          "Tip: Shift-click multiple strips to select them, then press Option+R to arm "
          "them all (again to disarm); delete or colour them via Track > Selection. "
          "Esc clears the selection." },
        { "Step 3 of 5 -- Record + play back",
          "Press RECORD in the transport, at the left of the header's second row, "
          "to start recording. To stop, press STOP twice within 2 seconds, "
          "so a stray press can't end a take.\n\n"
          "When you stop, the session auto-loads for playback. Press PLAY "
          "or just SPACEBAR to hear what you captured." },
        { "Step 4 of 5 -- Cue list for shows",
          "For playback shows, press + Cue (beside + CH in the header) to keep a cue; "
          "from the first cue on, the cue bar sits above the strips. "
          "Each cue snapshots fader / pan / routing--recall via cue "
          "buttons OR number keys 1-""9. Soft-takeover ramps prevent clicks." },
        { "Step 5 of 5 -- Help is always one menu away",
          "Help > Keyboard Shortcuts shows every shortcut.\n"
          "Help > Quick Start replays this tour.\n\n"
          "You're ready. Press OK to start your first session." }
    };

    juce::Component::SafePointer<MainComponent> self (this);
    std::shared_ptr<std::function<void (int)>> runner = std::make_shared<std::function<void (int)>>();
    *runner = [self, runner, onFinished] (int idx)
    {
        if (self == nullptr || idx >= (int) steps.size()) return;
        const auto& s = steps[(size_t) idx];
        auto* aw = new juce::AlertWindow (s.title, s.body, juce::MessageBoxIconType::NoIcon);
        aw->setLookAndFeel (&self->getLookAndFeel());   // grey ZynForge chrome, not JUCE default
        const bool last = (idx + 1 >= (int) steps.size());
        aw->addButton (last ? "OK" : "Next", 1, juce::KeyPress (juce::KeyPress::returnKey));
        if (! last) aw->addButton ("Skip tour", 0, juce::KeyPress (juce::KeyPress::escapeKey));
        zynforge::closesForTake (aw);
        aw->enterModalState (true, juce::ModalCallbackFunction::create (
            [aw, runner, idx, last, onFinished] (int result)
        {
            std::unique_ptr<juce::AlertWindow> dispose (aw);
            if (result == 1 && ! last && runner)
            {
                (*runner) (idx + 1);
                return;
            }
            if (runner)
                *runner = nullptr;   // tour ended -> break the runner's self-capture, else the
                                     // closure leaks (now repeatable via Help > Quick Start)
            if (onFinished) onFinished();
        }));
    };
    (*runner) (0);
}

void MainComponent::showKeyboardShortcuts()
{
    // Real two-column DialogChrome modal (no longer a centred-text
    // AlertWindow dump). Same grey/light-grey palette as every other
    // dialog in the app -- bgPanel body, brand-orange title stripe,
    // textPrimary headings, textSecondary descriptions.
    auto content = std::make_unique<KeyboardShortcutsDialog>();
    juce::DialogWindow::LaunchOptions opts;
    opts.dialogTitle             = "Keyboard shortcuts";
    opts.dialogBackgroundColour  = brand::bgPanel;
    opts.escapeKeyTriggersCloseButton = true;
    // The system title bar, as every other dialog: JUCE's own drew a second,
    // blue-grey title above the FORGE header.
    opts.useNativeTitleBar       = true;
    opts.resizable               = false;
    opts.content.setOwned (content.release());
    zynforge::launchClosesForTake (opts);
}

void MainComponent::showUserGuide()
{
    // fromUTF8 so the "×" (64×64) renders as itself, not Latin-1 mojibake.
    const juce::String body = juce::String::fromUTF8 (
        "MIXER VIEW\n"
        "  Channel strips run left-to-right; each has R / I / M / S "
        "buttons, a pan knob, and a fader. Right-click for rename, "
        "colour, stereo link, stream send, output mute.\n\n"
        "EDIT VIEW\n"
        "  Waveform of each track's take. Edit tools palette top-right: "
        "Smart / Selector / Trim / Grabber / Fade. "
        "Right-click a channel's name or an empty part of its lane to choose "
        "what the lane shows and the row size; right-click a clip for "
        "mute / lock / duplicate / delete / gain / fades. "
        "Wheel scrolls tracks; Shift+wheel or a horizontal trackpad gesture "
        "pans time. Cmd+wheel zooms time; Cmd+Shift+wheel zooms waveform "
        "height. H+/H- and V+/V- are the matching zoom buttons. During "
        "recording or playback, panning or time zoom pauses auto-follow; "
        "click FOLLOW to return to the live playhead. To punch into an existing "
        "take, play to the entry point and press RECORD; press RECORD or STOP "
        "once to punch out into the same track file. When stopped, click an "
        "EDIT cursor first to choose a punch point; RECORD then asks before "
        "it replaces anything, and Return records after the take instead. "
        "At the take's end, RECORD appends a continuation part.\n\n"
        "PATCH PAGE (Session menu)\n"
        "  INPUT / OUTPUT tabs -- rows are hardware channels, columns are "
        "your strips. Click a dot to route; drag diagonally for "
        "incremental patching.\n\n"
        "CUE LIST (top bar)\n"
        "  + Cue captures current fader / pan / routing / mute / arm + "
        "playback position. Recall via cue buttons OR number "
        "keys 1-""9. 250 ms soft-takeover prevents clicks.\n\n"
        "DEVICE / FORMAT / BACKUP\n"
        "  DEVICE opens the audio interface picker. FILE > New Session "
        "configures format + sample rate. BACKUP opens Backup & Mirror "
        "Drives: the drives every track is copied to as you record, each "
        "in its own format.\n\n"
        "DANTE\n"
        "  Native Dante requires Audinate's paid SDK + NDA. Practical "
        "path: install Audinate's free Dante Virtual Soundcard (DVS) "
        "from audinate.com. DVS exposes up to 64\xC3\x97""64 Dante channels "
        "as a Core Audio device--just pick it in DEVICE and route "
        "strips to its channels via PATCH. ZynForge auto-detects DVS "
        "and shows a 'DANTE' badge in the status bar.");

    auto* aw = new juce::AlertWindow ("ZynForge user guide", body,
                                      juce::MessageBoxIconType::NoIcon);
    aw->setLookAndFeel (&laf);   // grey ZynForge chrome, not JUCE default
    aw->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    zynforge::closesForTake (aw);
    aw->enterModalState (true, juce::ModalCallbackFunction::create (
        [aw] (int) { std::unique_ptr<juce::AlertWindow> dispose (aw); }));
}

void MainComponent::showAboutDialog()
{
    // InfoIcon -> the ZynForge LAF stamps the forge badge (drawAlertBox draws
    // the badge for any non-NoIcon alert). fromUTF8 so the © and · render as
    // themselves -- the implicit const char* -> String conversion decodes the
    // multi-byte UTF-8 as Latin-1 and shows mojibake ("Â©").
    askClosesForTake (juce::MessageBoxOptions()
                          .withIconType (juce::MessageBoxIconType::InfoIcon)
                          .withTitle ("ZynForge Recording")
                          .withMessage (juce::String::fromUTF8 (
                              "Live multitrack recording + virtual soundcheck.\n\n"
                              "JUCE 8 \xC2\xB7 C++20 \xC2\xB7 macOS Universal\n"
                              "\xC2\xA9 Zynforge"))
                          .withButton ("OK"),
                      {});
}

bool MainComponent::createSessionFromWelcome (const zynforge::WelcomeDialog::NewResult& r)
{
    // The WelcomeDialog::NewResult mirrors NewSessionDialog::Result
    // 1:1 in field types, so reuse the same builder by hand-rolling
    // a NewSessionDialog::Result and forwarding.
    zynforge::NewSessionDialog::Result n;
    n.name          = r.name;
    n.location      = r.location;
    n.captureFormat = r.captureFormat;
    n.sampleRate    = r.sampleRate;
    if (zynforge::folderDriveMissing (r.location))
    {
        showStatus ("The drive for " + r.location.getFullPathName() + " is not connected -- connect it or choose another folder");
        return false;
    }
    const auto sessionFolder = createSessionFolderStructure (n);
    if (! sessionFolder.isDirectory())
    {
        showStatus (sessionCreateFailureMessage());
        return false;
    }
    // Whether or not the device has to move, this is now the session's rate.
    pendingSampleRate = r.sampleRate;

    zynforge::updateSettings (engine.getAppProps(), [&r] (juce::PropertiesFile& p)
                              { p.setValue ("sessionsRoot", r.location.getFullPathName()); });
    engine.getRecorder().setCaptureFormat (r.captureFormat);
    engine.setActiveSessionDir (sessionFolder);

    // Apply the chosen sample rate + input/output devices to the
    // hardware immediately, so recording captures from the device
    // the engineer picked and monitoring goes to the right output.
    {
        auto setup = engine.getDeviceManager().getAudioDeviceSetup();
        bool changed = false;
        if (! juce::approximatelyEqual (setup.sampleRate, r.sampleRate))
        {
            setup.sampleRate = r.sampleRate;
            changed = true;
        }
        // The pickers show a device even when nobody touched them (the first
        // listed, when the one in use is not there). Only a pick by hand moves
        // the session onto another device, and each side counts on its own:
        // a new monitor output says nothing about the input, which may be the
        // Mac's mic standing in for a Dante device that is not up yet.
        if (r.inputPicked && r.inputDeviceName.isNotEmpty() && r.inputDeviceName != setup.inputDeviceName)
        {
            setup.inputDeviceName     = r.inputDeviceName;
            setup.useDefaultInputChannels = true;
            changed = true;
        }
        if (r.outputPicked && r.outputDeviceName.isNotEmpty() && r.outputDeviceName != setup.outputDeviceName)
        {
            setup.outputDeviceName     = r.outputDeviceName;
            setup.useDefaultOutputChannels = true;
            changed = true;
        }
        // Skip the device reconfiguration if a take is somehow rolling:
        // it restarts the device, which stops the recorder. (Creating a
        // session mid-take shouldn't be reachable, but the take-ending
        // failure mode is bad enough to guard at the mutation itself.)
        if (changed && ! engine.isRecording())
            engine.getDeviceManager().setAudioDeviceSetup (setup, true);
        engine.noteChosenDevice (r.inputPicked, r.outputPicked);
    }

    // New session = clean slate. Wipe any per-strip persistence
    // from a previous show AND reset the strip count to zero so
    // the engineer dials in the channels they want via +CH /
    // clicking the empty EDIT pane. Matches the legacy
    // launchNewSessionDialog path.
    engine.clearAllStripOverrides();
    condemnAllStrips();   // stop strip timers before setStripCount(0) frees the TrackStates
    engine.setStripCount (0);
    lastTrackCount = -1;
    // Unload the previous session's audio + clips, or the new empty session
    // inherits them on a freshly-added channel (see launchNewSessionDialog).
    engine.getPlayer().unload();

    const auto defaultTemplate = getDefaultTemplate();
    if (defaultTemplate.existsAsFile())
    {
        applySessionTemplate (defaultTemplate);
        if (! saveSessionStateTo (sessionFolder))
            showStatus (newSessionStatus ("Session created, but its default template state could not be saved"));
        else
            showStatus (newSessionStatus ("Session created from "
                              + defaultTemplate.getFileNameWithoutExtension()));
    }
    else
        showStatus (newSessionStatus ("Session created: " + sessionFolder.getFileName()
                          + " -- add channels with +CH"));
    return true;
}

bool MainComponent::openSessionFromWelcome (const juce::File& sessionDir)
{
    // Full open (mixer state + active-dir pin + strip rebuild), not just
    // loadSession -- otherwise the menus (Export / Edit) stayed grey and
    // gains/colours/routing didn't restore.
    const int n = openSessionFolder (sessionDir);
    if (n < 0) return false;   // it has said why, and "failed to load" would replace that
    showStatus (! sessionDir.isDirectory() ? "Failed to load " + sessionDir.getFileName()
                      : n > 0 ? "Loaded: " + sessionDir.getFileName()
                              : "Opened empty session: " + sessionDir.getFileName());
    return sessionDir.isDirectory();
}

void MainComponent::showStartupWelcome()
{
    if (explicitDocumentOpened) return;
    // An adopted daemon take: a dialog here would sit over STOP, and neither of
    // its choices can run until the take ends.
    if (engine.isRecording() || captureSupervisor.isDaemonRecording()) return;
    // Auto-reopen the last session instead of greeting an empty app. The
    // active-session folder is restored from appProps on launch (for Save),
    // but the *content* wasn't loaded -- so the engineer came back to a blank
    // window with every Edit / Track / Export menu greyed out. If that folder
    // is still a real session on disk, load it fully and skip the dialog.
    //
    // Not after a Recover at launch: what it did is what the engineer reads
    // now. The recovered session is open, or the list said why not, and the
    // last session reopening here put "Loaded N tracks" over either.
    if (std::exchange (launchRecoverAttempted, false))
    {
        const auto open = engine.getActiveSessionDir();
        if (open.isDirectory() && engine.mixerBelongsTo (open)) return;
        // A pin left unloaded would refuse every save of whatever is built here.
        if (open.isDirectory()) engine.setActiveSessionDir ({});
    }
    else
    {
        const auto last = engine.getActiveSessionDir();
        const bool isRealSession = last.isDirectory()
            && (last.getChildFile ("session_mix.json").existsAsFile()
                || last.getChildFile ("Audio Files").isDirectory());
        if (isRealSession && ! engine.isRecording())
        {
            // Zero tracks is a session that opened empty, not a failure.
            if (openSessionFolder (last) >= 0)
                return;   // reopened -- no welcome dialog
            // A backup or a take folder an earlier build opened as a session is
            // never pinned again.
            if ((zynforge::sessionrepair::isInsideBackups (last) || zynforge::sessionrepair::isSessionAudioFolder (last))
                && ! engine.mixerBelongsTo (last))
                engine.setActiveSessionDir ({});
        }
        // A pinned folder with nothing to open stays unloaded for good, and
        // would refuse every save of whatever is built here. Release it.
        else if (last.isDirectory() && ! engine.isRecording() && ! engine.mixerBelongsTo (last))
            engine.setActiveSessionDir ({});
    }

    // Pro Tools-style two-pane welcome: side rail with New / Open,
    // right pane with the matching form. ZynForge palette throughout
    // -- no native OS chrome inside the dialog body. The folder the engineer
    // chose, even with its drive unplugged, so the Welcome says the drive is
    // missing instead of offering ~/Music as if it were that drive.
    const auto defaultRoot = zynforge::newSessionsRoot (engine);
    const auto curFormat   = engine.getRecorder().getCaptureFormat();
    const double curSr     = pendingSampleRate;

    juce::Component::SafePointer<MainComponent> self (this);

    // Each says whether it worked: one that did not leaves the Welcome up,
    // with the reason on the status line, so the engineer can try again.
    auto onCreate = [self] (const zynforge::WelcomeDialog::NewResult& r)
    { return self == nullptr || self->createSessionFromWelcome (r); };

    auto onOpen = [self] (const juce::File& sessionDir)
    { return self == nullptr || self->openSessionFromWelcome (sessionDir); };

    // Enumerate the available input / output devices so the New pane can
    // offer them as a record-from / monitor picker.
    zynforge::WelcomeDialog::DeviceChoices devices;
    {
        auto& dm = engine.getDeviceManager();
        if (auto* type = dm.getCurrentDeviceTypeObject())
        {
            devices.inputs  = type->getDeviceNames (true);
            devices.outputs = type->getDeviceNames (false);
        }
        const auto setup = dm.getAudioDeviceSetup();
        devices.currentInput  = setup.inputDeviceName;
        devices.currentOutput = setup.outputDeviceName;
        const auto state = engine.getDeviceState();
        if (state.verdict == zynforge::devicechoice::Verdict::chosenMissing) devices.chosenMissing = state.chosen;
    }

    zynforge::WelcomeDialog::launch (defaultRoot, curSr, curFormat, devices,
                                     std::move (onCreate),
                                     std::move (onOpen),
                                     engine.getRecentSessions());
}

void MainComponent::launchNewSessionDialog (juce::File templateFile)
{
    if (sessionIoBusy.load()) { showStatus ("Wait for the session file operation to finish"); return; }
    // The folder the engineer chose, as the Welcome shows it: with its drive
    // unplugged the dialog says so and will not create, where getSessionsRoot
    // offered ~/Music and Create then saved ~/Music as the chosen folder.
    const auto defaultRoot = zynforge::newSessionsRoot (engine);
    const auto curFormat   = engine.getRecorder().getCaptureFormat();
    const double curSr     = pendingSampleRate;

    juce::Component::SafePointer<MainComponent> self (this);
    zynforge::NewSessionDialog::launch (defaultRoot, curSr, curFormat,
        [self, templateFile, scope = questionScope()] (const zynforge::NewSessionDialog::Result& r)
    {
        // Replacing was confirmed for the session open when the dialog opened,
        // not for one a Finder open put there behind it. That can't change while
        // it stays up, so it closes, and stillInScope says why.
        if (self == nullptr || ! self->stillInScope (scope)) return true;

        // Build the named session folder right away (Pro Tools-style):
        //   <Local Storage>/<Name>/
        //       <Name>.zfproj
        //       Audio Files/
        //       Export Files/
        //       Session File Backups/
        //       WaveCache.wfm
        // Subsequent record / save / export operations all live inside
        // this folder.
        const auto sessionFolder = self->createSessionFolderStructure (r);
        if (! sessionFolder.isDirectory())
        {
            self->showStatus (self->sessionCreateFailureMessage());
            return false;   // stays up with what was typed (DLG-05)
        }

        // Persist the new sessions root (used by makeNewSessionDir +
        // every future file dialog) and remember the chosen format
        // so the dB readout / capture matches.
        zynforge::updateSettings (self->engine.getAppProps(), [&r] (juce::PropertiesFile& props)
                                  { props.setValue ("sessionsRoot", r.location.getFullPathName()); });

        // Pin this folder as the active session so Save / Save As light
        // up immediately (engine.getActiveSessionDir() now reports it
        // even before any recording or playback has started).
        self->engine.setActiveSessionDir (sessionFolder);
        self->loadSetlistFromActiveSession();
        self->loadUILayoutFromActiveSession();

        self->engine.getRecorder().setCaptureFormat (r.captureFormat);
        self->pendingSampleRate = r.sampleRate;

        // Apply the chosen sample rate to the device immediately -- but never
        // while recording: the restart would stop the take.
        auto setup = self->engine.getDeviceManager().getAudioDeviceSetup();
        if (! self->engine.isRecording()
            && ! juce::approximatelyEqual (setup.sampleRate, r.sampleRate))
        {
            setup.sampleRate = r.sampleRate;
            self->engine.getDeviceManager().setAudioDeviceSetup (setup, true);
        }

        // Start clean: clear every per-strip persisted override and
        // reset the strip count so the engineer dials in their own
        // channels with +CH. Stop the live strips' meter timers
        // FIRST -- setStripCount(0) frees every TrackState the strips still
        // reference, and the 10 Hz rebuild only happens on the next tick.
        self->condemnAllStrips();
        self->engine.resetAllStripState();
        self->engine.setStripCount (0);
        self->lastTrackCount = -1;

        // Unload the previous session's audio + clips from the player, or the
        // new (empty) session inherits them: a freshly-added channel would show
        // the old session's waveform, and RECORD would think there's a take to
        // continue (player.isLoaded()). The Open-Session path already does this
        // via loadSession(); New Session must too.
        self->engine.getPlayer().unload();

        const auto selectedTemplate = templateFile.existsAsFile()
                                    ? templateFile : self->getDefaultTemplate();
        if (selectedTemplate.existsAsFile())
        {
            self->applySessionTemplate (selectedTemplate);
            if (! self->saveSessionStateTo (sessionFolder))
                self->showStatus (self->newSessionStatus ("Session created, but its template state could not be saved"));
            else
                self->showStatus (self->newSessionStatus ("New session '" + sessionFolder.getFileName() + "' from "
                                  + selectedTemplate.getFileNameWithoutExtension()));
        }
        else
            self->showStatus (self->newSessionStatus ("New session '" + sessionFolder.getFileName()
                              + "' -- add channels with +CH and arm REC to capture"));
        return true;
    });
}

// The helper's word, or the kernel's for a helper that is gone. Window state
// cannot answer this: after a failed handshake, or with daemon mode turned off,
// the window knows nothing and a take can still be rolling.
bool MainComponent::helperHoldsSession (const juce::File& dir) const
{
    return zynforge::capture::identity::TakeClaim::isHeld (dir);
}

// A helper too old to say what it holds could be writing anything, until it
// answers that it is idle.
bool MainComponent::unprovenHelperAlive() const
{
    return zynforge::capture::identity::Endpoint::helperWithoutClaims (captureDaemonPort)
        && ! (captureSupervisor.isAttached() && captureSupervisor.hasStatus()
              && ! captureSupervisor.isDaemonRecording());
}

juce::Array<juce::File> MainComponent::sessionsToRecover (const juce::File& sessionsRoot) const
{
    if (unprovenHelperAlive()) return {};
    auto incomplete = zynforge::AudioEngine::findIncompleteSessions (sessionsRoot);
    incomplete.removeIf ([this] (const juce::File& d) { return helperHoldsSession (d); });
    // A take that is still rolling (an adopted daemon take) is not a crash.
    if (engine.isRecording() || captureSupervisor.isDaemonRecording())
    {
        const auto live = captureSupervisor.isDaemonRecording()
            ? juce::File (captureSupervisor.lastStatus().sessionPath) : engine.getActiveSessionDir();
        incomplete.removeIf ([&live] (const juce::File& d) { return d == live; });
    }
    return incomplete;
}

// Asked again here: the list can have sat open for as long as the engineer liked.
juce::String MainComponent::removeRecoveredSession (const juce::File& dir)
{
    if (helperHoldsSession (dir) || unprovenHelperAlive()
        || (engine.isRecording() && engine.getActiveSessionDir() == dir))
        return "A take may still be writing to this session, so it was left alone.";
    if (! zynforge::MultitrackRecorder::deleteSessionAfterCancellingReports (dir))
        return "The session could not be removed. Check permissions and try again.";
    return {};
}

bool MainComponent::offerSessionRecovery (std::function<void()> onClosed)
{
    // A take adopted at relaunch (the daemon rolled on through a GUI crash) is
    // when STOP must stay clickable. The list waits for STOP, and so does its
    // scan of the sessions folder, which may be the take's drive.
    if (engine.isRecording() || captureSupervisor.isDaemonRecording())
    {
        recoveryOfferHeld = true;
        return false;
    }
    if (unprovenHelperAlive())
        showStatus ("A capture helper from another build is running, so session recovery waits for it");
    const auto incomplete = sessionsToRecover (getSessionsRoot());
    // Nothing to recover -> no dialog, no onClosed; the caller runs its
    // continuation itself (return false means "I didn't show a dialog").
    if (incomplete.isEmpty()) return false;

    // Proper modal dialog (DialogChrome-styled) with a sortable
    // table + Recover / Delete / Skip actions. Replaces the popup
    // menu that engineers tended to miss when it fired behind the
    // welcome dialog or while they were already mid-click on
    // something else.
    juce::Component::SafePointer<MainComponent> self (this);
    // A Recover tried from this list, whatever came of it: the launch that
    // follows then leaves its result in view (showStartupWelcome).
    auto recoverTried = std::make_shared<bool> (false);
    // Closed by a take starting behind it, the list is offered again after STOP.
    auto closed = [self, recoverTried, next = std::move (onClosed)]
    {
        if (self != nullptr && self->engine.isRecording()) self->recoveryOfferHeld = true;
        if (self != nullptr && next) self->launchRecoverAttempted = *recoverTried;
        if (next) next();
    };
    auto* window = SessionRecoveryDialog::launch (incomplete,
        [self, recoverTried] (const juce::File& dir) -> juce::String
        {
            if (self == nullptr) return "The app is closing.";
            *recoverTried = true;
            // Route through the CANONICAL session-open funnel, not bare
            // engine.loadSession: openSessionFolder pins the active dir and
            // restores the mixer / setlist / UI for the RECOVERED session.
            // Bare loadSession left the previous session's mixer + cues in
            // place, so the next Save/autosave wrote them into the recovered
            // session's files -- corrupting exactly what we recovered.
            // Clear the crash marker only once the session really opened: a
            // failed open (interrupted punch, incomplete move) keeps it listed
            // so the engineer can try again. The list stays up and says why:
            // openSessionFolder put the reason on the status line.
            self->statusLabel.setText ({}, juce::dontSendNotification);
            if (self->openSessionFolder (dir, true) < 0)
            {
                const auto why = self->statusLabel.getText();
                return why.isNotEmpty() ? why : juce::String ("it could not be opened");
            }
            // The marker is what told an older project to rebuild its clips,
            // so they are saved before it goes.
            if (! self->saveSessionStateTo (dir))
            {
                self->showStatus ("Recovered " + dir.getFileName()
                                  + ", but it could not be saved; it stays on the recovery list");
                return "it opened, but could not be saved, so it stays on this list"
                       + (self->lastMetadataSaveError.isNotEmpty() ? " (" + self->lastMetadataSaveError + ")"
                                                                   : juce::String());
            }
            dir.getChildFile ("recording.session").deleteFile();
            self->showStatus ("Recovered: " + dir.getFileName());
            self->updateTransportLabels();
            return {};
        },
        [self] (const juce::File& dir)
        {
            return self != nullptr ? self->removeRecoveredSession (dir) : juce::String ("The app is closing.");
        },
        std::move (closed));
    zynforge::closesForTake (window);
    return true;
}
