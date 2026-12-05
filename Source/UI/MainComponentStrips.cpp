// Multi-strip-selection methods on MainComponent. Extracted from
// MainComponent.cpp as part of the 2026-05-25 god-class split (part 6).
//
// 'selectedLogical' is the set of logical strip indices currently
// selected via shift/cmd-click. For stereo pairs, both halves move /
// recolour / delete together because the strip list iterates logical
// rows, not raw track indices.
//
// Includes: clearStripSelection, selectAllStrips, deleteSelectedStrips,
// colourSelectedStrips, physicalFromLogicalIdx, moveSelectedStrips,
// showBatchRenameDialog, showBatchColourDialog.


#include "MainComponent.h"
#include "../Theme/BrandColors.h"
#include "../Theme/BrandTokens.h"
#include "../Theme/DialogChrome.h"
#include "StripColourPicker.h"
#include "FloatingLaunch.h"
#include "NewSessionDialog.h"
#include "Meterbridge.h"
#include "RecordPosition.h"
#include "StereoConvertCues.h"
#include "../Audio/ChannelCsv.h"
#include "../Audio/TrackOrder.h"

using namespace zynforge;

void MainComponent::moveSelectedStrips (int delta)
{
    if (selectedLogical.empty()) return;
    // The menu greys these; a refusal that still gets here says why.
    if (engine.isRecording() || engine.isCaptureFinalizing() || captureMetadataPending)
    { showStatus ("Move refused -- strips stay put during a take and its STOP; move them after"); return; }
    if (sessionIoBusy.load())
    { showStatus ("Move refused -- wait for the session operation to finish"); return; }
    auto blocks = trackorder::logicalBlocks (trackorder::stereoFlags (engine.getRecorder()));
    std::vector<int> selected (selectedLogical.begin(), selectedLogical.end());
    if (delta > 0) std::reverse (selected.begin(), selected.end());
    // Walk from the edge we move toward. A selected strip that cannot move
    // (at the edge, or behind one that cannot) stays put; swapping it with
    // its selected neighbour would just reorder the selection.
    std::set<int> next, pinned;
    bool moved = false;
    for (int i : selected)
    {
        const int target = i + delta;
        if (i < 0 || i >= (int) blocks.size()) continue;
        if (target < 0 || target >= (int) blocks.size() || pinned.count (target) > 0)
        { pinned.insert (i); next.insert (i); continue; }
        std::swap (blocks[(size_t) i], blocks[(size_t) target]); next.insert (target);
        moved = true;
    }
    if (! moved) { showStatus ("Selected strips are already at the edge"); return; }
    if (engine.reorderTracks (trackorder::flatten (blocks)))
    {
        // These strips were moved on purpose, so the selection stays with them.
        selectedLogical = std::move (next);
        selectionLayoutGen = engine.getRecorder().getTrackGeneration();
        showStatus ("Moved selected strips");
    }
    else
    {
        const auto why = engine.getReorderRefusal();
        showStatus (why.isNotEmpty() ? why : juce::String ("Move failed; check disk permissions and Session File Backups before retrying"));
    }
}

namespace
{
    // A name field that treats Tab / Shift+Tab as "jump to the next /
    // previous channel" instead of ordinary focus traversal, so the
    // engineer can rename a whole input list keyboard-only: type, Tab,
    // type, Tab... The callbacks are wired by the RenameTable owner.
    class NameEditor final : public juce::TextEditor
    {
    public:
        std::function<void()> onTab, onShiftTab;

        bool keyPressed (const juce::KeyPress& key) override
        {
            if (key.getKeyCode() == juce::KeyPress::tabKey)
            {
                if (key.getModifiers().isShiftDown()) { if (onShiftTab) onShiftTab(); }
                else                                  { if (onTab)      onTab();      }
                return true;
            }
            return juce::TextEditor::keyPressed (key);
        }
    };

    // A stereo pair is one strip in every view, so the batch tables give it
    // one row, numbered by both of its channels.
    struct LogicalRow { int index; bool stereo; };
    std::vector<LogicalRow> logicalRows (AudioEngine& eng)
    {
        std::vector<LogicalRow> out;
        auto& rec = eng.getRecorder();
        const int n = rec.getNumTracks();
        for (int i = 0; i < n; )
        {
            const bool stereo = i + 1 < n && rec.getTrack (i).isStereo.load (std::memory_order_relaxed);
            out.push_back ({ i, stereo });
            i += stereo ? 2 : 1;
        }
        return out;
    }

    juce::String rowNumber (const LogicalRow& r)
    {
        return "In " + juce::String (r.index + 1) + (r.stereo ? "-" + juce::String (r.index + 2) : juce::String());
    }

    // Scrollable per-strip rename table: a row per strip showing its
    // channel number + an editable name field. applyTo() writes every changed
    // name back through the engine, a pair's R as the strip's own rename does
    // (MIXER / EDIT then pick them up via their own polling). Embedded in the
    // Rename Channels AlertWindow; Return in a field is Apply.
    class RenameTable final : public juce::Component
    {
    public:
        explicit RenameTable (AudioEngine& eng)
        {
            for (const auto& strip : logicalRows (eng))
            {
                auto r = std::make_unique<Row>();
                r->index = strip.index;
                r->stereo = strip.stereo;
                r->original = eng.getRecorder().getTrack (strip.index).getNameThreadSafe();
                r->num.setText (rowNumber (strip), juce::dontSendNotification);
                r->num.setColour (juce::Label::textColourId, brand::textTertiary);
                r->num.setFont (brand::type::uiLabel());
                r->num.setJustificationType (juce::Justification::centredLeft);
                r->editor.setText (r->original, juce::dontSendNotification);
                r->editor.setFont (brand::type::uiBody());
                dialog::styleTextEditor (r->editor);
                r->editor.setSelectAllWhenFocused (true);
                r->editor.onReturnKey = [this]
                {
                    if (auto* box = findParentComponentOfClass<juce::AlertWindow>()) box->exitModalState (1);
                };
                content.addAndMakeVisible (r->num);
                content.addAndMakeVisible (r->editor);
                rows.push_back (std::move (r));
            }

            // Wire Tab / Shift+Tab to walk the list (wrapping at the ends),
            // scrolling the viewport so the focused field stays visible.
            for (int i = 0; i < (int) rows.size(); ++i)
            {
                rows[(size_t) i]->editor.onTab      = [this, i] { focusRow (i + 1); };
                rows[(size_t) i]->editor.onShiftTab = [this, i] { focusRow (i - 1); };
            }

            viewport.setViewedComponent (&content, false);
            viewport.setScrollBarsShown (true, false);
            addAndMakeVisible (viewport);
        }

