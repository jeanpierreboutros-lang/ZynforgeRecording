#include "NewSessionDialog.h"
#include "FloatingLaunch.h"
#include "RecordPosition.h"
#include "../Theme/DialogChrome.h"
#include "../Theme/BrandColors.h"
#include "../Theme/BrandTokens.h"

namespace zynforge
{
    namespace
    {
        // Dialog control styling is shared -- route through DialogChrome so this
        // dialog can't drift away from the rest (it previously re-implemented
        // styleFieldLabel/styleTextField/styleCombo, with off-scale 13/15 pt
        // field fonts). One source of truth: dialog::style*.
        using dialog::styleFieldLabel;
        using dialog::styleCombo;
        inline void styleTextField (juce::TextEditor& t) { dialog::styleTextEditor (t); }

        class Content final : public juce::Component
        {
        public:
            explicit Content (const juce::File& defaultLocation,
                              double            lastSampleRate,
                              CaptureFormat     lastCaptureFormat,
                              NewSessionDialog::ResultCallback cb)
                : storageDir (defaultLocation),
                  callback (std::move (cb))
            {
                // ─── Name ───
                addAndMakeVisible (nameLabel);
                nameLabel.setText ("Name", juce::dontSendNotification);
                styleFieldLabel (nameLabel);

                addAndMakeVisible (nameEditor);
                styleTextField   (nameEditor);
                nameEditor.setText ("Untitled-1", juce::dontSendNotification);
                nameEditor.setSelectAllWhenFocused (true);
                nameEditor.grabKeyboardFocus();
                nameEditor.onReturnKey = [this] { dismiss (true); };   // Enter = Create

                // ─── Storage ───
                addAndMakeVisible (storageLabel);
                storageLabel.setText ("Local Storage:", juce::dontSendNotification);
                styleFieldLabel (storageLabel);

                addAndMakeVisible (pathButton);
                pathButton.setColour (juce::TextButton::buttonColourId, brand::bgElevated);
                pathButton.setColour (juce::TextButton::textColourOffId, brand::textSecondary);
                pathButton.setButtonText (compactPath (storageDir));
                pathButton.setTooltip ("Choose the folder to create the session in.");
                pathButton.onClick = [this] { pickFolder(); };

                // A drive that is not plugged in is said here, as the Welcome
                // says it, and Create waits for it or another folder.
                addAndMakeVisible (driveLabel);
                driveLabel.setFont (brand::type::caption());
                driveLabel.setColour (juce::Label::textColourId, brand::alertAmber);
                showDrive();

                // ─── Section header ───
                addAndMakeVisible (sectionHeader);
                sectionHeader.setText ("v  Session Configuration", juce::dontSendNotification);
                sectionHeader.setFont (brand::type::sectionTitle().withHeight (15.0f));
                sectionHeader.setColour (juce::Label::textColourId, brand::textPrimary);

                // ─── File Type ───
                addAndMakeVisible (fileTypeLabel);
                fileTypeLabel.setText ("File Type", juce::dontSendNotification);
                styleFieldLabel (fileTypeLabel);

                addAndMakeVisible (fileTypeCombo);
                styleCombo (fileTypeCombo);
                fileTypeCombo.addItem ("BWF (.WAV)", 1);
                fileTypeCombo.addItem ("AIFF",       2);
                fileTypeCombo.addItem ("FLAC",       3);
                fileTypeCombo.setSelectedId (fileTypeIdFromFormat (lastCaptureFormat), juce::dontSendNotification);
                fileTypeCombo.onChange = [this] { syncBitDepthForFormat(); };

                // ─── Sample Rate ───
                addAndMakeVisible (sampleRateLabel);
                sampleRateLabel.setText ("Sample Rate", juce::dontSendNotification);
                styleFieldLabel (sampleRateLabel);

                addAndMakeVisible (sampleRateCombo);
                styleCombo (sampleRateCombo);
                static const std::pair<int, const char*> srs[] = {
                    { 1, "44.1 kHz" }, { 2, "48 kHz" }, { 3, "88.2 kHz" },
                    { 4, "96 kHz"   }, { 5, "176.4 kHz" }, { 6, "192 kHz" }
                };
                for (auto& s : srs) sampleRateCombo.addItem (s.second, s.first);
                sampleRateCombo.setSelectedId (sampleRateIdFromHz (lastSampleRate), juce::dontSendNotification);

                // ─── Bit Depth ───
                addAndMakeVisible (bitDepthLabel);
                bitDepthLabel.setText ("Bit Depth", juce::dontSendNotification);
                styleFieldLabel (bitDepthLabel);

                addAndMakeVisible (bitDepthCombo);
                styleCombo (bitDepthCombo);
                bitDepthCombo.addItem ("16-bit",        1);
                bitDepthCombo.addItem ("24-bit",        2);
                bitDepthCombo.addItem ("32-bit float",  3);
                bitDepthCombo.setSelectedId (bitDepthIdFromFormat (lastCaptureFormat), juce::dontSendNotification);

                // ─── Buttons ───
                addAndMakeVisible (cancelButton);
                cancelButton.setButtonText ("Cancel");
                cancelButton.setColour (juce::TextButton::buttonColourId, brand::bgElevated);
                cancelButton.setColour (juce::TextButton::textColourOffId, brand::textPrimary);
                cancelButton.onClick = [this] { dismiss (false); };

                addAndMakeVisible (createButton);
                createButton.setButtonText ("Create");
                dialog::stylePrimary (createButton);
                createButton.onClick = [this] { dismiss (true); };

                // Reconcile the bit-depth list with the INITIAL file type too --
                // onChange only fires on a later edit, so a dialog seeded from a
                // FLAC session would otherwise open still listing "32-bit float"
                // (which formatFrom maps to Flac24: UI says 32f, records 24).
                syncBitDepthForFormat();

                setSize (520, 390);
            }

