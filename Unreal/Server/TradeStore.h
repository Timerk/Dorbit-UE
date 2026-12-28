#pragma once

#include "../Source/Dorbit/StationRules.h"
#include <sys/file.h>
#include <sys/stat.h>

namespace DorbitFlight
{
// Single-writer Linux profile directory. The journal contains private keys
// and both complete images. Never derive paths from text in a recovery file.
namespace TradeStore
{
using Key = std::array<std::uint32_t, 4>;
inline std::string path(const std::string& directory, const Key& key)
{
    char name[64];
    std::snprintf(name, sizeof(name), "/%08x%08x%08x%08x.profile", key[0], key[1], key[2], key[3]);
    return directory + name;
}

inline bool same(const StationProfile& a, const StationProfile& b)
{
    return !std::memcmp(&a, &b, sizeof(a));
}

struct Entry
{
    Key key{};
    StationProfile before{}, after{};
};

struct Journal
{
    std::uint32_t magic = 0x31545244, version = StationStorage::Record{}.version;
    Entry pilots[2]{};
    std::uint32_t checksum = 0;

    std::uint32_t digest() const
    {
        return StationStorage::digestBytes(reinterpret_cast<const unsigned char*>(this), offsetof(Journal, checksum));
    }

    bool valid() const
    {
        if (magic != Journal{}.magic || version != StationStorage::Record{}.version ||
            pilots[0].key == pilots[1].key || checksum != digest()) return false;
        for (const auto& entry : pilots)
            if (entry.key == Key{} || !entry.before.valid() || !entry.after.valid() ||
                entry.after.premium != entry.before.premium || entry.after.revision <= entry.before.revision) return false;
        return true;
    }
};

enum class Outcome { Failed, Saved, NeedsRecovery };

class Store
{
    using Publisher = decltype(&StationStorage::publish);
    const Publisher publish;
    int directory = -1;
    const std::string root;
    const std::string pending;

    bool lock()
    {
        directory = open(root.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        return directory >= 0 && !flock(directory, LOCK_EX | LOCK_NB);
    }

    bool matches(const Journal& journal, bool recovering) const
    {
        for (const auto& entry : journal.pilots)
        {
            StationProfile disk;
            const auto file = path(root, entry.key);
            if (ProfileFile{file.c_str(), ProfileKind::Server}.load(disk) != StationResult::Ok ||
                (!same(disk, entry.before) && !(recovering && same(disk, entry.after)))) return false;
        }
        return true;
    }

    bool install(const Journal& journal) const
    {
        // Always republish both images, including an already visible rename
        // whose directory sync may have been interrupted.
        for (const auto& entry : journal.pilots)
        {
            StationStorage::Record record{};
            record.kind = ProfileKind::Server;
            record.profile = entry.after;
            record.checksum = record.digest();
            if (publish(path(root, entry.key).c_str(), record, true) != StationResult::Ok)
                return false;
        }
        return unlink(pending.c_str()) == 0 && fsync(directory) == 0;
    }

public:
    explicit Store(std::string dir, Publisher writeProfile = StationStorage::publish)
        : publish(writeProfile), root(std::move(dir)), pending(root + "/trade.pending") {}
    Store(const Store&) = delete;
    Store& operator=(const Store&) = delete;
    ~Store() { if (directory >= 0) close(directory); }

    // A one-pilot maintenance command must never install a trade or
    // change a profile referenced by its journal.
    bool lockForMaintenance()
    {
        struct stat status{};
        return lock() && lstat(pending.c_str(), &status) != 0 && errno == ENOENT;
    }

    bool openAndRecover()
    {
        if (!lock()) return false;
        FILE* file = std::fopen(pending.c_str(), "rb");
        if (!file) return errno == ENOENT;
        Journal journal{};
        const bool ok = std::fread(&journal, sizeof(journal), 1, file) == 1 &&
            std::fgetc(file) == EOF && !std::ferror(file);
        return std::fclose(file) == 0 && ok && journal.valid() && matches(journal, true) &&
            fsync(directory) == 0 && install(journal);
    }

    // Stop all profile writes on any failure. A failed directory sync is
    // ambiguous, so never start installing profiles before this succeeds.
    bool prepare(Journal& journal) const
    {
        journal.checksum = journal.digest();
        if (directory < 0 || !journal.valid() || !matches(journal, false)) return false;
        std::string temp = pending + ".tmp.XXXXXX";
        const int file = mkstemp(temp.data());
        if (file < 0) return false;
        const bool written = write(file, &journal, sizeof(journal)) == ssize_t(sizeof(journal)) &&
            fsync(file) == 0;
        const bool linked = close(file) == 0 && written && link(temp.c_str(), pending.c_str()) == 0;
        unlink(temp.c_str());
        return linked && fsync(directory) == 0;
    }

    Outcome commit(Journal& journal) const
    {
        if (!prepare(journal)) return Outcome::Failed;
        // The journal is now the durable commit point. If checkpointing
        // fails, publish success to both peers, then exit for recovery.
        return install(journal) ? Outcome::Saved : Outcome::NeedsRecovery;
    }
};
}
}