        void resized() override
        {
            viewport.setBounds (getLocalBounds());
            const int rowH = 28, gap = 3, numW = 52, pad = 4;
            const int w = juce::jmax (120, viewport.getWidth() - 14);
            content.setSize (w, (int) rows.size() * (rowH + gap) + pad);
            int y = pad;
            for (auto& r : rows)
            {
                r->num   .setBounds (6, y, numW, rowH);
                r->editor.setBounds (6 + numW + 8, y, w - numW - 24, rowH);
                y += rowH + gap;
            }
        }

        void applyTo (AudioEngine& eng)
        {
            for (auto& r : rows)
            {
                const auto name = r->editor.getText().trim();
                if (name == r->original) continue;
                eng.setTrackName (r->index, name);
                if (r->stereo) eng.setTrackName (r->index + 1, name.isEmpty() ? juce::String() : name + " R");
            }
        }

        int preferredHeight() const
        {
            return juce::jlimit (140, 460, (int) rows.size() * 31 + 8);
        }

        // Move keyboard focus to row `target` (wrapping past either end),
        // scrolling it into view first so the field isn't off-screen.
        void focusRow (int target)
        {
            const int n = (int) rows.size();
            if (n == 0) return;
            target = ((target % n) + n) % n;   // wrap both directions
            auto& ed = rows[(size_t) target]->editor;
            const int rowH = 28, gap = 3, pad = 4;
            const int top    = pad + target * (rowH + gap);
            const int bottom = top + rowH;
            const int viewTop = viewport.getViewPositionY();
            const int viewH   = viewport.getMaximumVisibleHeight();
            if (top < viewTop)                 viewport.setViewPosition (0, top - pad);
            else if (bottom > viewTop + viewH) viewport.setViewPosition (0, bottom - viewH + pad);
            ed.grabKeyboardFocus();
        }

    private:
        struct Row { int index { 0 }; bool stereo { false }; juce::String original; juce::Label num; NameEditor editor; };
        juce::Viewport viewport;
        juce::Component content;
        std::vector<std::unique_ptr<Row>> rows;
    };

    // Scrollable batch-colour table: one row per channel (number + name + a
    // clickable colour swatch), plus a range bar at the top to colour a
    // contiguous block at once. Colours apply LIVE through the engine, so the
    // engineer can keep colouring as many channels / ranges as they like in
    // one sitting (1-10 one colour, 11-20 another, then tweak individuals).
    // Embedded in the Batch Colour AlertWindow; Cancel reverts to a snapshot.
    class BatchColourTable final : public juce::Component
    {
    public:
        BatchColourTable (AudioEngine& eng, std::function<void()> changed, std::function<bool()> current)
            : engine (eng), onChanged (std::move (changed)), stillCurrent (std::move (current))
        {
            const int n = eng.getRecorder().getNumTracks();

            addAndMakeVisible (rangeLabel);
            rangeLabel.setText ("Colour channels", juce::dontSendNotification);
            rangeLabel.setColour (juce::Label::textColourId, brand::textPrimary);
            rangeLabel.setFont (brand::type::uiBody());

            for (auto* e : { &fromEd, &toEd })
            {
                dialog::styleTextEditor (*e);
                e->setInputRestrictions (4, "0123456789");
                e->setJustification (juce::Justification::centred);
                addAndMakeVisible (*e);
            }
            fromEd.setText ("1",                 juce::dontSendNotification);
            toEd  .setText (juce::String (n),    juce::dontSendNotification);

            addAndMakeVisible (dashLabel);
            dashLabel.setText ("to", juce::dontSendNotification);
            dashLabel.setJustificationType (juce::Justification::centred);
            dashLabel.setColour (juce::Label::textColourId, brand::textSecondary);

            rangeBtn.setButtonText ("Pick colour for range...");
            dialog::stylePrimary (rangeBtn);
            rangeBtn.onClick = [this] { pickForRange(); };
            addAndMakeVisible (rangeBtn);

            for (const auto& strip : logicalRows (eng))
            {
                const int row = (int) rows.size();
                auto r = std::make_unique<Row>();
                r->index = strip.index;
                r->stereo = strip.stereo;
                r->num.setText (rowNumber (strip), juce::dontSendNotification);
                r->num.setColour (juce::Label::textColourId, brand::textTertiary);
                r->num.setFont (brand::type::uiLabel());
                r->name.setText (eng.getRecorder().getTrack (strip.index).getNameThreadSafe(), juce::dontSendNotification);
                r->name.setColour (juce::Label::textColourId, brand::textPrimary);
                r->name.setFont (brand::type::uiBody());
                applySwatchColour (*r);
                r->swatch.onClick = [this, row] { pickForOne (row); };
                content.addAndMakeVisible (r->num);
                content.addAndMakeVisible (r->name);
                content.addAndMakeVisible (r->swatch);
                rows.push_back (std::move (r));
            }
            viewport.setViewedComponent (&content, false);
            viewport.setScrollBarsShown (true, false);
            addAndMakeVisible (viewport);
        }

        int preferredHeight() const { return juce::jlimit (220, 540, (int) rows.size() * 31 + 64); }