            void paint (juce::Graphics& g) override
            {
                dialog::paintChrome (g, *this, "NEW SESSION");
            }

            void resized() override
            {
                // Start the body BELOW the 44 px chrome title bar -- otherwise
                // the first field ("Name") draws on top of the "NEW SESSION"
                // title that dialog::paintChrome stamps in that band.
                auto b = getLocalBounds();
                b.removeFromTop (dialog::titleH);
                b = b.reduced (24, 12);

                // Name
                nameLabel.setBounds (b.removeFromTop (18));
                b.removeFromTop (brand::space::xs);
                nameEditor.setBounds (b.removeFromTop (32));
                b.removeFromTop (brand::space::xl);

                // Local Storage row: Local Storage:  [path]
                auto local = b.removeFromTop (brand::space::btnH);
                storageLabel.setBounds (local.removeFromLeft (130));
                local.removeFromLeft (brand::space::xs);
                pathButton.setBounds (local.removeFromLeft (juce::jmin (local.getWidth(), 280)));
                driveLabel.setBounds (b.removeFromTop (18).withTrimmedLeft (130 + brand::space::xs));

                // Section header
                sectionHeader.setBounds (b.removeFromTop (brand::space::ctrlH));
                b.removeFromTop (brand::space::md);

                // Row: File Type / Sample Rate
                auto row1 = b.removeFromTop (54);
                auto colW = (row1.getWidth() - 16) / 2;
                {
                    auto left  = row1.removeFromLeft (colW);
                    fileTypeLabel.setBounds (left.removeFromTop (18));
                    left.removeFromTop (brand::space::xs);
                    fileTypeCombo.setBounds (left.removeFromTop (28));
                }
                row1.removeFromLeft (brand::space::xl);
                {
                    auto right = row1;
                    sampleRateLabel.setBounds (right.removeFromTop (18));
                    right.removeFromTop (brand::space::xs);
                    sampleRateCombo.setBounds (right.removeFromTop (28));
                }
                b.removeFromTop (brand::space::xl);

                // Row: Bit Depth
                auto row2 = b.removeFromTop (54).removeFromLeft (colW);
                bitDepthLabel.setBounds (row2.removeFromTop (18));
                row2.removeFromTop (brand::space::xs);
                bitDepthCombo.setBounds (row2.removeFromTop (28));

                // Footer
                auto footer = getLocalBounds().removeFromBottom (52).reduced (20, 10);
                createButton.setBounds (footer.removeFromRight (96));
                footer.removeFromRight (brand::space::lg);
                cancelButton.setBounds (footer.removeFromRight (96));
            }

