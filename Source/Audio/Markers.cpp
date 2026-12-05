#include "Markers.h"
#include "AtomicFile.h"
#include "SessionRepair.h"

#include <juce_events/juce_events.h>

#include <algorithm>
#include <mutex>
#include <optional>
#include <thread>

namespace zynforge
{
    static juce::File markersFileFor (const juce::File& dir)
    {
        return dir.getChildFile ("markers.json");
    }

    static bool writeMarkers (const juce::File& dir, const juce::String& json, juce::File& kept)
    {
        if (! dir.isDirectory()) return false;
        kept = sessionrepair::keepIfUnreadable (markersFileFor (dir));
        return atomicfile::writeText (markersFileFor (dir), json);
    }

    // One folder's lists on their way to its disk. Only the newest matters,
    // each one is the whole list, and the thread exits once nothing is
    // waiting. It owns this and nothing of the manager, so a write that never
    // returns strands only that thread and that folder: each folder has a
    // queue of its own, and another session's markers go on landing.
    struct MarkersManager::SaveQueue
    {
        struct Save { juce::File dir; juce::String json; };

        std::mutex lock;
        std::optional<Save> waiting;
        // The newest list handed to the queue, until a write of it lands. A
        // reload of that folder reads this, not a file the write has not
        // reached, and a failed write leaves it here to be written again.
        std::optional<Save> unlanded;
        bool writing { false };
        // The last write of `unlanded` did not land: it is written again once
        // retryAtMs has passed, and the failure is said once per run of them.
        bool failed { false }, failureTold { false };
        double retryAtMs { 0.0 };
        int retryDelayMs { 5000 };
        std::function<void()> beforeWriteForTests;
        // The manager, read and cleared on the message thread only: null once
        // it is gone, so a write that lands later tells nobody.
        std::shared_ptr<MarkersManager*> owner;

        // Later saves must queue behind a write in progress, or a slow old list
        // could land on top of a newer one.
        bool isBusy()
        {
            const std::lock_guard<std::mutex> guard (lock);
            return writing;
        }

        std::optional<juce::String> owedList()
        {
            const std::lock_guard<std::mutex> guard (lock);
            if (unlanded.has_value()) return unlanded->json;
            return std::nullopt;
        }

        // Message thread: what the owner is told about a failed or landed list.
        static void tell (const std::shared_ptr<SaveQueue>& queue, const juce::File& dir, bool saved)
        {
            if (auto* manager = *queue->owner; manager != nullptr && manager->onSaveTrouble != nullptr)
                manager->onSaveTrouble (dir, saved);
        }

        // A write of `save` finished. True in `tellFailure` / `tellLanded` when
        // that is news to the engineer. Under the lock.
        void settle (const Save& save, bool written, bool& tellFailure, bool& tellLanded)
        {
            const bool newest = unlanded.has_value() && unlanded->dir == save.dir && unlanded->json == save.json;
            if (! newest) return;   // a newer list is on its way
            if (written)
            {
                unlanded.reset();
                tellLanded = failureTold;
                failed = failureTold = false;
                return;
            }
            failed = true;
            retryAtMs = juce::Time::getMillisecondCounterHiRes() + retryDelayMs;
            tellFailure = ! failureTold;
            failureTold = true;
        }

        // A list the message thread wrote itself, or could not. Only with no
        // writer running, so nothing else touches the queue meanwhile.
        static void settleOnMessageThread (const std::shared_ptr<SaveQueue>& queue, const Save& save, bool written)
        {
            bool tellFailure = false, tellLanded = false;
            {
                const std::lock_guard<std::mutex> guard (queue->lock);
                if (written)
                {
                    // The newest list landed: whatever was owed here is out of date.
                    queue->unlanded.reset();
                    tellLanded = queue->failureTold;
                    queue->failed = queue->failureTold = false;
                }
                else
                {
                    queue->unlanded = save;
                    queue->settle (save, false, tellFailure, tellLanded);
                }
            }
            if (tellFailure || tellLanded) tell (queue, save.dir, tellLanded);
        }

