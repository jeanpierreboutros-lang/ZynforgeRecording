#include "AudioDeviceDialog.h"
#include "../Theme/BrandColors.h"
#include "../Theme/BrandTokens.h"
#include "../Theme/DialogChrome.h"
#include "FloatingLaunch.h"

namespace zynforge
{
    namespace
    {
        // ─── Reusable labelled card ────────────────────────────────────────
        // A quiet heading + a body area where the caller drops its widgets.
        class Card final : public juce::Component
        {
        public:
            explicit Card (const juce::String& heading) : title (heading) {}

            void paint (juce::Graphics& g) override
            {
                auto r = getLocalBounds().toFloat().reduced (1.0f);

                g.setColour (brand::bgStrip);
                g.fillRoundedRectangle (r, brand::radius::lg);
                g.setColour (brand::borderSubtle);
                g.drawRoundedRectangle (r, brand::radius::lg, 1.0f);

                auto header = r.removeFromTop ((float) kHeadingH);
                g.setColour (brand::textSecondary);
                g.setFont (brand::type::uiLabel());
                g.drawText (title.toUpperCase(),
                            header.withTrimmedLeft (brand::space::md).toNearestInt(),
                            juce::Justification::centredLeft, false);
            }

            juce::Rectangle<int> bodyArea() const
            {
                return getLocalBounds().withTrimmedTop (kHeadingH).reduced (brand::space::md, 0)
                                       .withTrimmedBottom (brand::space::md);
            }

        private:
            static constexpr int kHeadingH = 26;
            juce::String title;
        };

        // ─── Mini input level meter (single bar) ───────────────────────────
        class InputMeter final : public juce::Component, private juce::Timer
        {
        public:
            explicit InputMeter (AudioEngine& eng) : engine (eng)
            {
                engine.setDeviceInputMeterOn (true);
                startTimerHz (24);
            }
            ~InputMeter() override
            {
                stopTimer();
                engine.setDeviceInputMeterOn (false);
            }

            void paint (juce::Graphics& g) override
            {
                auto r = getLocalBounds().toFloat().reduced (1.0f);
                g.setColour (brand::bgDeep);
                g.fillRoundedRectangle (r, brand::radius::sm);

                const float lit = juce::jlimit (0.0f, 1.0f, AudioDeviceDialog::inputMeterLevel (engine));
                auto bar = r.withWidth (r.getWidth() * lit);
                // FLAT: one solid colour, picked by level as every meter picks it.
                g.setColour (brand::meterHeatAtDb (juce::Decibels::gainToDecibels (lit, brand::meterHeat::floorDb)));
                g.fillRoundedRectangle (bar, brand::radius::sm);

                g.setColour (brand::edge);
                g.drawRoundedRectangle (r, brand::radius::sm, 1.0f);
            }

        private:
            void timerCallback() override
            {
                // Sample the peak level. Only repaint when the lit
                // bar would move by at least 1 px (~1.5 % at the
                // dialog's input-meter width). Without this the
                // meter repaints 24 Hz even when the level is
                // perfectly stable.
                const float level = AudioDeviceDialog::inputMeterLevel (engine);
                const float quantised = std::round (juce::jlimit (0.0f, 1.0f, level) * 100.0f) / 100.0f;
                if (std::abs (quantised - lastLevel) >= 0.005f)
                {
                    lastLevel = quantised;
                    repaint();
                }
            }

            AudioEngine& engine;
            float        lastLevel { -1.0f };   // -1 = never painted, force first paint
        };

