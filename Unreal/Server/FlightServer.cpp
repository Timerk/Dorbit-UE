// Connected-sector flight authority for private development sessions on Linux x86-64.
#include "../Source/Dorbit/FlightPrediction.h"
#include "../Source/Dorbit/SectorWorld.h"
#include "../Source/Dorbit/FlightTiming.h"
#include "../Source/Dorbit/PilotAccount.h"
#include "PlayerTrading.h"
#include "PilotRegistry.h"
#include <sys/stat.h>
#include <dirent.h>
#include <arpa/inet.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <chrono>
#include <csignal>

namespace
{
using namespace DorbitFlight;
constexpr int TicksPerSecond = 60;
constexpr int TickNs = 1000000000 / TicksPerSecond;
const char* directory = "profiles";
bool issued = false;
PilotStart opening = PilotStart::Standard;
PilotAccess::Registry registry;
Collider world[1024]{};
int count = 0;
volatile std::sig_atomic_t stopping = 0;
void stop(int) { stopping = 1; }

bool loadWorld(const char* path)
{
    FILE* file = std::fopen(path, "r");
    if (!file) return false;
    bool ok = std::fscanf(file, "MapOne1 %d", &count) == 1 && count > 0 && count <= 1024;
    for (int i = 0; ok && i < count; ++i)
    {
        auto& c = world[i];
        ok = std::fscanf(file, "%lf %lf %lf %lf %lf %lf %lf", &c.position.x, &c.position.y,
            &c.position.z, &c.extent.x, &c.extent.y, &c.extent.z, &c.radius) == 7;
    }
    std::fclose(file);
    return ok;
}

struct Pilot;
bool join(Pilot& pilot, const TradeStore::Key& key);
PlayerTrading trades;
void detach(Pilot& pilot);

struct Pilot
{
    int socket = -1;
    std::uint32_t id = 0;
    Input partial{};
    InputBuffer inputs{};
    std::size_t filled = 0;
    int idle = 0;
    bool joined = false;
    PilotAccess::Challenge challenge{};
    PilotAccess::Response response{};
    std::size_t challengeSent = 0;
    std::chrono::steady_clock::time_point expires{};
    Ship ship{};
    PilotAccount account;
    TradeStore::Key token{};
    Snapshot output{};
    std::size_t sent = sizeof(Snapshot);

    long long totalMicros = 0, slowestMicros = 0;
    unsigned commits = 0;

    bool settle(SentinelPilot& state)
    {
        if (!account.ammunitionChanged(state) && !account.inventoryChanged(state) &&
            state.boosts.groups == account.profile.boosts.groups) return true;
        using namespace std::chrono;
        const auto start = steady_clock::now();
        if (!account.settle(state)) return false;
        if (account.pendingTicks) return true;
        const long long elapsed = duration_cast<microseconds>(steady_clock::now() - start).count();
        ++commits;
        totalMicros += elapsed;
        if (elapsed > slowestMicros) slowestMicros = elapsed;
        return true;
    }

    void leave(SentinelPilot& state, bool flush = true)
    {
        detach(*this);
        if (joined && flush && !account.settle(state, true))
        {
            std::fprintf(stderr, "Cannot save remaining boosts for pilot %u\n", id);
            std::exit(1);
        }
        if (commits) std::printf("Pilot %u combat saves %u mean %lld us max %lld us\n",
            id, commits, totalMicros / commits, slowestMicros);
        std::printf("Pilot %u left\n", id);
        close(socket);
        *this = Pilot{};
    }

    bool authenticate()
    {
        if (std::chrono::steady_clock::now() >= expires) return false;
        if (challengeSent < sizeof(challenge))
        {
            const auto n = send(socket, reinterpret_cast<const char*>(&challenge) + challengeSent,
                sizeof(challenge) - challengeSent, MSG_NOSIGNAL);
            if (n < 0) return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
            if (!n) return false;
            challengeSent += n;
            if (challengeSent < sizeof(challenge)) return true;
        }
        const auto n = recv(socket, reinterpret_cast<char*>(&response) + filled, sizeof(response) - filled, 0);
        if (n < 0) return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
        if (!n) return false;
        filled += n;
        if (filled < sizeof(response)) return true;
        // Exactly one attempt per connection. The first snapshot acknowledges it.
        TradeStore::Key key{};
        if (!registry.verify(challenge, response, key) || !join(*this, key)) return false;
        joined = true;
        filled = 0;
        return true;
    }