        void resized() override
        {
            auto b = getLocalBounds();
            auto top = b.removeFromTop (32);
            rangeLabel.setBounds (top.removeFromLeft (108));
            fromEd.setBounds (top.removeFromLeft (46).reduced (1, 2));
            dashLabel.setBounds (top.removeFromLeft (22));
            toEd.setBounds (top.removeFromLeft (46).reduced (1, 2));
            top.removeFromLeft (8);
            rangeBtn.setBounds (top.removeFromLeft (juce::jmin (200, top.getWidth())).reduced (0, 2));
            b.removeFromTop (8);
            viewport.setBounds (b);

            const int rowH = 28, gap = 3, numW = 50, swW = 48, pad = 4;
            const int w = juce::jmax (180, viewport.getWidth() - 14);
            content.setSize (w, (int) rows.size() * (rowH + gap) + pad);
            int y = pad;
            for (auto& r : rows)
            {
                r->num   .setBounds (6, y, numW, rowH);
                r->swatch.setBounds (w - swW - 6, y + 3, swW, rowH - 6);
                r->name  .setBounds (6 + numW + 8, y, w - numW - swW - 28, rowH);
                y += rowH + gap;
            }
        }

    private:
        // One row per strip: `index` is its first track, and a pair's R takes
        // every colour the row gets.
        struct Row { int index { 0 }; bool stereo { false }; juce::Label num, name; juce::TextButton swatch; };

        void applySwatchColour (Row& r)
        {
            const auto argb = engine.getRecorder().getTrack (r.index)
                                 .colourARGB.load (std::memory_order_relaxed);
            r.swatch.setColour (juce::TextButton::buttonColourId,
                                argb != 0 ? juce::Colour (argb) : brand::stripDefaultGrey);
        }

        void setRowColour (int row, juce::Colour c)
        {
            if (row < 0 || row >= (int) rows.size() || ! stillCurrent()) return;
            auto& r = *rows[(size_t) row];
            engine.setTrackColour (r.index, c);
            if (r.stereo) engine.setTrackColour (r.index + 1, c);
            r.swatch.setColour (juce::TextButton::buttonColourId, c);
            r.swatch.repaint();
            if (onChanged) onChanged();
        }

        void pickForOne (int row)
        {
            // These rows were made for the strips of the moment the dialog opened.
            if (! stillCurrent() || row < 0 || row >= (int) rows.size()) return;
            const auto cur = juce::Colour (engine.getRecorder().getTrack (rows[(size_t) row]->index)
                                              .colourARGB.load (std::memory_order_relaxed));
            juce::Component::SafePointer<BatchColourTable> self (this);
            auto picker = std::make_unique<zynforge::StripColourPicker> (
                cur, [self, row] (juce::Colour c)
                { if (self != nullptr) self->setRowColour (row, c); });
            zynforge::closesForTake (&juce::CallOutBox::launchAsynchronously (std::move (picker),
                rows[(size_t) row]->swatch.getScreenBounds(), nullptr));
        }

        // The range is in channel numbers, as the rows are labelled; a strip
        // any of whose channels it covers takes the colour whole.
        void pickForRange()
        {
            const int n = engine.getRecorder().getNumTracks();
            if (rows.empty() || n == 0 || ! stillCurrent()) return;
            const int first = juce::jlimit (1, n, fromEd.getText().getIntValue());
            const int last  = juce::jlimit (first, n, toEd.getText().getIntValue());
            juce::Component::SafePointer<BatchColourTable> self (this);
            auto picker = std::make_unique<zynforge::StripColourPicker> (
                brand::brandOrange,
                [self, first, last] (juce::Colour c)
                {
                    if (self == nullptr) return;
                    for (int row = 0; row < (int) self->rows.size(); ++row)
                    {
                        const auto& r = *self->rows[(size_t) row];
                        const int lo = r.index + 1, hi = r.index + (r.stereo ? 2 : 1);
                        if (hi >= first && lo <= last) self->setRowColour (row, c);
                    }
                });
            zynforge::closesForTake (&juce::CallOutBox::launchAsynchronously (std::move (picker),
                rangeBtn.getScreenBounds(), nullptr));
        }

        AudioEngine& engine;
        std::function<void()> onChanged;
        std::function<bool()> stillCurrent;
        juce::Label      rangeLabel, dashLabel;
        juce::TextEditor fromEd, toEd;
        juce::TextButton rangeBtn;
        juce::Viewport   viewport;
        juce::Component  content;
        std::vector<std::unique_ptr<Row>> rows;
    };
}

void MainComponent::clearStripSelection()
{
    if (selectedLogical.empty()) return;
    selectedLogical.clear();
    for (auto& s : strips) s->setSelected (false);
    // The EDIT row headers read the selection in paint() -- repaint them too,
    // or the highlight lingers until a mouse move dirties the rows.
    if (editPage != nullptr) editPage->repaintLanes();
    showStatus ("Selection cleared");
}

void MainComponent::selectAllStrips()
{
    if (strips.empty()) return;
    selectedLogical.clear();
    for (int i = 0; i < (int) strips.size(); ++i)
    {
        selectedLogical.insert (i);
        if (strips[(size_t) i] != nullptr) strips[(size_t) i]->setSelected (true);
    }
    // Cmd+A from the EDIT view: repaint the rows so their headers show selected
    // immediately, not only after the mouse moves over a channel.
    if (editPage != nullptr) editPage->repaintLanes();
    showStatus (zynforge::counted ((int) strips.size(), "strip") + " selected");
}

void MainComponent::condemnAllStrips()
{
    // Stop every strip's strip/meter timers so none samples a
    // TrackState that a recorder-vector shrink (New Session, close, opening a
    // smaller session, a console-session rebuild) is about to free. The strips
    // are rebuilt on the 10 Hz timer AFTER the free, so without this there is a
    // ~100 ms freed-memory read window (the meter-lifetime fix covered the
    // per-strip delete paths but not the whole-set shrinks).
    for (auto& s : strips)
        if (s != nullptr) s->invalidate();
    // A condemned strip never comes back, so the next tick rebuilds whatever
    // the count and generation say: a refused open changes neither, and left
    // the MIXER frozen with stale pairs while EDIT rebuilt.
    lastTrackCount = -1;

    // The EDIT view has the SAME hazard and was never covered: each TrackRow
    // owns a LedMeter holding a TrackState& on its own timer, and the rows are
    // only rebuilt on EditPage's next 24 Hz tick -- so every caller of this
    // function left EDIT sampling freed memory in exactly the window this
    // function exists to close. Condemn both views together.
    if (editPage != nullptr) editPage->condemnAllRows();

    // ...and the floating meterbridge, whose LedMeters hold TrackState& on
    // their own timers and only rebind on its 12 Hz tick. Three surfaces cache
    // a TrackState&; ALL THREE are condemned here. If you add a fourth, wire it
    // in with the same change -- this rule is enumerated over CONSUMERS of
    // TrackState&, not over the call sites that shrink the vector.
    Meterbridge::condemnAllMeters();
}

