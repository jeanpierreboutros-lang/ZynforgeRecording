// MainComponent's keyPressed handler. Extracted from MainComponent.cpp
// as part of the 2026-05-24 god-class split so the shortcut surface
// is editable as a single unit.

#include "MainComponent.h"
#include "EditToolsBar.h"

#include <algorithm>

using namespace zynforge;

bool MainComponent::keyPressed (const juce::KeyPress& key, juce::Component*)
{
    if (sessionIoBusy.load())
    {
        // Metadata owns persistence and timeline mutations, not navigation.
        // Keep view switching, zoom, selection and explicit Save available.
        const auto kc = key.getKeyCode();
        // Space is STOP while a take finalizes too: it keeps a punch's
        // post-roll, or the playback a punch-out would restart, from starting.
        const bool stoppingTransport = key == juce::KeyPress::spaceKey
            && (engine.isRecording() || engine.getPlayer().isPlaying() || captureMetadataPending);
        const bool navigation = key == juce::KeyPress::escapeKey
            || (key.getModifiers().isCommandDown()
                && (kc == '=' || kc == '+' || kc == juce::KeyPress::numberPadAdd
                    || kc == '[' || kc == ']' || kc == 'A' || kc == 'a'
                    || ((kc == 'S' || kc == 's') && ! captureMetadataPending)));
        if (! stoppingTransport
            && ((pendingMetadataSaves == 0 && ! captureMetadataPending) || ! navigation))
        {
            showStatus ("Wait for the session operation to finish");
            return true;
        }
    }
    // Session LOCK is a "don't touch" safety for a running show. It disables
    // the on-screen controls, but keyboard shortcuts bypassed it entirely --
    // a stray Spacebar could stop the take, digits could recall cues, Delete
    // could delete a clip/channel, Cmd+Z could undo. Swallow every shortcut
    // while locked; UNLOCK is a button click, so it stays reachable.
    if (sessionLocked)
        return true;

    // Escape clears the multi-strip selection so the engineer can
    // bail out of a half-built bulk action without clicking each
    // selected strip again.
    if (key == juce::KeyPress::escapeKey && ! selectedLogical.empty())
    {
        clearStripSelection();
        return true;
    }

    // Cmd+A -- select every strip. Skips when the system focus is on a
    // text editor (so name-rename Cmd+A still selects the text).
    if (key == juce::KeyPress ('a', juce::ModifierKeys::commandModifier, 0)
        && juce::Component::getCurrentlyFocusedComponent() != nullptr
        && dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent()) == nullptr)
    {
        selectAllStrips();
        return true;
    }

    // Undo / Redo. Handled EARLY and matched on the physical key code (not the
    // text character, which is unreliable under Cmd on macOS) so a focused
    // combo / label can't shadow it. Cmd+Z = undo, Cmd+Shift+Z or Cmd+R = redo.
    // Skipped while a text editor has focus -- it owns its own undo. (JUCE
    // doesn't wire native menu accelerators for non-command items, so the
    // menu's "Cmd+Z" hint is display-only; this is the real handler.)
    if (key.getModifiers().isCommandDown()
        && dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent()) == nullptr)
    {
        const int kc = key.getKeyCode();
        if (kc == 'Z' || kc == 'z')
        {
            if (key.getModifiers().isShiftDown()) editRedo();
            else                                  editUndo();
            return true;
        }
        if (kc == 'R' || kc == 'r') { editRedo(); return true; }
        // Cmd+S -- save the session (menu hint is display-only; this is the
        // real handler). onSaveSessionState falls through to Save As when
        // there's no active session yet.
        if (kc == 'S' || kc == 's') { onSaveSessionState(); return true; }
        // Cmd++ -- toggle between the MIXER and EDIT views. Press once to
        // open EDIT, press again to go back to the MIXER. Matches the +/=
        // key (so Cmd+= and Cmd+Shift+= both work) and the numpad +.
        if (kc == '=' || kc == '+' || kc == juce::KeyPress::numberPadAdd)
        {
            switchView (currentView == View::Edit ? View::Mix : View::Edit);
            return true;
        }
        // Cmd+] zoom IN on the timeline, Cmd+[ zoom OUT (EDIT view only).
        if (currentView == View::Edit && editPage != nullptr)
        {
            if (kc == ']') { editPage->stepZoom (true);  return true; }
            if (kc == '[') { editPage->stepZoom (false); return true; }
        }
    }

    // Option(Alt)+R -- bulk record-arm toggle over the selected strips.
    // Select the channels, then Option+R arms them all at once; press
    // again (while all armed) to disarm. Uses the physical key code so
    // a macOS dead-key/® remap on Alt+R doesn't swallow it. Not
    // Command+R (that's Redo).
    if (key.getKeyCode() == 'R'
        && key.getModifiers().isAltDown()
        && ! key.getModifiers().isCommandDown())
    {
        armSelection();
        return true;
    }

    // Tab stays here, or JUCE walks keyboard focus onto a routing combo or a
    // transport button, where the next arrow or Return changes it mid-show.
    // A text editor keeps Tab for its own fields.
    if (key == juce::KeyPress::tabKey
        && dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent()) == nullptr)
        return true;

    if (key == juce::KeyPress::spaceKey)
    {
        // Universal play / stop / pause toggle. Priority:
        //   1. If recording → stop the recording
        //   2. Else if playing → pause playback
        //   3. Else if a session is loaded → start playback
        //   4. Otherwise let the engineer know nothing's loaded
        auto& player = engine.getPlayer();
        if (engine.isRecording() || captureMetadataPending)
        {
            onStopClicked();
        }
        else if (player.isPlaying())
        {
            engine.stopPlayback();
            showStatus ("Stopped");
        }
        else if (player.isLoaded())
        {
            startPlaybackFromCursor();
        }
        else
        {
            showStatus ("Load or record a session first -- nothing to play");
        }
        return true;
    }

    // Cmd+1..9 -- Pro Tools-style "Memory Location" jump. Explicit
    // shortcut for markers so the bare digit can stay reserved for
    // cues without the two competing for the same key. Skips when
    // a text editor has focus so a Cmd+1 in a name dialog still
    // reaches the editor.
    {
        const int code = key.getKeyCode();
        if (code >= '1' && code <= '9'
            && key.getModifiers().isCommandDown()
            && ! key.getModifiers().isShiftDown()
            && dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent()) == nullptr)
        {
            const int targetIdx = code - '1';
            const auto& list = engine.getMarkers().getAll();
            if (playheadLockedForPunch()) return true;
            if (targetIdx < (int) list.size())
            {
                const auto& m = list[(size_t) targetIdx];
                engine.getPlayer().setPositionSamples (m.sampleOffset);
                // Pro Tools-style Memory Location recall: if the
                // marker carries layout fields, restore them too.
                // Absent fields = jump position only (backward compat
                // with markers.json files that pre-date this feature).
                bool layoutRestored = false;
                if (editPage != nullptr)
                {
                    if (m.zoom > 0.0f)
                    {
                        editPage->setZoom (m.zoom);
                        layoutRestored = true;
                    }
                    // visibleTracks is treated as authoritative when
                    // it's set on the marker; empty = no override.
                    if (! m.visibleTracks.empty())
                    {
                        editPage->setLogicalRowsVisible (m.visibleTracks);
                        layoutRestored = true;
                    }
                    // Centre the EDIT viewport on the marker's sample
                    // so the jump actually shows the marker position
                    // (rather than leaving the scroll wherever it was).
                    editPage->scrollToSample (m.sampleOffset);
                }
                showStatus ("Jumped to marker " + juce::String (targetIdx + 1)
                            + ": " + m.name
                            + (layoutRestored ? " (layout restored)" : ""));
                return true;
            }
            showStatus ("No marker " + juce::String (targetIdx + 1)
                        + " -- drop one with M first");
            return true;
        }
    }

    // Number keys 1..9 jump to cue 1..9 if a setlist is loaded -- turns
    // the cue list into a real performance tool.
    {
        const int code = key.getKeyCode();
        if (code >= '1' && code <= '9' && ! key.getModifiers().isAnyModifierKeyDown())
        {
            const int target = code - '1';
            if (target < (int) cues.size())
            {
                jumpToCue (target);
                return true;
            }
        }
    }

    const auto c = juce::CharacterFunctions::toLowerCase (key.getTextCharacter());

    if (c == 'm')
    {
        // Pro Tools-style marker drop: place the marker immediately at
        // the current position, then pop a naming dialog. If the
        // engineer Cancels, the marker keeps its auto-name 'Marker N'
        // (matches Pro Tools Memory Locations).
        dropMarkerAndPromptName();
        return true;
    }

    // Delete / Backspace in the EDIT view: Shift = ripple (close the gap),
    // plain = leave a gap. Acts on the selected clip if one is clicked,
    // else the selected range. Skipped while a text editor has focus. Uses keycode
    // so the Shift modifier doesn't defeat the match.
    {
        const int kc = key.getKeyCode();
        if ((kc == juce::KeyPress::deleteKey || kc == juce::KeyPress::backspaceKey)
            && currentView == View::Edit
            && dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent()) == nullptr)
        {
            const bool haveClip  = (editPage != nullptr && editPage->getSelectedClipTrack() >= 0);
            const bool haveRange = engine.getPlayer().hasLoopRegion();
            const bool ripple    = key.getModifiers().isShiftDown();
            if (haveClip || haveRange)
            {
                // Deleting a recording is destructive enough to confirm first
                // (the engineer asked for a warning). The file stays on disk;
                // this only pulls the clip from the arrangement (undoable).
                // The answer acts on what the question was about, or on nothing:
                // a clip selection gone while it waited (an undo, a remote edit)
                // turned a clip ripple into a range ripple, and a clip selected
                // meanwhile turned a range ripple into a clip delete.
                const auto clipPrints = haveClip ? clipedit::printsOf (engine, selectedClipTargets())
                                                 : std::vector<clipedit::ClipPrint> {};
                const auto rangeStart = engine.getPlayer().getLoopStart();
                const auto rangeEnd   = engine.getPlayer().getLoopEnd();
                confirmDeleteRecording (ripple, [this, ripple, haveClip, clipPrints, rangeStart, rangeEnd]
                {
                    const bool clipNow = editPage != nullptr && editPage->getSelectedClipTrack() >= 0;
                    bool same = false;
                    if (haveClip)
                    {
                        // The same clips, wherever undo or an edit moved them.
                        if (const auto found = clipedit::findPrinted (engine, clipPrints); found && clipNow)
                        {
                            auto asked = *found;
                            auto now = selectedClipTargets();
                            std::sort (asked.begin(), asked.end());
                            std::sort (now.begin(), now.end());
                            same = asked == now;
                        }
                    }
                    else
                    {
                        const auto& player = engine.getPlayer();
                        same = player.hasLoopRegion() && player.getLoopStart() == rangeStart
                            && player.getLoopEnd() == rangeEnd
                            && ! (ripple && clipNow);   // a ripple would take the clip
                    }
                    if (! same)
                    {
                        showStatus ("The selection changed while Delete was asked -- nothing deleted");
                        return;
                    }
                    if (ripple)         editRippleDelete();
                    else if (haveClip)  editDeleteSelectedClip();
                    else                editClearRange();
                });
                return true;
            }
            // No clip / range targeted but a channel header is selected →
            // remove that channel (the previously-dead case where Delete
            // did nothing). Confirmed; recorded files stay on disk.
            if (! selectedLogical.empty() && ! engine.isRecording())
            {
                confirmDeleteChannels ([this] { deleteSelectedStrips(); });
                return true;
            }
        }
    }

    // Alt+Left/Right (and numpad +/-) nudge the selected clip by the
    // current nudge step. Numpad +/- with no clip selected nudges the
    // playhead instead, so it's always useful.
    if (currentView == View::Edit && key.getModifiers().isAltDown()
        && (key == juce::KeyPress::leftKey || key == juce::KeyPress::rightKey)
        && editPage != nullptr && editPage->getSelectedClipTrack() >= 0)
    {
        editNudgeSelectedClip (key == juce::KeyPress::rightKey ? +1 : -1);
        return true;
    }
    {
        const int kc = key.getKeyCode();
        if (currentView == View::Edit
            && (kc == juce::KeyPress::numberPadAdd || kc == juce::KeyPress::numberPadSubtract))
        {
            const int dir = (kc == juce::KeyPress::numberPadAdd) ? +1 : -1;
            if (editPage != nullptr && editPage->getSelectedClipTrack() >= 0)
                editNudgeSelectedClip (dir);
            else
            {
                // No clip selected -> nudge the playhead by the nudge value.
                if (playheadLockedForPunch()) return true;
                auto& player = engine.getPlayer();
                const double sr = juce::jmax (1.0, player.getSampleRate());
                const auto step = (juce::int64) (sr * (double) nudgeMs / 1000.0);
                player.setPositionSamples (juce::jmax ((juce::int64) 0,
                                            player.getPositionSamples() + dir * step));
                if (editPage != nullptr) editPage->repaint();
            }
            return true;
        }
    }

    // Bare 1..9 is reserved for cue jumps (handled above). Markers
    // moved to Cmd+1..9 so the engineer always knows which list the
    // digit lands on; the old "bare digit jumps to cue OR marker
    // depending on which exists" rule was a stage trap.
    // Alt+1..4 -- recall stored EDIT-view zoom preset. Alt+Shift+1..4
    // stores the current zoom as that preset. Lets the engineer
    // toggle between "overview" and "detail" zooms with a single
    // keystroke instead of dragging the zoom slider every time.
    // Backed by appProps so presets survive relaunch.
    {
        // With Shift held, macOS names the key by its shifted character: the
        // digit row reads ! @ # $ on a US layout and ! " (pound) $ on a UK
        // one, so the store knows those as the digits they are.
        const auto digitOf = [] (const juce::KeyPress& k)
        {
            const int code = k.getKeyCode();
            if (code >= '1' && code <= '4') return code - '0';
            if (! k.getModifiers().isShiftDown()) return 0;
            switch (code)
            {
                case '!':            return 1;
                case '@': case '"':  return 2;
                case '#': case 0xa3: return 3;   // 0xa3: the pound sign
                case '$':            return 4;
                default:             return 0;
            }
        };
        const int slot = digitOf (key);   // 1..4; 0 = not this key
        if (slot > 0 && key.getModifiers().isAltDown())
        {
            const auto storeKey  = "editZoomPreset_" + juce::String (slot);
            if (auto* props = engine.getAppProps())
            {
                if (editPage != nullptr)
                {
                    if (key.getModifiers().isShiftDown())
                    {
                        const auto z = editPage->getZoom();
                        zynforge::updateSettings (props, [&] (juce::PropertiesFile& p)
                                                  { p.setValue (storeKey, (double) z); });
                        showStatus ("EDIT zoom preset " + juce::String (slot)
                                    + " stored at " + juce::String (z, 2) + "x");
                    }
                    else
                    {
                        const double z = props->getDoubleValue (storeKey, -1.0);
                        if (z > 0.0)
                        {
                            editPage->userSetZoom ((float) z);
                            showStatus ("EDIT zoom preset " + juce::String (slot)
                                        + " -> " + juce::String (z, 2) + "x");
                        }
                        else
                        {
                            showStatus ("No EDIT zoom preset " + juce::String (slot)
                                        + " -- store one with Option+Shift+" + juce::String (slot));
                        }
                    }
                }
            }
            return true;
        }
    }

    // ── Single-letter edit-tool selection (EDIT view only). Picks the tool
    // on the Pro Tools-style EditToolsBar so the engineer never has to reach
    // for the mouse:  S Smart · T Trim · R Range · G Grabber/Move · F Fade.
    // Gated on the EDIT view so MIX-view typing isn't hijacked, and
    // on 'no modifier' so it never shadows the Cmd+ shortcuts below; the
    // text-editor focus guard earlier in this method keeps renames safe.
    if (currentView == View::Edit && editPage != nullptr
        && ! key.getModifiers().isAnyModifierKeyDown())
    {
        if (auto* tb = editPage->getEditToolsBar())
        {
            using Tool = EditToolsBar::Tool;
            switch (c)
            {
                case 's': tb->setTool (Tool::Smart);    return true;
                case 't': tb->setTool (Tool::Trim);     return true;
                case 'r': tb->setTool (Tool::Selector); return true;
                case 'g': tb->setTool (Tool::Grabber);  return true;
                case 'f': tb->setTool (Tool::Fade);     return true;
                default:  break;   // fall through to the editing commands
            }
        }
    }

    if (c == 'a') { editSoloSelection();    return true; }
    if (c == 'e' && ! key.getModifiers().isCommandDown())
        { editZoomToSelection(); return true; }                 // E -- zoom to selection
    if (c == 'd' && ! key.getModifiers().isCommandDown())
        { editDuplicateSelectedClip(); return true; }          // duplicate clicked clip
    if (c == 'n' && ! key.getModifiers().isCommandDown())
        { editCycleNudgeValue(); return true; }                // cycle the nudge step
    if (c == ',') { editStartRange();       return true; }
    if (c == '.') { editFinishRange();      return true; }
    if (key.getKeyCode() == '4' && key.getModifiers().isCtrlDown()
        && ! key.getModifiers().isCommandDown() && ! key.getModifiers().isAltDown())
        { editToggleSnap(); return true; }
    // Cmd+X / Cmd+C / Cmd+V / Cmd+E keyboard shortcuts. (Cmd+Z / Cmd+R undo /
    // redo are handled early, near the top of this method.) Matched on the
    // physical key code -- getTextCharacter() is unreliable under Cmd on macOS
    // (the bug that silently broke Cmd+Z). Skipped while a text editor has
    // focus so text cut/copy/paste in a rename/dialog field still works.
    if (key.getModifiers().isCommandDown()
        && dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent()) == nullptr)
    {
        const int kc = key.getKeyCode();
        if (kc == 'X' || kc == 'x') { editClipboardCut (true);  return true; }
        if (kc == 'C' || kc == 'c')
        {
            if (key.getModifiers().isCtrlDown()) editCropToLoopRange();
            else                                 editClipboardCut (false);
            return true;
        }
        if (kc == 'V' || kc == 'v') { editClipboardPaste();     return true; }
        if (kc == 'H' || kc == 'h') { editHealSeparation();     return true; }   // Pro Tools Heal
        // Pro Tools 'Separate Clip' (Cmd+E): separate at the selected range
        // if one is set, else split at the playhead.
        if (kc == 'E' || kc == 'e')
        {
            if (engine.getPlayer().hasLoopRegion()) editSeparateAtSelection();
            else                                    editSplitAtPlayhead();
            return true;
        }
    }
    return false;
}
