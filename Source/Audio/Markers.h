#pragma once

#include <functional>
#include <map>
#include <memory>

#include <juce_core/juce_core.h>

#include <vector>

namespace zynforge
{
    struct Marker
    {
        juce::int64  sampleOffset { 0 };
        juce::String name;
        // "user" and "song" divide a show into songs. The rest mark a place:
        // "split" (where a clip was cut), "range" (range in/out), "scene".
        juce::String type { "user" };

        // Pro Tools-style "Memory Location" recall fields. When set,
        // a Cmd+N jump to this marker also restores the EDIT-view
        // zoom level and the logical-strip visibility mask. Absent
        // (zoom <= 0) = jump position only, leave layout alone.
        // visibleTracks is a list of logical strip indices that
        // should be shown; empty + zoom > 0 means "show all".
        float                     zoom         { -1.0f };
        std::vector<int>          visibleTracks;
        juce::String runtimeId { juce::Uuid().toString() };
    };

    // Per-session marker list. Persisted as markers.json in the session dir.
    // Mutated only from the message thread; read by UI thread.
    class MarkersManager
    {
    public:
        // Set the active session. Tries to load markers.json from the
        // directory; clears the in-memory list if absent.
        MarkersManager();
        ~MarkersManager();
        MarkersManager (const MarkersManager&) = delete;
        MarkersManager& operator= (const MarkersManager&) = delete;

        void setContext (const juce::File& sessionDir, double sampleRate);
        void clearContext();

        // True while the session's volume must not be touched from the calling
        // thread (a take is on disk, and a dead mount would freeze STOP). Saves
        // then go to a writer thread and the markers stay safe in memory.
        std::function<bool()> deferDiskWhile;

        bool hasContext() const
        {
            return diskDeferred() ? sessionDir != juce::File() : sessionDir.isDirectory();
        }
        juce::File getSessionDir() const       { return sessionDir; }
        double     getSampleRate() const       { return sampleRate; }

        void  drop (juce::int64 sampleOffset, const juce::String& name = {},
                    const juce::String& type = "user");
        void  clear();
        int   getCount() const                 { return (int) markers.size(); }
        Marker getLast() const;
        juce::String lastDroppedId;

        const std::vector<Marker>& getAll() const noexcept { return markers; }
        Marker getMarker (int i) const;
        // Where the marker with this runtimeId sits now, or -1. A list index
        // goes stale across any await: markers stay sorted by position, so one
        // dropped ahead of it shifts every later index.
        int    indexOfId (const juce::String& runtimeId) const;
        void   removeMarker (int i);
        void   renameMarker (int i, const juce::String& newName);
        void   setMarkerSample (int i, juce::int64 sample);
        void   replaceAll (std::vector<Marker> newMarkers);
        void   insert (Marker marker);
        void   removeById (const juce::String& runtimeId);

        bool save() const;
        bool load();
        // A save moved a damaged markers.json aside rather than replace it.
        std::function<void (const juce::File& kept)> onDamagedFileKept;

        // A list whose write did not land (a drive pulled or full, a folder
        // gone) stays owed to its folder: load() of that folder serves it, and
        // it is written again on a writer thread, a few seconds after each try,
        // whenever retryOwedWrites runs (the window's clock). Each folder has a
        // writer of its own, so one stuck on a dead drive holds up no other.
        void retryOwedWrites();
        // At quit: one more try at every owed list, waiting up to waitMs in
        // all. True when nothing is owed any more.
        bool flushOwedWrites (int waitMs);
        // The folders whose newest list has not reached the disk.
        juce::Array<juce::File> owedFolders() const;
        // Message thread. A list a folder's drive did not take (saved false),
        // once per run of failures, and saved true once it lands after all.
        std::function<void (const juce::File& dir, bool saved)> onSaveTrouble;

        struct SaveQueue;
        // Called on the writer thread just before it touches the disk.
        void setBeforeDeferredWriteForTests (std::function<void()> hook);
        void setRetryDelayForTests (int ms);

    private:
        bool diskDeferred() const { return deferDiskWhile != nullptr && deferDiskWhile(); }

        // Keep `markers` ascending by sampleOffset (stable, so equal-position
        // markers preserve insertion order). Consumers — next/previous nav,
        // timeline draw order — assume ascending.
        void sortByPosition();

        juce::File   sessionDir;
        double       sampleRate { 48000.0 };
        std::vector<Marker> markers;
        // Monotonic within a session; drives the default "Marker N" name so a
        // removeMarker() can't make the next auto-name collide with an existing
        // one (which the old markers.size()+1 scheme did).
        int          markerCounter { 0 };
        // One queue per folder, by path. Message thread only.
        mutable std::map<juce::String, std::shared_ptr<SaveQueue>> saveQueues;
        std::shared_ptr<SaveQueue> queueFor (const juce::File& dir) const;
        // What a queue's late answer finds: null once this manager is gone.
        std::shared_ptr<MarkersManager*> self { std::make_shared<MarkersManager*> (this) };
        std::function<void()> beforeWriteForTests;
        int retryDelayMs { 5000 };
    };
}
