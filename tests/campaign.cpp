#include "../Unreal/Source/Dorbit/CampaignRules.h"
#include "../Unreal/Source/Dorbit/CampaignText.h"
#include <cstdio>
#include <cstdlib>

namespace
{
using namespace DorbitFlight;
using namespace DorbitFlight::Campaign;

#define REQUIRE(...) do { if (!(__VA_ARGS__)) { std::fprintf(stderr, "%d: %s\n", __LINE__, #__VA_ARGS__); std::exit(1); } } while (false)

struct Pilot
{
    State story{};
    std::uint32_t credits = 0, points = 0;
    Cargo cargo{};
    Foundry foundry{};
    Ledger ledger() { return {story, credits, points, cargo, foundry}; }
};

Ship at(Vector position)
{
    Ship ship;
    ship.x = float(position.x);
    ship.y = float(position.y);
    ship.z = float(position.z);
    return ship;
}

void aim(Ship& ship, Point point)
{
    const Vector d = flightPoint(point) - ship.position();
    ship.yaw = float(std::atan2(d.y, d.x) / Radians);
    ship.pitch = float(std::atan2(d.z, std::hypot(d.x, d.y)) / Radians);
}

void catalogue()
{
    constexpr const char* ids[] = {
        "comms_check", "survey_run", "ring_scan", "first_contact", "heavier_resistance",
        "black_box", "field_salvage", "beacon_parts", "light_beacon", "standing_orders",
        "industry_online", "countermeasures", "field_test", "raw_supply", "supply_line", "shield_samples",
        "dead_air", "thread_the_eye", "first_light", "tether", "between_numbers", "long_distance",
        "ore_tax", "tailings", "cutting_line", "old_money", "assay", "bill_of_lading",
        "muster", "ghost_tow", "dry_dock", "keelhaul", "sealed_orders", "nineteen",
        "frontier_watch", "understudy", "crossfade", "round", "reply_all", "solo",
        "breakwater", "false_harbor", "last_passenger", "cut_a_record", "breath", "clear_to_depart",
        "night_shift", "carbon_copy", "grey_ink", "running_start", "tail_lights", "customs",
        "pruning", "potting_shed", "pulse_count", "graft_union", "pressure_test", "yellow_flag",
        "snow_line", "ballast", "old_orders", "thaw", "cloudburst", "open_channel"
    };
    static_assert(std::size(ids) == Count && ChapterCount == 10 && std::size(Controls) == 13);
    REQUIRE(chapter(64) == 9 && chapterEnd(9) == Count && chapterEnd(10) == -1);
    REQUIRE(Campaign::index("missing") == -1);
    int interceptors = 0;
    auto keys = [](const std::string& action) { return action == "sector_map" ? "M" : "key"; };
    for (std::uint8_t i = 0; i < Count; ++i)
    {
        const auto& m = Steps[i];
        REQUIRE(Campaign::index(ids[i]) == i && m.required && *m.title && *m.objective && *m.hint);
        REQUIRE(*m.briefing && *m.done && *m.contact.call && *m.contact.name);
        REQUIRE((m.site.intercept > 0) == bool(*m.site.warning));
        interceptors += m.site.intercept;
        REQUIRE(State{i}.valid() && State{i}.canSkip() == (i < 16));
        REQUIRE(!State{i, std::uint8_t(m.required)}.valid());
        REQUIRE(!State{i, 0, Channel::Private}.valid());
        REQUIRE(hint(m, -1, keys).find_first_of("{}") == std::string::npos);
        REQUIRE(State{i}.beaconLit() == (i > 8));
        REQUIRE(State{i}.current() == &m);
    }
    REQUIRE(interceptors == 24);
    REQUIRE(!State{2, 1}.valid() && !State{7, 1}.valid() && !State{0, 0, Channel::Unset, 1}.valid());
    REQUIRE(!State{65}.valid() && !State{255}.current() && !State{64}.valid());
    REQUIRE(!State{64, 1, Channel::Public}.valid() && !State{64, 0, Channel(3)}.valid());
    REQUIRE(transmission(Steps[0]).find("VANCE: We jumped") == 0);
    REQUIRE(objective({2}, 2.6) == "Hold position inside the scan field  2 / 5 s");
    REQUIRE(objective({3, 1}) == "Destroy Scouts  1 / 2");
    REQUIRE(hint(Steps[34], 0, keys) == "On M, select M4 in Connected maps. Fly within 50 m of the M2 gate.");
    REQUIRE(firstHop(7, 0) == 3 && firstHop(3, 7) == 7 && firstHop(4, 7) == 0);
    REQUIRE(rewardText(Steps[10].reward) == "+1,000 CR and Emberglass x50, Jadesteel x50 in Foundry");
    REQUIRE(progressNotice({3, 1}, {4}) == " First Contact complete: +1,200 CR.");
    REQUIRE(progressNotice({}, {10}).empty());
    REQUIRE(!completionLines({1})[1].contact && completionLines({10})[1].contact == &Steps[10].contact);
    REQUIRE(completionNotice({10}).find("Operation Foothold complete.\nBRELL: ") != std::string::npos);
    REQUIRE(completionNotice({16}).find("Operation Groundwork complete.") != std::string::npos);
    REQUIRE((site({}, 0).position - Vector{18500, 10000, 3000}).squared() == 0.);
    REQUIRE((site({8}, 0).position - Vector{-39500, -22000, 3000}).squared() == 0.);
    REQUIRE((site({17, 1}, 0).position - Vector{183500, 180000, 35000}).squared() == 0.);
    REQUIRE(!carryingSpores({56}, 7, {}) && carryingSpores({56, 1}, 7, {}));
    REQUIRE(carryingSpores({57}, 7, {}) && !carryingSpores({57}, 3, {}) && !carryingSpores({58}, 7, {}));
    Ship ship = at({25000, 0, 0});
    REQUIRE(scoutHunt({3}, 0, ship) && scoutHunt({12, 1}, 0, ship) && !scoutHunt({4}, 0, ship));
    REQUIRE(!scoutHunt({3}, 0, at(Outpost01)) && !scoutHunt({3}, 1, ship));
    ship.cruising = 1;
    REQUIRE(!scoutHunt({3}, 0, ship));
}

void station()
{
    Pilot p;
    auto book = p.ledger();
    REQUIRE(book.skip(1) == Result::WrongChapter);
    REQUIRE(book.skip(0) == Result::Ok && p.credits == 17300 && p.points == 4 && p.story.step == 10);
    REQUIRE(book.skip(0) == Result::WrongChapter && book.skip(1) == Result::NeedFoundry);
    REQUIRE(p.foundry.advance(100));
    p.credits = ProfileLimit - 11499;
    REQUIRE(book.skip(1) == Result::WalletFull && p.story.step == 10 && p.points == 4);
    --p.credits;
    p.foundry.stock[3] = p.foundry.capacities()[3] - 20;
    REQUIRE(book.skip(1) == Result::Ok && p.credits == ProfileLimit && p.points == 7);
    REQUIRE(p.foundry.stock[3] == p.foundry.capacities()[3] && p.foundry.stock[4] == 50);
    REQUIRE(p.story.step == 16 && book.skip(2) == Result::Inactive && p.foundry.valid());
    REQUIRE(remaining({9}).credits == 5000 && remaining({11}).lab == Cargo{});
    REQUIRE(remaining({3, 1}).credits == 15700 && !remaining({17}).credits);

    p.story = {7};
    p.cargo = {4, 50};
    Ship ship = at(Outpost01);
    REQUIRE(book.deliver(0, ship, 5.) == Result::NeedCargo);
    p.cargo[0] = 6;
    REQUIRE(book.deliver(1, ship, 5.) == Result::OutOfService);
    REQUIRE(book.deliver(0, ship, 4.99) == Result::OutOfService);
    ship.vy = 801;
    REQUIRE(book.deliver(0, ship, 5.) == Result::OutOfService);
    ship.vy = 800;
    ship.x += float(OutpostRadius) + 1;
    REQUIRE(book.deliver(0, ship, 5.) == Result::OutOfService);
    ship.x -= 1;
    REQUIRE(book.deliver(0, ship, 5.) == Result::WalletFull && p.cargo[0] == 6 && p.story.step == 7);
    p.credits = 0;
    REQUIRE(book.deliver(0, ship, 5.) == Result::Ok && p.cargo == Cargo{1, 50});
    REQUIRE(book.deliver(0, ship, 5.) == Result::Inactive && p.credits == 2000);
    p.story = {9};
    p.credits = ProfileLimit - 10;
    p.points = 999999;
    REQUIRE(!book.contract(false) && book.contract(true) && p.credits == ProfileLimit && p.points == 1000000);
    REQUIRE(!book.afterStation(StationAction::Rush) && !book.afterStation(StationAction::Dispatch));
    REQUIRE(!book.afterStation(StationAction(26)) && book.afterStation(StationAction::Instant));
    REQUIRE(!book.afterStation(StationAction::ResetSkills) && book.afterStation(StationAction(104)));
    REQUIRE(p.foundry.stock[4] == 100 && p.foundry.stock[3] == p.foundry.capacities()[3]);
    for (auto action : {StationAction::Build, StationAction::Instant})
    {
        for (unsigned i = 0; i < FoundryModuleNames.size(); ++i)
        {
            p.story = {13};
            REQUIRE(book.afterStation(StationAction(unsigned(action) + i)) == (i >= 4 && i <= 6));
        }
    }
    p.story = {14};
    REQUIRE(!book.afterStation(StationAction::FinishShipment) && book.afterStation(StationAction::Express));
    p.story = {6, 8};
    REQUIRE(!book.collect(0) && book.collect(UINT32_MAX) && p.story.step == 7 && !book.collect(1));
}

void fly(Pilot& p, Channel ending)
{
    auto book = p.ledger();
    const auto& m = *p.story.current();
    const auto credits = p.credits;
    Scan scan;
    std::uint64_t clock = 710;
    const auto initial = p.story;
    const unsigned hoops = m.type == Type::Route ? m.required : 1;
    for (unsigned i = 0; i < hoops; ++i)
    {
        const auto target = site(p.story, m.map, double(clock));
        REQUIRE(target.mission == &m && target.radius > 0.);
        REQUIRE(!site(p.story, m.map + 1).mission && p.story.progress == i);
        REQUIRE((target.position - MapOneOrigin).squared() < 350000. * 350000.);
        auto ship = at(target.position);
        ship.rescue = 1;
        REQUIRE(!book.tick(scan, m.map, ship, clock++, 0.));
        ship.rescue = 0;
        REQUIRE(!book.tick(scan, m.map + 1, ship, clock++, 0.));
        if (m.site.intercept)
        {
            ship.x += 5500;
            REQUIRE(approaching(target, m.map, ship, false) && !approaching(target, m.map, ship, true));
            ship.x += 20500;
            REQUIRE(!approaching(target, m.map, ship, false));
            ship = at(target.position);
        }
        if (hoops > 1)
        {
            const auto wrong = at(flightPoint(m.site.path[i ? 0 : hoops - 1]));
            REQUIRE(!book.tick(scan, m.map, wrong, clock++, 0.));
        }
        if (m.site.speed)
        {
            ship.vx = float(m.site.speed * 100. - 1.);
            REQUIRE(!book.tick(scan, m.map, ship, clock++, 0.));
            ship.vx += 1;
        }
        if (m.site.align)
        {
            aim(ship, Hubs[m.map]);
            ship.yaw += 90;
            REQUIRE(!book.tick(scan, m.map, ship, clock++, 0.) && !scan.ticks);
            aim(ship, Hubs[m.map]);
        }
        if (m.site.choice)
        {
            ship.yaw = 90;
            REQUIRE(!book.tick(scan, m.map, ship, clock++, 0.) && !scan.ticks);
            aim(ship, ending == Channel::Private ? ReturnGate : Hubs[m.map]);
            for (int j = 0; j < 300; ++j) REQUIRE(!book.tick(scan, m.map, ship, clock++, 0.));
            REQUIRE(scan.seconds() == 5.);
            aim(ship, ending == Channel::Private ? Hubs[m.map] : ReturnGate);
            REQUIRE(!book.tick(scan, m.map, ship, clock++, 0.) && scan.ticks == 1 && scan.channel == ending);
        }
        if (m.site.quiet)
        {
            ship.vy = 301;
            REQUIRE(!book.tick(scan, m.map, ship, clock++, 0.) && !scan.ticks);
            ship.vy = 300;
            REQUIRE(!book.tick(scan, m.map, ship, clock++, 0.) && scan.ticks == 1);
            REQUIRE(!book.tick(scan, m.map, ship, clock++, 0.1) && !scan.ticks);
        }
        if (m.site.drift)
        {
            clock += 240;
            REQUIRE(!book.tick(scan, m.map, ship, clock++, 0.) && !scan.ticks);
        }
        REQUIRE(p.story.step == initial.step && p.story.progress == i && p.credits == credits);
        const auto ticks = m.type == Type::Scan ? 60 * m.required : 1;
        for (unsigned j = 1; j <= ticks; ++j)
        {
            if (m.site.drift) ship = at(site(p.story, m.map, double(clock)).position);
            REQUIRE(book.tick(scan, m.map, ship, clock++, 0.) == (j == ticks));
            if (j < ticks) REQUIRE(scan.ticks == j && p.credits == credits);
        }
        REQUIRE(p.story.valid() && !scan.ticks);
        if (i + 1 < hoops) REQUIRE(p.credits == credits && p.story.step == initial.step);
    }
}

void journey(Channel ending)
{
    Pilot p;
    auto book = p.ledger();
    REQUIRE(p.foundry.advance(100));
    constexpr unsigned chapterCredits[] = {17300, 11500, 15600, 19100, 21200, 28900, 38200, 44100, 59800, 99500};
    constexpr unsigned chapterPoints[] = {4, 3, 3, 3, 4, 4, 6, 6, 8, 12};
    unsigned balance = 0, points = 0;
    auto stages = construction({});
    for (int i = 0; i < Count; ++i)
    {
        const auto& m = Steps[i];
        REQUIRE(p.story.valid() && p.story.step == i && !p.story.progress);
        const auto before = p.credits;
        REQUIRE(!book.kill(0, "Other") && !book.afterStation(StationAction::CancelBuild));
        switch (m.type)
        {
        case Type::Kill:
            for (unsigned n = 0; n < m.required; ++n)
            {
                if (m.map >= 0) REQUIRE(!book.kill(m.map + 1, m.kind));
                REQUIRE(p.story.progress == n && p.credits == before);
                REQUIRE(book.kill(m.map < 0 ? 0 : m.map, m.kind));
            }
            break;
        case Type::Collect:
            REQUIRE(book.collect(8) && p.story.progress == 8 && p.credits == before);
            REQUIRE(book.collect(50));
            break;
        case Type::Deliver:
            p.cargo[0] = 5;
            REQUIRE(book.deliver(0, at(Outpost01), 5.) == Result::Ok && !cargoUnits(p.cargo));
            break;
        case Type::Contract: REQUIRE(book.afterStation(StationAction::AcceptHunt)); break;
        case Type::LabUpgrade: REQUIRE(book.afterStation(i == 10 ? StationAction::Build : StationAction(26))); break;
        case Type::Research: REQUIRE(book.afterStation(StationAction::Learn)); break;
        case Type::LabShip: REQUIRE(book.afterStation(StationAction::Dispatch)); break;
        default: fly(p, ending); break;
        }
        REQUIRE(p.story.valid() && p.story.step == i + 1 && p.credits == before + m.reward.credits);
        if (m.site.build) REQUIRE(++stages[m.map] == m.site.build);
        REQUIRE(construction(p.story) == stages);
        const auto c = chapter(i);
        if (i + 1 == chapterEnd(c))
        {
            balance += chapterCredits[c];
            points += chapterPoints[c];
            REQUIRE(p.credits == balance && p.points == points);
            REQUIRE(completionNotice(p.story).find(std::string(Chapters[c].title) + " complete.") != std::string::npos);
        }
    }
    REQUIRE(p.story.complete() && p.story.channel == ending && !p.story.current());
    REQUIRE(p.credits == 355200 && p.points == 53 && p.foundry.stock == Cargo{1200, 1200, 1200, 50, 50});
    REQUIRE(stages == decltype(stages){2, 2, 2, 2, 0, 0, 0, 2});
    REQUIRE(objective(p.story) == "Story complete." && !site(p.story, 7).mission);
    REQUIRE(completionNotice(p.story).find(ending == Channel::Private ? "laughing" : "roll call") != std::string::npos);
    Scan scan;
    REQUIRE(!book.tick(scan, LastLight, at(flightPoint(Steps[63].site.path[0])), 123, 0.));
    REQUIRE(!book.kill(7, "Custodian") && book.skip(9) == Result::Inactive && p.credits == balance);
}

void interrupted()
{
    Pilot p;
    p.story = {2};
    auto book = p.ledger();
    Scan scan;
    const auto target = site(p.story, 0);
    auto ship = at(target.position);
    ship.x += float(target.radius);
    REQUIRE(!book.tick(scan, 0, ship, 2, 0.) && scan.ticks == 1);
    REQUIRE(!book.tick(scan, 0, ship, 2, 0.) && scan.ticks == 1);
    REQUIRE(!book.tick(scan, 0, ship, 4, 0.) && scan.ticks == 1);
    REQUIRE(!book.tick(scan, 0, ship, 5, 0.) && scan.ticks == 2);
    ship.x += 1;
    REQUIRE(!book.tick(scan, 0, ship, 6, 0.) && !scan.ticks && p.story == State{2});
    ship = at(site({63}, 7).position);
    ship.yaw = 19.99f;
    REQUIRE(channel(ship) == Channel::Private);
    ship.yaw = 20.01f;
    REQUIRE(channel(ship) == Channel::Unset);
    const auto moving = site({42}, 2, 0.);
    REQUIRE((moving.position - flightPoint({1288, -130, 2520})).squared() == 0.);
    const auto later = site({42}, 2, 60.);
    REQUIRE(std::abs(std::sqrt((later.position - moving.position).squared()) - 21600. * std::sin(.09)) < .001);
}
}

int main()
{
    catalogue();
    station();
    interrupted();
    journey(Channel::Private);
    journey(Channel::Public);
}