        static void startWriter (const std::shared_ptr<SaveQueue>& queue)
        {
            std::thread ([queue]
            {
                juce::Thread::setCurrentThreadName ("Marker writer");
                for (;;)
                {
                    Save next;
                    std::function<void()> hook;
                    {
                        const std::lock_guard<std::mutex> guard (queue->lock);
                        if (! queue->waiting.has_value()) { queue->writing = false; return; }
                        next = std::move (*queue->waiting);
                        queue->waiting.reset();
                        hook = queue->beforeWriteForTests;
                    }
                    if (hook != nullptr) hook();
                    juce::File kept;
                    const bool written = writeMarkers (next.dir, next.json, kept);
                    bool tellFailure = false, tellLanded = false;
                    {
                        const std::lock_guard<std::mutex> guard (queue->lock);
                        queue->settle (next, written, tellFailure, tellLanded);
                    }
                    if (kept != juce::File())
                        juce::MessageManager::callAsync ([queue, kept]
                        {
                            if (auto* manager = *queue->owner; manager != nullptr && manager->onDamagedFileKept != nullptr)
                                manager->onDamagedFileKept (kept);
                        });
                    if (tellFailure || tellLanded)
                        juce::MessageManager::callAsync ([queue, dir = next.dir, tellLanded]
                                                         { tell (queue, dir, tellLanded); });
                }
            }).detach();
        }

        static void add (const std::shared_ptr<SaveQueue>& queue, Save save)
        {
            {
                const std::lock_guard<std::mutex> guard (queue->lock);
                queue->unlanded = save;
                queue->waiting = std::move (save);
                if (queue->writing) return;
                queue->writing = true;
            }
            startWriter (queue);
        }

        // A list a write did not land goes to the writer again, once its delay
        // is up (`now` skips the delay). Never on the message thread's own
        // disk access: the drive that failed may be the one that hangs.
        static void retry (const std::shared_ptr<SaveQueue>& queue, bool now)
        {
            {
                const std::lock_guard<std::mutex> guard (queue->lock);
                if (! queue->unlanded.has_value() || ! queue->failed || queue->writing) return;
                if (! now && juce::Time::getMillisecondCounterHiRes() < queue->retryAtMs) return;
                queue->waiting = queue->unlanded;
                queue->writing = true;
            }
            startWriter (queue);
        }
    };

    MarkersManager::MarkersManager() = default;

    MarkersManager::~MarkersManager()
    {
        *self = nullptr;
    }

    std::shared_ptr<MarkersManager::SaveQueue> MarkersManager::queueFor (const juce::File& dir) const
    {
        auto& queue = saveQueues[dir.getFullPathName()];
        if (queue == nullptr)
        {
            queue = std::make_shared<SaveQueue>();
            queue->owner = self;
            queue->retryDelayMs = retryDelayMs;
            queue->beforeWriteForTests = beforeWriteForTests;
        }
        return queue;
    }

    void MarkersManager::setBeforeDeferredWriteForTests (std::function<void()> hook)
    {
        beforeWriteForTests = hook;
        for (auto& entry : saveQueues)
        {
            const std::lock_guard<std::mutex> guard (entry.second->lock);
            entry.second->beforeWriteForTests = hook;
        }
    }

    void MarkersManager::setRetryDelayForTests (int ms)
    {
        retryDelayMs = ms;
        for (auto& entry : saveQueues)
        {
            const std::lock_guard<std::mutex> guard (entry.second->lock);
            entry.second->retryDelayMs = ms;
            entry.second->retryAtMs = juce::jmin (entry.second->retryAtMs,
                                                  juce::Time::getMillisecondCounterHiRes() + ms);
        }
    }

    void MarkersManager::retryOwedWrites()
    {
        for (auto it = saveQueues.begin(); it != saveQueues.end();)
        {
            auto queue = it->second;
            SaveQueue::retry (queue, false);
            bool idle;
            {
                const std::lock_guard<std::mutex> guard (queue->lock);
                idle = ! queue->writing && ! queue->unlanded.has_value();
            }
            // Nothing owed and no writer: the queue is made again by the next save.
            if (idle && juce::File (it->first) != sessionDir) it = saveQueues.erase (it);
            else                                               ++it;
        }
    }

