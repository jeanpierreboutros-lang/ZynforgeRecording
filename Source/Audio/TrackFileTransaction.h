#pragma once
#include <juce_core/juce_core.h>
#include "PathSafety.h"
#include "AtomicFile.h"
#include <vector>

namespace zynforge
{
// Durable two-phase renames. An interrupted operation is rolled back on open;
// neither failed moves nor old recovery files are ever silently discarded.
class TrackFileTransaction
{
public:
    using Move = std::pair<juce::File, juce::File>;
    juce::File folder;
    juce::var journal;

    // The journal names a move's source and dest under the session, and its
    // temp and a document's backup under the journal's own folder, so a
    // session folder that was moved or renamed, or a drive that mounts under
    // another name, still recovers (CAP-04, 2026-12-05). A journal from an
    // earlier build names absolute paths: they are read under the session as
    // it is found now (see resolve).
    static bool recoverOne (const juce::File& dir)
    {
        if (! dir.getChildFile ("journal.json").existsAsFile()) return true; // no moves started
        auto v = juce::JSON::parse (dir.getChildFile ("journal.json"));
        auto* o = v.getDynamicObject();
        if (o == nullptr) return false;
        const auto phase = o->getProperty ("phase").toString();
        if (phase == "committed" || phase == "recovered") return true;
        auto* moves = o->getProperty ("moves").getArray();
        if (moves == nullptr) return false;
        const auto session = dir.getParentDirectory().getParentDirectory();
        const auto backups = session.getChildFile ("Session File Backups");
        // File::isAChildOf is lexical and follows no symlinks. A downloaded
        // session could therefore make "Audio Files" or "Session File
        // Backups" a symlink and make recovery rename/copy files outside the
        // session. Resolve every existing path prefix before touching data.
        if (! isContainedPath (session, backups) || ! isContainedPath (backups, dir))
            return false;
        // Every path as it is now, each checked before any file is touched.
        const auto oldDir = writtenAt (*o, dir);
        const auto oldSession = oldDir.getParentDirectory().getParentDirectory();
        struct Staged { juce::File source, dest, temp; };
        std::vector<Staged> staged;
        for (const auto& m : *moves)
        {
            Staged s { resolve (m["source"], session, oldSession), resolve (m["dest"], session, oldSession),
                       resolve (m["temp"], dir, oldDir) };
            if (! isContainedPath (session, s.source) || ! isContainedPath (session, s.dest)
                || ! isContainedPath (dir, s.temp)) return false;
            staged.push_back (s);
        }
        std::vector<std::pair<juce::File, juce::File>> documents;   // backup, source
        if (auto* metadata = o->getProperty ("metadata").getArray())
            for (const auto& m : *metadata)
            {
                const auto backup = resolve (m["backup"], dir, oldDir);
                const auto source = resolve (m["source"], session, oldSession);
                if (! isContainedPath (dir, backup) || ! isContainedPath (session, source)) return false;
                documents.emplace_back (backup, source);
            }
        // During install every original has been staged. Bring installed
        // destinations back to their unique staging names before restoring.
        if (phase == "install")
            for (const auto& s : staged)
                if (! s.temp.existsAsFile() && (! s.dest.existsAsFile() || ! s.dest.moveFileTo (s.temp))) return false;
        o->setProperty ("phase", "restore");
        if (! atomicfile::writeText (dir.getChildFile ("journal.json"),
                                     juce::JSON::toString (v))) return false;
        for (const auto& s : staged)
            if (s.temp.existsAsFile() && (s.source.exists() || ! s.temp.moveFileTo (s.source))) return false;
        for (const auto& [backup, source] : documents)
            if (! backup.copyFileTo (source)) return false;
        o->setProperty ("phase", "recovered");
        return atomicfile::writeText (dir.getChildFile ("journal.json"),
                                      juce::JSON::toString (v));
    }

    static bool recover (const juce::File& session)
    {
        for (const auto& dir : session.getChildFile ("Session File Backups").findChildFiles (
                 juce::File::findDirectories, false, "reorder_*"))
            if (! recoverOne (dir)) return false;
        return true;
    }

