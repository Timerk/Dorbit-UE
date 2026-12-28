# Dorbit migration to Unreal Engine 5.9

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
request and rocket press names its own target and life. Protocol v16 uses
128-byte commands and 2,372-byte snapshots. The five contacts follow the
owner's inventory and boost reserves. Both endpoints need matching builds.
The roster is transient. Only the boosts require new profile fields.

The [portable cases](../tests/map_one_contacts.cpp) exercise simultaneous
kills, independent locks, damage, evasion, shared rewards, stale fire and
the two-Scout flight path. Species use the Godot combat values and drop
ranges. The four outer patrols use the trial's fixed homes, approach to
weapons range and return to patrol when disengaged. Full Godot steering,
random relocation and retreat behavior remain open. The gallery keeps
its launch-pad guard and suppresses unprovoked attacks. One local impact
effect is shown at a time, with priority for the pilot's laser.

### Step 4, first saved upgrade

Use [the station walkthrough](README.md#keep-an-upgrade) to test this
slice. Guests and connected pilots have separate typed profiles. Credits,
fitted and stored Tern I lasers, Pulse I ammo, five cargo quantities and the
last accepted station transaction survive a restart. Combat state and unclaimed
loot are temporary. Each profile is replaced atomically. A crash between
writes to different pilots can leave a partial group payout. A transactional
multi-pilot ledger and account recovery are still required before live use.

The private trial advances 18,000 CR on a fresh profile to make the two-laser
hunt and third laser purchase possible on the automated route.
The original four-laser captures use a disposable gallery. This is a new UE
format. Godot schema 8 import, extra equipment and preflight menus
remain open. Temporary server keys are for isolated test networks only.

### Map One survival

The guest and server apply radiation after movement, using the Godot sector
origin. Tests cover six directions, increasing damage, a return inside,
rescue and repair costs. Press R to repair while undocked near Outpost 01.
Field repair uses a separate robot beyond the station radius.

### First hunting contract

The opening Sentinel offer mirrors `hunting_contracts.gd` including
shared kills, saved terms, abandonment and delayed payout. Hunts were
introduced in v2 of the trial profile. Back up profiles before upgrading.
To downgrade, restore a matching backup after closing the newer build.

Both Sentinels advance the same offer. Scout and Heavy kills pay their own
bounties. Other offers and three simultaneous hunts remain open.

### Map One navigation

P follows the current N marker through standard flight commands. The
planner uses the 166 colliders, a 5.2 m clearance, 64 work units and a
1.5 ms planning budget per step. The current controls have digital axes,
so the pilot turns before applying thrust and brakes with short inputs.
Godot can also apply fractional thrust. Moving contacts, story-specific
arrival radii, gate traversal and route selection from the journal remain open.

### Map One armory

Protocol v7 added Pulse choices, Kite rockets and Rook launchers.
Protocol v8 supports batches and explicit launcher unloading.
The authority resolves salvos and tracks kills, supplies and cooldowns.
The HUD shows the newest projectile. The v3 trial profile reads v1 and
v2 records and initializes the original 100 starter Kite I rounds. Reverting
to an older build requires restoring a matching profile backup. Launcher
visuals are pending.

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
v5. The HUD reports active repair. Robot models, other extras and expanded
slots remain open. Keep the two endpoints on the same build.

The same Godot build and the portable C++ rules agreed on point spending,
material costs and cumulative bonuses across all 55 skill levels. All 65
reset counters matched for price, refunded points and the next counter.

### Waymark generators

Protocol v12 adds fitted speed to movement prediction and reconciliation.
Only the owner receives the inventory and six generator slots. Profiles
write v7 and read v1 through v6. Engineering remains open.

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
unboosted alien damage totals matched. Gate payouts and engineering
are still pending.

### Foundry shipments

Protocol v14 sends the requested quantities and returns the owner's hold,
pending manifest and authority timestamps. Profile v9 reads v1 through v8.
The three additional cargo counters start empty for earlier pilots. Back up
pilot files before upgrading. An older binary cannot read the new format.

The current recipient is the Waymark. Like `skylab.gd`, the authority checks
free space at dispatch, subtracts stock once and delivers everything even if
subsequent loot fills the hold. Normal orders use elapsed UTC time. Express
delivery or finishing an order costs 125,000 CR. Premium transit times,
multiple ships and direct trading remain pending. The portable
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
and verifies the Jadesteel engine speed and remaining shots after restart.

### First comparison cases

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

- Import **copies** of existing server and offline saves into separate test
  stores. Check old and new pilots, inventory, mission choices, timed jobs
  and combat records. Repeat the import to detect duplicate grants. Rehearse
  restoring the original saves and server before switching live players.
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

Use the same flight paths and combat scenarios for before-and-after captures.
Finish one representative route from the docks through the asteroid field
into combat, then apply that standard to every sector, ship and encounter.
Review exhaust against Godot, surface detail, lighting, damage, destruction,
animations and the final HUD and menus. Judge them in motion at 1080p with
normal gameplay information visible. Recheck frame pacing, readable attacks
and targeting after each change.