void MainComponent::deleteSelectedStrips()
{
    if (sessionIoBusy.load() || engine.isRecording() || sessionLocked
        || selectedLogical.empty()) return;
    std::vector<int> order;
    auto& rec = engine.getRecorder();
    for (int p = 0, logical = 0; p < rec.getNumTracks(); ++logical)
    {
        const int width = rec.getTrack (p).isStereo.load() && p + 1 < rec.getNumTracks() ? 2 : 1;
        if (selectedLogical.count (logical) == 0)
            for (int k = 0; k < width; ++k) order.push_back (p + k);
        p += width;
    }
    condemnAllStrips();
    const bool ok = engine.reorderTracks (order);
    selectedLogical.clear(); lastTrackCount = -1;
    // The engine says why it refused; the disk is only one of the reasons.
    const auto why = engine.getReorderRefusal();
    showStatus (ok ? "Strips removed; recorded audio retained in Removed Tracks"
                : why.isNotEmpty() ? "Strips not removed -- " + why
                : order.empty() ? "A saved session keeps at least one strip; nothing was removed"
                : "Could not remove strips; check disk permissions and Session File Backups");
}

void MainComponent::addTracks (const std::vector<zynforge::AddTracksDialog::Entry>& entries,
                               const QuestionScope& scope)
{
    if (entries.empty() || ! stillInScope (scope)) return;
    // A take, its finalization or LOCK can arrive behind the dialog, and the
    // engine refuses new strips under any of them without a word.
    if (engine.isTakeOnDisk() || sessionIoBusy.load() || sessionLocked)
    {
        showStatus (sessionLocked         ? "LOCKED -- no tracks were added"
                    : engine.isRecording() ? "No tracks were added -- a take started while the dialog was open"
                    : engine.isCaptureFinalizing() ? "No tracks were added -- the take is still being saved; try again in a moment"
                                           : "No tracks were added -- wait for the session operation to finish");
        return;
    }

    const int existing = engine.getRecorder().getNumTracks();
    int firstNew = existing;
    int newTracks = 0;
    for (const auto& e : entries)
        newTracks += e.count * (e.stereo ? 2 : 1);
    engine.setStripCount (juce::jlimit (0, 256, existing + newTracks));
    // What the engine really made, not what was asked for.
    const int target = engine.getRecorder().getNumTracks();
    if (target <= existing)
    {
        showStatus ("No tracks were added");
        return;
    }

    // Apply per-row naming + stereo flags to the just-added strips.
    int cursor = firstNew;
    int totalStereo = 0;
    for (const auto& e : entries)
    {
        for (int i = 0; i < e.count && cursor < target; ++i)
        {
            const int suffix = e.count > 1 ? i + 1 : 0;
            // No name typed: the strip stays unnamed, shown by its number and
            // recorded as Track_NN (TakeNames.h), as a cleared name leaves it.
            // Its number written in as a name stayed behind when the strip
            // moved, and a right half's "5 R" named its file once unlinked.
            const auto label = e.baseName.isEmpty() ? juce::String()
                             : suffix > 0           ? e.baseName + " " + juce::String (suffix)
                                                    : e.baseName;
            if (e.stereo && cursor + 1 < target)
            {
                engine.setTrackName  (cursor,     label);
                engine.setTrackName  (cursor + 1, label.isEmpty() ? juce::String() : label + " R");
                engine.setTrackStereo (cursor,     true);
                engine.setTrackStereo (cursor + 1, false);
                // Hard-pan the new pair L/R so it reproduces its full
                // stereo image from the start. Matches import.
                engine.setTrackPan (cursor,     -1.0f);
                engine.setTrackPan (cursor + 1,  1.0f);
                cursor += 2;
                ++totalStereo;
            }
            else
            {
                engine.setTrackName  (cursor, label);
                engine.setTrackStereo (cursor, false);
                ++cursor;
            }
        }
    }
    lastTrackCount = -1;   // force rebuild for stereo collapse
    showStatus ("Added " + zynforge::counted (cursor - firstNew, "track")
                + (totalStereo > 0 ? " (" + juce::String (totalStereo) + " stereo)"
                                    : juce::String()));
}

void MainComponent::removeStrip (int firstTrack, int width)
{
    if (engine.isRecording() || sessionIoBusy.load() || sessionLocked)
    {
        showStatus (sessionLocked         ? "LOCKED -- click UNLOCK to resume control"
                    : engine.isRecording() ? "Stop recording before removing a strip"
                                           : "Wait for the session operation to finish");
        return;
    }
    std::vector<int> order;
    for (int t = 0; t < engine.getRecorder().getNumTracks(); ++t)
        if (t < firstTrack || t >= firstTrack + width) order.push_back (t);
    condemnAllStrips();
    const bool ok = engine.reorderTracks (order);
    lastTrackCount = -1;
    const auto why = engine.getReorderRefusal();
    showStatus (ok ? "Strip removed; audio retained in Removed Tracks"
                : why.isNotEmpty() ? "Strip not removed -- " + why
                : order.empty() ? "A saved session keeps at least one strip; nothing was removed"
                : "Could not remove strip safely");
}

MainComponent::QuestionScope MainComponent::questionScope()
{
    return { engine.getActiveSessionDir(), engine.getRecorder().getTrackGeneration() };
}

bool MainComponent::stillInScope (const QuestionScope& scope)
{
    if (scope.session == engine.getActiveSessionDir()
        && scope.layout == engine.getRecorder().getTrackGeneration()) return true;
    showStatus ("The session changed while that question was open -- nothing was changed");
    return false;
}

