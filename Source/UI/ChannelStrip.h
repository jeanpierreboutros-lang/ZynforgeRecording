#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include "../Audio/TrackState.h"
#include "FineFader.h"
#include "LedMeter.h"
#include "LeftClickOnly.h"
#include "RenameLabel.h"
#include "RoutingCombo.h"
#include "StripAlarm.h"

#include <functional>
#include <memory>

namespace zynforge
{
    class MixerFixTests;
    class UiFixTests;
    class Design20261117StripTests;
    class Fix20261122StripTests;
    class Fix20261124MixerTests;
    class Fix20261205MixerTests;

    class ChannelStrip final : public juce::Component
    {
    public:
        using ColourCallback = std::function<void (juce::Colour)>;
        using NameCallback   = std::function<void (juce::String)>;
        using FloatCallback  = std::function<void (float)>;
        using IntCallback    = std::function<void (int)>;

        // Optional callbacks for context-menu actions that go beyond a
        // single strip's state (delete / add / stereo link). The strip
        // doesn't know about the engine; MainComponent wires these.
        using VoidCallback = std::function<void()>;

        ChannelStrip (int index, TrackState& state,
                      ColourCallback onColourPicked  = {},
                      NameCallback   onRename        = {},
                      FloatCallback  onGainDb        = {},
                      FloatCallback  onPan           = {},
                      IntCallback    onInputRouted   = {},
                      IntCallback    onOutputRouted  = {},
                      TrackState*    stereoPartner   = nullptr,
                      FloatCallback  onPanR          = {});
        ~ChannelStrip() override;

        void setMenuCallbacks (VoidCallback onDelete,
                               VoidCallback onAdd,
                               VoidCallback onLinkStereo);

        // Populate routing combo boxes -- call after device topology changes.
        void setAvailableInputs  (int n);
        void setAvailableOutputs (int n);

        // Re-reads TrackState routing atomics and updates the combo
        // selection without firing onChange. Used to keep the strip
        // combos in sync when the PATCH page mutates routing.
        void refreshRoutingSelection();

        // A take is on disk: an armed R lifts to armRollFill for its length.
        // Nothing else on the strip changes (no spine light, no motion).
        void setTakeRolling (bool rolling);

        // The dead-channel alarm on this strip, from MainComponent's 10 Hz tick.
        // Lost: a red outline, a red header band and INPUT LOST under the input.
        // NoSignal: an amber NO SIGNAL tag only. Static; repaints only on a change.
        void setInputAlarm (stripalarm::Level level);
        stripalarm::Level getInputAlarm() const noexcept { return inputAlarm; }
        void paintOverChildren (juce::Graphics&) override;

        // Re-reads name + colour from TrackState so changes made in the
        // EDIT view (rename, colour swatch) propagate back to the mixer.
        void refreshAppearance();

        void mouseDown (const juce::MouseEvent&) override;

        // Multi-select state. Shift/Cmd-clicking the strip header
        // toggles selection through onToggleSelection so the host
        // (MainComponent) can build a set of selected strips for
        // bulk actions (delete / colour).
        void setSelected (bool isSelected);
        bool isSelected() const noexcept { return selected; }
        int  getStripIndex() const noexcept { return stripIndex; }
        bool isStereo()     const noexcept { return pairState != nullptr; }
        // Every control, and a fader tall enough to be moved. Below kStackBelowW
        // the buttons stack, which takes another 54 px.
        static constexpr int kStackBelowW = 78;
        static constexpr int heightNeededAt (int width) noexcept
        {
            return (width < kStackBelowW ? kHeightAboveFader + 54 : kHeightAboveFader) + kMinFaderH;
        }
        // Asks the host; the strip stays live until the answer comes.
        void requestDelete() { if (deleteCb) deleteCb(); }
        std::function<void (bool /*additive*/)> onToggleSelection;

        // Tab / Shift+Tab in the name field: ask the host to commit and
        // open the next / previous strip's name editor (shiftDown =
        // previous). MainComponent wires this to walk the strip list.
        std::function<void (int /*fromStripIndex*/, bool /*shiftDown*/)> onTabRename;

        // Open this strip's inline name editor (scrolling it into view is
        // the host's job). Used as the Tab-rename destination.
        void beginRename() { openRenameDialog(); }

        // Fired when the engineer assigns this strip to an Edit
        // Group (-1 = unlinked). Host wires to engine.setTrackEditGroup
        // so the assignment persists.
        IntCallback onEditGroupChanged;

        // Right-click > Convert to Stereo on a mono strip: the host makes this
        // strip a stereo strip in place (MainComponent::convertStripToStereo),
        // or says on the status line why it can't. Not offered on a stereo strip.
        VoidCallback onConvertToStereo;

        // The engine applies both, so a stereo strip's two halves move as one.
        std::function<void (bool)> onStreamSendChanged;

        // Pro Tools-style Edit Group broadcast hook. Fired after the
        // user toggles arm / monitor / mute / solo, so the host can
        // mirror the new value to every other strip in the same
        // edit group. The strip passes its own track index; the host
        // looks up the group + peers via the engine.
        std::function<void (int /*srcTrackIndex*/)> onAfterArmedToggle;
        std::function<bool()> canChangeArm;
        // Asked before the colour picker opens: it is modal, and over a take it
        // would stand in front of STOP.
        std::function<bool()> canOpenColourPicker;
        std::function<void (int /*srcTrackIndex*/)> onAfterMonitorToggle;
        std::function<void (int /*srcTrackIndex*/)> onAfterMuteToggle;
        std::function<void (int /*srcTrackIndex*/)> onAfterSoloToggle;

        juce::Colour getResolvedColour() const;