    bool MarkersManager::flushOwedWrites (int waitMs)
    {
        const auto end = juce::Time::getMillisecondCounterHiRes() + waitMs;
        for (auto& entry : saveQueues)
            SaveQueue::retry (entry.second, true);
        for (;;)
        {
            bool busy = false, owed = false;
            for (auto& entry : saveQueues)
            {
                const std::lock_guard<std::mutex> guard (entry.second->lock);
                busy = busy || entry.second->writing;
                owed = owed || entry.second->unlanded.has_value();
            }
            if (! busy) return ! owed;
            if (juce::Time::getMillisecondCounterHiRes() >= end) return false;
            juce::Thread::sleep (5);
        }
    }

    juce::Array<juce::File> MarkersManager::owedFolders() const
    {
        juce::Array<juce::File> folders;
        for (auto& entry : saveQueues)
        {
            const std::lock_guard<std::mutex> guard (entry.second->lock);
            if (entry.second->unlanded.has_value()) folders.add (entry.second->unlanded->dir);
        }
        return folders;
    }

    void MarkersManager::setContext (const juce::File& dir, double sr)
    {
        // The folder already here: the list in memory is the newest there is.
        // Every change went through save(), and a deferred write of it may not
        // have landed yet (a take's STOP and the next RECORD both land here).
        if (dir == sessionDir && dir != juce::File())
        {
            sampleRate = sr > 0 ? sr : sampleRate;
            return;
        }
        sessionDir = dir;
        sampleRate = sr > 0 ? sr : sampleRate;
        markers.clear();
        // Default names count within this session: the next "Marker N" follows
        // its own markers, not the last session's.
        markerCounter = 0;
        load();
    }

    void MarkersManager::clearContext()
    {
        sessionDir = juce::File();
        markers.clear();
        markerCounter = 0;
    }

    void MarkersManager::sortByPosition()
    {
        std::stable_sort (markers.begin(), markers.end(),
                          [] (const Marker& a, const Marker& b)
                          { return a.sampleOffset < b.sampleOffset; });
    }

    void MarkersManager::drop (juce::int64 sampleOffset, const juce::String& name,
                               const juce::String& type)
    {
        Marker m;
        m.sampleOffset = sampleOffset;
        m.type = type;

        if (name.isNotEmpty())
        {
            m.name = name;
        }
        else
        {
            // Monotonic counter, then bump past any collision (e.g. after a
            // removeMarker left an existing "Marker N") so auto-names stay unique.
            auto nameInUse = [this] (const juce::String& n)
            {
                for (const auto& existing : markers)
                    if (existing.name == n) return true;
                return false;
            };
            juce::String candidate;
            do { candidate = "Marker " + juce::String (++markerCounter); }
            while (nameInUse (candidate));
            m.name = candidate;
        }

        lastDroppedId = m.runtimeId;
        markers.push_back (std::move (m));
        sortByPosition();
        save();
    }

    void MarkersManager::clear()
    {
        markers.clear();
        save();
    }

    Marker MarkersManager::getLast() const
    {
        if (markers.empty()) return {};
        return markers.back();
    }

    Marker MarkersManager::getMarker (int i) const
    {
        if (i < 0 || i >= (int) markers.size()) return {};
        return markers[(std::size_t) i];
    }

    int MarkersManager::indexOfId (const juce::String& runtimeId) const
    {
        for (int i = 0; i < (int) markers.size(); ++i)
            if (markers[(std::size_t) i].runtimeId == runtimeId) return i;
        return -1;
    }

    void MarkersManager::removeMarker (int i)
    {
        if (i < 0 || i >= (int) markers.size()) return;
        markers.erase (markers.begin() + i);
        save();
    }

    void MarkersManager::renameMarker (int i, const juce::String& newName)
    {
        if (i < 0 || i >= (int) markers.size()) return;
        markers[(std::size_t) i].name = newName;
        save();
    }

    void MarkersManager::setMarkerSample (int i, juce::int64 sample)
    {
        if (i < 0 || i >= (int) markers.size()) return;
        markers[(std::size_t) i].sampleOffset = sample;
        sortByPosition();
        save();
    }