void MainComponent::colourSelectedStrips()
{
    if (selectedLogical.empty()) return;
    if (! colourPickerMayOpen()) return;

    // Use the app's gradient StripColourPicker -- the same hue×shade palette
    // the per-strip swatch + EDIT recolour use -- not the OS colourspace
    // selector, so "Colour selected..." matches the rest of the app.
    const int first = *selectedLogical.begin();
    juce::Colour current = brand::brandOrange;
    if (first >= 0 && first < (int) strips.size() && strips[(size_t) first] != nullptr)
        current = strips[(size_t) first]->getResolvedColour();

    const std::set<int> sel = selectedLogical;   // snapshot for the callback
    juce::Component::SafePointer<MainComponent> self (this);
    auto picker = std::make_unique<zynforge::StripColourPicker> (
        current,
        [self, sel] (juce::Colour chosen)
        {
            if (self == nullptr) return;
            for (int logical : sel)
            {
                if (logical < 0 || logical >= (int) self->strips.size()) continue;
                const int phys = self->physicalFromLogicalIdx (logical);
                if (phys < 0 || phys >= self->engine.getRecorder().getNumTracks()) continue;
                self->engine.setTrackColour (phys, chosen);
                auto& t = self->engine.getRecorder().getTrack (phys);
                if (t.isStereo.load (std::memory_order_relaxed))
                    self->engine.setTrackColour (phys + 1, chosen);
            }
            self->lastTrackCount = -1;
        });

    // Each pick applies as it is made, so a take that starts behind the picker
    // closes it and keeps what is on screen.
    zynforge::closesForTake (&juce::CallOutBox::launchAsynchronously (
        std::move (picker),
        juce::Rectangle<int>{ getScreenBounds().getCentreX(),
                              getScreenBounds().getCentreY(), 1, 1 },
        nullptr));

    showStatus ("Picking colour for " + zynforge::counted ((int) selectedLogical.size(), "strip") + "...");
}

// A picker is modal: over a take it would stand in front of STOP.
bool MainComponent::colourPickerMayOpen()
{
    if (! engine.isRecording()) return true;
    showStatus ("Colours wait until the take has stopped -- the picker would stand in front of STOP");
    return false;
}

// Stereo logical<->physical mapping now lives on AudioEngine (it's a pure
// function of the recorder's per-track stereo flags). These thin forwarders
// keep the existing UI call sites working.
int MainComponent::physicalFromLogicalIdx (int logical)  { return engine.physicalFromLogical (logical); }
int MainComponent::logicalFromPhysicalIdx (int physical) { return engine.logicalFromPhysical (physical); }

