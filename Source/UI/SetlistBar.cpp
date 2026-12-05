#include "SetlistBar.h"
#include "../Theme/BrandColors.h"
#include "../Theme/BrandTokens.h"

namespace zynforge
{
    SetlistBar::SetlistBar()
    {
        titleLabel.setText ("SETLIST", juce::dontSendNotification);
        titleLabel.setFont (brand::type::uiLabel());
        titleLabel.setColour (juce::Label::textColourId, brand::textTertiary);
        titleLabel.setJustificationType (juce::Justification::centredLeft);
        addAndMakeVisible (titleLabel);

        // Arrows are path-drawn ArrowButtons (defined in SetlistBar.h)
        // so they match the TransportBar's vector-icon vocabulary
        // instead of depending on the font's bullet glyphs.
        prevButton.setTooltip ("Jump to previous cue");
        nextButton.setTooltip ("Jump to next cue");
        prevButton.onClick = [this] { if (onPrev) onPrev(); };
        nextButton.onClick = [this] { if (onNext) onNext(); };
        addAndMakeVisible (prevButton);
        addAndMakeVisible (nextButton);

        cueCombo.setColour (juce::ComboBox::backgroundColourId, brand::inputBg);
        cueCombo.setColour (juce::ComboBox::outlineColourId,    brand::edge);
        cueCombo.setColour (juce::ComboBox::textColourId,       brand::textPrimary);
        cueCombo.setColour (juce::ComboBox::arrowColourId,      brand::textTertiary);
        cueCombo.setTextWhenNothingSelected ("(empty setlist)");
        cueCombo.setTooltip ("Pick a cue to jump to. Use + Cue to add at the transport position.");
        cueCombo.onChange = [this]
        {
            if (suppressComboCallback) return;
            const int idx = cueCombo.getSelectedId() - 1;     // 1-based IDs
            if (idx >= 0 && onPick) onPick (idx);
        };
        addAndMakeVisible (cueCombo);

        addCueButton.setColour (juce::TextButton::buttonColourId, brand::selectFill);
        addCueButton.setColour (juce::TextButton::textColourOffId, brand::onSignal (brand::selectFill));
        addCueButton.setTooltip ("Drop a new cue at the current transport position");
        addCueButton.onClick = [this] { if (onAddCue) onAddCue(); };
        addAndMakeVisible (addCueButton);

        updateButton.setButtonText ("Update");
        updateButton.setColour (juce::TextButton::buttonColourId, brand::bgElevated);
        updateButton.setColour (juce::TextButton::textColourOffId, brand::textPrimary);
        updateButton.setTooltip ("Overwrite the current cue's position with the live transport. "
                                 "Right-click for Rename / Delete.");
        updateButton.onClick = [this] { if (onUpdateCue) onUpdateCue(); };
        addAndMakeVisible (updateButton);

        // Explicit RECALL -- re-applies the selected cue's mix on demand
        // (the dropdown + arrows also recall, but a clear
        // button makes the action obvious during a show).
        recallButton.setButtonText ("Recall");
        recallButton.setColour (juce::TextButton::buttonColourId,  brand::bgElevated);
        recallButton.setColour (juce::TextButton::textColourOffId, brand::textPrimary);
        recallButton.setTooltip ("Recall the selected cue -- apply its mix now.");
        recallButton.onClick = [this] { if (onRecallCue) onRecallCue(); };
        addAndMakeVisible (recallButton);

        // Accessibility: the prev/next arrows are path-drawn (no glyph to
        // read), so give every control a spoken name + help text (reused
        // from tooltips), and make the bar a labelled focus-container group.
        setTitle ("Setlist");
        setDescription ("Cue list and navigation");
        setFocusContainerType (juce::Component::FocusContainerType::focusContainer);
        prevButton  .setTitle ("Previous cue"); prevButton  .setHelpText (prevButton  .getTooltip());
        nextButton  .setTitle ("Next cue");     nextButton  .setHelpText (nextButton  .getTooltip());
        cueCombo    .setTitle ("Setlist cue");  cueCombo    .setHelpText (cueCombo    .getTooltip());
        addCueButton.setTitle ("Add cue");      addCueButton.setHelpText (addCueButton.getTooltip());
        updateButton.setTitle ("Update cue");   updateButton.setHelpText (updateButton.getTooltip());
        recallButton.setTitle ("Recall cue");   recallButton.setHelpText (recallButton.getTooltip());

        // A click leaves keyboard focus where it was. A focused Next or Recall
        // took the next stray Return as a press, jumped to another cue and
        // recalled every strip's mix; a focused cue list took the arrows.
        for (juce::Component* c : { (juce::Component*) &prevButton, (juce::Component*) &nextButton,
                                    (juce::Component*) &cueCombo, (juce::Component*) &addCueButton,
                                    (juce::Component*) &updateButton, (juce::Component*) &recallButton })
            c->setMouseClickGrabsKeyboardFocus (false);

        // Listen for mouse events bubbling up from every child so a
        // right-click anywhere on the bar -- combo, arrow, button --
        // opens the same context menu. On the children, never on the bar
        // itself: JUCE hands a component's own listeners every event it has
        // just had, so a right-click on the bar's empty area opened two
        // menus, and a second pick deleted or moved a second cue.
        for (auto* child : getChildren())
            child->addMouseListener (this, true);
    }