        private:
            static int fileTypeIdFromFormat (CaptureFormat f)
            {
                if (f == CaptureFormat::Aiff16 || f == CaptureFormat::Aiff24 || f == CaptureFormat::Aiff32Float) return 2;
                if (f == CaptureFormat::Flac16 || f == CaptureFormat::Flac24)                                   return 3;
                return 1;
            }

            static int bitDepthIdFromFormat (CaptureFormat f)
            {
                switch (f)
                {
                    case CaptureFormat::Wav16:       case CaptureFormat::Aiff16:      case CaptureFormat::Flac16: return 1;
                    case CaptureFormat::Wav24:       case CaptureFormat::Aiff24:      case CaptureFormat::Flac24: return 2;
                    case CaptureFormat::Wav32Float:  case CaptureFormat::Aiff32Float:                             return 3;
                }
                return 2;
            }

            static int sampleRateIdFromHz (double hz)
            {
                // Nearest of the offered rates, not "everything below 44.15k is
                // 44.1k" -- a device running 32 k displayed as 44.1 kHz.
                static const double offered[] = { 44100.0, 48000.0, 88200.0,
                                                  96000.0, 176400.0, 192000.0 };
                int best = 0;
                double bestDist = std::abs (hz - offered[0]);
                for (int i = 1; i < 6; ++i)
                {
                    const double d = std::abs (hz - offered[i]);
                    if (d < bestDist) { bestDist = d; best = i; }
                }
                return best + 1;
            }

            static double hzFromId (int id)
            {
                switch (id)
                {
                    case 1: return 44100.0;
                    case 2: return 48000.0;
                    case 3: return 88200.0;
                    case 4: return 96000.0;
                    case 5: return 176400.0;
                    case 6: return 192000.0;
                }
                return 48000.0;
            }

            static CaptureFormat formatFrom (int fileTypeId, int bitDepthId)
            {
                if (fileTypeId == 2) // AIFF
                {
                    if (bitDepthId == 1) return CaptureFormat::Aiff16;
                    if (bitDepthId == 3) return CaptureFormat::Aiff32Float;
                    return CaptureFormat::Aiff24;
                }
                if (fileTypeId == 3) // FLAC -- no 32-bit float
                {
                    if (bitDepthId == 1) return CaptureFormat::Flac16;
                    return CaptureFormat::Flac24;
                }
                // WAV
                if (bitDepthId == 1) return CaptureFormat::Wav16;
                if (bitDepthId == 3) return CaptureFormat::Wav32Float;
                return CaptureFormat::Wav24;
            }

            void syncBitDepthForFormat()
            {
                // FLAC has no 32-bit float. REMOVE the item when FLAC is picked
                // (the old down-correct only ran on the file-type change, so
                // selecting 32-float AFTER FLAC left the UI showing 32f while
                // formatFrom mapped it to Flac24). Rebuilding is robust either way.
                const bool isFlac = (fileTypeCombo.getSelectedId() == 3);
                const int  prev   = bitDepthCombo.getSelectedId();
                bitDepthCombo.clear (juce::dontSendNotification);
                bitDepthCombo.addItem ("16-bit", 1);
                bitDepthCombo.addItem ("24-bit", 2);
                if (! isFlac) bitDepthCombo.addItem ("32-bit float", 3);
                const bool valid = prev == 1 || prev == 2 || (prev == 3 && ! isFlac);
                bitDepthCombo.setSelectedId (valid ? prev : 2, juce::dontSendNotification);
            }

