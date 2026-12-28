# Dorbit · Map One flight trial

Fly the Waymark through M1 / Outpost 01 in Unreal Engine 5.9. This local Windows prototype uses the starting state of the sector. The launch pad, Twin Tidal Docks, hunting lane, Outer Patrol gate, survey sites and Aegis Array share the Godot map's coordinates. This port starts from [the standalone flight prototype](https://github.com/Timerk/Dorbit/tree/63c4bf1a23cbf1573df11f3d0f3beb84cd9bbbc6/Unreal).

The [migration plan](MIGRATION.md) tracks the full port. The Windows build
can now fly solo or join a dedicated Linux flight server. Solo and connected pilots can fight all five Map One contacts and collect shared cargo.

## Standalone Windows build

Run the [first setup](#first-setup) once on the build PC, then use PowerShell
from the repository root.

```powershell
py -3.12 Unreal/trial.py package
py -3.12 Unreal/trial.py check-package
.\build\ue59\standalone\Windows\Dorbit.exe
```

Copy the **entire Windows directory** to a Windows x64 PC with DirectX 12 and
the Visual C++ runtime. The Development build starts at 1920 × 1080. The game
reads cooked content and packaged layout data without an editor, Python,
Godot or a source checkout. `check-package` copies the game outside the
checkout, launches the top-level executable on a private desktop and verifies
both combat encounters, the flight tour and 18 fresh Full HD captures.

### If the packaged game never starts

The top-level `Dorbit.exe` starts `Dorbit/Binaries/Win64/Dorbit.exe`.
The multiplayer check starts the inner game directly. If a launch fails
before Unreal writes a log, compare the reported path, time and game
SHA-256 with Windows events and the security product's history. A missing
log alone does not identify the cause. A wingman that never starts cannot
test a server connection. Keep protection enabled and have any security
verdict reviewed before retrying.

If you use an approved code-signing certificate, run the following after
packaging on the build PC. Set `DORBIT_CERT_THUMBPRINT` to its public
40-digit hexadecimal thumbprint in the current user's Personal store.

```powershell
py -3.12 Unreal/trial.py sign-package --certificate $env:DORBIT_CERT_THUMBPRINT
py -3.12 Unreal/trial.py check-package
```

This optional step uses the Windows SDK's [SignTool](https://learn.microsoft.com/en-us/windows/win32/seccrypto/signtool)
to sign both packaged executables in place with SHA-256 and verify each
signature. Use it only on a fresh package you built and reviewed. Rebuilding
can replace the signatures. The separate `sign` task covers editor DLLs.
Signature verification does not guarantee antivirus approval. Repeat the
two- and ten-pilot checks with fresh servers from the same commit.

## Dedicated Linux flight server

The server is a small Linux x86-64 C++ program. It compiles the same
[Waymark movement code](Source/Dorbit/FlightCore.h) as the Unreal client and
loads a compact collision file generated from the same sector data. It has
no graphics dependency. This first experiment uses a private TCP protocol.
Epic's [Unreal Server target](https://dev.epicgames.com/documentation/en-us/unreal-engine/setting-up-dedicated-servers-in-unreal-engine)
requires an engine source build and remains a separate option to evaluate.

Choose one build path from a fresh checkout. The server ships with the
[166 Map One collision shapes](Server/map1.colliders) as a small text file.
It needs neither engine nor any client art. After changing the map, run
`py -3.12 Unreal/trial.py export` and `py -3.12 Unreal/trial.py server-map`
to refresh that file, then run the test suite to compare it to the export.

- In Linux or WSL2 with Python 3.10+ and a C++17 compiler, run
  `python3 Unreal/trial.py server` from the same checkout.
- To cross-compile a static binary on Windows, run
  `py -3.12 Unreal/trial.py server --zig C:\path\to\zig.exe` with Zig 0.14.1.


Copy both files from `build/ue59/standalone/Linux` to the same folder on
Linux. Run them as an ordinary user from that folder.

```sh
chmod +x DorbitServer
./DorbitServer
```

The default listener is `127.0.0.1:7777`. For an isolated VM, bind its
private interface with `--bind` and forward a local TCP port to the guest.
Use `--port` to select a different listening port. Keep this on an isolated
test network. Private test identities are bearer keys, with no encryption or account
authentication. The server stores one file per key under `profiles/` in its
working directory. Use `--profiles PATH` for a dedicated writable directory.
Keep one authority per directory. Never expose this test server publicly. Stop the server with Ctrl+C.

### Connect two pilots

Start the server and wait for `DORBIT_SERVER_READY`. For a **single PC** use
this command from the checkout. It opens one game window and connects a
second copy of the packaged client as an automatic wingman.

```powershell
py -3.12 Unreal/trial.py play-pair --endpoint 127.0.0.1:7777
```

The wingman uses Unreal's null renderer and skips the sector and mesh
loads. It follows the pilot through normal flight commands and can get
separated by obstacles. Close the game to stop both clients. The launcher
uses 1920 × 1080 output, 70% internal resolution, a 512 MB texture streaming
pool and reduced shadows, indirect lighting and reflections. These settings
apply only to the local pair. Solo graphics are unchanged.

For **two people**, run this command on each PC with the server's private
address. Each PC renders its own view.

```powershell
.\build\ue59\standalone\Windows\Dorbit.exe -FlightServer=127.0.0.1:7777 -windowed -ResX=1152 -ResY=648
```

The first two pilots launch side by side. Check the pilot number and online
count in the HUD. Move with WASD, Q/E, Shift, V, X and the right mouse button.
Reset and tour jumps are disabled while connected. A lost connection triggers a retry after one second. Rejoining starts a fresh
flight at launch with a new pilot number and the same saved inventory. The camera keeps your heading,
while pending flight commands are discarded.

For automated checks, start with an empty server. The first command below
selects the endpoint for the wire tests. They cover fragmented commands,
sequence validation, steering limits, stopping after input loss and reconnects.
The two-Scout test checks separate laser and rocket locks, stale requests
and a shared kill. The pair test
runs the same player and headless wingman on private desktops. It deliberately disconnects the player once, rejoins, captures
the formation from the player's camera, checks that both clients observe
both ships travel at least 15 metres, then checks both pilots buy and fit a second laser, defeat a Sentinel
together and each receive 750 CR. The player then returns by autopilot.
The check verifies the server saw a stopped ship at the station and measures
the player frame rate during approach, combat and return. Use only a disposable server for this check. Logs and `Formation.png` go under `Unreal/Saved/Pair-*`.

```powershell
$env:DORBIT_TEST_ENDPOINT = '127.0.0.1:7777'
py -3.12 -m unittest discover -s tests -p test_unreal_server.py
# Optional timed shipment and longer flight to the radiation boundary
$env:DORBIT_TEST_LONG = '1'
py -3.12 -m unittest discover -s tests -p test_unreal_server.py -k test_refine_delivery
py -3.12 -m unittest discover -s tests -p test_unreal_server.py -k test_repair_after_radiation
Remove-Item Env:DORBIT_TEST_LONG
py -3.12 Unreal/trial.py check-pair --endpoint $env:DORBIT_TEST_ENDPOINT
```

### Compare two and ten pilots

Rebuild the package and Linux authority from the same commit. Run each
check against a fresh, empty disposable authority with a separate profile
directory. Save its stdout for each run. Wait for the disconnects before
stopping it. Keep builds and imports off the machines during capture.

```powershell
py -3.12 Unreal/trial.py check-pair --endpoint 127.0.0.1:7777
# Restart the disposable authority before the second run.
py -3.12 Unreal/trial.py check-pair --endpoint 127.0.0.1:7777 --pilots 10
```

The player waits for both hulls to render after rejoining. It checks a
temporary image for scenery and detail around both projected ships before
publishing `Formation.png` and logging `DORBIT_FORMATION_OK`. A blank frame
retries within the existing flight timeout. Inspect both captures for
ship placement and scenery after the checks.

Both runs use one offscreen 1920 × 1080 player with the local pair settings
(70% internal resolution, 60 FPS cap) and one headless wingman. After the
reconnect and two-ship capture, the optional run adds eight independent TCP
pilots with fresh keys. They shuttle above launch without firing. The player
waits for all ten before departure. Each extra pilot must travel at least
15 m along the flight axis in acknowledged ten-ship snapshots while the
Sentinel is damaged and alive. Both original pilots still have to observe
each other move and earn 750 CR each. The player checks that the same ships
remain through the return. The launcher closes the extra connections on exit.

- In `Unreal/Saved/Pair-*/Player.log`, `DORBIT_PAIR_FPS` measures wall-clock
  intervals between game-thread flight updates from confirmed formation
  movement through the hunt and confirmed stop. It reports FPS, sample count,
  mean, p95, p99, worst and hitches over 50 ms. Startup and the formation
  capture precede sampling. These intervals include frame pacing and stalls.
  They do not measure GPU execution or monitor presentation.
- In Linux stdout, `DORBIT_TICKS` reports elapsed work per 60 Hz simulation
  tick, including input, simulation, synchronous saves and snapshot sends,
  excluding sleep and summary logging. Each line covers up to 600 ticks at
  one nonzero active ship count. Count changes end the window. Compare
  `pilots=2` and `pilots=10` in the respective runs, keeping each window's
  tick count and `over_budget` count (work exceeding 1/60 s). The windows
  can include setup or teardown and are independent of the player's sample.
  Both logs use nearest-rank percentiles. Do not average window percentiles.

Record commit, hardware, driver, VM resources, storage, endpoint and warm-up
conditions with repeated runs. This tests one rendered view and authority
load during a two-shooter encounter. Ten rendered clients, ten simultaneous
shooters, internet performance and uncapped native-resolution rendering
still need separate measurements.

The server accepts up to ten pilot connections. It simulates one ordered input per 60 Hz tick, sends 20 snapshots per second, limits steering and resolves contact
with the station, solid rocks and other fixed obstacles. Ships can pass
through each other. On the first run, graphics pipeline compilation can
slow startup or delay shutdown. The client predicts its own movement, replays up to two seconds of
unacknowledged input after correction and smooths the model and camera over
120 ms. Corrections above 10 m snap. Remote ships ease toward positions projected up to 50 ms ahead. The
v16 protocol requires matching builds. Back up profiles before upgrading.
Profile v11 reads v1 through v10 and starts older pilots with empty boost
reserves. The encounter and uncollected boxes reset on server shutdown.
Saved inventory persists. The server
does not read or write Godot accounts or saves.

## Play through the editor

After the first setup, run this from the checkout root in PowerShell.

```powershell
py -3.12 Unreal/trial.py play
```

The game starts at 1920 × 1080 in fullscreen. Use `py -3.12 Unreal/trial.py play --small` for a 1152 × 648 window. The Unreal Editor's **Play** button also starts the trial. The scene is built at play time, so the editor opens on an empty map.

| Action | Control |
| --- | --- |
| Thrust, reverse, strafe | W, S, A, D |
| Down, up | Q, E |
| Steer | Hold right mouse and move |
| Boost | Shift with thrust. Boost resumes above one energy. |
| Cruise drive | Hold V with thrust. Release to brake. Shift takes priority. |
| Evasive burst | X with strafe or climb, default right. Costs 25 energy with a 2.5 s cooldown. |
| Cycle visible contacts or select a specific ship | Tab or left click |
| Release the lock and browse all five bearings | Y |
| Toggle tracking lasers | Space |
| Cycle Pulse I through IV | T |
| Fire a Kite at the selected contact or change its type | F to fire, K to cycle |
| Load a Rook launcher or fire the loaded salvo | G, then G again. O cycles Rook S and H. U unloads. |
| Cycle services, armory, Foundry, research, extras, generators, lasers, shipping, cargo and boosts | Tab while services are open |
| Hide or restore the HUD | H |
| Orbit the Waymark for a closer look | C, then C or right mouse to return |
| Cycle a navigation marker through nine destinations, then clear it | N |
| Follow the marker or cancel autopilot | P. With no marker, P selects Outpost 01. |
| Dock at Outpost 01 or launch | Enter |
| Repair while undocked | R. Outpost service costs up to 15 CR. Beyond 120 m, start or stop a fitted Mender. |
| Open or close services | B or I. Esc closes. |
| Sell cargo, buy a Tern I laser, fit it, buy 100 Pulse I rounds | 1, 2, 3, 4 in services |
| Accept or abandon the Sentinel hunt | 5 or 6 in services |
| Close the standalone window | Alt+F4 |

## Keep an upgrade

Fresh test pilots get one Tern I, 10,000 Pulse I rounds and an **18,000 CR
test balance**. Godot normally starts at zero. This advance lets a pilot
equip a second laser and earn a third in one hunt.

1. Press Enter to dock. Press 2 to buy a laser, then 3 to fit it. Wait for
   each confirmation. Press Enter to launch.
2. Follow the hunt below. After pickup return to Outpost 01. Use N for its
   bearing. Dock within 120 m at 8 m/s or less, five seconds after the last hit.
3. Press 1 to sell the cargo, then 2 and 3 to buy and fit the next laser.
   Enter launches your upgraded Waymark. B and I also allow trading away
   from the station. Fitting still requires station service conditions.

The packaged game stores progress under `%LOCALAPPDATA%/DorbitUE/` on
Windows. Editor sessions use `Unreal/Saved/DorbitUE/`. In either location
`Offline/guest.profile` is the guest and `Connections/` contains one private
key per server. Keep that key to resume. Never distribute it. The local pair
launcher provides separate user directories under `Unreal/Saved/LocalPair/`.
Automated checks use isolated test profiles. A corrupt file does not create
a fresh balance. A silent network loss can hold a key for 15 seconds before
the old session expires.

Guest ammo and boost consumption are saved together within 60 simulation
ticks. A crash can restore that last second of rounds or time. Normal
exit, station actions, cargo and credit changes flush immediately. The Linux
authority commits combat changes before broadcasting. Each pilot's disconnect log reports mean and
worst save times. Use a private test server with low-latency local storage.
A slow drive can stall the entire simulation.
To start a new pilot, close the game and move the old profile or key to a
private backup. Neither client nor server opens Godot data.

## Fly to a marker

Choose a marker with N and press P to engage. Autopilot plots around the
station and rocks, brakes at corners and uses cruise on long clear legs.
It aims to stop within 50 m of Outpost 01 or 20 m of another marker. Use
manual thrust, steering, boost, evade, cruise, Esc or P to take control.
Changing markers and opening services also cancel the route. If the HUD
reports a blocked route, steer clear of nearby solids before trying again.
Only ordinary flight commands go to the server. Arrival does not dock,
jump through a gate or spend credits.

## Ammunition and rockets

Fresh pilots also carry 100 Kite I rockets. Select a contact and press F.
Kites home on the current target life and have a two-second cooldown.
Their accuracy and damage vary by type. The newest rocket has a HUD marker.
A hit can earn kill credit even without firing the lasers.

Press B then Tab for the armory. T, K and O cycle the ammunition types.
Keys 1, 2 and 3 buy the selected Pulse, Kite or Rook rounds. Up and Down
adjust the order in batches of 100 rounds. Right and Left change it by
100 batches. Home selects one batch and End selects 10,000 batches.
Hold Shift when buying a duplicate launcher.
Pulse IV is reserved for rewards. Use 4 or 5 to buy a Rook I or II
launcher and 6 or 7 to fit it at the station. Press 8 to store the current
launcher before changing it. A launcher loads one
round per second, up to three or five. Press G again to launch the
loaded rounds. Only a fired salvo spends ammunition. Changing the
launcher type or docking releases reservations.

## Foundry

Press B and Tab twice. Up and Down select one of twelve modules. The panel
shows its costs, build time, power supply and stock of all eight resources.
Upgrading Basic unlocks higher levels for the other modules. Power is
allocated in the order shown. Solar provides power and Storage sets the
stock limits. Transport stays at level one.

Press **6** in Foundry to see the next 24 hours of production. Up and Down
select a resource. Left and Right move along its hourly stock chart. The
table shows current stock, quantities made and used, and projected stock
and capacity after 24 hours. The first full time includes stock consumed
later in the same minute. A dash means the event is not expected within 24 hours.

The estimate includes scheduled upgrades, robot expiry and queued
replacements. It assumes no new orders.
Check the selected recipe and supply advice before changing a plant.
Catalyst covers Sunsteel production before the refinery spends stored
Chalksalt. Press **6** again to return to the modules. Keys 1 through 5
do nothing in the forecast.

Use 1 to start an upgrade with credits and the three raw ores. Use 2 for
an instant upgrade at twice the credit cost, 3 to pay the remaining rush
fee, 4 to toggle power or 5 to cancel a build. **Cancelling forfeits the
materials and credits.** Production settles on UTC minutes, including
time away. When reconnecting after a long break, let production catch up
before buying an upgrade. Only the guest or server clock sets the time.

### Collector robots

Press **7** in Foundry to manage the three raw ore collectors. Use Up and
Down to select a collector. Left and Right change the order size by one,
or by 100 with Shift. Home selects one and End selects twelve. Press **1**
to buy Credit robots at 250 CR each or **2** to buy Advanced robots at
5,000 CR each. The panel shows the total price before purchase. Press
**7** again to return to the modules.

Each collector has 12 slots. Credit robots add 1% each and Advanced
robots add 4% each. A robot lasts 48 hours from activation, including
time offline and time without power. Extra robots wait in the queue.
Advanced robots take the next free slots first. You can see the next
expiry and the current hourly rate even when a collector is idle.

## Shipping

Open services with B and press Tab seven times. Pick a resource with
Up or Down. Left and Right change the amount by one, or ten with Shift.
End fills the remaining space with the selected resource up to available
stock. Home clears your selections. Use 1 to dispatch. Transport needs
power. Allow two seconds per unit with a minimum of one minute. You can
fly or disconnect while you wait. A Waymark accepts one shipment at a time.

Shift + 2 sends the selected goods immediately. Shift + 3 brings an existing
shipment home early. **Either command costs 125,000 CR.** All eight
resources can be sold with 1 on the main services panel. Loot collected
during transit can put you over capacity on arrival. Sell cargo to make
room for the next pickup. The HUD shows a five-second receipt when a
shipment arrives in flight or at the station. The over-capacity warning
stays visible until you clear the excess.

## Cargo and shipboard refining

Open services with B and press Tab eight times, or once from Shipping.
You can use Cargo in flight or docked. Up and Down select a resource.
Left and Right change the quantity by one, or ten with Shift. Home returns
to one. End selects the quantity held. Shift+End selects the largest batch
you can refine when ingredients are available.

| Key | Action |
| --- | --- |
| 1 | Sell the selected quantity for the displayed credits |
| 2 | Sell the entire stock of the selected resource in the hold |
| 3 | Refine the selected quantity of the highlighted output |

The main services panel still sells the entire hold with 1. Sales that
exceed the credit limit leave the hold untouched. Refining trades cargo
value for space. Each recipe produces one unit.

| Output | Ingredients |
| --- | --- |
| Emberglass | 20 Cinderite and 10 Frostspar |
| Jadesteel | 10 Frostspar and 20 Limespar |
| Sunsteel | 10 Emberglass and 10 Jadesteel |

Sunsteel uses the alloys you carry first. With nine of each alloy, the
ship makes the missing pair from 20 Cinderite, 20 Frostspar and 20 Limespar.
The panel shows how much cargo the batch will use and which alloys it
will make along the way. A shortage cancels the entire order. Foundry
stock and goods in transit become available only after delivery.

## Resource boosts

Open services with B and press Tab nine times, or once from Cargo. Use
Up and Down to select a resource in the hold. Left and Right change the
amount by one, or ten with Shift. Home selects one and End selects all.
Check the new total beside the equipment group before pressing its key.

| Key | Group | Emberglass | Jadesteel | Sunsteel | Violetite |
| --- | --- | --- | --- | --- | --- |
| 1 | Lasers | +15% | — | +30% | +60% |
| 2 | Rockets | +15% | — | +30% | +60% |
| 3 | Shield capacity | — | +10% | +20% | +40% |
| 4 | Engine speed | — | +10% | +20% | — |

Each group uses one resource. Adding the same kind extends its reserve.
**Shift + group key discards the old reserve** when switching resources.
You can apply boosts while docked or in flight. You can spend only cargo
already aboard. Try using one Emberglass and one Jadesteel from a Sentinel
drop to boost lasers and engines.

One unit boosts ten shots. Each firing laser uses one shot, starting with
the first occupied slot. A partial reserve boosts only the first lasers
in that volley. Kites and Rooks share a reserve. Rooks spend shots in
launch order. Loading and unloading are free. Misses still count.

One unit boosts engines or shields for ten minutes of simulation time,
including docking and rescue. Disconnecting pauses the timer once the
authority releases the pilot. Changing boosts preserves current shield
charge up to the new maximum. Engine boosts multiply both normal speed
and Shift speed. Cruise and evade add their usual gains to normal speed.

The server saves running timers every five seconds and at expiry, combat
debits, station transactions, disconnect and orderly shutdown. A server
crash can restore up to five seconds of time.

## Pilot research

Open services with B, press Tab three times, then use Up and Down to
select one of eleven skills. Press 1 to learn the next level. Earn research
points by finishing a Sentinel contract. Each level spends one point and
the indicated Foundry materials. Turn off the Sunsteel Refinery while
saving the first 50 Emberglass and 50 Jadesteel. Turn it back on for
later levels, which also require Sunsteel and Violetite.

Finish all five levels of a skill to unlock the next one in that column.
A pilot can spend 30 points at once. **Shift + 2** resets the whole tree
and returns the points. The first reset costs 100,000 CR and the price
doubles up to the wallet cap. Materials stay spent. Sell excess cargo
before resetting Cargo Compression. Field Repairs speeds up a fitted Mender.

## Repair robots

Open B and press Tab four times for Extras. Buy Mender I (10,000 CR),
Mender II (64,000 CR) or Watchdog (1,000,000 CR) with **1-3**. Hold Shift
to buy a duplicate. At Outpost 01, **4-6** fit one robot and a controller.
Store the existing robot before fitting another. **7** stores the robot
and **8** stores the controller. **9** toggles a fitted Watchdog even in flight.

Beyond 120 m from Outpost 01, press **R** to start or stop hull repair.
Keep moving if necessary. Firing or taking damage interrupts repair.
Wait five seconds after an attack or hit. Watchdog restarts a fitted
Mender automatically. A full hull takes 165 or 120 seconds before bonuses.
Station repair still applies near the outpost.

## Generators

Open B, then press Tab five times. Use Up and Down to select a model
and Left and Right to select one of the Waymark's six slots. Press **1**
to buy one, **2** to fit a stored unit into an empty slot at Outpost 01,
and **3** to return the selected slot to storage. The Ion is starter gear.
Ward IV requires a future gate reward.

Vector engines change normal, boost, drive and evade speeds. Ward shields
add capacity and share incoming damage according to their capacity.
Ward Flux also increases regeneration. New shield capacity starts empty.
Less capacity discards excess charge.

## Lasers

Press B and Tab six times. Use Up and Down for the model, Left and Right
for one of four slots. **1** buys one laser, **2** fits a stored laser in
an empty slot and **3** moves an installed laser to storage. Services still
has the Tern I shortcuts. Each shot needs one Pulse round per installed
laser. With no lasers installed you can still fire rockets.

Tern IV deals 15% extra damage against aliens on that laser only.
Xeno Targeting adds a separate bonus to each laser's base damage.
Tern V is reserved for future gate rewards.

## Sentinel contract

Open services with B and press 5 to accept. Contribute to two Sentinel
kills for an automatic 4,500 CR and 2 research points on top of the normal
kill rewards. The HUD shows progress. A full wallet delays the reward until
there is room. Press 6 in services to abandon the current run without a fee.
Progress and rewards survive rejoining. Spend points in [pilot research](#pilot-research).

## Tour

Pass `-DorbitTour` to the standalone game to use the original unsaved
four-laser Pulse II gallery. R resets this mode. Number keys are tour
stops here. Normal play reserves these keys for station services.

Press **H** for an unobstructed view. Each number places the ship at a new viewpoint with the drive stopped. You can fly away from any stop, orbit the ship with **C**, or follow a waypoint with the HUD on.

1. Follow the cyan runway lights toward the two towers. Ten sleds work the loading bays and twelve remain parked.
2. Follow the clear corridor between the basalt cliff and the wreck. The 24 physical asteroids use the original collision spheres. Decorative banks and chips dissolve close to the camera and around the pilot's line of fire.
3. Approach the broken frigate and look for the surviving deck lamps and coolant escaping through the hull.
4. Fly through the animated gate aperture. The M2 destination is scenery in this trial.
5. Inspect the Aegis Array before reconstruction. Use **N** to find the four survey records or the approach relay.

## Hunt the opening Sentinel

From launch hold W for about 4.25 seconds, then let go. Leave the 120 m
protected area around Outpost 01 and press **Tab** and **Space**. Solid cover stops both
lasers and the incoming lance. When the warning changes to **LANCE LOCKED**,
tap **X** to dodge or change your course. Collect the cargo by flying within
12 m of the wreck. An accepted volley spends one round per fitted laser. The authority
checks range, arc, charge, cover and life before firing.

Two pilots can focus the same contact. Connected contributors split 1,500 CR
and the nearest living pilot with space can take the shared cargo. The guard
respawns after 12 seconds.

## Find the other patrols

Press **Y** to browse the numbered contacts. Follow the amber bearing and
turn until the brackets appear. Red brackets mark a ship targeting you. **Tab** locks the highlighted ship if it
is visible, then cycles visible ships in roster order. Click inside a
ship's brackets to pick it directly. Switching ships stops automatic
fire. Press **Space** to start it on the new target. Rockets already in
flight keep their original target. A destroyed or disengaged contact
loses its lock, even if it returns before the next shot.

| Contact | Hull | Shield | Special attack | Shared credits | Respawn |
| --- | ---: | ---: | --- | ---: | ---: |
| Sentinel 01 and 04 | 4,000 | 2,000 | Lance | 1,500 | 12 s |
| Scout 02 and 03 | 1,000 | 500 | Charge | 300 | 10 s |
| Heavy 05 | 10,000 | 5,000 | Three bolts in a fan | 10,000 | 18 s |

The two Scouts patrol beyond the dock towers. Watch for both ships when
approaching one. A Scout rushes along its locked line and stuns itself
on solid cover. Climb or dive after the Heavy locks to clear the fan.
The four outer patrols can attack passing pilots. The opening guard waits
for a hit. In the unsaved tour all five wait for a hit.

Each kill splits credits among its own contributors. Both Sentinels count
toward the hunt. Scouts drop the three raw ores, Sentinels drop five
materials and the Heavy drops all eight. The HUD marks the nearest
remaining box from each contact. Any living, undocked pilot with room
can collect it.

## Radiation and rescue

The 4 km boundary is spherical. Radiation starts at 1% of maximum hull
per second and increases by 0.5 percentage points each second. Returning
inside resets exposure. Rescue takes three seconds and costs up to 10 CR.
R restores hull, shield and energy while undocked within 120 m of Outpost 01,
at 8 m/s or less and five seconds after the last hit. Map travel is pending.

## First setup

Use the Epic Games Launcher Windows build of Unreal Engine 5.9, Python 3.12,
current Git and the console executable from [Godot 4.7.2](https://github.com/godotengine/godot/releases/tag/4.7.2-stable).
Set `$env:GODOT` to its full path if it is outside the original Dorbit install
location and unavailable as `godot` on PATH. In Visual Studio 2022 Build Tools, install the C++ desktop workload, Windows SDK and .NET Framework 4.8 SDK. For a custom engine location, set `$env:UE_59_ROOT` to the directory containing `Engine`. Close the trial and its editor before preparing it.

```powershell
py -3.12 Unreal/trial.py prepare
py -3.12 Unreal/trial.py check
```

The first preparation fetches selected scripts and asset inputs from
[Dorbit at 1496c223](https://github.com/Timerk/Dorbit/tree/1496c2231f27255b2346acabbf2507b4fe5345a4)
into a temporary, shallow, sparse checkout. This is the Godot revision used by
the standalone trial. For offline use set `$env:DORBIT_SOURCE` to a local
Dorbit Git repository containing that commit. The exporter reads committed
inputs and leaves that working tree alone.

Headless Godot generates the flight meshes, material data, transforms and
collision shapes. The exporter tests them before copying the scene into
ignored `build/ue59/scene/`. Subsequent preparations reuse the cache until
the exporter or file inventory changes. Run `py -3.12 Unreal/trial.py export`
to force a fresh export or check the transfer without Unreal.

Preparation then builds the C++ editor target and runs the Unreal Python
importer. Allow time for shader compilation. The importer overwrites
`Unreal/Content/Trial/`. Keep manual work elsewhere. Run `build` separately
after C++ changes.

The packaged check also runs an automated guest hunt, sale, upgrade,
relaunch and process restart in the temporary package copy. It uses a
dedicated automation save. The journey opens the forecast, checks that
power controls are inactive there and buys a Frostspar collector robot.
It also refines cargo, sells ore, applies laser and engine boosts, and
checks replacement confirmation. It saves `Forecast.png`, `Collectors.png`,
`Cargo.png` and `Boosts.png` under `Unreal/Saved/`, then checks that the
balance, ammunition, Sunsteel, robot and both boosts survive a restart
with Solar off.
The check command runs Unreal automation tests and a bounded game on a private Windows desktop. It checks 24 rock collisions, two kills, boost, braking, camera and HUD controls, a respawn, reset and five tour arrivals. It checks the dimensions and freshness of eighteen 1920 × 1080 captures under `Unreal/Saved`. The flight test simulates the keyboard controls. Mouse handling and frame pacing need a hands-on playtest.

Compare `Impact.png`, `ShieldBreak.png`, `HullHit.png`, `Destruction.png` and `Debris.png` with the [Godot combat gallery](https://github.com/Timerk/Dorbit/tree/1496c2231f27255b2346acabbf2507b4fe5345a4/docs/combat-vfx). The five additional `Close*.png` captures show the second encounter at close range with the HUD hidden. The two laser banks converge on one hit. Hexagonal cells lift off the last shield layer, then hits on the hull throw hot sparks. The explosion throws fin, wedge and keel fragments generated by Godot's `DestructionVfx.hull_fragment`. The prototype does not split the original hull into sections.

## Windows code signing

Signing is optional and never runs automatically. On a PC that requires signed DLLs, build first. If you have an approved code-signing certificate in the current user's Personal store, provide its public thumbprint to SignTool through the trial script.

```powershell
py -3.12 Unreal/trial.py build
py -3.12 Unreal/trial.py sign --certificate <thumbprint>
py -3.12 Unreal/trial.py prepare
py -3.12 Unreal/trial.py check
```

Replace `<thumbprint>` with the certificate's 40 hexadecimal digits. The sign command signs the two Development editor DLLs with SHA-256, then verifies each signature. Rebuilding a DLL replaces its signature. Keep private keys in the certificate provider. [Microsoft's Smart App Control guidance](https://learn.microsoft.com/en-us/windows/apps/develop/smart-app-control/code-signing-for-smart-app-control) explains the trusted-provider requirement. Signing these DLLs cannot fix a block on UnrealBuildTool's generated rules assembly before compilation.

## Asset transfer

- `Tools/export_scene.gd` reads the existing GLBs and packed docks and runs the map generators in headless Godot. DRB2 keeps positions in metres, split normals, material coordinates, vertex paint, lamp power and both workshop spill channels. The JSON layout groups repeated parts and records collision volumes, dust banks, orbital rates and sled routes.
- `DorbitEditor` converts each mesh into Unreal centimetres, with forward along +X. The docks, basalt and large wrecks use Nanite. The debris banks and orbital belt use the detailed rocks at the original proxy transforms. The orbiting rocks have opaque materials and keep their individual brightness. Collision comes from the same shapes used in Godot.
- `Tools/import_trial.py` builds materials and textures and duplicates two Niagara templates from the installed engine. Its shaders use the source colony, mineral moon, basalt relief, panel atlases and painted nebula. Lighting, atmosphere, moving dust and surface shading are Unreal interpretations of that art.
- `MapOne.cpp` places the scene relative to Godot's departure point at (0, 0, 45). `FlightSector` controls lighting and combat effects. `FlightDust` adds camera-relative grit and streaks. `FlightPilot` handles local flight, targeting, navigation and HUD.

Run `prepare` again after changes to the exporter, mesh decoder or materials, including the HLSL files in `Tools/`. Older Map One imports lack the shield cells and debris materials. The first launch after an import can take longer while Unreal compiles the shaders for the ship and sector before showing the launch pad.
