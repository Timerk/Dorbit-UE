#pragma once

#include "GateRewards.h"
#include <sys/file.h>
#include <sys/stat.h>

namespace DorbitFlight
{
// Single-writer Linux profile directory. The journal contains private keys
// and full profile images. Never derive paths from text in a recovery file.
namespace TradeStore
{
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

struct Journal
{
    std::uint32_t magic = 0x31545244, version = StationStorage::Record{}.version;
    Entry pilots[2]{};
    std::uint32_t checksum = 0;

    unsigned size() const { return 2; }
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
    bool active = false;
    const std::string root;
    const std::string pending;

    bool lock()
    {
        if (directory >= 0) return false;
        directory = open(root.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        return directory >= 0 && !flock(directory, LOCK_EX | LOCK_NB);
    }

    template<class Transaction>
    bool recover(int file) const
    {
        Transaction journal{};
        const bool ok = read(file, &journal, sizeof(journal)) == ssize_t(sizeof(journal));
        return close(file) == 0 && ok && journal.valid() && matches(journal, true) &&
            fsync(directory) == 0 && install(journal);
    }

    template<class Transaction>
    bool matches(const Transaction& journal, bool recovering) const
    {
        for (unsigned i = 0; i < journal.size(); ++i)
        {
            const auto& entry = journal.pilots[i];
            StationProfile disk;
            const auto file = path(root, entry.key);
            struct stat status{};
            if (lstat(file.c_str(), &status) || !S_ISREG(status.st_mode) ||
                ProfileFile{file.c_str(), ProfileKind::Server}.load(disk) != StationResult::Ok ||
                (!same(disk, entry.before) && !(recovering && same(disk, entry.after)))) return false;
        }
        return true;
    }

    template<class Transaction>
    bool install(const Transaction& journal) const
    {
        // Always republish all images, including an already visible rename
        // whose directory sync may have been interrupted.
        for (unsigned i = 0; i < journal.size(); ++i)
        {
            const auto& entry = journal.pilots[i];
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

    // A one-pilot maintenance command must never install a payout or
    // change a profile referenced by its journal.
    bool lockForMaintenance()
    {
        struct stat status{};
        return lock() && lstat(pending.c_str(), &status) != 0 && errno == ENOENT;
    }

    bool openAndRecover()
    {
        if (!lock()) return false;
        // Retain the trade.pending name and original trade layout. An older
        // build must refuse a longer gate record instead of ignoring it.
        static_assert(sizeof(GateJournal) != sizeof(Journal));
        const int file = open(pending.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
        if (file < 0)
        {
            active = errno == ENOENT;
            return active;
        }
        struct stat info{};
        if (!fstat(file, &info) && S_ISREG(info.st_mode) && info.st_uid == geteuid() && !(info.st_mode & 0077))
        {
            if (info.st_size == ssize_t(sizeof(Journal))) active = recover<Journal>(file);
            else if (info.st_size == ssize_t(sizeof(GateJournal))) active = recover<GateJournal>(file);
            else close(file);
            return active;
        }
        close(file);
        return false;
    }

    // Stop all profile writes on any failure. A failed directory sync is
    // ambiguous, so never start installing profiles before this succeeds.
    template<class Transaction>
    bool prepare(Transaction& journal) const
    {
        journal.checksum = journal.digest();
        if (!active || !journal.valid() || !matches(journal, false)) return false;
        std::string temp = pending + ".tmp.XXXXXX";
        const int file = mkstemp(temp.data());
        if (file < 0) return false;
        const bool written = write(file, &journal, sizeof(journal)) == ssize_t(sizeof(journal)) &&
            fsync(file) == 0;
        const bool linked = close(file) == 0 && written && link(temp.c_str(), pending.c_str()) == 0;
        unlink(temp.c_str());
        return linked && fsync(directory) == 0;
    }

    template<class Transaction>
    Outcome commit(Transaction& journal) const
    {
        if (!prepare(journal)) return Outcome::Failed;
        // The journal is now the durable commit point. A failed
        // installation must stop the authority before any other writes.
        return install(journal) ? Outcome::Saved : Outcome::NeedsRecovery;
    }
};
}
}