        // Called just before the strip's backing TrackState is destroyed
        // (an in-strip right-click Delete runs engine.removeStripAt, which
        // frees the TrackState while this ChannelStrip + its 10 Hz StripTimer
        // live on until the next rebuild ~100 ms later). Stops the timer and
        // marks the strip invalid so StripTimer::timerCallback can never
        // dereference the freed TrackState&.
        void invalidate();

        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseEnter (const juce::MouseEvent&) override;
        void mouseExit  (const juce::MouseEvent&) override;

    private:
        friend class zynforge::MixerFixTests;
        friend class zynforge::UiFixTests;
        friend class zynforge::Design20261117StripTests;
        friend class zynforge::Fix20261122StripTests;
        friend class zynforge::Fix20261124MixerTests;
        friend class zynforge::Fix20261205MixerTests;
        // The header plate: id row (number + chip) over the name row.
        static constexpr int kIdRowH   = 12;
        static constexpr int kNameRowH = 22;
        static constexpr int kHeaderH  = kIdRowH + kNameRowH + 8;
        static constexpr int kFaderValueH = 14;
        static constexpr int kMinFaderW   = 18;
        static constexpr int kMinFaderH   = 110;
        static constexpr int kHeightAboveFader = 265;
        // From this width up (every M and L strip) the number, scales and
        // readouts are 11 pt; below it they keep 10, the type scale's floor.
        static constexpr int kReadableW = 70;

        juce::Rectangle<int> contentArea() const;
        juce::Rectangle<int> numberBounds() const;
        juce::Font readoutFont (bool bold) const;   // number, ruler 0, clip count
        juce::Font scaleFont() const;               // the meter's dBFS scale

        // The fader's ruler: a tick at each of these fader values, and only
        // unity labelled -- the meter's dBFS scale is the one labelled scale.
        static constexpr int kFaderMarksDb[] = { 12, 6, 0, -5, -10, -15, -20, -30, -40, -60 };
        static juce::String faderMarkLabel (int dB) { return dB == 0 ? juce::String ("0") : juce::String(); }
        juce::Component* faderRuler() const noexcept;
        juce::Font faderRulerFont() const;
        void showFaderValue();
        void showPanText();
        void ensureRoutingItem (juce::ComboBox&, int deviceChannel, int deviceChannels, const char* prefix);

        bool hovered { false };
        // Tracks whether an edit-group badge is currently shown so
        // the slow poll can re-lay-out the name label (which reserves room for
        // the badge) the moment an assignment changes. -1 = uninitialised.
        int  lastBadgeShown { -1 };

        class Swatch;

        void openColourPicker();
        void openRenameDialog();
        void showContextMenu();

        int          stripIndex;
        TrackState&  state;
        // Keeps `state` valid after the recorder drops it, until this
        // surface is rebuilt. Empty for a TrackState the recorder doesn't own.
        const std::shared_ptr<TrackState> keepAlive;
        TrackState*  pairState { nullptr };   // R partner when this is a stereo strip
        int          availableInputs { 0 };   // device inputs, from setAvailableInputs
        int          availableOutputs { 0 };  // device outputs, from setAvailableOutputs
        juce::Colour personality;
        ColourCallback colourCb;
        NameCallback   renameCb;
        FloatCallback  gainCb;
        FloatCallback  panCb;
        FloatCallback  panRCb;
        IntCallback    inputCb;
        IntCallback    outputCb;
        VoidCallback   deleteCb;
        VoidCallback   addCb;
        VoidCallback   linkStereoCb;

        class DbRuler;
        std::unique_ptr<DbRuler> dbRuler;

        RenameLabel   nameLabel;
        juce::Label   outLabel;
        RoutingCombo  inputCombo;
        RoutingCombo  outputCombo;
        // Single-letter glyphs match the reference: R = record arm,
        // I = input monitor, M = mute, S = solo. A right-click on one opens the
        // strip's menu and presses nothing (LeftClickOnly).
        LeftClickOnly<juce::ToggleButton> armButton   { "R" };
        LeftClickOnly<juce::ToggleButton> monButton   { "I" };
        LeftClickOnly<juce::ToggleButton> muteButton  { "M" };
        LeftClickOnly<juce::ToggleButton> soloButton  { "S" };
        juce::Label   dbLabel;
        juce::Label   faderValue;
        juce::Label   clipLabel;
        // Mono: panSlider + panLabel ('pan  <  0  >'). Stereo: two
        // knobs panSlider/panSliderR, two compact labels ('<  100  >').
        // A right press or right double-click never turns them (LeftClickOnly).
        LeftClickOnly<juce::Slider> panSlider;
        LeftClickOnly<juce::Slider> panSliderR;
        juce::Label   panLabel;
        juce::Label   panLabelR;
        FineFader     gainFader;   // fixed 0.5 dB/notch wheel (Shift = 0.1)
        LedMeter      meter;
        std::unique_ptr<Swatch> swatch;

        class StripTimer;
        std::unique_ptr<StripTimer> stripTimer;

        bool selected { false };
        bool takeRolling { false };
        bool readoutUnit { true };   // the level readouts have room for " dB"
        stripalarm::Level inputAlarm { stripalarm::Level::None };
        // False once invalidate() has run (the backing TrackState is being
        // destroyed). Guards StripTimer::timerCallback against a dangling ref.
        bool stripValid { true };
        // Cached ARGB of the last colour pushed into the swatch + sliders
        // so refreshAppearance only re-applies it on actual change.
        // Zero is a safe "not yet applied" sentinel because any real
        // colour has a non-zero alpha.
        juce::uint32 lastAppliedColour { 0 };

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChannelStrip)
    };
}