        // ─── The main dialog content ───────────────────────────────────────
        class DialogContent final : public juce::Component,
                                    private juce::ChangeListener,
                                    private juce::Timer
        {
        public:
            // Modal launchAsync (selfOwned) vs tracked launchFloating: governs
            // how closeWindow() dismisses the window (exitModalState vs hide).
            void setSelfOwned (bool b) noexcept { selfOwned = b; }
            bool isSelfOwned() const noexcept { return selfOwned; }

            explicit DialogContent (AudioEngine& eng)
                : engine (eng),
                  outputCard  ("Output"),
                  inputCard   ("Input"),
                  rateCard    ("Sample Rate"),
                  bufferCard  ("Buffer Size"),
                  monitorCard ("Monitor Bus"),
                  inputMeter (eng)
            {
                auto& dm = engine.getDeviceManager();
                snapshot = dm.createStateXml();
                // createStateXml() is null until an explicit setAudioDeviceSetup
                // has run since boot, so on FIRST use of this panel Cancel had no
                // snapshot to revert to. Capture the live setup as a fallback.
                origSetup = dm.getAudioDeviceSetup();
                origMasterL = engine.getMasterOutputL();
                origMasterR = engine.getMasterOutputR();
                dm.addChangeListener (this);
                // Slow watch on the RECORDING state only. This panel is a
                // non-modal floating window, so a take can start (or stop)
                // while it's open; without this the enable/grey state set in
                // refreshAll would be whatever it was when the panel opened.
                startTimerHz (4);

                auto styleCombo = [] (juce::ComboBox& c)
                {
                    c.setColour (juce::ComboBox::backgroundColourId, brand::bgDeep);
                    c.setColour (juce::ComboBox::outlineColourId,    brand::edge);
                    c.setColour (juce::ComboBox::textColourId,       brand::textPrimary);
                    c.setColour (juce::ComboBox::arrowColourId,      brand::textTertiary);
                };
                styleCombo (outputBox);
                styleCombo (inputBox);
                styleCombo (rateBox);
                styleCombo (bufferBox);
                styleCombo (monitorOutLBox);

                outputBox.onChange     = [this] { onDeviceChanged (false); };
                inputBox .onChange     = [this] { onDeviceChanged (true);  };
                rateBox  .onChange     = [this] { onSampleRateChanged();   };
                bufferBox.onChange     = [this] { onBufferSizeChanged();   };
                monitorOutLBox.onChange = [this] { onMonitorOutChanged(); };

                addAndMakeVisible (outputCard);
                addAndMakeVisible (inputCard);
                addAndMakeVisible (rateCard);
                addAndMakeVisible (bufferCard);
                addAndMakeVisible (monitorCard);
                addAndMakeVisible (outputBox);
                addAndMakeVisible (inputBox);
                addAndMakeVisible (rateBox);
                addAndMakeVisible (bufferBox);
                // One stereo-pair picker for the monitor bus (e.g. "Out 1-2"):
                // the monitor is always a stereo pair.
                addAndMakeVisible (monitorOutLBox);

                monitorLLabel.setText ("Monitor Output (stereo pair)", juce::dontSendNotification);
                monitorLLabel.setFont (brand::type::caption());
                monitorLLabel.setColour (juce::Label::textColourId, brand::textTertiary);
                addAndMakeVisible (monitorLLabel);

                outChanLabel.setText ("Active outputs:", juce::dontSendNotification);
                inChanLabel .setText ("Active inputs:",  juce::dontSendNotification);
                outChanValue.setText ("--", juce::dontSendNotification);
                inChanValue .setText ("--", juce::dontSendNotification);
                for (auto* l : { &outChanLabel, &inChanLabel })
                {
                    l->setFont (brand::type::caption());
                    l->setColour (juce::Label::textColourId, brand::textTertiary);
                    addAndMakeVisible (*l);
                }
                // Recessed boxed field -- bgDeep body + edge outline, the
                // same finish as the device combos above, so the active
                // channel list reads as a contained value rather than
                // free text that clips at the card edge.
                for (auto* l : { &outChanValue, &inChanValue })
                {
                    l->setFont (brand::type::mono (brand::type::h_caption, true));
                    l->setColour (juce::Label::textColourId,       brand::textPrimary);
                    l->setColour (juce::Label::backgroundColourId, brand::bgDeep);
                    l->setColour (juce::Label::outlineColourId,    brand::edge);
                    l->setJustificationType (juce::Justification::centredLeft);
                    l->setBorderSize (juce::BorderSize<int> (2, brand::space::sm, 2, brand::space::sm));
                    l->setMinimumHorizontalScale (0.85f);
                    addAndMakeVisible (*l);
                }

                addAndMakeVisible (inputMeter);

                testButton.setTooltip ("Play a one-second 440 Hz tone on the monitor pair only. Master MUTE silences it.");
                dialog::styleSecondary (testButton);
                testButton.onClick = [this]
                {
                    const auto refusal = engine.playTestTone();
                    statusLabel.setText (refusal.isNotEmpty() ? refusal : juce::String ("Test tone on the monitor pair"),
                                         juce::dontSendNotification);
                };
                addAndMakeVisible (testButton);

                {
                    // Apply is a choice, so it has to be clear what it replaces.
                    const auto state = engine.getDeviceState();
                    statusLabel.setText (state.verdict == devicechoice::Verdict::chosenMissing
                                             ? state.chosen + " is not connected. Apply keeps this instead."
                                             : juce::String ("Pick a device, sample rate and buffer -- then Apply."),
                                         juce::dontSendNotification);
                }
                statusLabel.setJustificationType (juce::Justification::centredLeft);
                statusLabel.setColour (juce::Label::textColourId, brand::textTertiary);
                statusLabel.setFont (brand::type::statusBar());
                addAndMakeVisible (statusLabel);

                dialog::stylePrimary (applyButton);
                applyButton.onClick = [this] { applyAndClose(); };
                addAndMakeVisible (applyButton);

                cancelButton.setColour (juce::TextButton::buttonColourId, brand::bgElevated);
                cancelButton.setColour (juce::TextButton::textColourOffId, brand::textSecondary);
                cancelButton.onClick = [this] { cancelAndClose(); };
                addAndMakeVisible (cancelButton);

                refreshAll();
                setSize (640, dialog::titleH + kDeviceCardH + kSingleCardH + kMonitorCardH + 2 * kCardGap
                                  + 2 * brand::space::sm + dialog::footerH);
            }

            ~DialogContent() override
            {
                stopTimer();
                engine.getDeviceManager().removeChangeListener (this);

                // Cancel/ESC/close -> also revert the LIVE-applied monitor bus,
                // but only the pair THIS panel set, still standing: the MASTER
                // strip may have moved the mix since, and that stays. Never
                // under a take, which keeps the monitor it rolls with.
                if (! applied && panelChangedMaster && ! engine.isRecording()
                    && engine.getMasterOutputL() == panelMasterL && engine.getMasterOutputR() == panelMasterR)
                    engine.setMasterOutputs (origMasterL, origMasterR);

                // The revert below RESTARTS the device, which would stop a take
                // just as surely as an apply would. If a recording is rolling
                // (the panel can be closed while armed), leave the device
                // exactly as it is -- protecting the take beats restoring a
                // setting the engineer can put back afterwards.
                // Revert only what THIS panel changed, and only if nothing else
                // (Session Format, New Session, the Welcome screen) has set the
                // device since: restoring the open-time snapshot over that
                // would leave the device at a rate the session doesn't use.
                if (! applied && ! engine.isRecording() && panelChangedDevice
                    && engine.getDeviceManager().getAudioDeviceSetup() == panelSetup)
                {
                    if (snapshot != nullptr)
                        // Restore with the SAME channel counts the app boots with
                        // (AudioEngine::kDeviceChannels in and out). Passing 0 inputs here
                        // made JUCE enable "the first 0" input channels when the
                        // snapshot XML carried no explicit mask (it never does),
                        // so a Cancel/ESC on the DEVICE panel killed every input
                        // until relaunch -- dead meters, silent recordings.
                        engine.getDeviceManager().initialise (AudioEngine::kDeviceChannels, AudioEngine::kDeviceChannels,
                                                              snapshot.get(), true);
                    else
                        // No snapshot (first use since boot): revert the live
                        // device/rate/buffer change via the captured setup.
                        engine.getDeviceManager().setAudioDeviceSetup (origSetup, true);
                }
            }

            // EVERY path in this panel that reconfigures the device goes through
            // here first. setAudioDeviceSetup()/initialise() RESTART the device,
            // and AudioEngine::audioDeviceStopped -> recorder.release() ->
            // stopRecording(): so nudging the buffer-size combo mid-show
            // silently ENDED the take. The panel is a non-modal floating window
            // and can already be open when RECORD is pressed, so guarding the
            // launch alone isn't enough -- the guard has to be here, on the
            // mutation.
            void timerCallback() override
            {
                const bool rec = engine.isRecording();
                if (rec == lastRecording) return;   // change-gated: no work while idle
                lastRecording = rec;
                refreshAll();                       // re-applies the enable/grey state
                if (rec)
                    statusLabel.setText ("Recording -- device settings are locked until the take ends.",
                                         juce::dontSendNotification);
            }

            bool blockedWhileRecording()
            {
                if (! engine.isRecording()) return false;
                statusLabel.setText ("Recording -- stop the take before changing the audio device.",
                                     juce::dontSendNotification);
                refreshAll();   // snap the combos back to the live device
                return true;
            }

            void paint (juce::Graphics& g) override
            {
                dialog::paintChrome (g, *this, "AUDIO DEVICE");
            }

            void resized() override
            {
                auto r = getLocalBounds();
                r.removeFromTop (44);
                auto footer = r.removeFromBottom (60).reduced (brand::space::md);
                r.reduce (brand::space::md, brand::space::sm);

                // 3-row card layout, each row as tall as its controls:
                //   row 1: Output | Input
                //   row 2: Sample Rate | Buffer Size
                //   row 3: Monitor Bus (full width)
                const int rowGap = kCardGap;
                auto topRow = r.removeFromTop (kDeviceCardH);
                r.removeFromTop (rowGap);
                auto midRow = r.removeFromTop (kSingleCardH);
                r.removeFromTop (rowGap);
                auto monRow = r.removeFromTop (kMonitorCardH);

                const int half = (topRow.getWidth() - rowGap) / 2;
                outputCard.setBounds (topRow.removeFromLeft (half));
                topRow.removeFromLeft (rowGap);
                inputCard .setBounds (topRow);

                rateCard  .setBounds (midRow.removeFromLeft (half));
                midRow.removeFromLeft (rowGap);
                bufferCard.setBounds (midRow);

                monitorCard.setBounds (monRow);

                // Card contents
                auto outBody = outputCard.bodyArea().translated (outputCard.getX(), outputCard.getY());
                outputBox   .setBounds (outBody.removeFromTop (brand::space::ctrlH));
                outBody.removeFromTop (brand::space::sm);
                outChanLabel.setBounds (outBody.removeFromTop (brand::space::xl).withWidth (110));
                outChanValue.setBounds (outBody.removeFromTop (brand::space::ctrlH));
                outBody.removeFromTop (brand::space::xs);
                testButton  .setBounds (outBody.removeFromTop (brand::space::btnH).reduced (0, 0));

                auto inBody = inputCard.bodyArea().translated (inputCard.getX(), inputCard.getY());
                inputBox   .setBounds (inBody.removeFromTop (brand::space::ctrlH));
                inBody.removeFromTop (brand::space::sm);
                inChanLabel.setBounds (inBody.removeFromTop (brand::space::xl).withWidth (110));
                inChanValue.setBounds (inBody.removeFromTop (brand::space::ctrlH));
                inBody.removeFromTop (brand::space::xs);
                inputMeter .setBounds (inBody.removeFromTop (14));

                auto rateBody = rateCard.bodyArea().translated (rateCard.getX(), rateCard.getY());
                rateBox  .setBounds (rateBody.removeFromTop (brand::space::ctrlH));

                auto bufBody = bufferCard.bodyArea().translated (bufferCard.getX(), bufferCard.getY());
                bufferBox.setBounds (bufBody.removeFromTop (brand::space::ctrlH));

                // Monitor card -- a single full-width stereo-pair picker that
                // drives engine.setMasterOutputs (master sum and click follow it).
                auto monBody = monitorCard.bodyArea().translated (monitorCard.getX(),
                                                                  monitorCard.getY());
                monitorLLabel  .setBounds (monBody.removeFromTop (brand::space::xl));
                monitorOutLBox .setBounds (monBody.removeFromTop (brand::space::ctrlH));

                applyButton .setBounds (footer.removeFromRight (110).reduced (0, brand::space::xs));
                footer.removeFromRight (brand::space::sm);
                cancelButton.setBounds (footer.removeFromRight (90).reduced (0, brand::space::xs));
                footer.removeFromRight (brand::space::md);
                statusLabel.setBounds (footer);
            }

        private:
            static constexpr int kCardGap      = brand::space::sm;
            static constexpr int kDeviceCardH  = 132;
            static constexpr int kSingleCardH  = 58;
            static constexpr int kMonitorCardH = 76;

            void changeListenerCallback (juce::ChangeBroadcaster*) override
            {
                refreshAll();
            }

            void refreshAll()
            {
                if (refreshing) return;
                const juce::ScopedValueSetter<bool> guard (refreshing, true);

                // Grey the device-reconfiguring controls while a take is
                // rolling, so the refusal is VISIBLE before it's triggered
                // rather than only after. The monitor-bus picker stays live:
                // it's atomics + prefs, it never restarts the device.
                const bool rec = engine.isRecording();
                outputBox.setEnabled (! rec);
                inputBox .setEnabled (! rec);
                rateBox  .setEnabled (! rec);
                bufferBox.setEnabled (! rec);
                testButton.setEnabled (! rec);
                // Apply saves what is open as the choice, and under a take that
                // is the take's device, after a ride-through its input alone
                // (DLG-03). Cancel and the close box still close the panel.
                applyButton.setEnabled (! rec);

                auto& dm = engine.getDeviceManager();
                auto* type = dm.getCurrentDeviceTypeObject();
                if (type == nullptr) return;
                juce::AudioDeviceManager::AudioDeviceSetup setup;
                dm.getAudioDeviceSetup (setup);

                // Output devices
                outputBox.clear (juce::dontSendNotification);
                const auto outNames = type->getDeviceNames (false);
                for (int i = 0; i < outNames.size(); ++i)
                    outputBox.addItem (outNames[i], i + 1);
                outputBox.setSelectedId (
                    juce::jmax (1, outNames.indexOf (setup.outputDeviceName) + 1),
                    juce::dontSendNotification);

                // Input devices
                inputBox.clear (juce::dontSendNotification);
                const auto inNames = type->getDeviceNames (true);
                inputBox.addItem ("(none)", 1);
                for (int i = 0; i < inNames.size(); ++i)
                    inputBox.addItem (inNames[i], i + 2);
                const int selectedInputId = setup.inputDeviceName.isEmpty()
                                            ? 1
                                            : inNames.indexOf (setup.inputDeviceName) + 2;
                inputBox.setSelectedId (juce::jmax (1, selectedInputId),
                                        juce::dontSendNotification);

                // Sample rate + buffer come from the active device
                rateBox  .clear (juce::dontSendNotification);
                bufferBox.clear (juce::dontSendNotification);
                if (auto* dev = dm.getCurrentAudioDevice())
                {
                    const auto rates = dev->getAvailableSampleRates();
                    for (int i = 0; i < rates.size(); ++i)
                        rateBox.addItem (juce::String (juce::roundToInt (rates[i])) + " Hz",
                                         i + 1);
                    const int rateIdx = rates.indexOf (setup.sampleRate);
                    rateBox.setSelectedId (juce::jmax (1, rateIdx + 1), juce::dontSendNotification);

                    const auto buffers = dev->getAvailableBufferSizes();
                    for (int i = 0; i < buffers.size(); ++i)
                    {
                        const double ms = 1000.0 * buffers[i] / juce::jmax (1.0, setup.sampleRate);
                        bufferBox.addItem (juce::String (buffers[i]) + " samples ("
                                           + juce::String (ms, 1) + " ms)",
                                           i + 1);
                    }
                    const int bufIdx = buffers.indexOf (setup.bufferSize);
                    bufferBox.setSelectedId (juce::jmax (1, bufIdx + 1), juce::dontSendNotification);

                    outChanValue.setText (channelsToString (dev->getActiveOutputChannels()),
                                          juce::dontSendNotification);
                    inChanValue .setText (channelsToString (dev->getActiveInputChannels()),
                                          juce::dontSendNotification);

                    // Single stereo-pair picker: list output pairs (Out 1-2,
                    // Out 3-4, ...). The item id is the LEFT channel (1-based);
                    // the right channel is always left+1. Select the pair that
                    // holds the current monitor left output.
                    monitorOutLBox.clear (juce::dontSendNotification);
                    const auto active = dev->getActiveOutputChannels();
                    const int numOut  = dev->getOutputChannelNames().size();
                    for (int i = 0; i + 1 < numOut; i += 2)
                    {
                        const bool live = active[i] || active[i + 1];
                        const auto label = "Out " + juce::String (i + 1) + "-" + juce::String (i + 2)
                                         + (live ? juce::String() : juce::String (" (off)"));
                        monitorOutLBox.addItem (label, i + 1);   // id = left ch (1-based)
                    }
                    monitorOutLBox.addItem ("Off (no output)", kMonitorOffId);
                    const int pairLeft = (engine.getMasterOutputL() / 2) * 2;   // even left of the pair
                    monitorOutLBox.setSelectedId (engine.getMasterOutputL() < 0 ? kMonitorOffId
                                                                                : juce::jmax (1, pairLeft + 1),
                                                  juce::dontSendNotification);
                }
                else
                {
                    outChanValue.setText ("--", juce::dontSendNotification);
                    inChanValue .setText ("--", juce::dontSendNotification);
                    monitorOutLBox.clear (juce::dontSendNotification);
                }
            }

            void onMonitorOutChanged()
            {
                if (refreshing) return;
                if (monitorOutLBox.getSelectedId() == kMonitorOffId)
                {
                    engine.setMasterOutputs (-1, -1);
                    notePanelMaster();
                    statusLabel.setText ("Monitor bus -> no output", juce::dontSendNotification);
                    return;
                }
                const int l = juce::jmax (0, monitorOutLBox.getSelectedId() - 1);
                const int r = l + 1;   // stereo pair: right is always left + 1
                engine.setMasterOutputs (l, r);
                notePanelMaster();
                statusLabel.setText (
                    "Monitor bus -> Out " + juce::String (l + 1)
                    + "-" + juce::String (r + 1),
                    juce::dontSendNotification);
            }

            // Collapse the active-channel bitmask into compact ranges plus
            // a total count, e.g. "1-64  (64 ch)" or "1-8, 17-24  (16 ch)".
            // A Dante card exposes 64+ channels; the old comma-joined list
            // overran the single-line field and clipped to "...".
            static juce::String channelsToString (const juce::BigInteger& bits)
            {
                juce::StringArray ranges;
                int total = 0;
                for (int i = 0; i < AudioEngine::kDeviceChannels; )
                {
                    if (! bits[i]) { ++i; continue; }
                    const int start = i;
                    while (i < AudioEngine::kDeviceChannels && bits[i]) { ++total; ++i; }
                    const int end = i - 1;
                    ranges.add (start == end
                                    ? juce::String (start + 1)
                                    : juce::String (start + 1) + "-" + juce::String (end + 1));
                }
                if (total == 0) return "none";
                return ranges.joinIntoString (", ") + "  (" + juce::String (total) + " ch)";
            }

            void onDeviceChanged (bool isInput)
            {
                if (refreshing) return;
                if (blockedWhileRecording()) return;
                auto& dm = engine.getDeviceManager();
                juce::AudioDeviceManager::AudioDeviceSetup setup;
                dm.getAudioDeviceSetup (setup);

                if (isInput)
                {
                    const int id = inputBox.getSelectedId();
                    if (id <= 1)
                    {
                        setup.inputDeviceName = {};
                    }
                    else
                    {
                        auto* type = dm.getCurrentDeviceTypeObject();
                        if (type != nullptr)
                            setup.inputDeviceName = type->getDeviceNames (true)[id - 2];
                    }
                    setup.useDefaultInputChannels = true;
                }
                else
                {
                    auto* type = dm.getCurrentDeviceTypeObject();
                    if (type != nullptr)
                        setup.outputDeviceName = type->getDeviceNames (false)[outputBox.getSelectedId() - 1];
                    setup.useDefaultOutputChannels = true;
                }

                const auto err = dm.setAudioDeviceSetup (setup, true);
                notePanelSetup();
                statusLabel.setText (err.isEmpty() ? juce::String ("Device set -- Apply to keep it.")
                                                  : err,
                                     juce::dontSendNotification);
            }

            void onSampleRateChanged()
            {
                if (refreshing) return;
                if (blockedWhileRecording()) return;
                auto& dm = engine.getDeviceManager();
                juce::AudioDeviceManager::AudioDeviceSetup setup;
                dm.getAudioDeviceSetup (setup);
                if (auto* dev = dm.getCurrentAudioDevice())
                {
                    const auto rates = dev->getAvailableSampleRates();
                    const int idx = rateBox.getSelectedId() - 1;
                    if (idx >= 0 && idx < rates.size())
                        setup.sampleRate = rates[idx];
                }
                dm.setAudioDeviceSetup (setup, true);
                notePanelSetup();
            }

            void onBufferSizeChanged()
            {
                if (refreshing) return;
                if (blockedWhileRecording()) return;
                auto& dm = engine.getDeviceManager();
                juce::AudioDeviceManager::AudioDeviceSetup setup;
                dm.getAudioDeviceSetup (setup);
                if (auto* dev = dm.getCurrentAudioDevice())
                {
                    const auto buffers = dev->getAvailableBufferSizes();
                    const int idx = bufferBox.getSelectedId() - 1;
                    if (idx >= 0 && idx < buffers.size())
                        setup.bufferSize = buffers[idx];
                }
                dm.setAudioDeviceSetup (setup, true);
                notePanelSetup();
            }

            void notePanelMaster()
            {
                panelChangedMaster = true;
                panelMasterL = engine.getMasterOutputL();
                panelMasterR = engine.getMasterOutputR();
            }

            void notePanelSetup()
            {
                panelChangedDevice = true;
                engine.getDeviceManager().getAudioDeviceSetup (panelSetup);
            }

            // Close correctly for BOTH launch modes. The tracked floating
            // dialog (launchFloating) is NOT modal: exitModalState is a no-op,
            // so we hide it and MainComponent's 10 Hz reaper (syncTab) deletes
            // it + clears the DEVICE tab light. The selfOwned dialog is
            // application-MODAL (launchAsync) and self-deleting on dismiss:
            // setVisible(false) would hide it WITHOUT exiting modal state,
            // freezing the whole app behind an invisible modal window, so it
            // must exitModalState (which also runs the dtor snapshot restore).
            void closeWindow()
            {
                if (auto* dw = findParentComponentOfClass<juce::DialogWindow>())
                {
                    if (selfOwned) dw->exitModalState (0);   // dismiss + self-delete
                    else           dw->setVisible (false);   // reaper deletes it
                }
            }
            void applyAndClose()
            {
                // Greyed during a take; a press that gets here anyway (Return)
                // is refused on the status line, and nothing is saved.
                if (blockedWhileRecording() || ! engine.noteChosenDevice()) return;
                applied = true;
                closeWindow();
            }
            void cancelAndClose() { applied = false; closeWindow(); }

            AudioEngine& engine;

            Card outputCard, inputCard, rateCard, bufferCard, monitorCard;
            juce::ComboBox outputBox, inputBox, rateBox, bufferBox;
            static constexpr int kMonitorOffId = 100000;   // past any device's channel count
            juce::ComboBox monitorOutLBox;
            juce::Label    outChanLabel, outChanValue, inChanLabel, inChanValue;
            juce::Label    monitorLLabel;
            InputMeter     inputMeter;
            juce::TextButton testButton   { "Test" };
            juce::TextButton applyButton  { "Apply" };
            juce::TextButton cancelButton { "Cancel" };
            juce::Label      statusLabel;
            bool             selfOwned { false };   // true => modal launchAsync (close via exitModalState)
            std::unique_ptr<juce::XmlElement> snapshot;
            juce::AudioDeviceManager::AudioDeviceSetup origSetup;   // Cancel fallback when snapshot is null (first boot)
            // Monitor-bus routing is applied + persisted LIVE on change, but the
            // Cancel path only reverted the device snapshot -- so a test flip of
            // the monitor output survived Cancel (and relaunch). Capture it at
            // open and restore on Cancel too.
            int origMasterL { 0 }, origMasterR { 1 };
            bool panelChangedMaster { false };              // see ~DialogContent
            int panelMasterL { 0 }, panelMasterR { 1 };     // the pair this panel last set
            bool applied    { false };
            bool panelChangedDevice { false };                       // see ~DialogContent
            juce::AudioDeviceManager::AudioDeviceSetup panelSetup;   // the setup this panel last set
            bool refreshing { false };
            bool lastRecording { false };
        };
    }

