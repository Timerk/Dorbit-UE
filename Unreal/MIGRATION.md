# Dorbit migration to Unreal Engine 5.9

Pass 1 software was independently accepted at `7e9ebfa` on the v33
Windows client and Linux server. Human play checks remain open.
See the [acceptance record](ACCEPTANCE.md#phase-1-candidate) for the
tested revision, outstanding checks and review decision. Pass 2 remains open.

Use the [flight guide](README.md) for current commands and wire sizes.
Earlier protocol and profile sizes below belong to individual milestones.
The current profile is v22. Back up the entire store and finish pending
trades on the old build before updating both ends together.

The full port is agreed. This is the proposed order of work. The
[game plan](https://github.com/Timerk/Dorbit/blob/63c4bf1a23cbf1573df11f3d0f3beb84cd9bbbc6/GAME_PLAN.md) defines the game. The [Map One trial](README.md)
sets the starting point for the in-flight visuals at 1920 × 1080.

## What we can start now

Pass 1 targets the Windows client and Linux server. The existing Godot
browser game stays separate and is outside the Unreal migration.
Keep the Godot client and server playable while the port grows.
Use Godot at [d2e62c3](https://github.com/Timerk/Dorbit/commit/d2e62c33b3f6ff66159a295b38cb09b634ea7774)
as the first comparison build. Track changes as they land on main, then pin
the release we intend to match once the remaining game PRs ship.

| Work in progress | What to bring across after merge |
| --- | --- |
| [Menus, HUD and navigation](https://github.com/Timerk/Dorbit/pull/342), merged in `1496c223` | Screen flows, information, saved layouts and navigation behavior |
| [Gamepad support](https://github.com/Timerk/Dorbit/pull/318) | Bindings, focus, prompts and flight controls |
| [Station assault](https://github.com/Timerk/Dorbit/pull/325), merged in `8f50b76e` | Event timing, participation, rewards and persistence |

Build the first features with simple, usable controls. Preserve the trial's
lighting, materials and effects where they work. Keep collision, camera,
target visibility, attack warnings, input response and frame pacing under
test now because they affect how the game plays.

### Native verification baseline

The [integrated build](https://github.com/Timerk/Dorbit-UE/pull/30) at
`43315e0` uses wire v29 and profile v20. Its Windows Development package
completed seven launches from a temporary copy and again from an updated
staging directory after a rollback. Both runs retained the upgrade,
completed seven jumps and captured the first assault wave. Issued pilots
exercised credential rotation, menu recovery and trade cancellation on
an isolated Linux authority. The save conversion used synthetic data.

At 1920 × 1080 on a Radeon RX 590 and Ryzen 5 3600, the rendered player
averaged 60.0 FPS for 937 intervals in each run. The two-pilot p99 was
16.867 ms and the ten-pilot p99 was 16.862 ms. No sampled frame exceeded
18 ms. At full count the longest server ticks were 8.42 and 14.78 ms.
Three ticks exceeded 16.67 ms while players were joining. The longest took
33.20 ms. One client rendered the scene. The wingman ran headless and
eight moving connections supplied the extra traffic. A separate pair
completed the hunt and return with 40 ms delivery delay each way and 18
simulated stalls. These are local results with a virtualized Linux server.

## Pass 1 — A complete playable game

### First milestone — Earn and keep an upgrade on Map One

Split this milestone into small PRs. Each step should leave a runnable build.

1. **Ship a test build.** Package the Windows client with the Map One assets
   and layout. Start it outside the checkout without the editor, Python or
   Godot installed. Run a headless Linux server in WSL2 and connect two
   Windows clients. Verify both pilots can see each other move. Record the
   build commands and a repeatable connection test.
2. **Fly the same ship offline and online.** Run the same gameplay rules
   locally for a guest and on the server for connected pilots. Clients send
   inputs. The authority owns movement, combat and inventory. Test prediction
   and correction under delay and packet loss. Keep offline and server saves
   separate from the first write.
3. **Win a real fight.** Launch from Outpost 01, target a Sentinel, dodge
   a telegraphed attack, use cover, spend ammunition and collect a drop.
   Verify both clients agree on the kill, each eligible pilot gets the
   correct reward once and a rejected volley costs no rounds.
4. **Bring the reward home.** Dock, sell cargo, buy and fit an upgrade and
   launch again. Use a known starting balance if one hunt cannot fund it.
   Restart the server and reconnect. Verify the balance, loadout, ammo and
   cargo, including a disconnect during a purchase. Repeat the loop offline,
   restart the client and confirm the guest's progress stays independent.

The [first dedicated server](README.md#dedicated-linux-flight-server) uses
Linux C++ and the Unreal client's shared movement code. We tested the
packaged Windows game with two pilots on a disposable Debian VM. WSL2
and Epic's source-built Unreal Server target remain untested. Evaluate
latency, deployment and hosting cost before committing the full game to a
networking approach. Keep Godot players on the existing service and decide
separately whether players on different engines ever need to share a session.

**Step 1 passed locally.** The original two-window run showed the two
Waymarks side by side at 1920 × 1080. Rendering both windows overloaded
the test laptop's 4 GB GPU. The local test now renders one view with a
headless wingman and checks that both clients observe both ships moving
more than 15 metres.
The server loaded 166 collision shapes. This verifies a local connection
and basic flight. A clean second Windows PC, internet latency and
ten rendered pilots still need testing. Ten concurrent wire clients now
check movement, private inventories and the server capacity limit.

**Step 2, movement.** At Godot [8f50b76e](https://github.com/Timerk/Dorbit/tree/8f50b76e)
the Waymark uses a shared 60 Hz drive, including V, X, combined yaw/pitch
limits, braking and the one-energy boost threshold. All three simulations
(guest, prediction and server) use the same Map One collider list. The
Replay test delays corrections by a round trip, omits snapshots and stalls
input delivery. The packaged pair check disconnects and rejoins before
checking both ships. TCP delivers ordered records, so the loss test models
retransmission delay. It does not measure internet performance or reproduce
Godot's datagram protocol. Account recovery remains separate work.

**Step 3, opening fight.** The guest and Linux authority share the Sentinel
encounter. The flight test uses the prototype four-laser Pulse II fitting.
The two-pilot wire test checks shared health, stale fire, ammo debits and a
single credit split. Portable C++ tests cover telegraphs, lateral evasion,
cover, death, rescue, cargo priority and box expiry. The opening guard uses
a short patrol 235 m ahead of launch and engages contributors. Station
protection extends 120 m and the M2 gate protects pilots within 75 m.
Both prevent outgoing and incoming attacks. The original automated
gallery uses the prototype launch-pad location without protection.

### Five Map One contacts

The [roster](Source/Dorbit/MapOneContacts.h) uses the species order in
`sector_maps.gd` at 8f50b76e. Wire IDs 1 through 5 correspond to Godot
indices 0 through 4. Zero clears the lock. The guest and server simulate
one pilot inventory and weapon clock per pilot, with separate damage,
contributors, attack warnings, loot and respawn for each enemy. Each laser
request and rocket press names its own target and life. Protocol v16 used
128-byte commands and 2,372-byte snapshots. The five contacts follow the
owner's inventory and boost reserves. Both endpoints need matching builds.
The roster is transient. Only the boosts require new profile fields.

The [portable cases](../tests/map_one_contacts.cpp) exercise simultaneous
kills, independent locks, damage, evasion, shared rewards, stale fire and
the two-Scout flight path. Species use the Godot combat values and drop
ranges. Ordinary guest and server flights place patrols on clear ground
at startup and after a kill. The [patrol tests](../tests/patrol_homes.cpp)
cover placement, fallback, species tactics and withdrawal. A lost
target or leash crossing retires the fight before any weapons resolve.
The ship keeps its hull and shield, drops its claims and returns home at
pursuit speed. A blocked return times out after 30 seconds. Scripted
checks keep fixed positions. The gallery keeps
its launch-pad guard and suppresses unprovoked attacks. One local impact
effect is shown at a time, with priority for the pilot's laser.

### Step 4, first saved upgrade

Use [the station walkthrough](README.md#keep-an-upgrade) to test this
slice. Guests and connected pilots have separate typed profiles. Credits,
fitted and stored Tern I lasers, Pulse I ammo, five cargo quantities and the
last accepted station transaction survive a restart. Combat state and unclaimed
loot are temporary. Each profile is replaced atomically. A crash between
writes to different pilots can still split some group rewards, including
Outpost defense. Trades and shared gate victories use a durable journal. A transactional
multi-pilot ledger and account recovery are still required before live use.

Fresh guests and server pilots start at zero credits, matching Godot
8f50b76e in offline_store.gd and tools/pilots.py. Only scripted journeys,
crew checks and explicitly marked test authorities advance 18,000 CR.
Opening any existing profile preserves its balance. No network request
can select or renew the advance.
The original four-laser captures use a disposable gallery. This is a new UE
format. The [offline rehearsal](SAVE_REHEARSAL.md) supports synthetic
Godot ledgers through schema 8, including recovered memories. Live account
migration remains separate. Equipment, the preflight console and the
cockpit editor are available in the Windows client. The
[flight menu](README.md#flight-menu) stores device settings separately.
[Operator-issued pilots](README.md#operator-issued-pilots) use the native
Linux build. Keep temporary server keys on isolated test networks.

### Map One survival

The guest and server apply radiation after movement, using the Godot sector
origin. Tests cover six directions, increasing damage, a return inside,
rescue and repair costs. Press R to repair while undocked near Outpost 01.
Field repair uses a separate robot beyond the station radius.

### Hunting contracts

[HuntBoard.h](Source/Dorbit/HuntBoard.h) follows `hunting_contracts.gd`
at 8f50b76e. The [board](README.md#hunt-board) lists twelve offers in
payment order. Only the authority credits matching contributors, after
splitting the normal bounty. The target species comes from the sector
roster. Last Light is M5 on the board and map 7 on the wire. The existing
drop and pickup rules run once per contact death, independent of contracts.
The HUD uses a text roster and combat statistics in place of model previews.

Station actions 540 through 551 accept offers in board order. Actions 552
through 563 abandon them. The original 8 and 9 select Sentinel. An
acceptance snapshots the terms under the next station revision. Abandon
orders carry that run ID in the batches field in addition to the next
transaction revision. Replaying a prior request cannot cancel a new run.
A completed reward stays pending if it would exceed the credit cap.
Settlement checks each run in offer order, including after spending and
on profile open. Research retains the existing one-million-point cap.

Profile v16 keeps the original five words for slot zero and appends three
species IDs and two more five-word runs after the gate stocks. The new fields
default to zero, so v2 through v15 keep their Sentinel run and v1 starts
empty. Each saved run keeps its own progress, objective, credits and
research. Protocol v22 appends the same 52 bytes to the private encounter
view. Snapshots are 7,188 bytes and commands remain 128 bytes. Back up
profiles before upgrading and restore the matching backup to downgrade.

[Portable tests](../tests/hunt_board.cpp) cover both profile kinds,
all offers, shared damage, loot, Last Light travel, stale writes, malformed
runs, migration and pending payouts. Run
`python3 -m unittest discover -s tests -p test_rules.py -k hunt_board`
on Linux. The optional wire tests `test_hunt_board_private_and_durable`
and `test_two_scouts_and_independent_rocket_lock` check a live authority.

### Map One navigation

P follows the current marker through standard flight commands. The
planner uses the 166 colliders, a 5.2 m clearance, 64 work units and a
1.5 ms planning budget per step. The current controls have digital axes,
so the pilot turns before applying thrust and brakes with short inputs.
Godot can also apply fractional thrust. The campaign uses a tighter
stopping distance for small fixed sites. The [radar and sector map](README.md#radar-and-sector-map)
use the same local stops as Alt+N and the same route graph as Alt+M.
M opens the local chart and N opens the discovery journal. A tracked
contact refreshes the destination from the local encounter or the latest
authoritative snapshot. Ship, life and sector identify a contact, so a
respawn or a reused slot cannot redirect an existing approach. The planner
keeps following while the target moves. Each jump needs a pilot command.

The [portable navigation checks](../tests/flight_autopilot.cpp) exercise
heading, height, contact visibility, lock lifetime and an approach to a
moving ship around a rock. For a HUD check, compare the radar and map
against a locked ship, rotate and zoom the chart, select a row and fly
the approach. Verify that H hides the radar, Esc closes only the open
panel and manual thrust cancels guidance.

### Five connected sectors

The [gate walkthrough](README.md#travel-between-sectors) covers solo and
connected flight. [SectorRoutes](Source/Dorbit/SectorRoutes.h) keeps the
Godot 8f50b76e map IDs 0, 1, 2, 3 and 7. The five two-way links are M1–M2,
M2–M3, M2–M4, M3–M4 and M4–M5. Breadth-first search selects the next
gate. The pilot starts each approach and confirms each jump.

Protocol v17 added the sector ID and stabilization timer to each ship.
Commands stayed at 128 bytes and snapshots grew to 2,452 bytes. Update both
endpoints together. Action 270 sends the destination ID plus one in
`batches`. The authority checks the current life, undocked state, direct
link, 50 m range and 120-tick cooldown. A jump changes the pilot's life
so buffered movement and weapon commands cannot carry into another sector.
Gate travel kept profile v11. Sector and position are temporary.

[SectorWorld](Source/Dorbit/SectorWorld.h) advances five encounters at
60 Hz, including empty sectors. Each connection keeps its slot. Only ships
and contacts in the owner's sector appear in its snapshot. The client
registers scenery and collision for the visible sector and caches the
other sectors it has visited. M2 through M5 share 96, 61, 53 and 113
collision shapes respectively between the guest, prediction and server.
The client uses the species catalog to select the imported alien hull.
The HUD tracks all five incoming bolts in an Overlord fan. Covered
or expired bolts clear independently, leaving the other lanes intact.

The [route checks](README.md#check-a-route) cover different parts of the
journey. The packaged guest test places the ship at the gates and checks
multi-leg selections after a save reload. The [portable tests](../tests/sector_routes.cpp)
fly the outer legs and check all route pairs, arrival slots, isolation and
rescue, including a boosted Pinhole and cargo on a parked Waymark. The two-pilot wire test flies from M1 to M2 and rejoins at M1.
Godot's `flight_session.gd` at `8f50b76e` calls `spawn` with its default
map of zero for a returning pilot. The native session follows that rule
and retains inventory and jobs. Restoring a saved sector on login would
change the spawn rule. The multiplayer test wingman stays on M1.

### Map One armory

Protocol v7 added Pulse choices, Kite rockets and Rook launchers.
Protocol v8 supports batches and explicit launcher unloading.
The authority resolves salvos and tracks kills, supplies and cooldowns.
The HUD shows the newest projectile. The v3 trial profile reads v1 and
v2 records and initializes the original 100 starter Kite I rounds. Reverting
to an older build requires restoring a matching profile backup. The
launcher draws each active round using the position, target, age and fan
slot from the owner's snapshot. Only the authority decides hits.

### Foundry production

The shared simulator covers twelve modules and eight resources, construction,
power, refinery priorities and catch-up at UTC boundaries. One tick processes
up to 64 production intervals per pilot, with a shortcut for stable inventories.
The v4 profile reads v1 through v3 and checkpoints production with purchases
and other inventory writes. Back up profiles before upgrading. The private
protocol introduced this in v9.

A headless Godot 4.7.2 comparison at 8f50b76e matched all 360
inventory, power use and tie-break snapshots. The probes started at
Unix second 6007 and covered levels 1 through 20, partial minutes,
disabled plants and scarce ore. Four examples are pinned in
[the standalone suite](../tests/foundry_rules.cpp). This comparison
excludes collector robots, shipments and user-interface output.

### Foundry forecast

The [forecast](Source/Dorbit/FoundryForecast.h) advances a disposable copy
of the owner snapshot across 1,440 UTC minute boundaries. It records gross
production before downstream spending, separates virtual catalyst from
physical stock and flags recurring shortages in the last two hours.
Scheduled upgrades can change capacity and power partway through the day.
Unlike Godot's estimated opening minute, the trial can use the fractional
production and tie turn already in its snapshot. The projection changes
neither the profile layout nor the protocol.

The [portable cases](../tests/foundry_forecast.cpp) follow
`skylab_test.gd` at 8f50b76e and compare all 25 hourly readings with the
authority. In a headless Godot 4.7.2 comparison at 8f50b76e, 48 scenarios
across levels 1 through 20 matched on all 13,056 values, including hourly
stock, production, consumption, capacity events and shortages. The probes
used matching opening progress without collector robots. Shipments are
tracked separately in [PR #20](https://github.com/Timerk/Dorbit-UE/pull/20).

### Research

Protocol v10 adds the research panel and eleven five-level skills. Pilot
records now use v5 and load v1 through v4. The authority spends a point
and the required Foundry stock together and applies the bonuses to combat,
cargo capacity, collection and kill payouts. Learning new capacity leaves
current hull and shield charge unchanged. Protocol v11 adds Mender I and II and
Watchdog with Field Repairs bonuses. Profiles write v6 and read v1 through
v5. The HUD reports active repair. The local Mender shows two or four
welding tools, depending on the fitted kit. See [utility equipment](#utility-equipment)
for the other extras. Keep the two endpoints on the same build.

The same Godot build and the portable C++ rules agreed on point spending,
material costs and cumulative bonuses across all 55 skill levels. All 65
reset counters matched for price, refunded points and the next counter.

### Waymark generators

Protocol v12 adds fitted speed to movement prediction and reconciliation.
Only the owner receives the inventory and six generator slots. Profiles
write v7 and read v1 through v6.

A headless comparison of the original thrust code at 8f50b76e and the C++
simulation covered 720 ticks each at 33, 41, 43, 51, 78 and 93 m/s. All
4,320 boost, drive, braking and evade states matched. The largest velocity
component difference was below 0.00065 m/s. This compared free flight at
fixed facing. Map One autopilot tests separately check routes and stops.
Sentinel aim uses the marked pilot's fitted speed and actual boost state.
Tests cover steady crossings at 93 and 135 m/s and changes of course after
lock. Three accelerating and turning courses match the Godot drift function.

### Laser fittings

The v13 protocol carries four ordered laser slots and private stock.
The v8 profile reads versions 1 through 7, preserving earlier Tern I
ownership and placing the original lasers in the first slots in order.
Mixed Tern I through IV volleys, partial ammunition rejection and the
reward-only Tern V have portable tests. A headless comparison against
`equipment.gd` and `resource_boosts.gd` at 8f50b76e covered all 1,296
four-slot arrangements at each of six Xeno Targeting levels. All 7,776
unboosted alien damage totals matched. See the later gate and engineering sections for rewards and bonuses.

### Foundry shipments

Protocol v14 sends the requested quantities and returns the owner's hold,
pending manifest and authority timestamps. Profile v9 reads v1 through v8.
The three additional cargo counters start empty for earlier pilots. Back up
pilot files before upgrading. An older binary cannot read the new format.

The initial recipient was the Waymark. Like `skylab.gd`, the authority checks
free space at dispatch, subtracts stock once and delivers everything even if
subsequent loot fills the hold. Normal orders use elapsed UTC time. Express
delivery or finishing an order costs 125,000 CR. An operator can halve future
shipment times for an issued pilot. Existing orders keep their arrival time. Direct trades use the private server. The portable
[shipment tests](../tests/shipments.cpp) exercise both save kinds, including
reopening a pending shipment and delivering while ammo debits are buffered.

A headless comparison against the original `skylab.gd` command and delivery
code at 8f50b76e used a 400-unit Waymark, 300,000 CR and no premium time
bonus. For orders of 1 through 401 units, all 1,203 cases matched on
arrival time, credits and hold size for dispatch, express and early finish.
The timed case filled the hold after sending and checked one second before
arrival as well as on arrival.

### Collector robots

Protocol v15 sends the three collectors' queues and activation times only
to the owner. Profile v10 reads v1 through v9 with empty slots, preserving
shipments and any cargo delivered above capacity. Back up profiles first
and upgrade both endpoints together.

Both the guest and the server settle production at each expiry and refill
vacant slots before continuing. The 24-hour forecast uses those same events.
The [portable tests](../tests/foundry_rules.cpp) cover orders, disabled
collectors and expired robots. A headless comparison against Godot 4.7.2
at 8f50b76e matched all 25,600 values across levels 1 through 20.

### Shipboard refining and cargo sales

Protocol v15 reuses the eight manifest quantities for a single selected
resource. Actions 259, 260 and 261 sell a quantity, sell a whole resource
or refine a quantity. A whole-resource order marks the resource with one
and the authority determines the amount. Cargo actions use the existing
profile fields and preserve the main services shortcuts. The authority spends only
delivered cargo and commits the new hold, credits and revision together.

A headless Godot 4.7.2 comparison used the refining, maximum batch and
sale functions from `resource_boosts.gd` and `station_actions.gd` at
8f50b76e. Across 500 mixed holds, all 1,500 refining orders and 8,000 sales
matched the C++ rules on acceptance, maximum batch, credits and all eight
cargo counters. The [portable tests](../tests/ship_refining.cpp) also cover
shared Frostspar shortages, overfilled holds, invalid orders and replay
after reopening both profile kinds.

The isolated packaged guest check adds a fixed cargo box after the hunt,
refines one Sunsteel, sells two Cinderite and then the remaining three,
and verifies the saved Sunsteel and balance after restart. The optional
long wire test waits for a one-minute shipment and retries the same
refining transaction after reconnecting.

### Waymark resource boosts

[Boosts](README.md#resource-boosts) follow Godot 8f50b76e. Protocol v16
includes four private reserves in the owner snapshot. The existing cargo
manifest selects one resource and quantity. Actions 262 through 265 apply it to
lasers, rockets, shields or engines. Actions 266 through 269 confirm replacement
in the same order. Profile v11 reads v1 through v10 with all reserves
empty. Back up profiles first and update both endpoints together.

The guest and server count exact 60 Hz simulation ticks for timed boosts.
Movement uses the current engine bonus. Expiry then updates the speed
and clamps shield charge before combat. Prediction replays engine expiry
from the owner's reserve. A replay cannot spend ammo or cargo. Only
accepted fire spends weapon reserves, including partial volleys.

A headless Godot 4.7.2 comparison at 8f50b76e matched 1,200 station
orders on acceptance, cargo, remaining reserve, percentage and fitted
stats. Another 19,440 cases matched alien laser damage and rocket reserve
consumption across all four-slot arrangements, three weapon resources and
one to five shots remaining at 12% Xeno Targeting. The [portable tests](../tests/resource_boosts.cpp)
also exercise actual Kite and Rook launches, expiry during delayed movement
replay and rescue, and migration and reload for both profile kinds.

The two-pilot wire test spends cargo from the shared drop, checks the
docked timer and private reserves, then retries after reconnecting.
The packaged guest check replaces an Emberglass laser boost with Violetite
and verifies the Jadesteel engine speed before parking Waymark. The
remaining shots and engine reserve are checked again after restart.

### Shipyard and per-hull equipment

[Shipyard controls](README.md#shipyard) cover all twelve models in
Godot 8f50b76e catalog order. The guest and server use the same fitting
and purchase rules. Profile v12 appends the active model, ownership mask,
shipment destination, extra laser and generator slots, and parked
loadouts to the v11 payload. Profiles v1 through v11 start on Waymark
and keep their equipment, cargo, boosts and any incoming order. Back up
profiles before upgrading both endpoints.

Protocol v18 retains 128-byte inputs. Each 96-byte public ship record
ends with the model index. Only the owner receives the Tern I total
and shipyard, appended after the contact and target records. Each
5,180-byte snapshot includes parked gear, holds and boosts. At 20 Hz
this is 103,600 bytes per second per connection before TCP overhead.
[The Python reader](flight_wire.py) serves both wire and load tests.
The client checks ownership across the fleet and replays movement with
the new fitted speed and engine reserve. Switching advances the life
number so old inputs cannot fly the replacement. Purchase and switch
actions use 271 through 294. Extra slots use 295 through 495. Existing
slots keep their original commands.

The [catalog tests](../tests/shipyard.cpp) cover every hull and the
[services tests](../tests/shipyard_services.cpp) exercise both save kinds,
15-slot fittings, combat, repairs, prediction and delivery to a parked
ship. The wire test checks private loadouts and public models across
reconnect. The packaged journey moves a laser to Pinhole and checks both
ships after restart. The scene exporter reads the twelve hulls and their
engine mounts from the pinned models. Local and remote pilots use the
active ship's mesh. The collision rules and chase camera remain shared.

### Campaign

[CampaignCatalog.h](Source/Dorbit/CampaignCatalog.h) contains all 64 steps
from Godot 8f50b76e. To regenerate it, run
`py -3.12 tools/campaign.py PATH_TO_DORBIT_GIT --godot PATH_TO_GODOT`.
The exporter reads selected scripts from the pinned commit. It writes the
catalogue and requires no assets. The [flight guide](README.md#campaign)
covers the controls.

The guest and server process the same [Ledger](Source/Dorbit/CampaignRules.h).
Station actions 500, 501 and 502 request delivery, a prologue skip and a
Chapter 1 skip. They share the normal revision check. The authority
determines the amount, location and reward. Combat supplies actual contributor
kills and loot transfers. Movement supplies the current sector, velocity,
facing and position at 60 Hz. The authority saves each durable checkpoint
with the inventory before publishing it. Profile v13 appends four bytes for
the mission, progress, final channel and a reserved byte. Earlier profiles
start at step zero. Back up both profile kinds before upgrading.

Protocol v19 keeps 128-byte inputs and the public map, gate cooldown and
model fields of v18. After the private shipyard, the 5,192-byte
snapshot ends with 12 private bytes for the campaign record, authority
tick, uninterrupted scan ticks, channel and reserved byte. Only the owner
sees this record. The client presents text radio from the published state
and can review briefings and debriefings after a reconnect.

[Rules tests](../tests/campaign.cpp) cover the catalogue, locations, counters,
payouts and both endings. [Integration cases](../tests/campaign_play.cpp)
reopen each profile kind after every mission, fly five opening objectives
against Map One collision, exercise shared Scout credit and collection, and
resolve kills against the actual sector rosters. The navigator flies every
fixed checkpoint that offers guidance from each incoming gate, including
36 in the outer sectors. The server test
`test_comms_check_flight_survives_reconnect` verifies the first 300 CR
reward, reconnect and second-pilot isolation.
`test_campaign_private_and_durable` checks owner isolation and skip retries.

[StoryIntercepts.h](Source/Dorbit/StoryIntercepts.h) dispatches the two
Scout hunts and 24 defenders across 17 sites using the same sector clock
as moving objectives. World slots 06 and 07 have fixed species and start
dormant. An active life uses ordinary combat, contributors, hunts and loot.
Disengagement retires it. Dispatch increments the generation so old lasers
and rockets cannot transfer to its replacement. The director remembers the
last response by account and sector until authority shutdown, including
the saved Scout kill count for tutorial waves. Pilots can join a partial
wave without refilling it. Arena pools stay under the gate director.

[Story encounter tests](../tests/story_intercepts.cpp) check all authored
approaches against sector collision, grace and attack timing, shared
kills, private alerts, stale locks, retreat, retries and reconnects.

### Shared construction and local relays

[Expedition.h](Source/Dorbit/Expedition.h) follows `expedition.gd`,
`expedition_sites.gd` and `flight_session.gd` at 8f50b76e. The approach
dish follows its owner's story. Shared stages come from completed build
steps across saved profiles, including offline pilots. Each pilot's three
completed legs count as one circuit. Two circuits per sector trigger a
jam until someone recalibrates the local beacon. Aegis extends detection
while online. [The flight guide](README.md#reclamation-and-local-relays)
covers controls and scan conditions.

The server reads canonical profile files once at startup and updates totals
only after each successful checkpoint. Joining never adds a second copy.
The guest derives the same stages from one profile. Scans are automatic
at 60 Hz. The authority settles new discoveries, route legs, repairs,
credits, RP and capped Foundry supplies in the same save. Profile v17 adds
48 bytes for signal and archive masks and five pairs of counters, with M5
in slot four. Protocol v24 appends 60 bytes after the v23 trade view for a
total of 7,368 bytes. Commands remain 128 bytes. Only the eight stage bytes are shared. Each owner
receives their field record and current scan. Arena indices 4–6 stay zero.

Action 270 with the current map ID plus one in `batches` requests a local
jump. The authority checks life, flight status, stage, cooldown, combat
and range. It chooses the opposite endpoint and applies the pilot's 7 m
formation offset. The transfer starts a new life, clears contributions,
pending rockets and controls, and preserves the sector encounter.

The client uses existing cooked kit pieces for the outpost panels, Aegis
repairs, work lights and beacon arches. The approach dish uses its exported
lamp instances and a moving glow. Stage changes leave collision unchanged.
The five memory caches use the sector coordinates, search offsets, clues
and logs in expedition_sites.gd. The client uses pooled beacon meshes for
the fragments. Recovery uses the authoritative position and pays in the
same checkpoint as the five-bit mask. Each recovered memory earns a 5%
engineering discount.
The separate station assault can also jam the M1 relay. Original effects remain open.

Profile v18 appends the four-byte memory mask at offset 3,548 before the
checksum. The loader accepts v1 through v17 with no recovered memories.
Protocol v25 keeps the 128-byte input and 20 contact records. The owner
campaign byte at offset 7,051 carries a one-based intercept warning
(zero when idle). The private field log grows to 64 bytes with a memory
mask at offset 7,356 before the shared stages. Snapshots were 7,372 bytes
in v25. In [v27](#equipment-engineering) the intercept stays at 7,051
and the wider trade entries move the memory mask to 7,380.
Rebuild both ends together and resolve any pending trade with its original
server before upgrading.

The Ubuntu workflows run the [portable cases](../tests/expedition.cpp) and
the [loopback test](../tests/test_relay_server.py) with a matching binary.
The latter creates temporary profiles, seeds an offline builder while the
server is stopped, then flies a new pilot to repair and jump. A second
pilot observes the transit. The test restarts the authority to check the
saved repair. The standard endpoint suite covers the private approach
beacon and a denied local jump on an empty server.

```sh
python3 -m unittest discover -s tests -p test_rules.py -k expedition
DORBIT_TEST_RELAY_SERVER=build/ue59/standalone/Linux/DorbitServer \
  python3 -m unittest discover -s tests -p test_relay_server.py
```

### Outpost 01 assault

[StationAssault.h](Source/Dorbit/StationAssault.h) follows the session
director and [portable tests](../tests/station_assault.cpp) based on
`station_assault.gd` and `station_assault_test.gd` at 8f50b76e. Both hosts
use the same 60 Hz simulation. No preview command can start a paid run.
The crew HUD carries the console readouts. [FlightLandmarks.cpp](Source/Dorbit/FlightLandmarks.cpp)
builds the rotating emitters, warning lanes, barrier and drone tethers.
The Harbinger and Shield Drone use the assault finishes on the Overlord
and Skirmisher meshes. The new structures are visual
and do not alter collision shapes or the authority's hit tests.

Protocol v27 added 20 bytes at offset 9,276 for the assault summary.
[Protocol v28](#utility-equipment) kept it there and appended utilities.
[Protocol v29](#patrol-withdrawal-and-bolt-markers) moves the summary to 9,836.
Commands remain 128 bytes. The event adds no profile fields.
M1 uses one-based
slots 8 through 19 for the largest concurrent wave. Each deployment changes
the life and assigns its species. The first seven slots, other maps and
all arena layouts are unchanged. Dormant slots retain their generations
and loot sources for the rest of the session. A private wave mask follows
the authenticated identity. Connected awards settle with combat. Absent
contributors use their existing server files. Each profile is durable
before publication, but a crash between files can split a group payout.
The timer, jam, repair progress and unfinished wave credit do not survive
an authority restart.

Run `python3 -m unittest discover -s tests -p test_rules.py -k station_assault`
on Linux. The test fires an engineered laser at a Scout with and without a
resource boost, then reads the C++ snapshot in Python to verify damage,
fitting grades, speed, shield and fleet state.
The editor and standalone outpost checks use amplified test shots and
shorten waits on a disposable guest. They require a four-wave victory,
a second run through defeat and the resulting relay jam. See
[the defense controls](README.md#defend-outpost-01) for a manual guest
and multiplayer run at normal speed.

### Offline escort

The [guest wingman](Source/Dorbit/OfflineWingman.h) follows
`offline_wingman.gd` and `wingman_brain.gd` at 8f50b76e. It uses a spare
slot in the guest's sector simulation. The same 60 Hz flight, cover,
weapon and health rules apply to both ships. The bot flies at 47 m/s
with the starter 83 m/s boost and one Tern I. Its damage can draw fire
but never counts toward a reward. Only the guest owns a profile.
The dedicated server and connected clients never create this escort.
The separate headless client in the pair check remains a regular pilot.

The [wingman switch](README.md#fly-with-the-offline-wingman) is available
at preflight and during a guest flight. The HUD reads local
simulation state directly and interpolates between steps. Gate arrivals
and regroups snap to a clear slot. The gallery, packaged upgrade and
seven-jump return check leave the bot out of their scripted flights.
The [portable tests](../tests/offline_wingman.cpp) exercise formation,
escape, targeting, cover, rewards, rescue and the five-sector route.

### Roll Call

The [three journeys](README.md#roll-call) use the job IDs, local positions,
timing, choices and payouts from Godot 8f50b76e. [RollCall.h](Source/Dorbit/RollCall.h)
samples the authority's ship after movement and combat at 60 Hz. Only the
tracked job in its own sector can advance. Rescue and bell timers, the last
ring position and feedback reset on interrupted attempts. A wrong note or
slow crossing leaves the completed steps intact. The journal and hunt share
the same inventory and can advance alongside the job.

Station actions 510–512 track, 513–515 pause, 516–518 choose outcome one
and 519–521 choose outcome two. Add the job ID (0, 1 or 2) to each range's
first number. The authority checks service at Outpost 01 and room for both
rewards. It commits the ending, balances and revision together. A spent
revision or a new request for an already resolved job cannot pay again.
Profile v14 adds eight bytes after the campaign for tracking, three step
counts, three endings and a reserved byte. Older records default to no
tracked job. Protocol v20 appends the same fields and four activity bytes
to the private view for a 5,204-byte snapshot. Inputs remain 128 bytes.

[Portable tests](../tests/roll_call.cpp) follow `side_quests_test.gd` for
both profile kinds. A flight circuit uses normal commands and collision
fields through M1, M2 and M3, then returns through both gates for payouts.
Patrols stay down for the circuit. The guest brings the escort. Separate
cases test interrupted attempts, wrong notes, retries, migration and all
eight endings. Run
`python3 -m unittest discover -s tests -p test_rules.py -k roll_call`
on Linux. The optional wire case `test_roll_call_private_and_durable`
checks isolation and retries across a reconnect. The jump test tracks
the M2 job through a gate and reconnect and verifies that the dedicated
authority has no AI wingman. [The HUD](Source/Dorbit/RollCallHUD.h) uses
projected markers, a flashing receiver and text logs. The stereo
receiver follows the same distance thresholds as the flash. Crossing
feedback distinguishes a slow pass, and each tower strikes a different
bell. The audio reacts to the owner's accepted step or failed attempt.
Repeated snapshots, tracking and reconnects do not replay older notes.
The journal preserves the text of the conversations. The transponder,
lifeboat, rings, towers and memorial use the same positions and accepted
steps as their HUD markers.

### Galaxy Gates

The [three gates](README.md#galaxy-gates) share one temporary arena in
[SectorWorld](Source/Dorbit/SectorWorld.h). Vashar, Korrath and Sylith use
map IDs 4, 5 and 6. The [run director](Source/Dorbit/GateRun.h) tracks
entrants and lives across reconnects, scales waves at spawn and pays
connected entrants once on victory. Closing the session ends the run.
The [gate journal](Server/GateRewards.h) keeps before, final combat and
awarded profiles with the original item rolls under the same directory
lock as a trade. [Recovery tests](../tests/gate_rewards.cpp) interrupt
installation and reopen synthetic stores. Resolve any pending transaction
with its original server before changing builds.

Profile v15 adds 36 bytes after Roll Call. Each gate uses 12 bytes for
part count, operation state and progress. Profiles v1 through v14 start with empty
stocks and all three operations available. Station actions 530–532 accept
operations and 533–535 assemble gates, each in the order above. Action
270 still handles entry and exit. Protocol v21 keeps 128-byte inputs
and expands snapshots to 7,136 bytes for up to 20 contacts and a 72-byte
gate view. Update both endpoints together.

On Linux, run `python3 -m unittest discover -s tests -p test_rules.py -k galaxy_gates`.
The [rule tests](../tests/galaxy_gates.cpp) cover parts, waves, escorts,
abandonment and rewards. The [flight tests](../tests/gate_play.cpp) cover
v14 migration, shared kill credit through rescue, simultaneous arena and
M1 kills, re-entry and all three victories. The Python reader checks final-wave snapshots from the arena
and M1. The optional [server test](../tests/test_unreal_server.py)
`test_private_gate_operations_survive_reconnect` checks private operation
state, rejected assemblies and reconnects.

### Player trading

Protocol v23 appends a 120-byte owner-only trade view after the hunts
in the v22 snapshot (7,308 bytes total). The 128-byte input reuses the request
counter, reviewed version in the transaction field and eight manifest
words. Actions 600 through 605 list pilots, invite, join, offer, confirm
and cancel. Invitations name a public connection ID. Later requests carry
a random 128-bit session token. Offers add credits and twelve sorted,
one-based model bytes, padded with zeroes. The order follows lasers,
generators, Rook launchers and repair extras.

The [authority](Server/PlayerTrading.h) checks both participants after
combat settlement and before publishing. The [store](Server/TradeStore.h)
commits both profiles in a single synced journal, then replaces and syncs
both profile files before clearing it. Recovery verifies the checksum and
requires each saved profile to match its before or after image.

Profile v16 counts interchangeable stored units by model. Godot uses
per-item IDs and settings. Watchdog enablement here belongs to the hull.
Both inventory revisions advance by the total number of units sent in
both directions, or one for credits alone. This covers both removing a
starter and acquiring its replacement under the shipyard checks. A trade
that makes room for a pending hunt pays it in the same journal entry.
The live pilot receives the updated balance, research and cleared slots.
[Linux tests](../tests/player_trading.cpp) cover rule checks, stale sessions,
draft edits and interrupted writes. The [wire tests](../tests/test_player_trading.py)
use three real connections to check privacy, revisions, disconnects, slot
reuse, refitting and reloading.

### Equipment engineering

[Rules](Source/Dorbit/Engineering.h) and the [preview](Source/Dorbit/EngineeringBoard.h)
follow engineering.gd and engineering_plan.gd. Fees round half up per step.
The live pilot, partial laser reserves and owner prediction use the same
fitting grades. Upgrades keep current shield charge and combat timers.

Profile v19 introduced grades in a 5,436-byte record. Profiles through
v18 load with factory grades. [Profile v20](#utility-equipment) preserves
the grade offsets below.
The [synthetic import rehearsal](SAVE_REHEARSAL.md) maps each legacy
item's model, level and specialization and keeps installed gear in the
existing ownership totals. Starting at
file offset 3,552, write 12 blocks in ShipCatalog order, including the
active hull. Each block contains 15 laser bytes then 15 generator bytes
in zero-based slot order. Factory and empty slots use zero. Power,
Capacity and Cruise use the level (1 through 10). Hunter, Recovery and
Sprint use 10 plus the level. Only lasers and generators may have grades.

At offset 3,912 write 19 rows of 20 little-endian uint32 storage counts,
lasers first then generators in catalogue order. An upgraded spare adds
one to its model row at grade minus one. Factory spares are implicit.
Include the sum of all installed and stored levels in the revision budget
on top of the original acquisition and fitting minimum. A trade credits the
recipient with those incoming levels as well as the usual exchange steps.
The v19 checksum at 5,432 moves to 5,496 in v20. Recover any pending
trade with its original server before upgrading.

Protocol v27 keeps the 128-byte input and existing action IDs. Actions 570
and 571 upgrade and fit a specific copy. The manifest contains the 1-based
model, hull (12 for storage), slot (zero for storage), current grade,
matching copy count (one if fitted), requested grade or destination slot,
and two zeros. A purchase must match the next grade and station revision.
Trade codes 1 through 24 remain factory items. An upgraded copy uses
32 + 20 times the zero-based model index + grade minus one. The offer
stores low bytes as before and sends one plus the mask of ninth bits in
batches. Snapshot trade entries widen to uint16. The 64-byte field log
starts at 7,892 and the private engineering block at 7,956 in v29. The
assault summary follows at 9,836. Python callers can use `snapshot(peer, engineering=True)`
to append the private grades after the usual results, including the assault summary.

[Portable tests](../tests/engineering.cpp) cover all paths, cost projections,
stale orders, transfers and actual shots and movement. The [loopback test](../tests/test_relay_server.py)
checks a v18 upgrade, owner privacy, replay and restart.

### Utility equipment

The four remaining extras follow equipment.gd and extras.gd at 8f50b76e.
The [flight guide](README.md#utility-equipment) lists prices and controls.
[Portable tests](../tests/utilities.cpp) cover shared slots, capacity,
spending and save failures. [Loopback tests](../tests/test_relay_server.py)
cover purchases, privacy and restart. The guest and Linux authority both
check supplies before movement and fire. A pilot's ammo, wallet, cargo
and reserves commit together before live effects. Each pilot has a separate
file. Supply checks leave the station revision unchanged.

Profile v20 is 5,500 bytes. V1 through v19 load with zeroed utilities.
The v19 payload ends immediately before offset 5,432. Append four
little-endian uint32 ownership counts including installed units, in order
cargo-expander, slot-cpu-1, ammo-cpu, generator-cpu. Budget one revision
per acquisition and one per installed utility. At 5,448 write twelve
four-byte records in ShipCatalog order, including the active ship.

| Byte | Value |
| --- | --- |
| 0 | Installed bits 1 Stowaway, 2 Junction, 4 Quartermaster and 8 Regulator |
| 1 | Members of Junction's two added slots using the same bits, plus 16 for a Mender and 32 for Watchdog. Junction itself must use a base slot |
| 2 | Enabled bits 4 for Quartermaster and 8 for Regulator |
| 3 | Quartermaster tier 0 for x1, 1 for x2 or 2 for x3 |

Use zero for absent settings and unowned hulls. Preserve existing repair
fields. In v20 and v21, stored spending controllers have no settings. Recompute the
checksum at 5,496 over the preceding bytes. Recover any pending trade with
the original build before upgrading.

The [synthetic rehearsal](SAVE_REHEARSAL.md) maps Godot extra slots before
checking delivery capacity. It preserves added-slot membership even if a
base slot is vacant. The v22 converter also preserves settings on stored controllers.

Protocol v28 appended the same 64 bytes after the assault summary at
offset 9,296 for 9,360 bytes total. Python can request them with
`snapshot(peer, utilities=True)`. With both options enabled the final
three results are assault, engineering and utilities. Inputs remain 128 bytes. Commands
580-583 buy, 584-587 fit and 588-591 store in the order above. Commands
592/593 disable/enable Quartermaster, 594/595 disable/enable Regulator,
and 596-598 choose Pulse I-III. Trade codes 25-28 use the same model order.

### Patrol withdrawal and bolt markers

Protocol v29 uses 128-byte commands and 9,920-byte snapshots. Rebuild
the server and clients together. The v20 save layout is unchanged.
The 20 contact records start at byte 1,856 and grow from 124 to 152 bytes
each. At offset 68 within each record, the low five mask bits select five
XYZ bolt positions starting at 72. The cargo position starts at 132, the
loot count at 144 and the returning flag at 148. Following records shift
by 560 bytes, including utility equipment, now at 9,856.

The [authority tests](../tests/patrol_homes.cpp) exercise the shot that
races a retreat, the escort's target selection, reacquisition and a blocked
return. The [Python reader](flight_wire.py) decodes both a withdrawing
Sentinel and a live Overlord fan from these C++ snapshots. Run
`python3 -m unittest discover -s tests -p test_rules.py -k patrol_homes`
on Linux to check both ends without launching the game.

### Per-round flight and operator shipment times

Protocol v30 keeps 128-byte commands. The private snapshot grows from
9,920 to 10,404 bytes. At offset 9,920, twenty 24-byte records hold
XYZ in centimetres, target ID, encounter number, age in ticks, fan
index and count. The first `inFlight` entries are active. A pilot
can see overlapping launches without receiving any damage or hit rolls.
The last word at 10,400 carries that owner's Premium flag. Update both
endpoints together.

Profile v21 adds a 32-bit Premium flag at offset 5,496 and moves the
checksum to 5,500. Earlier pilots default to normal travel times.
The [shipping guide](README.md#shipping) explains the offline operator
command. Recover pending trades with the old build and back up the
stopped store before upgrading. Rollback requires the matching backup.

### Issued flight and arena settlement

Protocol v31 keeps the 128-byte input. Replace the client and authority
together. The 10,428-byte private snapshot appends twenty one-byte masks
at offset 10,404 and a 32-bit closure code at 10,424. The masks identify
Vashar (1), Korrath (2) and Sylith (4) parts on a visible drop. The client
distinguishes an abandoned gate (1) from a crew out of lives (2). The
server still owns collection and reward rolls.

An issued connection starts at the berth. Launch explicitly. The confirmed
return ends the sortie with current damage, cooldowns and rescue time. A
withdrawal from an active gate wave spends a life unless rescue has already
charged it. The anonymous flight probes still start in space.

Laser and generator orders can buy 1–999 copies at once. The entire quote
must fit the available balance and inventory. A successful order advances
one profile revision. A gate victory journals the final combat settlement,
item rolls and all winning profiles together before publishing rewards.
Restart a stopped authority with the matching build and store to recover
a pending settlement. A divergent account blocks replay.

Profile v21 stays the same size, but the prior order-count checks can reject
new equipment purchases. Use the [isolated rehearsal](RELEASE_REHEARSAL.md)
with a v30 baseline. For rollback restore the pre-update checkpoint with
the old binary. Do not mix the old reader with a new journal or profiles.

### Controller storage and trade

Profile v22 appends seven little-endian 32-bit counts at offset 5,500.
The checksum at 5,528 covers the preceding bytes. The counts represent
Watchdog off, Quartermaster I on, II off, II on, III off, III on and
Regulator on, in that order. Subtract fitted and parked copies first,
then these counts. Remaining Watchdogs are on, remaining Quartermasters
are off at Pulse I and remaining Regulators are off. Legacy saves keep
fitted settings and start all seven counts at zero. Premium and existing
shipment timestamps survive v21 conversion.

Protocol v33 appends these same counts to the 12,588-byte v32 snapshot.
The result is 12,616 bytes. Use `snapshot(peer, controllers=True)` to read
the owner counts. Exact fit orders 610–612 choose the purchase defaults
in Watchdog, Quartermaster and Regulator order. Orders 613–619 select
the seven additional settings above. Trade IDs 24, 27 and 28 designate
the defaults. IDs 412–418 designate the seven additional settings using
the existing ninth-bit offer encoding. Recover pending journals under
the original build before switching versions. Roll back using the
pre-update checkpoint and its matching binary.

### First comparison cases

We ran selected Godot 4.7.2 methods at `8f50b76e` and the portable
C++ rules on matching inputs. The comparison covered 508 rows. It used
an empty field, fixed heading and 60 Hz updates for the drive, plus
in-memory job progress and reward calculations.

| Input | Result and disposition |
| --- | --- |
| 420 ticks of thrust, boost, cruise, strafe, evade and idle | All discrete states agreed. Maximum forward position difference was 1.321 mm and maximum forward speed difference was 0.000502 m/s. Keep the native integration. |
| Four waves at 1, 2, 3, 4, 5 and 10 pilots | All 24 fleet sizes, multipliers and drone counts agreed. All 30 victory and defeat payouts across nonempty masks agreed. |
| Three jobs and five rings | Both choices per job and all 45 plane crossings agreed. Each ring rejected 49 m/s and accepted 50 m/s in reverse. |
| Rescue and tower holds | The lifeboat took 241 accumulated Godot updates and exactly 240 native ticks. Keep the specified four seconds. Both engines reset at the 36 m boundary. An artificial one-tick teleport to a previously completed bell retained progress only in Godot. Keep the native reset for an interrupted approach. |

The trial at `91b00f0` runs through the editor. Its four automation tests pass
for map placement, flight, the Sentinel and mesh decoding. The following
differences remain.

| Case | Expected Godot behavior | Unreal trial |
| --- | --- | --- |
| Hold thrust and boost after depletion | Boost resumes on step 5 at 60 steps/s, starting that step with 1.2 energy | Matches the four idle ticks and resumes on step 5 |
| Fire four fitted lasers with only three rounds | No volley, no charge | Rejected without a debit |
| Stay on course during a Sentinel attack | The pilot can take damage, evade or use solid cover | Return fire, lance warnings and cover use the authority |
| Return to the docks with a reward | Sell cargo, fit equipment and retain progress | Enter docks, services sell and fit, and progress persists |

To reproduce the boost check, start at 48 energy, apply two seconds of
forward boost to reach zero, then keep holding both inputs in 1/60 s steps.
Compare [Pilot.simulate_input](https://github.com/Timerk/Dorbit/blob/1496c2231f27255b2346acabbf2507b4fe5345a4/scripts/pilot.gd) with the
[Waymark test](Source/Dorbit/FlightTests.cpp). Match Godot by default and
record intentional changes separately so a port does not silently rebalance
the game.

### Expand one playable feature at a time

Use the [Godot tests](https://github.com/Timerk/Dorbit/tree/1496c2231f27255b2346acabbf2507b4fe5345a4/tests/) as examples of inputs and expected results.
For each row, add Unreal tests and run the player journey on a packaged build.
Reuse stable item, map, pilot and mission IDs. Export catalog data where
possible so balance values have one source during the transition.

| Journey | Coverage | Example Godot checks |
| --- | --- | --- |
| Survive a hunt | All ships and enemies, drive and navigation, rockets, shields, radiation, death, rescue and repairs | `alien_attacks_test.gd`, `ammo_test.gd`, `network_combat_test.gd` |
| Develop a pilot | Shipyard, fitting, contracts, trade, refining, boosts, Foundry, research and offline wingmen | `equipment_test.gd`, `player_trading_test.gd`, `skylab_test.gd`, `offline_wingman_test.gd` |
| Explore the network | Five connected maps including M5 Last Light, travel, shared world state, gate arenas and reconnecting away from home | `connected_maps_test.gd`, `galaxy_gates_test.gd` |
| Finish the story | Onboarding, Reclamation, Roll Call, Last Light, all 64 campaign missions, choices, radio and returning pilots | `first_flight_test.gd`, `campaign_test.gd`, `story_test.gd`, `story_radio_test.gd` |
| Play a full session with friends | Account access, menus, HUD, controls, settings, audio, feedback and recovery from network disruption | `dedicated_server_test.gd`, `reconciliation_test.gd`, `degraded_network_playthrough.gd` |

### Before calling gameplay complete

- Run the [offline import rehearsal](SAVE_REHEARSAL.md) with synthetic
  server and guest copies in separate v22 stores. Check per-copy grades, utility
  settings, expanded slots, shipment capacity, mission
  choices, timed jobs, combat replay and relay reconstruction across pilots.
  Repeat the import to detect duplicate grants. The rehearsal uses anonymous
  profiles. Live account migration and a full server restore still need
  separate validation before switching players.
- Play from a fresh install and as a returning pilot. Compare both engines
  on the same scenarios. Record remaining differences and their disposition.
- Measure 1080p frame times, hitches and server tick times from the first
  build. Repeat on the same flight path during combat and with approximately
  ten pilots. Use the [two- and ten-pilot checks](README.md#compare-two-and-ten-pilots)
  for one rendered view with a headless wingman and optional moving traffic.
  Record the player and authority logs together. Keep build and import jobs
  off the test machine during captures.
- Verify installation, updates and rollback before replacing the Windows
  release or Linux service.

## Pass 2 — AAA visual quality

The scene export uses the pinned Godot inputs for twelve player hulls,
their engine mounts and the alien fleet. The generated packages stay
under the ignored trial directory. Rebuild the scene with `prepare` when
changing the exporter, material sources or the importer.

The sky material selects a sector palette and landmark at runtime.
Outer Patrol has a tilted dust ring. Three mineral worlds have terraced
excavations and work lights. Last Light has an inclined cyclone and two
auroral bands. Vashar's disk and Korrath's crust are shader approximations.
The cockpit offers remappable shortcuts and instruments, a sector map,
directional combat feedback and higher contrast readouts. The F5 picker
supports mouse dragging, click assignment and keyboard controls.

Every yard, ark and relay hull in M2 through M5 comes from the module
generator in [the asset transfer notes](README.md#asset-transfer), as do
the survey sites. Change a design there instead of scaling a kit part
over its collider. The mills, transit gates and Outpost 01 keep their
earlier art.

The packaged RX 590 run previously attempted unsupported TSR compute
permutations at startup. The D3D12 profile for that card disables
global shader precaching while leaving material and component precaching
on. Check the selected profile, the startup log and first-use hitches
together. Pair runs set the frame limit through game user settings.
Use `check --motion` for the hunt and `check --route-motion` for M2 through
M5 and the first Vashar wave. Time separate pair runs without recording.

Use the same flight paths and combat scenarios for before-and-after captures.
Finish one representative route from the docks through the asteroid field
into combat, then apply that standard to every sector, ship and encounter.
Review exhaust against Godot, surface detail, lighting, damage, destruction,
animations and the final HUD and menus. Judge them in motion at 1080p with
normal gameplay information visible. Recheck frame pacing, readable attacks
and targeting after each change.