    bool receive()
    {
        if (issued && !joined) return authenticate();
        // Bound each peer's work per tick. The queue consumes one command per simulation step.
        if (++idle > (joined ? 15 : 60) * TicksPerSecond) return false;
        for (int i = 0; i < 8; ++i)
        {
            // Leave overflow in TCP until the next tick. Never evict an
            // unprocessed order. A backlog beyond the client's replay
            // history can no longer reconcile, so end that session.
            if (inputs.full())
            {
                int waiting = 0;
                if (ioctl(socket, FIONREAD, &waiting) != 0 ||
                    waiting > (Prediction::History - InputBuffer::Depth) * int(sizeof(Input))) return false;
                break;
            }
            const auto n = recv(socket, reinterpret_cast<char*>(&partial) + filled, sizeof(Input) - filled, 0);
            if (n < 0) return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
            if (n == 0) return false;
            filled += n;
            if (filled != sizeof(Input)) continue;
            // A stale pre-transfer command may still name the prior roster.
            // Combat checks ship life again before spending any ammunition.
            if (partial.life == ship.life && !partial.valid(output.encounter.contactCount(ship.map))) return false;
            if (!inputs.receive(partial)) return false;
            TradeStore::Key key{};
            std::copy_n(partial.profile, key.size(), key.begin());
            if (!joined && !join(*this, key)) return false;
            if (key != (issued ? TradeStore::Key{} : token)) return false;
            joined = true;
            idle = 0;
            filled = 0;
        }
        return true;
    }