void MainComponent::showBatchRenameDialog()
{
    const int total = engine.getRecorder().getNumTracks();
    if (total <= 0) { showStatus ("No channels to rename"); return; }
    if (engine.isRecording())
    { showStatus ("Batch rename waits until the take has stopped -- its window would stand in front of STOP"); return; }

    auto* aw = new juce::AlertWindow ("Rename Channels",
                                      "Edit any channel name, then Apply. Changes show "
                                      "immediately in the MIXER and EDIT views.",
                                      juce::MessageBoxIconType::NoIcon);
    aw->setLookAndFeel (&laf);   // grey ZynForge chrome (not JUCE-default navy)

    auto* table = new RenameTable (engine);
    table->setSize (440, table->preferredHeight());
    aw->addCustomComponent (table);   // AlertWindow lays it out but doesn't own it

    aw->addButton ("Apply",  1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    // A take that starts behind it closes it as Cancel: names typed so far are
    // not applied in the middle of a take the engineer did not start here.
    zynforge::closesForTake (aw);

    juce::Component::SafePointer<MainComponent> self (this);
    aw->enterModalState (true,
        juce::ModalCallbackFunction::create ([self, aw, table, scope = questionScope()] (int result)
        {
            std::unique_ptr<juce::AlertWindow> disposeAw (aw);
            std::unique_ptr<RenameTable>       disposeTable (table);
            if (self != nullptr && result != 1 && self->engine.isRecording())
            { self->showStatus ("Rename Channels closed for the take -- nothing was renamed"); return; }
            if (result != 1 || self == nullptr || ! self->stillInScope (scope)) return;

            table->applyTo (self->engine);
            self->lastTrackCount = -1;   // force a strip rebuild so names refresh
            self->showStatus ("Channel names updated");
        }),
        false);

    // Land in the first name field so the engineer can type → Tab →
    // type straight down the input list without reaching for the mouse.
    juce::Component::SafePointer<RenameTable> safeTable (table);
    juce::MessageManager::callAsync ([safeTable]
    {
        if (safeTable != nullptr) safeTable->focusRow (0);
    });
}

void MainComponent::showBatchColourDialog()
{
    const int total = engine.getRecorder().getNumTracks();
    if (total <= 0) { showStatus ("No channels to colour"); return; }
    if (engine.isRecording())
    { showStatus ("Batch colour waits until the take has stopped -- its window would stand in front of STOP"); return; }

    // Snapshot every colour so Cancel can revert (the table applies live).
    std::vector<juce::uint32> snapshot;
    snapshot.reserve ((size_t) total);
    for (int i = 0; i < total; ++i)
        snapshot.push_back (engine.getRecorder().getTrack (i)
                               .colourARGB.load (std::memory_order_relaxed));

    auto* aw = new juce::AlertWindow ("Batch Colour Channels",
                                      "Click a channel's swatch to recolour it, or colour a whole "
                                      "range at once. Changes apply live -- keep going for as many "
                                      "channels as you like, then Done (or Cancel to revert).",
                                      juce::MessageBoxIconType::NoIcon);
    aw->setLookAndFeel (&laf);   // grey ZynForge chrome (not JUCE-default navy)

    juce::Component::SafePointer<MainComponent> self (this);
    const auto scope = questionScope();
    auto* table = new BatchColourTable (engine,
        [self] { if (self != nullptr) self->lastTrackCount = -1; },
        [self, scope] { return self != nullptr && self->stillInScope (scope); });
    table->setSize (460, table->preferredHeight());
    aw->addCustomComponent (table);
    aw->addButton ("Done",   1, juce::KeyPress (juce::KeyPress::returnKey));
    aw->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    zynforge::closesForTake (aw);   // closed for a take: as Done, see below

    aw->enterModalState (true,
        juce::ModalCallbackFunction::create ([self, aw, table, snapshot, total, scope] (int result)
        {
            std::unique_ptr<juce::AlertWindow>     disposeAw (aw);
            std::unique_ptr<BatchColourTable>      disposeTable (table);
            if (self == nullptr || ! self->stillInScope (scope)) return;
            // Closed because a take started behind it: the colours already on
            // screen stay. Taking them back mid-show would be the surprise.
            if (result != 1 && self->engine.isRecording())
            {
                self->lastTrackCount = -1;
                self->showStatus ("Batch Colour closed for the take -- the colours picked stay");
                return;
            }
            if (result != 1)   // Cancel -> restore the snapshot
            {
                for (int i = 0; i < total && i < (int) snapshot.size(); ++i)
                    self->engine.setTrackColour (i, juce::Colour (snapshot[(size_t) i]));
                self->lastTrackCount = -1;
                self->showStatus ("Batch colour cancelled");
                return;
            }
            self->lastTrackCount = -1;
            self->showStatus ("Channel colours updated");
        }),
        false);
}

void MainComponent::importChannelNamesFromCsv()
{
    // The file panel is modal: it would stand in front of STOP.
    if (waitsForTake ("Import Channel Names")) return;
    chooser = std::make_unique<juce::FileChooser> (
        "Import channel names from CSV", getSessionsRoot(), "*.csv;*.txt");
    juce::Component::SafePointer<MainComponent> self (this);
    chooser->launchAsync (juce::FileBrowserComponent::openMode
                          | juce::FileBrowserComponent::canSelectFiles,
        [self, scope = questionScope()] (const juce::FileChooser& fc)
        {
            if (self == nullptr) return;
            const auto f = fc.getResult();
            if (! f.existsAsFile()) return;
            // Names go by index, so only into the strips the panel was opened over.
            if (! self->stillInScope (scope) || self->sessionLocked || self->engine.isRecording())
            {
                self->showStatus (self->sessionLocked ? "LOCKED -- no channel names were imported"
                                  : self->engine.isRecording() ? "No channel names were imported -- a take started while the panel was open"
                                                               : "No channel names were imported -- the session or its strips changed while the panel was open");
                return;
            }
            const auto names = zynforge::channelcsv::parseNames (f.loadFileAsString());
            if (names.isEmpty()) { self->showStatus ("No channel names found in " + f.getFileName()); return; }

            const int n = self->engine.getRecorder().getNumTracks();
            int applied = 0;
            for (int i = 0; i < names.size() && i < n; ++i)
                if (names[i].isNotEmpty())   // an unnamed channel keeps its name
                { self->engine.setTrackName (i, names[i]); ++applied; }
            self->lastTrackCount = -1;
            self->showStatus ("Imported " + zynforge::counted (applied, "channel name") + " from "
                        + f.getFileName()
                        + (names.size() > n ? "  (" + juce::String (names.size() - n)
                                              + " extra ignored)" : juce::String()));
        });
}

void MainComponent::createSessionFromCsv()
{
    if (refuseWhileSessionPickerOpen()) return;
    if (sessionIoBusy.load()) { showStatus ("Wait for the session file operation to finish"); return; }
    if (engine.isRecording()) { showStatus ("Stop recording before creating a session"); return; }
    // Said before a file is picked: the session could not be made anyway.
    if (const auto refusal = newSessionDriveRefusal (newSessionsRoot (engine)); refusal.isNotEmpty())
    { showStatus (refusal); return; }

    chooser = std::make_unique<juce::FileChooser> (
        "New session from CSV", getSessionsRoot(), "*.csv;*.txt");
    juce::Component::SafePointer<MainComponent> self (this);
    launchSessionPicker ("New Session from CSV", juce::FileBrowserComponent::openMode
                          | juce::FileBrowserComponent::canSelectFiles,
        [self, scope = questionScope()] (const juce::File& csv)
        {
            if (self == nullptr || ! csv.existsAsFile()) return;
            // Replacing was confirmed for the session open when the panel
            // opened, not for one a Finder open put there behind it.
            if (! self->stillInScope (scope)) return;
            if (self->sessionIoBusy.load() || self->engine.isRecording())
            {
                self->showStatus ("No session was created -- a take or a session job started while the panel was open");
                return;
            }
            self->completeSessionFromCsv (csv);
        });
}

void MainComponent::completeSessionFromCsv (const juce::File& f)
{
    if (! f.existsAsFile()) return;
    const auto names = zynforge::channelcsv::parseNames (f.loadFileAsString());
    if (names.isEmpty()) { showStatus ("No channel names found in " + f.getFileName()); return; }

    zynforge::NewSessionDialog::Result r;
    r.name          = f.getFileNameWithoutExtension();
    r.location      = newSessionsRoot (engine);   // never ~/Music in place of an unplugged drive
    r.captureFormat = engine.getRecorder().getCaptureFormat();
    r.sampleRate    = pendingSampleRate;
    const auto dir  = createSessionFolderStructure (r);
    if (! dir.isDirectory())
    {
        showStatus (sessionCreateFailureMessage());
        return;
    }

    engine.setActiveSessionDir (dir);
    // Stop the live strips' meter timers before setStripCount frees any
    // TrackState they reference (a CSV with fewer names than the current count
    // shrinks the recorder vector); strips rebuild on the next 10 Hz tick.
    condemnAllStrips();
    engine.clearAllStripOverrides();
    engine.setStripCount (names.size());
    for (int i = 0; i < names.size(); ++i)
        if (names[i].isNotEmpty())
            engine.setTrackName (i, names[i]);
    lastTrackCount = -1;
    loadSetlistFromActiveSession();
    loadUILayoutFromActiveSession();
    const bool saved = saveSessionStateTo (dir);   // persist the names + strip count now

    showStatus (newSessionStatus ("New session '" + dir.getFileName() + "' with " + juce::String (names.size())
                + " channels from " + f.getFileName() + notSavedWarning (saved)));
}

// The strips exist only in memory until this first save lands, and the next
// autosave is minutes away.
juce::String MainComponent::notSavedWarning (bool saved) const
{
    if (saved) return {};
    return "; WARNING: session state was not saved"
         + (lastMetadataSaveError.isNotEmpty() ? " (" + lastMetadataSaveError + ")" : juce::String());
}

bool MainComponent::setStereoLink (int i, bool link)
{
    if (i < 0 || i + 1 >= engine.getRecorder().getNumTracks()) return false;
    if (link && engine.getRecorder().getTrack (i + 1).isStereo.load())
    { showStatus ("Unlink the neighbouring stereo pair first"); return false; }
    if (const auto why = engine.stereoLinkRefusal (i, link); why.isNotEmpty())
    { showStatus (why); return false; }
    if (! engine.linkStereoPair (i, link))
    { showStatus ("Stop recording before linking or unlinking a stereo pair"); return false; }
    if (link)
    {
        const auto wrapped = engine.pairWrapNotice (i);
        if (wrapped.isNotEmpty()) showStatus (wrapped);
    }
    // Trigger a full rebuild on the next timer tick.
    lastTrackCount = -1;
    return true;
}

bool MainComponent::convertStripToStereo (int track)
{
    if (! canMutateTimeline ("making a channel stereo")) return false;
    juce::String why;
    if (const auto refusal = engine.stereoConversionRefusal (track); refusal.isNotEmpty())
    { showStatus (refusal); return false; }
    // The strips are rebuilt anyway; nothing may sample a TrackState while the
    // recorder grows, moves the strips and (on a refusal) shrinks again.
    condemnAllStrips();
    zynforge::AudioEngine::StereoConversion moved;
    const bool ok = engine.convertToStereo (track, &why, &moved);
    lastTrackCount = -1;
    if (! ok) { showStatus (why); return false; }

    // Undo cannot take a conversion back, and an older mixer step restores the
    // strip as it was before it: Cmd+Z would unlink the pair and leave a stray
    // "<name> R" strip. So the history goes, on every path (a middle strip's
    // reorder already empties it), and the status line says so.
    const bool hadUndo = undoManager.canUndo() || undoManager.canRedo();
    undoManager.clearUndoHistory();
    clipClipboard = juce::var();
    rebaselineMixerUndo();

    // Cues saved before it move the same way, so a recall can't undo the room
    // it made, then the session saves at once: reorderTracks wrote only the
    // half-made layout to session_mix.json.
    zynforge::stereoconvert::carryCues (cues, moved);
    setlistBar.setCues (cues, currentCueIndex);
    if (engine.getActiveSessionDir().isDirectory()) saveCueChanges ({});

    const int numInputs = engine.getCurrentDeviceInputCount();
    auto& rec = engine.getRecorder();
    const int inL = zynforge::listenedInput (track,     rec.getTrack (track)    .inputRouting.load(), numInputs);
    const int inR = zynforge::listenedInput (track + 1, rec.getTrack (track + 1).inputRouting.load(), numInputs);
    const auto inputs = inL < 0 ? juce::String ("no input")
                      : inR == inL + 1 ? "In " + juce::String (inL + 1) + "-" + juce::String (inR + 1)
                      : "In " + juce::String (inL + 1) + " + In " + juce::String (inR + 1);
    auto message = "Strip " + juce::String (track + 1) + " is now stereo (" + inputs + ")";
    // Say what moved to make room, so a repatch is never a surprise. "Input
    // and output" only when the same strips moved both.
    const bool sameStrips = moved.inputsMoved == moved.outputsMoved && moved.bothMoved == moved.inputsMoved;
    if (moved.inputsMoved > 0 && sameStrips)
        message << "; " << zynforge::counted (moved.inputsMoved, "strip") << " moved one input and output on";
    else
    {
        if (moved.inputsMoved > 0)
            message << "; " << zynforge::counted (moved.inputsMoved, "strip") << " moved one input on";
        if (moved.outputsMoved > 0)
            message << "; " << zynforge::counted (moved.outputsMoved, "strip") << " moved one output on";
    }
    if (moved.pastLastInput > 0)
        message << "; " << zynforge::counted (moved.pastLastInput, "strip") << " now past this device's last input";
    if (moved.pastLastOutput > 0)
        message << "; " << zynforge::counted (moved.pastLastOutput, "strip") << " now past this device's last output";
    if (moved.rightPastLastOutput)
        message << "; the right half's output is past this device's last output";
    const auto wrapped = engine.pairWrapNotice (track);
    if (wrapped.isNotEmpty()) message << "; " << wrapped;
    if (hadUndo) message << "; undo history cleared";
    showStatus (message);
    return true;
}

void MainComponent::createSessionFromConsole()
{
    if (sessionIoBusy.load()) { showStatus ("Wait for the session file operation to finish"); return; }
    if (engine.isRecording()) { showStatus ("Stop recording before creating a session"); return; }
    // Said before the desk is asked: the session could not be made anyway.
    if (const auto refusal = newSessionDriveRefusal (newSessionsRoot (engine)); refusal.isNotEmpty())
    { showStatus (refusal); return; }

    // A connected console link is the one place an X32 can answer from, and
    // the only path that hears stereo links. The OSC listener path below is
    // names only.
    const bool viaLink = consoleLink.isConnected() && consoleLink.getProfile().canReadNames;
    int stereoPairsAsked = 0;
    if (viaLink)
    {
        engine.getRemotes().setConsoleNameCapture (true);
        consoleLink.requestChannelNames (consoleLink.getProfile().inputChannels);
        stereoPairsAsked = consoleLink.requestStereoLinks();
        showStatus ("Requesting channel names from " + consoleLink.getHost() + " -- building session in ~3 s...");
    }
    else
    {
        auto* p = engine.getAppProps();
        const int  dialect = p ? p->getIntValue ("cs_console_dialect", 1) : 1;
        const auto key     = p ? p->getValue ("cs_console_key", "digico") : juce::String ("digico");
        const auto ip = p ? p->getValue ("cs_" + key + "_ip").trim() : juce::String();
        const int  rx = p ? p->getIntValue ("cs_" + key + "_port", 8001) : 8001;
        if (ip.isEmpty())
        { showStatus ("Set the Console IP first (Control Surfaces -> console -> Console IP)."); return; }

        // Listen on the chosen console's dialect so replies are parsed, capture
        // incoming names, then nudge the console to report them. What the
        // listener was is remembered and put back when this ends, however it
        // ends: a listener left open takes names, markers and scene recalls
        // from anyone on the network, with no token.
        auto& remotes = engine.getRemotes();
        if (! oscBeforeConsoleSession.has_value())
            oscBeforeConsoleSession = OscBeforeConsoleSession { remotes.isOscListening(), remotes.getOscDialect() };
        if (remotes.isOscListening())
            remotes.setOscDialect (dialect);   // same port, and a tablet keeps its token
        else if (! remotes.startOsc (oscListenPort(), dialect))
        {
            restoreOscAfterConsoleSession();
            showStatus ("Couldn't listen for the desk on UDP port " + juce::String (oscListenPort())
                        + " -- another app may hold it");
            return;
        }
        remotes.setConsoleNameCapture (true);
        if (! remotes.requestConsoleChannelNames (ip, rx, dialect))
        {
            remotes.setConsoleNameCapture (false);
            restoreOscAfterConsoleSession();
            showStatus ("Couldn't reach console at " + ip + ":" + juce::String (rx));
            return;
        }
        showStatus ("Requesting channel names from " + ip + " -- building session in ~3 s...");
    }

    juce::Component::SafePointer<MainComponent> self (this);
    juce::Timer::callAfterDelay (3000, [self, viaLink, stereoPairsAsked,
                                        sessionAtPress = engine.getActiveSessionDir()]
    {
        if (self != nullptr) self->finishSessionFromConsole (sessionAtPress, viaLink, stereoPairsAsked);
    });
}

// The engineer agreed to replace the session that was open three seconds ago,
// with the app as it was then.
void MainComponent::finishSessionFromConsole (const juce::File& sessionAtPress, bool viaLink, int stereoPairsAsked)
{
    engine.getRemotes().setConsoleNameCapture (false);
    restoreOscAfterConsoleSession();
    const auto names = engine.getRemotes().takeCapturedConsoleNames();
    const auto links = engine.getRemotes().takeCapturedStereoLinks();

    const juce::String refusal = sessionLocked ? "the session is locked"
                               : sessionIoBusy.load() ? "a session operation is running"
                               : engine.isTakeOnDisk() || captureMetadataPending ? "a take is running"
                               : engine.getActiveSessionDir() != sessionAtPress ? "another session was opened"
                               : "";
    if (refusal.isNotEmpty())
    {
        showStatus ("Session from console stopped -- " + refusal);
        return;
    }
    if (names.empty())
    {
        showStatus ("No channel names received -- check the desk is sending OSC to this Mac.");
        return;
    }
    buildSessionFromConsole (names, links, stereoPairsAsked, viaLink ? "Console " : "DiGiCo ");
}

void MainComponent::restoreOscAfterConsoleSession()
{
    if (! oscBeforeConsoleSession.has_value()) return;
    const auto before = *oscBeforeConsoleSession;
    oscBeforeConsoleSession.reset();
    auto& remotes = engine.getRemotes();
    if (! before.listening) remotes.stopOsc();
    else if (remotes.isOscListening()) remotes.setOscDialect (before.dialect);
}

void MainComponent::buildSessionFromConsole (const std::map<int, juce::String>& names,
                                             const std::map<int, bool>& stereoLinks,
                                             int stereoPairsAsked, const juce::String& namePrefix)
{
    if (names.empty()) return;
    int maxCh = names.rbegin()->first;   // highest 1-based channel
    // A desk leaves a name blank easily, and the right half of a pair is the
    // usual one. The pair still needs its second strip.
    for (const auto& [left, linked] : stereoLinks)
        if (linked && left <= maxCh) maxCh = juce::jmax (maxCh, left + 1);

    zynforge::NewSessionDialog::Result r;
    r.name          = namePrefix + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M");
    r.location      = newSessionsRoot (engine);   // never ~/Music in place of an unplugged drive
    r.captureFormat = engine.getRecorder().getCaptureFormat();
    r.sampleRate    = pendingSampleRate;
    const auto dir  = createSessionFolderStructure (r);
    if (! dir.isDirectory())
    {
        showStatus (sessionCreateFailureMessage());
        return;
    }

    engine.setActiveSessionDir (dir);
    engine.clearAllStripOverrides();
    condemnAllStrips();   // console-session rebuild resizes the recorder vector; stop strip timers first
    engine.setStripCount (maxCh);
    for (const auto& kv : names)
    {
        const int i = kv.first - 1;
        if (i >= 0 && i < maxCh) engine.setTrackName (i, kv.second);
    }
    int pairsLinked = 0;
    for (const auto& [left, linked] : stereoLinks)
        if (linked && setStereoLink (left - 1, true)) ++pairsLinked;
    lastTrackCount = -1;
    loadSetlistFromActiveSession();
    loadUILayoutFromActiveSession();
    const bool saved = saveSessionStateTo (dir);

    auto status = "Session created from console: " + zynforge::counted ((int) names.size(), "named channel");
    if (stereoPairsAsked == 0)
        status << " -- this desk reports no stereo data, so link stereo pairs by hand";
    else if ((int) stereoLinks.size() < stereoPairsAsked)
        status << ", " << zynforge::counted (pairsLinked, "stereo pair") << " linked -- only " << (int) stereoLinks.size()
               << " of " << stereoPairsAsked << " link states arrived, so check the rest by hand";
    else
        status << ", " << zynforge::counted (pairsLinked, "stereo pair") << " linked";
    showStatus (newSessionStatus (status + notSavedWarning (saved)));
}