    void SetlistBar::mouseDown (const juce::MouseEvent& e)
    {
        // A disabled bar still gets mouseDown, so LOCK is checked here.
        if (! isEnabled() || ! (e.mods.isPopupMenu() || e.mods.isRightButtonDown()))
            return;

        // Don't fight the combo's own dropdown -- it owns the left-click
        // popup. Right-click on it still opens our menu.
        juce::PopupMenu menu;
        menu.addItem (1, "Rename cue...", onRenameCue != nullptr);
        menu.addItem (2, "Delete cue",            onDeleteCue != nullptr);
        menu.addSeparator();
        menu.addItem (3, "Move cue up",            onMoveCue != nullptr);
        menu.addItem (4, "Move cue down",          onMoveCue != nullptr);

        juce::Component::SafePointer<SetlistBar> self (this);
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (
                                juce::Rectangle<int> (e.getScreenPosition(), e.getScreenPosition())),
                            [self] (int chosen)
        {
            if (self == nullptr || ! self->isEnabled()) return;
            if      (chosen == 1 && self->onRenameCue) self->onRenameCue();
            else if (chosen == 2 && self->onDeleteCue) self->onDeleteCue();
            else if (chosen == 3 && self->onMoveCue)   self->onMoveCue (-1);
            else if (chosen == 4 && self->onMoveCue)   self->onMoveCue (+1);
        });
    }

    void SetlistBar::setCues (const std::vector<Cue>& cues, int selectedIndex)
    {
        suppressComboCallback = true;
        cueCombo.clear (juce::dontSendNotification);
        // An opened session's setlist starts with no cue picked; it is not empty.
        cueCombo.setTextWhenNothingSelected (cues.empty() ? "(empty setlist)" : "(pick a cue)");
        for (size_t i = 0; i < cues.size(); ++i)
        {
            // Numbered prefix so the engineer can read the order even on
            // a busy show: '01  Intro', '02  Opener', ...
            const auto labelNum = juce::String ((int) i + 1).paddedLeft ('0', 2);
            cueCombo.addItem (labelNum + "  " + cues[i].name, (int) i + 1);
        }
        if (selectedIndex >= 0 && selectedIndex < (int) cues.size())
            cueCombo.setSelectedId (selectedIndex + 1, juce::dontSendNotification);
        suppressComboCallback = false;
        repaint();
    }

    void SetlistBar::setCollapsed (bool shouldCollapse)
    {
        if (collapsed == shouldCollapse) return;
        collapsed = shouldCollapse;
        for (juce::Component* c : std::initializer_list<juce::Component*> { &titleLabel, &prevButton, &cueCombo,
                                                                            &nextButton, &updateButton, &recallButton })
            c->setVisible (! collapsed);
        addCueButton.setColour (juce::TextButton::buttonColourId, collapsed ? brand::bgElevated : brand::selectFill);
        addCueButton.setColour (juce::TextButton::textColourOffId,
                                collapsed ? brand::textSecondary : brand::onSignal (brand::selectFill));
        resized();
        repaint();
    }

    void SetlistBar::paint (juce::Graphics& g)
    {
        if (collapsed) return;
        auto r = getLocalBounds().toFloat().reduced (2.0f);
        g.setGradientFill (brand::verticalGradient (brand::bgPanel, r, 0.04f, 0.10f));
        g.fillRoundedRectangle (r, brand::radius::md);
        g.setColour (brand::edge);
        g.drawRoundedRectangle (r, brand::radius::md, 1.0f);
    }

    void SetlistBar::resized()
    {
        // Compact, left-anchored layout:
        //   SETLIST | ◂ | combo(260px) | ▸ | + Cue | Update | Rename
        // The combo is fixed-width -- the engineer doesn't want it
        // swallowing the whole row. Empty space sits to the right.
        if (collapsed)
        {
            addCueButton.setBounds (getLocalBounds());
            return;
        }
        auto r = getLocalBounds().reduced (brand::space::md, brand::space::xs);

        titleLabel  .setBounds (r.removeFromLeft (64));
        r.removeFromLeft (brand::space::xs);
        prevButton  .setBounds (r.removeFromLeft (28).reduced (0, 2));
        r.removeFromLeft (brand::space::xs);
        cueCombo    .setBounds (r.removeFromLeft (260).reduced (0, 2));
        r.removeFromLeft (brand::space::xs);
        nextButton  .setBounds (r.removeFromLeft (28).reduced (0, 2));
        r.removeFromLeft (brand::space::lg);
        addCueButton.setBounds (r.removeFromLeft (64).reduced (0, 2));
        r.removeFromLeft (brand::space::xs);
        updateButton.setBounds (r.removeFromLeft (74).reduced (0, 2));
        r.removeFromLeft (brand::space::xs);
        recallButton.setBounds (r.removeFromLeft (72).reduced (0, 2));
    }
}