    bool publish(const Snapshot& snapshot, const EncounterView& encounter)
    {
        // Finish a partial write before replacing it. Never queue stale world states.
        if (sent == sizeof(output))
        {
            output = snapshot;
            restrictToSector(output, ship.map);
            output.owner = id;
            output.encounter = encounter;
            output.ack = inputs.ack;
            sent = 0;
        }
        const auto n = send(socket, reinterpret_cast<const char*>(&output) + sent,
            sizeof(output) - sent, MSG_NOSIGNAL);
        if (n < 0) return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
        sent += n;
        return n > 0;
    }
};

SectorWorld battle;
Expedition::Network construction;
Pilot pilots[Capacity];
std::uint32_t nextId = 1;
void detach(Pilot& pilot) { trades.leave(int(&pilot - pilots)); }

// Only canonical server profile files count. Never print bearer keys, count
// temporary writes, or publish a partial world if a checkpoint can't be read.
bool restoreConstruction()
{
    DIR* profiles = opendir(directory);
    if (!profiles) return false;
    bool ok = true;
    while (ok)
    {
        errno = 0;
        const auto* entry = readdir(profiles);
        if (!entry)
        {
            ok = errno == 0;
            break;
        }
        const auto* name = entry->d_name;
        if (std::strspn(name, "0123456789abcdef") != 32 || std::strcmp(name + 32, ".profile")) continue;
        const auto path = std::string(directory) + "/" + name;
        struct stat info{};
        StationProfile profile;
        ok = lstat(path.c_str(), &info) == 0 && S_ISREG(info.st_mode) &&
            ProfileFile{path.c_str(), ProfileKind::Server}.load(profile) == StationResult::Ok;
        if (ok) construction.update(profile.campaign, profile.expedition);
    }
    return closedir(profiles) == 0 && ok;
}

// Only called with the issued store locked and no pending trade. Loading the
// record directly avoids creating pilots, advancing the Foundry or paying hunts.
int setPremium(const char* id, const char* mode)
{
    TradeStore::Key key{};
    if (!registry.lookup(id, key))
    {
        std::fprintf(stderr, "Unknown issued pilot ID\n");
        return 1;
    }
    const auto path = TradeStore::path(directory, key);
    struct stat status{};
    StationStorage::Record record{};
    record.kind = ProfileKind::Server;
    const ProfileFile file{path.c_str(), record.kind};
    if (lstat(path.c_str(), &status) || !S_ISREG(status.st_mode) || file.load(record.profile) != StationResult::Ok)
    {
        std::fprintf(stderr, "Expected an existing, valid issued profile. Sign in once before enabling Premium.\n");
        return 1;
    }
    // Replacement uses a private temporary file owned by the caller.
    if (status.st_uid != geteuid())
    {
        std::fprintf(stderr, "Run this command as the server account that owns the profile.\n");
        return 1;
    }
    const unsigned enabled = !std::strcmp(mode, "on");
    if (record.profile.premium != enabled)
    {
        record.profile.premium = enabled;
        record.checksum = record.digest();
        if (StationStorage::publish(path.c_str(), record, true) != StationResult::Ok)
        {
            std::fprintf(stderr, "Cannot confirm Premium change. Check the profile before restarting.\n");
            return 1;
        }
    }
    std::printf("Premium %s for %s. Existing deliveries keep their arrival times.\n", mode, id);
    return 0;
}

bool join(Pilot& pilot, const TradeStore::Key& key)
{
    if (key == TradeStore::Key{}) return false;
    for (const auto& peer : pilots)
        if (peer.joined && peer.token == key) return false;
    if (!pilot.account.open(TradeStore::path(directory, key), ProfileKind::Server, opening)) return false;
    pilot.token = key;
    // The first published state must already be in preflight. Direct token
    // sessions and funded test pilots retain their airborne automation start.
    pilot.ship.docked = issued && opening == PilotStart::Standard;
    pilot.account.shared = &construction;
    const auto index = int(&pilot - pilots);
    battle.bind(index, pilot.id, {key[0], key[1], key[2], key[3]});
    pilot.account.equip(battle.pilot(index), true);
    return true;
}

void acceptPilot(int listener)
{
    const int peer = accept4(listener, nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
    if (peer < 0) return;
    for (int i = 0; i < Capacity; ++i)
    {
        auto& pilot = pilots[i];
        if (pilot.socket >= 0) continue;
        if (issued)
        {
            if (!registry.begin(pilot.challenge)) break;
            pilot.expires = std::chrono::steady_clock::now() + std::chrono::seconds(PilotAccess::TimeoutSeconds);
        }
        const int yes = 1;
        setsockopt(peer, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof(yes));
        pilot.id = nextId++;
        if (!nextId) ++nextId;
        pilot.socket = peer;
        // Spawn the first pair side by side, in view of both chase cameras.
        pilot.ship.id = pilot.id;
        pilot.ship.y = i % 2 * 480.f;
        pilot.ship.z = i / 2 * 800.f;
        std::printf("Pilot %u connected\n", pilot.id);
        return;
    }
    close(peer);
}

int tick(int listener, TradeStore::Store& store)
{
    acceptPilot(listener);
    int active = 0;
    Snapshot snapshot{};
    Input commands[Capacity]{};
    for (int i = 0; i < Capacity; ++i)
    {
        auto& pilot = pilots[i];
        if (pilot.socket < 0) continue;
        if (!pilot.receive()) pilot.leave(battle.pilot(i));
        else if (pilot.joined)
        {
            commands[i] = pilot.inputs.consume(pilot.ship);
            if (!pilot.account.request(commands[i], pilot.ship, battle.pilot(i), i, PilotAccount::now(), &battle.gates))
            {
                // Publication may have succeeded before a durability error.
                // Never flush the pre-transaction live reserves over it.
                pilot.leave(battle.pilot(i), false);
            }
            else
            {
                snapshot.ships[i] = pilot.ship;
                ++active;
            }
        }
    }
    battle.commissioned = construction.stages()[0] >= 2;
    battle.advance(snapshot.ships, commands, {world, count});
    // Connected contributors settle below with their last volley. The rest
    // have already flushed on disconnect. Never create an absent profile.
    for (const auto& entry : battle.assault.awards)
    {
        const auto path = TradeStore::path(directory, entry.first);
        const ProfileFile storeFile{path.c_str(), ProfileKind::Server};
        StationProfile before;
        if (storeFile.load(before) != StationResult::Ok) std::exit(1);
        auto after = before;
        entry.second.apply(after.credits, after.points, after.arms.pulse[2]);
        if (storeFile.commit(before, after) != StationResult::Ok)
        {
            std::fprintf(stderr, "Cannot save absent assault contributor, stopping before publication\n");
            std::exit(1);
        }
    }
    battle.assault.awards.clear();
    TradeStore::GateWinners winners;
    for (int i = 0; i < Capacity; ++i)
    {
        if (!pilots[i].joined) continue;
        pilots[i].account.progress(snapshot.ships[i], battle.pilot(i), battle.campaignTick());
        // Never publish a debit, pickup or reward before it reaches disk.
        if (battle.pilot(i).victory)
            winners.pilots[winners.count++] = {pilots[i].token, &pilots[i].account, &battle.pilot(i)};
        else if (!pilots[i].settle(battle.pilot(i)))
        {
            std::fprintf(stderr, "Cannot commit pilot %u, stopping before snapshot publication\n", pilots[i].id);
            std::exit(1);
        }
        pilots[i].ship = snapshot.ships[i];
        trades.bind(i, pilots[i].ship, pilots[i].token, pilots[i].account, battle.pilot(i));
    }
    if (winners.count && !winners.settle([&](TradeStore::GateJournal& journal)
    {
        return store.commit(journal) == TradeStore::Outcome::Saved;
    }))
    {
        std::fprintf(stderr, "Cannot commit gate victory, stopping for profile recovery\n");
        std::exit(1);
    }
    // Process both sides only after disconnects, changes of life and all
    // other balance changes this tick. Never flush over a pending journal.
    using namespace std::chrono;
    const auto now = duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
    trades.tick(now);
    bool recover = false;
    for (int i = 0; i < Capacity; ++i)
    {
        const auto result = trades.request(i, commands[i], now, store);
        if (result == TradeStore::Outcome::Saved) continue;
        std::fprintf(stderr, "Trade storage error, stopping for profile recovery\n");
        if (result == TradeStore::Outcome::Failed) std::exit(1);
        recover = true;
        break;
    }
    static int frame = 0;
    if (++frame % 3 && !recover) return active;
    frame = 0;
    for (int i = 0; i < Capacity; ++i)
    {
        auto& pilot = pilots[i];
        if (!pilot.joined) continue;
        auto view = battle.view(i);
        pilot.account.describe(view);
        view.trade = trades.describe(i, now);
        if (!pilot.publish(snapshot, view) && !recover)
        {
            pilot.leave(battle.pilot(i));
            battle.bind(i, 0);
        }
    }
    if (recover) std::exit(1);
    return active;
}

// Flush on transitions so even a short run has a separate full-load result.
void recordTick(int active, double ms)
{
    constexpr int Window = 10 * TicksPerSecond;
    static double samples[Window];
    static int used = 0, previous = 0;
    if (used && (previous != active || used == Window))
    {
        const auto stats = summarizeTiming(samples, used, 1000. / TicksPerSecond);
        std::printf("DORBIT_TICKS pilots=%d ticks=%d mean_ms=%.4f p95_ms=%.4f p99_ms=%.4f worst_ms=%.4f over_budget=%d\n",
            previous, used, stats.mean, stats.p95, stats.p99, stats.worst, stats.over);
        used = 0;
    }
    previous = active;
    if (active) samples[used++] = ms;
}
}

int main(int argc, char** argv)
{
    const char* host = "127.0.0.1";
    const char* map = "map1.colliders";
    long port = 7777;
    bool selected = false;
    bool maintenance = false;
    for (int i = 1; i < argc; i += 2)
    {
        if (i + 1 == argc) return 2;
        if (!std::strcmp(argv[i], "--bind")) host = argv[i+1];
        else if (!std::strcmp(argv[i], "--profiles") || !std::strcmp(argv[i], "--pilots") ||
                 !std::strcmp(argv[i], "--test-profiles") || !std::strcmp(argv[i], "--test-pilots"))
        {
            if (selected) return 2;
            selected = true;
            issued = !std::strcmp(argv[i], "--pilots") || !std::strcmp(argv[i], "--test-pilots");
            if (!std::strncmp(argv[i], "--test-", 7)) opening = PilotStart::Automation;
            directory = argv[i+1];
        }
        else if (!std::strcmp(argv[i], "--premium"))
        {
            // Standalone: DorbitServer --pilots DIR --premium ID on|off
            if (argc != 6 || i != 3 || !issued || opening != PilotStart::Standard ||
                (std::strcmp(argv[5], "on") && std::strcmp(argv[5], "off"))) return 2;
            maintenance = true;
            break;
        }
        else if (!std::strcmp(argv[i], "--map")) map = argv[i+1];
        else if (!std::strcmp(argv[i], "--port"))
        {
            char* end = nullptr;
            port = std::strtol(argv[i+1], &end, 10);
            if (*end || port < 1 || port > 65535) return 2;
        }
        else return 2;
    }
#ifdef DORBIT_PRIVATE_ONLY
    if (issued)
    {
        std::fprintf(stderr, "Pilot access requires the native Linux OpenSSL build\n");
        return 2;
    }
#endif
    if (!maintenance && !loadWorld(map))
    {
        std::fprintf(stderr, "Missing or invalid Map One collision file %s\n", map);
        return 1;
    }
    struct stat status{};
    if ((!issued && mkdir(directory, 0700) && errno != EEXIST) || stat(directory, &status) || !S_ISDIR(status.st_mode))
    {
        std::perror("Cannot open server profiles");
        return 1;
    }
    // Require explicit opt-in both on disk and at launch. Never mix funded
    // fixtures with ordinary profiles, including after an authority restart.
    const auto marker = std::string(directory) + "/automation-only";
    const bool marked = lstat(marker.c_str(), &status) == 0;
    if ((marked ? !S_ISDIR(status.st_mode) : errno != ENOENT) || marked != (opening == PilotStart::Automation))
    {
        std::fprintf(stderr, "Only --test-profiles and --test-pilots use a store with an automation-only directory\n");
        return 2;
    }
    TradeStore::Store store(directory);
    if (!(maintenance ? store.lockForMaintenance() : store.openAndRecover()))
    {
        std::fprintf(stderr, "%s\n", maintenance ?
            "Stop the authority and recover any pending transaction before changing Premium" :
            "Cannot lock server profiles or recover pending transaction");
        return 1;
    }
    if (!registry.open(directory, issued))
    {
        std::fprintf(stderr, "Check --pilots directory, registry contents and permissions. Private mode requires a separate directory.\n");
        return 1;
    }
    if (maintenance) return setPremium(argv[4], argv[5]);
    if (!restoreConstruction())
    {
        std::fprintf(stderr, "Cannot restore shared construction. Check server profile files.\n");
        return 1;
    }
    battle.seed(std::uint32_t(std::time(nullptr)));
    if (opening == PilotStart::Standard) battle.startPatrols({world, count});
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    if (inet_pton(AF_INET, host, &address.sin_addr) != 1) return 2;
    const int listener = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    const int yes = 1;
    if (listener < 0 || setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes)) ||
        bind(listener, reinterpret_cast<sockaddr*>(&address), sizeof(address)) || listen(listener, Capacity))
    {
        std::perror("DorbitServer");
        return 1;
    }
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    std::printf("DORBIT_SERVER_READY %s:%ld %d colliders\n", host, port, count);
    std::signal(SIGINT, stop);
    std::signal(SIGTERM, stop);
    timespec deadline{};
    clock_gettime(CLOCK_MONOTONIC, &deadline);
    while (!stopping)
    {
        using namespace std::chrono;
        const auto start = steady_clock::now();
        const int active = tick(listener, store);
        recordTick(active, duration<double, std::milli>(steady_clock::now() - start).count());
        deadline.tv_nsec += TickNs;
        if (deadline.tv_nsec >= 1000000000) { ++deadline.tv_sec; deadline.tv_nsec -= 1000000000; }
        timespec now{};
        clock_gettime(CLOCK_MONOTONIC, &now);
        if (now.tv_sec > deadline.tv_sec || (now.tv_sec == deadline.tv_sec && now.tv_nsec > deadline.tv_nsec))
            deadline = now;
        while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &deadline, nullptr) == EINTR) {}
    }
    recordTick(0, 0.); // Flush the final window on orderly shutdown.
    for (int i = 0; i < Capacity; ++i)
        if (pilots[i].socket >= 0) pilots[i].leave(battle.pilot(i));
}
