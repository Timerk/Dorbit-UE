#pragma once

#include "PilotAccount.h"
#ifndef _WIN32
#include <sys/file.h>
#include <sys/stat.h>
#endif

namespace DorbitFlight
{
// A profile is atomically replaced on each commit. Hold a separate stable
// file open for the entire flight, including pause and private multiplayer.
// The OS releases ownership on process exit. Never unlink the lock file.
class GuestStore
{
public:
    enum class Mode { Writer, ReadOnly, InvalidSave, Unavailable };
    GuestStore() = default;
    GuestStore(const GuestStore&) = delete;
    GuestStore& operator=(const GuestStore&) = delete;
    ~GuestStore() { release(); }
    bool writable() const { return mode == Mode::Writer; }

    // One instance per guest session. A spectator never retries ownership.
    Mode start(PilotAccount& guest, const std::string& path)
    {
        if (started) return mode;
        started = true;
        guest = {};
        if (!path.empty() && acquire(path + ".lock") && permitsWrite(path) &&
            guest.open(path, ProfileKind::Offline))
        {
            owned = path;
            return mode = Mode::Writer;
        }

        release();
        // Do not call open(path) on a spectator. Opening may settle a pending
        // reward or create a missing save. Empty paths keep all changes local.
        guest = {};
        const auto result = ProfileFile{path.c_str(), ProfileKind::Offline}.load(guest.profile);
        if (result == StationResult::Ok)
        {
            Hunts::settle(guest.profile);
            guest.production = guest.profile.foundry;
            return mode = Mode::ReadOnly;
        }
        if (result == StationResult::Corrupt || result == StationResult::WrongKind)
            return mode = Mode::InvalidSave;
        return mode = Mode::Unavailable;
    }

    // Caller confirms the reset and flushes pending combat before entering.
    // Preserve the exact old file, including its legacy encoding. Publishing
    // replaces the active name atomically, leaving the backup independent.
    StationResult reset(PilotAccount& guest) const
    {
        if (mode != Mode::Writer || owned.empty() || guest.path != owned || guest.kind != ProfileKind::Offline)
            return StationResult::Invalid;
        StationProfile disk;
        if (ProfileFile{owned.c_str(), ProfileKind::Offline}.load(disk) != StationResult::Ok ||
            std::memcmp(&disk, &guest.profile, sizeof(disk))) return StationResult::Stale;
        if (!backup()) return StationResult::IoError;
        StationStorage::Record fresh{};
        fresh.kind = ProfileKind::Offline;
        fresh.checksum = fresh.digest();
        const auto result = StationStorage::publish(owned.c_str(), fresh, true);
        if (result != StationResult::Ok) return result;
        guest = {};
        guest.path = owned;
        return StationResult::Ok;
    }

private:
    bool started = false;
    Mode mode = Mode::Unavailable;
    std::string owned;
#ifdef _WIN32
    HANDLE handle = INVALID_HANDLE_VALUE;
#else
    int handle = -1;
#endif

    void release()
    {
#ifdef _WIN32
        if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
        handle = INVALID_HANDLE_VALUE;
#else
        if (handle != -1) close(handle);
        handle = -1;
#endif
    }

    static bool permitsWrite(const std::string& path)
    {
#ifdef _WIN32
        const auto wide = StationStorage::widePath(path.c_str());
        const auto flags = GetFileAttributesW(wide.c_str());
        if (flags == INVALID_FILE_ATTRIBUTES) return GetLastError() == ERROR_FILE_NOT_FOUND;
        return !(flags & (FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY));
#else
        struct stat info{};
        if (lstat(path.c_str(), &info) != 0) return errno == ENOENT;
        return S_ISREG(info.st_mode) && (info.st_mode & 0222) && access(path.c_str(), W_OK) == 0;
#endif
    }

    bool acquire(const std::string& lock)
    {
#ifdef _WIN32
        const auto path = StationStorage::widePath(lock.c_str());
        if (path.empty()) return false;
        handle = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
            FILE_ATTRIBUTE_NORMAL, nullptr);
        return handle != INVALID_HANDLE_VALUE;
#else
        handle = open(lock.c_str(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
        return handle != -1 && flock(handle, LOCK_EX | LOCK_NB) == 0;
#endif
    }

    bool backup() const
    {
        for (int i = 1; i <= 100; ++i)
        {
            const auto prior = owned + ".before-reset." + std::to_string(i);
#ifdef _WIN32
            if (CreateHardLinkW(StationStorage::widePath(prior.c_str()).c_str(),
                    StationStorage::widePath(owned.c_str()).c_str(), nullptr)) return true;
            const auto error = GetLastError();
            if (error != ERROR_ALREADY_EXISTS && error != ERROR_FILE_EXISTS) return false;
#else
            if (link(owned.c_str(), prior.c_str()) == 0) return true;
            if (errno != EEXIST) return false;
#endif
        }
        return false;
    }
};
}