    void MarkersManager::replaceAll (std::vector<Marker> newMarkers)
    {
        markers = std::move (newMarkers);
        sortByPosition();
        save();
    }

    void MarkersManager::insert (Marker marker)
    {
        markers.push_back (std::move (marker));
        sortByPosition();
        save();
    }

    void MarkersManager::removeById (const juce::String& runtimeId)
    {
        markers.erase (std::remove_if (markers.begin(), markers.end(),
                                       [&runtimeId] (const Marker& m) { return m.runtimeId == runtimeId; }),
                       markers.end());
        save();
    }

    bool MarkersManager::save() const
    {
        if (sessionDir == juce::File()) return false;
        const auto queue = queueFor (sessionDir);
        const bool deferred = diskDeferred() || queue->isBusy();

        juce::DynamicObject::Ptr root (new juce::DynamicObject());
        root->setProperty ("sampleRate", sampleRate);

        juce::Array<juce::var> arr;
        for (const auto& m : markers)
        {
            juce::DynamicObject::Ptr o (new juce::DynamicObject());
            o->setProperty ("sample", (juce::int64) m.sampleOffset);
            o->setProperty ("name",   m.name);
            o->setProperty ("type",   m.type);
            if (m.zoom > 0.0f)
                o->setProperty ("zoom", (double) m.zoom);
            if (! m.visibleTracks.empty())
            {
                juce::Array<juce::var> vis;
                for (int v : m.visibleTracks) vis.add (v);
                o->setProperty ("visible", juce::var (vis));
            }
            arr.add (juce::var (o.get()));
        }
        root->setProperty ("markers", arr);

        const auto json = juce::JSON::toString (juce::var (root.get()), true);
        if (deferred)
        {
            SaveQueue::add (queue, { sessionDir, json });
            return true;
        }
        // A folder that is gone (its drive pulled) or a write that failed
        // keeps the list owed, said, and written again when the drive is back.
        juce::File kept;
        const bool written = writeMarkers (sessionDir, json, kept);
        SaveQueue::settleOnMessageThread (queue, { sessionDir, json }, written);
        if (kept != juce::File() && onDamagedFileKept)
            onDamagedFileKept (kept);
        return written;
    }

    bool MarkersManager::load()
    {
        markers.clear();
        if (sessionDir == juce::File()) return false;
        juce::String text;
        const auto queue = saveQueues.find (sessionDir.getFullPathName());
        const auto owed = queue != saveQueues.end() ? queue->second->owedList() : std::nullopt;
        if (owed.has_value())
        {
            text = *owed;   // newer than the file: its write has not landed
        }
        else
        {
            if (! sessionDir.isDirectory()) return false;
            const auto file = markersFileFor (sessionDir);
            if (! file.existsAsFile()) return false;
            text = file.loadFileAsString();
        }

        juce::var parsed;
        if (juce::JSON::parse (text, parsed).failed())
            return false;

        if (auto* obj = parsed.getDynamicObject())
        {
            if (auto sr = obj->getProperty ("sampleRate"); sr.isDouble() || sr.isInt())
                sampleRate = (double) sr;

            if (auto* arr = obj->getProperty ("markers").getArray())
            {
                for (const auto& v : *arr)
                {
                    if (auto* mo = v.getDynamicObject())
                    {
                        Marker m;
                        m.sampleOffset = (juce::int64) mo->getProperty ("sample");
                        m.name         = mo->getProperty ("name").toString();
                        m.type         = mo->getProperty ("type").toString();
                        if (m.type.isEmpty()) m.type = "user";
                        if (mo->hasProperty ("zoom"))
                            m.zoom = (float) (double) mo->getProperty ("zoom");
                        if (mo->hasProperty ("visible"))
                            if (auto* va = mo->getProperty ("visible").getArray())
                                for (const auto& vv : *va)
                                    m.visibleTracks.push_back ((int) vv);
                        markers.push_back (std::move (m));
                    }
                }
            }
        }
        sortByPosition();
        return true;
    }
}