    bool begin (const juce::File& session, const std::vector<Move>& moves)
    {
        if (! recover (session)) return false;
        const auto backups = session.getChildFile ("Session File Backups");
        if (! isContainedPath (session, backups)) return false;
        for (const auto& m : moves)
            if (! isContainedPath (session, m.first) || ! isContainedPath (session, m.second))
                return false;
        folder = backups.getChildFile ("reorder_" + juce::Uuid().toString());
        if (folder.createDirectory().failed()) return false;
        auto* o = new juce::DynamicObject(); journal = juce::var (o);
        o->setProperty ("phase", "stage");
        juce::Array<juce::var> entries, metadata;
        struct Staged { juce::File source, temp, dest; };
        std::vector<Staged> staged;
        int i = 0;
        for (const auto& m : moves)
        {
            const auto temp = folder.getChildFile (juce::String (i++) + m.first.getFileExtension());
            auto* e = new juce::DynamicObject();
            e->setProperty ("source", m.first.getRelativePathFrom (session));
            e->setProperty ("dest", m.second.getRelativePathFrom (session));
            e->setProperty ("temp", temp.getFileName());
            entries.add (juce::var (e));
            staged.push_back ({ m.first, temp, m.second });
        }
        // Hidden files too: each says how far along its strip moves this folder
        // is, so it has to roll back with the files it describes. The report
        // names the take files a move renames, so it rolls back with them.
        for (const auto& f : session.findChildFiles (juce::File::findFiles, false,
                                                     "*.zfproj;session_mix.json;session.report.json;"
                                                     ".zynforge-track-order.json;.zynforge-primary"))
        {
            auto backup = folder.getChildFile ("metadata_" + f.getFileName());
            if (! f.copyFileTo (backup)) return false;
            auto* e = new juce::DynamicObject();
            e->setProperty ("source", f.getRelativePathFrom (session)); e->setProperty ("backup", backup.getFileName());
            metadata.add (juce::var (e));
        }
        o->setProperty ("moves", entries); o->setProperty ("metadata", metadata);
        if (! save()) return false;
        for (const auto& s : staged)
            if (! s.source.moveFileTo (s.temp))
            { recoverOne (folder); return false; }
        o->setProperty ("phase", "install");
        if (! save()) { recoverOne (folder); return false; }
        for (const auto& s : staged)
        {
            if (s.dest.exists() || s.dest.getParentDirectory().createDirectory().failed()
                || ! s.temp.moveFileTo (s.dest))
            { recoverOne (folder); return false; }
        }
        return true;
    }

    bool commit()
    {
        journal.getDynamicObject()->setProperty ("phase", "committed");
        return save();
    }
private:
    static bool isContainedPath (const juce::File& root, const juce::File& child)
    {
        return pathsafety::isStrictDescendant (root, child);
    }

    // A journal path as a file under the session found now. Relative: under
    // `base`. Absolute (written before 2026-12-05): moved from where the
    // journal's folder was then (`oldBase`) to `base`. The caller still checks
    // that the result lies inside the session, so neither leads out of it.
    static juce::File resolve (const juce::var& stored, const juce::File& base, const juce::File& oldBase)
    {
        const auto path = stored.toString();
        if (path.isEmpty()) return {};
        if (! juce::File::isAbsolutePath (path)) return base.getChildFile (path);
        const juce::File file (path);
        return file.isAChildOf (oldBase) ? base.getChildFile (file.getRelativePathFrom (oldBase)) : file;
    }

    // Where an absolute journal's own folder was when it was written: the
    // folder of its first temp or backup path, when that has this folder's
    // name (reorder_<uuid>). Otherwise here: nothing to move.
    static juce::File writtenAt (const juce::DynamicObject& o, const juce::File& dir)
    {
        juce::StringArray paths;
        if (auto* moves = o.getProperty ("moves").getArray())
            for (const auto& m : *moves) paths.add (m["temp"].toString());
        if (auto* metadata = o.getProperty ("metadata").getArray())
            for (const auto& m : *metadata) paths.add (m["backup"].toString());
        for (const auto& path : paths)
            if (juce::File::isAbsolutePath (path))
            {
                const auto folder = juce::File (path).getParentDirectory();
                if (folder.getFileName() == dir.getFileName()) return folder;
            }
        return dir;
    }

    bool save()
    {
        return atomicfile::writeText (folder.getChildFile ("journal.json"),
                                      juce::JSON::toString (journal));
    }
};
}
