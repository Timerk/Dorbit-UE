// Run only through test_guest_store.py, in a fresh temporary directory.
#include "../Unreal/Source/Dorbit/GuestStore.h"
#include <cassert>
#include <fstream>
#include <iostream>

using namespace DorbitFlight;
using Mode = GuestStore::Mode;
using Result = StationResult;

static std::string readBytes(const std::string& path)
{
    std::ifstream input(path, std::ios::binary);
    assert(input);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}

int main(int argc, char** argv)
{
    assert(argc == 2 && readBytes("synthetic-only") == "guest test");
    const std::string task = argv[1], path = "guest.profile";
    const auto store = ProfileFile{path.c_str(), ProfileKind::Offline};
    PilotAccount guest;
    if (task == "hold")
    {
        GuestStore writer;
        assert(writer.start(guest, path) == Mode::Writer);
        auto next = guest.profile;
        next.credits = 381;
        assert(guest.save(next));
        std::ofstream("ready") << "ok";
        std::cin.get();
        return 0;
    }
    if (task == "spectate")
    {
        GuestStore spectator;
        assert(spectator.start(guest, path) == Mode::ReadOnly);
        assert(guest.path.empty() && guest.profile.credits == 381);
        auto next = guest.profile;
        ++next.credits;
        assert(guest.save(next) && guest.profile.credits == 382);
        assert(spectator.reset(guest) == Result::Invalid);
        StationProfile disk;
        assert(store.load(disk) == Result::Ok && disk.credits == 381);
        return 0;
    }
    assert(task == "recover");
    GuestStore spectator;
    PilotAccount local;
    {
        GuestStore writer;
        assert(writer.start(guest, path) == Mode::Writer && guest.profile.credits == 381);
        const auto snapshot = readBytes(path);
        assert(spectator.start(local, path) == Mode::ReadOnly);
        assert(writer.reset(guest) == Result::Ok && !guest.profile.credits);
        assert(readBytes(path + ".before-reset.1") == snapshot);
        assert(writer.reset(guest) == Result::Ok && !guest.profile.credits);
        assert(readBytes(path + ".before-reset.1") == snapshot);
        assert(readBytes(path + ".before-reset.2") == readBytes(path));
        GuestStore other;
        PilotAccount another;
        assert(other.start(another, path) == Mode::ReadOnly && !another.profile.credits);
    }
    assert(spectator.start(local, path) == Mode::ReadOnly && local.path.empty());
    assert(local.profile.credits == 381);
    assert(spectator.reset(local) == Result::Invalid);
    {
        GuestStore writer;
        assert(writer.start(guest, path) == Mode::Writer && !guest.profile.credits);
        std::ofstream(path, std::ios::binary) << "damaged";
        assert(writer.reset(guest) == Result::Stale);
    }
    for (bool foreign : {false, true})
    {
        if (foreign)
        {
            StationStorage::Record record{};
            record.kind = ProfileKind::Server;
            record.profile.credits = 123;
            record.checksum = record.digest();
            assert(StationStorage::publish(path.c_str(), record, true) == Result::Ok);
        }
        const auto original = readBytes(path);
        GuestStore invalid;
        assert(invalid.start(guest, path) == Mode::InvalidSave);
        assert(guest.path.empty() && !guest.profile.credits);
        assert(invalid.reset(guest) == Result::Invalid);
        assert(readBytes(path) == original);
    }
    // A v20 record has no premium flag. Keep the exact legacy bytes on reset.
    StationStorage::Record record{};
    record.version = 20;
    record.kind = ProfileKind::Offline;
    record.profile.credits = 485;
    const auto* bytes = reinterpret_cast<const unsigned char*>(&record);
    const auto hash = StationStorage::digestBytes(bytes, 5496);
    std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(bytes), 5496)
        .write(reinterpret_cast<const char*>(&hash), sizeof(hash));
    const auto legacy = readBytes(path);
    GuestStore writer;
    assert(writer.start(guest, path) == Mode::Writer && guest.profile.credits == 485);
    assert(readBytes(path) == legacy);
    assert(writer.reset(guest) == Result::Ok);
    assert(readBytes(path + ".before-reset.3") == legacy);
    assert(readBytes(path).size() == sizeof(record));
    for (int i = 4; i <= 100; ++i)
        std::ofstream(path + ".before-reset." + std::to_string(i)) << "occupied";
    const auto before = readBytes(path);
    assert(writer.reset(guest) == Result::IoError && readBytes(path) == before);
    assert(readBytes(path + ".before-reset.100") == "occupied");

    GuestStore unavailable;
    assert(unavailable.start(local, "missing-directory/guest.profile") == Mode::Unavailable);
    assert(local.path.empty());
}