    // The single live device dialog, if any. Two entry points can open this
    // panel -- the toolbar DEVICE button (tracked floating) and the PatchPage
    // "no audio device" placeholder (self-owned modal) -- and each DialogContent
    // snapshots the device state + registers a ChangeListener in its ctor.
    // Two live at once means Cancel on each double-restores the device (they
    // fight over initialise(...)), so we allow only ONE. Auto-nulls when
    // the dialog is destroyed (SafePointer), covering both close paths.
    static juce::Component::SafePointer<DialogContent> s_liveDeviceDialog;

    bool AudioDeviceDialog::isOpen() { return s_liveDeviceDialog.getComponent() != nullptr; }

    // The device's inputs, read in the callback while the meter is up. Strip
    // meters would be dead with no strip, and show playback during VSC.
    float AudioDeviceDialog::inputMeterLevel (AudioEngine& engine)
    {
        return engine.getDeviceInputPeak();
    }

    void AudioDeviceDialog::closeSelfOwned()
    {
        if (auto* live = s_liveDeviceDialog.getComponent())
            if (live->isSelfOwned())
                delete live->findParentComponentOfClass<juce::DialogWindow>();
    }

    juce::DialogWindow* AudioDeviceDialog::launch (AudioEngine& engine, bool selfOwned)
    {
        // Single-instance: if a device dialog is already up, surface it instead
        // of stacking a second (whichever path asked). Return nullptr so no
        // caller starts tracking a dialog it didn't create -- the floating
        // toolbar path only launches when its own SafePointer is null, and the
        // self-owned path discards the return anyway.
        if (auto* live = s_liveDeviceDialog.getComponent())
        {
            if (auto* dw = live->findParentComponentOfClass<juce::DialogWindow>())
                dw->toFront (true);
            return nullptr;
        }

        auto content = std::make_unique<DialogContent> (engine);
        content->setSelfOwned (selfOwned);   // so its close path exitModalStates the modal launchAsync window
        s_liveDeviceDialog = content.get();  // track the one live instance

        juce::DialogWindow::LaunchOptions opts;
        opts.dialogTitle                  = "Audio Device";
        opts.content.setOwned (content.release());
        opts.dialogBackgroundColour       = brand::bgPanel;
        opts.escapeKeyTriggersCloseButton = true;
        opts.useNativeTitleBar            = true;
        opts.resizable                    = true;
        if (selfOwned)
        {
            // Self-deleting on close (dtor -> snapshot + monitor-bus restore).
            // For callers with no way to track/reap the window. It is modal,
            // and closing it is Cancel, which changes nothing under a take:
            // a take that starts behind it closes it.
            launchClosesForTake (opts);
            return nullptr;
        }
        return launchFloating (opts);   // non-modal so the DEVICE tab can toggle it
    }
}