            void pickFolder()
            {
                folderChooser = std::make_unique<juce::FileChooser> (
                    "Choose where to create the session",
                    storageDir);

                juce::Component::SafePointer<Content> self (this);
                folderChooser->launchAsync (juce::FileBrowserComponent::canSelectDirectories
                                            | juce::FileBrowserComponent::openMode,
                    [self] (const juce::FileChooser& fc)
                {
                    if (self == nullptr) return;
                    const auto chosen = fc.getResult();
                    if (chosen.isDirectory())
                    {
                        self->storageDir = chosen;
                        self->pathButton.setButtonText (compactPath (self->storageDir));
                        self->showDrive();
                    }
                });
            }

            // Whether the folder's drive is there. True when it is.
            bool showDrive()
            {
                const bool missing = folderDriveMissing (storageDir);
                driveLabel.setText (missing ? juce::String ("Drive not connected -- connect it or choose another folder")
                                            : juce::String(),
                                    juce::dontSendNotification);
                return ! missing;
            }

            static juce::String compactPath (const juce::File& f)
            {
                auto p = f.getFullPathName();
                const auto home = juce::File::getSpecialLocation (juce::File::userHomeDirectory).getFullPathName();
                if (p.startsWith (home)) p = "~" + p.substring (home.length());
                if (! p.endsWith ("/")) p += "/";
                return p;
            }

            void dismiss (bool create)
            {
                if (create && ! showDrive()) return;   // stays up: nothing is made on another drive
                if (create && callback)
                {
                    NewSessionDialog::Result r;
                    r.name          = nameEditor.getText().trim().isNotEmpty()
                                          ? nameEditor.getText().trim()
                                          : juce::String ("Untitled-1");
                    r.location      = storageDir;
                    r.captureFormat = formatFrom (fileTypeCombo.getSelectedId(),
                                                  bitDepthCombo.getSelectedId());
                    r.sampleRate    = hzFromId (sampleRateCombo.getSelectedId());
                    // Refused: stays up with what was typed. The status line says why.
                    if (! callback (r)) return;
                }

                if (auto* dw = findParentComponentOfClass<juce::DialogWindow>())
                    dw->exitModalState (create ? 1 : 0);
            }

            juce::File storageDir;
            std::unique_ptr<juce::FileChooser> folderChooser;
            NewSessionDialog::ResultCallback callback;

            juce::Label        nameLabel;
            juce::TextEditor   nameEditor;
            juce::Label        storageLabel;
            juce::TextButton   pathButton;
            juce::Label        driveLabel;
            juce::Label        sectionHeader;
            juce::Label        fileTypeLabel, sampleRateLabel, bitDepthLabel;
            juce::ComboBox     fileTypeCombo, sampleRateCombo, bitDepthCombo;
            juce::TextButton   createButton, cancelButton;

            JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Content)
        };
    }

    void NewSessionDialog::launch (const juce::File& defaultLocation,
                                   double            lastSampleRate,
                                   CaptureFormat     lastCaptureFormat,
                                   ResultCallback    onCreate)
    {
        if (launchForTests) { launchForTests (std::move (onCreate)); return; }
        auto* content = new Content (defaultLocation, lastSampleRate, lastCaptureFormat, std::move (onCreate));

        juce::DialogWindow::LaunchOptions opts;
        opts.dialogTitle                  = "New Session";
        opts.content.setOwned (content);
        opts.dialogBackgroundColour       = brand::bgPanel;
        opts.escapeKeyTriggersCloseButton = true;
        opts.useNativeTitleBar            = true;
        opts.resizable                    = false;
        // A take that starts behind it (desk, OSC, twin, helper) closes it, as if cancelled.
        launchClosesForTake (opts);
    }
}
